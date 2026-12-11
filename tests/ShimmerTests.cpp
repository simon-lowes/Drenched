#include <drenched/Biquad.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/LivingTail.h>
#include <drenched/Spaces.h>

#include "TestHelpers.h"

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
    ImpulseResponseRequest requestFor (int space, double sampleRate = 48000.0)
    {
        ImpulseResponseRequest r;
        r.sampleRate = sampleRate;
        r.space = space;
        r.decaySeconds = bundledSpaces[static_cast<std::size_t> (space)].decaySeconds;
        return r;
    }

    ImpulseResponseRequest algorithmRequest (std::size_t which, double sampleRate = 48000.0)
    {
        const auto& a = algorithmSpaces[which];
        ImpulseResponseRequest r;
        r.sampleRate = sampleRate;
        r.algorithmic = true;
        r.roomMetres = { a.width, a.depth, a.height };
        r.decaySeconds = a.decaySeconds;
        r.diffusionPercent = a.diffusionPercent;
        r.densityPercent = a.densityPercent;
        return r;
    }

    LivingTail tailFor (const ImpulseResponseRequest& request, LivingTailDesign* designOut = nullptr)
    {
        const auto design = designLivingTail (request, synthesiseImpulseResponse (request));

        if (designOut != nullptr)
            *designOut = design;

        LivingTail tail;
        tail.prepare (request.sampleRate);
        tail.setDesign (design);
        return tail;
    }

    struct Rendered
    {
        std::vector<float> left, right;
    };

    /** Runs a tail over `input` (fed to both channels) followed by silence. */
    Rendered render (LivingTail& tail, const std::vector<float>& input, std::size_t totalLength, std::size_t block = 512)
    {
        Rendered out { std::vector<float> (totalLength), std::vector<float> (totalLength) };
        std::vector<float> in (block);

        for (std::size_t pos = 0; pos < totalLength; pos += block)
        {
            const auto n = std::min (block, totalLength - pos);

            for (std::size_t i = 0; i < n; ++i)
                in[i] = pos + i < input.size() ? input[pos + i] : 0.0f;

            tail.process (in.data(), in.data(), out.left.data() + pos, out.right.data() + pos, n);
        }

        return out;
    }

    std::vector<float> sine (double frequency, double seconds, double sampleRate)
    {
        std::vector<float> x (static_cast<std::size_t> (seconds * sampleRate));

        for (std::size_t n = 0; n < x.size(); ++n)
            x[n] = 0.5f * static_cast<float> (std::sin (2.0 * std::numbers::pi * frequency * static_cast<double> (n) / sampleRate));

        return x;
    }

    double energyDb (const std::vector<float>& x, double fromSeconds, double toSeconds, double sampleRate)
    {
        double e = 0.0;
        const auto end = std::min (x.size(), static_cast<std::size_t> (toSeconds * sampleRate));

        for (auto n = static_cast<std::size_t> (fromSeconds * sampleRate); n < end; ++n)
            e += static_cast<double> (x[n]) * x[n];

        return 10.0 * std::log10 (e + 1.0e-30);
    }

    /** How loud `frequency` is between two times: a Hann-windowed single-bin DFT, in dB. */
    double toneDb (const std::vector<float>& x, double frequency, double fromSeconds, double toSeconds, double sampleRate)
    {
        const auto start = static_cast<std::size_t> (fromSeconds * sampleRate);
        const auto end = std::min (x.size(), static_cast<std::size_t> (toSeconds * sampleRate));
        const auto length = static_cast<double> (end - start);
        double re = 0.0, im = 0.0;

        for (auto n = start; n < end; ++n)
        {
            const auto t = static_cast<double> (n - start);
            const auto w = 0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * t / length);
            const auto phase = 2.0 * std::numbers::pi * frequency * static_cast<double> (n) / sampleRate;
            re += w * x[n] * std::cos (phase);
            im += w * x[n] * std::sin (phase);
        }

        return 10.0 * std::log10 ((re * re + im * im) / (length * length) + 1.0e-30);
    }
}

TEST_CASE ("Shimmer at zero plays exactly as the tail did before shimmer", "[shimmer]")
{
    const auto request = algorithmRequest (0);
    auto before = tailFor (request), off = tailFor (request);
    before.setMovement (0.5f, 0.7f);
    off.setMovement (0.5f, 0.7f);
    off.setShimmer (0.0f, 7.0f);

    const auto noise = testing::noise (24000, 11);
    const auto a = render (before, noise, 96000);
    const auto b = render (off, noise, 96000);
    CHECK (a.left == b.left);
    CHECK (a.right == b.right);
}

TEST_CASE ("Shimmer moves the tail by the interval asked for", "[shimmer]")
{
    const auto semitones = GENERATE (12.0f, 7.0f, 5.0f, 19.0f, 24.0f, -12.0f);
    const auto rate = GENERATE (48000.0, 96000.0);
    INFO (semitones << " semitones at " << rate << " Hz");

    const auto request = algorithmRequest (0, rate);
    auto plain = tailFor (request), shimmering = tailFor (request);
    shimmering.setShimmer (1.0f, semitones);

    const auto base = 440.0;
    const auto target = base * std::exp2 (static_cast<double> (semitones) / 12.0);
    const auto tone = sine (base, 1.0, rate);
    const auto length = static_cast<std::size_t> (2.5 * rate);
    const auto a = render (plain, tone, length);
    const auto b = render (shimmering, tone, length);

    // After the note stops, the shimmering tail carries the new pitch, which the
    // plain one never has, and still carries the note itself.
    const auto plainTarget = toneDb (a.left, target, 1.2, 2.2, rate);
    const auto shimmerTarget = toneDb (b.left, target, 1.2, 2.2, rate);
    const auto plainBase = toneDb (a.left, base, 1.2, 2.2, rate);
    const auto shimmerBase = toneDb (b.left, base, 1.2, 2.2, rate);
    INFO ("at " << target << " Hz: plain " << plainTarget << " dB, shimmering " << shimmerTarget << " dB; at " << base
                << " Hz: plain " << plainBase << " dB, shimmering " << shimmerBase << " dB");
    CHECK (shimmerTarget - plainTarget > 20.0);
    CHECK (shimmerTarget > shimmerBase - 30.0);
    CHECK (shimmerBase > plainBase - 12.0);
}

TEST_CASE ("Shimmer never makes the tail ring longer or grow", "[shimmer]")
{
    // The steep decay curves that once made the loop gain, and rooms whose bass
    // or top rings for twenty seconds, at full shimmer in every interval.
    const std::vector<std::array<float, 8>> curves {
        bundledSpaces[0].decaySeconds,
        { 5.19f, 2.99f, 0.32f, 0.1f, 1.38f, 0.24f, 0.21f, 11.91f },
        { 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 20.0f },
        { 20.0f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f },
        { 20.0f, 20.0f, 20.0f, 20.0f, 20.0f, 20.0f, 20.0f, 20.0f },
    };

    const auto semitones = GENERATE (12.0f, 24.0f, -12.0f);

    for (const auto& curve : curves)
    {
        auto request = requestFor (2);
        request.decaySeconds = curve;
        LivingTailDesign design;
        auto tail = tailFor (request, &design);
        tail.setShimmer (1.0f, semitones);

        const auto sr = request.sampleRate;
        const auto ring = design.ringSeconds();
        const auto noise = testing::noise (static_cast<std::size_t> (0.25 * sr), 9);
        const auto out = render (tail, noise, static_cast<std::size_t> ((ring + 1.5) * sr));

        INFO (semitones << " semitones, curve starting " << curve[0] << " s, rings " << ring << " s");
        REQUIRE (std::all_of (out.left.begin(), out.left.end(), [] (float x) { return std::isfinite (x); }));

        // Falls at least 60 dB by the time the slowest band would have...
        const auto start = energyDb (out.left, 0.25, 0.5, sr);
        const auto end = energyDb (out.left, ring + 0.25, ring + 0.5, sr);
        INFO ("just after the noise " << start << " dB, " << ring << " s later " << end << " dB");
        CHECK (start - end > 57.0);

        // ...and never gets louder on the way.
        auto loudest = start;

        for (auto t = 0.5; t + 0.25 < ring + 1.5; t += 0.25)
        {
            const auto now = energyDb (out.left, t, t + 0.25, sr);
            INFO ("at " << t << " s " << now << " dB, loudest before " << loudest << " dB");
            CHECK (now < loudest + 1.0);
            loudest = std::max (loudest, now);
        }
    }
}

TEST_CASE ("A frozen room holds its shimmer still and steady", "[shimmer]")
{
    const auto request = requestFor (1);
    const auto sr = request.sampleRate;
    auto tail = tailFor (request);
    tail.setShimmer (0.8f, 12.0f);

    const auto noise = testing::noise (static_cast<std::size_t> (1.0 * sr), 7);
    const auto filling = render (tail, noise, noise.size());
    tail.setFrozen (true, 320.0f);
    auto out = render (tail, {}, static_cast<std::size_t> (20.0 * sr));
    out.left.insert (out.left.begin(), filling.left.begin(), filling.left.end());
    const auto high = testing::octaveBand (out.left, sr, 2000.0);

    const auto early = energyDb (high, 2.0, 3.0, sr), late = energyDb (high, 20.0, 21.0, sr);
    INFO ("2 kHz: " << early << " dB at 2 s, " << late << " dB at 20 s");
    CHECK (std::abs (late - early) < 1.0);

    // Let go, it shimmers on and dies away.
    tail.setFrozen (false, 320.0f);
    const auto released = render (tail, {}, static_cast<std::size_t> (8.0 * sr));
    CHECK (energyDb (released.left, 7.5, 8.0, sr) < energyDb (high, 20.0, 21.0, sr) - 60.0);
}

TEST_CASE ("Turning shimmer and its interval never clicks", "[shimmer]")
{
    // A click is something sharp: the third difference of the output. Shimmer
    // makes high notes of its own, so the change is held up against how sharp
    // the tail is anyway, held steady with the settings either side of it.
    struct Change
    {
        float amountBefore, semitonesBefore, amountAfter, semitonesAfter;
    };

    const auto change = GENERATE (Change { 0.0f, 12.0f, 1.0f, 12.0f }, Change { 1.0f, 12.0f, 0.0f, 12.0f },
                                  Change { 1.0f, 12.0f, 1.0f, -12.0f }, Change { 1.0f, -12.0f, 1.0f, 7.0f },
                                  Change { 1.0f, 7.0f, 1.0f, 24.0f }, Change { 1.0f, 24.0f, 1.0f, 5.0f },
                                  Change { 0.3f, 5.0f, 1.0f, 19.0f });
    INFO (change.amountBefore << " at " << change.semitonesBefore << " to " << change.amountAfter << " at " << change.semitonesAfter);

    const auto request = algorithmRequest (0);
    const auto sr = request.sampleRate;
    const auto tone = sine (110.0, 6.0, sr);
    const std::size_t block = 480, changeAt = static_cast<std::size_t> (3.0 * sr);

    const auto play = [&] (float a0, float s0, float a1, float s1)
    {
        auto tail = tailFor (request);
        std::vector<float> out (tone.size()), right (block);

        for (std::size_t pos = 0; pos < tone.size(); pos += block)
        {
            tail.setShimmer (pos < changeAt ? a0 : a1, pos < changeAt ? s0 : s1);
            tail.process (tone.data() + pos, tone.data() + pos, out.data() + pos, right.data(), block);
        }

        return out;
    };

    const auto roughness = [sr] (const std::vector<float>& x, double from, double to)
    {
        float most = 0.0f;

        for (auto i = static_cast<std::size_t> (from * sr); i < static_cast<std::size_t> (to * sr); ++i)
            most = std::max (most, std::abs (x[i] - 3.0f * x[i - 1] + 3.0f * x[i - 2] - x[i - 3]));

        return most;
    };

    const auto changed = play (change.amountBefore, change.semitonesBefore, change.amountAfter, change.semitonesAfter);
    const auto before = play (change.amountBefore, change.semitonesBefore, change.amountBefore, change.semitonesBefore);
    const auto after = play (change.amountAfter, change.semitonesAfter, change.amountAfter, change.semitonesAfter);

    const auto atChange = roughness (changed, 3.0, 3.3);
    const auto steady = std::max (roughness (before, 2.0, 5.9), roughness (after, 2.0, 5.9));
    float level = 0.0f;

    for (auto i = static_cast<std::size_t> (2.0 * sr); i < after.size(); ++i)
        level = std::max (level, std::abs (after[i]));

    // Anything 60 dB under the tail is far too quiet to hear as a click.
    INFO ("sharpest just after the change " << atChange << ", held steady " << steady << "; the tail peaks at " << level);
    CHECK (atChange < std::max (1.5f * steady, 0.001f * level));
}

TEST_CASE ("A shimmering tail that has died away rests, and plays on as if it never had", "[shimmer]")
{
    const auto request = requestFor (3);
    auto played = tailFor (request), silent = tailFor (request);

    for (auto* tail : { &played, &silent })
        tail->setShimmer (0.6f, 7.0f);

    const auto slowest = *std::max_element (request.decaySeconds.begin(), request.decaySeconds.end());
    const auto quiet = static_cast<std::size_t> ((200.0 / 60.0 * slowest + 1.0) * request.sampleRate);
    const auto burst = testing::noise (4800, 3), next = testing::noise (4800, 4);

    std::vector<float> first (quiet + 48000, 0.0f), second (first.size(), 0.0f);
    std::copy (burst.begin(), burst.end(), first.begin());
    std::copy (next.begin(), next.end(), first.begin() + static_cast<std::ptrdiff_t> (quiet));
    std::copy (next.begin(), next.end(), second.begin() + static_cast<std::ptrdiff_t> (quiet));

    const auto a = render (played, first, first.size());
    const auto b = render (silent, second, second.size());

    CHECK (std::all_of (a.left.begin() + static_cast<std::ptrdiff_t> (quiet) - 4800, a.left.begin() + static_cast<std::ptrdiff_t> (quiet),
                        [] (float x) { return x == 0.0f; }));
    CHECK (std::equal (a.left.begin() + static_cast<std::ptrdiff_t> (quiet), a.left.end(), b.left.begin() + static_cast<std::ptrdiff_t> (quiet)));
    const auto when = static_cast<double> (quiet) / request.sampleRate;
    CHECK (energyDb (a.left, when, when + 0.5, request.sampleRate) > -80.0);
}

TEST_CASE ("Shimmer is real-time safe and ignores numbers that aren't", "[shimmer][realtime]")
{
    const auto request = requestFor (1);
    LivingTailDesign design;
    auto tail = tailFor (request, &design);
    std::vector<float> in (256, 0.1f), outL (256), outR (256);

    testing::AllocationCounter counter;

    for (int i = 0; i < 60; ++i)
    {
        const auto amount = i % 7 == 6 ? std::numeric_limits<float>::quiet_NaN() : static_cast<float> (i % 5) / 4.0f;
        const auto semitones = i % 11 == 10 ? std::numeric_limits<float>::infinity() : static_cast<float> ((i * 7) % 49 - 24);
        tail.setShimmer (amount, semitones);
        tail.setFrozen (i % 9 == 0, 320.0f);
        tail.process (in.data(), in.data(), outL.data(), outR.data(), in.size());
        REQUIRE (std::all_of (outL.begin(), outL.end(), [] (float x) { return std::isfinite (x); }));
    }

    CHECK (counter.count() == 0);
}
