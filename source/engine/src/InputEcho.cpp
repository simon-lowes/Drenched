#include "drenched/InputEcho.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace drenched
{

namespace
{
    // What the loop loses each time round: the hiss first, and the rumble that would pile up.
    constexpr double darkHz = 6000.0, bassHz = 100.0;

    // The line never holds more than this (80 dB over full scale), so nothing can overflow in it.
    constexpr float loudest = 1.0e4f;

    float keepFor (double sampleRate, double seconds) noexcept
    {
        return static_cast<float> (std::exp (-1.0 / (seconds * sampleRate)));
    }

    float lowPassCoef (double sampleRate, double hz) noexcept
    {
        return static_cast<float> (1.0 - std::exp (-2.0 * std::numbers::pi * std::min (hz, sampleRate * 0.45) / sampleRate));
    }
}

void InputEcho::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    const auto capacity = std::bit_ceil (static_cast<std::size_t> (longestSeconds * sampleRate) + 4);

    for (auto& side : sides)
        side.line.assign (capacity, 0.0f);

    mask = capacity - 1;
    keptCoef = keepFor (sampleRate, 0.02);
    delayCoef = keepFor (sampleRate, 0.05);
    jump = static_cast<float> (0.005 * sampleRate);
    fadeLength = std::max<std::size_t> (1, static_cast<std::size_t> (0.04 * sampleRate));
    darkCoef = lowPassCoef (sampleRate, darkHz);
    bassCoef = lowPassCoef (sampleRate, bassHz);
    reset();
}

void InputEcho::reset() noexcept
{
    for (auto& side : sides)
    {
        std::fill (side.line.begin(), side.line.end(), 0.0f);
        side.dark = side.bass = 0.0f;
    }

    write = 0;
    fade = 0;
    first = true;
}

float InputEcho::read (const std::vector<float>& line, float samples) const noexcept
{
    const auto whole = static_cast<std::size_t> (samples);
    const auto part = samples - static_cast<float> (whole);
    const auto a = (write - whole) & mask;
    const auto b = (a - 1) & mask;
    return line[a] + part * (line[b] - line[a]);
}

float InputEcho::repeat (Side& side) noexcept
{
    auto heard = read (side.line, delay);

    // Straight across rather than at equal power, so a time that keeps moving never makes
    // the loop louder.
    if (fade > 0)
        heard += (read (side.line, fadeFrom) - heard) * static_cast<float> (fade) / static_cast<float> (fadeLength);

    side.dark += darkCoef * (heard - side.dark);
    side.bass += bassCoef * (side.dark - side.bass);
    return side.dark - side.bass;
}

void InputEcho::process (float* left, float* right, float amount, float timeMs, std::size_t numSamples) noexcept
{
    keptTarget = mostKept * std::clamp (amount, 0.0f, 1.0f);
    const auto wanted = static_cast<float> (std::clamp (static_cast<double> (timeMs) * 0.001, shortestSeconds, longestSeconds) * sampleRate);

    if (first)
    {
        kept = keptTarget;
        delay = wanted;
        first = false;
    }

    // Off, the line only listens, and the time has nothing to move smoothly for.
    if (kept <= 0.0f && keptTarget <= 0.0f)
    {
        delay = wanted;
        fade = 0;

        for (auto& side : sides)
            side.dark = side.bass = 0.0f;

        for (std::size_t i = 0; i < numSamples; ++i)
        {
            sides[0].line[write] = std::clamp (left[i], -loudest, loudest);
            sides[1].line[write] = std::clamp (right[i], -loudest, loudest);
            write = (write + 1) & mask;
        }

        return;
    }

    float* const channels[] { left, right };

    for (std::size_t i = 0; i < numSamples; ++i)
    {
        if (fade == 0 && std::abs (wanted - delay) > jump)
        {
            fadeFrom = delay;
            delay = wanted;
            fade = fadeLength;
        }

        delay = wanted + delayCoef * (delay - wanted);
        kept = keptTarget + keptCoef * (kept - keptTarget);

        if (std::abs (kept - keptTarget) < 1.0e-5f)
            kept = keptTarget;

        for (std::size_t s = 0; s < 2; ++s)
        {
            auto echo = kept * repeat (sides[s]);

            // Far too quiet to hear: ends here, so that a silent room can rest.
            if (std::abs (echo) < 1.0e-9f)
                echo = 0.0f;

            channels[s][i] += echo;
            sides[s].line[write] = std::clamp (channels[s][i], -loudest, loudest);
        }

        if (fade > 0)
            --fade;

        write = (write + 1) & mask;
    }
}

double InputEcho::ringSeconds() const noexcept
{
    const auto most = std::max (kept, keptTarget);

    if (most <= 0.0f)
        return 0.0;

    const auto longest = static_cast<double> (fade > 0 ? std::max (delay, fadeFrom) : delay) / sampleRate;
    return longest * std::max (1.0, std::ceil (std::log (1.0e-4) / std::log (static_cast<double> (most))));
}

} // namespace drenched
