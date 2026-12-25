#include "PluginTestHelpers.h"

#include <TestHelpers.h>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <memory>
#include <random>
#include <utility>
#include <vector>

using namespace drenched;

/*  The audio thread must never wait, so the whole plugin's audio path, not just the
    engine's, never takes or gives back memory: either can take a lock inside the
    allocator, or a free of a large kernel can take milliseconds. Here every way a
    session changes while it plays (each control end to end, a new room, a scene, a
    capture, bypass, tempo, odd block sizes) runs with every allocation and free on
    the audio thread counted. The interface's timer runs between blocks, uncounted,
    and the builder on its own thread, as in a host. */

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 256;

    juce::RangedAudioParameter* find (DrenchedProcessor& p, const juce::String& id)
    {
        return dynamic_cast<juce::RangedAudioParameter*> (p.getState().getParameter (id));
    }

    struct Host
    {
        DrenchedProcessor& p;
        std::size_t allocations = 0, frees = 0;
        bool bypassed = false;
        int blocks = 0, channels = 2;
        std::mt19937 rng { 5u };

        void block (int size)
        {
            juce::AudioBuffer<float> buffer (channels, size);
            juce::MidiBuffer midi;
            std::uniform_real_distribution<float> noise (-0.3f, 0.3f);

            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < size; ++i)
                    buffer.setSample (c, i, noise (rng));

            {
                testing::AllocationCounter counter;

                if (bypassed)
                    p.processBlockBypassed (buffer, midi);
                else
                    p.processBlock (buffer, midi);

                allocations += counter.count();
                frees += counter.freed();
            }

            // The interface's timer, about every 50 ms.
            if (++blocks % 9 == 0)
                tick();
        }

        /** What the processor's timer does. Timer is a private base, which only a C-style
            cast may reach. */
        void tick() { ((juce::Timer&) p).timerCallback(); }

        /** Plays in real time's order: the builder gets time to work between blocks. */
        void play (double seconds, int size = blockSize)
        {
            for (int b = 0; b < static_cast<int> (seconds * rate) / size; ++b)
            {
                block (size);

                if (b % 4 == 0)
                    juce::Thread::sleep (1);
            }
        }

        /** Makes a change and lets the timer hand it to the builder, then plays, with the
            builder working on its own thread meanwhile, until the builder has built
            everything asked of it, and on until the old room has faded out. So a new room
            always lands in a counted block, however slow the machine. Returns whether a
            new room was built. */
        bool playThrough (const std::function<void()>& change)
        {
            const auto before = p.responseVersion();
            testing::onMessageThread (change);
            tick();

            const auto giveUp = juce::Time::getMillisecondCounterHiRes() + static_cast<double> (testing::buildTimeout.count());

            while (! p.waitForBuilder (5))
            {
                REQUIRE (juce::Time::getMillisecondCounterHiRes() < giveUp); // a hang, not a slow machine
                play (0.01);
            }

            play (0.2);
            return p.responseVersion() != before;
        }

        /** playThrough, and the room built must be the one the change asks for: a change
            that needs a new room gets one, and one that doesn't, doesn't. */
        void changeRoom (const std::function<void()>& change)
        {
            REQUIRE (p.roomIsCurrent());
            auto needsRoom = false;

            const auto built = playThrough ([&]
            {
                change();
                needsRoom = ! p.roomIsCurrent();
            });

            CHECK (built == needsRoom);
            CHECK (p.roomIsCurrent());
        }

        void check (const char* what)
        {
            INFO (what);
            CHECK (allocations == 0);
            CHECK (frees == 0);
            allocations = frees = 0;
        }
    };

    struct Playing
    {
        testing::Plugin p;
        Host host { *p };

        Playing()
        {
            testing::onMessageThread ([this] { p->prepareToPlay (rate, blockSize); });

            // The first room arrives before counting starts.
            host.playThrough ([] {});
            host.allocations = host.frees = 0;
        }
    };

    /** Chooses a space as the browser does. The tests can't run the message loop that
        brings a recording read in the background, so it is read at once, as a scene
        recalled for a bounce does. */
    void chooseSpace (DrenchedProcessor& p, const juce::String& id)
    {
        p.getUiState().setProperty (UiIDs::spaceId, id, nullptr);
        p.storeScene (8, id);
        p.recallScene (8, true);
    }
}

TEST_CASE ("The counter sees every way memory is taken and given back", "[plugin][realtime]")
{
    // Seen where the compiler can't prove the memory unused, so it can't leave out the
    // allocations.
    static void* volatile seen = nullptr;
    std::size_t taken = 0, given = 0;

    {
        testing::AllocationCounter counter;
        auto* number = new int (1);
        seen = number;
        delete number;
        juce::HeapBlock<float> block (100);
        seen = block.get();
        block.free();
        taken = counter.count();
        given = counter.freed();
    }

    (void) seen;
    CHECK (taken == (testing::AllocationCounter::seesMalloc() ? 2 : 1));
    CHECK (given == taken);
}

// One test case per control (TestType::value is its place in ParamIDs::ordered), so each
// is its own CTest entry: they run in parallel, and each stays well inside the timeout
// under sanitizers, where all of them in one would not.
TEMPLATE_LIST_TEST_CASE ("A control moves end to end without memory taken or given back on the audio thread", "[plugin][realtime]",
                         testing::EachParameter)
{
    const auto* id = ParamIDs::ordered[TestType::value];
    INFO (id);

    Playing playing;
    auto& host = playing.host;
    auto& p = playing.p;

    host.play (0.25);
    host.check ("playing");

    auto* control = find (*p, id);
    REQUIRE (control != nullptr);
    const auto was = control->getValue();

    // To the far end of its range and back: a new room each way for the controls that
    // change the room, each landing in a counted block.
    host.changeRoom ([&] { control->setValueNotifyingHost (was < 0.5f ? 1.0f : 0.0f); });
    host.check ("to the far end");

    host.changeRoom ([&] { control->setValueNotifyingHost (was); });
    host.check ("and back");
}

TEST_CASE ("Every control moves at once without memory taken or given back on the audio thread", "[plugin][realtime]")
{
    Playing playing;
    auto& host = playing.host;
    auto& p = playing.p;

    host.play (0.25);
    host.check ("playing");

    // Every control to the far end of its range at once, then all back at once.
    std::vector<std::pair<juce::RangedAudioParameter*, float>> was;

    for (const auto* id : ParamIDs::ordered)
    {
        auto* control = find (*p, id);
        REQUIRE (control != nullptr);
        was.emplace_back (control, control->getValue());
    }

    host.changeRoom ([&]
    {
        for (const auto& [control, value] : was)
            control->setValueNotifyingHost (value < 0.5f ? 1.0f : 0.0f);
    });

    host.check ("every control at the far end");

    host.changeRoom ([&]
    {
        for (const auto& [control, value] : was)
            control->setValueNotifyingHost (value);
    });

    host.check ("every control back");
}

TEST_CASE ("Rooms, scenes, bypass, tempo and captures play without memory taken or given back on the audio thread", "[plugin][realtime]")
{
    Playing playing;
    auto& host = playing.host;
    auto& p = playing.p;

    // A new instance plays St Paul's (ORTF), so the first room chosen is another.
    for (const auto* id : { "modelled-chapel", "stpauls-hall", "stpauls-ortf", "modelled-hall" })
    {
        INFO (id);
        CHECK (host.playThrough ([&] { chooseSpace (*p, id); }));
        host.check (id);
    }

    host.playThrough ([&] { p->storeScene (2, "Chapel"); chooseSpace (*p, "modelled-room"); });
    CHECK (host.playThrough ([&] { p->recallScene (2); }));
    host.check ("a scene recalled");

    host.playThrough ([&] { p->playTestSound ("snare", true); });
    host.play (2.0);
    CHECK (p->getSoundCheck().state() == SoundCheck::State::playing);
    testing::onMessageThread ([&] { p->playTestSound ("drums", false); });
    host.play (0.5);
    testing::onMessageThread ([&] { p->stopTestSound(); });
    host.play (0.5);
    host.check ("sound checks");

    host.bypassed = true;
    host.play (0.5);
    host.bypassed = false;
    host.play (0.5);
    host.check ("bypass");

    struct Head final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (97.0);
            info.setIsPlaying (true);
            return info;
        }
    } head;

    p->setPlayHead (&head);
    host.playThrough ([&] { find (*p, ParamIDs::predelaySync)->setValueNotifyingHost (1.0f); });
    host.play (0.5);
    p->setPlayHead (nullptr);
    host.check ("tempo");

    for (const auto size : { 1, 7, 0, 1000, 4096 })
        for (int i = 0; i < 20; ++i)
            host.block (size);

    // Offline, hosts hand over blocks far larger than they prepared for.
    for (const auto size : { 65536, 1048576 })
        for (int i = 0; i < 2; ++i)
            host.block (size);

    host.check ("odd block sizes");

    testing::onMessageThread ([&]
    {
        auto options = std::make_unique<juce::DynamicObject>();
        options->setProperty ("sweepSeconds", 2.0);
        options->setProperty ("tailSeconds", 1.0);
        p->startCapture (juce::var (options.release()));
    });

    REQUIRE (p->captureStatus()["stage"].toString() == "playing");
    host.play (3.5);
    host.check ("capturing a space");

    // The take is analysed off the audio thread; meanwhile the room plays on.
    for (int i = 0; i < 300 && p->captureStatus()["stage"].toString() == "working"; ++i)
    {
        host.play (0.01);
        juce::Thread::sleep (10);
    }

    CHECK (p->captureStatus()["stage"].toString() != "playing");
    host.check ("after the capture");
}

TEST_CASE ("Mic group lanes start, play, change and stop without memory taken or given back on the audio thread", "[plugin][realtime][rig]")
{
    Playing playing;
    auto& host = playing.host;
    auto& p = playing.p;

    const auto rigMessage = [] (const char* ops) { return juce::JSON::parse (juce::String ("{\"seq\":1,\"base\":0,\"ops\":") + ops + "}"); };

    host.playThrough ([&]
    {
        chooseSpace (*p, "modelled-room");
        REQUIRE (p->applyRigMessage (rigMessage (R"([{"op":"add","group":{"id":"room","slot":1,"closeFar":"far"}},
            {"op":"add","group":{"id":"spots","slot":2,"closeFar":"close"}},
            {"op":"add","mic":{"id":"a","group":"room","anchor":{"main":true},"pan":-1,"pattern":0}},
            {"op":"add","mic":{"id":"b","group":"spots","anchor":{"free":{"x":3,"y":3,"z":1.5}},"pattern":0.5}},
            {"op":"add","mic":{"id":"c","group":"room","anchor":{"main":true},"pan":1,"pattern":0}}])")).ok);
    });

    REQUIRE (p->laneRunning (0));
    REQUIRE (p->laneRunning (1));
    host.play (0.25);
    host.check ("two lanes playing");

    host.play (0.1, 4096); // more than a lane takes at once
    host.play (0.1, 7);
    host.check ("odd block sizes");

    for (const auto* id : { ParamIDs::micGroupLevel[0], ParamIDs::micGroupMute[1], ParamIDs::closeFar })
    {
        auto* control = find (*p, id);

        for (const auto value : { 0.0f, 1.0f, 0.5f })
        {
            control->setValueNotifyingHost (value);
            host.play (0.05);
        }
    }

    host.check ("lane controls");

    // Moving and turning a group rebuilds its lane (and the main kernel, which keeps time
    // with every mic); a group with no mics moved changes nothing.
    for (const auto* id : { ParamIDs::micGroupAcross[0], ParamIDs::micGroupAlong[1], ParamIDs::micGroupTurn[0], ParamIDs::micGroupAlong[3] })
    {
        auto* control = find (*p, id);

        for (const auto value : { 0.7f, 0.2f, 0.5f })
        {
            control->setValueNotifyingHost (value);
            host.play (0.05);
        }
    }

    host.playThrough ([] {});
    host.check ("groups moved and turned");

    // A mic moved rebuilds its lane; a group taken out glides its lane to silence.
    host.playThrough ([&] { REQUIRE (p->applyRigMessage (rigMessage (R"([{"op":"move","id":"b","aim":{"az":40}}])")).ok); });
    host.check ("a mic moved");

    host.playThrough ([&] { REQUIRE (p->applyRigMessage (rigMessage (R"([{"op":"remove","id":"spots"}])")).ok); });
    CHECK_FALSE (p->laneRunning (1));
    host.play (0.2);
    host.check ("a lane stopped");

    host.playThrough ([&] { REQUIRE (p->applyRigMessage (rigMessage (R"([{"op":"assignGroup","group":"room","slot":3}])")).ok); });
    CHECK (p->laneRunning (2));
    CHECK_FALSE (p->laneRunning (0));
    host.play (0.2);
    host.check ("a group moved to another lane");
}

TEST_CASE ("Morph starts, moves, changes space and stops without memory taken or given back on the audio thread", "[plugin][realtime][morph]")
{
    Playing playing;
    auto& host = playing.host;
    auto& p = playing.p;
    auto* morph = find (*p, ParamIDs::morph);

    // A morph space is built at once, though Morph is still at 0 %.
    host.playThrough ([&] { p->getUiState().setProperty (UiIDs::morphSpace, "modelled-room", nullptr); });
    host.play (0.1);
    host.check ("a morph space chosen");

    for (const auto value : { 0.3f, 1.0f, 0.0f, 0.7f, 0.0f, 1.0f })
    {
        morph->setValueNotifyingHost (value);
        host.play (0.08);
    }

    host.check ("Morph moving");

    host.play (0.1, 4096);
    host.play (0.1, 7);
    host.check ("odd block sizes");

    // Another morph space swaps in while it plays; none glides it out.
    host.playThrough ([&] { p->getUiState().setProperty (UiIDs::morphSpace, "algorithm-plate", nullptr); });
    host.check ("another morph space");

    host.playThrough ([&] { p->getUiState().setProperty (UiIDs::morphSpace, "", nullptr); });
    host.play (0.2);
    host.check ("the morph space taken away");
}

TEST_CASE ("An Ambisonic output plays modelled, recorded and B-format rooms without memory taken or given back on the audio thread", "[plugin][realtime][ambisonic]")
{
    using Set = juce::AudioChannelSet;
    testing::Plugin p;
    Host host { *p };

    for (const auto& [in, out] : std::vector<std::pair<Set, Set>> { { Set::stereo(), Set::ambisonic (1) }, { Set::ambisonic (1), Set::ambisonic (1) },
                                                                    { Set::stereo(), Set::ambisonic (3) }, { Set::ambisonic (3), Set::ambisonic (3) } })
    {
        INFO (in.getDescription() << " in, " << out.getDescription() << " out");
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (in);
        layout.inputBuses.add (juce::AudioChannelSet::disabled()); // the sidechain
        layout.outputBuses.add (out);

        while (layout.outputBuses.size() < p->getBusCount (false))
            layout.outputBuses.add (Set::disabled());

        REQUIRE (testing::onMessageThread ([&] { return p->setBusesLayout (layout); }));
        testing::onMessageThread ([&] { p->prepareToPlay (rate, blockSize); });
        host.channels = out.size();
        host.playThrough ([] {});
        host.allocations = host.frees = 0;

        // A modelled room, a recorded stereo one, one recorded in B-format and an algorithm.
        for (const auto* id : { "modelled-hall", "stpauls-ortf", "newgrange", "algorithm-plate" })
        {
            host.playThrough ([&] { chooseSpace (*p, id); });
            host.play (0.1);
            host.check (id);
        }

        find (*p, ParamIDs::width)->setValueNotifyingHost (0.2f);
        find (*p, ParamIDs::living)->setValueNotifyingHost (1.0f);
        host.play (0.2);
        host.check ("width and living tail moved");
        host.play (0.1, 4096);
        host.play (0.1, 7);
        host.check ("odd block sizes");
    }
}

TEST_CASE ("The Ambisonic output beside a stereo one plays without memory taken or given back on the audio thread", "[plugin][realtime][ambisonic]")
{
    using Set = juce::AudioChannelSet;
    testing::Plugin p;
    Host host { *p };

    for (const auto order : { 1, 3 })
    {
        INFO ("order " << order);
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (Set::stereo());
        layout.inputBuses.add (juce::AudioChannelSet::disabled()); // the sidechain
        layout.outputBuses.add (Set::stereo());

        while (layout.outputBuses.size() < p->getBusCount (false))
            layout.outputBuses.add (layout.outputBuses.size() == DrenchedProcessor::ambisonicBus ? Set::ambisonic (order) : Set::disabled());

        REQUIRE (testing::onMessageThread ([&] { return p->setBusesLayout (layout); }));
        testing::onMessageThread ([&] { p->prepareToPlay (rate, blockSize); });
        REQUIRE (p->ambisonicOutputOrder() == order);
        host.channels = p->getTotalNumOutputChannels();
        host.playThrough ([] {});
        host.allocations = host.frees = 0;

        for (const auto* id : { "modelled-hall", "stpauls-ortf", "newgrange", "algorithm-plate" })
        {
            host.playThrough ([&] { chooseSpace (*p, id); });
            host.play (0.1);
            host.check (id);
        }

        host.playThrough ([&]
        {
            p->getUiState().setProperty (UiIDs::morphSpace, "modelled-hall", nullptr);
            find (*p, ParamIDs::morph)->setValueNotifyingHost (0.6f);
        });
        host.play (0.2);
        host.check ("morph up");

        // Mics in a lane, then that lane on its own output (which the host hasn't turned on).
        host.playThrough ([&]
        {
            chooseSpace (*p, "modelled-hall");
            const auto rig = juce::JSON::parse (R"({"seq":1,"base":0,"ops":[{"op":"add","group":{"id":"room","name":"Room","role":"room","closeFar":"far"}},)"
                                                R"({"op":"assignGroup","group":"room","slot":1},)"
                                                R"({"op":"add","mic":{"id":"a","group":"room","anchor":{"free":{"x":4,"y":9,"z":3}},"aim":{"az":0,"el":0},"pattern":0}}]})");
            // The rig stays from the first pass.
            if (order == 1)
                REQUIRE (p->applyRigMessage (rig).ok);
        });
        host.play (0.2);
        host.check ("a mic group in a lane");

        find (*p, ParamIDs::width)->setValueNotifyingHost (0.2f);
        find (*p, ParamIDs::lowCpu)->setValueNotifyingHost (1.0f);
        host.play (0.2);
        host.check ("width and Low CPU moved");
        host.bypassed = true;
        host.play (0.1);
        host.bypassed = false;
        host.check ("bypassed");
        host.play (0.1, 4096);
        host.play (0.1, 7);
        host.check ("odd block sizes");
        find (*p, ParamIDs::lowCpu)->setValueNotifyingHost (0.0f);
    }
}
