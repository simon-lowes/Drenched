#include "TestHelpers.h"

#include <drenched/ConvolutionReverb.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/InputDrive.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

using namespace drenched;

namespace
{
    using Signal = std::vector<float>;

    Signal sine (double hz, float level, std::size_t length, double rate = 48000.0)
    {
        Signal x (length);

        for (std::size_t n = 0; n < length; ++n)
            x[n] = level * static_cast<float> (std::sin (2.0 * std::numbers::pi * hz * static_cast<double> (n) / rate));

        return x;
    }

    Signal driven (Signal x, float amount, std::size_t block = 64, double rate = 48000.0)
    {
        InputDrive drive;
        drive.prepare (rate);
        auto other = x;

        for (std::size_t from = 0; from < x.size(); from += block)
            drive.process (x.data() + from, other.data() + from, amount, std::min (block, x.size() - from));

        REQUIRE (x == other);
        return x;
    }

    double levelDb (const Signal& x, std::size_t from)
    {
        double power = 0.0;

        for (auto i = from; i < x.size(); ++i)
            power += static_cast<double> (x[i]) * x[i];

        return 10.0 * std::log10 (std::max (power / static_cast<double> (x.size() - from), 1.0e-30));
    }

    /** How loud one frequency is over the last `length` samples, in dB for the peak of a sine. */
    double toneDb (const Signal& x, double hz, std::size_t length, double rate = 48000.0)
    {
        std::complex<double> sum;
        const auto from = x.size() - length;

        for (std::size_t n = 0; n < length; ++n)
        {
            const auto window = 1.0 - std::cos (2.0 * std::numbers::pi * static_cast<double> (n) / static_cast<double> (length));
            sum += window * static_cast<double> (x[from + n]) * std::polar (1.0, -2.0 * std::numbers::pi * hz * static_cast<double> (n) / rate);
        }

        return 20.0 * std::log10 (std::max (2.0 * std::abs (sum) / static_cast<double> (length), 1.0e-15));
    }
}

TEST_CASE ("Drive adds overtones, more as it turns up, and keeps an ordinary level", "[drive]")
{
    const auto rate = GENERATE (44100.0, 48000.0, 96000.0, 192000.0);
    const auto length = static_cast<std::size_t> (rate / 2.0), heard = static_cast<std::size_t> (rate / 10.0);
    const auto x = sine (200.0, 0.25f, length, rate);
    auto before = -200.0;

    for (const auto amount : { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        const auto y = driven (x, amount, 64, rate);
        const auto third = toneDb (y, 600.0, heard, rate) - toneDb (y, 200.0, heard, rate);
        INFO (rate << " Hz, amount " << amount << ": third harmonic " << third << " dB, level " << levelDb (y, length / 2) - levelDb (x, length / 2) << " dB");
        CHECK (third > before + 2.0);
        CHECK (toneDb (y, 400.0, heard, rate) < -90.0); // both halves of the wave are bent alike
        CHECK (std::abs (levelDb (y, length / 2) - levelDb (x, length / 2)) < 3.0);
        before = third;
    }

    CHECK (before > -16.0);
}

TEST_CASE ("Drive brings quiet sounds up and holds loud ones down", "[drive]")
{
    const auto change = [] (float level) { const auto x = sine (200.0, level, 24000); return levelDb (driven (x, 1.0f), 12000) - levelDb (x, 12000); };
    const auto quiet = change (0.01f), loud = change (1.0f);
    INFO ("quiet " << quiet << " dB, loud " << loud << " dB");
    CHECK (quiet > 9.0);
    CHECK (quiet < 13.0);
    CHECK (loud < -8.0);
}

TEST_CASE ("Drive keeps the top of a quiet sound", "[drive]")
{
    const auto rate = GENERATE (44100.0, 48000.0, 96000.0);
    const auto change = [&] (double hz) { const auto x = sine (hz, 0.001f, 24000, rate); return levelDb (driven (x, 0.5f, 64, rate), 12000) - levelDb (x, 12000); };

    for (const auto hz : { 1000.0, 5000.0, 10000.0, 15000.0 })
    {
        INFO (rate << " Hz, " << hz << ": " << change (hz) - change (100.0) << " dB");
        CHECK (std::abs (change (hz) - change (100.0)) < 1.0);
    }
}

TEST_CASE ("Driven high notes fold back far less than a curve read at the samples", "[drive]")
{
    // The overtones of 5 kHz above 24 kHz fold back to 13, 3 and 7 kHz.
    const auto x = sine (5000.0, 0.25f, 48000);
    const auto y = driven (x, 1.0f);
    auto plain = x;

    for (auto& s : plain)
        s = 0.25f * std::tanh (16.0f * s) / std::tanh (4.0f);

    for (const auto hz : { 13000.0, 3000.0, 7000.0 })
    {
        const auto folded = toneDb (y, hz, 24000) - toneDb (y, 5000.0, 24000), usual = toneDb (plain, hz, 24000) - toneDb (plain, 5000.0, 24000);
        INFO (hz << " Hz: " << folded << " dB, plainly " << usual << " dB");
        CHECK (folded < usual - 6.0);
    }
}

TEST_CASE ("Drive is off at 0, the same in any lengths, never steps, and shrugs off broken input", "[drive]")
{
    const auto x = testing::noise (24000, 7);
    CHECK (driven (x, 0.0f) == x);
    CHECK (driven (x, 1.0f, 1) == driven (x, 1.0f, 512));
    CHECK (driven (x, 0.7f, 37) == driven (x, 0.7f, 512));

    // Turned on and off as a low note plays, no sample jumps further than the driven note does itself.
    InputDrive drive;
    drive.prepare (48000.0);
    auto l = sine (100.0, 0.25f, 48000), r = l;
    drive.process (l.data(), r.data(), 0.0f, 12000);
    drive.process (l.data() + 12000, r.data() + 12000, 1.0f, 12000);
    drive.process (l.data() + 24000, r.data() + 24000, 0.0f, 24000);
    const auto note = sine (100.0, 0.25f, 48000), steady = driven (note, 1.0f);
    const auto steepest = [] (const Signal& s, std::size_t from) { float most = 0.0f; for (auto i = from + 1; i < s.size(); ++i) most = std::max (most, std::abs (s[i] - s[i - 1])); return most; };
    CHECK (steepest (l, 0) <= steepest (steady, 24000) * 1.05f);
    CHECK (std::equal (note.begin() + 36000, note.end(), l.begin() + 36000)); // off again, exactly

    // Silence stays silent, and ends.
    Signal tail (4800, 0.0f), other (4800, 0.0f);
    drive.reset();
    auto a = note, b = note;
    drive.process (a.data(), b.data(), 1.0f, a.size());
    drive.process (tail.data(), other.data(), 1.0f, tail.size());
    CHECK (std::all_of (tail.begin() + 200, tail.end(), [] (float s) { return s >= 0.0f && s <= 0.0f; }));

    Signal broken (32, std::numeric_limits<float>::quiet_NaN()), alsoBroken (32, std::numeric_limits<float>::infinity());
    drive.process (broken.data(), alsoBroken.data(), 1.0f, broken.size());
    a = b = note;
    drive.process (a.data(), b.data(), 1.0f, a.size());
    CHECK (std::all_of (a.begin(), a.end(), [] (float s) { return std::abs (s) < 1.0f; }));
    CHECK (std::all_of (b.begin(), b.end(), [] (float s) { return std::abs (s) < 1.0f; }));
}

TEST_CASE ("Drive can jump from any amount to any other without a click", "[drive]")
{
    struct Jump { float from, to; };
    const auto jump = GENERATE (values<Jump> ({ { 0.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, 0.01f }, { 0.01f, 1.0f }, { 0.1f, 1.0f }, { 1.0f, 0.1f }, { 0.5f, 1.0f } }));
    const auto level = GENERATE (0.25f, 0.02f);
    const std::size_t at = 12000, length = 36000;
    auto click = 0.0, settled = 0.0;

    // Wherever in the wave it happens: a note this low is so smooth that the least break shows in its third difference.
    for (auto turn = 0; turn < 8; ++turn)
    {
        auto x = sine (110.0, level, length + 440);
        x.erase (x.begin(), x.begin() + turn * 55);
        auto other = x;
        InputDrive drive;
        drive.prepare (48000.0);
        drive.process (x.data(), other.data(), jump.from, at);
        drive.process (x.data() + at, other.data() + at, jump.to, length - at);

        const auto breaks = [&] (std::size_t from, std::size_t to)
        {
            auto most = 0.0;

            for (auto i = from; i < to; ++i)
                most = std::max (most, std::abs (static_cast<double> (x[i]) - 3.0 * x[i - 1] + 3.0 * x[i - 2] - x[i - 3]));

            return most;
        };

        click = std::max (click, breaks (at, length));
        settled = std::max ({ settled, breaks (at - 3000, at), breaks (length - 3000, length) });
    }

    const auto db = [=] (double g) { return 20.0 * std::log10 (std::max (g / level, 1.0e-10)); };
    INFO ("from " << jump.from << " to " << jump.to << " at " << level << ": " << db (click) << " dB, and " << db (settled) << " dB before and after");
    CHECK (db (click) < std::max (-40.0, db (settled) + 6.0));
}

TEST_CASE ("In the reverb, drive thickens the wet sound and leaves the dry one", "[drive][reverb]")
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
        controls.drive = amount;
        auto l = input, r = input;

        for (std::size_t from = 0; from < l.size(); from += 480)
            reverb.process (l.data() + from, r.data() + from, 480, controls);

        return l;
    };

    const auto x = sine (200.0, 0.25f, 48000);
    CHECK (toneDb (render (x, 1.0f, 1.0f), 600.0, 24000) > toneDb (render (x, 1.0f, 0.0f), 600.0, 24000) + 30.0);
    CHECK (render (x, 0.0f, 1.0f) == render (x, 0.0f, 0.0f));
}
