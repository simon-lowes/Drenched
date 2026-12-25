#include <drenched/ConvolutionReverb.h>
#include <drenched/KernelBuilder.h>
#include <drenched/RecordedResponse.h>
#include <drenched/ResponseEnvelope.h>
#include <drenched/SurroundResponse.h>

#include "PlayImpulse.h"
#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <array>
#include <cmath>
#include <utility>
#include <vector>

using namespace drenched;

namespace
{
    constexpr double rate = 48000.0;

    /** A surround recording of a room: 30 ms of silence, then for each speaker
        its own decaying noise (half a second RT60), with the direct sound in
        the front speakers. The LFE channel carries a low rumble. */
    std::vector<std::vector<float>> surroundFile (const SpeakerLayout& layout, unsigned seed = 101u)
    {
        const auto pad = static_cast<std::size_t> (0.03 * rate), length = static_cast<std::size_t> (0.8 * rate);
        std::vector<std::vector<float>> file;

        for (std::size_t k = 0; k < layout.size(); ++k)
        {
            const auto noise = testing::noise (length, seed + static_cast<unsigned> (k));
            std::vector<float> c (pad + length, 0.0f);

            for (std::size_t n = 0; n < length; ++n)
                c[pad + n] = 0.3f * noise[n] * static_cast<float> (std::pow (10.0, -3.0 * static_cast<double> (n) / (0.5 * rate)));

            if (layout[k].isFront())
                c[pad] = 0.9f;

            file.push_back (std::move (c));
        }

        return file;
    }

    /** The same room with a source on each side: the left source in all its channels, then
        the right in as many, with noise of its own, 3 dB down and `late` samples later. */
    std::vector<std::vector<float>> trueSurroundFile (const SpeakerLayout& layout, std::size_t late = 0)
    {
        auto file = surroundFile (layout);

        for (auto& channel : surroundFile (layout, 301u))
        {
            for (auto& v : channel)
                v *= 0.7f;

            channel.insert (channel.begin(), late, 0.0f);
            channel.resize (file[0].size());
            file.push_back (std::move (channel));
        }

        return file;
    }

    double energyOf (const std::vector<float>& x)
    {
        double e = 0.0;

        for (auto v : x)
            e += static_cast<double> (v) * v;

        return e;
    }

    double correlation (const std::vector<float>& a, const std::vector<float>& b, std::size_t to = 0)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        const auto end = to == 0 ? std::min (a.size(), b.size()) : std::min ({ a.size(), b.size(), to });

        for (std::size_t n = 0; n < end; ++n)
        {
            ab += static_cast<double> (a[n]) * b[n];
            aa += static_cast<double> (a[n]) * a[n];
            bb += static_cast<double> (b[n]) * b[n];
        }

        return aa > 0.0 && bb > 0.0 ? ab / std::sqrt (aa * bb) : 0.0;
    }

    double totalEnergy (const SpatialResponseSet& set)
    {
        double e = 0.0;

        for (const auto& source : set.paths)
            for (const auto& p : source)
                e += energyOf (p);

        return e;
    }

    double totalEnergy (const ImpulseResponseSet& set)
    {
        double e = 0.0;

        for (const auto& p : set.paths)
            e += energyOf (p);

        return e;
    }

    ImpulseResponseRequest requestFor (const std::shared_ptr<const RecordedResponse>& recorded, const SpeakerLayout& outputs)
    {
        ImpulseResponseRequest r;
        r.sampleRate = rate;
        r.recorded = recorded;
        r.decaySeconds = recorded->room.decaySeconds;
        r.outputs = outputs;
        return r;
    }
}

TEST_CASE ("A surround file keeps its channels and folds down to stereo", "[surround][recorded]")
{
    const auto layout = layouts::fivePointOne(); // L R C LFE Ls Rs
    const auto file = surroundFile (layout);
    const auto recorded = prepareRecordedResponse (file, rate, "5.1 room", layout);

    REQUIRE (recorded->isSurround());
    CHECK (recorded->channels == 6);
    CHECK (recorded->layout == layout);
    REQUIRE (recorded->speakers.size() == 6);

    // The fold-down is one source heard in stereo: both inputs feed both sides.
    const auto& paths = recorded->responses.paths;
    CHECK (paths[ImpulseResponseSet::leftToLeft] == paths[ImpulseResponseSet::rightToLeft]);
    CHECK (paths[ImpulseResponseSet::leftToRight] == paths[ImpulseResponseSet::rightToRight]);

    // Left: L in full, C and Ls 3 dB down, nothing of the right or the LFE.
    const auto& sp = recorded->speakers;
    const auto half = std::sqrt (0.5f);
    float worst = 0.0f;

    for (std::size_t n = 0; n < paths[0].size(); ++n)
        worst = std::max (worst, std::abs (paths[ImpulseResponseSet::leftToLeft][n] - (sp[0][n] + half * sp[2][n] + half * sp[4][n])));

    CHECK (worst < 1.0e-5f);
    CHECK (recorded->room.decaySeconds[4] > 0.4f);
    CHECK (recorded->room.decaySeconds[4] < 0.6f);

    // The trim before the direct sound is the same on every channel: each is its file
    // channel moved earlier by the same amount, keeping 1 ms before the direct sound, at
    // one shared level. (The first 0.3 s, before the fade at the end.)
    const auto pad = static_cast<std::size_t> (0.03 * rate), lead = static_cast<std::size_t> (0.001 * rate);
    const auto gain = sp[0][lead] / file[0][pad];
    REQUIRE (gain > 0.0f);

    for (std::size_t k = 0; k < sp.size(); ++k)
    {
        INFO ("channel " << k);
        float off = 0.0f;

        for (std::size_t n = 0; n < static_cast<std::size_t> (0.3 * rate); ++n)
            off = std::max (off, std::abs (sp[k][n] - gain * file[k][pad - lead + n]));

        CHECK (off < 1.0e-6f * gain);
    }
}

TEST_CASE ("Four channels are one source in surround with their speakers given, and true stereo without", "[surround][recorded]")
{
    const SpeakerLayout layout { { -30.0f, 0.0f }, { 30.0f, 0.0f }, { -110.0f, 0.0f }, { 110.0f, 0.0f } }; // L R Ls Rs
    const auto file = surroundFile (layout);
    const auto recorded = prepareRecordedResponse (file, rate, "4.0 room", layout);

    REQUIRE (recorded->isSurround());
    CHECK (recorded->channels == 4);
    CHECK (recorded->layout == layout);
    REQUIRE (recorded->speakers.size() == 4);

    // One source, folded down: both inputs feed both sides, the left's being L in full
    // with Ls 3 dB down.
    const auto& paths = recorded->responses.paths;
    CHECK ((paths[ImpulseResponseSet::leftToLeft] == paths[ImpulseResponseSet::rightToLeft]));
    CHECK ((paths[ImpulseResponseSet::leftToRight] == paths[ImpulseResponseSet::rightToRight]));
    const auto& sp = recorded->speakers;
    float worst = 0.0f;

    for (std::size_t n = 0; n < paths[0].size(); ++n)
        worst = std::max (worst, std::abs (paths[ImpulseResponseSet::leftToLeft][n] - (sp[0][n] + std::sqrt (0.5f) * sp[2][n])));

    CHECK (worst < 1.0e-5f);

    const auto trueStereo = prepareRecordedResponse (file, rate, "true stereo");
    CHECK_FALSE (trueStereo->isSurround());
    CHECK (trueStereo->channels == 4);
    const auto& own = trueStereo->responses.paths;
    CHECK (correlation (own[ImpulseResponseSet::leftToLeft], sp[0]) > 0.99);
    CHECK (correlation (own[ImpulseResponseSet::leftToRight], sp[1]) > 0.99);
    CHECK (correlation (own[ImpulseResponseSet::rightToLeft], sp[2]) > 0.99);
    CHECK (correlation (own[ImpulseResponseSet::rightToRight], sp[3]) > 0.99);
}

TEST_CASE ("A file with channels Drenched can't place is refused with a reason", "[surround][recorded]")
{
    using Catch::Matchers::ContainsSubstring;
    const auto layout = layouts::fivePointOne();
    const auto file = surroundFile (layout);

    CHECK_THROWS_WITH (prepareRecordedResponse (file, rate, "no layout"), ContainsSubstring ("which speaker"));
    CHECK_THROWS_WITH (prepareRecordedResponse ({ file[0], file[1], file[2] }, rate, "wrong layout", layout), ContainsSubstring ("which speaker"));
    const Speaker lfe { 0.0f, 0.0f, true };
    CHECK_THROWS_AS (prepareRecordedResponse ({ file[3], file[3], file[3] }, rate, "lfe only", { lfe, lfe, lfe }), std::invalid_argument);

    // One source's channels or two sources', and nothing between or beyond.
    for (const std::size_t count : { 5u, 7u, 11u, 13u, 18u, 24u })
    {
        INFO (count << " channels");
        CHECK_THROWS_WITH (prepareRecordedResponse (std::vector<std::vector<float>> (count, file[0]), rate, "wrong count", layout), ContainsSubstring ("which speaker"));
    }

    SpeakerLayout most;

    for (int k = 0; k < 17; ++k)
        most.push_back ({ -170.0f + 20.0f * static_cast<float> (k), 0.0f });

    CHECK_THROWS_WITH (prepareRecordedResponse (std::vector<std::vector<float>> (34, file[0]), rate, "too many", most), ContainsSubstring ("which speaker"));
    most.pop_back();
    CHECK (prepareRecordedResponse (std::vector<std::vector<float>> (32, file[0]), rate, "16 speakers, twice", most)->isTrueSurround());
}

TEST_CASE ("A recording of a source on each side keeps both and folds down to true stereo", "[surround][recorded][truesurround]")
{
    const auto layout = layouts::fivePointOne(); // L R C LFE Ls Rs
    const auto late = static_cast<std::size_t> (0.002 * rate);
    const auto file = trueSurroundFile (layout, late);
    const auto recorded = prepareRecordedResponse (file, rate, "5.1 room, two speakers", layout);

    REQUIRE (recorded->isTrueSurround());
    CHECK (recorded->channels == 12);
    CHECK (recorded->layout == layout);
    REQUIRE (recorded->speakers.size() == 12);
    CHECK_FALSE (prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout)->isTrueSurround());

    // Each source has a pair of paths of its own. Left: L in full, C and Ls 3 dB down,
    // nothing of the right or the LFE. Right: the same of R, C and Rs.
    const auto& sp = recorded->speakers;
    const auto half = std::sqrt (0.5f);
    float worst = 0.0f;

    for (std::size_t s = 0; s < 2; ++s)
    {
        const auto& toLeft = recorded->responses.paths[s == 0 ? ImpulseResponseSet::leftToLeft : ImpulseResponseSet::rightToLeft];
        const auto& toRight = recorded->responses.paths[s == 0 ? ImpulseResponseSet::leftToRight : ImpulseResponseSet::rightToRight];
        const auto* of = &sp[6 * s];

        for (std::size_t n = 0; n < toLeft.size(); ++n)
        {
            worst = std::max (worst, std::abs (toLeft[n] - (of[0][n] + half * of[2][n] + half * of[4][n])));
            worst = std::max (worst, std::abs (toRight[n] - (of[1][n] + half * of[2][n] + half * of[5][n])));
        }
    }

    CHECK (worst < 1.0e-5f);

    // One cut and one level for all twelve, so the right source stays as much later and
    // quieter as it was. (The first 0.3 s, before the fade at the end.)
    const auto pad = static_cast<std::size_t> (0.03 * rate), lead = static_cast<std::size_t> (0.001 * rate);
    const auto gain = sp[0][lead] / file[0][pad];
    REQUIRE (gain > 0.0f);
    CHECK (std::abs (sp[7][lead + late] / sp[1][lead] - 0.7f) < 1.0e-4f);

    for (std::size_t k = 0; k < sp.size(); ++k)
    {
        INFO ("channel " << k);
        float off = 0.0f;

        for (std::size_t n = 0; n < static_cast<std::size_t> (0.3 * rate); ++n)
            off = std::max (off, std::abs (sp[k][n] - gain * file[k][pad - lead + n]));

        CHECK (off < 1.0e-6f * gain);
    }
}

TEST_CASE ("Each input plays its own source of a true-surround recording", "[surround][truesurround]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (trueSurroundFile (layout), rate, "5.1 room, two speakers", layout);
    const auto placed = placeSpeakerResponses (recorded->speakers, layout, recorded->responses, layout, 0.05, 100.0f);
    std::array<double, 2> played {}, captured {};

    REQUIRE (placed.numOutputs() == 6);

    for (std::size_t s = 0; s < 2; ++s)
    {
        for (std::size_t k = 0; k < layout.size(); ++k)
        {
            INFO ("speaker " << k << ", source " << s);

            if (layout[k].lfe)
            {
                CHECK (energyOf (placed.paths[s][k]) == 0.0);
                continue;
            }

            CHECK (correlation (placed.paths[s][k], recorded->speakers[6 * s + k]) > 0.9999);
            played[s] += energyOf (placed.paths[s][k]);
            captured[s] += energyOf (recorded->speakers[6 * s + k]);
        }
    }

    // The right source is as much quieter as it was in the room.
    CHECK (std::abs (captured[1] / captured[0] - 0.49) < 0.05);
    CHECK (std::abs (played[1] / played[0] / (captured[1] / captured[0]) - 1.0) < 1.0e-5);
    CHECK (std::abs (totalEnergy (placed) / totalEnergy (recorded->responses) - 1.0) < 1.0e-6);
}

TEST_CASE ("A true-surround recording on other speakers plays as each source would alone", "[surround][truesurround]")
{
    // On fewer speakers the heights and sides fold into the nearest; on more, the speakers
    // it lacks are filled in. Either way each input gets what its own source, loaded as a
    // recording of its own, would give it.
    const auto small = layouts::fivePointOne(), large = layouts::sevenPointOnePointFour();

    for (const auto& [from, to] : { std::pair { large, small }, std::pair { small, large } })
    {
        const auto file = trueSurroundFile (from);
        const auto both = prepareRecordedResponse (file, rate, "two speakers", from);
        const auto placed = placeSpeakerResponses (both->speakers, from, both->responses, to, 0.05, 100.0f);
        const auto middle = file.begin() + static_cast<std::ptrdiff_t> (from.size());
        const std::array halves { std::vector<std::vector<float>> (file.begin(), middle), std::vector<std::vector<float>> (middle, file.end()) };

        for (std::size_t s = 0; s < 2; ++s)
        {
            const auto one = prepareRecordedResponse (halves[s], rate, "one speaker", from);
            const auto alone = placeSpeakerResponses (one->speakers, from, one->responses, to, 0.05, 100.0f);
            const auto front = energyOf (placed.paths[s][0]) / energyOf (alone.paths[0][0]);

            for (std::size_t k = 0; k < to.size(); ++k)
            {
                if (to[k].lfe)
                    continue;

                INFO (from.size() << " channels on " << to.size() << ", speaker " << k << ", source " << s);
                CHECK (correlation (placed.paths[s][k], alone.paths[0][k]) > 0.9999);
                CHECK (std::abs (energyOf (placed.paths[s][k]) / energyOf (alone.paths[0][k]) / front - 1.0) < 0.1);
                CHECK (std::abs (correlation (placed.paths[0][k], placed.paths[1][k])) < (to[k].isFront() ? 1.0 : 0.3));
            }
        }

        CHECK (std::abs (totalEnergy (placed) / totalEnergy (both->responses) - 1.0) < 1.0e-6);
    }
}

TEST_CASE ("Cross-feed turns a true-surround recording down across the room, filled-in speakers alike", "[surround][truesurround]")
{
    const auto from = layouts::fivePointOne(), to = layouts::sevenPointOnePointFour();
    const auto recorded = prepareRecordedResponse (trueSurroundFile (from), rate, "5.1 room, two speakers", from);

    // The builder hands over a fold-down with the cross-feed in it already.
    const auto place = [&] (float percent)
    {
        auto stereo = recorded->responses;
        applyCrossFeed (stereo, percent);
        return placeSpeakerResponses (recorded->speakers, from, stereo, to, 0.05, percent);
    };

    const auto inAll = [] (const std::vector<std::vector<float>>& paths)
    {
        double e = 0.0;

        for (const auto& p : paths)
            e += energyOf (p);

        return e;
    };

    const auto full = place (100.0f);
    const auto level = [&] (const SpatialResponseSet& set, std::size_t s, std::size_t k) { return energyOf (set.paths[s][k]) / energyOf (full.paths[s][k]); };

    for (const auto percent : { 0.0f, 50.0f })
    {
        const auto placed = place (percent);
        const auto feed = static_cast<double> (percent) / 100.0;

        for (std::size_t s = 0; s < 2; ++s)
        {
            const auto own = level (placed, s, s);

            for (std::size_t k = 0; k < to.size(); ++k)
            {
                if (to[k].lfe)
                    continue;

                const auto across = s == 0 ? to[k].isRight() : to[k].isLeft();
                INFO (percent << " %, speaker " << k << ", source " << s);
                CHECK (std::abs (level (placed, s, k) / own - (across ? feed * feed : 1.0)) < 1.0e-4);
            }
        }

        // Each input keeps its level against the other's.
        const auto balance = inAll (placed.paths[1]) / inAll (placed.paths[0]);
        CHECK (std::abs (balance / (inAll (full.paths[1]) / inAll (full.paths[0])) - 1.0) < 1.0e-5);
    }
}

TEST_CASE ("A surround recording plays its own channels on the same speakers", "[surround]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout);
    const auto placed = placeSpeakerResponses (recorded->speakers, layout, recorded->responses, layout, 0.05, 100.0f);

    REQUIRE (placed.numOutputs() == 6);

    for (std::size_t k = 0; k < layout.size(); ++k)
    {
        for (std::size_t s = 0; s < 2; ++s)
        {
            INFO ("speaker " << k << ", source " << s);

            if (layout[k].lfe)
                CHECK (energyOf (placed.paths[s][k]) == 0.0);
            else
                CHECK (correlation (placed.paths[s][k], recorded->speakers[k]) > 0.9999);
        }
    }

    CHECK (std::abs (totalEnergy (placed) / totalEnergy (recorded->responses) - 1.0) < 1.0e-6);
}

TEST_CASE ("A 7.1.4 recording on 5.1 folds its heights and sides into the nearest speakers", "[surround]")
{
    const auto from = layouts::sevenPointOnePointFour(); // L R C LFE Lss Rss Lsr Rsr Ltf Rtf Ltr Rtr
    const auto to = layouts::fivePointOne();             // L R C LFE Ls Rs
    const auto recorded = prepareRecordedResponse (surroundFile (from), rate, "7.1.4 room", from);
    const auto placed = placeSpeakerResponses (recorded->speakers, from, recorded->responses, to, 0.05, 100.0f);
    const auto& sp = recorded->speakers;

    // Ls plays the side and the rear left; L plays the front left and the height above it.
    CHECK (correlation (placed.paths[0][4], sp[4]) > 0.5);
    CHECK (correlation (placed.paths[0][4], sp[6]) > 0.5);
    CHECK (correlation (placed.paths[0][0], sp[8]) > 0.3);
    CHECK (correlation (placed.paths[0][0], sp[1]) < 0.1);
    CHECK (energyOf (placed.paths[0][3]) == 0.0);
    CHECK (std::abs (totalEnergy (placed) / totalEnergy (recorded->responses) - 1.0) < 1.0e-6);
}

TEST_CASE ("A 5.1 recording on 7.1.4 fills the speakers it lacks from its fold-down", "[surround]")
{
    const auto from = layouts::fivePointOne();
    const auto to = layouts::sevenPointOnePointFour();
    const auto recorded = prepareRecordedResponse (surroundFile (from), rate, "5.1 room", from);
    const auto placed = placeSpeakerResponses (recorded->speakers, from, recorded->responses, to, 0.05, 100.0f);
    const auto& sp = recorded->speakers;

    REQUIRE (placed.numOutputs() == 12);

    // The side speakers are near the recording's surrounds and play them.
    CHECK (correlation (placed.paths[0][4], sp[4]) > 0.9999);

    // The heights and rears get reverb of their own, not a copy of a captured channel, below
    // the level of the speakers playing the recording: the rears about 3 dB down, the heights
    // (whose early sound is held back more) about 5 dB.
    double playing = 0.0;

    for (const std::size_t k : { 0u, 1u, 2u, 4u, 5u })
        playing += energyOf (placed.paths[0][k]) / 5.0;

    for (const std::size_t k : { 6u, 7u, 8u, 9u, 10u, 11u })
    {
        const auto level = energyOf (placed.paths[0][k]) / playing;
        INFO ("speaker " << k << ": " << 10.0 * std::log10 (level) << " dB");

        if (k < 8)
            CHECK ((level > 0.35 && level < 0.7));
        else
            CHECK ((level > 0.24 && level < 0.48));

        for (const auto& captured : sp)
            CHECK (std::abs (correlation (placed.paths[0][k], captured)) < 0.5);
    }

    CHECK (std::abs (totalEnergy (placed) / totalEnergy (recorded->responses) - 1.0) < 1.0e-6);
}

TEST_CASE ("Cross-feed keeps each input of a surround recording on its own side", "[surround]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout);
    const auto full = placeSpeakerResponses (recorded->speakers, layout, recorded->responses, layout, 0.05, 100.0f);
    const auto none = placeSpeakerResponses (recorded->speakers, layout, recorded->responses, layout, 0.05, 0.0f);

    // The left input no longer reaches R or Rs; the right input no longer reaches L or Ls.
    CHECK (energyOf (none.paths[0][1]) == 0.0);
    CHECK (energyOf (none.paths[0][5]) == 0.0);
    CHECK (energyOf (none.paths[1][0]) == 0.0);
    CHECK (energyOf (none.paths[1][4]) == 0.0);

    // Both still reach the centre, which rises with the rest of each input's own side.
    for (std::size_t s = 0; s < 2; ++s)
    {
        INFO ("input " << s);
        const auto own = s == 0 ? 0u : 1u; // L or R
        const auto raised = energyOf (none.paths[s][own]) / energyOf (full.paths[s][own]);
        CHECK (raised > 1.2);
        CHECK (std::abs (energyOf (none.paths[s][2]) / energyOf (full.paths[s][2]) / raised - 1.0) < 1.0e-5);
        CHECK (correlation (none.paths[s][2], full.paths[s][2]) > 0.9999);
    }

    // Each input keeps its level.
    double left = 0.0, right = 0.0;

    for (std::size_t k = 0; k < layout.size(); ++k)
    {
        left += energyOf (none.paths[0][k]);
        right += energyOf (none.paths[1][k]);
    }

    CHECK (std::abs (left / right - 1.0) < 1.0e-6);
    CHECK (std::abs (totalEnergy (none) / totalEnergy (full) - 1.0) < 1.0e-6);
}

TEST_CASE ("The builder plays a surround recording's own channels", "[surround][builder]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout);

    ConvolutionReverb reverb;
    reverb.prepare (rate, layout, layout);
    KernelBuilder builder (reverb);
    builder.buildNow (requestFor (recorded, layout));

    // An impulse into the left input comes out of Ls as the recording's Ls.
    std::vector<std::vector<float>> channels (layout.size(), std::vector<float> (static_cast<std::size_t> (0.5 * rate), 0.0f));
    channels[0][0] = 1.0f;
    std::vector<float*> pointers;

    for (auto& ch : channels)
        pointers.push_back (ch.data());

    ReverbControls c;
    c.mix = 1.0f;

    for (std::size_t pos = 0; pos < channels[0].size(); pos += 256)
    {
        std::vector<float*> block;

        for (auto* p : pointers)
            block.push_back (p + pos);

        reverb.process (block.data(), block.size(), std::min<std::size_t> (256, channels[0].size() - pos), c);
    }

    REQUIRE (reverb.isReady());
    const auto window = static_cast<std::size_t> (0.2 * rate);
    CHECK (correlation (channels[4], recorded->speakers[4], window) > 0.95);
    CHECK (correlation (channels[5], recorded->speakers[5], window) > 0.95);
    CHECK (correlation (channels[4], recorded->speakers[5], window) < 0.2);
}

TEST_CASE ("On stereo a surround recording plays its fold-down", "[surround][builder]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout);

    ConvolutionReverb reverb;
    reverb.prepare (rate);
    KernelBuilder builder (reverb);
    builder.buildNow (requestFor (recorded, layouts::stereo()));

    std::vector<float> l (static_cast<std::size_t> (0.5 * rate), 0.0f), r (l.size(), 0.0f);
    l[0] = 1.0f;
    ReverbControls c;
    c.mix = 1.0f;

    for (std::size_t pos = 0; pos < l.size(); pos += 256)
        reverb.process (l.data() + pos, r.data() + pos, std::min<std::size_t> (256, l.size() - pos), c);

    REQUIRE (reverb.isReady());
    const auto window = static_cast<std::size_t> (0.2 * rate);
    CHECK (correlation (l, recorded->responses.paths[ImpulseResponseSet::leftToLeft], window) > 0.95);
    CHECK (correlation (r, recorded->responses.paths[ImpulseResponseSet::leftToRight], window) > 0.95);
}

TEST_CASE ("Editing the decay reshapes every channel of a surround recording", "[surround][builder]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout);

    ConvolutionReverb reverb;
    reverb.prepare (rate, layout, layout);
    KernelBuilder builder (reverb);
    auto request = requestFor (recorded, layout);

    for (auto& d : request.decaySeconds)
        d *= 0.5f;

    builder.buildNow (request);

    std::vector<std::vector<float>> channels (layout.size(), std::vector<float> (static_cast<std::size_t> (0.8 * rate), 0.0f));
    channels[0][0] = 1.0f;
    ReverbControls c;
    c.mix = 1.0f;

    for (std::size_t pos = 0; pos < channels[0].size(); pos += 256)
    {
        std::vector<float*> block;

        for (auto& ch : channels)
            block.push_back (ch.data() + pos);

        reverb.process (block.data(), block.size(), std::min<std::size_t> (256, channels[0].size() - pos), c);
    }

    for (const std::size_t k : { 0u, 2u, 4u, 5u })
    {
        const auto rt = testing::measureRt60 (channels[k], rate, 1000.0);
        INFO ("speaker " << k << ": " << rt << " s, asked " << request.decaySeconds[4] << " s");
        CHECK (std::abs (rt / request.decaySeconds[4] - 1.0) < 0.15);
    }
}

TEST_CASE ("A surround recording's left, right and centre channels take their side's decay", "[surround][builder][channels]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout);

    ConvolutionReverb reverb;
    reverb.prepare (rate, layout, layout);
    KernelBuilder builder (reverb);
    auto request = requestFor (recorded, layout);
    request.rightDecaySeconds = request.decaySeconds;

    for (auto& d : request.decaySeconds)
        d *= 0.5f;

    builder.buildNow (request);

    std::vector<std::vector<float>> channels (layout.size(), std::vector<float> (static_cast<std::size_t> (0.8 * rate), 0.0f));
    channels[0][0] = 1.0f;
    ReverbControls c;
    c.mix = 1.0f;

    for (std::size_t pos = 0; pos < channels[0].size(); pos += 256)
    {
        std::vector<float*> block;

        for (auto& ch : channels)
            block.push_back (ch.data() + pos);

        reverb.process (block.data(), block.size(), std::min<std::size_t> (256, channels[0].size() - pos), c);
    }

    const auto onLeft = static_cast<double> (request.decaySeconds[4]);
    const auto onRight = static_cast<double> (request.rightDecaySeconds[4]);
    const auto centred = 2.0 / (1.0 / onLeft + 1.0 / onRight);

    for (const auto& [k, wanted] : { std::pair { 0u, onLeft }, std::pair { 4u, onLeft }, std::pair { 1u, onRight },
                                     std::pair { 5u, onRight }, std::pair { 2u, centred } })
    {
        const auto rt = testing::measureRt60 (channels[k], rate, 1000.0);
        INFO ("speaker " << k << ": " << rt << " s, wanted " << wanted << " s");
        CHECK (std::abs (rt / wanted - 1.0) < 0.15);
    }
}

TEST_CASE ("A surround recording plays at its file's level at any session rate", "[surround][builder][rates]")
{
    // The 1 kHz band of every speaker for an impulse into the left input, per second
    // (see "A loaded response plays at its file's level at any session rate").
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (surroundFile (layout), rate, "5.1 room", layout);

    const auto playedDb = [&] (double sessionRate, LoadedLevel level)
    {
        ConvolutionReverb reverb;
        reverb.prepare (sessionRate, layout, layout);
        KernelBuilder builder (reverb);
        auto request = requestFor (recorded, layout);
        request.sampleRate = sessionRate;
        request.loadedLevel = level;
        builder.buildNow (request);

        std::vector<std::vector<float>> channels (layout.size(), std::vector<float> (static_cast<std::size_t> (0.8 * sessionRate), 0.0f));
        channels[0][0] = 1.0f;
        ReverbControls c;
        c.mix = 1.0f;
        c.predelayMs = 0.0f;

        for (std::size_t pos = 0; pos < channels[0].size(); pos += 256)
        {
            std::vector<float*> block;

            for (auto& ch : channels)
                block.push_back (ch.data() + pos);

            reverb.process (block.data(), block.size(), std::min<std::size_t> (256, channels[0].size() - pos), c);
        }

        double e = 0.0;

        for (const auto& ch : channels)
            e += energyOf (testing::octaveBand (ch, sessionRate, 1000.0));

        return 10.0 * std::log10 (e * sessionRate);
    };

    const auto atFileRate = playedDb (rate, LoadedLevel::fileRate);
    CHECK (std::abs (playedDb (rate, LoadedLevel::sessionRate) - atFileRate) < 0.01);

    for (const auto sessionRate : { 96000.0, 192000.0 })
    {
        const auto kept = playedDb (sessionRate, LoadedLevel::fileRate) - atFileRate;
        const auto raised = playedDb (sessionRate, LoadedLevel::sessionRate) - atFileRate;
        INFO (sessionRate << " Hz: " << kept << " dB at the file's level, " << raised << " dB at the session rate's");
        CHECK (std::abs (kept) < 0.1);
        CHECK (std::abs (raised - 10.0 * std::log10 (sessionRate / rate)) < 0.2);
    }
}

TEST_CASE ("The builder plays a true-surround recording's left source for the left input and its right for the right", "[surround][builder][truesurround]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (trueSurroundFile (layout, static_cast<std::size_t> (0.002 * rate)), rate, "5.1 room, two speakers", layout);
    const auto window = static_cast<std::size_t> (0.2 * rate);

    for (std::size_t input = 0; input < 2; ++input)
    {
        const auto played = testing::playImpulse (requestFor (recorded, layout), input, 0.5);

        for (std::size_t k = 0; k < layout.size(); ++k)
        {
            INFO ("input " << input << ", speaker " << k);

            if (layout[k].lfe)
            {
                CHECK (energyOf (played[k]) == 0.0);
                continue;
            }

            CHECK (correlation (played[k], recorded->speakers[6 * input + k], window) > 0.95);
            CHECK (std::abs (correlation (played[k], recorded->speakers[6 * (1 - input) + k], window)) < 0.2);
        }
    }

    // On stereo it plays its fold-down, in true stereo.
    const auto& paths = recorded->responses.paths;
    const auto left = testing::playImpulse (requestFor (recorded, layouts::stereo()), 0, 0.5);
    const auto right = testing::playImpulse (requestFor (recorded, layouts::stereo()), 1, 0.5);
    CHECK (correlation (left[0], paths[ImpulseResponseSet::leftToLeft], window) > 0.95);
    CHECK (correlation (left[1], paths[ImpulseResponseSet::leftToRight], window) > 0.95);
    CHECK (correlation (right[0], paths[ImpulseResponseSet::rightToLeft], window) > 0.95);
    CHECK (correlation (right[1], paths[ImpulseResponseSet::rightToRight], window) > 0.95);
}

TEST_CASE ("Both sources of a true-surround recording take the decay of the side that hears them", "[surround][builder][channels][truesurround]")
{
    const auto layout = layouts::fivePointOne();
    const auto recorded = prepareRecordedResponse (trueSurroundFile (layout), rate, "5.1 room, two speakers", layout);
    auto request = requestFor (recorded, layout);
    request.rightDecaySeconds = request.decaySeconds;

    for (auto& d : request.decaySeconds)
        d *= 0.5f;

    const auto onLeft = static_cast<double> (request.decaySeconds[4]);
    const auto onRight = static_cast<double> (request.rightDecaySeconds[4]);
    const auto centred = 2.0 / (1.0 / onLeft + 1.0 / onRight);

    for (std::size_t input = 0; input < 2; ++input)
    {
        const auto played = testing::playImpulse (request, input, 0.8);

        for (const auto& [k, wanted] : { std::pair { 0u, onLeft }, std::pair { 4u, onLeft }, std::pair { 1u, onRight },
                                         std::pair { 5u, onRight }, std::pair { 2u, centred } })
        {
            const auto rt = testing::measureRt60 (played[k], rate, 1000.0);
            INFO ("input " << input << ", speaker " << k << ": " << rt << " s, wanted " << wanted << " s");
            CHECK (std::abs (rt / wanted - 1.0) < 0.15);
        }
    }
}
