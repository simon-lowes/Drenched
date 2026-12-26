#include "TestHelpers.h"

#include <drenched/ConvolutionReverb.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/InputEcho.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

using namespace drenched;

namespace
{
    using Signal = std::vector<float>;

    struct Pair
    {
        Signal left, right;
    };

    /** Both sides through a fresh echo, in blocks of `block`. */
    Pair play (Pair x, float amount, float ms, std::size_t block = 256, double rate = 48000.0)
    {
        InputEcho echo;
        echo.prepare (rate);

        for (std::size_t i = 0; i < x.left.size(); i += block)
            echo.process (x.left.data() + i, x.right.data() + i, amount, ms, std::min (block, x.left.size() - i));

        return x;
    }

    /** A 1 kHz tone lasting 20 ms, with soft ends. */
    Signal pip (std::size_t length, double rate = 48000.0, std::size_t at = 0, double hz = 1000.0)
    {
        Signal x (length, 0.0f);
        const auto lasts = static_cast<std::size_t> (0.02 * rate);

        for (std::size_t n = 0; n < lasts; ++n)
            x[at + n] = static_cast<float> (0.5 * std::sin (2.0 * std::numbers::pi * hz * static_cast<double> (n) / rate)
                                            * std::pow (std::sin (std::numbers::pi * static_cast<double> (n) / static_cast<double> (lasts)), 2.0));

        return x;
    }

    double energy (const Signal& x, std::size_t from, std::size_t length)
    {
        double sum = 0.0;

        for (std::size_t n = from; n < std::min (from + length, x.size()); ++n)
            sum += static_cast<double> (x[n]) * x[n];

        return sum;
    }

    double decibels (double power) { return 10.0 * std::log10 (std::max (power, 1.0e-30)); }
}

TEST_CASE ("With no echo the sound into the reverb is left exactly as it was", "[echo]")
{
    const Pair x { testing::noise (20000, 1), testing::noise (20000, 2) };
    const auto y = play (x, 0.0f, 100.0f);
    CHECK (y.left == x.left);
    CHECK (y.right == x.right);
}

TEST_CASE ("Echoes come at the time asked for, each quieter than the last by the amount", "[echo]")
{
    const auto rate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const auto amount = GENERATE (0.3f, 1.0f);
    INFO (rate << " Hz, amount " << amount);
    const auto gap = static_cast<std::size_t> (0.25 * rate);
    const auto lasts = static_cast<std::size_t> (0.04 * rate);
    const auto x = pip (gap * 6, rate);
    const auto y = play ({ x, Signal (x.size(), 0.0f) }, amount, 250.0f, 256, rate).left;
    const auto asked = 20.0 * std::log10 (static_cast<double> (InputEcho::mostKept * amount));

    // The sound itself first, untouched.
    const auto apart = static_cast<std::size_t> (std::mismatch (y.begin(), y.begin() + static_cast<std::ptrdiff_t> (gap), x.begin()).first - y.begin());
    INFO ("differs first at sample " << apart << " of " << gap << ": " << y[apart] << " played, " << x[apart] << " expected");
    CHECK (apart == gap);

    for (std::size_t k = 1; k < 6; ++k)
    {
        INFO ("repeat " << k);
        const auto down = decibels (energy (y, k * gap, lasts)) - decibels (energy (y, (k - 1) * gap, lasts));
        CHECK (down < asked + 0.05);
        CHECK (down > asked - 0.6); // the loop's filters take a little of 1 kHz too

        // Nothing between them.
        CHECK (decibels (energy (y, k * gap - gap / 2, gap / 4)) < decibels (energy (x, 0, lasts)) - 60.0);
    }

    // Lined up to the sample: the first repeat looks most like the sound exactly one time later.
    double best = 0.0;
    std::ptrdiff_t bestAt = 0;

    for (std::ptrdiff_t shift = -40; shift <= 40; ++shift)
    {
        double sum = 0.0;

        for (std::size_t n = 0; n < lasts; ++n)
            sum += static_cast<double> (x[n]) * y[static_cast<std::size_t> (static_cast<std::ptrdiff_t> (gap + n) + shift)];

        if (sum > best)
        {
            best = sum;
            bestAt = shift;
        }
    }

    CHECK (std::abs (static_cast<double> (bestAt)) / rate < 5.0e-5); // 0.05 ms
}

TEST_CASE ("Echoes get darker as they go", "[echo]")
{
    constexpr std::size_t gap = 12000;
    const auto lost = [] (double hz)
    {
        const auto x = pip (gap * 5, 48000.0, 0, hz);
        const auto y = play ({ x, x }, 1.0f, 250.0f).left;
        return decibels (energy (y, 0, 2000)) - decibels (energy (y, 4 * gap, 2000));
    };

    CHECK (lost (10000.0) > lost (1000.0) + 12.0);
    CHECK (lost (50.0) > lost (1000.0) + 6.0);
}

TEST_CASE ("Echoes keep each side of the sound on its own side", "[echo]")
{
    const auto x = pip (48000);
    const auto y = play ({ x, Signal (x.size(), 0.0f) }, 0.8f, 100.0f);
    CHECK (energy (y.left, 4800, 2000) > 0.01);
    CHECK (std::all_of (y.right.begin(), y.right.end(), [] (float v) { return v == 0.0f; }));
}

TEST_CASE ("Echoes play the same whatever the block lengths", "[echo]")
{
    const Pair x { testing::noise (30000, 3), testing::noise (30000, 4) };
    const auto whole = play (x, 0.7f, 90.0f, 30000);

    for (const std::size_t block : { 1, 7, 64, 1000 })
    {
        const auto parts = play (x, 0.7f, 90.0f, block);
        CHECK (parts.left == whole.left);
        CHECK (parts.right == whole.right);
    }
}

TEST_CASE ("Echo turned up repeats what was just played, and turned down fades without a click", "[echo]")
{
    InputEcho echo;
    echo.prepare (48000.0);
    auto left = pip (4800), right = left;
    echo.process (left.data(), right.data(), 0.0f, 100.0f, left.size());
    left.assign (4800, 0.0f);
    right = left;
    echo.process (left.data(), right.data(), 1.0f, 100.0f, left.size());
    CHECK (energy (left, 0, 2000) > 0.01);
    CHECK (echo.ringSeconds() > 1.0);

    // A steady tone, so any step stands out.
    echo.reset();
    Signal tone (96000);

    for (std::size_t n = 0; n < tone.size(); ++n)
        tone[n] = static_cast<float> (0.2 * std::sin (2.0 * std::numbers::pi * 200.0 * static_cast<double> (n) / 48000.0));

    left = right = tone;
    echo.process (left.data(), right.data(), 0.8f, 100.0f, 48000);
    echo.process (left.data() + 48000, right.data() + 48000, 0.0f, 100.0f, 48000);
    float step = 0.0f;

    for (std::size_t n = 47000; n < 60000; ++n)
        step = std::max (step, std::abs (left[n] - 2.0f * left[n - 1] + left[n - 2]));

    CHECK (step < 1.5e-3f);
    CHECK (echo.ringSeconds() == 0.0);
    CHECK (std::equal (left.begin() + 72000, left.end(), tone.begin() + 72000));
}

TEST_CASE ("The time between echoes moves without a click, and never makes them louder", "[echo]")
{
    InputEcho echo;
    echo.prepare (48000.0);
    Signal tone (192000);

    for (std::size_t n = 0; n < tone.size(); ++n)
        tone[n] = n < 96000 ? static_cast<float> (0.2 * std::sin (2.0 * std::numbers::pi * 200.0 * static_cast<double> (n) / 48000.0)
                                                  * std::min (1.0, static_cast<double> (96000 - n) / 4800.0)) : 0.0f;

    auto left = tone, right = tone;
    const float times[] { 100.0f, 500.0f, 503.0f, 40.0f, 2000.0f, 250.0f };

    for (std::size_t i = 0; i < left.size(); i += 480)
        echo.process (left.data() + i, right.data() + i, 1.0f, times[(i / 4800) % std::size (times)], 480);

    float step = 0.0f, loudest = 0.0f;

    for (std::size_t n = 2; n < left.size(); ++n)
    {
        step = std::max (step, std::abs (left[n] - 2.0f * left[n - 1] + left[n - 2]));
        loudest = std::max (loudest, std::abs (left[n]));
    }

    CHECK (loudest <= 0.2f / (1.0f - InputEcho::mostKept) + 0.01f);
    CHECK (step < 5.0e-3f);
}

TEST_CASE ("Echoes die out within the time they say, and leave true silence", "[echo]")
{
    const auto amount = GENERATE (0.1f, 0.5f, 1.0f);
    const auto ms = GENERATE (30.0f, 400.0f);
    INFO ("amount " << amount << ", " << ms << " ms");
    InputEcho echo;
    echo.prepare (48000.0);
    auto left = pip (48000 * 60), right = left;
    echo.process (left.data(), right.data(), amount, ms, 4800);
    const auto rings = static_cast<std::size_t> ((echo.ringSeconds() + 0.02) * 48000.0);
    echo.process (left.data() + 4800, right.data() + 4800, amount, ms, left.size() - 4800);
    const auto peak = 0.5f;

    CHECK (std::all_of (left.begin() + static_cast<std::ptrdiff_t> (rings), left.end(), [&] (float v) { return std::abs (v) < peak * 1.0e-4f; }));
    CHECK (std::all_of (left.end() - 4800, left.end(), [] (float v) { return v == 0.0f; }));
}

TEST_CASE ("Sounds far too loud never leave the echo stuck", "[echo]")
{
    InputEcho echo;
    echo.prepare (48000.0);
    Signal left (48000 * 30, 0.0f), right (left);
    left[0] = std::numeric_limits<float>::max();
    right[0] = -std::numeric_limits<float>::max();
    echo.process (left.data(), right.data(), 1.0f, 50.0f, left.size());
    CHECK (std::all_of (left.begin(), left.end(), [] (float v) { return std::isfinite (v); }));
    CHECK (std::abs (left.back()) < 1.0e-6f);
    CHECK (std::abs (right.back()) < 1.0e-6f);
}

TEST_CASE ("The reverb echoes what goes into the room and never the dry sound", "[echo][reverb]")
{
    constexpr double rate = 48000.0;
    ImpulseResponseRequest request;
    request.sampleRate = rate;

    const auto render = [&] (float amount, float mix)
    {
        ConvolutionReverb reverb;
        reverb.prepare (rate);
        reverb.submit (std::make_unique<ReverbKernel> (synthesiseImpulseResponse (request)));
        ReverbControls c;
        c.mix = mix;
        c.echo = amount;
        c.echoMs = 500.0f;
        auto left = pip (96000), right = left;
        reverb.process (left.data(), right.data(), left.size(), c);
        return std::pair { left, reverb.tailSeconds() };
    };

    const auto [plain, plainTail] = render (0.0f, 1.0f);
    const auto [echoed, echoedTail] = render (1.0f, 1.0f);

    // Until the first repeat the room is the same; then it sounds again.
    CHECK (std::equal (plain.begin(), plain.begin() + 23900, echoed.begin()));
    CHECK (energy (echoed, 24000, 9600) > 4.0 * energy (plain, 24000, 9600));
    CHECK (echoedTail > plainTail + 10.0);

    // All dry, echo or not, only the sound itself is heard.
    CHECK (render (1.0f, 0.0f).first == render (0.0f, 0.0f).first);
}
