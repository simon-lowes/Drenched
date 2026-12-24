#include "TestHelpers.h"

#include <drenched/ConvolutionReverb.h>
#include <drenched/DeEsser.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/Svf.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

using namespace drenched;

namespace
{
    using Signal = std::vector<float>;

    /** A held vowel: a buzz at the voice's pitch, falling 12 dB an octave as a voice does. */
    Signal vowel (double pitch, float level, std::size_t length, double rate = 48000.0)
    {
        Signal x (length, 0.0f);

        for (int harmonic = 1; pitch * harmonic < std::min (rate * 0.45, 16000.0); ++harmonic)
            for (std::size_t n = 0; n < length; ++n)
                x[n] += level / static_cast<float> (harmonic * harmonic)
                        * static_cast<float> (std::sin (2.0 * std::numbers::pi * pitch * harmonic * static_cast<double> (n) / rate));

        return x;
    }

    /** An "s": noise from 5 kHz up. */
    Signal ess (float level, std::size_t length, double rate = 48000.0)
    {
        auto x = testing::noise (length, 7);
        Svf a, b;
        a.setCoefficients (Svf::highPass (rate, 5500.0));
        b.setCoefficients (Svf::highPass (rate, 5500.0));

        for (auto& s : x)
            s = level * b.processSample (a.processSample (s));

        return x;
    }

    double levelDb (const Signal& x, std::size_t from, std::size_t to)
    {
        double power = 0.0;

        for (auto i = from; i < to; ++i)
            power += static_cast<double> (x[i]) * x[i];

        return 10.0 * std::log10 (std::max (power / static_cast<double> (to - from), 1.0e-30));
    }

    Signal softened (Signal x, float amount, std::size_t block = 64, double rate = 48000.0)
    {
        DeEsser deEsser;
        deEsser.prepare (rate);
        auto other = x;

        for (std::size_t from = 0; from < x.size(); from += block)
            deEsser.process (x.data() + from, other.data() + from, amount, std::min (block, x.size() - from));

        REQUIRE (x == other);
        return x;
    }
}

TEST_CASE ("De-essing turns an s down and passes a vowel through exactly, however loud either is", "[deesser]")
{
    const auto rate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const auto level = GENERATE (0.5f, 0.05f, 0.005f);
    const auto length = static_cast<std::size_t> (rate / 2.0);
    INFO (rate << " Hz, level " << level);

    for (const auto pitch : { 90.0, 150.0, 300.0, 700.0 })
    {
        INFO ("pitch " << pitch);
        auto voice = vowel (pitch, level, length, rate);
        CHECK (softened (voice, 1.0f, 64, rate) == voice);
    }

    const auto s = ess (level, length, rate);
    const auto down = [&] (float amount) { return levelDb (softened (s, amount, 64, rate), length / 4, length) - levelDb (s, length / 4, length); };
    const auto whole = down (1.0f), half = down (0.5f);
    INFO ("whole " << whole << " dB, half " << half << " dB");
    CHECK (whole < -12.0);
    CHECK (whole > -21.0);
    CHECK (half < -6.0);
    CHECK (half > whole + 4.0);
}

TEST_CASE ("An s in the middle of a vowel is caught as it starts and let go after it", "[deesser]")
{
    constexpr std::size_t starts = 24000, ends = 30000, length = 48000;
    auto x = vowel (150.0, 0.3f, length);
    const auto s = ess (0.3f, length);

    for (auto n = starts; n < ends; ++n)
        x[n] = s[n];

    const auto y = softened (x, 1.0f);
    CHECK (std::equal (x.begin(), x.begin() + starts, y.begin()));
    CHECK (levelDb (y, starts + 480, ends) - levelDb (x, starts + 480, ends) < -10.0); // 10 ms in

    // 200 ms later the vowel is itself again.
    double difference = 0.0, power = 0.0;

    for (auto n = ends + 9600; n < length; ++n)
    {
        difference += std::pow (static_cast<double> (y[n]) - x[n], 2.0);
        power += static_cast<double> (x[n]) * x[n];
    }

    CHECK (difference < 1.0e-6 * power);
}

TEST_CASE ("De-essing is off at 0, the same in any lengths, and shrugs off broken input", "[deesser]")
{
    auto x = ess (0.3f, 24000);
    CHECK (softened (x, 0.0f) == x);
    CHECK (softened (x, 1.0f, 1) == softened (x, 1.0f, 512));
    CHECK (softened (x, 0.7f, 37) == softened (x, 0.7f, 512));

    // Turned off as it works, it lets go and then leaves the sound alone.
    DeEsser deEsser;
    deEsser.prepare (48000.0);
    auto l = x, r = x;
    deEsser.process (l.data(), r.data(), 1.0f, 12000);
    CHECK (deEsser.gainDb() < -12.0f);
    deEsser.process (l.data() + 12000, r.data() + 12000, 0.0f, 12000);
    deEsser.process (l.data(), r.data(), 0.0f, 24000);
    CHECK (deEsser.gainDb() >= 0.0f);

    // Silence is not something sharp, and nor does a broken sample stay in what it hears.
    deEsser.reset();
    std::vector<float> quiet (4800, 0.0f), other (4800, 0.0f);
    deEsser.process (quiet.data(), other.data(), 1.0f, quiet.size());
    CHECK (deEsser.gainDb() >= 0.0f);

    std::vector<float> broken (32, std::numeric_limits<float>::quiet_NaN()), alsoBroken (32, std::numeric_limits<float>::infinity());
    deEsser.process (broken.data(), alsoBroken.data(), 1.0f, broken.size());
    auto after = x, afterRight = x;
    deEsser.process (after.data(), afterRight.data(), 1.0f, after.size());
    CHECK (std::isfinite (deEsser.gainDb()));
    CHECK (deEsser.gainDb() < -12.0f);
}

TEST_CASE ("In the reverb, de-essing softens the wet s, leaves the dry one, and changes nothing else", "[deesser][reverb]")
{
    const auto render = [] (const Signal& input, float mix, float amount)
    {
        ConvolutionReverb reverb;
        reverb.prepare (48000.0);
        ImpulseResponseRequest request;
        request.space = 3;
        request.sampleRate = 48000.0;
        reverb.submit (std::make_unique<ReverbKernel> (synthesiseImpulseResponse (request)));
        ReverbControls controls;
        controls.mix = mix;
        controls.deEss = amount;
        auto l = input, r = input;

        for (std::size_t from = 0; from < l.size(); from += 480)
            reverb.process (l.data() + from, r.data() + from, 480, controls);

        return l;
    };

    const auto s = ess (0.3f, 48000);
    const auto voice = vowel (150.0, 0.3f, 48000);
    CHECK (levelDb (render (s, 1.0f, 1.0f), 24000, 48000) < levelDb (render (s, 1.0f, 0.0f), 24000, 48000) - 10.0);
    CHECK (render (s, 0.0f, 1.0f) == render (s, 0.0f, 0.0f));
    CHECK (render (voice, 1.0f, 1.0f) == render (voice, 1.0f, 0.0f));
}
