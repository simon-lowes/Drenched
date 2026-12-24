#include <drenched/ConvolutionReverb.h>
#include <drenched/KernelBuilder.h>
#include <drenched/LevelMatch.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

using namespace drenched;

namespace
{
    /** Decaying noise in every path, low-passed at `cutoff` when it is above 0. */
    ImpulseResponseSet noise (double sampleRate, double cutoff)
    {
        ImpulseResponseSet set;
        set.sampleRate = sampleRate;
        std::mt19937 random (11);
        std::normal_distribution<float> normal (0.0f, 0.02f);
        const auto a = cutoff > 0.0 ? static_cast<float> (1.0 - std::exp (-6.2831853 * cutoff / sampleRate)) : 1.0f;

        for (auto& path : set.paths)
        {
            float y = 0.0f;

            for (int n = 0; n < static_cast<int> (sampleRate); ++n)
            {
                y += a * (normal (random) * std::exp (-static_cast<float> (4.0 * n / sampleRate)) - y);
                path.push_back (y);
            }
        }

        return set;
    }

    double energy (const std::vector<float>& path)
    {
        double sum = 0.0;

        for (const auto x : path)
            sum += static_cast<double> (x) * x;

        return sum;
    }

    std::shared_ptr<const ImpulseResponseSet> built (const ImpulseResponseRequest& request)
    {
        ConvolutionReverb reverb;
        KernelBuilder builder (reverb);
        builder.buildNow (request);
        return builder.lastResponses();
    }
}

TEST_CASE ("Level match brings a dark and a bright response to one level", "[levelmatch]")
{
    for (const auto cutoff : { 0.0, 300.0, 3000.0 })
    {
        auto set = noise (48000.0, cutoff);
        const auto gain = levelMatchGain (set);

        for (auto& path : set.paths)
            for (auto& x : path)
                x *= gain;

        CAPTURE (cutoff, gain);
        CHECK (musicLevelDb (set) == Catch::Approx (0.0).margin (0.01));
    }
}

TEST_CASE ("Music comes back from a wire at the level it went in", "[levelmatch]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        ImpulseResponseSet wire;
        wire.sampleRate = rate;

        for (auto& path : wire.paths)
            path.assign (static_cast<std::size_t> (rate * 0.2), 0.0f);

        wire.paths[0][0] = wire.paths[3][0] = 1.0f;
        CHECK (musicLevelDb (wire) == Catch::Approx (0.0).margin (0.01));
    }
}

TEST_CASE ("Level match leaves silence alone and never goes to extremes", "[levelmatch]")
{
    ImpulseResponseSet silent;
    silent.sampleRate = 48000.0;
    CHECK (levelMatchGain (silent) == 1.0f);

    for (auto& path : silent.paths)
        path.assign (1000, 0.0f);

    CHECK (levelMatchGain (silent) == 1.0f);

    silent.paths[0][10] = 1.0e-9f;
    CHECK (levelMatchGain (silent) == Catch::Approx (std::pow (10.0, 18.0 / 20.0)));
}

TEST_CASE ("Matched, a room keeps its shape and its mic groups keep their balance", "[levelmatch]")
{
    ImpulseResponseRequest plain;
    plain.sampleRate = 48000.0;

    const auto ratio = [] (ImpulseResponseRequest request)
    {
        const auto before = built (request);
        request.matchLevel = true;
        const auto after = built (request);
        REQUIRE (before->length() == after->length());
        const auto gain = std::sqrt (energy (after->paths[0]) / energy (before->paths[0]));

        for (std::size_t p = 0; p < 4; ++p)
            for (std::size_t n = 0; n < before->length(); n += 101)
                REQUIRE (after->paths[p][n] == Catch::Approx (before->paths[p][n] * gain).margin (1.0e-5));

        return gain;
    };

    const auto room = ratio (plain);
    CHECK (std::abs (room - 1.0) > 0.01);

    // Two groups, one close and one far: the same gain as the room without mics.
    auto rig = plain;
    VirtualMic close, far;
    close.slot = 1;
    close.position = { 1.0f, 2.0f, 1.5f };
    far.slot = 2;
    far.position = { -1.0f, 12.0f, 1.5f };
    rig.mics = { close, far };
    rig.micSlot = 1;
    CHECK (ratio (rig) == Catch::Approx (room).epsilon (1.0e-3));
    rig.micSlot = 2;
    CHECK (ratio (rig) == Catch::Approx (room).epsilon (1.0e-3));
}
