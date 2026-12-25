#include <drenched/Biquad.h>
#include <drenched/ImpulseResponseSynth.h>
#include <drenched/PartitionedConvolver.h>
#include <drenched/RecordedResponse.h>
#include <drenched/RecordedSweep.h>
#include <drenched/Spaces.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <vector>

using namespace drenched;
using Catch::Matchers::ContainsSubstring;

namespace
{
    using Channels = std::vector<std::vector<float>>;

    constexpr double rate = SweepFile::sampleRate;

    std::size_t samples (double seconds, double at = rate) { return static_cast<std::size_t> (std::llround (seconds * at)); }

    /** One path of a bundled space, cut short and kept well inside the sweep's range, so
        that a perfect measurement equals it; its sound arrives `delaySeconds` in. */
    std::vector<float> room (std::size_t path = ImpulseResponseSet::leftToLeft, double decaySeconds = 0.5, double delaySeconds = 0.0)
    {
        ImpulseResponseRequest request;
        request.sampleRate = rate;
        request.space = 0;
        request.decaySeconds.fill (static_cast<float> (decaySeconds));

        auto ir = synthesiseImpulseResponse (request).paths[path];
        ir.resize (samples (1.2 * decaySeconds));

        for (int pass = 0; pass < 2; ++pass)
        {
            Biquad highPass, lowPass;
            highPass.setCoefficients (Biquad::highPass (rate, 40.0));
            lowPass.setCoefficients (Biquad::lowPass (rate, 6000.0));
            highPass.process (ir.data(), ir.size());
            lowPass.process (ir.data(), ir.size());
        }

        ir.insert (ir.begin(), samples (delaySeconds), 0.0f);
        return ir;
    }

    /** What microphones hear of the file: rooms[speaker][microphone]. */
    Channels heard (const SweepFile& file, const std::vector<Channels>& rooms)
    {
        const auto signal = sweepFileSignal (file);
        REQUIRE (signal.size() == rooms.size());

        Channels out (rooms[0].size(), std::vector<float> (signal[0].size() + samples (3.0), 0.0f));

        for (std::size_t s = 0; s < rooms.size(); ++s)
            for (std::size_t m = 0; m < out.size(); ++m)
            {
                PartitionedConvolver convolver ({ std::span<const float> (rooms[s][m]) });
                std::vector<float> in (signal[s]), path (out[m].size());
                in.resize (path.size(), 0.0f);
                float* outputs[] = { path.data() };
                convolver.process (in.data(), outputs, in.size());

                for (std::size_t n = 0; n < path.size(); ++n)
                    out[m][n] += path[n];
            }

        return out;
    }

    /** Portable noise, for the same numbers everywhere. */
    void addNoise (std::vector<float>& x, double level, unsigned int seed)
    {
        std::mt19937 random (seed);

        for (auto& v : x)
            v += static_cast<float> (level * (static_cast<double> (random()) / 2147483648.0 - 1.0) * std::numbers::sqrt3);
    }

    float peakOf (const std::vector<float>& x)
    {
        float peak = 0.0f;

        for (const auto v : x)
            peak = std::max (peak, std::abs (v));

        return peak;
    }

    /** A recorder with its own clock and sample rate, started early and stopped late. */
    Channels recordedBy (const Channels& sound, double recorderRate, double partsPerMillion, double startsEarly = 2.3)
    {
        auto out = resampleChannels (sound, rate, recorderRate * (1.0 + partsPerMillion * 1.0e-6));

        for (auto& channel : out)
        {
            channel.insert (channel.begin(), samples (startsEarly, recorderRate), 0.0f);
            channel.insert (channel.end(), samples (1.7, recorderRate), 0.0f);
        }

        return out;
    }

    SweepRecording recordingOf (const Channels& channels, double recorderRate)
    {
        SweepRecording r;
        r.sampleRate = recorderRate;
        r.channels = channels.size();
        r.length = channels[0].size();
        r.read = [&channels] (std::size_t start, Channels& into)
        {
            for (std::size_t c = 0; c < into.size(); ++c)
            {
                if (start + into[c].size() > channels[c].size())
                    return false;

                std::copy_n (channels[c].begin() + static_cast<std::ptrdiff_t> (start), into[c].size(), into[c].begin());
            }

            return true;
        };
        return r;
    }

    /** The shortest sweep, for one speaker, as a recorder hears it in a room. */
    Channels shortRecording (const std::vector<float>& response, double recorderRate = rate, double partsPerMillion = 25.0)
    {
        return recordedBy (heard ({ 5.0, 3.0, 1 }, { { response } }), recorderRate, partsPerMillion);
    }

    Channels cut (const Channels& x, double from, double to)
    {
        Channels out;

        for (const auto& channel : x)
            out.emplace_back (channel.begin() + static_cast<std::ptrdiff_t> (samples (from)), channel.begin() + static_cast<std::ptrdiff_t> (samples (to)));

        return out;
    }

    SweepResponse extract (const Channels& channels, double recorderRate = rate)
    {
        return extractSweep (recordingOf (channels, recorderRate));
    }

    /** x, later by some samples and a part of one. */
    std::vector<float> delayed (const std::vector<float>& x, double by, std::size_t length)
    {
        constexpr std::ptrdiff_t reach = 32;
        const auto whole = static_cast<std::ptrdiff_t> (std::floor (by));
        std::array<double, 2 * reach> kernel {};

        for (std::ptrdiff_t k = 0; k < 2 * reach; ++k)
        {
            const auto d = static_cast<double> (k - reach + 1 + whole) - by;
            const auto window = 0.5 + 0.5 * std::cos (std::numbers::pi * d / static_cast<double> (reach));
            kernel[static_cast<std::size_t> (k)] = window * (std::abs (d) < 1.0e-9 ? 1.0 : std::sin (std::numbers::pi * d) / (std::numbers::pi * d));
        }

        std::vector<float> out (length);

        for (std::size_t n = 0; n < length; ++n)
        {
            double sum = 0.0;

            for (std::ptrdiff_t k = 0; k < 2 * reach; ++k)
                if (const auto m = static_cast<std::ptrdiff_t> (n) - whole - (k - reach + 1); m >= 0 && m < static_cast<std::ptrdiff_t> (x.size()))
                    sum += x[static_cast<std::size_t> (m)] * kernel[static_cast<std::size_t> (k)];

            out[n] = static_cast<float> (sum);
        }

        return out;
    }

    struct Fit { double errorDb = 0.0, gain = 0.0, delay = 0.0; };

    /** How far a response is from the room's, at the delay and level that suit it best. */
    Fit fit (const std::vector<float>& measured, const std::vector<float>& reference)
    {
        const auto peakAt = [] (const std::vector<float>& x) { return std::max_element (x.begin(), x.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); }) - x.begin(); };
        const auto guess = static_cast<double> (peakAt (measured) - peakAt (reference));
        const auto length = std::min (measured.size(), reference.size() + 2000);

        const auto at = [&] (double delay)
        {
            const auto wanted = delayed (reference, delay, length);
            double cross = 0.0, own = 0.0, all = 0.0;

            for (std::size_t n = 0; n < length; ++n)
            {
                cross += static_cast<double> (measured[n]) * wanted[n];
                own += static_cast<double> (wanted[n]) * wanted[n];
                all += static_cast<double> (measured[n]) * measured[n];
            }

            return Fit { 10.0 * std::log10 (std::max (1.0e-12, 1.0 - cross * cross / (own * all))), cross / own, delay };
        };

        auto low = guess - 1.5, high = guess + 1.5;

        for (int step = 0; step < 18; ++step)
        {
            const auto a = low + (high - low) / 3.0, b = high - (high - low) / 3.0;

            if (at (a).errorDb < at (b).errorDb)
                high = b;
            else
                low = a;
        }

        return at (0.5 * (low + high));
    }
}

TEST_CASE ("The sweep to record elsewhere plays from each speaker in turn, between two chirps", "[sweepfile]")
{
    const auto left = sweepFileSignal ({ 5.0, 3.0, 1 });
    const auto both = sweepFileSignal ({ 5.0, 3.0, 2 });

    REQUIRE (left.size() == 1);
    REQUIRE (both.size() == 2);
    CHECK (left[0].size() == samples (1.0 + 0.5 + 5.0 + 3.0 + 0.1 + 1.5));
    CHECK (std::abs (20.0 * std::log10 (peakOf (left[0])) + 6.0) < 0.1);

    const auto silent = [] (const std::vector<float>& x, double from, double to)
    {
        return peakOf ({ x.begin() + static_cast<std::ptrdiff_t> (samples (from)), x.begin() + static_cast<std::ptrdiff_t> (samples (to)) }) == 0.0f;
    };

    // A second to press play and leave, and the ring-out before the last chirp.
    CHECK (silent (left[0], 0.0, 1.0));
    CHECK (silent (left[0], 1.0 + 0.5 + 5.0, 1.0 + 0.5 + 5.0 + 3.1));
    CHECK (silent (left[0], 1.0 + 8.6 + 0.2, 11.1));

    // The left speaker's part is the same with a right one or without, and only one plays.
    CHECK (std::equal (left[0].begin(), left[0].begin() + static_cast<std::ptrdiff_t> (samples (10.0)), both[0].begin()));
    CHECK (silent (both[0], 10.0, static_cast<double> (both[0].size()) / rate));
    CHECK (silent (both[1], 0.0, 1.0 + 8.6 + 1.5));

    CHECK_THROWS_AS (sweepFileSignal ({ 7.0, 3.0, 1 }), std::invalid_argument);
    CHECK_THROWS_AS (sweepFileSignal ({ 5.0, 4.0, 1 }), std::invalid_argument);
    CHECK_THROWS_AS (sweepFileSignal ({ 5.0, 3.0, 3 }), std::invalid_argument);
}

TEST_CASE ("A sweep recorded elsewhere gives back the room, whatever recorded it", "[sweepfile]")
{
    struct Recorder { double rate, partsPerMillion; };
    const auto recorder = GENERATE (Recorder { 48000.0, 0.0 }, Recorder { 44100.0, 80.0 }, Recorder { 96000.0, -400.0 });

    // In a pause, a sample that a damaged file could hold.
    const auto h = room();
    auto recording = shortRecording (h, recorder.rate, recorder.partsPerMillion);
    recording[0][100] = std::numeric_limits<float>::quiet_NaN();

    const auto r = extract (recording, recorder.rate);
    REQUIRE (r.channels.size() == 1);
    CHECK (r.speakers == 1);
    CHECK (r.microphones == std::vector<std::size_t> { 0 });
    CHECK (r.remark == "");
    CHECK (std::abs (r.clockPartsPerMillion - recorder.partsPerMillion) < 0.1);
    CHECK (std::abs (r.levelChangeDb) < 0.1);
    CHECK (std::abs (peakOf (r.channels[0]) - 0.9f) < 1.0e-3f);

    // The direct sound comes at the start, and the ring-out follows whole.
    const auto f = fit (r.channels[0], h);
    CAPTURE (f.errorDb, f.delay, f.gain);
    CHECK (f.errorDb < -45.0);
    CHECK (f.delay < 0.01 * rate);
    CHECK (r.channels[0].size() > samples (2.95));
}

TEST_CASE ("Every microphone and speaker keeps its place and its level", "[sweepfile]")
{
    using Set = ImpulseResponseSet;

    // The right speaker is further off, and the second microphone.
    const std::vector<Channels> rooms {
        { room (Set::leftToLeft), room (Set::leftToRight, 0.5, 0.0012) },
        { room (Set::rightToLeft, 0.5, 0.009), room (Set::rightToRight, 0.5, 0.0071) }
    };

    auto recording = recordedBy (heard ({ 5.0, 3.0, 2 }, rooms), 44100.0, 55.0);

    // Track 2 has nothing plugged in, and track 4 only hisses.
    recording = { recording[0], std::vector<float> (recording[0].size()), recording[1], std::vector<float> (recording[0].size()) };
    addNoise (recording[3], 1.0e-3, 11);

    const auto r = extract (recording, 44100.0);
    REQUIRE (r.channels.size() == 4);
    CHECK (r.speakers == 2);
    CHECK (r.microphones == std::vector<std::size_t> { 0, 2 });
    CHECK_THAT (r.remark, ContainsSubstring ("Tracks 2, 4 heard too little"));

    const auto first = fit (r.channels[0], rooms[0][0]);

    for (std::size_t c = 0; c < 4; ++c)
    {
        const auto f = fit (r.channels[c], rooms[c / 2][c % 2]);
        CAPTURE (c, f.errorDb, f.delay, f.gain);
        CHECK (f.errorDb < -45.0);
        CHECK (std::abs (f.delay - first.delay) < 0.05);
        CHECK (std::abs (20.0 * std::log10 (f.gain / first.gain)) < 0.05);
    }

    SECTION ("and one speaker's part is enough")
    {
        const auto early = extract (cut ({ recording[0] }, 0.0, 13.0), 44100.0);
        CHECK (early.speakers == 1);
        CHECK_THAT (early.remark, ContainsSubstring ("Only the left speaker's"));

        const auto late = extract (cut ({ recording[0] }, 8.0, static_cast<double> (recording[0].size()) / rate), 44100.0);
        CHECK (late.speakers == 1);
        CHECK_THAT (late.remark, ContainsSubstring ("Only the right speaker's"));
        CHECK (fit (late.channels[0], rooms[1][0]).errorDb < -45.0);
    }
}

TEST_CASE ("None of one microphone's channels is left out, however little it heard", "[sweepfile]")
{
    const auto alone = shortRecording (room());
    const auto length = alone[0].size();
    Channels recording { alone[0], std::vector<float> (length), std::vector<float> (length) };
    addNoise (recording[2], 1.0e-4, 11);

    auto source = recordingOf (recording, rate);
    source.together = true;
    const auto r = extractSweep (source);
    REQUIRE (r.channels.size() == 3);
    CHECK (r.microphones == std::vector<std::size_t> { 0, 1, 2 });
    CHECK (r.remark == "");
    CHECK (peakOf (r.channels[1]) == 0.0f);

    // It starts where the sound does all the same, not where the silence of another does.
    CHECK (r.channels[0] == extract (alone).channels[0]);
}

TEST_CASE ("An echo louder than the direct sound doesn't hide it", "[sweepfile]")
{
    const auto h = room (ImpulseResponseSet::leftToLeft, 0.3);
    auto echoing = h;
    echoing.resize (h.size() + samples (0.15));

    for (std::size_t n = 0; n < h.size(); ++n)
        echoing[n + samples (0.15)] += 2.0f * h[n];

    const auto r = extract (shortRecording (echoing));
    CHECK (fit (r.channels[0], echoing).errorDb < -45.0);
}

TEST_CASE ("A recording that could be better says how", "[sweepfile]")
{
    const auto h = room();
    auto recording = shortRecording (h);
    const auto peak = peakOf (recording[0]);

    SECTION ("noise")
    {
        addNoise (recording[0], 0.03 * peak, 3);
        const auto r = extract (recording);
        CAPTURE (r.rangeDb);
        CHECK_THAT (r.remark, ContainsSubstring ("noisy"));
        CHECK (std::abs (r.clockPartsPerMillion - 25.0) < 1.0);

        addNoise (recording[0], 0.15 * peak, 4);
        CHECK_THROWS_WITH (extract (recording), ContainsSubstring ("lost in the noise"));
    }

    SECTION ("a level that was turned down on the way")
    {
        for (std::size_t n = 0; n < recording[0].size(); ++n)
            recording[0][n] *= static_cast<float> (std::pow (10.0, -0.4 * static_cast<double> (n) / static_cast<double> (recording[0].size())));

        const auto r = extract (recording);
        CAPTURE (r.levelChangeDb);
        CHECK (std::abs (r.levelChangeDb) > 1.5);
        CHECK_THAT (r.remark, ContainsSubstring ("changed its level"));
    }

    SECTION ("clipping, unless the sweep was played again without")
    {
        auto clipped = recording;

        for (auto& v : clipped[0])
            v = std::clamp (v * 1.5f / peak, -1.0f, 1.0f);

        CHECK_THAT (extract (clipped).remark, ContainsSubstring ("clipped"));

        for (const auto v : recording[0])
            clipped[0].push_back (v * 0.5f / peak);

        const auto r = extract (clipped);
        CHECK (r.remark == "");
        CHECK (fit (r.channels[0], h).errorDb < -45.0);

        // Louder than full scale but whole, as a floating-point recording can be.
        for (auto& v : recording[0])
            v *= 1.5f / peak;

        CHECK (extract (recording).remark == "");
    }

    SECTION ("a low sample rate")
    {
        CHECK_THAT (extract (shortRecording (h, 16000.0), 16000.0).remark, ContainsSubstring ("nothing above 8 kHz"));
    }

    SECTION ("a room that rings for longer than was left for it")
    {
        CHECK_THAT (extract (shortRecording (room (ImpulseResponseSet::leftToLeft, 5.0))).remark, ContainsSubstring ("longer ring-out"));
        CHECK_THROWS_WITH (extract (shortRecording (room (ImpulseResponseSet::leftToLeft, 11.0))), ContainsSubstring ("longer ring-out"));
    }
}

TEST_CASE ("A recording with no whole sweep in it says what is missing", "[sweepfile]")
{
    // The first chirp is heard at 3.3 s and the last at 11.9.
    const auto recording = shortRecording (room());

    CHECK_THROWS_WITH (extract (cut (recording, 4.0, 14.0)), ContainsSubstring ("Only the start or the end"));
    CHECK_THROWS_WITH (extract (cut (recording, 0.0, 11.0)), ContainsSubstring ("Only the start or the end"));

    // Up to the sample, it only needs what lies between.
    CHECK (extract (cut (recording, 3.29, 12.3)).remark == "");

    for (const std::size_t lost : { 64, 4000 })
    {
        auto dropout = recording;
        dropout[0].erase (dropout[0].begin() + 300000, dropout[0].begin() + 300000 + static_cast<std::ptrdiff_t> (lost));
        CHECK_THROWS_WITH (extract (dropout), ContainsSubstring ("part of it is missing"));
    }

    Channels other { std::vector<float> (samples (20.0)) };
    CHECK_THROWS_WITH (extract (other), ContainsSubstring ("no Drenched sweep"));
    addNoise (other[0], 0.1, 5);
    CHECK_THROWS_WITH (extract (other), ContainsSubstring ("no Drenched sweep"));

    CHECK_THROWS_WITH (extract ({ std::vector<float>() }), ContainsSubstring ("empty"));
    CHECK_THROWS_WITH (extract (recording, 8000.0), ContainsSubstring ("Record at 48 kHz"));

    auto unreadable = recordingOf (recording, rate);
    unreadable.length += samples (1.0);
    CHECK_THROWS_WITH (extractSweep (unreadable), ContainsSubstring ("can't be read to its end"));
}

TEST_CASE ("Looking for a sweep tells how far it is, and can be stopped", "[sweepfile]")
{
    const auto recording = shortRecording (room());
    std::vector<double> heardOf;
    const auto listen = [&] (double progress) { heardOf.push_back (progress); return true; };

    REQUIRE (extractSweep (recordingOf (recording, rate), listen).channels.size() == 1);
    REQUIRE (heardOf.size() > 4);
    CHECK (std::is_sorted (heardOf.begin(), heardOf.end()));
    CHECK (heardOf.front() >= 0.0);
    CHECK (heardOf.back() < 1.0);

    for (const std::size_t after : { std::size_t (0), heardOf.size() - 1 })
    {
        std::size_t asked = 0;
        CHECK (extractSweep (recordingOf (recording, rate), [&] (double) { return asked++ < after; }).channels.empty());
        CHECK (asked == after + 1);
    }
}
