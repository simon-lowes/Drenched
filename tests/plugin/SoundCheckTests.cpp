#include "PluginTestHelpers.h"

#include <SoundCheck.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

using namespace drenched;
using Catch::Approx;

/*  Hearing a space while the host is stopped: the dry sounds the plugin carries (DrySounds),
    when one of them starts and stops (SoundCheck, here with a clock and a host of the
    test's own), and what of it reaches the plugin's output, a session and a bounce. */

namespace
{
    using State = SoundCheck::State;
    using Room = SoundCheck::Reverb::Room;

    float peakOf (const std::vector<float>& sound)
    {
        return std::accumulate (sound.begin(), sound.end(), 0.0f, [] (float most, float x) { return std::max (most, std::abs (x)); });
    }

    double levelOf (const std::vector<float>& sound)
    {
        return std::sqrt (std::accumulate (sound.begin(), sound.end(), 0.0, [] (double sum, float x) { return sum + static_cast<double> (x) * x; })
                          / static_cast<double> (sound.size()));
    }

    /** A sound check whose clock, host and reverb are the test's. */
    struct Studio
    {
        static constexpr double rate = 48000.0;
        static constexpr int block = 480; // 10 ms

        /** The audio has run for a while. */
        Studio()
        {
            check.prepare (rate);
            pass();
            now += SoundCheck::audioStartsWithin;
            heard.clear();
        }

        void play (const char* sound, bool again = false) { check.play (sound, again, now); }

        /** What the processor's timer does every 50 ms, with the audio of that long before
            each unless the host runs none. */
        void pass (int ticks = 1)
        {
            for (int t = 0; t < ticks; ++t)
            {
                for (int b = 0; b < 5 && hostRuns; ++b)
                {
                    std::array<float, block> samples {};
                    std::array<float*, 1> channels { samples.data() };
                    check.process (channels.data(), 1, block, transport);
                    heard.insert (heard.end(), samples.begin(), samples.end());
                }

                now += 50.0;
                check.poll (now, [this] { ++asked; return reverb; });
            }
        }

        /** The first sample heard from `from` on that isn't silence, or the end. */
        size_t firstHeard (size_t from = 0) const
        {
            return static_cast<size_t> (std::find_if (heard.begin() + static_cast<std::ptrdiff_t> (from), heard.end(), [] (float x) { return x != 0.0f; }) - heard.begin());
        }

        bool silent() const { return firstHeard() == heard.size(); }

        SoundCheck check;
        SoundCheck::Reverb reverb { Room::ready, 2.0 };
        double now = 1000.0;
        bool hostRuns = true, transport = false;
        int asked = 0; // how often it looked at the reverb
        std::vector<float> heard;
    };
}

TEST_CASE ("Every dry sound can be read at any rate, and is as long and as loud at each", "[soundcheck]")
{
    CHECK (drySounds::exists (drySounds::first));

    for (const auto* id : drySounds::ids)
    {
        INFO (id);
        const auto sound = drySounds::at (id, 48000.0);
        REQUIRE (sound != nullptr);

        const auto seconds = static_cast<double> (sound->size()) / 48000.0;
        CHECK (seconds > 0.3);
        CHECK (seconds < 5.0);
        CHECK (peakOf (*sound) > 0.1f);
        CHECK (peakOf (*sound) < 0.75f);
        CHECK (std::abs (sound->back()) < 0.001f); // it doesn't end in a click

        for (const auto other : { 8000.0, 44100.0, 96000.0, 192000.0 })
        {
            INFO (other);
            const auto resampled = drySounds::at (id, other);
            REQUIRE (resampled != nullptr);
            CHECK (static_cast<double> (resampled->size()) / other == Approx (seconds).margin (0.001));

            if (other > 40000.0)
                CHECK (levelOf (*resampled) == Approx (levelOf (*sound)).epsilon (0.03));
        }
    }

    for (const auto* id : { "", "cowbell", "Drums", "drums.flac", "../drums", "stpauls-ortf" })
    {
        INFO (id);
        CHECK_FALSE (drySounds::exists (id));
        CHECK (drySounds::at (id, 48000.0) == nullptr);
    }
}

TEST_CASE ("In the space that plays already a sound starts at once, is heard once, and ends", "[soundcheck]")
{
    Studio s;
    s.pass (4);
    CHECK (s.check.state() == State::off);
    CHECK (s.asked == 0);

    s.play ("snare");
    CHECK (s.check.state() == State::waiting);
    CHECK_FALSE (s.check.playsAgain());
    s.pass();
    CHECK (s.check.state() == State::playing);

    s.pass (40); // 2 s
    CHECK (s.check.state() == State::off);

    const auto sound = drySounds::at ("snare", Studio::rate);
    const auto start = 5u * 2400u; // the audio after the timer that started it
    REQUIRE (s.heard.size() > start + sound->size());
    CHECK (std::equal (sound->begin(), sound->end(), s.heard.begin() + start));
    CHECK (s.firstHeard (start + sound->size()) == s.heard.size());
}

TEST_CASE ("A sound waits for its space to be read, built and faded in", "[soundcheck]")
{
    Studio s;
    s.reverb.room = Room::loading;
    s.play ("snare");
    s.pass (400); // 20 s: a large space on a slow computer
    CHECK (s.check.state() == State::waiting);

    s.reverb.room = Room::building;
    s.play ("snare");
    s.pass (20);
    CHECK (s.check.state() == State::waiting);
    CHECK (s.silent());

    s.reverb.room = Room::ready;
    const auto built = s.heard.size();
    s.pass();
    CHECK (s.check.state() == State::waiting);
    s.pass (3);
    CHECK (s.check.state() == State::playing);
    s.pass (4);
    CHECK (s.firstHeard() >= built + static_cast<size_t> (SoundCheck::fadeInSeconds * Studio::rate));
    CHECK (s.firstHeard() < built + 9600); // and isn't kept waiting: 0.2 s

    // A space that changes again before it has faded in is waited for again.
    s.reverb.room = Room::building;
    s.play ("drums");
    s.pass (2);
    s.reverb.room = Room::ready;
    s.pass();
    s.reverb.room = Room::building;
    s.pass (3);
    CHECK (s.check.state() == State::waiting);
}

TEST_CASE ("A space that never stops changing is played through all the same", "[soundcheck]")
{
    Studio s;
    s.reverb.room = Room::building;
    s.play ("guitar");
    s.pass (static_cast<int> (SoundCheck::longestWait / 50.0) - 1);
    CHECK (s.check.state() == State::waiting);
    s.pass (2);
    CHECK (s.check.state() == State::playing);
}

TEST_CASE ("A host that runs no audio while it is stopped is told of, and the sound given up", "[soundcheck]")
{
    for (const auto room : { Room::ready, Room::building, Room::loading })
    {
        INFO (static_cast<int> (room));
        Studio waits;
        waits.reverb.room = room;
        waits.hostRuns = false;
        waits.play ("drums", true);
        waits.pass (static_cast<int> (SoundCheck::hostStoppedAfter / 50.0) - 1);
        CHECK (waits.check.state() == (room == Room::ready ? State::playing : State::waiting));
        waits.pass (2);
        CHECK (waits.check.state() == State::hostStopped);
    }

    Studio s;
    s.hostRuns = false;
    s.play ("drums", true);
    s.pass (20);
    CHECK (s.check.state() == State::hostStopped);

    // Playing later, it isn't surprised by the sound asked for then.
    s.hostRuns = true;
    s.pass (40);
    CHECK (s.check.state() == State::hostStopped);
    CHECK (s.silent());

    // Asked for again, it plays; and a host that stops running audio meanwhile says so too.
    s.play ("drums", true);
    s.pass (3);
    CHECK (s.check.state() == State::playing);
    s.hostRuns = false;
    s.pass (20);
    CHECK (s.check.state() == State::hostStopped);

    s.check.stop();
    CHECK (s.check.state() == State::off);
}

TEST_CASE ("The host starting to play ends the sound, and one that plays already lets it be heard", "[soundcheck]")
{
    Studio s;
    s.play ("drums", true);
    s.pass (10);
    CHECK (s.check.state() == State::playing);

    s.transport = true;
    s.pass();
    CHECK (s.check.state() == State::off);
    const auto then = s.heard.size() + static_cast<size_t> (TestSound::fadeSeconds * Studio::rate);
    s.pass (20);
    CHECK (s.firstHeard (then) == s.heard.size());

    s.play ("drums", true);
    s.pass (3);
    CHECK (s.check.state() == State::playing);

    // Stopping the host doesn't stop the sound: that is what it is for.
    s.transport = false;
    s.pass (3);
    CHECK (s.check.state() == State::playing);

    // It ends one that still waits for its space as well.
    s.reverb.room = Room::loading;
    s.play ("drums", true);
    s.pass();
    s.transport = true;
    s.pass();
    CHECK (s.check.state() == State::off);
}

TEST_CASE ("Again and again, a sound leaves the space time to die away, but never long", "[soundcheck]")
{
    struct Pause { double tail, pause; };

    for (const auto [tail, pause] : { Pause { 0.2, 1.0 }, Pause { 2.5, 2.5 }, Pause { 9.0, 4.0 }, Pause { std::numeric_limits<double>::infinity(), 4.0 } })
    {
        INFO (tail);
        Studio s;
        s.reverb.tailSeconds = tail;
        s.play ("snare", true);
        CHECK (s.check.playsAgain());
        s.pass (120); // 6 s

        const auto sound = drySounds::at ("snare", Studio::rate);
        const auto first = s.firstHeard();
        const auto second = first + sound->size() + static_cast<size_t> (pause * Studio::rate);
        const auto offset = static_cast<size_t> (std::find_if (sound->begin(), sound->end(), [] (float x) { return x != 0.0f; }) - sound->begin());
        REQUIRE (second < s.heard.size());
        CHECK (s.firstHeard (first - offset + sound->size()) == second);
        CHECK (s.check.state() == State::playing);

        s.check.stop();
        CHECK (s.check.state() == State::off);
        const auto end = s.heard.size() + static_cast<size_t> (TestSound::fadeSeconds * Studio::rate);
        s.pass (100);
        CHECK (s.firstHeard (end) == s.heard.size());
    }
}

TEST_CASE ("Another sound takes over at once, and one there isn't is silence", "[soundcheck]")
{
    Studio s;
    s.play ("orchestra", true);
    s.pass (10);

    s.reverb.room = Room::building;
    s.play ("snare");
    CHECK (s.check.state() == State::waiting);
    CHECK_FALSE (s.check.playsAgain());
    const auto gone = s.heard.size() + static_cast<size_t> (TestSound::fadeSeconds * Studio::rate);
    s.pass (10);
    CHECK (s.firstHeard (gone) == s.heard.size());
    s.reverb.room = Room::ready;
    s.pass (4);
    CHECK (s.check.state() == State::playing);

    s.play ("cowbell", true);
    CHECK (s.check.state() == State::off);
    s.pass (2);
    CHECK (s.check.state() == State::off);
}

TEST_CASE ("New audio settings end a sound heard once, start one that goes on afresh, and are waited for", "[soundcheck]")
{
    for (const auto again : { false, true })
    {
        INFO (again);
        Studio s;
        s.play ("guitar", again);
        s.pass (4);
        REQUIRE (s.check.state() == State::playing);

        s.check.prepare (96000.0);
        const auto then = s.heard.size();
        s.pass();
        CHECK (s.check.state() == (again ? State::waiting : State::off));
        CHECK (s.check.playsAgain() == again);
        CHECK (s.firstHeard (then) == s.heard.size());

        // It is heard from its start, at the rate that runs now.
        s.pass (20);
        CHECK (s.check.state() == (again ? State::playing : State::off));

        if (again)
        {
            const auto sound = drySounds::at ("guitar", 96000.0);
            const auto offset = static_cast<size_t> (std::find_if (sound->begin(), sound->end(), [] (float x) { return x != 0.0f; }) - sound->begin());
            const auto start = s.firstHeard (then) - offset;
            REQUIRE (s.heard.size() > start + 24000);
            CHECK (std::equal (sound->begin(), sound->begin() + 24000, s.heard.begin() + static_cast<std::ptrdiff_t> (start)));
        }

        // Stopped, it stays so whatever the settings do.
        s.check.stop();
        s.check.prepare (48000.0);
        const auto stopped = s.heard.size();
        s.pass (20);
        CHECK (s.check.state() == State::off);
        CHECK (s.firstHeard (stopped) == s.heard.size());
    }

    // A host that starts to play as it sets the audio up again ends it, and one that runs no
    // audio afterwards is told of.
    for (const auto plays : { true, false })
    {
        INFO (plays);
        Studio s;
        s.play ("drums", true);
        s.pass (4);
        s.check.prepare (Studio::rate);
        s.transport = plays;
        s.hostRuns = plays;
        s.pass (plays ? 20 : 100);
        CHECK (s.check.state() == (plays ? State::off : State::hostStopped));
    }

    // An output that takes its time to start is waited for, whether a sound went on as it was
    // chosen or is asked for right after.
    for (const auto went : { true, false })
    {
        INFO (went);
        Studio s;

        if (went)
            s.play ("drums", true);

        s.pass (4);
        s.hostRuns = false;
        s.check.prepare (44100.0);
        s.now += 1500.0; // it opens on the message thread, so no timer runs
        s.pass();

        if (! went)
            s.play ("drums", true);

        s.pass (static_cast<int> (SoundCheck::audioStartsWithin / 50.0) - 1);
        CHECK (s.check.state() == State::playing);
        CHECK (s.silent() != went);

        const auto then = s.heard.size();
        s.hostRuns = true;
        s.pass (4);
        CHECK (s.check.state() == State::playing);
        CHECK (s.firstHeard (then) < s.heard.size());

        // One that never does is told of.
        s.check.prepare (48000.0);
        s.hostRuns = false;
        s.pass (static_cast<int> (SoundCheck::audioStartsWithin / 50.0) + 1);
        CHECK (s.check.state() == State::hostStopped);
    }

    // Asked for before the host has prepared the plugin at all.
    SoundCheck unprepared;
    unprepared.play ("guitar", false, 0.0);
    unprepared.process (nullptr, 0, 480, false);
    unprepared.poll (50.0, [] { return SoundCheck::Reverb { Room::ready, 1.0 }; });
    CHECK (unprepared.state() == State::waiting);
    unprepared.prepare (44100.0);
    unprepared.process (nullptr, 0, 480, false);
    unprepared.poll (100.0, [] { return SoundCheck::Reverb { Room::ready, 1.0 }; });
    CHECK (unprepared.state() == State::playing);
}

//==============================================================================
namespace
{
    /** A plugin on a track with nothing on it, as its host runs it while stopped. */
    struct Track
    {
        static constexpr double rate = 48000.0;
        static constexpr int block = 480; // 10 ms

        explicit Track (const juce::AudioChannelSet& in = juce::AudioChannelSet::stereo(),
                        const juce::AudioChannelSet& out = juce::AudioChannelSet::stereo())
        {
            testing::onMessageThread ([&]
            {
                auto layout = plugin->getBusesLayout();
                layout.inputBuses.getReference (0) = in;
                layout.outputBuses.getReference (0) = out;
                REQUIRE (plugin->setBusesLayout (layout));
                plugin->prepareToPlay (rate, block);
            });

            settle();
        }

        /** What the processor's timer does. Timer is a private base, which only a C-style
            cast may reach. */
        void tick() { testing::onMessageThread ([this] { ((juce::Timer&) *plugin).timerCallback(); }); }

        /** The room asked for is built, and has faded in. */
        void settle()
        {
            tick();
            REQUIRE (testing::builderIdle (*plugin));
            run (4);
        }

        void listen (const char* sound, bool again = false) { testing::onMessageThread ([&] { plugin->playTestSound (sound, again); }); }
        State state() const { return plugin->getSoundCheck().state(); }

        /** Plays this many of the timer's ticks, 50 ms each, on a silent track; the loudest
            sample that comes out. */
        float run (int ticks = 1)
        {
            juce::AudioBuffer<float> buffer (std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
            juce::MidiBuffer midi;
            auto loudest = 0.0f;

            for (int t = 0; t < ticks; ++t)
            {
                for (int b = 0; b < 5; ++b)
                {
                    buffer.clear();
                    plugin->processBlock (buffer, midi);
                    loudest = std::max (loudest, buffer.getMagnitude (0, block));
                }

                tick();
            }

            return loudest;
        }

        testing::Plugin plugin;
    };
}

TEST_CASE ("A silent track plays the space when its window asks, and keeps nothing of it", "[soundcheck][plugin]")
{
    Track track;
    CHECK (track.run (4) == 0.0f);
    juce::MemoryBlock before, during;
    track.plugin->getStateInformation (before);
    track.plugin->takePeaks();

    track.listen ("snare", true);
    CHECK (track.state() == State::waiting);
    track.run();
    REQUIRE (track.state() == State::playing);
    CHECK (track.run (4) > 0.01f);

    // It comes in with the track, so the input meters show it, the same on both sides.
    const auto peaks = track.plugin->takePeaks();
    CHECK (peaks.inL > 0.1f);
    CHECK (peaks.inR == peaks.inL);

    track.plugin->getStateInformation (during);
    CHECK (during == before);

    // Stopped, the space dies away and the track is silent again.
    testing::onMessageThread ([&] { track.plugin->stopTestSound(); });
    CHECK (track.state() == State::off);
    track.run (2);
    track.plugin->takePeaks();
    track.run (4);
    CHECK (track.plugin->takePeaks().inL == 0.0f);
}

TEST_CASE ("A bounce has nothing of the sound a window plays", "[soundcheck][plugin]")
{
    Track track;
    const auto offline = [&track] (bool on) { testing::onMessageThread ([&] { track.plugin->setNonRealtime (on); }); };

    // Asked for in a bounce, and one that was asked for before it.
    offline (true);
    track.listen ("drums", true);
    CHECK (track.run (20) == 0.0f);
    CHECK (track.state() == State::off);

    offline (false);
    track.listen ("drums", true);
    track.run (4);
    REQUIRE (track.state() == State::playing);
    track.plugin->takePeaks();
    offline (true);
    track.run (4);
    CHECK (track.plugin->takePeaks().inL == 0.0f);
    CHECK (track.state() == State::off);

    // And nothing of it is left over for when the track plays again.
    offline (false);
    track.run (4);
    CHECK (track.plugin->takePeaks().inL == 0.0f);
}

TEST_CASE ("A capture has the outputs to itself", "[soundcheck][plugin]")
{
    Track track;
    track.listen ("drums", true);
    track.run (4);
    REQUIRE (track.state() == State::playing);

    testing::onMessageThread ([&] { track.plugin->startCapture (juce::JSON::parse (R"({"method": "clap", "listenSeconds": 3})")); });
    REQUIRE (track.plugin->captureStatus()["stage"] == "playing");
    CHECK (track.state() == State::off);
    CHECK (track.run (2) == 0.0f);

    track.listen ("drums", true);
    CHECK (track.state() == State::off);
    CHECK (track.run (4) == 0.0f);

    testing::onMessageThread ([&] { track.plugin->cancelCapture(); });
    track.run (2);
    CHECK (track.plugin->captureStatus()["stage"] == "idle");
    track.plugin->takePeaks();
    track.run (4);
    CHECK (track.plugin->takePeaks().inL == 0.0f); // nor does the end of the one it stopped come after it

    track.listen ("drums", true);
    track.run (2);
    CHECK (track.state() == State::playing);
}

TEST_CASE ("A space chosen and listened to at once is the one that is heard", "[soundcheck][plugin]")
{
    Track track;
    const auto before = track.plugin->responseVersion();

    testing::onMessageThread ([&] { track.plugin->getUiState().setProperty (UiIDs::spaceId, "modelled-chapel", nullptr); });
    track.listen ("snare");
    track.plugin->takePeaks();

    // Nothing is heard until that room is built and has faded in, however long it takes.
    const auto giveUp = juce::Time::getMillisecondCounterHiRes() + static_cast<double> (testing::buildTimeout.count());

    while (track.state() == State::waiting)
    {
        REQUIRE (juce::Time::getMillisecondCounterHiRes() < giveUp);
        track.run();

        if (track.state() == State::waiting)
            CHECK (track.plugin->takePeaks().inL == 0.0f);

        track.plugin->waitForBuilder (5);
    }

    REQUIRE (track.state() == State::playing);
    CHECK (track.plugin->responseVersion() != before);
    CHECK (track.plugin->roomIsCurrent());
    CHECK (track.run (4) > 0.01f);
}

TEST_CASE ("A sound that goes on is heard again when the audio has been set up anew", "[soundcheck][plugin]")
{
    Track track;
    track.listen ("snare", true);
    CHECK (track.run (6) > 0.005f);
    REQUIRE (track.state() == State::playing);

    // Another output, say, at a rate of its own.
    testing::onMessageThread ([&]
    {
        track.plugin->releaseResources();
        track.plugin->prepareToPlay (44100.0, Track::block);
        track.plugin->takePeaks(); // of what was heard until now
    });

    track.settle();
    track.run (6);
    CHECK (track.state() == State::playing);
    CHECK (track.plugin->takePeaks().inL > 0.1f);
}

TEST_CASE ("The sound comes in at both sides, and straight ahead on a surround or Ambisonic track", "[soundcheck][plugin]")
{
    using Set = juce::AudioChannelSet;
    struct Layout { Set in, out; bool both; };

    for (const auto& [in, out, both] : { Layout { Set::mono(), Set::stereo(), true }, Layout { Set::stereo(), Set::create5point1(), true },
                                         Layout { Set::create5point1(), Set::create5point1(), true }, Layout { Set::ambisonic (1), Set::ambisonic (1), false } })
    {
        INFO (in.getDescription() << " to " << out.getDescription());
        Track track (in, out);
        track.plugin->takePeaks();
        track.listen ("snare", true);
        CHECK (track.run (6) > 0.005f);
        REQUIRE (track.state() == State::playing);

        const auto peaks = track.plugin->takePeaks();
        CHECK (peaks.inL > 0.1f);
        CHECK (peaks.inR == (both ? peaks.inL : 0.0f));
    }
}
