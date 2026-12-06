#include <drenched/ImpulseResponseSynth.h>
#include <drenched/MicRig.h>
#include <drenched/Spaces.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace drenched;

namespace
{
    // A short room keeps the tests quick.
    ImpulseResponseRequest roomRequest()
    {
        ImpulseResponseRequest r;
        r.sampleRate = 48000.0;
        r.space = 0;
        r.decaySeconds.fill (0.6f);
        return r;
    }

    VirtualMic omniOnMain (float pan, const char* id)
    {
        VirtualMic m;
        m.onMain = true;
        m.pan = pan;
        m.pattern = 0.0f;
        m.seed = micSeed (id);
        return m;
    }

    double energy (const std::vector<float>& x)
    {
        double e = 0.0;

        for (const auto v : x)
            e += static_cast<double> (v) * v;

        return e;
    }

    double totalEnergy (const ImpulseResponseSet& set)
    {
        double e = 0.0;

        for (const auto& p : set.paths)
            e += energy (p);

        return e;
    }

    // A mic straight down the room from the left source, `metres` away.
    VirtualMic inFrontOfLeftSource (const ImpulseResponseRequest& r, double metres, float azimuth, float pattern)
    {
        const auto s = listeningPositionsOf (r).sources[0];
        VirtualMic m;
        m.position = { static_cast<float> (s.x), static_cast<float> (s.y + metres), static_cast<float> (s.z) };
        m.azimuthDegrees = azimuth;
        m.pattern = pattern;
        m.pan = -1.0f;
        m.seed = micSeed ("front");
        return m;
    }

    // The largest-magnitude sample within a millisecond of the first arrival.
    float directSample (const std::vector<float>& path)
    {
        std::size_t first = 0;
        const auto peak = *std::max_element (path.begin(), path.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); });

        while (first < path.size() && std::abs (path[first]) < 1.0e-3f * std::abs (peak))
            ++first;

        auto best = 0.0f;

        for (auto n = first; n < std::min (path.size(), first + 48); ++n)
            if (std::abs (path[n]) > std::abs (best))
                best = path[n];

        return best;
    }

    std::size_t onset (const std::vector<float>& path, float threshold)
    {
        for (std::size_t n = 0; n < path.size(); ++n)
            if (std::abs (path[n]) > threshold)
                return n;

        return path.size();
    }
}

TEST_CASE ("A mic's seed comes from its id and never changes", "[mics]")
{
    // FNV-1a 64 of "a", as published.
    STATIC_REQUIRE (micSeed ("a") == 0xaf63dc4c8601ec8cull);
    STATIC_REQUIRE (micSeed ("") == 0xcbf29ce484222325ull);
    REQUIRE (micSeed ("room-l") != micSeed ("room-r"));
}

TEST_CASE ("A mic hears in its pattern, aimed where it is turned", "[mics]")
{
    VirtualMic m;
    m.pattern = 0.5f; // cardioid facing the stage

    REQUIRE (micDirectivity (m, { 0.0, -1.0, 0.0 }) == Catch::Approx (1.0f));
    REQUIRE (micDirectivity (m, { 0.0, 1.0, 0.0 }) == Catch::Approx (0.0f).margin (1e-6));
    REQUIRE (micDirectivity (m, { 1.0, 0.0, 0.0 }) == Catch::Approx (0.5f));

    m.pattern = 1.0f;
    m.azimuthDegrees = 90.0f; // a figure-8 facing the right-hand wall
    REQUIRE (micDirectivity (m, { 1.0, 0.0, 0.0 }) == Catch::Approx (1.0f));
    REQUIRE (micDirectivity (m, { -1.0, 0.0, 0.0 }) == Catch::Approx (-1.0f));
    REQUIRE (micDirectivity (m, { 0.0, -1.0, 0.0 }) == Catch::Approx (0.0f).margin (1e-6));

    m.elevationDegrees = 90.0f;
    REQUIRE (micDirectivity (m, { 0.0, 0.0, 1.0 }) == Catch::Approx (1.0f));

    m.pattern = std::numeric_limits<float>::quiet_NaN();
    m.azimuthDegrees = std::numeric_limits<float>::infinity();
    REQUIRE (std::isfinite (micDirectivity (m, { 0.0, -1.0, 0.0 })));
}

TEST_CASE ("Mics play only in modelled rooms", "[mics]")
{
    auto r = roomRequest();
    REQUIRE_FALSE (playsMics (r));

    r.mics.push_back (omniOnMain (0.0f, "a"));
    REQUIRE (playsMics (r));

    r.algorithmic = true;
    REQUIRE_FALSE (playsMics (r));
}

TEST_CASE ("A pair of omnis where the main pair stands plays about as loud as the room without mics", "[mics]")
{
    auto r = roomRequest();
    const auto legacy = totalEnergy (synthesiseImpulseResponse (r));

    r.mics = { omniOnMain (-1.0f, "l"), omniOnMain (1.0f, "r") };
    const auto pair = synthesiseImpulseResponse (r);
    const auto ratioDb = 10.0 * std::log10 (totalEnergy (pair) / legacy);

    CHECK (std::abs (ratioDb) < 2.0);

    // Hard left reaches only the left output, hard right only the right.
    for (const auto path : { ImpulseResponseSet::leftToLeft, ImpulseResponseSet::rightToRight })
        REQUIRE (energy (pair.paths[static_cast<std::size_t> (path)]) > 0.0);

    r.mics = { omniOnMain (-1.0f, "l") };
    const auto left = synthesiseImpulseResponse (r);
    REQUIRE (energy (left.paths[ImpulseResponseSet::leftToRight]) < 1.0e-20 * energy (left.paths[ImpulseResponseSet::leftToLeft]));
}

TEST_CASE ("A directional mic turned away from the source hardly hears its direct sound", "[mics]")
{
    auto r = roomRequest();
    const auto facing = [&] (float azimuth, float pattern)
    {
        r.mics = { inFrontOfLeftSource (r, 3.0, azimuth, pattern) };
        return directSample (synthesiseImpulseResponse (r).paths[ImpulseResponseSet::leftToLeft]);
    };

    const auto omni = facing (0.0f, 0.0f);
    const auto cardioid = facing (0.0f, 0.5f);
    const auto turnedAway = facing (180.0f, 0.5f);
    const auto eightBehind = facing (180.0f, 1.0f);

    REQUIRE (omni > 0.0f);
    CHECK (cardioid == Catch::Approx (omni).epsilon (0.05));
    CHECK (std::abs (turnedAway) < 0.1f * omni);

    // The back of a figure-8 hears it just as loud, opposite in polarity.
    CHECK (eightBehind == Catch::Approx (-omni).epsilon (0.05));
}

TEST_CASE ("Inverting a mic's polarity negates everything it hears", "[mics]")
{
    auto r = roomRequest();
    r.mics = { inFrontOfLeftSource (r, 4.0, 20.0f, 0.3f) };
    const auto plain = synthesiseImpulseResponse (r);

    r.mics[0].invert = true;
    const auto inverted = synthesiseImpulseResponse (r);

    for (std::size_t p = 0; p < 4; ++p)
    {
        REQUIRE (plain.paths[p].size() == inverted.paths[p].size());

        for (std::size_t n = 0; n < plain.paths[p].size(); ++n)
            REQUIRE (inverted.paths[p][n] == -plain.paths[p][n]);
    }
}

TEST_CASE ("Mic group lanes add up to the whole rig, with one timing and one level", "[mics]")
{
    auto r = roomRequest();
    auto close = inFrontOfLeftSource (r, 1.5, 0.0f, 0.5f);
    auto room = omniOnMain (1.0f, "room");
    auto far = omniOnMain (-1.0f, "far");
    far.slot = 2;
    room.slot = 0;

    r.mics = { close, room, far };
    const auto whole = [&]
    {
        auto all = r;

        for (auto& m : all.mics)
            m.slot = -1;

        return synthesiseImpulseResponse (all);
    }();

    std::array<std::vector<float>, 4> sum;

    for (auto& p : sum)
        p.assign (whole.length(), 0.0f);

    for (const auto slot : { -1, 0, 2 })
    {
        r.micSlot = slot;
        const auto lane = synthesiseImpulseResponse (r);
        REQUIRE (lane.length() == whole.length());
        REQUIRE (totalEnergy (lane) > 0.0);

        for (std::size_t p = 0; p < 4; ++p)
            for (std::size_t n = 0; n < lane.length(); ++n)
                sum[p][n] += lane.paths[p][n];
    }

    for (std::size_t p = 0; p < 4; ++p)
    {
        double error = 0.0;

        for (std::size_t n = 0; n < whole.length(); ++n)
            error += std::pow (static_cast<double> (sum[p][n]) - whole.paths[p][n], 2.0);

        CHECK (error < 1.0e-10 * std::max (energy (whole.paths[p]), 1.0e-30));
    }

    // A lane nobody is in plays nothing, at the rig's length.
    r.micSlot = 3;
    const auto empty = synthesiseImpulseResponse (r);
    REQUIRE (empty.length() == whole.length());
    REQUIRE (totalEnergy (empty) == 0.0);
}

TEST_CASE ("A mic's delay makes it later than the rest of the rig", "[mics]")
{
    auto r = roomRequest();
    auto near = inFrontOfLeftSource (r, 1.0, 0.0f, 0.0f); // sets time zero
    auto other = inFrontOfLeftSource (r, 3.0, 0.0f, 0.0f);
    other.seed = micSeed ("other");
    other.slot = 0;
    r.micSlot = 0;

    r.mics = { near, other };
    const auto onTime = synthesiseImpulseResponse (r).paths[ImpulseResponseSet::leftToLeft];

    r.mics[1].delayMs = 10.0f;
    const auto later = synthesiseImpulseResponse (r).paths[ImpulseResponseSet::leftToLeft];

    const auto threshold = 1.0e-3f * *std::max_element (onTime.begin(), onTime.end());
    const auto shift = static_cast<long> (onset (later, threshold)) - static_cast<long> (onset (onTime, threshold));
    CHECK (std::abs (shift - 480) <= 2);
}

TEST_CASE ("Every build of a rig is the same, and odd mics are kept in the room", "[mics]")
{
    auto r = roomRequest();
    VirtualMic outside;
    outside.position = { -40.0f, 1.0e6f, std::numeric_limits<float>::quiet_NaN() };
    outside.pan = std::numeric_limits<float>::infinity();
    outside.delayMs = 9000.0f;
    outside.pattern = 7.0f;
    outside.seed = micSeed ("odd");

    r.mics = { outside, omniOnMain (0.0f, "centre") };
    const auto a = synthesiseImpulseResponse (r);
    const auto b = synthesiseImpulseResponse (r);

    REQUIRE (a.paths == b.paths);

    for (const auto& p : a.paths)
        for (const auto v : p)
            REQUIRE (std::isfinite (v));

    REQUIRE (totalEnergy (a) > 0.0);
}
