#include "PluginTestHelpers.h"

#include <Library.h>

#include <drenched/SurroundResponse.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace drenched;

/*  Morph: a second space beside the chosen one, its wet part fading in as the chosen
    one's fades out (DrenchedProcessor::render). At 0 % the plugin plays exactly as it did
    before morphing; at 100 % the reverberation is the morph space's alone. */

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    /** The decay controls as choosing a space sets them: its own curve. */
    void decayOf (DrenchedProcessor& p, const std::array<float, 8>& decay)
    {
        for (size_t band = 0; band < decay.size(); ++band)
            set (p, ParamIDs::decay[band], decay[band]);
    }

    struct Setup
    {
        juce::String space, morphSpace;
        float morph = 0.0f, mix = 100.0f;
    };

    /** A plugin set up and prepared, its rooms built. */
    void prepare (testing::Plugin& p, const Setup& s, const std::function<void (DrenchedProcessor&)>& more = {})
    {
        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, s.space, nullptr);
            p->getUiState().setProperty (UiIDs::morphSpace, s.morphSpace, nullptr);
            set (*p, ParamIDs::mix, s.mix);
            set (*p, ParamIDs::morph, s.morph);

            if (more)
                more (*p);

            p->prepareToPlay (rate, blockSize);
        });

        REQUIRE (testing::builderIdle (*p));
    }

    /** Half a second of silence (every glide settled), then an impulse and the tail after
        it: both outputs, end to end. */
    std::vector<float> playImpulse (DrenchedProcessor& p, int totalSamples)
    {
        std::vector<float> out;
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;

        for (int start = 0; start < static_cast<int> (0.5 * rate); start += blockSize)
        {
            buffer.clear();
            p.processBlock (buffer, midi);
        }

        for (int start = 0; start < totalSamples; start += blockSize)
        {
            buffer.clear();

            if (start == 0)
            {
                buffer.setSample (0, 0, 1.0f);
                buffer.setSample (1, 0, 0.5f);
            }

            p.processBlock (buffer, midi);

            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < blockSize; ++n)
                    out.push_back (buffer.getSample (c, n));
        }

        return out;
    }

    std::vector<float> play (const Setup& s, const std::function<void (DrenchedProcessor&)>& more = {}, int samples = 48000)
    {
        testing::Plugin p;
        prepare (p, s, more);
        return playImpulse (*p, samples);
    }

    double energy (const std::vector<float>& x)
    {
        double e = 0.0;

        for (const auto v : x)
            e += static_cast<double> (v) * v;

        return e;
    }

    double worstDifference (const std::vector<float>& a, const std::vector<float>& b)
    {
        REQUIRE (a.size() == b.size());
        double worst = 0.0;

        for (std::size_t i = 0; i < a.size(); ++i)
            worst = std::max (worst, static_cast<double> (std::abs (a[i] - b[i])));

        return worst;
    }

    /** Each 50 ms window's level in dB, both outputs together. */
    std::vector<double> envelopeDb (const std::vector<float>& interleavedBlocks)
    {
        std::vector<double> windows;
        const auto window = static_cast<std::size_t> (0.05 * rate);

        for (std::size_t i = 0; i < interleavedBlocks.size(); ++i)
        {
            const auto block = i / static_cast<std::size_t> (2 * blockSize);
            const auto n = block * static_cast<std::size_t> (blockSize) + i % static_cast<std::size_t> (blockSize);
            const auto w = n / window;

            if (w >= windows.size())
                windows.resize (w + 1, 0.0);

            windows[w] += static_cast<double> (interleavedBlocks[i]) * interleavedBlocks[i];
        }

        for (auto& w : windows)
            w = 10.0 * std::log10 (w + 1.0e-30);

        return windows;
    }

    double peak (const std::vector<float>& x)
    {
        double most = 0.0;

        for (const auto v : x)
            most = std::max (most, static_cast<double> (std::abs (v)));

        return most;
    }
}

TEST_CASE ("At 0 % Morph plays the chosen space exactly as before, whatever the morph space", "[morph][audio]")
{
    const auto before = play ({ "modelled-hall", "", 0.0f, 30.0f });

    for (const auto* morphSpace : { "modelled-room", "algorithm-plate", "stpauls-ortf" })
    {
        INFO (morphSpace);
        CHECK (play ({ "modelled-hall", morphSpace, 0.0f, 30.0f }) == before);
    }

    // Up, but with no morph space, or one it can't move to, Morph changes nothing either.
    for (const auto* morphSpace : { "", "modelled-hall", "user", "described", "no-such-space" })
    {
        INFO (morphSpace);
        CHECK (play ({ "modelled-hall", morphSpace, 100.0f, 30.0f }) == before);
    }
}

TEST_CASE ("At 100 % Morph plays the morph space's reverberation alone", "[morph][audio]")
{
    // The decay controls at the chosen space's own curve, so the morph space plays at its own.
    // A modelled morph space has a diffuse field of its own (ImpulseResponseRequest::noiseSeed):
    // the same room, the same decay and level, but not the same samples.
    const auto morphed = play ({ "modelled-hall", "modelled-room", 100.0f },
                               [] (DrenchedProcessor& p) { decayOf (p, bundledSpaces[0].decaySeconds); });
    const auto room = play ({ "modelled-room", "", 0.0f }, [] (DrenchedProcessor& p) { decayOf (p, bundledSpaces[3].decaySeconds); });

    REQUIRE (energy (room) > 0.0);
    CHECK (10.0 * std::log10 (energy (morphed) / energy (room)) == Catch::Approx (0.0).margin (0.3));

    // Window by window, it dies away as the room does, until it is 50 dB down.
    const auto windows = envelopeDb (room);
    const auto morphedWindows = envelopeDb (morphed);

    for (std::size_t w = 0; w < windows.size() && windows[w] > windows.front() - 50.0; ++w)
    {
        INFO ("window " << w);
        CHECK (morphedWindows[w] == Catch::Approx (windows[w]).margin (1.0));
    }

    SECTION ("an algorithm")
    {
        const auto toPlate = play ({ "modelled-room", "algorithm-plate", 100.0f },
                                   [] (DrenchedProcessor& p) { decayOf (p, bundledSpaces[3].decaySeconds); });
        const auto plate = play ({ "algorithm-plate", "", 0.0f }, [] (DrenchedProcessor& p)
        {
            decayOf (p, algorithmSpaces[3].decaySeconds);
            set (p, ParamIDs::diffusion, algorithmSpaces[3].diffusionPercent);
            set (p, ParamIDs::density, algorithmSpaces[3].densityPercent);
        });

        CHECK (worstDifference (toPlate, plate) < 1.0e-4 * peak (plate));
    }

    SECTION ("a library recording")
    {
        const auto* space = library::find ("stpauls-ortf");
        REQUIRE (space != nullptr);
        std::array<float, 8> bands {};

        for (size_t b = 0; b < bands.size(); ++b)
            bands[b] = static_cast<float> (static_cast<double> (space->info["bands"][static_cast<int> (b)]));

        const auto toHall = play ({ "modelled-room", "stpauls-ortf", 100.0f },
                                  [] (DrenchedProcessor& p) { decayOf (p, bundledSpaces[3].decaySeconds); });
        const auto hall = play ({ "stpauls-ortf", "", 0.0f }, [&bands] (DrenchedProcessor& p) { decayOf (p, bands); });

        CHECK (worstDifference (toHall, hall) < 1.0e-4 * peak (hall));
    }
}

TEST_CASE ("Morph can take the tail alone and leave the chosen space its early reflections", "[morph][audio]")
{
    const auto played = [] (const char* to, float morph, bool tailOnly)
    {
        return play ({ "modelled-hall", to, morph }, [tailOnly] (DrenchedProcessor& p)
        {
            decayOf (p, bundledSpaces[0].decaySeconds);
            set (p, ParamIDs::predelay, 0.0f);

            if (tailOnly)
                set (p, ParamIDs::morphTail, 1.0f);
        });
    };

    // The first second's two parts, of the left output: up to where the hall's early
    // reflections start to give way, and from where they are over.
    const auto left = [] (const std::vector<float>& x, double from, double to)
    {
        std::vector<float> part;

        for (auto n = static_cast<std::size_t> (from * rate); n < static_cast<std::size_t> (to * rate); ++n)
            part.push_back (x[n / blockSize * 2 * blockSize + n % blockSize]);

        return part;
    };

    ImpulseResponseRequest hall;
    hall.space = 0;
    const auto split = mixingTimeSeconds (hall);
    REQUIRE (split > 0.02);
    const auto chosen = played ("stpauls-ortf", 0.0f, false);

    // Off is what Morph always did, and at 0 % the switch makes no difference.
    CHECK (worstDifference (played ("stpauls-ortf", 0.0f, true), chosen) < 1.0e-4 * peak (chosen));

    for (const auto* to : { "stpauls-ortf", "modelled-room", "algorithm-plate" })
    {
        INFO (to);
        const auto whole = played (to, 100.0f, false), tail = played (to, 100.0f, true), half = played (to, 50.0f, true);
        const auto late = left (whole, 2.0 * split, 0.9), early = left (chosen, 0.0, split);

        // All the way up, the tail is the other space's and nothing of the hall's is left in it.
        CHECK (worstDifference (left (tail, 2.0 * split, 0.9), late) < 1.0e-4 * peak (whole));
        CHECK (worstDifference (left (chosen, 2.0 * split, 0.9), late) > 0.05 * peak (late));

        // The early reflections are the hall's, however far the tail has moved. (An algorithm's
        // own tail may start before the hall's early reflections are over.)
        if (juce::String (to) != "algorithm-plate")
        {
            CHECK (worstDifference (left (tail, 0.0, split), early) < 1.0e-4 * peak (early));
            CHECK (worstDifference (left (half, 0.0, split), early) < 1.0e-4 * peak (early));
            CHECK (worstDifference (left (whole, 0.0, split), early) > 0.05 * peak (early));
        }

        // Half way, the two tails share it at equal power.
        const auto expected = 0.5 * (energy (late) + energy (left (chosen, 2.0 * split, 0.9)));
        CHECK (10.0 * std::log10 (energy (left (half, 2.0 * split, 0.9)) / expected) == Catch::Approx (0.0).margin (0.7));
    }
}

TEST_CASE ("Mics in a group keep their early reflections too when only the tail morphs", "[morph][audio][rig]")
{
    const auto played = [] (float morph, bool tailOnly)
    {
        return play ({ "modelled-hall", "stpauls-ortf", morph }, [tailOnly] (DrenchedProcessor& p)
        {
            decayOf (p, bundledSpaces[0].decaySeconds);
            set (p, ParamIDs::predelay, 0.0f);
            set (p, ParamIDs::morphTail, tailOnly ? 1.0f : 0.0f);
            REQUIRE (p.applyRigMessage (juce::JSON::parse (R"({"seq":1,"base":0,"ops":[)"
                                                           R"({"op":"add","group":{"id":"room","name":"Room","role":"room","closeFar":"far"}},)"
                                                           R"({"op":"assignGroup","group":"room","slot":1},)"
                                                           R"({"op":"add","mic":{"id":"a","group":"room","anchor":{"free":{"x":4,"y":9,"z":3}},"aim":{"az":0,"el":0},"pattern":0}}]})")).ok);
        });
    };

    ImpulseResponseRequest hall;
    hall.space = 0;
    const auto early = static_cast<std::size_t> (mixingTimeSeconds (hall) * rate) / blockSize * 2 * blockSize;
    const auto late = static_cast<std::size_t> (2.0 * mixingTimeSeconds (hall) * rate + blockSize) / blockSize * 2 * blockSize;
    const auto chosen = played (0.0f, true), tail = played (100.0f, true), whole = played (100.0f, false);
    const auto between = [] (const std::vector<float>& x, std::size_t from, std::size_t to)
    {
        return std::vector<float> (x.begin() + static_cast<std::ptrdiff_t> (from), x.begin() + static_cast<std::ptrdiff_t> (to));
    };

    REQUIRE (early > 0);
    REQUIRE (energy (between (chosen, 0, early)) > 0.0);
    CHECK (worstDifference (between (tail, 0, early), between (chosen, 0, early)) < 1.0e-4 * peak (chosen));
    CHECK (worstDifference (between (tail, late, tail.size()), between (whole, late, whole.size())) < 1.0e-4 * peak (whole));
}

TEST_CASE ("The morph space's decay follows the decay controls by the same proportion", "[morph][audio]")
{
    // The chosen space's decay doubled: the morph space plays at twice its own.
    std::array<float, 8> doubledHall {}, doubledChamber {};

    for (size_t b = 0; b < 8; ++b)
    {
        doubledHall[b] = 2.0f * bundledSpaces[0].decaySeconds[b];
        doubledChamber[b] = 2.0f * algorithmSpaces[2].decaySeconds[b];
    }

    const auto morphed = play ({ "modelled-hall", "algorithm-chamber", 100.0f }, [&] (DrenchedProcessor& p) { decayOf (p, doubledHall); });
    const auto chamber = play ({ "algorithm-chamber", "", 0.0f }, [&] (DrenchedProcessor& p)
    {
        decayOf (p, doubledChamber);
        set (p, ParamIDs::diffusion, algorithmSpaces[2].diffusionPercent);
        set (p, ParamIDs::density, algorithmSpaces[2].densityPercent);
    });

    CHECK (worstDifference (morphed, chamber) < 1.0e-4 * peak (chamber));
}

TEST_CASE ("Half way, both spaces play and the level holds", "[morph][audio]")
{
    const Setup hall { "modelled-hall", "modelled-chapel", 0.0f };
    const auto a = play (hall), b = play ({ "modelled-hall", "modelled-chapel", 100.0f });
    const auto half = play ({ "modelled-hall", "modelled-chapel", 50.0f });

    // Equal power: half of each, as two rooms' reverberation hardly correlates.
    const auto expected = 0.5 * (energy (a) + energy (b));
    CHECK (10.0 * std::log10 (energy (half) / expected) == Catch::Approx (0.0).margin (0.5));

    // And it is both: it differs from either alone.
    CHECK (worstDifference (half, a) > 0.01 * peak (a));
    CHECK (worstDifference (half, b) > 0.01 * peak (b));
}

TEST_CASE ("Moving Morph while a note holds never clicks", "[morph][audio][clicks]")
{
    // As the click tests judge every control (ClickTests.cpp): a steady 110 Hz tone, Morph
    // jumping in one block, and anything sharp in what comes out (its third difference)
    // kept 40 dB under the tone, or under how rough the setting sounds anyway.
    const auto morphSpace = GENERATE (as<const char*> {}, "modelled-room", "stpauls-ortf", "algorithm-plate");
    testing::Plugin p;
    const auto tailOnly = GENERATE (false, true);
    prepare (p, { "modelled-hall", morphSpace, 0.0f, 50.0f }, [tailOnly] (DrenchedProcessor& d) { set (d, ParamIDs::morphTail, tailOnly ? 1.0f : 0.0f); });

    std::vector<float> out;
    auto phase = 0.0;
    juce::MidiBuffer midi;

    const auto playFor = [&] (double seconds)
    {
        for (int b = 0; b < static_cast<int> (seconds * rate) / blockSize; ++b)
        {
            juce::AudioBuffer<float> buffer (2, blockSize);

            for (int n = 0; n < blockSize; ++n)
            {
                const auto v = 0.25f * static_cast<float> (std::sin (phase));
                phase += 2.0 * std::numbers::pi * 110.0 / rate;
                buffer.setSample (0, n, v);
                buffer.setSample (1, n, v);
            }

            p->processBlock (buffer, midi);
            out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + blockSize);
        }
    };

    const auto roughness = [&out] (std::size_t from, std::size_t to)
    {
        auto most = 0.0f;

        for (auto n = std::max<std::size_t> (from, 3); n < to; ++n)
            most = std::max (most, std::abs (out[n] - 3.0f * out[n - 1] + 3.0f * out[n - 2] - out[n - 3]));

        return most;
    };

    const auto level = [&out] (std::size_t from, std::size_t to)
    {
        auto most = 0.0f;

        for (auto n = from; n < to; ++n)
            most = std::max (most, std::abs (out[n]));

        return most;
    };

    const auto decibels = [] (float x) { return juce::Decibels::gainToDecibels (x, -200.0f); };
    playFor (1.0);

    for (const auto to : { 100.0f, 0.0f, 60.0f, 100.0f, 30.0f })
    {
        const auto jump = out.size();
        const auto before = level (jump - 12000, jump);
        testing::onMessageThread ([&] { set (*p, ParamIDs::morph, to); });
        playFor (1.0);

        const auto loud = std::max (before, level (out.size() - 12000, out.size()));
        const auto click = decibels (roughness (jump, jump + 24000) / loud);
        const auto settled = decibels (roughness (out.size() - 12000, out.size()) / loud);

        INFO (morphSpace << " to " << to << " %: click " << click << " dB, settled " << settled << " dB");
        CHECK (click < std::max (-40.0f, settled + 6.0f));
    }
}

TEST_CASE ("The morph space is kept in the session and in scenes; an older scene leaves it alone", "[morph][scenes]")
{
    testing::Plugin p;

    juce::MemoryBlock session;

    testing::onMessageThread ([&]
    {
        p->getUiState().setProperty (UiIDs::spaceId, "modelled-hall", nullptr);
        p->getUiState().setProperty (UiIDs::morphSpace, "algorithm-plate", nullptr);
        set (*p, ParamIDs::morph, 40.0f);
        p->getStateInformation (session);
    });

    {
        testing::Plugin other;

        testing::onMessageThread ([&]
        {
            other->setStateInformation (session.getData(), static_cast<int> (session.getSize()));
            ((juce::Timer&) *other).timerCallback(); // applies the session, as the timer does
            CHECK (other->chosenMorphId() == "algorithm-plate");
            CHECK (other->getState().getRawParameterValue (ParamIDs::morph)->load() == Catch::Approx (40.0f));
        });
    }

    testing::onMessageThread ([&]
    {
        p->storeScene (1, "Plate");
        p->getUiState().setProperty (UiIDs::morphSpace, "modelled-room", nullptr);
        p->storeScene (2, "Room");

        p->recallScene (1, true);
        CHECK (p->chosenMorphId() == "algorithm-plate");
        p->recallScene (2, true);
        CHECK (p->chosenMorphId() == "modelled-room");

        // Stored before morphing: no morph space in it, and none of Morph either.
        auto older = p->getState().state.getChildWithName (SceneIDs::tree).getChild (0);
        REQUIRE (older.isValid());
        older.removeProperty (SceneIDs::morphSpace, nullptr);
        older.removeProperty (ParamIDs::morph, nullptr);

        p->recallScene (static_cast<int> (older.getProperty (SceneIDs::number)), true);
        CHECK (p->chosenMorphId() == "modelled-room");
        CHECK (p->getState().getRawParameterValue (ParamIDs::morph)->load() == 0.0f);
    });
}

TEST_CASE ("Morph moves only between spaces the plugin has, and never to the chosen one", "[morph]")
{
    testing::Plugin p;

    testing::onMessageThread ([&]
    {
        auto ui = p->getUiState();
        ui.setProperty (UiIDs::spaceId, "modelled-hall", nullptr);

        for (const auto* id : { "modelled-room", "algorithm-hall", "stpauls-ortf" })
        {
            ui.setProperty (UiIDs::morphSpace, id, nullptr);
            CHECK (p->chosenMorphId() == id);
        }

        for (const auto* id : { "", "modelled-hall", "user", "described", "algorithm-", "nonsense" })
        {
            INFO (id);
            ui.setProperty (UiIDs::morphSpace, id, nullptr);
            CHECK (p->chosenMorphId().isEmpty());
        }

        // An unknown morph space (a newer Drenched's) plays as none, and the interface says so.
        ui.setProperty (UiIDs::morphSpace, "space-from-the-future", nullptr);
        CHECK (p->savedByNewer());
        ui.setProperty (UiIDs::morphSpace, "", nullptr);
        CHECK_FALSE (p->savedByNewer());
    });
}

TEST_CASE ("While Morph is up, the tail hosts are told covers the morph space", "[morph][tail]")
{
    testing::Plugin p;
    prepare (p, { "modelled-room", "modelled-chapel", 0.0f }, [] (DrenchedProcessor& d) { decayOf (d, bundledSpaces[3].decaySeconds); });
    playImpulse (*p, blockSize);
    const auto room = p->getTailLengthSeconds();
    REQUIRE (room > 0.0);

    testing::onMessageThread ([&] { set (*p, ParamIDs::morph, 50.0f); });
    playImpulse (*p, blockSize);
    CHECK (p->getTailLengthSeconds() > room + 1.0); // the chapel rings seconds longer

    testing::onMessageThread ([&] { set (*p, ParamIDs::morph, 0.0f); });
    CHECK (p->getTailLengthSeconds() == room);
}
