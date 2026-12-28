#include "TestHelpers.h"

#include <drenched/PlayedThrough.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <vector>

using namespace drenched;
using Thing = PlayedThrough::Thing;

namespace
{
    using Signal = std::vector<float>;
    using Channels = std::vector<Signal>;

    Signal sine (double hz, float level, std::size_t length, double rate = 48000.0)
    {
        Signal x (length);

        for (std::size_t n = 0; n < length; ++n)
            x[n] = level * static_cast<float> (std::sin (2.0 * std::numbers::pi * hz * static_cast<double> (n) / rate));

        return x;
    }

    /** Words, or notes: noise that falls 3 dB an octave, as speech and music do, coming and going four times a second. */
    Signal soundLikeMusic (std::size_t length, unsigned seed, float level = 0.1f)
    {
        auto x = testing::noise (length, seed);
        auto a = 0.0f, b = 0.0f, c = 0.0f;

        for (std::size_t n = 0; n < length; ++n)
        {
            a = 0.99765f * a + 0.0990460f * x[n];
            b = 0.96300f * b + 0.2965164f * x[n];
            c = 0.57000f * c + 1.0526913f * x[n];
            const auto swell = static_cast<float> (std::sin (2.0 * std::numbers::pi * 4.0 * static_cast<double> (n) / 48000.0));
            x[n] = level * (a + b + c + 0.1848f * x[n]) * (0.55f + 0.45f * swell);
        }

        return x;
    }

    Channels through (Channels x, Thing thing, float amount = 1.0f, std::size_t block = 512, double rate = 48000.0, bool isField = false)
    {
        PlayedThrough played;
        played.prepare (rate, isField);
        std::vector<float*> at (x.size());

        for (std::size_t from = 0; from < x.front().size(); from += block)
        {
            for (std::size_t c = 0; c < x.size(); ++c)
                at[c] = x[c].data() + from;

            played.process (at.data(), x.size(), thing, amount, std::min (block, x.front().size() - from));
        }

        return x;
    }

    Signal through (const Signal& x, Thing thing, float amount = 1.0f, std::size_t block = 512, double rate = 48000.0)
    {
        return through (Channels { x }, thing, amount, block, rate).front();
    }

    double levelDb (const Signal& x, std::size_t from = 0)
    {
        double power = 0.0;

        for (auto i = from; i < x.size(); ++i)
            power += static_cast<double> (x[i]) * x[i];

        return 10.0 * std::log10 (std::max (power / static_cast<double> (x.size() - from), 1.0e-30));
    }

    /** How loud it is to the ear: ITU-R BS.1770's weighting, at 48 kHz. */
    double loudness (Signal x)
    {
        Biquad head, bottom;
        head.setCoefficients (Biquad::highShelf (48000.0, 1500.0, 4.0));
        bottom.setCoefficients (Biquad::highPass (48000.0, 38.0));
        head.process (x.data(), x.size());
        bottom.process (x.data(), x.size());
        return levelDb (x, 4800);
    }

    /** How loud one frequency is over the last half second, in dB for the peak of a sine. */
    double toneDb (const Signal& x, double hz, double rate = 48000.0)
    {
        std::complex<double> sum;
        const auto length = static_cast<std::size_t> (rate / 2.0), from = x.size() - length;

        for (std::size_t n = 0; n < length; ++n)
        {
            const auto window = 1.0 - std::cos (2.0 * std::numbers::pi * static_cast<double> (n) / static_cast<double> (length));
            sum += window * static_cast<double> (x[from + n]) * std::polar (1.0, -2.0 * std::numbers::pi * hz * static_cast<double> (n) / rate);
        }

        return 20.0 * std::log10 (std::max (2.0 * std::abs (sum) / static_cast<double> (length), 1.0e-15));
    }

    /** How much of a steady tone gets through, in dB. */
    double passes (Thing thing, double hz, float amount = 1.0f, float level = 0.1f)
    {
        const auto x = sine (hz, level, 48000);
        return toneDb (through (x, thing, amount), hz) - toneDb (x, hz);
    }

    float steepest (const Signal& x, std::size_t from = 0)
    {
        auto most = 0.0f;

        for (auto i = from + 1; i < x.size(); ++i)
            most = std::max (most, std::abs (x[i] - x[i - 1]));

        return most;
    }

    bool isSilent (const Signal& x, std::size_t from)
    {
        return std::all_of (x.begin() + static_cast<std::ptrdiff_t> (from), x.end(), [] (float s) { return s >= 0.0f && s <= 0.0f; });
    }

    Thing thingAt (int index) { return static_cast<Thing> (index); }

    auto everyThing() { return Catch::Generators::range (1, static_cast<int> (PlayedThrough::numThings)); }

    /** What is in the way of a sound, rather than playing it. */
    bool isInTheWay (Thing thing) { return thing >= Thing::door; }
}

TEST_CASE ("With nothing in the way, or turned to nothing, the sound is left as it is", "[through]")
{
    const auto channels = GENERATE (1, 2, 6);
    Channels x;

    for (auto c = 0; c < channels; ++c)
        x.push_back (testing::noise (24000, 7 + static_cast<unsigned> (c)));

    CHECK (through (x, Thing::nothing) == x);
    CHECK (through (x, Thing::telephone, 0.0f) == x);
    CHECK (through (x, thingAt (99)) == x);
    CHECK_FALSE (through (x, Thing::telephone) == x);
}

TEST_CASE ("A loudspeaker plays about as loud as the sound was, and what is in the way holds it back", "[through]")
{
    const auto thing = thingAt (GENERATE (everyThing()));
    const auto x = soundLikeMusic (192000, 3);
    const auto change = loudness (through (x, thing)) - loudness (x);
    INFO ("thing " << static_cast<int> (thing) << ": " << change << " dB");

    if (isInTheWay (thing) || thing == Thing::headphones)
    {
        CHECK (change < 0.5);
        CHECK (change > -12.0);
    }
    else
    {
        CHECK (std::abs (change) < 3.0);
    }
}

TEST_CASE ("Each thing lets through what it should", "[through]")
{
    struct Expected { Thing thing; double plays, below, above; }; // Hz: heard, and at least 15 dB quieter
    const auto e = GENERATE (values<Expected> ({
        { Thing::telephone, 1000.0, 100.0, 8000.0 }, { Thing::mobilePhone, 2000.0, 150.0, 20000.0 },
        { Thing::intercom, 1200.0, 150.0, 9000.0 }, { Thing::walkieTalkie, 1500.0, 150.0, 7000.0 },
        { Thing::pocketRadio, 1800.0, 100.0, 12000.0 }, { Thing::valveRadio, 175.0, 30.0, 12000.0 },
        { Thing::television, 1000.0, 50.0, 18000.0 }, { Thing::laptop, 2000.0, 120.0, 0.0 },
        { Thing::headphones, 4000.0, 300.0, 0.0 }, { Thing::answeringMachine, 1000.0, 130.0, 8000.0 },
        { Thing::gramophone, 1000.0, 80.0, 9000.0 }, { Thing::carRadio, 200.0, 25.0, 0.0 },
        { Thing::jukebox, 120.0, 15.0, 20000.0 }, { Thing::guitarAmplifier, 200.0, 25.0, 12000.0 },
        { Thing::megaphone, 1650.0, 200.0, 10000.0 }, { Thing::stationLoudspeaker, 1500.0, 130.0, 16000.0 },
        { Thing::cabinLoudspeaker, 1500.0, 100.0, 14000.0 }, { Thing::oldCinema, 1000.0, 0.0, 12000.0 },
        { Thing::door, 150.0, 0.0, 6000.0 }, { Thing::window, 200.0, 0.0, 10000.0 },
        { Thing::wall, 90.0, 0.0, 1000.0 }, { Thing::ceiling, 120.0, 0.0, 1500.0 },
        { Thing::parkedCar, 55.0, 0.0, 2000.0 }, { Thing::water, 200.0, 0.0, 2000.0 } }));

    const auto heard = passes (e.thing, e.plays);
    INFO ("thing " << static_cast<int> (e.thing) << ": " << heard << " dB at " << e.plays << " Hz");
    CHECK (heard > -6.0);

    if (e.below > 0.0)
    {
        INFO (passes (e.thing, e.below) << " dB at " << e.below << " Hz");
        CHECK (passes (e.thing, e.below) < heard - 15.0);
    }

    if (e.above > 0.0)
    {
        INFO (passes (e.thing, e.above) << " dB at " << e.above << " Hz");
        CHECK (passes (e.thing, e.above) < heard - 15.0);
    }
}

TEST_CASE ("An old cinema falls away as cinemas were set to until the 1970s", "[through]")
{
    // The Academy curve: level from 100 Hz to 1.6 kHz, 10 dB down at 5 kHz and 18 dB down at 8 kHz.
    const auto middle = passes (Thing::oldCinema, 1000.0);

    for (const auto& [hz, db, within] : { std::array { 100.0, 0.0, 3.0 }, std::array { 1600.0, 0.0, 3.0 },
                                          std::array { 5000.0, -10.0, 4.0 }, std::array { 8000.0, -18.0, 4.0 } })
    {
        const auto down = passes (Thing::oldCinema, hz) - middle;
        INFO (hz << " Hz: " << down << " dB");
        CHECK (std::abs (down - db) < within);
    }
}

TEST_CASE ("The amount closes a thing in on the sound, a little at a time", "[through]")
{
    struct Expected { Thing thing; double keeps, loses; }; // Hz
    const auto e = GENERATE (values<Expected> ({ { Thing::telephone, 1100.0, 120.0 }, { Thing::pocketRadio, 2300.0, 120.0 },
                                                 { Thing::water, 170.0, 5000.0 }, { Thing::door, 120.0, 5000.0 } }));
    auto before = 0.0;

    for (const auto amount : { 0.1f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        const auto now = passes (e.thing, e.loses, amount) - passes (e.thing, e.keeps, amount);
        INFO ("thing " << static_cast<int> (e.thing) << " at " << amount << ": " << now << " dB");
        CHECK (now < before);
        before = now;
    }

    CHECK (before < -15.0);
}

TEST_CASE ("A quiet sound is bent as much as a loud one", "[through]")
{
    const auto thing = GENERATE (Thing::telephone, Thing::megaphone, Thing::guitarAmplifier, Thing::valveRadio);
    const auto bent = [&] (float level) { const auto y = through (sine (900.0, level, 48000), thing); return toneDb (y, 2700.0) - toneDb (y, 900.0); };
    const auto loud = bent (0.5f), quiet = bent (0.01f);
    INFO ("thing " << static_cast<int> (thing) << ": " << loud << " dB loud, " << quiet << " dB quiet");
    CHECK (loud > -50.0);
    CHECK (std::abs (loud - quiet) < 0.5);
}

TEST_CASE ("What is in the way of a sound bends nothing", "[through]")
{
    const auto thing = GENERATE (Thing::headphones, Thing::door, Thing::window, Thing::wall, Thing::ceiling, Thing::parkedCar, Thing::water);
    const auto y = through (sine (100.0, 0.5f, 48000), thing);
    CHECK (toneDb (y, 200.0) < toneDb (y, 100.0) - 80.0);
    CHECK (toneDb (y, 300.0) < toneDb (y, 100.0) - 80.0);
}

TEST_CASE ("A stereo sound comes out of one small loudspeaker in the middle", "[through]")
{
    const auto x = soundLikeMusic (48000, 5);
    const Channels left { x, Signal (x.size(), 0.0f) };

    for (const auto thing : { Thing::telephone, Thing::pocketRadio, Thing::megaphone })
    {
        const auto y = through (left, thing);
        CHECK (y[0] == y[1]);
        CHECK (levelDb (y[0]) > -60.0);
    }

    // Two loudspeakers close together, or a wall between, keep some of it.
    for (const auto thing : { Thing::laptop, Thing::carRadio, Thing::wall })
    {
        const auto y = through (left, thing);
        const auto apart = levelDb (y[0], 4800) - levelDb (y[1], 4800);
        INFO ("thing " << static_cast<int> (thing) << ": " << apart << " dB apart");
        CHECK (apart > 2.0);
        CHECK (apart < 20.0);
    }
}

TEST_CASE ("In surround every channel keeps its own", "[through]")
{
    Channels x (6, Signal (24000, 0.0f));
    x[2] = soundLikeMusic (24000, 5);
    const auto y = through (x, Thing::telephone);
    CHECK (y[2] == through (x[2], Thing::telephone));

    for (const std::size_t c : { 0, 1, 3, 4, 5 })
        CHECK (isSilent (y[c], 0));
}

TEST_CASE ("In an Ambisonic field every sound stays where it was", "[through]")
{
    const auto thing = thingAt (GENERATE (everyThing()));
    const auto level = GENERATE (0.01f, 0.5f);
    const auto s = soundLikeMusic (48000, 6, level);

    // 10 degrees to the left: all round, left, up and ahead (AmbiX).
    constexpr auto left = 0.17364818f, ahead = 0.98480775f;
    Channels x { s, s, Signal (s.size(), 0.0f), s };

    for (std::size_t n = 0; n < s.size(); ++n)
    {
        x[1][n] *= left;
        x[3][n] *= ahead;
    }

    const auto y = through (x, thing, 1.0f, 512, 48000.0, true);
    auto furthest = 0.0f, most = 0.0f;

    for (std::size_t n = 0; n < s.size(); ++n)
    {
        most = std::max (most, std::abs (y[0][n]));
        furthest = std::max ({ furthest, std::abs (y[1][n] - left * y[0][n]), std::abs (y[3][n] - ahead * y[0][n]) });
    }

    // As loud as the same sound on a track of its own, too.
    const auto alone = loudness (through (s, thing));
    INFO ("thing " << static_cast<int> (thing) << ": off by " << furthest / most << ", " << loudness (y[0]) << " dB against " << alone);
    CHECK (furthest < 1.0e-5f * most);
    CHECK (isSilent (y[2], 0));
    CHECK (std::abs (loudness (y[0]) - alone) < 0.5);
}

TEST_CASE ("What a sound is played through sounds the same in any lengths", "[through]")
{
    const auto thing = GENERATE (Thing::telephone, Thing::laptop, Thing::wall);
    const auto amount = GENERATE (1.0f, 0.4f, 0.01f);
    const Channels x { testing::noise (24000, 7), testing::noise (24000, 8) };
    const auto whole = through (x, thing, amount, 24000);
    CHECK (through (x, thing, amount, 1) == whole);
    CHECK (through (x, thing, amount, 37) == whole);
    CHECK (through (x, thing, amount, 512) == whole);
}

TEST_CASE ("Changing what a sound is played through, or how far, never clicks", "[through]")
{
    const auto thing = thingAt (GENERATE (everyThing()));
    const auto length = std::size_t { 24000 };
    const auto note = sine (180.0, 0.25f, 5 * length);
    PlayedThrough played;
    played.prepare (48000.0);
    auto x = note;
    const auto play = [&] (std::size_t part, Thing next, float amount) { auto* at = x.data() + part * length; played.process (&at, 1, next, amount, length); };
    play (0, Thing::nothing, 1.0f);
    play (1, thing, 1.0f);
    play (2, thing, 0.0f);
    play (3, thing, 1.0f);
    play (4, Thing::pocketRadio, 1.0f);

    // No sample jumps much further than the note does itself, before, through or after. The
    // thing's edges ring for a moment as they come in, by no more than half as much again.
    const auto most = std::max ({ steepest (note), steepest (through (note, thing), length), steepest (through (note, Thing::pocketRadio), length) });
    INFO ("thing " << static_cast<int> (thing) << ": " << steepest (x) << " against " << most);
    CHECK (steepest (x) <= most * 1.5f);

    // And turned to nothing, once that is done, it is the note again, exactly.
    CHECK (std::equal (note.begin() + 3 * length - 6000, note.begin() + 3 * length, x.begin() + 3 * length - 6000));
}

TEST_CASE ("The amount can jump from any place to any other without a click", "[through]")
{
    struct Jump { float from, to; };
    const auto thing = thingAt (GENERATE (everyThing()));
    const auto jump = GENERATE (values<Jump> ({ { 0.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, 0.01f }, { 0.01f, 1.0f }, { 0.3f, 1.0f }, { 1.0f, 0.3f } }));
    const std::size_t at = 24000, length = 72000;
    auto click = 0.0, settled = 0.0;

    // Wherever in the wave it happens: a note this low is so smooth that the least break shows in its third difference.
    for (auto turn = 0; turn < 8; ++turn)
    {
        auto x = sine (110.0, 0.25f, length + 440);
        x.erase (x.begin(), x.begin() + turn * 55);
        PlayedThrough played;
        played.prepare (48000.0);

        for (std::size_t from = 0; from < length; from += 480)
        {
            auto* part = x.data() + from;
            played.process (&part, 1, thing, from < at ? jump.from : jump.to, 480);
        }

        const auto breaks = [&] (std::size_t from, std::size_t to)
        {
            auto most = 0.0;

            for (auto i = from; i < to; ++i)
                most = std::max (most, std::abs (static_cast<double> (x[i]) - 3.0 * x[i - 1] + 3.0 * x[i - 2] - x[i - 3]));

            return most;
        };

        click = std::max (click, breaks (at, at + 24000));
        settled = std::max ({ settled, breaks (at - 6000, at), breaks (length - 6000, length) });
    }

    const auto db = [] (double g) { return 20.0 * std::log10 (std::max (g / 0.25, 1.0e-10)); };
    INFO ("thing " << static_cast<int> (thing) << " from " << jump.from << " to " << jump.to << ": " << db (click) << " dB, and " << db (settled) << " dB before and after");
    CHECK (db (click) < std::max (-50.0, db (settled) + 6.0));
}

TEST_CASE ("After a silence a sound starts as the first one did, and silence stays silent", "[through]")
{
    const auto thing = thingAt (GENERATE (everyThing()));
    const auto note = soundLikeMusic (12000, 11);
    Signal x = note;
    x.resize (12000 + 150001, 0.0f); // three seconds and an odd sample
    x.insert (x.end(), note.begin(), note.end());
    const auto y = through (x, thing, 1.0f, 480);
    INFO ("thing " << static_cast<int> (thing));
    CHECK (std::equal (y.begin(), y.begin() + 12000, y.end() - 12000));
    CHECK (isSilent (Signal (y.begin(), y.end() - 12000), 12000 + 96000));
    CHECK (isSilent (through (Signal (48000, 0.0f), thing), 0));
}

TEST_CASE ("Broken input is not kept, and no rate or level is too much", "[through]")
{
    const auto thing = thingAt (GENERATE (everyThing()));
    PlayedThrough played;
    played.prepare (48000.0);

    for (const auto bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0e30f })
    {
        Signal broken (100, bad), after = soundLikeMusic (24000, 3);
        auto* at = broken.data();
        played.process (&at, 1, thing, 1.0f, broken.size());
        at = after.data();
        played.process (&at, 1, thing, bad, 64); // nor may a broken amount stick
        at += 64;
        played.process (&at, 1, thing, 1.0f, after.size() - 64);
        CHECK (std::all_of (broken.begin(), broken.end(), [] (float s) { return std::isfinite (s); }));
        CHECK (std::all_of (after.begin(), after.end(), [] (float s) { return std::abs (s) < 4.0f; }));
        CHECK (levelDb (after, 12000) > -60.0);
    }

    for (const auto rate : { 8000.0, 11025.0, 44100.0, 96000.0, 192000.0, 384000.0 })
    {
        for (const auto level : { 1.0e-6f, 1.0f, 100.0f })
        {
            auto x = testing::noise (static_cast<std::size_t> (rate / 8.0), 5);

            for (auto& s : x)
                s *= level;

            const auto y = through (x, thing, 1.0f, 512, rate);
            INFO ("thing " << static_cast<int> (thing) << " at " << rate << " Hz, level " << level);
            CHECK (std::all_of (y.begin(), y.end(), [=] (float s) { return std::abs (s) < 8.0f * level; }));
        }
    }
}

TEST_CASE ("It sounds alike at every sample rate", "[through]")
{
    const auto thing = thingAt (GENERATE (everyThing()));
    const auto at = [&] (double rate, double hz)
    {
        const auto x = sine (hz, 0.1f, static_cast<std::size_t> (rate), rate);
        return toneDb (through (x, thing, 1.0f, 512, rate), hz, rate) - toneDb (x, hz, rate);
    };

    for (const auto hz : { 100.0, 1000.0, 5000.0 })
    {
        INFO ("thing " << static_cast<int> (thing) << ", " << hz << " Hz: " << at (44100.0, hz) << " dB at 44.1 kHz, " << at (96000.0, hz) << " dB at 96 kHz");
        CHECK (std::abs (at (44100.0, hz) - at (96000.0, hz)) < 1.5);
    }
}

TEST_CASE ("Playing a sound through something takes no memory", "[through]")
{
    PlayedThrough played;
    Signal l = testing::noise (4096, 1), r = testing::noise (4096, 2);
    std::array<float*, 2> at { l.data(), r.data() };
    testing::AllocationCounter counter;

    for (const auto isField : { false, true })
    {
        played.prepare (48000.0, isField);

        for (std::size_t thing = 0; thing < PlayedThrough::numThings; ++thing)
            for (const auto amount : { 1.0f, 0.3f, 0.0f })
                played.process (at.data(), 2, static_cast<Thing> (thing), amount, l.size());
    }

    played.reset();
    CHECK (counter.count() == 0);
    CHECK (counter.freed() == 0);
}

TEST_CASE ("No two things are alike", "[through]")
{
    const auto x = soundLikeMusic (24000, 3);
    std::vector<Signal> heard;

    for (auto i = 1; i < static_cast<int> (PlayedThrough::numThings); ++i)
        heard.push_back (through (x, thingAt (i)));

    for (std::size_t a = 0; a < heard.size(); ++a)
    {
        for (auto b = a + 1; b < heard.size(); ++b)
        {
            Signal apart (x.size());

            for (std::size_t n = 0; n < x.size(); ++n)
                apart[n] = heard[a][n] - heard[b][n];

            INFO ("things " << a + 1 << " and " << b + 1 << ": " << levelDb (apart) - levelDb (heard[a]) << " dB");
            CHECK (levelDb (apart) > levelDb (heard[a]) - 20.0);
        }
    }
}
