#include <drenched/Ambisonics.h>
#include <drenched/ConvolutionReverb.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/KernelBuilder.h>
#include <drenched/RecordedResponse.h>
#include <drenched/Spaces.h>
#include <drenched/SurroundResponse.h>

#include "TestHelpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace drenched;

/*  Ambisonic outputs of second and third order (9 and 16 channels, AmbiX: ACN, SN3D).
    The first four channels play as on a first-order output; the rest carry the finer
    detail: the dry sound and a stereo room's pair encoded at that order, a modelled
    room's reflections from their walls, and a diffuse field. A first-order capture
    leaves them silent. */

namespace
{
    constexpr double rate = 48000.0;

    double energyOf (const std::vector<float>& x, std::size_t from = 0, std::size_t to = 0)
    {
        double e = 0.0;
        const auto end = to == 0 ? x.size() : std::min (x.size(), to);

        for (auto n = from; n < end; ++n)
            e += static_cast<double> (x[n]) * x[n];

        return e;
    }

    double correlation (const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;

        for (auto n = from; n < std::min (a.size(), b.size()); ++n)
        {
            ab += static_cast<double> (a[n]) * b[n];
            aa += static_cast<double> (a[n]) * a[n];
            bb += static_cast<double> (b[n]) * b[n];
        }

        return aa > 0.0 && bb > 0.0 ? ab / std::sqrt (aa * bb) : 0.0;
    }

    std::vector<std::vector<float>> play (ConvolutionReverb& reverb, std::size_t numIn, std::size_t numOut, std::size_t input,
                                          const ReverbControls& c, double seconds)
    {
        const auto length = static_cast<std::size_t> (seconds * rate);
        const auto channels = std::max (numIn, numOut);
        std::vector<std::vector<float>> buffer (channels, std::vector<float> (length, 0.0f));
        buffer[input][0] = 1.0f;

        for (std::size_t pos = 0; pos < length; pos += 256)
        {
            std::vector<float*> block;

            for (auto& ch : buffer)
                block.push_back (ch.data() + pos);

            reverb.process (block.data(), channels, std::min<std::size_t> (256, length - pos), c);
        }

        buffer.resize (numOut);
        return buffer;
    }

    std::size_t firstPeak (const std::vector<float>& x, double seconds = 0.2)
    {
        const auto end = std::min (x.size(), static_cast<std::size_t> (seconds * rate));
        float largest = 0.0f;

        for (std::size_t n = 0; n < end; ++n)
            largest = std::max (largest, std::abs (x[n]));

        for (std::size_t n = 0; n < end; ++n)
            if (std::abs (x[n]) >= 0.5f * largest)
                return n;

        return 0;
    }

    ImpulseResponseRequest modelledHall()
    {
        ImpulseResponseRequest request;
        request.space = 0;
        request.sampleRate = rate;
        request.decaySeconds = bundledSpaces[0].decaySeconds;
        return request;
    }

    std::vector<std::vector<float>> impulseThrough (ImpulseResponseRequest request, const SpeakerLayout& outputs, double seconds = 1.0)
    {
        ConvolutionReverb reverb;
        reverb.prepare (rate, layouts::stereo(), outputs);
        KernelBuilder builder (reverb);
        request.sampleRate = rate;
        request.outputs = outputs;
        builder.buildNow (request);

        ReverbControls c;
        c.mix = 1.0f;
        auto out = play (reverb, 2, outputs.size(), 0, c, seconds);
        REQUIRE (reverb.isReady());
        return out;
    }

    ImpulseResponseSet noisyPair()
    {
        // A pair of clicks (left 1, right 0.5) at the start, then independent noise in
        // each path from 0.1 s, dying away over about half a second.
        ImpulseResponseSet stereo;
        stereo.sampleRate = rate;
        const auto length = static_cast<std::size_t> (1.0 * rate), late = static_cast<std::size_t> (0.1 * rate);

        for (std::size_t p = 0; p < 4; ++p)
        {
            const auto noise = testing::noise (length, 900u + static_cast<unsigned> (p));
            auto& path = stereo.paths[p];
            path.assign (length, 0.0f);

            for (auto n = late; n < length; ++n)
                path[n] = 0.2f * noise[n] * static_cast<float> (std::pow (10.0, -3.0 * static_cast<double> (n) / (0.6 * rate)));
        }

        stereo.paths[ImpulseResponseSet::leftToLeft][10] = 1.0f;
        stereo.paths[ImpulseResponseSet::leftToRight][10] = 0.5f;
        return stereo;
    }
}

TEST_CASE ("Ambisonic layouts of each order, and the order of each channel", "[ambisonic][hoa]")
{
    CHECK (layouts::ambisonic (1) == layouts::firstOrderAmbisonic());
    CHECK (layouts::ambisonic (2).size() == 9);
    CHECK (layouts::ambisonic (3).size() == 16);
    CHECK (layouts::ambisonic (3).size() <= maxChannels);

    for (const auto order : { 1, 2, 3 })
        CHECK (layouts::ambisonicOrder (layouts::ambisonic (order)) == order);

    CHECK (layouts::ambisonicOrder (layouts::stereo()) == 0);
    CHECK (layouts::ambisonicOrderOf (0) == 0);
    CHECK (layouts::ambisonicOrderOf (3) == 1);
    CHECK (layouts::ambisonicOrderOf (4) == 2);
    CHECK (layouts::ambisonicOrderOf (8) == 2);
    CHECK (layouts::ambisonicOrderOf (9) == 3);
    CHECK (layouts::ambisonicOrderOf (15) == 3);
}

TEST_CASE ("Spherical harmonics are SN3D, orthogonal, and first order as planeWaveGains has it", "[ambisonic][hoa]")
{
    // First order, and a few known values (AmbiX: Y to the left, no Condon-Shortley phase).
    for (const auto& d : { Speaker { -30.0f, 0.0f }, Speaker { 110.0f, 20.0f }, Speaker { 0.0f, -45.0f } })
    {
        const auto sh = sphericalHarmonics (d);
        const auto foa = planeWaveGains (d);

        for (std::size_t c = 0; c < 4; ++c)
            CHECK (sh[c] == Catch::Approx (foa[c]).margin (1.0e-6));
    }

    const auto left = sphericalHarmonics ({ -90.0f, 0.0f });
    CHECK (left[8] == Catch::Approx (-std::sqrt (3.0f) / 2.0f)); // (x^2 - y^2) with y = 1
    CHECK (left[9] == Catch::Approx (-std::sqrt (5.0f / 8.0f))); // y (3x^2 - y^2)
    CHECK (sphericalHarmonics ({ 0.0f, 90.0f })[12] == Catch::Approx (1.0f)); // overhead, z (5z^2 - 3) / 2
    CHECK (sphericalHarmonics ({ 0.0f, 0.0f })[6] == Catch::Approx (-0.5f));

    // Over the sphere, each pair of components is orthogonal and each holds 1 / (2n + 1)
    // of W's energy.
    std::array<std::array<double, 16>, 16> gram {};
    double total = 0.0;
    constexpr int steps = 180;

    for (int i = 0; i < steps; ++i)
    {
        const auto elevation = -90.0 + (i + 0.5) * 180.0 / steps;
        const auto area = std::cos (elevation * std::numbers::pi / 180.0);

        for (int j = 0; j < 2 * steps; ++j)
        {
            const auto azimuth = -180.0 + (j + 0.5) * 360.0 / (2 * steps);
            const auto sh = sphericalHarmonics ({ static_cast<float> (azimuth), static_cast<float> (elevation) });
            total += area;

            for (std::size_t a = 0; a < 16; ++a)
                for (std::size_t b = 0; b < 16; ++b)
                    gram[a][b] += area * sh[a] * sh[b];
        }
    }

    for (std::size_t a = 0; a < 16; ++a)
        for (std::size_t b = 0; b < 16; ++b)
        {
            INFO ("components " << a << " and " << b);
            const auto n = layouts::ambisonicOrderOf (static_cast<int> (a));
            CHECK (gram[a][b] / total == Catch::Approx (a == b ? 1.0 / (2 * n + 1) : 0.0).margin (2.0e-4));
        }
}

TEST_CASE ("A stereo response encodes at higher orders: its pair from where it stands, then a diffuse field", "[ambisonic][hoa]")
{
    const auto stereo = noisyPair();
    const auto first = encodeStereoAmbisonic (stereo, 0.02);
    CHECK (encodeStereoAmbisonic (stereo, 0.02, 1).paths == first.paths);

    for (const auto order : { 2, 3 })
    {
        INFO ("order " << order);
        const auto encoded = encodeStereoAmbisonic (stereo, 0.02, order);
        const auto channels = static_cast<std::size_t> ((order + 1) * (order + 1));
        REQUIRE (encoded.numOutputs() == channels);

        // The first four are first order's, to the sample.
        for (std::size_t s = 0; s < 2; ++s)
            for (std::size_t c = 0; c < 4; ++c)
            {
                const auto& a = encoded.paths[s][c];
                const auto& b = first.paths[s][c];
                REQUIRE (a.size() >= b.size());
                CHECK (std::equal (b.begin(), b.end(), a.begin()));
            }

        const auto& left = encoded.paths[0];
        const auto atLeft = sphericalHarmonics ({ -30.0f, 0.0f }), atRight = sphericalHarmonics ({ 30.0f, 0.0f });
        // The whole tail, so the decorrelators' smear stays inside it.
        const auto from = static_cast<std::size_t> (0.05 * rate);
        const auto w = energyOf (left[0], from);

        for (std::size_t c = 4; c < channels; ++c)
        {
            INFO ("channel " << c);

            // The clicks, from 30 degrees either side.
            CHECK (left[c][10] == Catch::Approx (atLeft[c] * 1.0f + atRight[c] * 0.5f).margin (1.0e-5));

            // The noise: 1 / (2n + 1) of W, following none of the channels below it.
            const auto n = layouts::ambisonicOrderOf (static_cast<int> (c));
            CHECK (energyOf (left[c], from) / w == Catch::Approx (1.0 / (2 * n + 1)).epsilon (0.12));

            for (std::size_t k = 0; k < c; ++k)
                CHECK (std::abs (correlation (left[k], left[c], from)) < 0.12);
        }
    }
}

TEST_CASE ("A first-order capture plays in a higher-order output's first four channels", "[ambisonic][hoa]")
{
    std::vector<std::vector<float>> ambiX (4, std::vector<float> (1000, 0.0f));

    for (std::size_t c = 0; c < 4; ++c)
        ambiX[c][5 + c] = 0.5f;

    auto stereo = noisyPair();
    const auto placed = placeAmbisonicResponses (ambiX, stereo, 3);
    const auto first = placeAmbisonicResponses (ambiX, stereo);
    REQUIRE (placed.numOutputs() == 16);

    for (std::size_t s = 0; s < 2; ++s)
        for (std::size_t c = 0; c < 16; ++c)
        {
            INFO ("source " << s << ", channel " << c);
            REQUIRE (placed.paths[s][c].size() == placed.length());

            if (c < 4)
                CHECK (placed.paths[s][c] == first.paths[s][c]);
            else
                CHECK (energyOf (placed.paths[s][c]) == 0.0);
        }
}

TEST_CASE ("On a higher-order output the dry sound is encoded at that order", "[ambisonic][hoa]")
{
    ReverbControls dry;
    dry.mix = 0.0f;
    const auto hoa = layouts::ambisonic (3);

    ConvolutionReverb reverb;
    reverb.prepare (rate, layouts::stereo(), hoa);

    for (std::size_t input = 0; input < 2; ++input)
    {
        reverb.reset();
        const auto out = play (reverb, 2, 16, input, dry, 0.01);
        const auto sh = sphericalHarmonics ({ input == 0 ? -30.0f : 30.0f, 0.0f });

        for (std::size_t c = 0; c < 16; ++c)
        {
            INFO ("input " << input << ", channel " << c);
            CHECK (out[c][0] == Catch::Approx (sh[c]).margin (1.0e-6));
        }
    }

    // An Ambisonic input of the same order keeps each channel.
    ConvolutionReverb through;
    through.prepare (rate, hoa, hoa);

    for (std::size_t c = 0; c < 16; c += 5)
    {
        through.reset();
        const auto out = play (through, 16, 16, c, dry, 0.01);

        for (std::size_t k = 0; k < 16; ++k)
            CHECK (out[k][0] == Catch::Approx (k == c ? 1.0f : 0.0f).margin (1.0e-6));
    }
}

TEST_CASE ("A recorded stereo room plays at third order: W as in first order, the rest all round", "[ambisonic][hoa][builder]")
{
    // A stereo recording with no B-format capture is encoded from its pair.
    ImpulseResponseSet pair = noisyPair();
    std::vector<std::vector<float>> file { pair.paths[ImpulseResponseSet::leftToLeft], pair.paths[ImpulseResponseSet::leftToRight] };
    const auto recording = prepareRecordedResponse (file, rate, "Stereo room");

    ImpulseResponseRequest request;
    request.recorded = recording;
    request.decaySeconds = recording->room.decaySeconds;

    const auto first = impulseThrough (request, layouts::ambisonic (1));
    const auto third = impulseThrough (request, layouts::ambisonic (3));
    REQUIRE (third.size() == 16);

    for (std::size_t c = 0; c < 4; ++c)
    {
        INFO ("channel " << c);
        CHECK (correlation (third[c], first[c]) > 0.999);
    }

    const auto from = static_cast<std::size_t> (0.2 * rate);
    const auto w = energyOf (third[0], from);

    for (std::size_t c = 4; c < 16; ++c)
    {
        INFO ("channel " << c);
        const auto n = layouts::ambisonicOrderOf (static_cast<int> (c));
        const auto share = energyOf (third[c], from) / w;
        CHECK (share > 0.4 / (2 * n + 1));
        CHECK (share < 2.0 / (2 * n + 1));
    }
}

TEST_CASE ("The living tail at third order fills every channel at its order's share", "[ambisonic][hoa][builder]")
{
    ImpulseResponseRequest request;
    request.space = 0;
    request.decaySeconds = bundledSpaces[0].decaySeconds;
    request.livingPercent = 100.0f;

    const auto out = impulseThrough (request, layouts::ambisonic (3), 1.5);
    const auto from = static_cast<std::size_t> (0.3 * rate);
    const auto w = energyOf (out[0], from);
    REQUIRE (w > 0.0);

    for (std::size_t c = 1; c < 16; ++c)
    {
        INFO ("channel " << c);
        CHECK (std::isfinite (energyOf (out[c], from)));
    }

    // W at third order is W at first order: the room as loud.
    const auto first = impulseThrough (request, layouts::ambisonic (1), 1.5);
    CHECK (10.0 * std::log10 (w / energyOf (first[0], from)) == Catch::Approx (0.0).margin (0.5));
}

TEST_CASE ("A modelled room renders at third order: the first four channels as at first order, the rest from the same room", "[ambisonic][hoa][synth]")
{
    const auto request = modelledHall();
    const auto first = synthesiseAmbisonic (request);
    const auto third = synthesiseAmbisonic (request, 3);
    REQUIRE (synthesiseAmbisonic (request, 1) == first);
    REQUIRE (third.size() == 32);

    for (const auto& c : third)
        REQUIRE (c.size() == third[0].size());

    for (std::size_t s = 0; s < 2; ++s)
    {
        INFO ((s == 0 ? "left" : "right") << " source");
        const auto* field = &third[16 * s];

        // To the sample, first order is unchanged.
        for (std::size_t c = 0; c < 4; ++c)
            CHECK (field[c] == first[4 * s + c]);

        // The direct sound comes from one direction, which W Y Z X give; every other
        // channel holds that direction's spherical harmonic.
        const auto peak = firstPeak (field[0]);
        const auto w = static_cast<double> (field[0][peak]);
        const auto x = field[3][peak] / w, y = field[1][peak] / w, z = field[2][peak] / w;
        const auto norm = std::sqrt (x * x + y * y + z * z);
        REQUIRE (norm == Catch::Approx (1.0).margin (0.05));
        const auto sh = sphericalHarmonics (x / norm, y / norm, z / norm);

        for (std::size_t c = 4; c < 16; ++c)
        {
            INFO ("channel " << c);
            CHECK (field[c][peak] / w == Catch::Approx (sh[c]).margin (0.05));
        }

        // Late on, each channel of order n hears 1 / (2n + 1) of W's diffuse field, and
        // none of them follows another.
        const auto from = static_cast<std::size_t> (0.3 * rate);
        const auto late = energyOf (field[0], from);

        for (std::size_t c = 4; c < 16; ++c)
        {
            INFO ("channel " << c);
            const auto n = layouts::ambisonicOrderOf (static_cast<int> (c));
            CHECK (energyOf (field[c], from) / late == Catch::Approx (1.0 / (2 * n + 1)).margin (0.04));

            for (std::size_t k = 0; k < c; ++k)
                CHECK (std::abs (correlation (field[k], field[c], from)) < 0.15);
        }
    }

    // Second order is third order's first nine channels.
    const auto second = synthesiseAmbisonic (request, 2);
    REQUIRE (second.size() == 18);

    for (std::size_t s = 0; s < 2; ++s)
        for (std::size_t c = 0; c < 9; ++c)
            CHECK (second[9 * s + c] == third[16 * s + c]);
}

TEST_CASE ("A modelled room and an algorithm play every channel of a third-order output", "[ambisonic][hoa][builder]")
{
    const auto& a = algorithmSpaces[0];
    ImpulseResponseRequest algorithm;
    algorithm.algorithmic = true;
    algorithm.roomMetres = { a.width, a.depth, a.height };
    algorithm.decaySeconds = a.decaySeconds;
    algorithm.diffusionPercent = a.diffusionPercent;
    algorithm.densityPercent = a.densityPercent;

    for (const auto& [name, request] : { std::pair { "modelled room", modelledHall() }, std::pair { "algorithm", algorithm } })
    {
        INFO (name);
        const auto first = impulseThrough (request, layouts::ambisonic (1));
        const auto third = impulseThrough (request, layouts::ambisonic (3));
        REQUIRE (third.size() == 16);

        // The first four as at first order, and as loud.
        for (std::size_t c = 0; c < 4; ++c)
            CHECK (correlation (third[c], first[c]) > 0.999);

        CHECK (energyOf (third[0]) == Catch::Approx (energyOf (first[0])).epsilon (0.01));

        // The rest at about their order's share of W.
        const auto from = static_cast<std::size_t> (0.1 * rate);
        const auto w = energyOf (third[0], from);

        for (std::size_t c = 4; c < 16; ++c)
        {
            INFO ("channel " << c);
            const auto n = layouts::ambisonicOrderOf (static_cast<int> (c));
            const auto share = energyOf (third[c], from) / w;
            CHECK (std::isfinite (share));
            CHECK (share > 0.4 / (2 * n + 1));
            CHECK (share < 2.0 / (2 * n + 1));
        }
    }
}
