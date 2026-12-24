#include "drenched/FocusedDucker.h"

#include <algorithm>
#include <cmath>

namespace drenched
{

namespace
{

constexpr auto numBands = FocusedDucker::numBands;

// The bells sit a ratio of 2.3 apart, each reaching half its depth where the next does, so
// that all the bands down together come out nearly level. The shelves take over at the ends.
constexpr std::array<double, numBands> frequencies { 198.0, 300.0, 700.0, 1600.0, 3700.0, 8500.0, 12900.0 };
constexpr double bellQ = 1.17;

// Neighbouring filters reach into each other, which this makes up for; the last has less to help it.
constexpr std::array<float, numBands> overlap { 0.8f, 0.8f, 0.8f, 0.8f, 0.8f, 0.9f, 1.0f };

// A band this far below the loudest isn't turned down at all.
constexpr float rangeDb = 24.0f;

float toDb (float level) noexcept { return 20.0f * std::log10 (std::max (level, 1.0e-6f)); }

Svf::Coefficients earFor (std::size_t band, double sampleRate) noexcept
{
    if (band == 0)
        return Svf::lowPass (sampleRate, frequencies[band]);

    if (band == numBands - 1)
        return Svf::highPass (sampleRate, frequencies[band]);

    return Svf::bandPass (sampleRate, frequencies[band], bellQ);
}

Svf::Coefficients filterFor (std::size_t band, double sampleRate, double gainDb) noexcept
{
    if (band == 0)
        return Svf::lowShelf (sampleRate, frequencies[band], gainDb);

    if (band == numBands - 1)
        return Svf::highShelf (sampleRate, frequencies[band], gainDb);

    return Svf::peak (sampleRate, frequencies[band], gainDb, bellQ);
}

} // namespace

float FocusedDucker::amountFor (float envelopeNow) noexcept
{
    return std::clamp ((toDb (envelopeNow) + 40.0f) / 40.0f, 0.0f, 1.0f);
}

void FocusedDucker::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate;
    glideCoef = glide::coefficient (sampleRate, 0.01);

    for (auto& key : ears)
        for (std::size_t b = 0; b < numBands; ++b)
            for (auto& stage : key[b])
                stage.setCoefficients (earFor (b, sampleRate));

    reset();
}

void FocusedDucker::reset() noexcept
{
    for (auto& key : ears)
        for (auto& band : key)
            for (auto& stage : band)
                stage.reset();

    for (auto& channel : filters)
    {
        for (std::size_t b = 0; b < numBands; ++b)
        {
            channel[b].reset();
            channel[b].setCoefficients (filterFor (b, sampleRate, 0.0));
        }
    }

    envelopes.fill (0.0f);
    gains.fill (0.0f);
    envelope = 0.0f;
    untilMove = 0;
    awake = false;
}

void FocusedDucker::process (const float* levels, const float* keyA, const float* keyB, float depthDb,
                             float* const* wet, const std::array<bool, maxChannels>& isWet, std::size_t numChannels, std::size_t numSamples) noexcept
{
    const auto off = depthDb <= 0.0f;

    if (off && ! awake)
        return;

    awake = true;
    const std::array<const float*, numKeys> keys { keyA, keyB };

    for (std::size_t from = 0; from < numSamples;)
    {
        if (untilMove == 0)
        {
            moveGains (depthDb);
            untilMove = glide::block;

            // Back at rest once turned off and let go of everything, which costs nothing.
            if (off && std::all_of (gains.begin(), gains.end(), [] (float g) { return g >= 0.0f; }))
            {
                reset();
                return;
            }
        }

        const auto n = std::min (untilMove, numSamples - from);
        listen (levels, keys.data(), from, n);

        for (std::size_t k = 0; k < numChannels; ++k)
            if (isWet[k])
                for (auto& filter : filters[k])
                    filter.process (wet[k] + from, n);

        from += n;
        untilMove -= n;
    }
}

void FocusedDucker::listen (const float* levels, const float* const* keys, std::size_t from, std::size_t n) noexcept
{
    const auto follow = [this] (float& heard, float level)
    {
        const auto coef = level > heard ? attackCoef : releaseCoef;
        heard = level + coef * (heard - level);
    };

    for (std::size_t i = from; i < from + n; ++i)
        follow (envelope, levels[i]);

    for (std::size_t b = 0; b < numBands; ++b)
    {
        for (std::size_t i = from; i < from + n; ++i)
        {
            float level = 0.0f;

            for (std::size_t key = 0; key < numKeys; ++key)
            {
                if (keys[key] == nullptr)
                    continue;

                // Nothing that isn't a sensible level (or a number) may stay in the filters.
                const auto x = keys[key][i];
                auto y = std::abs (x) < 1.0e6f ? x : 0.0f;

                for (auto& stage : ears[key][b])
                    y = stage.processSample (y);

                level = std::max (level, std::abs (y));
            }

            follow (envelopes[b], level);
        }

        for (auto& key : ears)
            for (auto& stage : key[b])
                stage.flushDenormals();
    }

    for (auto& heard : envelopes)
        if (heard < 1.0e-20f)
            heard = 0.0f;

    if (envelope < 1.0e-20f)
        envelope = 0.0f;
}

void FocusedDucker::moveGains (float depthDb) noexcept
{
    const auto depth = std::max (depthDb, 0.0f) * amountFor (envelope);
    const auto loudest = toDb (*std::max_element (envelopes.begin(), envelopes.end()));

    for (std::size_t b = 0; b < numBands; ++b)
    {
        const auto share = std::clamp (1.0f - (loudest - toDb (envelopes[b])) / rangeDb, 0.0f, 1.0f);
        const auto next = glide::towards (gains[b], -depth * share * overlap[b], glideCoef);

        // Also when the gain has just settled, so that the filters end where they were sent.
        if (next < gains[b] || next > gains[b])
        {
            gains[b] = next;
            const auto to = filterFor (b, sampleRate, static_cast<double> (next));

            for (auto& channel : filters)
                channel[b].glideTo (to, glide::block);
        }
    }
}

} // namespace drenched
