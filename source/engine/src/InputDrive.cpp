#include "drenched/InputDrive.h"

#include "drenched/Glide.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drenched
{

namespace
{

// How far the sound is pushed into the curve at the most (24 dB), and the peak that comes out
// as loud as it went in (-12 dB).
constexpr double mostIn = 16.0;
constexpr double levelPeak = 0.25;

// Below this amount the driven sound is faded in over the plain one, so that turning on from
// nothing never steps.
constexpr float wholeFrom = 0.02f;

// The pole that puts back the top: level within 0.5 dB up to a quarter of the sample rate.
constexpr double topPole = 0.7;

/** The area under tanh from 0 to x. */
double areaUnderCurve (double x) noexcept
{
    const auto size = std::abs (x);
    return size + std::log1p (std::exp (-2.0 * size)) - std::numbers::ln2;
}

/** The gain that brings the peak of an ordinary sound back to where it was. A curve that
    leaves a quiet sound as loud as it is comes before it: tanh (in x) / in. */
double gainAfter (double in) noexcept
{
    return in * levelPeak / std::tanh (in * levelPeak);
}

/** Nothing that isn't a sensible level (or a number) may stay in here. */
double sensible (float x) noexcept
{
    return std::abs (x) < 1.0e6f ? static_cast<double> (x) : 0.0;
}

} // namespace

void InputDrive::prepare (double newSampleRate) noexcept
{
    coef = glide::coefficient (newSampleRate, 0.02);
    reset();
}

void InputDrive::reset() noexcept
{
    sides = {};
    now = 0.0f;
    curve = step = {};
    untilMove = 0;
    awake = false;
}

InputDrive::Curve InputDrive::curveFor (float amount) noexcept
{
    const auto a = static_cast<double> (std::max (amount, wholeFrom));
    return { mostIn * a * std::sqrt (a), std::min (1.0, static_cast<double> (amount / wholeFrom)) };
}

void InputDrive::move (float amount) noexcept
{
    const auto from = curveFor (now);
    now = glide::towards (now, amount, coef);
    const auto to = curveFor (now);
    constexpr auto each = 1.0 / static_cast<double> (glide::block);
    curve = from;
    step = { (to.in - from.in) * each, (to.share - from.share) * each };
    untilMove = glide::block;
}

void InputDrive::process (float* left, float* right, float amount, std::size_t numSamples) noexcept
{
    amount = std::clamp (amount, 0.0f, 1.0f);

    if (numSamples == 0 || (amount <= 0.0f && ! awake))
        return;

    float* const channels[] { left, right };

    // Turned on in the middle of a sound, it starts as if the sound had always been where it
    // is: from silence, the first sample would be a click.
    for (std::size_t s = 0; ! awake && s < 2; ++s)
    {
        const auto in = curveFor (now).in, sound = sensible (*channels[s]), last = in * sound;
        sides[s] = { sound, last, areaUnderCurve (last), std::tanh (last) / in };
    }

    awake = true;

    for (std::size_t from = 0; from < numSamples;)
    {
        if (untilMove == 0)
        {
            // Turned off and faded away, it costs nothing.
            if (amount <= 0.0f && now <= 0.0f)
            {
                reset();
                return;
            }

            move (amount);
        }

        const auto n = std::min (untilMove, numSamples - from);
        auto end = curve;

        // While the curve moves, the gain is worked out afresh for every sample: gliding by
        // itself it would not keep step with the curve, and the level would leap.
        const auto moving = std::abs (step.in) > 0.0;

        for (std::size_t s = 0; s < 2; ++s)
        {
            auto& side = sides[s];
            auto* const x = channels[s] + from;
            end = curve;
            auto out = gainAfter (end.in);

            for (std::size_t i = 0; i < n; ++i)
            {
                end.in += step.in;
                end.share += step.share;

                // And the last sample goes through the curve as it is now, too: the two are
                // averaged, so both must have come through the same one.
                if (moving)
                {
                    out = gainAfter (end.in);
                    side.last = end.in * side.sound;
                    side.lastArea = areaUnderCurve (side.last);
                }

                const auto plain = sensible (x[i]);
                const auto next = end.in * plain;
                const auto area = areaUnderCurve (next);
                const auto across = next - side.last;
                const auto bent = std::abs (across) > 1.0e-3 ? (area - side.lastArea) / across
                                                             : std::tanh (0.5 * (next + side.last));
                side.sound = plain;
                side.last = next;
                side.lastArea = area;
                side.top = (1.0 + topPole) * bent / end.in - topPole * side.top;

                // Far too quiet to hear: ends here, so that a silent room can rest.
                if (std::abs (side.top) < 1.0e-12)
                    side.top = 0.0;

                x[i] = static_cast<float> (plain + end.share * (out * side.top - plain));
            }
        }

        curve = end;
        from += n;
        untilMove -= n;
    }
}

} // namespace drenched
