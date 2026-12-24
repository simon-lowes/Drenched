#include "TestHelpers.h"

#include <drenched/ConvolutionReverb.h>
#include <drenched/FocusedDucker.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/Spaces.h>
#include <drenched/Svf.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

using namespace drenched;

namespace
{
    constexpr double rate = 48000.0;
    using Signal = std::vector<float>;

    Signal sine (double frequency, float level, std::size_t length)
    {
        Signal x (length);

        for (std::size_t n = 0; n < length; ++n)
            x[n] = level * static_cast<float> (std::sin (2.0 * std::numbers::pi * frequency * static_cast<double> (n) / rate));

        return x;
    }

    void setBallistics (FocusedDucker& ducker, double sampleRate = rate)
    {
        const auto coef = [sampleRate] (double seconds) { return static_cast<float> (std::exp (-1.0 / (seconds * sampleRate))); };
        ducker.setBallistics (coef (0.01), coef (0.25));
    }

    /** `wet` ducked by `key`, `block` samples at a time. */
    Signal ducked (Signal wet, const Signal& key, float depthDb, std::size_t block = 64, const Signal* other = nullptr)
    {
        FocusedDucker ducker;
        ducker.prepare (rate);
        setBallistics (ducker);

        Signal levels (key.size());

        for (std::size_t n = 0; n < key.size(); ++n)
            levels[n] = std::max (std::abs (key[n]), other != nullptr ? std::abs ((*other)[n]) : 0.0f);

        std::array<bool, maxChannels> isWet {};
        isWet[0] = true;

        for (std::size_t from = 0; from < wet.size(); from += block)
        {
            float* channel = wet.data() + from;
            ducker.process (levels.data() + from, key.data() + from, other != nullptr ? other->data() + from : nullptr, depthDb,
                            &channel, isWet, 1, std::min (block, wet.size() - from));
        }

        return wet;
    }

    /** An octave or so of a signal around a frequency. */
    Signal octaveBand (Signal x, double frequency)
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            Svf filter;
            filter.setCoefficients (Svf::bandPass (rate, frequency, 1.4));
            filter.process (x.data(), x.size());
        }

        return x;
    }

    double energy (const Signal& x, std::size_t from)
    {
        double sum = 0.0;

        for (auto n = from; n < x.size(); ++n)
            sum += static_cast<double> (x[n]) * x[n];

        return sum;
    }

    /** How much quieter a steady tone in the reverberation is made by a key, in dB. */
    double changeDb (double wetFrequency, const Signal& key, float depthDb)
    {
        const auto wet = sine (wetFrequency, 0.1f, key.size());
        return 10.0 * std::log10 (energy (ducked (wet, key, depthDb), key.size() / 2) / energy (wet, key.size() / 2));
    }
}

TEST_CASE ("Focused ducking turns the reverberation down where the key is and leaves the rest", "[ducker]")
{
    for (const auto where : { 100.0, 300.0, 1000.0, 1600.0, 4000.0, 15000.0 })
    {
        const auto key = sine (where, 1.0f, 48000);
        INFO ("a key at " << where << " Hz: " << changeDb (where, key, 24.0f) << " dB there");
        CHECK (changeDb (where, key, 24.0f) < -14.0);
        CHECK (changeDb (where, key, 24.0f) > -30.0);

        for (const auto away : { 60.0, 300.0, 1600.0, 5000.0, 16000.0 })
        {
            if (std::abs (std::log2 (away / where)) < 3.3)
                continue;

            INFO ("and " << changeDb (away, key, 24.0f) << " dB at " << away << " Hz");
            CHECK (changeDb (away, key, 24.0f) > -3.0);
            CHECK (changeDb (away, key, 24.0f) < 0.5);
        }
    }
}

TEST_CASE ("A key that is everywhere turns everything down about as far as it is asked to", "[ducker]")
{
    // Loud in every band alike: a sine in each, so all the bands are at the same level.
    Signal key (48000, 0.0f);

    for (const auto f : { 100.0, 300.0, 700.0, 1600.0, 3700.0, 8500.0, 16000.0 })
    {
        const auto x = sine (f, 0.4f, key.size());
        std::transform (key.begin(), key.end(), x.begin(), key.begin(), std::plus<>());
    }

    for (auto f = 50.0; f < 18000.0; f *= 1.19)
    {
        INFO (f << " Hz: " << changeDb (f, key, 12.0f) << " dB");
        CHECK (changeDb (f, key, 12.0f) < -9.0);
        CHECK (changeDb (f, key, 12.0f) > -15.0);
    }
}

TEST_CASE ("Focused ducking with nothing to follow, or off, passes the reverberation untouched", "[ducker]")
{
    const auto wet = testing::noise (24000, 3);
    CHECK (ducked (wet, Signal (wet.size(), 0.0f), 24.0f) == wet);
    CHECK (ducked (wet, testing::noise (24000, 4), 0.0f) == wet);
}

TEST_CASE ("Focused ducking plays the same whatever blocks it is given", "[ducker]")
{
    const auto wet = testing::noise (24000, 5), key = testing::noise (24000, 6);
    const auto whole = ducked (wet, key, 24.0f, wet.size());
    REQUIRE (whole != wet);

    for (const std::size_t block : { 1, 7, 64, 100, 511 })
        CHECK (ducked (wet, key, 24.0f, block) == whole);
}

TEST_CASE ("Focused ducking hears two sides that would cancel out, and survives a key that isn't a number", "[ducker]")
{
    const auto left = sine (1600.0, 1.0f, 48000), wet = sine (1600.0, 0.1f, 48000);
    auto right = left;

    for (auto& x : right)
        x = -x;

    CHECK (energy (ducked (wet, left, 24.0f, 64, &right), 24000) < 0.05 * energy (wet, 24000));

    auto broken = left;
    broken[100] = std::numeric_limits<float>::quiet_NaN();
    broken[200] = std::numeric_limits<float>::infinity();

    FocusedDucker ducker;
    ducker.prepare (rate);
    setBallistics (ducker);
    const Signal levels (broken.size(), 0.5f);
    auto played = wet;
    float* channel = played.data();
    std::array<bool, maxChannels> isWet {};
    isWet[0] = true;
    ducker.process (levels.data(), broken.data(), nullptr, 24.0f, &channel, isWet, 1, played.size());
    CHECK (std::all_of (played.begin(), played.end(), [] (float x) { return std::isfinite (x); }));
    CHECK (energy (played, 24000) < 0.2 * energy (wet, 24000));
}

TEST_CASE ("Ducking's focus goes from the whole reverberation to only where the sound is", "[ducker][reverb]")
{
    // A low tone on the key while a hall rings with noise.
    const auto key = sine (300.0, 0.9f, 48000);
    const auto render = [&key] (float ducking, float focus, bool keyed = true, std::size_t block = 480)
    {
        ConvolutionReverb reverb;
        reverb.prepare (rate);
        ImpulseResponseRequest room;
        room.sampleRate = rate;
        room.space = 3; // Live Room B: short, so the test stays quick
        room.decaySeconds = bundledSpaces[3].decaySeconds;
        reverb.submit (std::make_unique<ReverbKernel> (synthesiseImpulseResponse (room)));
        auto l = testing::noise (48000, 7), r = testing::noise (48000, 8);

        for (std::size_t start = 0; start < l.size(); start += block)
        {
            ReverbControls c;
            c.mix = 1.0f;
            c.ducking = ducking;
            c.duckingFocus = focus;
            c.duckingKey = keyed ? key.data() + start : nullptr;
            reverb.process (l.data() + start, r.data() + start, std::min (block, l.size() - start), c);
        }

        return l;
    };

    const auto band = [] (const Signal& x, double frequency) { return energy (octaveBand (x, frequency), 24000); };
    const auto open = render (0.0f, 0.0f), whole = render (1.0f, 0.0f), half = render (1.0f, 0.5f), focused = render (1.0f, 1.0f);

    // Where the key is, both turn it down; away from it only ordinary ducking does.
    CHECK (band (focused, 300.0) < 0.1 * band (open, 300.0));
    CHECK (band (focused, 4000.0) > 0.7 * band (open, 4000.0));
    CHECK (band (whole, 4000.0) < 0.1 * band (open, 4000.0));
    CHECK (band (half, 4000.0) < 0.5 * band (focused, 4000.0));
    CHECK (band (half, 4000.0) > 2.0 * band (whole, 4000.0));

    // With no ducking, focus is nothing; not a number is ignored; and it follows the input too.
    CHECK (render (0.0f, 1.0f) == open);
    CHECK (render (1.0f, std::numeric_limits<float>::quiet_NaN()) == whole);
    CHECK (energy (render (1.0f, 1.0f, false), 24000) < 0.5 * energy (open, 24000));
}
