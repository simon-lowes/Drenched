#include <drenched/Ambisonics.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/MicRig.h>
#include <drenched/RecordedResponse.h>

#include "TestHelpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using namespace drenched;
using P = ImpulseResponseSet::Path;

namespace
{
    constexpr double rate = 48000.0;

    /** One click from a direction (a speaker's azimuth and elevation) in AmbiX, SN3D,
        `at` samples in, in a recording `length` long. */
    std::vector<std::vector<float>> clickFrom (const Speaker& from, std::size_t at = 10, std::size_t length = 64)
    {
        constexpr auto radians = static_cast<float> (std::numbers::pi / 180.0);
        const auto a = -from.azimuth * radians, e = from.elevation * radians;
        const float gains[] { 1.0f, std::sin (a) * std::cos (e), std::sin (e), std::cos (a) * std::cos (e) };
        std::vector<std::vector<float>> out (4, std::vector<float> (length, 0.0f));

        for (std::size_t c = 0; c < 4; ++c)
            out[c][at] = gains[c];

        return out;
    }

    /** True-stereo paths of a given total energy, standing for the main pair. */
    ImpulseResponseSet reference (double energy, std::size_t length = 64)
    {
        ImpulseResponseSet set;
        set.sampleRate = rate;

        for (auto& p : set.paths)
        {
            p.assign (length, 0.0f);
            p[0] = static_cast<float> (std::sqrt (energy / 4.0));
        }

        return set;
    }

    VirtualMic micAimed (float azimuth, float pattern, int slot = -1)
    {
        VirtualMic m;
        m.azimuthDegrees = azimuth;
        m.pattern = pattern;
        m.slot = slot;
        return m;
    }

    double energy (const std::vector<float>& x)
    {
        double e = 0.0;

        for (auto v : x)
            e += static_cast<double> (v) * v;

        return e;
    }

    double energy (const ImpulseResponseSet& set)
    {
        double e = 0.0;

        for (const auto& p : set.paths)
            e += energy (p);

        return e;
    }

    /** A recorded room and its B-format capture: noise decaying over half a second
        RT60, the X, Y and Z components a third of W's energy, as in a diffuse field. */
    std::vector<std::vector<float>> diffuseRoom()
    {
        const auto length = static_cast<std::size_t> (0.6 * rate);
        std::vector<std::vector<float>> out;

        for (std::size_t c = 0; c < 4; ++c)
        {
            const auto noise = testing::noise (length, 77u + static_cast<unsigned> (c));
            const auto level = c == 0 ? 0.3f : 0.3f / std::sqrt (3.0f);
            std::vector<float> ch (length, 0.0f);

            for (std::size_t n = 0; n < length; ++n)
                ch[n] = level * noise[n] * static_cast<float> (std::pow (10.0, -3.0 * static_cast<double> (n) / (0.5 * rate)));

            ch[100] += 0.9f; // the direct sound, straight ahead
            out.push_back (std::move (ch));
        }

        return out;
    }
}

TEST_CASE ("A mic at the captured spot picks up the recording as its pattern and aim say", "[spotmics]")
{
    const auto front = clickFrom ({ 0.0f, 0.0f }, 10, 128);
    const auto ref = reference (1.0, 128);

    // A cardioid's pickup towards the click: 1 facing it, 0.5 at 90 degrees, 0 behind.
    const auto heard = [&] (float aim, float pattern)
    {
        // Two mics, the one measured on lane 0 and an omni on lane 1, 1 ms later so the
        // two never cancel: the scale the lanes share then never depends on what the
        // measured mic picks up enough to matter, and the omni is the yardstick.
        auto omni = micAimed (0.0f, 0.0f, 1);
        omni.delayMs = 1.0f;
        const std::vector<VirtualMic> mics { micAimed (aim, pattern, 0), omni };
        const auto spot = spotMics (front, rate, mics, 0, ref);
        const auto yard = spotMics (front, rate, mics, 1, ref);
        return spot.responses.paths[P::leftToLeft][10] / yard.responses.paths[P::leftToLeft][10 + 48];
    };

    CHECK (heard (0.0f, 0.5f) == Catch::Approx (1.0).margin (1e-5));
    CHECK (heard (90.0f, 0.5f) == Catch::Approx (0.5).margin (1e-5));
    CHECK (heard (-90.0f, 0.5f) == Catch::Approx (0.5).margin (1e-5));
    CHECK (heard (180.0f, 0.5f) == Catch::Approx (0.0).margin (1e-5));

    // A figure-8 side on hears nothing; turned away, it hears the click upside down.
    CHECK (heard (90.0f, 1.0f) == Catch::Approx (0.0).margin (1e-5));
    CHECK (heard (180.0f, 1.0f) == Catch::Approx (-1.0).margin (1e-5));

    // Left is left: a click from the right reaches a mic aimed right, and one aimed
    // left hears it upside down (the second 1 ms later, so they never cancel).
    const auto right = clickFrom ({ 90.0f, 0.0f }, 10, 128);
    auto leftward = micAimed (-90.0f, 1.0f, 1);
    leftward.delayMs = 1.0f;
    const std::vector<VirtualMic> pair { micAimed (90.0f, 1.0f, 0), leftward };
    CHECK (spotMics (right, rate, pair, 0, ref).responses.paths[P::leftToLeft][10] > 0.0f);
    CHECK (spotMics (right, rate, pair, 1, ref).responses.paths[P::leftToLeft][10 + 48] < 0.0f);

    // Up is up: a figure-8 aimed at a click from above hears it as an omni does.
    const auto above = clickFrom ({ 0.0f, 90.0f }, 10, 128);
    auto up = micAimed (0.0f, 1.0f, 0);
    up.elevationDegrees = 90.0f;
    auto omni = micAimed (0.0f, 0.0f, 1);
    omni.delayMs = 1.0f;
    const std::vector<VirtualMic> tilted { up, omni };
    CHECK (spotMics (above, rate, tilted, 0, ref).responses.paths[P::leftToLeft][10]
           == Catch::Approx (spotMics (above, rate, tilted, 1, ref).responses.paths[P::leftToLeft][10 + 48]).margin (1e-5));
}

TEST_CASE ("Mics at the captured spot together play at the main pair's level, and each lane its share", "[spotmics]")
{
    const auto room = diffuseRoom();
    const auto ref = reference (3.0);
    const std::vector<VirtualMic> mics { micAimed (-60.0f, 0.5f, -1), micAimed (60.0f, 0.5f, -1), micAimed (180.0f, 0.0f, 2) };

    const auto main = spotMics (room, rate, mics, -1, ref);
    const auto lane = spotMics (room, rate, mics, 2, ref);
    const auto empty = spotMics (room, rate, mics, 0, ref);

    CHECK (empty.share == 0.0);
    CHECK (energy (empty.responses) == 0.0);

    // The lanes add up, sample by sample as they do at the outputs, to the main
    // pair's energy; each lane's share is its own energy's part of that.
    ImpulseResponseSet sum = main.responses;

    for (std::size_t p = 0; p < 4; ++p)
        for (std::size_t n = 0; n < sum.paths[p].size(); ++n)
            sum.paths[p][n] += lane.responses.paths[p][n];

    CHECK (energy (sum) == Catch::Approx (3.0).epsilon (1e-6));
    CHECK (energy (main.responses) == Catch::Approx (3.0 * main.share).epsilon (1e-6));
    CHECK (energy (lane.responses) == Catch::Approx (3.0 * lane.share).epsilon (1e-6));

    // One source: both inputs feed each output alike.
    CHECK (main.responses.paths[P::leftToLeft] == main.responses.paths[P::rightToLeft]);
    CHECK (main.responses.paths[P::leftToRight] == main.responses.paths[P::rightToRight]);
}

TEST_CASE ("A mic at the captured spot pans, waits and turns over as it asks", "[spotmics]")
{
    const auto front = clickFrom ({ 0.0f, 0.0f }, 10, 4000);
    const auto ref = reference (1.0, 4000);

    auto left = micAimed (0.0f, 0.0f);
    left.pan = -1.0f;
    const auto panned = spotMics (front, rate, { left }, -1, ref).responses;
    CHECK (energy (panned.paths[P::leftToRight]) == Catch::Approx (0.0).margin (1e-12));
    CHECK (energy (panned.paths[P::leftToLeft]) > 0.0);

    auto late = micAimed (0.0f, 0.0f);
    late.delayMs = 10.0f;
    late.invert = true;
    const auto delayed = spotMics (front, rate, { late }, -1, ref).responses;
    const auto at = static_cast<std::size_t> (10 + 480);
    CHECK (delayed.paths[P::leftToLeft][10] == 0.0f);
    CHECK (delayed.paths[P::leftToLeft][at] < 0.0f);

    // Values a damaged session could hold play as an omni, in the middle, at once.
    auto broken = micAimed (NAN, NAN);
    broken.pan = NAN;
    broken.delayMs = NAN;
    broken.elevationDegrees = INFINITY;
    const auto safe = spotMics (front, rate, { broken }, -1, ref).responses;

    for (const auto& p : safe.paths)
        for (auto v : p)
            REQUIRE (std::isfinite (v));

    CHECK (safe.paths[P::leftToLeft][10] == Catch::Approx (safe.paths[P::leftToRight][10]));
}

TEST_CASE ("A recorded room plays its main pair unless it has its B-format capture and mics", "[spotmics]")
{
    const auto room = diffuseRoom();
    const auto stereo = prepareAmbisonicResponse (room, rate, "room", AmbisonicFormat::ambiX);

    ImpulseResponseRequest request;
    request.sampleRate = rate;
    request.recorded = stereo;
    const auto plain = renderImpulseResponse (request);

    // Mics alone change nothing in a recorded room: old sessions sound the same.
    request.mics = { micAimed (180.0f, 0.5f) };
    CHECK_FALSE (playsMics (request));
    CHECK (renderImpulseResponse (request).paths == plain.paths);

    // The capture alone, without mics, changes nothing either.
    request.mics.clear();
    request.spatial = prepareAmbisonicResponse (room, rate, "room capture", AmbisonicFormat::ambiX);
    CHECK_FALSE (playsMics (request));
    CHECK (renderImpulseResponse (request).paths == plain.paths);

    // With both, the mics play: one facing away from the stage hears less of the
    // direct sound than the main pair does, at about the same overall level.
    request.mics = { micAimed (180.0f, 0.5f) };
    REQUIRE (playsMics (request));
    const auto away = renderImpulseResponse (request);
    CHECK (away.paths != plain.paths);
    CHECK (energy (away) == Catch::Approx (energy (plain)).epsilon (0.05));

    const auto peak = [] (const ImpulseResponseSet& set)
    {
        float m = 0.0f;

        for (auto v : set.paths[P::leftToLeft])
            m = std::max (m, std::abs (v));

        return m;
    };

    CHECK (peak (away) < 0.5f * peak (plain));

    // An algorithm never plays mics.
    request.algorithmic = true;
    CHECK_FALSE (playsMics (request));
}

TEST_CASE ("A room recorded with a source on each side plays each input through its own capture", "[spotmics]")
{
    // The left source's capture has its click from the left at 10 samples, the right
    // source's from the right at 30, so each input's path tells which capture it came from.
    auto both = clickFrom (Speaker { -90.0f, 0.0f }, 10);
    const auto right = clickFrom (Speaker { 90.0f, 0.0f }, 30);
    both.insert (both.end(), right.begin(), right.end());
    REQUIRE (both.size() == 8);

    // A figure-eight facing left, panned centre.
    const auto spot = spotMics (both, rate, { micAimed (-90.0f, 1.0f) }, -1, reference (1.0));
    REQUIRE (spot.share == Catch::Approx (1.0));
    CHECK (energy (spot.responses) == Catch::Approx (1.0).epsilon (1.0e-4));

    for (auto p : { P::leftToLeft, P::leftToRight })
    {
        CHECK (spot.responses.paths[p][10] > 0.0f); // the left source, heard from the left
        CHECK (spot.responses.paths[p][30] == 0.0f);
    }

    for (auto p : { P::rightToLeft, P::rightToRight })
    {
        CHECK (spot.responses.paths[p][10] == 0.0f);
        CHECK (spot.responses.paths[p][30] < 0.0f); // the right source, on the mic's back
    }

    // Prepared, the capture keeps all eight channels and its main pair is true stereo.
    std::vector<std::vector<float>> long8;

    for (auto& c : both)
    {
        auto x = c;
        x.resize (4800, 0.0f);
        long8.push_back (std::move (x));
    }

    const auto prepared = prepareSpotCapture (long8, rate, "two sources");
    CHECK (prepared->ambisonic);
    CHECK (prepared->speakers.size() == 8);
    CHECK (prepared->responses.paths[P::leftToLeft] != prepared->responses.paths[P::rightToLeft]);
    CHECK_THROWS_AS (prepareSpotCapture (std::vector<std::vector<float>> (5, std::vector<float> (4800, 0.1f)), rate, "five"), std::invalid_argument);
}

TEST_CASE ("Mics at the captured spot that nearly cancel each other never make a lane louder than the main pair", "[spotmics]")
{
    // A group's mic and its twin in the main mix, the twin's polarity turned over and
    // panned a touch: together they almost cancel. Brought up to the main pair's level as
    // a whole, each one alone (the lane, or the main mix if the group is muted) would be
    // enormous. Each may be at most a few times the main pair's level.
    const auto room = diffuseRoom();
    const auto ref = reference (3.0);
    auto twin = micAimed (0.0f, 0.0f, -1);
    twin.invert = true;
    twin.pan = 0.01f;
    const std::vector<VirtualMic> mics { micAimed (0.0f, 0.0f, 0), twin };

    const auto lane = spotMics (room, rate, mics, 0, ref);
    const auto main = spotMics (room, rate, mics, -1, ref);

    CHECK (energy (lane.responses) <= 3.0 * 16.0);
    CHECK (energy (main.responses) <= 3.0 * 16.0);

    // The share, which sets the shaped lane's level, says the same.
    CHECK (lane.share <= 16.0);
    CHECK (energy (lane.responses) == Catch::Approx (3.0 * lane.share).epsilon (1e-6));
}
