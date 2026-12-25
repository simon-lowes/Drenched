#include <drenched/Ambisonics.h>
#include <drenched/ConvolutionReverb.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/KernelBuilder.h>
#include <drenched/RecordedEnd.h>
#include <drenched/RecordedResponse.h>
#include <drenched/Spaces.h>

#include "TestHelpers.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <random>
#include <vector>

using namespace drenched;

namespace
{
    using Channels = std::vector<std::vector<float>>;
    using Decay = std::array<float, 8>;

    constexpr Decay hall { 2.4f, 2.2f, 2.1f, 2.0f, 1.8f, 1.5f, 1.1f, 0.8f };
    constexpr Decay quarry { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.4f, 0.4f, 0.3f };
    constexpr auto toItsEnd = std::numeric_limits<double>::infinity();

    /** Uniform noise that is the same on every platform, which testing::noise() isn't. */
    std::vector<float> hissOf (std::size_t length, unsigned seed)
    {
        std::mt19937 rng (seed);
        std::vector<float> v (length);

        for (auto& s : v)
            s = static_cast<float> (static_cast<double> (rng()) * (2.0 / 4294967296.0) - 1.0);

        return v;
    }

    /** A room with a known decay: a direct sound, then noise that dies away in each octave band
        with that band's RT60. */
    std::vector<float> roomOf (const Decay& decaySeconds, double seconds, double sampleRate, unsigned seed)
    {
        std::vector<float> room (static_cast<std::size_t> (seconds * sampleRate));

        for (std::size_t b = 0; b < 8; ++b)
        {
            const auto centre = static_cast<double> (decayBandCentres[b]);

            if (centre * std::sqrt (2.0) >= 0.5 * sampleRate)
                continue;

            const auto band = testing::octaveBand (hissOf (room.size(), 8 * seed + static_cast<unsigned> (b)), sampleRate, centre);

            for (std::size_t n = 0; n < room.size(); ++n)
                room[n] += band[n] * static_cast<float> (std::pow (10.0, -3.0 * static_cast<double> (n) / (sampleRate * static_cast<double> (decaySeconds[b]))));
        }

        room.front() += 3.0f;
        return room;
    }

    /** A recording of that room: both inputs to both outputs, after 20 ms of nothing. */
    Channels recordingOf (const Decay& decaySeconds, double seconds, double sampleRate = 48000.0, int channels = 4)
    {
        Channels file;

        for (int c = 0; c < channels; ++c)
        {
            auto room = roomOf (decaySeconds, seconds, sampleRate, 100u + static_cast<unsigned> (c));
            room.insert (room.begin(), static_cast<std::size_t> (0.02 * sampleRate), 0.0f);
            file.push_back (std::move (room));
        }

        return file;
    }

    /** The recorder's hiss, this far under the room at its start in every band. */
    void addHiss (Channels& file, double db)
    {
        for (std::size_t c = 0; c < file.size(); ++c)
        {
            const auto hiss = hissOf (file[c].size(), 900u + static_cast<unsigned> (c));

            for (std::size_t n = 0; n < file[c].size(); ++n)
                file[c][n] += static_cast<float> (std::pow (10.0, db / 20.0)) * hiss[n];
        }
    }

    /** The echo off a far wall, `at` seconds after the direct sound and `db` against it. */
    void addEcho (Channels& file, const Decay& decaySeconds, double at, double db, double sampleRate = 48000.0)
    {
        const auto from = static_cast<std::size_t> ((0.02 + at) * sampleRate);

        for (std::size_t c = 0; c < file.size(); ++c)
        {
            const auto echo = roomOf (decaySeconds, static_cast<double> (file[c].size() - from) / sampleRate, sampleRate, 300u + static_cast<unsigned> (c));

            for (std::size_t n = 0; n < std::min (echo.size(), file[c].size() - from); ++n)
                file[c][from + n] += static_cast<float> (std::pow (10.0, db / 20.0)) * echo[n];
        }
    }

    /** Ends the room `seconds` after its direct sound, faded out over the last `fade`. The file
        goes on in silence when it is told to. */
    void endAt (Channels& file, double seconds, double fade, bool silenceAfter, double sampleRate = 48000.0)
    {
        const auto end = static_cast<std::size_t> ((0.02 + seconds) * sampleRate), over = static_cast<std::size_t> (fade * sampleRate);

        for (auto& c : file)
        {
            for (std::size_t n = end - over; n < c.size(); ++n)
                c[n] *= n < end ? static_cast<float> (static_cast<double> (end - n) / static_cast<double> (over)) : 0.0f;

            if (! silenceAfter)
                c.resize (end);
        }
    }

    ImpulseResponseRequest requestFor (const std::shared_ptr<const RecordedResponse>& recorded, LoadedEnd end = LoadedEnd::natural, double sampleRate = 48000.0)
    {
        ImpulseResponseRequest r;
        r.sampleRate = sampleRate;
        r.recorded = recorded;
        r.decaySeconds = recorded->room.decaySeconds;
        r.loadedEnd = end;
        return r;
    }

    /** How loud each octave band of a response is over time, all its paths together. */
    class Levels
    {
    public:
        explicit Levels (const ImpulseResponseSet& set) : rate (set.sampleRate)
        {
            for (std::size_t b = 0; b < 8; ++b)
            {
                // The energy up to each sample.
                sums[b].assign (set.length() + 1, 0.0);

                for (const auto& path : set.paths)
                {
                    const auto band = testing::octaveBand (path, rate, static_cast<double> (decayBandCentres[b]));

                    for (std::size_t n = 0; n < band.size(); ++n)
                        sums[b][n + 1] += static_cast<double> (band[n]) * band[n];
                }

                for (std::size_t n = 1; n < sums[b].size(); ++n)
                    sums[b][n] += sums[b][n - 1];
            }
        }

        /** In the 0.2 seconds from `at` seconds after the direct sound, in dB. */
        double operator() (std::size_t band, double at) const
        {
            const auto last = sums[band].size() - 1;
            const auto from = std::min (last, static_cast<std::size_t> ((at + 0.001) * rate)), to = std::min (last, from + static_cast<std::size_t> (0.2 * rate));
            return 10.0 * std::log10 (sums[band][to] - sums[band][from] + 1.0e-30);
        }

    private:
        double rate;
        std::array<std::vector<double>, 8> sums;
    };

    /** The room itself, without a recorder: other noise, the same decays. */
    ImpulseResponseSet roomItself (const Decay& decaySeconds, double seconds, double sampleRate = 48000.0)
    {
        ImpulseResponseSet set;
        set.sampleRate = sampleRate;

        for (std::size_t p = 0; p < 4; ++p)
        {
            set.paths[p] = roomOf (decaySeconds, seconds, sampleRate, 500u + static_cast<unsigned> (p));
            set.paths[p].insert (set.paths[p].begin(), static_cast<std::size_t> (0.001 * sampleRate), 0.0f);
        }

        return set;
    }

    /** How far a response strays from how that room dies away, in dB, at its worst from `from`
        seconds until the room is `down` dB down. Both heard through the same filters, which
        let some of a neighbouring band's longer decay through. */
    double strayFrom (const Levels& set, const Levels& room, double from, double down, std::size_t firstBand = 0, std::size_t lastBand = 7)
    {
        auto worst = 0.0;

        for (auto b = firstBand; b <= lastBand; ++b)
            for (auto at = from;; at += 0.2)
            {
                const auto level = room (b, at) - room (b, 0.03);

                if (level < -down)
                    break;

                worst = std::max (worst, std::abs (set (b, at) - set (b, 0.03) - level));
            }

        return worst;
    }

    double strayFrom (const ImpulseResponseSet& set, const Levels& room, double from, double down, std::size_t firstBand = 0, std::size_t lastBand = 7)
    {
        return strayFrom (Levels (set), room, from, down, firstBand, lastBand);
    }

    /** The hall itself, at 48 kHz. */
    const Levels& theHall()
    {
        static const Levels levels (roomItself (hall, 3.0));
        return levels;
    }

    double seconds (const ImpulseResponseSet& set)
    {
        return static_cast<double> (set.length()) / set.sampleRate;
    }

    double energyAfter (const std::vector<float>& x, std::size_t from)
    {
        auto sum = 0.0;

        for (auto n = from; n < x.size(); ++n)
            sum += static_cast<double> (x[n]) * x[n];

        return sum;
    }

    bool allFinite (const ImpulseResponseSet& set)
    {
        return std::all_of (set.paths.begin(), set.paths.end(), [] (const auto& path) { return std::all_of (path.begin(), path.end(), [] (float v) { return std::isfinite (v); }); });
    }
}

TEST_CASE ("How a recording ends is measured in every band", "[recorded][ending]")
{
    auto file = recordingOf (hall, 3.0);
    addHiss (file, -45.0);
    const auto recorded = prepareRecordedResponse (file, 48000.0, "hall");
    const auto& ending = recorded->ending;

    REQUIRE (ending.known);
    CHECK (ending.audible);

    for (std::size_t b = 0; b < 8; ++b)
    {
        CAPTURE (b);
        const auto rt = static_cast<double> (hall[b]);
        CHECK (static_cast<double> (ending.bands[b].decaySeconds) == Catch::Approx (rt).epsilon (0.15));

        // It is good until it is 10 dB over its hiss: 35 dB down.
        CHECK (static_cast<double> (ending.bands[b].leavesAt) == Catch::Approx (35.0 / 60.0 * rt).margin (0.12 * rt));
        CHECK (ending.bands[b].room > 0.75f);
    }
}

TEST_CASE ("A noisy recording dies away as its room did instead of stopping at its hiss", "[recorded][ending]")
{
    const auto hiss = GENERATE (-35.0, -45.0, -55.0);
    CAPTURE (hiss);
    auto file = recordingOf (hall, 3.0);
    addHiss (file, hiss);
    const auto recorded = prepareRecordedResponse (file, 48000.0, "hall");
    const auto cut = renderImpulseResponse (requestFor (recorded, LoadedEnd::cut));
    const auto natural = renderImpulseResponse (requestFor (recorded));

    // Cut, it stops while the room can still be heard. Dying away, it is where the room would
    // have been, down to 60 dB under its start.
    CHECK (strayFrom (cut, theHall(), 0.2, 60.0, 2) > 15.0);
    CHECK (strayFrom (natural, theHall(), 0.2, 60.0, 2) < (hiss > -40.0 ? 6.5 : 4.0));
    CHECK (strayFrom (natural, theHall(), 0.2, 60.0, 0, 1) < 6.5);
    CHECK (seconds (natural) > seconds (cut) + 0.4);
    CHECK (allFinite (natural));
}

TEST_CASE ("Until a band is left it plays as it was recorded", "[recorded][ending]")
{
    auto file = recordingOf (hall, 3.0);
    addHiss (file, -45.0);
    const auto recorded = prepareRecordedResponse (file, 48000.0, "hall");
    const auto cut = renderImpulseResponse (requestFor (recorded, LoadedEnd::cut));
    const auto natural = renderImpulseResponse (requestFor (recorded));

    auto first = 10.0;

    for (const auto& band : recorded->ending.bands)
        first = std::min (first, static_cast<double> (band.leavesAt));

    // They differ by one gain: a longer response is as loud as a whole, so a little quieter at first.
    REQUIRE (first > 0.3);
    const auto to = static_cast<std::size_t> ((first - 0.03) * 48000.0);

    for (std::size_t p = 0; p < 4; ++p)
    {
        auto both = 0.0, own = 0.0, off = 0.0;

        for (std::size_t n = 0; n < to; ++n)
        {
            both += static_cast<double> (cut.paths[p][n]) * natural.paths[p][n];
            own += static_cast<double> (cut.paths[p][n]) * cut.paths[p][n];
        }

        const auto gain = both / own;
        CHECK (gain == Catch::Approx (1.0).margin (0.02));

        for (std::size_t n = 0; n < to; ++n)
            off += std::pow (static_cast<double> (natural.paths[p][n]) - gain * cut.paths[p][n], 2.0);

        CHECK (10.0 * std::log10 (off / own) < -90.0);
    }
}

TEST_CASE ("A recording isn't left any sooner than it has to be", "[recorded][ending]")
{
    // The room itself, with its own echoes, is more than noise of the same level, so all of what
    // is good counts, most of all in a small one: a tenth of a second can be 20 dB of it.
    struct Place
    {
        float decay;
        double hiss, stops, fade;      // dB, and seconds after the direct sound
        std::optional<double> goodFor;
        double from, to;               // still the recording's own there
    };

    // Until it is 10 dB over its hiss, in a file that just stops, and in one known to be a room's
    // that was faded out at its end.
    const auto place = GENERATE (Place { 1.3f, -50.0, 1.9, 0.0, {}, 0.65, 0.73 },
                                 Place { 0.3f, -120.0, 0.25, 0.0, {}, 0.1, 0.15 },
                                 Place { 0.6f, -120.0, 0.5, 0.05, toItsEnd, 0.31, 0.36 });
    CAPTURE (place.decay);
    Decay decay;
    decay.fill (place.decay);
    auto file = recordingOf (decay, 2.0);
    addHiss (file, place.hiss);
    endAt (file, place.stops, place.fade, false);

    const auto recorded = prepareRecordedResponse (file, 48000.0, "room", {}, place.goodFor);
    REQUIRE (recorded->ending.audible);
    const auto natural = renderImpulseResponse (requestFor (recorded));

    for (std::size_t p = 0; p < 4; ++p)
    {
        auto both = 0.0, own = 0.0, played = 0.0;

        // The file starts 20 ms before the direct sound, the response 1 ms.
        for (auto n = static_cast<std::size_t> (place.from * 48000.0); n < static_cast<std::size_t> (place.to * 48000.0); ++n)
        {
            const auto x = static_cast<double> (file[p][n + 960]), y = static_cast<double> (natural.paths[p][n + 48]);
            both += x * y;
            own += x * x;
            played += y * y;
        }

        CHECK (both / std::sqrt (own * played) > 0.99);
    }
}

TEST_CASE ("A clean recording plays as it always has", "[recorded][ending]")
{
    // 90 dB of decay and no hiss: there is nothing to add to it.
    constexpr Decay room { 0.9f, 0.9f, 0.8f, 0.8f, 0.7f, 0.6f, 0.5f, 0.4f };
    const auto recorded = prepareRecordedResponse (recordingOf (room, 1.4), 48000.0, "room");
    CHECK (recorded->ending.known);
    CHECK_FALSE (recorded->ending.audible);
    CHECK (recorded->longResponses.length() == 0);

    const auto cut = renderImpulseResponse (requestFor (recorded, LoadedEnd::cut));
    const auto natural = renderImpulseResponse (requestFor (recorded));
    CHECK (natural.paths == cut.paths);
}

TEST_CASE ("A short response has no room to carry on", "[recorded][ending]")
{
    // A loudspeaker cabinet: 60 ms, stopped in full flow.
    constexpr Decay cabinet { 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f };
    const auto recorded = prepareRecordedResponse (recordingOf (cabinet, 0.06, 48000.0, 1), 48000.0, "cabinet");
    CHECK_FALSE (recorded->ending.known);
    CHECK (renderImpulseResponse (requestFor (recorded)).paths == renderImpulseResponse (requestFor (recorded, LoadedEnd::cut)).paths);
}

TEST_CASE ("A gated reverb stays gated", "[recorded][ending]")
{
    // Shut while the room has hardly begun to die away, and 30 dB down, where it can be told how it does.
    const auto shuts = GENERATE (0.3, 1.1);
    CAPTURE (shuts);
    auto file = recordingOf (hall, 1.5);

    SECTION ("with silence after it") { endAt (file, shuts, 0.005, true); }
    SECTION ("with a slower release") { endAt (file, shuts + 0.06, 0.06, true); }
    SECTION ("in a file that ends with it") { endAt (file, shuts + 0.06, 0.06, false); }

    SECTION ("with hiss after it")
    {
        endAt (file, shuts, 0.005, true);
        addHiss (file, -60.0);
    }

    const auto recorded = prepareRecordedResponse (file, 48000.0, "gated");
    const auto cut = renderImpulseResponse (requestFor (recorded, LoadedEnd::cut));
    const auto natural = renderImpulseResponse (requestFor (recorded));
    const auto after = static_cast<std::size_t> ((shuts + 0.1) * 48000.0);

    for (std::size_t p = 0; p < 4; ++p)
        CHECK (energyAfter (natural.paths[p], after) <= 1.0e-6 + 1.01 * energyAfter (cut.paths[p], after));
}

TEST_CASE ("A recording that was cut short rings on", "[recorded][ending]")
{
    // The file stops 25 dB down, or 40, in the middle of the room's decay.
    const auto stops = GENERATE (0.8, 1.3);
    CAPTURE (stops);
    auto file = recordingOf (hall, 3.0);

    for (auto& c : file)
        c.resize (static_cast<std::size_t> ((0.02 + stops) * 48000.0));

    const auto recorded = prepareRecordedResponse (file, 48000.0, "hall");
    CHECK (recorded->ending.audible);
    const auto natural = renderImpulseResponse (requestFor (recorded));
    CHECK (strayFrom (natural, theHall(), 0.2, 55.0, 2) < 5.0);
    CHECK (seconds (natural) > 2.0);
}

TEST_CASE ("Hiss in the middle of a recording isn't taken for the room", "[recorded][ending]")
{
    // The maker cut the recorder's hiss off, but only from 3 seconds on.
    auto file = recordingOf (hall, 4.0);
    addHiss (file, -40.0);

    for (auto& c : file)
        for (auto n = static_cast<std::size_t> (3.0 * 48000.0); n < c.size(); ++n)
            c[n] *= 0.001f;

    const auto recorded = prepareRecordedResponse (file, 48000.0, "hall");
    REQUIRE (recorded->ending.known);

    for (std::size_t b = 0; b < 8; ++b)
    {
        CAPTURE (b);
        CHECK (static_cast<double> (recorded->ending.bands[b].leavesAt) < 40.0 / 60.0 * static_cast<double> (hall[b]));
    }

    CHECK (strayFrom (renderImpulseResponse (requestFor (recorded)), theHall(), 0.2, 60.0, 2) < 3.5);
}

TEST_CASE ("A late echo is played and dies away", "[recorded][ending]")
{
    // A quarry: a short reverb, then only hiss until the far wall answers. In the last one it
    // does as soon as the reverb has sunk into the hiss, so the hiss is never heard alone for long.
    struct Place
    {
        float slower;
        double at, echo, hiss;
    };

    const auto place = GENERATE (Place { 1.0f, 1.3, -20.0, -50.0 }, Place { 1.0f, 1.3, -30.0, -50.0 }, Place { 1.6f, 0.7, -30.0, -60.0 });
    const auto goodFor = GENERATE (std::optional<double> {}, std::optional<double> { toItsEnd });
    CAPTURE (place.at, place.echo, goodFor.has_value());

    auto reverb = quarry;

    for (auto& rt : reverb)
        rt *= place.slower;

    auto file = recordingOf (reverb, 3.0);
    addEcho (file, quarry, place.at, place.echo);
    const Levels itself (renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "quarry"), LoadedEnd::cut)));

    addHiss (file, place.hiss);
    const auto recorded = prepareRecordedResponse (file, 48000.0, "quarry", {}, goodFor);
    CHECK (recorded->ending.echo);
    const auto natural = renderImpulseResponse (requestFor (recorded));
    const Levels level (natural);

    for (std::size_t b = 0; b < 8; ++b)
    {
        CAPTURE (b);
        const auto start = level (b, 0.03), same = itself (b, 0.03);
        CHECK (level (b, place.at) - start == Catch::Approx (itself (b, place.at) - same).margin (b < 2 ? 3.0 : 1.5));

        // Nor does the hiss go on after it.
        CHECK (level (b, place.at + 0.5) - start < -60.0);
    }

    CHECK (seconds (natural) < place.at + 1.3);
}

TEST_CASE ("A thump at the recorder isn't taken for an echo", "[recorded][ending]")
{
    // In one octave and what leaks out of it, and quieter than all the hiss together: cut at its
    // hiss, the recording had ended long before.
    const auto band = GENERATE (std::size_t { 0 }, std::size_t { 1 }, std::size_t { 4 });
    CAPTURE (band);

    auto file = recordingOf (quarry, 3.0), thump = Channels (4, std::vector<float> (file.front().size()));
    addEcho (thump, quarry, 1.3, -20.0);
    addHiss (file, -50.0);

    for (std::size_t c = 0; c < file.size(); ++c)
    {
        const auto alone = testing::octaveBand (thump[c], 48000.0, static_cast<double> (decayBandCentres[band]));

        for (std::size_t n = 0; n < file[c].size(); ++n)
            file[c][n] += alone[n];
    }

    const auto recorded = prepareRecordedResponse (file, 48000.0, "quarry");
    CHECK (recorded->responses.length() < 62400);
    CHECK_FALSE (recorded->ending.echo);

    for (const auto& b : recorded->ending.bands)
        CHECK (b.leavesAt < 0.8f);
}

TEST_CASE ("Nor is something louder, in a band or two", "[recorded][ending]")
{
    // A quarter of a second of it, louder than all the hiss together: cut at its hiss, the
    // recording goes on until then.
    struct Sound
    {
        Decay room;
        std::vector<std::size_t> bands;
        double at;
    };

    const auto sound = GENERATE (Sound { quarry, { 1 }, 1.3 },    // a rumble so loud that its neighbours have it too
                                 Sound { quarry, { 4 }, 1.3 },    // a voice
                                 Sound { quarry, { 2, 3 }, 1.3 }, // a step
                                 Sound { hall, { 7 }, 1.0 });     // a rattle, while the lower bands still ring
    CAPTURE (sound.bands, sound.at);

    auto file = recordingOf (sound.room, 3.0);
    addHiss (file, -50.0);
    const auto from = static_cast<std::size_t> (sound.at * 48000.0);

    for (auto& c : file)
        for (std::size_t n = 0; n < 12000; ++n)
            for (const auto b : sound.bands)
            {
                const auto phase = 2.0 * std::numbers::pi * static_cast<double> (n) / 48000.0;
                const auto swell = 0.5 - 0.5 * std::cos (4.0 * phase);
                c[from + n] += static_cast<float> (0.05 * swell * std::sin (static_cast<double> (decayBandCentres[b]) * phase));
            }

    const auto recorded = prepareRecordedResponse (file, 48000.0, "place");
    CHECK (recorded->responses.length() > from);
    CHECK_FALSE (recorded->ending.echo);

    for (const auto b : sound.bands)
        CHECK (recorded->ending.bands[b].leavesAt < sound.at);
}

TEST_CASE ("How long a recording is good can be told", "[recorded][ending]")
{
    // Its makers faded it out over a second and a half, from 0.8 seconds on.
    auto file = recordingOf (hall, 3.0);

    for (auto& c : file)
        for (auto n = static_cast<std::size_t> (0.82 * 48000.0); n < c.size(); ++n)
            c[n] *= static_cast<float> (std::pow (std::max (0.0, 1.0 - (static_cast<double> (n) / 48000.0 - 0.82) / 1.5), 2.0));

    const Levels told (renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "hall", {}, 0.8))));
    const Levels untold (renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "hall"))));
    CHECK (told (4, 1.6) > untold (4, 1.6) + 6.0);
    CHECK (strayFrom (told, theHall(), 0.2, 50.0, 2) < 9.0);
    CHECK (strayFrom (untold, theHall(), 0.2, 50.0, 2) > 12.0);
}

TEST_CASE ("A longer decay lasts on a noisy recording", "[recorded][ending]")
{
    auto file = recordingOf (hall, 3.0);
    addHiss (file, -45.0);
    const auto recorded = prepareRecordedResponse (file, 48000.0, "hall");
    auto longer = requestFor (recorded), shorter = longer;
    Decay twice {}, half {};

    for (std::size_t b = 0; b < 8; ++b)
    {
        twice[b] = 2.0f * hall[b];
        half[b] = 0.5f * hall[b];
        longer.decaySeconds[b] *= 2.0f;
        shorter.decaySeconds[b] *= 0.5f;
    }

    const Levels twiceAsLong (roomItself (twice, 6.0));
    CHECK (strayFrom (renderImpulseResponse (longer), twiceAsLong, 0.2, 60.0, 2) < 5.0);
    CHECK (strayFrom (renderImpulseResponse (shorter), Levels (roomItself (half, 2.0)), 0.2, 60.0, 2) < 5.0);

    longer.loadedEnd = LoadedEnd::cut;
    CHECK (strayFrom (renderImpulseResponse (longer), twiceAsLong, 0.2, 60.0, 2) > 15.0);
}

TEST_CASE ("A longer decay lasts on a clean recording too", "[recorded][ending]")
{
    constexpr Decay room { 0.9f, 0.9f, 0.8f, 0.8f, 0.7f, 0.6f, 0.5f, 0.4f };
    const auto recorded = prepareRecordedResponse (recordingOf (room, 1.4), 48000.0, "room");
    auto request = requestFor (recorded);
    Decay wanted {};

    for (std::size_t b = 0; b < 8; ++b)
        request.decaySeconds[b] = wanted[b] = 4.0f * room[b];

    const Levels asLong (roomItself (wanted, 5.0));
    CHECK (strayFrom (renderImpulseResponse (request), asLong, 0.2, 60.0, 2) < 5.0);
    request.loadedEnd = LoadedEnd::cut;
    CHECK (strayFrom (renderImpulseResponse (request), asLong, 0.2, 60.0, 2) > 15.0);
}

TEST_CASE ("Size keeps the end of a noisy recording smooth", "[recorded][ending][size]")
{
    auto file = recordingOf (hall, 3.0);
    addHiss (file, -45.0);
    auto request = requestFor (prepareRecordedResponse (file, 48000.0, "hall"));
    request.sizePercent = GENERATE (50.0f, 150.0f);
    CAPTURE (request.sizePercent);
    const auto natural = renderImpulseResponse (request);

    // The decay asked for is the hall's own still.
    CHECK (strayFrom (natural, theHall(), 0.2, 55.0, 2, 6) < 5.0);
}

TEST_CASE ("Channels that are the same stay the same and silent ones silent", "[recorded][ending]")
{
    using P = ImpulseResponseSet::Path;
    auto file = recordingOf (hall, 3.0, 48000.0, 2);
    addHiss (file, -40.0);

    const auto stereo = renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "stereo")));
    REQUIRE (seconds (stereo) > 1.8);
    CHECK (stereo.paths[P::leftToLeft] == stereo.paths[P::rightToLeft]);
    CHECK (stereo.paths[P::leftToRight] == stereo.paths[P::rightToRight]);
    CHECK (stereo.paths[P::leftToLeft] != stereo.paths[P::leftToRight]);

    file.resize (1);
    const auto mono = renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "mono")));
    REQUIRE (seconds (mono) > 1.8);
    CHECK (mono.paths[P::leftToLeft] == mono.paths[P::rightToRight]);
    CHECK (energyAfter (mono.paths[P::leftToRight], 0) == 0.0);
    CHECK (energyAfter (mono.paths[P::rightToLeft], 0) == 0.0);
}

TEST_CASE ("The end is as wide as the recording was", "[recorded][ending]")
{
    using P = ImpulseResponseSet::Path;

    // Two microphones that hear much the same: 0.8 alike.
    auto file = recordingOf (hall, 3.0, 48000.0, 2);

    for (std::size_t n = 0; n < file[0].size(); ++n)
        file[1][n] = 0.8f * file[0][n] + 0.6f * file[1][n];

    addHiss (file, -45.0);
    const auto natural = renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "close")));

    for (const auto centre : { 250.0, 1000.0, 4000.0 })
    {
        CAPTURE (centre);
        const auto rt = static_cast<double> (hall[centre < 500.0 ? 2 : centre < 2000.0 ? 4 : 6]);
        const auto l = testing::octaveBand (natural.paths[P::leftToLeft], 48000.0, centre), r = testing::octaveBand (natural.paths[P::leftToRight], 48000.0, centre);
        auto ll = 0.0, rr = 0.0, lr = 0.0;

        // From 45 to 60 dB down, when only the made end is left.
        for (auto n = static_cast<std::size_t> (0.75 * rt * 48000.0); n < std::min (l.size(), static_cast<std::size_t> (rt * 48000.0)); ++n)
        {
            ll += static_cast<double> (l[n]) * l[n];
            rr += static_cast<double> (r[n]) * r[n];
            lr += static_cast<double> (l[n]) * r[n];
        }

        CHECK (lr / std::sqrt (ll * rr) == Catch::Approx (0.8).margin (0.15));
    }
}

TEST_CASE ("The same recording always ends the same and another one doesn't", "[recorded][ending]")
{
    auto file = recordingOf (hall, 2.0);
    addHiss (file, -40.0);
    const auto first = renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "one")));
    const auto again = renderImpulseResponse (requestFor (prepareRecordedResponse (file, 48000.0, "two")));
    CHECK (first.paths == again.paths);

    std::swap (file[0], file[1]);
    CHECK (prepareRecordedResponse (file, 48000.0, "three")->ending.seed != prepareRecordedResponse ({ file[1], file[0], file[2], file[3] }, 48000.0, "one")->ending.seed);
}

TEST_CASE ("Recordings at any rate die away in a session at any rate", "[recorded][ending][rates]")
{
    const auto fileRate = GENERATE (8000.0, 44100.0, 96000.0);
    const auto sessionRate = GENERATE (44100.0, 192000.0);
    CAPTURE (fileRate, sessionRate);
    auto file = recordingOf (hall, 2.5, fileRate, 2);
    addHiss (file, -45.0);
    const auto recorded = prepareRecordedResponse (file, fileRate, "hall");
    REQUIRE (recorded->ending.known);

    const auto natural = renderImpulseResponse (requestFor (recorded, LoadedEnd::natural, sessionRate));
    REQUIRE (allFinite (natural));
    CHECK (strayFrom (natural, Levels (roomItself (hall, 3.0, sessionRate)), 0.2, 50.0, 2, fileRate < 10000.0 ? 4 : 7) < 5.0);
}

TEST_CASE ("A surround recording's channels die away together", "[recorded][ending][surround]")
{
    // A hall in front, and a duller, shorter sound behind.
    constexpr Decay behind { 2.0f, 2.0f, 1.8f, 1.6f, 1.2f, 0.9f, 0.7f, 0.5f };
    const SpeakerLayout quad { { -30.0f, 0.0f }, { 30.0f, 0.0f }, { -110.0f, 0.0f }, { 110.0f, 0.0f } };
    auto file = recordingOf (hall, 3.0, 48000.0, 2);

    for (auto& c : recordingOf (behind, 3.0, 48000.0, 2))
        file.push_back (std::move (c));

    addHiss (file, -45.0);
    const auto recorded = prepareRecordedResponse (file, 48000.0, "quad", quad);
    REQUIRE (recorded->isSurround());
    REQUIRE (recorded->ending.audible);
    REQUIRE (recorded->longSpeakers.size() == 4);
    CHECK (recorded->longSpeakers[0].size() == recorded->longResponses.length());
    CHECK (recorded->longResponses.length() > recorded->responses.length());

    ConvolutionReverb reverb;
    reverb.prepare (48000.0, quad, quad);
    KernelBuilder builder (reverb);
    auto request = requestFor (recorded);
    request.outputs = quad;
    builder.buildNow (request);

    // What a click into the left input comes back as from each speaker.
    ImpulseResponseSet heard;
    heard.sampleRate = 48000.0;

    for (auto& path : heard.paths)
        path.assign (static_cast<std::size_t> (2.6 * 48000.0), 0.0f);

    heard.paths[0][0] = 1.0f;
    ReverbControls controls;
    controls.mix = 1.0f;
    controls.predelayMs = 0.0f;

    for (std::size_t at = 0; at < heard.length(); at += 256)
    {
        std::array<float*, 4> block {};

        for (std::size_t c = 0; c < 4; ++c)
            block[c] = heard.paths[c].data() + at;

        reverb.process (block.data(), block.size(), std::min<std::size_t> (256, heard.length() - at), controls);
    }

    REQUIRE (reverb.isReady());

    // Each keeps the level it had against the others for as long as it is good. From there on
    // they share one decay, measured over them all.
    auto front = heard, back = heard;

    for (std::size_t c = 0; c < 4; ++c)
        std::fill ((c < 2 ? back : front).paths[c].begin(), (c < 2 ? back : front).paths[c].end(), 0.0f);

    const Levels inFront (front), atTheBack (back);
    CHECK (strayFrom (inFront, theHall(), 0.2, 50.0, 2) < 6.0);

    for (std::size_t b = 2; b < 7; ++b)
    {
        CAPTURE (b);
        CHECK (atTheBack (b, 0.6) < atTheBack (b, 0.03) - 0.55 * 60.0 / static_cast<double> (hall[b]));
        CHECK (atTheBack (b, 1.0) < inFront (b, 1.0) + 2.0);
        CHECK (atTheBack (b, 1.0) > atTheBack (b, 0.03) - 80.0);
    }
}

TEST_CASE ("The builder rebuilds a loaded response when its end changes", "[recorded][ending][builder]")
{
    auto file = recordingOf (hall, 3.0);
    addHiss (file, -40.0);
    const auto recorded = prepareRecordedResponse (file, 48000.0, "hall");
    auto request = requestFor (recorded, LoadedEnd::cut);

    ConvolutionReverb reverb;
    reverb.prepare (48000.0);
    KernelBuilder builder (reverb);
    builder.buildNow (request);
    const auto cut = builder.lastResponses();
    CHECK (cut->paths == renderImpulseResponse (request).paths);

    request.loadedEnd = LoadedEnd::natural;
    CHECK (builder.lastBuilt() != request);
    builder.buildNow (request);
    const auto natural = builder.lastResponses();
    CHECK (seconds (*natural) > seconds (*cut) + 0.4);
    CHECK (natural->paths == renderImpulseResponse (request).paths);

    // And back: nothing of the longer recording is left in what the builder keeps.
    request.loadedEnd = LoadedEnd::cut;
    builder.buildNow (request);
    CHECK (builder.lastResponses()->paths == cut->paths);
}

TEST_CASE ("A B-format recording and its spot mics die away as the room does", "[recorded][ending][ambisonic][spotmics]")
{
    // Sound from everywhere: X, Y and Z have a third of W's power each.
    auto ambiX = recordingOf (hall, 3.0);

    for (std::size_t c = 1; c < 4; ++c)
        for (auto& v : ambiX[c])
            v /= std::sqrt (3.0f);

    addHiss (ambiX, -48.0);

    SECTION ("as the room itself")
    {
        const auto recorded = prepareAmbisonicResponse (ambiX, 48000.0, "sphere", AmbisonicFormat::ambiX);
        REQUIRE (recorded->ending.audible);
        CHECK (strayFrom (renderImpulseResponse (requestFor (recorded)), theHall(), 0.2, 55.0, 2) < 5.0);
    }

    SECTION ("as a spot in it")
    {
        // The main pair is clean, the capture at the spot isn't.
        auto request = requestFor (prepareRecordedResponse (recordingOf (hall, 3.0), 48000.0, "hall", {}, toItsEnd));
        request.spatial = prepareSpotCapture (ambiX, 48000.0, "spot");
        VirtualMic mic;
        mic.pattern = 0.5f;
        request.mics = { mic };
        REQUIRE (playsMics (request));
        CHECK (strayFrom (renderImpulseResponse (request), theHall(), 0.2, 55.0, 2) < 5.0);

        request.loadedEnd = LoadedEnd::cut;
        CHECK (strayFrom (renderImpulseResponse (request), theHall(), 0.2, 55.0, 2) > 15.0);
    }
}

TEST_CASE ("A recording's end is never louder than what came before it", "[recorded][ending]")
{
    // Every way of asking for it: long and short decays, sizes, and a hiss that covers most
    // of the room.
    auto file = recordingOf (hall, 2.0);
    addHiss (file, GENERATE (-35.0, -45.0));
    auto request = requestFor (prepareRecordedResponse (file, 48000.0, "hall"));
    const auto factor = GENERATE (0.4f, 1.0f, 3.0f);
    request.sizePercent = GENERATE (60.0f, 100.0f, 140.0f);
    CAPTURE (factor, request.sizePercent);

    for (auto& rt : request.decaySeconds)
        rt *= factor;

    const auto set = renderImpulseResponse (request);
    REQUIRE (allFinite (set));

    const Levels level (set);

    for (std::size_t b = 2; b < 8; ++b)
    {
        CAPTURE (b);
        auto quietest = level (b, 0.03);
        const auto silent = quietest - 70.0;

        for (auto at = 0.23; at + 0.2 < seconds (set); at += 0.2)
        {
            const auto now = level (b, at);
            CHECK (now < std::max (quietest, silent) + 2.5);
            quietest = std::min (quietest, now);
        }
    }
}

TEST_CASE ("What a recording can't be left within it plays to its end", "[recorded][ending]")
{
    RecordedEnd ending;

    for (std::size_t b = 0; b < 8; ++b)
        ending.bands[b].leavesAt = 0.2f + 0.1f * static_cast<float> (b);

    CHECK (ending.playsUntil() == Catch::Approx (0.9 + 0.071).margin (1.0e-6));

    // One that is over keeps its place: it has nothing to hand over.
    ending.bands[7].room = 0.05f;
    ending.keepWithin (0.6, 0.05);
    CHECK (ending.bands[0].leavesAt == Catch::Approx (0.2f));
    CHECK (ending.bands[5].leavesAt == Catch::Approx (0.6 - 0.05 - 0.071).margin (1.0e-6));
    CHECK (ending.bands[7].leavesAt == Catch::Approx (0.9f));
}
