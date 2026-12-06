#include <drenched/ConvolutionReverb.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/KernelBuilder.h>
#include <drenched/LivingTail.h>
#include <drenched/Spaces.h>
#include <drenched/SurroundResponse.h>

#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace drenched;
using testing::measureRt60;

namespace
{
    constexpr double rate = 48000.0;

    ImpulseResponseRequest algorithmRequest (std::size_t which, double sampleRate = rate)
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

    double energy (const std::vector<float>& x, double fromSeconds, double toSeconds)
    {
        double e = 0.0;
        const auto end = std::min (x.size(), static_cast<std::size_t> (toSeconds * rate));

        for (auto n = static_cast<std::size_t> (fromSeconds * rate); n < end; ++n)
            e += static_cast<double> (x[n]) * x[n];

        return e;
    }

    /** Plays an impulse into the left input, fully wet, through what the builder built. */
    std::vector<float> playImpulse (const ImpulseResponseRequest& request, double seconds, ReverbControls controls = {})
    {
        ConvolutionReverb reverb;
        reverb.prepare (request.sampleRate);
        KernelBuilder builder (reverb);
        builder.buildNow (request);

        std::vector<float> l (static_cast<std::size_t> (seconds * request.sampleRate), 0.0f), r (l.size(), 0.0f);
        l[0] = 1.0f;
        controls.mix = 1.0f;

        for (std::size_t pos = 0; pos < l.size(); pos += 480)
        {
            const auto n = std::min<std::size_t> (480, l.size() - pos);
            reverb.process (l.data() + pos, r.data() + pos, n, controls);
        }

        return l;
    }
}

TEST_CASE ("Every algorithm has its own id, apart from the modelled spaces", "[algorithm]")
{
    for (std::size_t i = 0; i < algorithmSpaces.size(); ++i)
    {
        for (std::size_t j = i + 1; j < algorithmSpaces.size(); ++j)
            CHECK (std::string (algorithmSpaces[i].id) != algorithmSpaces[j].id);

        for (const auto& space : bundledSpaces)
            CHECK (std::string (algorithmSpaces[i].id) != space.id);
    }
}

TEST_CASE ("An algorithm's tail decays at its RT60 in every band, diffused or not", "[algorithm]")
{
    const auto which = GENERATE (std::size_t { 0 }, std::size_t { 1 }, std::size_t { 2 }, std::size_t { 3 }, std::size_t { 4 });
    const auto diffusion = GENERATE (0.0f, 100.0f);
    auto request = algorithmRequest (which);
    request.diffusionPercent = diffusion;

    const auto design = designLivingTail (request, synthesiseImpulseResponse (request));
    REQUIRE (design.valid);
    REQUIRE (design.diffused);

    LivingTail tail;
    tail.prepare (rate);
    tail.setDesign (design);

    const auto slowest = *std::max_element (request.decaySeconds.begin(), request.decaySeconds.end());
    const auto length = static_cast<std::size_t> ((slowest + 0.5) * rate);
    std::vector<float> in (length, 0.0f), silent (length, 0.0f), l (length), r (length);
    in[0] = 1.0f;

    for (std::size_t pos = 0; pos < length; pos += 512)
    {
        const auto n = std::min<std::size_t> (512, length - pos);
        tail.process (in.data() + pos, silent.data() + pos, l.data() + pos, r.data() + pos, n);
    }

    for (std::size_t b = 1; b < 8; ++b)
    {
        const auto measured = measureRt60 (l, rate, decayBandCentres[b]);
        const auto wanted = static_cast<double> (request.decaySeconds[b]);
        INFO (algorithmSpaces[which].name << ", diffusion " << diffusion << ", " << decayBandCentres[b] << " Hz: wanted " << wanted
                                          << " s, measured " << measured << " s");
        CHECK (std::abs (measured - wanted) / wanted < 0.12);
    }
}

TEST_CASE ("Density sets how close the echoes follow one another", "[algorithm]")
{
    auto sparse = algorithmRequest (0), dense = algorithmRequest (0);
    sparse.densityPercent = 0.0f;
    dense.densityPercent = 100.0f;

    const auto responses = synthesiseImpulseResponse (sparse);
    const auto a = designLivingTail (sparse, responses), b = designLivingTail (dense, responses);

    for (std::size_t i = 0; i < LivingTailDesign::numLines; ++i)
        CHECK (b.delays[i] < a.delays[i]);

    // Every line stays where the tail can hold it.
    for (const auto* d : { &a, &b })
        for (const auto delay : d->delays)
            CHECK (static_cast<double> (delay) / rate < LivingTail::maxDelaySeconds);
}

TEST_CASE ("Modelled spaces and recordings never get the algorithm's diffuser", "[algorithm]")
{
    for (std::size_t space = 0; space < bundledSpaces.size(); ++space)
    {
        ImpulseResponseRequest r;
        r.sampleRate = rate;
        r.space = static_cast<int> (space);
        r.decaySeconds = bundledSpaces[space].decaySeconds;
        r.diffusionPercent = 100.0f; // ignored
        r.densityPercent = 100.0f;

        auto plain = r;
        plain.diffusionPercent = 70.0f;
        plain.densityPercent = 50.0f;

        const auto responses = synthesiseImpulseResponse (r);
        const auto design = designLivingTail (r, responses);
        CHECK_FALSE (design.diffused);
        CHECK (design.delays == designLivingTail (plain, responses).delays);
    }
}

TEST_CASE ("An algorithm plays its early reflections and hands the whole late field to the tail", "[algorithm]")
{
    const auto which = GENERATE (0, 1, 2);
    const auto algorithm = algorithmRequest (which);

    // The same shoebox and decay played as a modelled room, for comparison.
    auto modelled = algorithm;
    modelled.algorithmic = false;

    const auto seconds = static_cast<double> (algorithm.decaySeconds[4]) + 1.0;
    const auto a = playImpulse (algorithm, seconds);
    const auto m = playImpulse (modelled, seconds);

    for (const auto x : a)
        REQUIRE (std::isfinite (x));

    // The early reflections are the modelled room's own, sample for sample.
    const auto tm = mixingTimeSeconds (algorithm);
    double difference = 0.0, reference = 0.0;

    for (std::size_t n = 0; n < static_cast<std::size_t> (0.9 * tm * rate); ++n)
    {
        difference += (static_cast<double> (a[n]) - m[n]) * (static_cast<double> (a[n]) - m[n]);
        reference += static_cast<double> (m[n]) * m[n];
    }

    INFO (algorithmSpaces[static_cast<std::size_t> (which)].name << ": early difference " << 10.0 * std::log10 (difference / reference + 1.0e-30) << " dB");
    CHECK (difference < 1.0e-6 * reference);

    // The late field plays at the modelled room's level.
    const auto rt = static_cast<double> (algorithm.decaySeconds[4]);
    const auto from = std::max (3.0 * tm, 0.2 * rt), to = from + 0.2;
    const auto levelDb = 10.0 * std::log10 (energy (a, from, to) / energy (m, from, to));
    INFO (algorithmSpaces[static_cast<std::size_t> (which)].name << ": late level " << levelDb << " dB from the modelled room");
    CHECK (std::abs (levelDb) < 3.0);

    // And decays as asked.
    const auto measured = measureRt60 (a, rate, 1000.0);
    INFO ("1 kHz RT60 " << measured << " s, wanted " << rt << " s");
    CHECK (std::abs (measured - rt) / rt < 0.15);
}

TEST_CASE ("An algorithm stays finite, rests in silence, and freezes", "[algorithm]")
{
    auto request = algorithmRequest (3); // the plate: the densest, shortest lines

    ReverbControls controls;
    controls.movement = 1.0f;
    controls.movementRateHz = 3.0f;
    const auto played = playImpulse (request, 6.0, controls);

    for (const auto x : played)
        REQUIRE (std::isfinite (x));

    // Long after the impulse it has died away to nothing.
    CHECK (energy (played, 5.5, 6.0) < 1.0e-12 * energy (played, 0.0, 0.5));

    // Frozen, it holds.
    controls.freeze = true;
    ConvolutionReverb reverb;
    reverb.prepare (rate);
    KernelBuilder builder (reverb);
    builder.buildNow (request);

    auto noise = testing::noise (static_cast<std::size_t> (rate), 3);
    std::vector<float> l (static_cast<std::size_t> (8.0 * rate), 0.0f), r (l.size(), 0.0f);
    std::copy (noise.begin(), noise.end(), l.begin());

    ReverbControls open;
    open.mix = 1.0f;

    for (std::size_t pos = 0; pos < l.size(); pos += 480)
    {
        const auto n = std::min<std::size_t> (480, l.size() - pos);
        auto c = open;
        c.freeze = pos >= static_cast<std::size_t> (rate);
        reverb.process (l.data() + pos, r.data() + pos, n, c);
    }

    for (const auto x : l)
        REQUIRE (std::isfinite (x));

    const auto held = energy (l, 7.0, 8.0), justFrozen = energy (l, 2.0, 3.0);
    INFO ("frozen level after 5 s: " << 10.0 * std::log10 (held / justFrozen) << " dB");
    CHECK (held > 0.25 * justFrozen);
}

TEST_CASE ("The displays show an algorithm's whole decay, not only its early reflections", "[algorithm]")
{
    ConvolutionReverb reverb;
    reverb.prepare (rate);
    KernelBuilder builder (reverb);
    const auto request = algorithmRequest (0);
    builder.buildNow (request);

    const auto shown = builder.lastResponses();
    REQUIRE (shown != nullptr);
    CHECK (static_cast<double> (shown->length()) / rate > static_cast<double> (request.decaySeconds[4]));
}
