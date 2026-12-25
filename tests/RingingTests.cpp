#include <drenched/Ringing.h>
#include <drenched/WetEqualiser.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <string>

using namespace drenched;

namespace
{
    /** Noise that dies away smoothly (60 dB in `seconds`), and tones that die away at their
        own pace: `level` is against the noise's own at the start. */
    struct Tone { double hertz, level, seconds; };

    struct TailOf
    {
        double rate = 48000.0, seconds = 0.8;
        std::vector<Tone> tones {};
        std::size_t distinct = 4; // paths with a sound of their own: 1 is a mono file, 2 a stereo one
        double steady = 0.0;      // a tone at 8 kHz that never dies away
        double lows = 0.0;        // seconds the noise below 300 Hz takes, if it isn't `seconds`
        double lowPass = 0.0;     // Hz, steeply
        std::size_t toneIn = 4;   // the one path with the tones in it, or 4 for all of them
    };

    /** The same random numbers with every compiler's library. */
    float noise (std::mt19937& random) { return static_cast<float> (1.7320508 * (static_cast<double> (random()) / 2147483648.0 - 1.0)); }

    ImpulseResponseSet tail (const TailOf& of, unsigned seed)
    {
        ImpulseResponseSet set;
        set.sampleRate = of.rate;
        std::mt19937 random (seed);
        const auto length = static_cast<std::size_t> (of.rate * std::max ({ of.seconds, of.lows, 0.3 }) * 1.2);
        std::vector<std::vector<float>> made;

        for (std::size_t p = 0; p < of.distinct; ++p)
        {
            auto& path = made.emplace_back();
            auto low = 0.0;
            Biquad filters[4];

            for (auto& filter : filters)
                filter.setCoefficients (Biquad::lowPass (of.rate, of.lowPass > 0.0 ? of.lowPass : 1000.0, 0.7));

            for (std::size_t n = 0; n < length; ++n)
            {
                const auto t = static_cast<double> (n) / of.rate;
                const auto x = static_cast<double> (noise (random));
                auto v = x * std::pow (10.0, -3.0 * t / of.seconds);

                if (of.lows > 0.0)
                {
                    low += 2.0 * std::numbers::pi * 300.0 / of.rate * (x - low);
                    v += low * (std::pow (10.0, -3.0 * t / of.lows) - std::pow (10.0, -3.0 * t / of.seconds));
                }

                if (of.lowPass > 0.0)
                    for (auto& filter : filters)
                        v = filter.processSample (static_cast<float> (v));

                if (of.toneIn == 4 || of.toneIn == p)
                    for (const auto& tone : of.tones)
                        v += tone.level * std::sin (2.0 * std::numbers::pi * tone.hertz * t + static_cast<double> (p)) * std::pow (10.0, -3.0 * t / tone.seconds);

                path.push_back (static_cast<float> (v + of.steady * std::sin (2.0 * std::numbers::pi * 8000.0 * t)));
            }
        }

        // A mono file plays straight through on each side, a stereo one's sides each on their own.
        const std::vector<float> silence (length);
        set.paths = { made[0], of.distinct > 2 ? made[1] : silence, of.distinct > 2 ? made[2] : silence, made[of.distinct > 2 ? 3 : of.distinct - 1] };
        return set;
    }

    std::string said (const std::vector<Ringing>& found)
    {
        std::string names;

        for (const auto& ringing : found)
            names += std::to_string (ringing.hertz) + " Hz " + std::to_string (ringing.excessDb) + " dB, ";

        return names.empty() ? "nothing" : names;
    }

    bool names (const std::vector<Ringing>& found, double hertz)
    {
        return std::any_of (found.begin(), found.end(), [hertz] (const Ringing& ringing) { return std::abs (ringing.hertz / hertz - 1.0) < 0.01; });
    }
}

TEST_CASE ("A tail that dies away smoothly rings nowhere, long or short, mono or true stereo", "[ringing]")
{
    for (const auto rate : { 44100.0, 96000.0 })
        for (const auto seconds : { 0.2, 0.6, 2.5 })
            for (const std::size_t distinct : { std::size_t { 1 }, std::size_t { 2 }, std::size_t { 4 } })
                for (unsigned seed = 1; seed <= (seconds > 2.0 ? 1 : 5); ++seed)
                {
                    const auto found = findRinging (tail ({ .rate = rate, .seconds = seconds, .distinct = distinct }, seed));
                    INFO (rate << " Hz, " << seconds << " s, " << distinct << " paths, seed " << seed << ": " << said (found));
                    CHECK (found.empty());
                }
}

TEST_CASE ("Neither does one whose sound stops short, or whose lows last longer", "[ringing]")
{
    for (unsigned seed = 1; seed <= 6; ++seed)
    {
        const auto dull = findRinging (tail ({ .lowPass = 5000.0 }, seed));
        const auto boomy = findRinging (tail ({ .seconds = 0.5, .lows = 2.0 }, seed));
        INFO ("seed " << seed << ": " << said (dull) << " and " << said (boomy));
        CHECK (dull.empty());
        CHECK (boomy.empty());
    }
}

TEST_CASE ("A mono file rings nowhere either once its paths differ a little, or are played across", "[ringing]")
{
    for (unsigned seed = 1; seed <= 12; ++seed)
    {
        auto set = tail ({ .seconds = 0.5, .distinct = 1 }, seed);
        std::mt19937 random (seed + 100);
        const auto length = set.length();

        // Dithered once per path, which makes them differ by next to nothing, and at
        // Cross-feed's levels.
        for (std::size_t p = 0; p < 4; ++p)
            for (std::size_t n = 0; n < length; ++n)
                set.paths[p][n] = (p == 0 || p == 3 ? 0.9f * set.paths[0][n] : 0.4f * set.paths[3][n]) + 1.0e-4f * noise (random);

        const auto found = findRinging (set);
        INFO ("seed " << seed << ": " << said (found));
        CHECK (found.empty());
    }
}

TEST_CASE ("A hum or whistle that a recording ends in isn't its room ringing", "[ringing]")
{
    for (unsigned seed = 1; seed <= 4; ++seed)
    {
        const auto found = findRinging (tail ({ .seconds = 0.5, .steady = 0.003, .lows = 2.5 }, seed));
        INFO ("seed " << seed << ": " << said (found));
        CHECK (found.empty());
    }
}

TEST_CASE ("The frequencies that ring on are found, strongest first, with a bell for each", "[ringing]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto set = tail ({ .rate = rate, .tones = { { 173.0, 0.25, 2.0 }, { 1210.0, 0.12, 1.6 } } }, 3);
        const auto found = findRinging (set);
        INFO (rate << " Hz: " << said (found));
        REQUIRE (found.size() == 2);
        CHECK (names ({ found[0] }, 173.0));
        CHECK (names ({ found[1] }, 1210.0));
        CHECK (found[0].excessDb > found[1].excessDb);

        for (const auto& ringing : found)
        {
            CHECK (ringing.cutDb < -3.0);
            CHECK (ringing.cutDb >= -12.0);
            CHECK (ringing.q >= 2.0);
            CHECK (ringing.q <= 10.0);
        }

        CHECK (findRinging (set, 1).size() == 1);
        CHECK (findRinging (set, 0).empty());
    }
}

TEST_CASE ("They are found from the lowest notes a room rings at to the highest, in one path or all", "[ringing]")
{
    for (const auto& [hertz, level] : { std::pair { 52.0, 0.25 }, std::pair { 97.0, 0.25 }, std::pair { 640.0, 0.15 }, std::pair { 8500.0, 0.15 } })
        for (const std::size_t distinct : { std::size_t { 1 }, std::size_t { 2 }, std::size_t { 4 } })
        {
            const auto found = findRinging (tail ({ .tones = { { hertz, level, 2.0 } }, .distinct = distinct }, 7));
            INFO (hertz << " Hz in " << distinct << " paths: " << said (found));
            CHECK (found.size() == 1);
            CHECK (names (found, hertz));
        }

    const auto found = findRinging (tail ({ .tones = { { 410.0, 0.3, 2.0 } }, .toneIn = 2 }, 9));
    INFO ("410 Hz in one path of four: " << said (found));
    CHECK (found.size() == 1);
    CHECK (names (found, 410.0));
}

TEST_CASE ("Two that are close are both found", "[ringing]")
{
    for (const auto& [low, high] : { std::pair { 60.0, 75.0 }, std::pair { 100.0, 130.0 }, std::pair { 900.0, 1100.0 } })
    {
        const auto found = findRinging (tail ({ .tones = { { low, 0.3, 2.0 }, { high, 0.25, 2.0 } } }, 11));
        INFO (low << " and " << high << " Hz: " << said (found));
        CHECK (found.size() == 2);
        CHECK (names (found, low));
        CHECK (names (found, high));
    }
}

TEST_CASE ("The bells bring what rings back among its neighbours", "[ringing]")
{
    for (const auto hertz : { 71.3, 240.0, 3130.0 })
    {
        const auto set = tail ({ .tones = { { hertz, 0.2, 1.8 } } }, 5);
        const auto before = findRinging (set);
        INFO (hertz << " Hz: " << said (before));
        REQUIRE (before.size() == 1);

        auto bands = WetEqualiser::flat;
        bands[6] = { static_cast<float> (before[0].hertz), static_cast<float> (before[0].cutDb), static_cast<float> (before[0].q), EqBand::Shape::bell };
        auto played = set;

        for (auto& path : played.paths)
        {
            WetEqualiser equaliser;
            equaliser.prepare (48000.0);
            equaliser.setBands (bands);
            equaliser.reset();
            equaliser.process (0, path.data(), path.size());

            // It cuts where the ring is, not only near it.
            CHECK (equaliser.magnitudeDb (hertz) == Catch::Approx (before[0].cutDb).margin (1.5));
        }

        const auto after = findRinging (played);
        INFO ("then " << said (after));
        CHECK ((after.empty() || after[0].excessDb < before[0].excessDb - 5.0));
    }
}

TEST_CASE ("Several answers of one reverb are judged as one tail", "[ringing]")
{
    std::vector<ImpulseResponseSet> answers;

    for (unsigned seed = 21; seed <= 23; ++seed)
        answers.push_back (tail ({ .tones = { { 310.0, 0.25, 2.0 } } }, seed));

    CHECK (names (findRinging (answers), 310.0));
    CHECK (findRinging (answers).size() == 1);

    // What only one of them has counts for a third of what it does in that one.
    for (std::size_t a = 1; a < 3; ++a)
        answers[a] = tail ({}, 30 + static_cast<unsigned> (a));

    for (auto& path : answers[2].paths) // they needn't be of one length
        path.resize (path.size() * 3 / 4);

    CHECK (findRinging (answers)[0].excessDb == Catch::Approx (findRinging (answers[0])[0].excessDb - 4.8).margin (2.0));
    answers.erase (answers.begin());
    CHECK (findRinging (answers).empty());
}

TEST_CASE ("Finding what rings copes with nothing, silence and values that aren't numbers", "[ringing]")
{
    CHECK (findRinging (std::span<const ImpulseResponseSet>()).empty());
    CHECK (findRinging (ImpulseResponseSet()).empty());
    auto set = tail ({ .seconds = 0.5 }, 1);
    set.sampleRate = 0.0;
    CHECK (findRinging (set).empty());

    for (const auto rate : { 0.1, 100.0, 8000.0, 1.0e6 })
    {
        set.sampleRate = rate;
        findRinging (set); // finishes, whatever it finds
    }

    set.sampleRate = 48000.0;
    set.paths[0][10] = std::numeric_limits<float>::quiet_NaN();
    CHECK (findRinging (set).empty());

    for (auto& path : set.paths)
        std::fill (path.begin(), path.end(), 0.0f);

    CHECK (findRinging (set).empty());
    set.paths = {};
    set.paths[0] = { 1.0f };
    CHECK (findRinging (set).empty());
}
