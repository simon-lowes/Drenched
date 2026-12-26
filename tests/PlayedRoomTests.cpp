#include <drenched/ConvolutionReverb.h>
#include <drenched/KernelBuilder.h>
#include <drenched/PlayedRoom.h>
#include <drenched/Spaces.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

using namespace drenched;

namespace
{
    constexpr double rate = 48000.0;

    ImpulseResponseRequest algorithm (std::size_t which)
    {
        const auto& a = algorithmSpaces[which];
        ImpulseResponseRequest request;
        request.sampleRate = rate;
        request.algorithmic = true;
        request.roomMetres = { a.width, a.depth, a.height };
        request.decaySeconds = a.decaySeconds;
        request.diffusionPercent = a.diffusionPercent;
        request.densityPercent = a.densityPercent;
        return request;
    }

    ImpulseResponseRequest modelled (float living)
    {
        ImpulseResponseRequest request;
        request.sampleRate = rate;
        request.livingPercent = living;
        request.decaySeconds.fill (0.8f);
        return request;
    }

    PlayedRoom built (const ImpulseResponseRequest& request)
    {
        ConvolutionReverb reverb;
        reverb.prepare (request.sampleRate);
        KernelBuilder builder (reverb);
        CHECK (builder.lastPlayed().convolved == nullptr);
        builder.buildNow (request);
        return builder.lastPlayed();
    }

    /** What the reverb itself plays, wet, for a click into each input after `wait` samples of
        silence (it takes a moment to bring its living tail in). */
    ImpulseResponseSet clicked (const ImpulseResponseRequest& request, std::size_t length, const ReverbControls& asked, std::size_t wait)
    {
        ImpulseResponseSet set;
        set.sampleRate = rate;

        for (std::size_t from = 0; from < 2; ++from)
        {
            ConvolutionReverb reverb;
            reverb.prepare (rate);
            KernelBuilder builder (reverb);
            builder.buildNow (request);
            auto controls = asked;
            controls.mix = 1.0f;

            std::vector<float> l (wait + length, 0.0f), r (wait + length, 0.0f);
            (from == 0 ? l : r)[wait] = 1.0f;

            for (std::size_t at = 0; at < l.size(); at += 480)
                reverb.process (l.data() + at, r.data() + at, std::min<std::size_t> (480, l.size() - at), controls);

            set.paths[2 * from].assign (l.begin() + static_cast<std::ptrdiff_t> (wait), l.end());
            set.paths[2 * from + 1].assign (r.begin() + static_cast<std::ptrdiff_t> (wait), r.end());
        }

        return set;
    }

    double energy (const ImpulseResponseSet& set)
    {
        auto sum = 0.0;

        for (const auto& path : set.paths)
            for (const auto x : path)
                sum += static_cast<double> (x) * x;

        return sum;
    }

    /** How far one set is from another, in dB of the other. */
    double differenceDb (ImpulseResponseSet a, const ImpulseResponseSet& b)
    {
        for (std::size_t p = 0; p < a.paths.size(); ++p)
            for (std::size_t n = 0; n < a.paths[p].size(); ++n)
                a.paths[p][n] -= n < b.paths[p].size() ? b.paths[p][n] : 0.0f;

        return 10.0 * std::log10 (energy (a) / energy (b) + 1.0e-30);
    }

    /** The same room, with its living tail fed as the reverb feeds it: a wait of so many samples
        and a part of one is a mix of the two whole ones either side. */
    std::vector<PlayedRoom> asFed (const PlayedRoom& room)
    {
        const auto wait = static_cast<float> (room.tail.inputDelaySeconds * rate);
        const auto whole = std::floor (wait);
        std::vector<PlayedRoom> both { room, room };
        both[0].tail.inputDelaySeconds = static_cast<float> (whole / rate);
        both[1].tail.inputDelaySeconds = static_cast<float> ((whole + 1.0f) / rate);
        both[0].gain = 1.0f - (wait - whole);
        both[1].gain = wait - whole;
        return both;
    }

    PlayedRoom flat (std::vector<float> path, float gain)
    {
        auto set = std::make_shared<ImpulseResponseSet>();
        set->sampleRate = rate;
        set->paths = { path, path, path, path };
        PlayedRoom room;
        room.convolved = std::move (set);
        room.gain = gain;
        return room;
    }
}

TEST_CASE ("Rooms that play together answer a click as the reverb does, living tail and all", "[played]")
{
    for (const auto& request : { modelled (0.0f), modelled (60.0f), algorithm (0), algorithm (3) })
    {
        INFO ((request.algorithmic ? "algorithm, " : "modelled, ") << request.livingPercent << " % living, " << request.decaySeconds[4] << " s");
        const auto room = built (request);
        REQUIRE (room.convolved != nullptr);
        const auto answers = playedTogether (asFed (room));
        REQUIRE (answers.size() == 1);
        CHECK (differenceDb (clicked (request, answers[0].length(), {}, 4800), answers[0]) < -80.0);
    }
}

TEST_CASE ("A room in two parts answers a click with each at its level, as the reverb does", "[played][morph]")
{
    for (auto request : { modelled (0.0f), modelled (60.0f), algorithm (0) })
    {
        INFO ((request.algorithmic ? "algorithm, " : "modelled, ") << request.livingPercent << " % living");
        request.splitSeconds = mixingTimeSeconds (request);
        auto room = built (request);
        REQUIRE (room.splitSeconds > 0.0);

        for (const auto [early, late] : { std::pair { 1.0f, 0.4f }, std::pair { 0.0f, 1.0f }, std::pair { 0.7f, 0.0f } })
        {
            INFO ("early " << early << ", late " << late);
            room.early = early;
            room.late = late;
            ReverbControls controls;
            controls.earlyLevel = early;
            controls.lateLevel = late;
            const auto answer = playedTogether (asFed (room))[0];
            CHECK (differenceDb (clicked (request, answer.length(), controls, 4800), answer) < -70.0); // of one part, so of less than the whole
        }
    }
}

TEST_CASE ("With a living tail that moves there are three answers, from a turn of its movement", "[played]")
{
    const auto request = algorithm (0);
    const auto room = built (request);
    const auto still = playedTogether ({ room }, 0.0f, 0.7f), moving = playedTogether ({ room }, 0.8f, 0.7f);
    REQUIRE (still.size() == 1);
    REQUIRE (moving.size() == 3);

    // The first is the reverb's own answer to a click a tenth of a second after it started.
    ReverbControls controls;
    controls.movement = 0.8f;
    controls.movementRateHz = 0.7f;
    CHECK (differenceDb (clicked (request, moving[0].length(), controls, 4800), playedTogether (asFed (room), 0.8f, 0.7f)[0]) < -30.0);

    for (std::size_t a = 0; a < 3; ++a)
    {
        CHECK (energy (moving[a]) == Catch::Approx (energy (still[0])).epsilon (0.2));
        CHECK (differenceDb (moving[a], moving[(a + 1) % 3]) > -20.0);
    }

    // Movement is the living tail's alone, so a room without one has one answer.
    CHECK (playedTogether ({ built (modelled (0.0f)) }, 0.8f, 0.7f).size() == 1);
}

TEST_CASE ("Rooms that play together are added at their levels, as long as the longest", "[played]")
{
    const auto one = flat ({ 1.0f, 2.0f, 3.0f }, 0.5f), other = flat ({ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f }, 2.0f);
    const auto muted = flat (std::vector<float> (50, 1.0f), 0.0f);
    const auto answers = playedTogether ({ one, muted, other, PlayedRoom {} });
    REQUIRE (answers.size() == 1);
    CHECK (answers[0].sampleRate == rate);

    for (const auto& path : answers[0].paths)
        CHECK (path == std::vector<float> { 2.5f, 3.0f, 3.5f, 2.0f, 2.0f });

    CHECK (playedTogether ({}).empty());
    CHECK (playedTogether ({ muted, PlayedRoom {} }).empty());
    CHECK (playedTogether ({ flat (std::vector<float> (static_cast<std::size_t> (12.0 * rate), 0.1f), 1.0f) })[0].length()
           == static_cast<std::size_t> (playedSeconds * rate));
}

TEST_CASE ("The builder says what its kernel plays: an algorithm's early part, and its tail beside it", "[played]")
{
    ConvolutionReverb reverb;
    reverb.prepare (rate);
    KernelBuilder builder (reverb);

    builder.buildNow (algorithm (0));
    CHECK (builder.lastPlayed().convolved->length() < builder.lastResponses()->length() / 4);
    CHECK (builder.lastPlayed().tail.valid);
    CHECK (builder.lastPlayed().living == 1.0f);
    CHECK (builder.lastPlayed().gain == 1.0f);

    builder.buildNow (modelled (0.0f));
    CHECK (builder.lastPlayed().convolved == builder.lastResponses());
    CHECK (builder.lastPlayed().living == 0.0f);
}
