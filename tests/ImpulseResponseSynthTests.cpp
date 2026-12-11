#include <drenched/Biquad.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/Spaces.h>

#include "TestHelpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

using namespace drenched;
using testing::measureRt60;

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

    double energy (const std::vector<float>& x, std::size_t from = 0, std::size_t to = SIZE_MAX)
    {
        double e = 0.0;
        const auto end = std::min (to, x.size());
        for (auto it = x.begin() + static_cast<std::ptrdiff_t> (std::min (from, end)); it != x.begin() + static_cast<std::ptrdiff_t> (end); ++it)
            e += static_cast<double> (*it) * *it;
        return e;
    }
}

TEST_CASE ("Each band decays at the RT60 the decay graph asks for", "[irsynth]")
{
    const auto space = GENERATE (0, 1, 2, 3);
    const auto request = requestFor (space);
    const auto ir = synthesiseImpulseResponse (request);

    for (std::size_t band = 1; band < 8; ++band)
    {
        const auto target = request.decaySeconds[band];
        const auto measured = measureRt60 (ir.paths[ImpulseResponseSet::leftToLeft], request.sampleRate, decayBandCentres[band]);

        INFO (bundledSpaces[static_cast<std::size_t> (space)].name << ", " << decayBandCentres[band] << " Hz: target "
                                                                 << target << " s, measured " << measured << " s");
        REQUIRE (std::abs (measured - target) <= 0.2 * target);
    }
}

TEST_CASE ("Editing one band changes that band's decay only", "[irsynth]")
{
    auto request = requestFor (0);
    request.decaySeconds[6] = 4.0f; // 4 kHz much longer

    const auto ir = synthesiseImpulseResponse (request);
    const auto& path = ir.paths[ImpulseResponseSet::rightToRight];

    REQUIRE (std::abs (measureRt60 (path, request.sampleRate, 4000.0) - 4.0) <= 0.8);
    REQUIRE (std::abs (measureRt60 (path, request.sampleRate, 500.0) - request.decaySeconds[3]) <= 0.2 * request.decaySeconds[3]);
}

TEST_CASE ("The response is deterministic and the four paths are decorrelated", "[irsynth]")
{
    const auto request = requestFor (1);
    const auto a = synthesiseImpulseResponse (request);
    const auto b = synthesiseImpulseResponse (request);

    for (std::size_t p = 0; p < 4; ++p)
        REQUIRE (a.paths[p] == b.paths[p]);

    // Correlation of the left and right tails, after the early part.
    const auto& l = a.paths[ImpulseResponseSet::leftToLeft];
    const auto& r = a.paths[ImpulseResponseSet::leftToRight];
    const auto start = static_cast<std::size_t> (0.3 * request.sampleRate);
    double lr = 0.0, ll = 0.0, rr = 0.0;

    for (std::size_t n = start; n < l.size(); ++n)
    {
        lr += static_cast<double> (l[n]) * r[n];
        ll += static_cast<double> (l[n]) * l[n];
        rr += static_cast<double> (r[n]) * r[n];
    }

    REQUIRE (std::abs (lr / std::sqrt (ll * rr)) < 0.1);
}

TEST_CASE ("Another noise seed gives the same room with a diffuse field of its own", "[irsynth][morph]")
{
    auto request = requestFor (0);
    const auto usual = synthesiseImpulseResponse (request);
    request.noiseSeed = 0x4D6F7270682D3031ull;
    const auto own = synthesiseImpulseResponse (request);

    for (std::size_t p = 0; p < 4; ++p)
    {
        const auto& a = usual.paths[p];
        const auto& b = own.paths[p];
        REQUIRE (a.size() == b.size());

        // The same decay, band for band, and the same level...
        CHECK (measureRt60 (b, request.sampleRate, 1000.0) == Catch::Approx (measureRt60 (a, request.sampleRate, 1000.0)).epsilon (0.08));
        CHECK (10.0 * std::log10 (energy (b) / energy (a)) == Catch::Approx (0.0).margin (0.5));

        // ...but past the direct sound and the first reflections, which the room's shape
        // fixes, the two tails hardly correlate, so played together they add up in power.
        const auto late = static_cast<std::size_t> (0.1 * request.sampleRate);
        double ab = 0.0;

        for (std::size_t n = late; n < a.size(); ++n)
            ab += static_cast<double> (a[n]) * b[n];

        CHECK (std::abs (ab / std::sqrt (energy (a, late) * energy (b, late))) < 0.1);
    }

    // 0 is the noise every earlier version made.
    CHECK (ImpulseResponseRequest {}.noiseSeed == 0);
}

TEST_CASE ("Level is normalised, so every space plays at a similar loudness", "[irsynth]")
{
    const auto space = GENERATE (0, 1, 2, 3);
    const auto ir = synthesiseImpulseResponse (requestFor (space));

    double total = 0.0;
    for (const auto& p : ir.paths)
        total += energy (p);

    REQUIRE (std::abs (total - 1.0) < 1.0e-3);

    for (const auto& p : ir.paths)
        REQUIRE (p.size() == ir.length());
}

TEST_CASE ("Moving the listener away makes the sound more reverberant", "[irsynth]")
{
    auto near = requestFor (0);
    near.distancePercent = 0.0f;
    auto far = near;
    far.distancePercent = 100.0f;

    const auto directToReverberant = [] (const ImpulseResponseSet& ir)
    {
        const auto& p = ir.paths[ImpulseResponseSet::leftToLeft];
        const auto edge = static_cast<std::size_t> (0.004 * ir.sampleRate); // direct sound sits at 1 ms
        return energy (p, 0, edge) / energy (p, edge);
    };

    REQUIRE (directToReverberant (synthesiseImpulseResponse (near)) > 4.0 * directToReverberant (synthesiseImpulseResponse (far)));
}

TEST_CASE ("Early/Late moves energy between the reflections and the tail", "[irsynth]")
{
    auto early = requestFor (0);
    early.earlyLatePercent = 10.0f;
    auto late = early;
    late.earlyLatePercent = 90.0f;

    const auto tailShare = [] (const ImpulseResponseSet& ir)
    {
        const auto& p = ir.paths[ImpulseResponseSet::rightToLeft];
        const auto edge = static_cast<std::size_t> (0.3 * ir.sampleRate);
        return energy (p, edge) / energy (p);
    };

    REQUIRE (tailShare (synthesiseImpulseResponse (late)) > 1.5 * tailShare (synthesiseImpulseResponse (early)));
}

TEST_CASE ("The response starts with the direct sound and ends near silence", "[irsynth]")
{
    const auto request = requestFor (3, 44100.0);
    const auto ir = synthesiseImpulseResponse (request);
    const auto& p = ir.paths[ImpulseResponseSet::leftToLeft];

    const auto loudest = std::distance (p.begin(), std::max_element (p.begin(), p.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }));
    REQUIRE (loudest < static_cast<long> (0.004 * request.sampleRate));

    const auto slowest = *std::max_element (request.decaySeconds.begin(), request.decaySeconds.end());
    REQUIRE (static_cast<double> (ir.length()) / request.sampleRate >= slowest);
    REQUIRE (std::abs (p.back()) < 1.0e-5f);
}

TEST_CASE ("Listener distance matches the interface's metres", "[irsynth]")
{
    // Grand Hall, 42 m deep: 1.5 m at the front, 35.7 m at the back.
    REQUIRE (std::abs (listenerDistanceMetres (0, 100.0f, 0.0f) - 1.5f) < 1.0e-4f);
    REQUIRE (std::abs (listenerDistanceMetres (0, 100.0f, 100.0f) - 35.7f) < 1.0e-3f);
    REQUIRE (std::abs (listenerDistanceMetres (0, 100.0f, 40.0f) - 15.18f) < 1.0e-2f);
}

TEST_CASE ("Moving the source across the stage moves its direct sound and early reflections", "[irsynth]")
{
    // Early energy reaching each ear, from both sources, in the first 20 ms.
    auto leftOverRight = [] (float sourceX)
    {
        auto request = requestFor (0);
        request.sourceX = sourceX;
        const auto ir = synthesiseImpulseResponse (request);
        const auto early = static_cast<std::size_t> (0.02 * request.sampleRate);
        const auto left = energy (ir.paths[ImpulseResponseSet::leftToLeft], 0, early) + energy (ir.paths[ImpulseResponseSet::rightToLeft], 0, early);
        const auto right = energy (ir.paths[ImpulseResponseSet::leftToRight], 0, early) + energy (ir.paths[ImpulseResponseSet::rightToRight], 0, early);
        return 10.0 * std::log10 (left / right);
    };

    const auto toLeft = leftOverRight (0.15f), centre = leftOverRight (0.5f), toRight = leftOverRight (0.85f);
    INFO ("left over right: " << toLeft << " dB to the left, " << centre << " dB centred, " << toRight << " dB to the right");
    CHECK (std::abs (centre) < 0.5);
    CHECK (toLeft > centre + 1.0);
    CHECK (toRight < centre - 1.0);

    // The centre is where earlier versions put the source.
    auto request = requestFor (0);
    const auto before = synthesiseImpulseResponse (request);
    request.sourceX = 0.5f;
    CHECK (synthesiseImpulseResponse (request).paths == before.paths);

    // Pushed against a wall, the source stays inside the room.
    request.sourceX = 0.0f;
    const auto atWall = synthesiseImpulseResponse (request);
    for (const auto& path : atWall.paths)
        CHECK (std::all_of (path.begin(), path.end(), [] (float v) { return std::isfinite (v); }));
}

TEST_CASE ("Left and right outputs decay at their own curves", "[irsynth][channels]")
{
    auto request = requestFor (0);
    const auto linked = synthesiseImpulseResponse (request);

    // The same curve given for the right plays exactly as one linked curve.
    request.rightDecaySeconds = request.decaySeconds;
    const auto same = synthesiseImpulseResponse (request);

    for (std::size_t p = 0; p < 4; ++p)
        REQUIRE (same.paths[p] == linked.paths[p]);

    // A right side half as long, a left side unchanged.
    for (auto& d : request.rightDecaySeconds)
        d *= 0.5f;

    const auto split = synthesiseImpulseResponse (request);

    for (std::size_t band : { 2u, 4u, 6u })
    {
        const auto f = decayBandCentres[band];
        const auto wantedLeft = request.decaySeconds[band], wantedRight = request.rightDecaySeconds[band];

        for (const auto p : { ImpulseResponseSet::leftToLeft, ImpulseResponseSet::rightToLeft })
        {
            const auto rt = measureRt60 (split.paths[p], request.sampleRate, f);
            INFO (f << " Hz, left output path " << p << ": " << rt << " s, wanted " << wantedLeft << " s");
            CHECK (std::abs (rt - wantedLeft) <= 0.2 * wantedLeft);
        }

        for (const auto p : { ImpulseResponseSet::leftToRight, ImpulseResponseSet::rightToRight })
        {
            const auto rt = measureRt60 (split.paths[p], request.sampleRate, f);
            INFO (f << " Hz, right output path " << p << ": " << rt << " s, wanted " << wantedRight << " s");
            CHECK (std::abs (rt - wantedRight) <= 0.2 * wantedRight);
        }
    }
}

TEST_CASE ("A centred output decays at the mean rate of the two sides", "[irsynth][channels]")
{
    auto request = requestFor (0);
    request.decaySeconds.fill (2.0f);
    request.rightDecaySeconds.fill (1.0f);

    // 30 dB/s on the left and 60 dB/s on the right meet at 45 dB/s: 1.33 s.
    const auto centre = decayFor (request, 0.5);
    CHECK (std::abs (centre[4] - 4.0 / 3.0) < 1.0e-6);
    CHECK (decayFor (request, 0.0)[4] == 2.0);
    CHECK (decayFor (request, 1.0)[4] == 1.0);

    // Without a right-hand curve every output plays the one curve.
    request.rightDecaySeconds = {};
    CHECK (decayFor (request, 1.0)[4] == 2.0);
}

TEST_CASE ("A described room plays its own size", "[irsynth][describe]")
{
    // The bundled space's own sides, asked for as a described room, are the same room:
    // the response is bit-identical, so sessions before described rooms play as they did.
    const auto space = bundledSpaces[3];
    auto plain = requestFor (3);
    auto same = plain;
    same.roomMetres = { space.width, space.depth, space.height };
    REQUIRE (synthesiseImpulseResponse (plain).paths[0] == synthesiseImpulseResponse (same).paths[0]);

    const auto metres = roomMetresOf (same);
    REQUIRE (metres.width == Catch::Approx (space.width));
    REQUIRE (metres.depth == Catch::Approx (space.depth));

    // Size scales a described room as it does a bundled one.
    same.sizePercent = 150.0f;
    REQUIRE (roomMetresOf (same).height == Catch::Approx (space.height * 1.5f));

    // A tiny room has its walls closer: its early reflections arrive sooner, so more of
    // the response's first 10 ms is reflection, and its distance range is shorter.
    auto tiny = plain;
    tiny.roomMetres = { 2.2f, 2.6f, 2.4f };
    tiny.decaySeconds.fill (0.8f);
    auto big = tiny;
    big.roomMetres = { 20.0f, 30.0f, 10.0f };
    REQUIRE (listenerDistanceMetres (tiny) < listenerDistanceMetres (big));
    REQUIRE (synthesiseImpulseResponse (tiny).paths[0] != synthesiseImpulseResponse (big).paths[0]);

    // Nonsense sides (a damaged session) fall back to the bundled space.
    auto broken = plain;
    broken.roomMetres = { -1.0f, 0.0f, std::numeric_limits<float>::quiet_NaN() };
    REQUIRE (synthesiseImpulseResponse (broken).paths[0] == synthesiseImpulseResponse (plain).paths[0]);
}

TEST_CASE ("In a room too small for the usual margins, the sources and the listener stay inside it", "[irsynth][describe]")
{
    // The sources keep clear of the side walls and the listener of the stage and the back
    // wall. A described room can be as small as 60 cm, and half that at the smallest Size,
    // too small for those margins: the stage and the listener then share what room there
    // is, rather than standing outside the walls.
    for (const auto width : { 0.6f, 1.0f, 1.19f, 2.0f, 8.0f })
    {
        for (const auto depth : { 0.6f, 1.1f, 1.29f, 2.2f, 12.0f })
        {
            for (const auto size : { 50.0f, 100.0f, 150.0f })
            {
                for (const auto across : { 0.0f, 0.5f, 1.0f })
                {
                    for (const auto distance : { 0.0f, 100.0f })
                    {
                        auto request = requestFor (0);
                        request.roomMetres = { width, depth, 2.4f };
                        request.sizePercent = size;
                        request.sourceX = request.listenerX = across;
                        request.distancePercent = distance;

                        const auto [W, D, H] = roomMetresOf (request);
                        const auto positions = listeningPositionsOf (request);
                        const auto inside = [&] (const ListeningPositions::Point& p)
                        {
                            return p.x >= 0.0 && p.x <= W && p.y >= 0.0 && p.y <= D && p.z >= 0.0 && p.z <= H;
                        };

                        INFO (W << " x " << D << " x " << H << " m, across " << across << ", distance " << distance);

                        for (const auto& p : positions.sources)
                            CHECK (inside (p));

                        for (const auto& p : positions.receivers)
                            CHECK (inside (p));

                        // The listener faces the stage from further down the room.
                        CHECK (positions.receivers[0].y > positions.sources[0].y);
                    }
                }
            }
        }
    }

    // The smallest room of all still plays a finite response.
    auto request = requestFor (0);
    request.roomMetres = { 0.6f, 0.6f, 0.6f };
    request.sizePercent = 50.0f;
    const auto response = synthesiseImpulseResponse (request);
    REQUIRE (response.length() > 0);

    for (const auto& path : response.paths)
        CHECK (std::all_of (path.begin(), path.end(), [] (float x) { return std::isfinite (x); }));
}
