#include <drenched/ImpulseResponseSynth.h>
#include <drenched/MicRig.h>
#include <drenched/RecordedResponse.h>

#include "TestHelpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace drenched;
using P = ImpulseResponseSet::Path;

namespace
{
    constexpr double rate = 48000.0;

    /** A recorded room's B-format capture: noise decaying over 0.8 s RT60 (the figure-8s
        a third of W's energy, as in a diffuse field) after a direct sound from ahead,
        `sources` times over (one capture per source). */
    std::vector<std::vector<float>> capture (int sources = 1)
    {
        const auto length = static_cast<std::size_t> (1.0 * rate);
        std::vector<std::vector<float>> out;

        for (int s = 0; s < sources; ++s)
        {
            for (std::size_t c = 0; c < 4; ++c)
            {
                const auto noise = testing::noise (length, 301u + static_cast<unsigned> (4 * s) + static_cast<unsigned> (c));
                const auto level = c == 0 ? 0.3f : 0.3f / std::sqrt (3.0f);
                std::vector<float> ch (length, 0.0f);

                for (std::size_t n = 0; n < length; ++n)
                    ch[n] = level * noise[n] * static_cast<float> (std::pow (10.0, -3.0 * static_cast<double> (n) / (0.8 * rate)));

                ch[100] += c == 0 || c == 3 ? 0.9f : 0.0f; // the direct sound, straight ahead
                out.push_back (std::move (ch));
            }
        }

        return out;
    }

    VirtualMic cardioid (int slot, float azimuth = 0.0f)
    {
        VirtualMic m;
        m.azimuthDegrees = azimuth;
        m.pattern = 0.5f;
        m.slot = slot;
        return m;
    }

    /** A spot room with a main-mix mic and a cardioid in mic group 1, its lane playing. */
    ImpulseResponseRequest spotRoom (int sources = 1)
    {
        const auto room = capture (sources);
        ImpulseResponseRequest r;
        r.sampleRate = rate;
        r.recorded = sources == 1 ? prepareAmbisonicResponse (room, rate, "room", AmbisonicFormat::ambiX)
                                  : prepareSpotCapture (room, rate, "room");
        r.spatial = sources == 1 ? prepareAmbisonicResponse (room, rate, "room capture", AmbisonicFormat::ambiX) : r.recorded;
        r.mics = { cardioid (-1), cardioid (0) };
        r.micSlot = 0;
        r.movesAtSpot = true;
        return r;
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

    /** How alike two signals are from `from` on: 1 when one is the other scaled. */
    double correlation (const std::vector<float>& a, const std::vector<float>& b, std::size_t from, std::size_t to)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;

        for (std::size_t n = from; n < std::min ({ to, a.size(), b.size() }); ++n)
        {
            ab += static_cast<double> (a[n]) * b[n];
            aa += static_cast<double> (a[n]) * a[n];
            bb += static_cast<double> (b[n]) * b[n];
        }

        return aa > 0.0 && bb > 0.0 ? ab / std::sqrt (aa * bb) : 0.0;
    }

    std::size_t loudest (const std::vector<float>& x)
    {
        return static_cast<std::size_t> (std::distance (x.begin(), std::max_element (x.begin(), x.end(), [] (float a, float b)
                                                                                                  { return std::abs (a) < std::abs (b); })));
    }

    bool allFinite (const ImpulseResponseSet& set)
    {
        for (const auto& p : set.paths)
            for (auto v : p)
                if (! std::isfinite (v))
                    return false;

        return true;
    }
}

TEST_CASE ("A mic group at a captured spot stays there unless the build lets it move", "[spotmove]")
{
    auto request = spotRoom();
    request.movesAtSpot = false;
    request.laneMoves[0] = { 0.6f, 0.8f, 0.0f };
    const auto asked = renderImpulseResponse (request);

    auto still = request;
    still.laneMoves = {};
    const auto atSpot = renderImpulseResponse (still);

    // Without the switch a move is not heard, exactly as every earlier version played.
    CHECK_FALSE (modelSpotTwin (request).has_value());
    CHECK (asked.paths == atSpot.paths);

    // With it but no move, nothing changes either.
    still.movesAtSpot = true;
    CHECK_FALSE (modelSpotTwin (still).has_value());
    CHECK (renderImpulseResponse (still).paths == atSpot.paths);

    // The main mix never moves, and a turn alone is the turn it always was.
    auto main = request;
    main.movesAtSpot = true;
    main.micSlot = -1;
    CHECK_FALSE (modelSpotTwin (main).has_value());

    auto turned = still;
    turned.laneMoves[0].turnDegrees = 45.0f;
    CHECK_FALSE (modelSpotTwin (turned).has_value());

    // Nor does a modelled room, whose mics move as they always have.
    auto modelled = request;
    modelled.movesAtSpot = true;
    modelled.recorded.reset();
    modelled.spatial.reset();
    CHECK_FALSE (modelSpotTwin (modelled).has_value());
}

TEST_CASE ("A moved mic group keeps the recording's tail and takes its early sound from the room's twin", "[spotmove]")
{
    auto request = spotRoom();
    const auto atSpot = renderImpulseResponse (request);

    request.laneMoves[0] = { 0.0f, 1.0f, 0.0f }; // a metre further from the stage
    const auto twin = modelSpotTwin (request);
    REQUIRE (twin.has_value());
    REQUIRE (twin->crossoverEnd > twin->crossoverStart);

    const auto moved = renderImpulseResponse (request);
    REQUIRE (allFinite (moved));
    REQUIRE (moved.length() == atSpot.length());

    // After the crossover the lane is the recording, only its level changed; before
    // it, the early sound is another one altogether.
    const auto tailFrom = static_cast<std::size_t> ((twin->crossoverEnd + 0.01) * rate);
    const auto earlyTo = static_cast<std::size_t> (twin->crossoverStart * rate);

    for (auto p : { P::leftToLeft, P::rightToRight })
    {
        CHECK (correlation (moved.paths[p], atSpot.paths[p], tailFrom, moved.length()) > 0.9999);
        CHECK (correlation (moved.paths[p], atSpot.paths[p], 0, earlyTo) < 0.9);
    }

    // The lane is still about as loud as the room.
    CHECK (energy (moved) == Catch::Approx (energy (atSpot)).epsilon (0.5));
}

TEST_CASE ("A mic group moved away from the stage hears the direct sound later and quieter", "[spotmove]")
{
    auto request = spotRoom();
    request.laneMoves[0] = { 0.0f, 1.0f, 0.0f };
    const auto away = modelSpotTwin (request);
    request.laneMoves[0] = { 0.0f, -1.0f, 0.0f };
    const auto nearer = modelSpotTwin (request);
    REQUIRE (away.has_value());
    REQUIRE (nearer.has_value());

    const auto& still = away->atSpot.paths[P::leftToLeft];
    const auto& further = away->moved.paths[P::leftToLeft];
    const auto& closer = nearer->moved.paths[P::leftToLeft];

    // The twin's spot hears the same as it does with either move.
    CHECK (away->atSpot.paths == nearer->atSpot.paths);

    // About a metre further: some 2.5 to 3 ms later (the source is off to one side,
    // so a little less than a metre's delay), and quieter.
    const auto delay = static_cast<double> (loudest (further)) - static_cast<double> (loudest (still));
    CHECK (delay > 0.6 / 343.0 * rate);
    CHECK (delay < 1.05 / 343.0 * rate);
    CHECK (std::abs (further[loudest (further)]) < std::abs (still[loudest (still)]));

    // A metre nearer is louder, and starts where the spot does (it can't start earlier).
    CHECK (std::abs (closer[loudest (closer)]) > std::abs (still[loudest (still)]));
    CHECK (loudest (closer) <= loudest (still));
}

TEST_CASE ("However small the move, the twin takes the whole early sound, and a long one stops a metre and a half out", "[spotmove]")
{
    auto request = spotRoom();
    const auto atSpot = renderImpulseResponse (request);

    // A centimetre from the spot: the handover is in time only, so the recording's
    // early sound is not kept at some lower level; it is gone, and the twin's plays.
    request.laneMoves[0] = { 0.0f, 0.01f, 0.0f };
    const auto twin = modelSpotTwin (request);
    REQUIRE (twin.has_value());
    const auto nudged = renderImpulseResponse (request);
    REQUIRE (allFinite (nudged));

    const auto tailFrom = static_cast<std::size_t> ((twin->crossoverEnd + 0.01) * rate);
    const auto earlyTo = static_cast<std::size_t> (twin->crossoverStart * rate);

    for (const auto p : { P::leftToLeft, P::rightToLeft })
    {
        CHECK (correlation (nudged.paths[p], atSpot.paths[p], tailFrom, nudged.length()) > 0.9999);
        CHECK (correlation (nudged.paths[p], atSpot.paths[p], 0, earlyTo) < 0.9);
    }

    // At the spot's level still: the twin takes the recording's early energy.
    CHECK (energy (nudged) == Catch::Approx (energy (atSpot)).epsilon (0.25));

    // Three metres goes a metre and a half, in the same direction.
    request.laneMoves[0] = { 1.8f, 2.4f, 0.0f };
    const auto far = renderImpulseResponse (request);
    request.laneMoves[0] = { 0.9f, 1.2f, 0.0f };
    CHECK (renderImpulseResponse (request).paths == far.paths);
    CHECK (allFinite (far));
}

TEST_CASE ("A mic group moves in a room recorded with a source on each side", "[spotmove]")
{
    auto request = spotRoom (2);
    REQUIRE (request.spatial->speakers.size() == 8);
    const auto atSpot = renderImpulseResponse (request);

    request.laneMoves[0] = { -0.5f, 0.5f, 30.0f };
    const auto twin = modelSpotTwin (request);
    REQUIRE (twin.has_value());

    const auto moved = renderImpulseResponse (request);
    REQUIRE (allFinite (moved));
    CHECK (moved.paths != atSpot.paths);
    CHECK (moved.paths[P::leftToLeft] != moved.paths[P::rightToLeft]);

    // Garbage moves are no move at all.
    request.laneMoves[0] = { std::nanf (""), INFINITY, 0.0f };
    CHECK_FALSE (modelSpotTwin (request).has_value());
    CHECK (renderImpulseResponse (request).paths == atSpot.paths);
}
