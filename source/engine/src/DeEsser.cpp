#include "drenched/DeEsser.h"

#include "drenched/Glide.h"

#include <algorithm>
#include <cmath>

namespace drenched
{

namespace
{

constexpr double sharpAboveHz = 5000.0;
constexpr double restBelowHz = 3500.0;
constexpr double shelfHz = 5000.0;

// How much louder the top is than the rest when it starts to be turned down, and when it is
// turned down all the way. A sung vowel is 20 dB or more the other way.
constexpr float startsDb = -10.0f;
constexpr float wholeDb = 3.0f;

// Added to the rest, so that near silence isn't taken for something sharp (-90 dB).
constexpr float floorPower = 1.0e-9f;

float smoothing (double sampleRate, double seconds) noexcept
{
    return static_cast<float> (std::exp (-1.0 / (seconds * sampleRate)));
}

} // namespace

void DeEsser::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate;
    highAttack = smoothing (sampleRate, 0.001);
    highRelease = smoothing (sampleRate, 0.010);
    lowAttack = smoothing (sampleRate, 0.002);
    lowRelease = smoothing (sampleRate, 0.008); // rides over the dips between a low voice's pulses
    down = glide::coefficient (sampleRate, 0.0015);
    up = glide::coefficient (sampleRate, 0.030);

    for (auto& side : sides)
    {
        for (auto& stage : side.high)
            stage.setCoefficients (Svf::highPass (sampleRate, sharpAboveHz));

        side.low.setCoefficients (Svf::lowPass (sampleRate, restBelowHz));
    }

    reset();
}

void DeEsser::reset() noexcept
{
    for (auto& side : sides)
    {
        for (auto& stage : side.high)
            stage.reset();

        side.low.reset();
        side.shelf.reset();
        side.shelf.setCoefficients (Svf::highShelf (sampleRate, shelfHz, 0.0));
    }

    highPower = lowPower = gain = 0.0f;
    untilMove = 0;
    awake = false;
}

void DeEsser::process (float* left, float* right, float amount, std::size_t numSamples) noexcept
{
    const auto off = amount <= 0.0f;

    if (off && ! awake)
        return;

    awake = true;

    for (std::size_t from = 0; from < numSamples;)
    {
        if (untilMove == 0)
        {
            moveGain (std::clamp (amount, 0.0f, 1.0f));
            untilMove = glide::block;

            // Turned off and let go, it costs nothing.
            if (off && gain >= 0.0f)
            {
                reset();
                return;
            }
        }

        const auto n = std::min (untilMove, numSamples - from);
        listen (left + from, right + from, n);
        sides[0].shelf.process (left + from, n);
        sides[1].shelf.process (right + from, n);
        from += n;
        untilMove -= n;
    }
}

void DeEsser::listen (const float* left, const float* right, std::size_t numSamples) noexcept
{
    const std::array<const float*, 2> in { left, right };

    for (std::size_t i = 0; i < numSamples; ++i)
    {
        float high = 0.0f, low = 0.0f;

        for (std::size_t s = 0; s < 2; ++s)
        {
            // Nothing that isn't a sensible level (or a number) may stay in the filters.
            const auto x = std::abs (in[s][i]) < 1.0e6f ? in[s][i] : 0.0f;
            const auto top = sides[s].high[1].processSample (sides[s].high[0].processSample (x));
            const auto rest = sides[s].low.processSample (x);
            high += top * top;
            low += rest * rest;
        }

        highPower = high + (high > highPower ? highAttack : highRelease) * (highPower - high);
        lowPower = low + (low > lowPower ? lowAttack : lowRelease) * (lowPower - low);
    }

    for (auto& side : sides)
    {
        side.high[0].flushDenormals();
        side.high[1].flushDenormals();
        side.low.flushDenormals();
    }

    if (highPower < 1.0e-20f)
        highPower = 0.0f;

    if (lowPower < 1.0e-20f)
        lowPower = 0.0f;
}

void DeEsser::moveGain (float amount) noexcept
{
    const auto sharpDb = 10.0f * std::log10 (std::max (highPower, 1.0e-12f) / (lowPower + floorPower));
    const auto share = std::clamp ((sharpDb - startsDb) / (wholeDb - startsDb), 0.0f, 1.0f);
    const auto goal = -deepestDb * amount * share;
    const auto next = glide::towards (gain, goal, goal < gain ? down : up);

    // Also when the gain has just settled, so that the filters end where they were sent.
    if (next < gain || next > gain)
    {
        gain = next;
        const auto to = Svf::highShelf (sampleRate, shelfHz, static_cast<double> (gain));

        for (auto& side : sides)
            side.shelf.glideTo (to, glide::block);
    }
}

} // namespace drenched
