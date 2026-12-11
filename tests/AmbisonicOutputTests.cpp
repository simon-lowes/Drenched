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

/*  An Ambisonic output: first order, AmbiX (W Y Z X, SN3D). The dry sound is encoded
    from where it plays, a room's B-format capture plays as recorded, a modelled room or
    an algorithm is rendered in B-format (synthesiseAmbisonic()), and any other room is
    encoded from its stereo response (encodeStereoAmbisonic()). */

namespace
{
    constexpr double rate = 48000.0;
    const auto foa = layouts::firstOrderAmbisonic();

    /** The first sample whose size is near the largest in the first `seconds`: the direct sound. */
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

    double energyOf (const std::vector<float>& x, std::size_t from = 0, std::size_t to = 0)
    {
        double e = 0.0;
        const auto end = to == 0 ? x.size() : std::min (x.size(), to);

        for (auto n = from; n < end; ++n)
            e += static_cast<double> (x[n]) * x[n];

        return e;
    }

    double correlation (const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0, std::size_t to = 0)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        const auto end = to == 0 ? std::min (a.size(), b.size()) : std::min ({ a.size(), b.size(), to });

        for (auto n = from; n < end; ++n)
        {
            ab += static_cast<double> (a[n]) * b[n];
            aa += static_cast<double> (a[n]) * a[n];
            bb += static_cast<double> (b[n]) * b[n];
        }

        return aa > 0.0 && bb > 0.0 ? ab / std::sqrt (aa * bb) : 0.0;
    }

    /** A sound from one direction in AmbiX: 20 ms of silence, the direct sound, then a
        diffuse tail (half a second RT60), X, Y and Z each at a third of W's energy. */
    std::vector<std::vector<float>> roomInAmbiX (const Speaker& source)
    {
        const auto pad = static_cast<std::size_t> (0.02 * rate), gap = static_cast<std::size_t> (0.005 * rate);
        const auto length = static_cast<std::size_t> (0.8 * rate);
        const auto direct = planeWaveGains (source);
        std::vector<std::vector<float>> file;

        for (std::size_t c = 0; c < 4; ++c)
        {
            const auto noise = testing::noise (length, 401u + static_cast<unsigned> (c));
            const auto level = c == 0 ? 0.3f : 0.3f / std::sqrt (3.0f);
            std::vector<float> ch (pad + gap + length, 0.0f);

            for (std::size_t n = 0; n < length; ++n)
                ch[pad + gap + n] = level * noise[n] * static_cast<float> (std::pow (10.0, -3.0 * static_cast<double> (n) / (0.5 * rate)));

            ch[pad] += 0.9f * direct[c];
            file.push_back (std::move (ch));
        }

        return file;
    }

    /** An impulse into one input, `seconds` of output from every channel. */
    std::vector<std::vector<float>> play (ConvolutionReverb& reverb, std::size_t numIn, std::size_t numOut, std::size_t input,
                                          const ReverbControls& c, double seconds = 1.0)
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

    /** A reverb on `outputs`, its room built from `request` (stereo inputs). */
    std::vector<std::vector<float>> impulseThrough (ImpulseResponseRequest request, const SpeakerLayout& outputs,
                                                    ReverbControls c = {}, double seconds = 1.0)
    {
        ConvolutionReverb reverb;
        reverb.prepare (rate, layouts::stereo(), outputs);
        KernelBuilder builder (reverb);
        request.sampleRate = rate;
        request.outputs = outputs;
        builder.buildNow (request);

        c.mix = 1.0f;
        auto out = play (reverb, 2, outputs.size(), 0, c, seconds);
        REQUIRE (reverb.isReady());
        return out;
    }
}

TEST_CASE ("A stereo response encodes with its pair in front and its reverberation all round", "[ambisonic][output]")
{
    // A pair of clicks (left 1, right 0.5) at the start, then independent noise in
    // each channel from 0.1 s.
    ImpulseResponseSet stereo;
    stereo.sampleRate = rate;
    const auto length = static_cast<std::size_t> (1.0 * rate), late = static_cast<std::size_t> (0.1 * rate);

    for (std::size_t p = 0; p < 4; ++p)
    {
        const auto noise = testing::noise (length, 900u + static_cast<unsigned> (p));
        auto& path = stereo.paths[p];
        path.assign (length, 0.0f);

        for (auto n = late; n < length; ++n)
            path[n] = 0.2f * noise[n];
    }

    stereo.paths[ImpulseResponseSet::leftToLeft][10] = 1.0f;
    stereo.paths[ImpulseResponseSet::leftToRight][10] = 0.5f;

    const auto encoded = encodeStereoAmbisonic (stereo, 0.02);
    REQUIRE (encoded.numOutputs() == 4);
    const auto& left = encoded.paths[0];

    // The clicks, from 30 degrees either side.
    const auto front = std::cos (std::numbers::pi_v<float> / 6.0f);
    CHECK (left[0][10] == Catch::Approx (1.5f));
    CHECK (left[1][10] == Catch::Approx (0.5f * 1.0f - 0.5f * 0.5f));
    CHECK (left[2][10] == Catch::Approx (0.0f).margin (1.0e-6));
    CHECK (left[3][10] == Catch::Approx (front * 1.5f));

    // The noise: W has the energy of both channels, Y, Z and X a third each, and
    // none of them follows W.
    const auto from = static_cast<std::size_t> (0.15 * rate);
    const auto pair = energyOf (stereo.paths[ImpulseResponseSet::leftToLeft], from) + energyOf (stereo.paths[ImpulseResponseSet::leftToRight], from);
    CHECK (energyOf (left[0], from, length) == Catch::Approx (pair).epsilon (0.03));

    for (std::size_t c = 1; c < 4; ++c)
    {
        INFO ("channel " << c);
        CHECK (energyOf (left[c], from, length) == Catch::Approx (pair / 3.0).epsilon (0.08));
        CHECK (std::abs (correlation (left[0], left[c], from, length)) < 0.1);
    }
}

TEST_CASE ("On an Ambisonic output the dry sound is encoded from where it plays", "[ambisonic][output]")
{
    ReverbControls dry;
    dry.mix = 0.0f;
    const auto front = std::cos (std::numbers::pi_v<float> / 6.0f);

    const auto first = [] (const std::vector<std::vector<float>>& out)
    {
        std::vector<float> v;

        for (const auto& ch : out)
            v.push_back (ch[0]);

        return v;
    };

    SECTION ("A stereo input: left and right at 30 degrees")
    {
        ConvolutionReverb reverb;
        reverb.prepare (rate, layouts::stereo(), foa);
        const auto left = first (play (reverb, 2, 4, 0, dry, 0.01));
        CHECK (left[0] == Catch::Approx (1.0f));
        CHECK (left[1] == Catch::Approx (0.5f));
        CHECK (left[2] == Catch::Approx (0.0f).margin (1.0e-6));
        CHECK (left[3] == Catch::Approx (front));

        reverb.reset();
        const auto right = first (play (reverb, 2, 4, 1, dry, 0.01));
        CHECK (right[1] == Catch::Approx (-0.5f));
        CHECK (right[3] == Catch::Approx (front));
    }

    SECTION ("A mono input: ahead, as loud as on a stereo pair")
    {
        ConvolutionReverb reverb;
        reverb.prepare (rate, layouts::mono(), foa);
        const auto out = first (play (reverb, 1, 4, 0, dry, 0.01));
        CHECK (out[0] == Catch::Approx (std::numbers::sqrt2_v<float>));
        CHECK (out[1] == Catch::Approx (0.0f).margin (1.0e-6));
        CHECK (out[3] == Catch::Approx (std::numbers::sqrt2_v<float>));
    }

    SECTION ("An Ambisonic input: each channel as it came")
    {
        ConvolutionReverb reverb;
        reverb.prepare (rate, foa, foa);

        for (std::size_t c = 0; c < 4; ++c)
        {
            reverb.reset();
            const auto out = first (play (reverb, 4, 4, c, dry, 0.01));

            for (std::size_t k = 0; k < 4; ++k)
                CHECK (out[k] == Catch::Approx (k == c ? 1.0f : 0.0f).margin (1.0e-6));
        }
    }
}

TEST_CASE ("A B-format capture plays on an Ambisonic output as it was recorded", "[ambisonic][output][builder]")
{
    const auto capture = prepareAmbisonicResponse (roomInAmbiX ({ -90.0f, 0.0f }), rate, "B-format room", AmbisonicFormat::ambiX);

    ImpulseResponseRequest request;
    request.recorded = capture;
    request.spatial = capture;
    request.decaySeconds = capture->room.decaySeconds;

    const auto out = impulseThrough (request, foa);
    const auto window = static_cast<std::size_t> (0.3 * rate);

    // Each channel is its own recording (shaped, so not to the sample).
    for (std::size_t c = 0; c < 4; ++c)
    {
        INFO ("channel " << c);
        CHECK (correlation (out[c], capture->speakers[c], 0, window) > 0.95);
    }

    // The direct sound, from the left, is as strong in Y as in W, and absent from X.
    const auto direct = static_cast<std::size_t> (std::distance (out[0].begin(), std::max_element (out[0].begin(), out[0].begin() + 2000,
                                                                                                      [] (float a, float b) { return std::abs (a) < std::abs (b); })));
    const auto peak = [&] (std::size_t c) { return std::abs (out[c][direct]); };

    CHECK (peak (1) == Catch::Approx (peak (0)).epsilon (0.1));
    CHECK (peak (3) < 0.2f * peak (0));

    // W holds what the stereo pair would play.
    const auto stereo = impulseThrough (request, layouts::stereo());
    const auto ratio = energyOf (out[0]) / (energyOf (stereo[0]) + energyOf (stereo[1]));
    CHECK (10.0 * std::log10 (ratio) == Catch::Approx (0.0).margin (1.5));
}

TEST_CASE ("A modelled room on an Ambisonic output is as loud as in stereo and comes from all round", "[ambisonic][output][builder]")
{
    ImpulseResponseRequest request;
    request.space = 0;
    request.decaySeconds = bundledSpaces[0].decaySeconds;

    const auto out = impulseThrough (request, foa, {}, 1.5);
    const auto stereo = impulseThrough (request, layouts::stereo(), {}, 1.5);

    const auto ratio = energyOf (out[0]) / (energyOf (stereo[0]) + energyOf (stereo[1]));
    CHECK (10.0 * std::log10 (ratio) == Catch::Approx (0.0).margin (1.0));

    // Late on, a third of W in each direction, give or take, and nothing leaning up.
    const auto from = static_cast<std::size_t> (0.2 * rate);
    const auto w = energyOf (out[0], from);

    for (std::size_t c = 1; c < 4; ++c)
    {
        INFO ("channel " << c);
        const auto share = energyOf (out[c], from) / w;
        CHECK (share > 0.1);
        CHECK (share < 0.7);
    }

    CHECK (std::abs (correlation (out[0], out[2], from)) < 0.15);
}

TEST_CASE ("The living tail on an Ambisonic output is as loud as the room it stands for", "[ambisonic][output][builder]")
{
    ImpulseResponseRequest request;
    request.space = 0;
    request.decaySeconds = bundledSpaces[0].decaySeconds;
    request.livingPercent = 100.0f;

    const auto out = impulseThrough (request, foa, {}, 1.5);
    const auto stereo = impulseThrough (request, layouts::stereo(), {}, 1.5);
    const auto from = static_cast<std::size_t> (0.2 * rate);

    const auto ratio = energyOf (out[0], from) / (energyOf (stereo[0], from) + energyOf (stereo[1], from));
    CHECK (10.0 * std::log10 (ratio) == Catch::Approx (0.0).margin (1.5));

    for (std::size_t c = 1; c < 4; ++c)
    {
        INFO ("channel " << c);
        const auto share = energyOf (out[c], from) / energyOf (out[0], from);
        CHECK (share > 0.1);
        CHECK (share < 0.7);
    }
}

TEST_CASE ("Width on an Ambisonic output scales Y, Z and X against W", "[ambisonic][output][builder]")
{
    ImpulseResponseRequest request;
    request.space = 0;
    request.decaySeconds = bundledSpaces[0].decaySeconds;

    ReverbControls narrow;
    narrow.widthPercent = 0.0f;
    const auto mono = impulseThrough (request, foa, narrow, 0.6);
    const auto full = impulseThrough (request, foa, {}, 0.6);

    // Settled at once (the controls start where they are asked to be).
    CHECK (energyOf (mono[0]) == Catch::Approx (energyOf (full[0])).epsilon (1.0e-3));

    for (std::size_t c = 1; c < 4; ++c)
        CHECK (energyOf (mono[c]) < 1.0e-6 * energyOf (full[c]));
}

TEST_CASE ("A modelled room in B-format hears each reflection from where it comes", "[ambisonic][output][synth]")
{
    ImpulseResponseRequest request;
    request.space = 0;
    request.sampleRate = rate;
    request.decaySeconds = bundledSpaces[0].decaySeconds;

    const auto field = synthesiseAmbisonic (request);
    REQUIRE (field.size() == 8);

    for (const auto& c : field)
        REQUIRE (c.size() == field[0].size());

    // The left source is ahead and to the left, the right one ahead and to the right.
    for (std::size_t s = 0; s < 2; ++s)
    {
        INFO ((s == 0 ? "left" : "right") << " source");
        const auto& w = field[4 * s];
        const auto peak = firstPeak (w);
        const auto at = [&] (std::size_t c) { return static_cast<double> (field[4 * s + c][peak]) / w[peak]; };

        CHECK (at (3) > 0.7);                        // X: ahead
        CHECK ((s == 0 ? at (1) : -at (1)) > 0.1);   // Y: towards its side
        CHECK (std::abs (at (2)) < 0.3);             // Z: about ear height

        // The floor and ceiling send reflections from below and above, which a pair
        // encoded from stereo never has.
        const auto early = static_cast<std::size_t> (0.06 * rate);
        CHECK (energyOf (field[4 * s + 2], peak + 10, peak + early) > 0.05 * energyOf (w, peak + 10, peak + early));
    }

    // Late on, each figure-8 hears a third of W's diffuse field, give or take.
    const auto from = static_cast<std::size_t> (0.3 * rate);

    for (std::size_t c = 1; c < 4; ++c)
    {
        INFO ("channel " << c);
        CHECK (energyOf (field[c], from) / energyOf (field[0], from) == Catch::Approx (1.0 / 3.0).margin (0.12));
    }
}

TEST_CASE ("An algorithm on an Ambisonic output is as loud as in stereo, with its tail all round", "[ambisonic][output][builder]")
{
    const auto& a = algorithmSpaces[0];
    ImpulseResponseRequest request;
    request.algorithmic = true;
    request.roomMetres = { a.width, a.depth, a.height };
    request.decaySeconds = a.decaySeconds;
    request.diffusionPercent = a.diffusionPercent;
    request.densityPercent = a.densityPercent;

    const auto out = impulseThrough (request, foa, {}, 1.5);
    const auto stereo = impulseThrough (request, layouts::stereo(), {}, 1.5);

    const auto ratio = energyOf (out[0]) / (energyOf (stereo[0]) + energyOf (stereo[1]));
    CHECK (10.0 * std::log10 (ratio) == Catch::Approx (0.0).margin (1.5));

    // The early reflections come from their walls: some from above and below.
    const auto peak = firstPeak (out[0]);
    const auto early = static_cast<std::size_t> (0.05 * rate);
    CHECK (energyOf (out[2], peak + 10, peak + early) > 0.03 * energyOf (out[0], peak + 10, peak + early));

    const auto from = static_cast<std::size_t> (0.3 * rate);

    for (std::size_t c = 1; c < 4; ++c)
    {
        INFO ("channel " << c);
        const auto share = energyOf (out[c], from) / energyOf (out[0], from);
        CHECK (share > 0.1);
        CHECK (share < 0.7);
    }
}
