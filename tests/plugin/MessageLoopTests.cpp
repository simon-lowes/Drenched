#include "MessageLoop.h"
#include "PluginTestHelpers.h"

#include <DroppedFile.h>
#include <Library.h>
#include <Presets.h>
#include <RecordingCache.h>
#include <Settings.h>

#include <drenched/ImpulseResponseSynth.h>
#include <drenched/PartitionedConvolver.h>

#include "TestHelpers.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <set>

#if JUCE_LINUX
 #include <fcntl.h>
 #include <sys/stat.h>
 #include <unistd.h>
#endif

using namespace drenched;

/*  What the plugin finishes on the message thread: a library space read in the background
    once it is chosen in the browser, a room matched, the decay displays' analysis, a
    capture saved and a dropped file kept, each handed back with MessageManager::callAsync.
    These tests run the message loop (see MessageLoop.h) and the plugin's timer with it, as
    a host does, so those completions run as they do there. */

namespace
{
    void chooseSpace (DrenchedProcessor& p, const juce::String& id)
    {
        p.getUiState().setProperty (UiIDs::spaceId, id, nullptr);
    }

    juce::String nameOf (const LibrarySpace& space)
    {
        return space.info["name"].toString();
    }

    /** The name of the recording the playing room was built from, or "" for none. */
    juce::String playingName (const DrenchedProcessor& p)
    {
        const auto recording = p.playingRecording();
        return recording != nullptr ? juce::String (recording->name) : juce::String();
    }

    /** Lets the plugin's timer see the interface state as it is now, without dispatching
        anything else: like a person clicking faster than recordings load, whose loads
        are still waiting for the message thread when the next click comes. Timer is a
        private base, which only a C-style cast may reach. */
    void letTimerTick (DrenchedProcessor& p)
    {
        ((juce::Timer&) p).timerCallback();
    }

    /** Runs the message loop until the plugin has finished what it was doing: nothing left
        to do in the background, and nothing that work handed back still waiting for the
        message thread. */
    void settle (DrenchedProcessor& p)
    {
        REQUIRE (testing::pumpUntil ([&p] { return ! p.hasBackgroundWork() && ! testing::dispatchWaiting(); },
                                     static_cast<int> (testing::buildTimeout.count())));
    }

    juce::File scratch (const juce::String& name)
    {
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
        dir.deleteRecursively();
        dir.createDirectory();
        return dir;
    }

    /** Bursts of noise with pauses, played in a modelled space: a recording to match. */
    juce::File recordingIn (int space, const juce::File& file)
    {
        constexpr double rate = 44100.0;
        ImpulseResponseRequest r;
        r.sampleRate = rate;
        r.space = space;
        r.decaySeconds = bundledSpaces[static_cast<size_t> (space)].decaySeconds;
        const auto room = synthesiseImpulseResponse (r);

        const auto total = static_cast<size_t> (12.0 * rate);
        auto dry = testing::noise (total + room.length(), 3u);

        for (size_t n = 0; n < dry.size(); ++n)
            if (n >= total || (n % static_cast<size_t> (rate)) > static_cast<size_t> (0.3 * rate))
                dry[n] = 0.0f;

        juce::AudioBuffer<float> buffer (2, static_cast<int> (dry.size()));

        for (int ch = 0; ch < 2; ++ch)
        {
            PartitionedConvolver convolver ({ std::span<const float> (room.paths[ch == 0 ? ImpulseResponseSet::leftToLeft : ImpulseResponseSet::leftToRight]) });
            float* out[] { buffer.getWritePointer (ch) };
            convolver.process (dry.data(), out, dry.size());
        }

        buffer.applyGain (0.25f);
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (file.createOutputStream().release(), rate, 2, 24, {}, 0));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        return file;
    }

    /** Half a second of decaying noise as a 24-bit stereo WAV file, in memory. */
    juce::MemoryBlock impulseResponseFile()
    {
        constexpr double rate = 48000.0;
        juce::MemoryBlock block;
        juce::WavAudioFormat wav;

        {
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::MemoryOutputStream (block, false), rate, 2, 24, {}, 0));
            REQUIRE (writer != nullptr);

            juce::AudioBuffer<float> buffer (2, static_cast<int> (rate / 2));
            juce::Random random (11);

            for (int ch = 0; ch < 2; ++ch)
                for (int n = 0; n < buffer.getNumSamples(); ++n)
                    buffer.setSample (ch, n, (random.nextFloat() * 2.0f - 1.0f) * std::exp (-9.0f * static_cast<float> (n) / static_cast<float> (rate)));

            writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
        }

        return block;
    }

    float decayOf (DrenchedProcessor& p, size_t band)
    {
        return p.getState().getRawParameterValue (ParamIDs::decay[band])->load();
    }

    /** On Linux, HOME is an empty folder while this lives, so what the plugin saves in the
        person's folders goes there. Elsewhere it changes nothing. */
    struct ScopedHome
    {
        ScopedHome()
        {
           #if JUCE_LINUX || JUCE_BSD
            if (const auto* old = std::getenv ("HOME"))
                previous = juce::String (old);

            setenv ("HOME", folder.getFullPathName().toRawUTF8(), 1);
           #endif
        }

        ~ScopedHome()
        {
           #if JUCE_LINUX || JUCE_BSD
            if (previous.has_value())
                setenv ("HOME", previous->toRawUTF8(), 1);
            else
                unsetenv ("HOME");
           #endif

            folder.deleteRecursively();
        }

        const juce::File folder = scratch ("drenched-test-home-" + juce::Uuid().toString()); // several tests that have one may run at once
        std::optional<juce::String> previous;
    };
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

#if JUCE_LINUX || JUCE_BSD
TEST_CASE ("The instance a host makes opens with the preset chosen, and as Drenched comes without one", "[plugin][messageloop][start]")
{
    ScopedHome home;
    REQUIRE (settings::presetsFolder().isAChildOf (home.folder));

    const auto spaceOfNew = []
    {
        return testing::onMessageThread ([]
        {
            const std::unique_ptr<juce::AudioProcessor> made (createPluginFilter());
            return dynamic_cast<DrenchedProcessor&> (*made).chosenSpaceId();
        });
    };

    const auto usual = spaceOfNew();
    juce::ValueTree plate (SceneIDs::scene);
    plate.setProperty (SceneIDs::spaceId, "modelled-plate", nullptr);
    REQUIRE (presets::saveNew (settings::presetsFolder(), "Mine", plate).existsAsFile());
    CHECK (spaceOfNew() == usual);

    settings::saveStartingPreset ({ "Mine", false });
    CHECK (spaceOfNew() == "modelled-plate");
    CHECK (testing::Plugin()->chosenSpaceId() == usual); // the twin that saves the reverb as a file

    REQUIRE (settings::presetsFolder().deleteRecursively());
    CHECK (spaceOfNew() == usual);

    settings::saveStartingPreset ({ "Vocal plate", true });
    CHECK (spaceOfNew() == "algorithm-plate");
    settings::saveStartingPreset ({});
    CHECK (spaceOfNew() == usual);
}
#endif

TEST_CASE ("A library space chosen in the browser is read in the background, then plays", "[plugin][messageloop][library]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto& spaces = library::spaces();
    REQUIRE (spaces.size() >= 2);
    RecordingCache::shared().clear(); // or an earlier test's read would play at once

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 512);
    settle (p);
    REQUIRE (playingName (p) == nameOf (spaces.front()));

    const auto& chosen = spaces.back();

    SECTION ("playing") {}

    // Offline the timer builds nothing, so the room changes only if the load asks for it.
    SECTION ("bouncing, the load asks for the room to be built itself")
    {
        p.setNonRealtime (true);
    }

    const auto before = p.responseVersion();
    chooseSpace (p, chosen.id);

    // Nothing is read on the message thread: until the recording is ready the room stays.
    CHECK (p.responseVersion() == before);
    CHECK (playingName (p) == nameOf (spaces.front()));

    REQUIRE (testing::pumpUntil ([&] { return p.responseVersion() != before; }));
    CHECK (playingName (p) == nameOf (chosen));
    CHECK (p.chosenSpaceId() == chosen.id);

    p.releaseResources();
}

TEST_CASE ("A new plugin prepared at once reads its first space once and builds its room once", "[plugin][messageloop][library]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    RecordingCache::shared().clear();

    for (int run = 0; run < 3; ++run)
    {
        INFO ("run " << run);
        RecordingCache::shared().clear();

        // Opening starts reading the first space in the background; a host then prepares
        // the plugin at once, which reads it there and then so playback starts with it.
        // The background read lands later, and must not put a second copy in its place
        // and build the same room again.
        testing::Plugin plugin;
        auto& p = *plugin;
        p.prepareToPlay (48000.0, 512);

        const auto version = p.responseVersion();
        const auto recording = p.playingRecording();
        REQUIRE (recording != nullptr);

        settle (p); // the background read has landed
        CHECK (p.responseVersion() == version);
        CHECK (p.playingRecording() == recording);
        p.releaseResources();
    }
}

TEST_CASE ("Clicking through library spaces faster than they load plays only the last one", "[plugin][messageloop][library]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto& spaces = library::spaces();
    REQUIRE (spaces.size() >= 21);
    RecordingCache::shared().clear();

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 512);
    settle (p);
    REQUIRE (playingName (p) == nameOf (spaces.front()));

    // Twenty clicks, each seen by the timer, none of whose loads has landed yet.
    const auto before = p.responseVersion();

    for (size_t i = 1; i <= 20; ++i)
    {
        chooseSpace (p, spaces[i].id);
        letTimerTick (p);
    }

    // Seeing the last click again does nothing.
    for (int i = 0; i < 3; ++i)
        letTimerTick (p);

    const auto& last = spaces[20];
    std::set<juce::String> played;

    const auto lastPlays = testing::pumpUntil ([&]
    {
        played.insert (playingName (p));
        return playingName (p) == nameOf (last);
    }, 20000);

    REQUIRE (lastPlays);

    // Anything still on its way lands now, and changes nothing.
    settle (p);
    played.insert (playingName (p));

    CHECK (playingName (p) == nameOf (last));
    CHECK (p.chosenSpaceId() == last.id);
    CHECK (played == std::set<juce::String> { nameOf (spaces.front()), nameOf (last) });
    CHECK (p.responseVersion() - before >= 1);
    CHECK (p.responseVersion() - before <= 2); // the skipped ones weren't built

    p.releaseResources();
}

TEST_CASE ("Clicking away from the playing space and straight back keeps it playing", "[plugin][messageloop][library]")
{
    // The second space's load is still on its way when the first is chosen again. It used
    // to stay wanted: the room held, as if waiting for it, and then it played, while the
    // browser showed the first space.
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto& spaces = library::spaces();
    REQUIRE (spaces.size() >= 2);
    RecordingCache::shared().clear();

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 512);
    settle (p);
    REQUIRE (playingName (p) == nameOf (spaces.front()));

    chooseSpace (p, spaces[1].id);
    letTimerTick (p);
    chooseSpace (p, spaces.front().id);
    letTimerTick (p);

    REQUIRE (testing::builderIdle (p));
    CHECK (p.roomIsCurrent());

    // The second space's load lands now, and changes nothing.
    settle (p);
    CHECK (playingName (p) == nameOf (spaces.front()));
    CHECK (p.chosenSpaceId() == spaces.front().id);
    CHECK (p.roomIsCurrent());

    p.releaseResources();
}

TEST_CASE ("A plugin closed while a library space loads is left alone by the load", "[plugin][messageloop][library]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto& spaces = library::spaces();
    REQUIRE (spaces.size() >= 2);
    RecordingCache::shared().clear();

    // The longest recording, so its read is still going when the plugin closes.
    const auto& longest = *std::max_element (spaces.begin() + 1, spaces.end(),
                                             [] (const auto& a, const auto& b) { return a.size < b.size; });
    const auto key = RecordingCache::keyOf (longest.id);

    auto plugin = std::make_unique<testing::Plugin>();
    auto& p = **plugin;
    p.prepareToPlay (48000.0, 512);
    settle (p);

    // Recalling a scene starts the read at once, where the browser's choice waits for the
    // timer, so the read is sure to have started.
    chooseSpace (p, longest.id);
    REQUIRE (p.storeScene (0, "Long") == 1);
    chooseSpace (p, spaces.front().id);
    p.recallScene (1);
    REQUIRE (p.chosenSpaceId() == longest.id);

    SECTION ("closed while the recording is read") {}

    SECTION ("closed with the read recording waiting for the message thread")
    {
        // It is kept for later before it is handed over; the plugin's destructor then
        // waits for the hand-over to be posted.
        for (int i = 0; i < 1000 && RecordingCache::shared().find (key) == nullptr; ++i)
            juce::Thread::sleep (5);

        REQUIRE (RecordingCache::shared().find (key) != nullptr);
    }

    // Closing waits for the read, so the hand-over is waiting for the message thread now.
    plugin.reset();
    testing::dispatchWaiting(); // it runs, finds the plugin gone and does nothing

    // A plugin opened afterwards plays as usual.
    testing::Plugin next;
    next->prepareToPlay (48000.0, 512);
    CHECK (next->responseVersion() > 0);
    next->releaseResources();
}

TEST_CASE ("Match a room answers on the message thread with what the recording says", "[plugin][messageloop][match]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto dir = scratch ("drenched-match-async");
    const auto file = recordingIn (2, dir.getChildFile ("chapel recording.wav"));

    auto plugin = std::make_unique<testing::Plugin>();
    juce::var answer;
    int answers = 0;
    bool onMessageThread = false;

    const auto match = [&] (const juce::File& f)
    {
        (*plugin)->matchRoomAsync (f, [&] (const juce::var& result)
        {
            answer = result;
            ++answers;
            onMessageThread = juce::MessageManager::existsAndIsCurrentThread();
        });
    };

    SECTION ("a recording")
    {
        match (file);
        CHECK (answers == 0); // listened to in the background

        REQUIRE (testing::pumpUntil ([&] { return answers > 0; }, 60000));
        settle (**plugin); // and nothing else comes
        CHECK (answers == 1);
        CHECK (onMessageThread);

        REQUIRE (answer["error"].isVoid());
        CHECK (answer["file"].toString() == file.getFileName());
        CHECK (answer["bands"].size() == 8);
        CHECK (answer["spaceId"].toString().isNotEmpty());
        CHECK (answer["spaceName"].toString().isNotEmpty());
        CHECK (static_cast<double> (answer["seconds"]) > 10.0);

        // Exactly what matching at once finds.
        CHECK (juce::JSON::toString (answer) == juce::JSON::toString (DrenchedProcessor::matchRecording (file)));
    }

    SECTION ("a file that isn't there")
    {
        match (dir.getChildFile ("gone.wav"));
        REQUIRE (testing::pumpUntil ([&] { return answers > 0; }));
        CHECK (answer["error"].toString().isNotEmpty());
        CHECK (answer["bands"].isVoid());
    }

    SECTION ("the plugin closed before the answer")
    {
        // Once the read the plugin starts on opening is done, so the listening starts at
        // once rather than waiting behind it (a job not started is simply dropped).
        settle (**plugin);
        match (file);
        juce::Thread::sleep (100);
        plugin.reset(); // waits for the listening to finish
        testing::dispatchWaiting(); // what the finished work handed back runs, and does nothing
        CHECK (answers == 0);
    }

    plugin.reset();
    dir.deleteRecursively();
}

TEST_CASE ("The decay displays get the playing room's analysis on the message thread", "[plugin][messageloop][displays]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto& spaces = library::spaces();
    REQUIRE (spaces.size() >= 2);

    auto plugin = std::make_unique<testing::Plugin>();
    auto& p = **plugin;
    std::vector<juce::var> answers;

    const auto analyse = [&]
    {
        p.analyseResponseAsync ([&] (const juce::var& result) { answers.push_back (result); });
    };

    const auto analysed = [&]
    {
        const auto count = answers.size();
        analyse();
        CHECK (answers.size() == count); // in the background
        REQUIRE (testing::pumpUntil ([&] { return answers.size() > count; }));
        return answers.back();
    };

    SECTION ("nothing built yet: nothing to show")
    {
        CHECK (analysed().isVoid());
    }

    SECTION ("the room playing, and the next one")
    {
        p.prepareToPlay (48000.0, 512);
        settle (p);

        const auto first = analysed();
        REQUIRE (first.isObject());
        CHECK (first["bands"].size() == static_cast<int> (analysisBands.size()));
        CHECK (first["waterfall"].size() == static_cast<int> (ResponseAnalysis::numSlices));
        CHECK (first["decay"].size() == 200);
        CHECK (first["rt60"].size() == 8);
        CHECK (static_cast<double> (first["seconds"]) > 0.0);

        CHECK (juce::JSON::toString (analysed()) == juce::JSON::toString (first));

        const auto before = p.responseVersion();
        chooseSpace (p, spaces.back().id);
        REQUIRE (testing::pumpUntil ([&] { return p.responseVersion() != before; }));
        CHECK (juce::JSON::toString (analysed()) != juce::JSON::toString (first));

        p.releaseResources();
    }

    SECTION ("the plugin closed before the answer")
    {
        p.prepareToPlay (48000.0, 512);
        analyse();
        juce::Thread::sleep (100); // started, so the plugin waits for it as it closes
        plugin.reset();
        testing::dispatchWaiting(); // what the finished work handed back runs, and does nothing
        CHECK (answers.empty());
    }
}

TEST_CASE ("A dropped impulse response is kept, read in the background, then plays", "[plugin][messageloop][drop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto dir = scratch ("drenched-drop-async");
    const auto folder = dir.getChildFile ("Imported");
    const auto data = impulseResponseFile();

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 512);
    settle (p);

    auto ui = p.getUiState();
    const auto events = static_cast<int> (ui.getProperty (UiIDs::irEvent, 0));
    const auto spaceBefore = p.chosenSpaceId();
    const auto decayBefore = decayOf (p, 4);
    const auto answered = [&] { return static_cast<int> (ui.getProperty (UiIDs::irEvent, 0)) != events; };

    struct Told { juce::String error; bool plays; };
    std::optional<Told> told;
    const auto tell = [&told] (const juce::String& error, bool plays) { told = Told { error, plays }; };

    // A session or preset that names a file that isn't here.
    const juce::String gone ("/nowhere/garage.wav");
    const auto playMissing = [&]
    {
        ui.setProperty (UiIDs::irPath, gone, nullptr);
        chooseSpace (p, "user");
    };

    // As the editor hands it over: the pieces the page sends, then the whole file.
    const auto drop = [&] (const juce::MemoryBlock& bytes, std::optional<juce::String> inPlaceOf)
    {
        DroppedFile dropped;
        REQUIRE (dropped.start (1, "garage.wav", static_cast<juce::int64> (bytes.getSize()), inPlaceOf.has_value()));

        for (size_t at = 0; at < bytes.getSize(); at += 30000)
        {
            const juce::MemoryBlock piece (static_cast<const char*> (bytes.getData()) + at, std::min<size_t> (30000, bytes.getSize() - at));
            REQUIRE (dropped.add (1, juce::Base64::toBase64 (piece.getData(), piece.getSize())));
        }

        REQUIRE (dropped.complete (1));
        // Read before take(), which empties it: arguments are evaluated in no set order
        // (Clang read it after take(), GCC before). As the editor does.
        const auto name = dropped.fileName();
        CHECK (dropped.keepsSettings() == inPlaceOf.has_value());
        p.importImpulseResponseAsync (name, dropped.take(), inPlaceOf, folder, tell);
        CHECK_FALSE (answered()); // kept and read in the background
    };

    SECTION ("a file to play")
    {
        const auto keepSettings = GENERATE (false, true);
        INFO ("keeping the settings: " << (keepSettings ? "yes" : "no"));

        if (keepSettings)
            playMissing();

        drop (data, keepSettings ? std::optional (gone) : std::nullopt);
        REQUIRE (testing::pumpUntil (answered));
        REQUIRE (told.has_value());
        CHECK (told->error.isEmpty());
        CHECK (told->plays);

        const auto kept = folder.getChildFile ("garage.wav");
        REQUIRE (kept.existsAsFile());
        juce::MemoryBlock read;
        REQUIRE (kept.loadFileAsData (read));
        CHECK (read == data);

        CHECK_FALSE (ui.hasProperty (UiIDs::irError));
        CHECK (ui.getProperty (UiIDs::irPath).toString() == kept.getFullPathName());
        CHECK (ui.getProperty (UiIDs::irName).toString() == "garage");
        CHECK (p.chosenSpaceId() == "user");
        CHECK (p.impulseResponseInfo()["name"].toString() == "garage");

        REQUIRE (testing::pumpUntil ([&] { return playingName (p) == "garage"; }));

        // The graph opens on the file's own decay, unless the settings are kept.
        const auto measured = p.playingRecording()->room.decaySeconds[4];

        CHECK (std::abs (decayOf (p, 4) - (keepSettings ? decayBefore : measured)) < 0.05f);
    }

    SECTION ("a file in place of a missing one, when another space has been chosen while it was read")
    {
        playMissing();
        drop (data, gone);
        chooseSpace (p, "modelled-chapel");
        REQUIRE (testing::pumpUntil ([&] { return told.has_value(); }));

        CHECK (told->error.isEmpty());
        CHECK_FALSE (told->plays);
        CHECK_FALSE (answered());
        CHECK (p.chosenSpaceId() == "modelled-chapel");
        CHECK (ui.getProperty (UiIDs::irPath).toString() == gone);
        CHECK (folder.getChildFile ("garage.wav").existsAsFile()); // kept, and listed with the person's own
    }

    SECTION ("a file that can't be kept")
    {
        p.importImpulseResponseAsync ("garage.wav", {}, std::nullopt, folder, tell);
        CHECK_FALSE (answered());
        REQUIRE (testing::pumpUntil (answered));
        REQUIRE (told.has_value());
        CHECK (told->error.contains ("empty"));
        CHECK_FALSE (told->plays);

        CHECK (ui.getProperty (UiIDs::irError).toString().contains ("empty"));
        CHECK (p.chosenSpaceId() == spaceBefore);
        settle (p);
        CHECK (playingName (p) != "garage");
    }

    p.releaseResources();
    dir.deleteRecursively();
}

TEST_CASE ("A file chosen and listened to at once is the one that is heard", "[plugin][messageloop][soundcheck]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto dir = scratch ("drenched-own-heard");
    const auto good = dir.getChildFile ("Barn.wav"), bad = dir.getChildFile ("Broken.wav");
    const auto data = impulseResponseFile();
    REQUIRE (good.replaceWithData (data.getData(), data.getSize()));
    REQUIRE (bad.replaceWithText ("not a sound"));

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 480);
    settle (p);

    juce::AudioBuffer<float> buffer (std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), 480);
    juce::MidiBuffer midi;

    // A track with nothing on it, as a host runs it while stopped.
    const auto run = [&]
    {
        for (int b = 0; b < 5; ++b)
        {
            buffer.clear();
            p.processBlock (buffer, midi);
        }

        letTimerTick (p);
    };

    for (int i = 0; i < 10; ++i)
        run();

    using State = SoundCheck::State;
    const auto state = [&] { return p.getSoundCheck().state(); };

    SECTION ("it waits for the file, though another room is ready")
    {
        p.loadImpulseResponseAsync (good);
        p.playTestSound ("snare", false);

        for (int i = 0; i < 20; ++i) // a second, and nothing the message thread has yet to finish
            run();

        CHECK (state() == State::waiting);
        REQUIRE (testing::pumpUntil ([&] { run(); return state() != State::waiting; }));
        CHECK (state() == State::playing);
        CHECK (playingName (p) == "Barn");
        CHECK (p.impulseResponseRemark().isEmpty());

        // Half of a pair plays, and it is said what the other half is.
        const auto left = dir.getChildFile ("Nave L.wav");
        REQUIRE (good.copyFileTo (left));
        REQUIRE (good.copyFileTo (dir.getChildFile ("Nave R.wav")));
        p.loadImpulseResponseAsync (left);
        REQUIRE (testing::pumpUntil ([&] { run(); return playingName (p) == "Nave L"; }));
        CHECK (p.impulseResponseRemark() == "Nave R.wav belongs with it. Load them together to hear the whole recording.");
    }

    SECTION ("it is given up when the file can't be read")
    {
        p.loadImpulseResponseAsync (bad);
        p.playTestSound ("snare", false);
        REQUIRE (testing::pumpUntil ([&] { run(); return state() != State::waiting; }));
        CHECK (state() == State::off);
        CHECK (p.getUiState()[UiIDs::irError].toString().isNotEmpty());

        // The next one is heard as ever.
        p.playTestSound ("snare", false);
        run();
        CHECK (state() == State::playing);
    }
}

TEST_CASE ("A captured space is saved, then plays", "[plugin][messageloop][capture]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();

    // Captures are saved in Documents/Drenched/Captures. On Linux that is under HOME, so
    // the test gives itself an empty one; on Windows the saved file is deleted afterwards.
    ScopedHome home;
    const auto folder = settings::capturesFolder();
    const auto folderExisted = folder.isDirectory();
   #if JUCE_LINUX || JUCE_BSD
    REQUIRE (folder.isAChildOf (home.folder));
   #endif

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 512);
    settle (p);

    auto options = std::make_unique<juce::DynamicObject>();
    options->setProperty ("sweepSeconds", 2.0);
    options->setProperty ("tailSeconds", 1.0);
    options->setProperty ("levelDb", -12.0);
    p.startCapture (juce::var (options.release()));
    REQUIRE (p.captureStatus()["stage"].toString() == "playing");

    // The microphone hears the speaker a block later: three seconds of sweep and tail,
    // and a little more.
    juce::AudioBuffer<float> buffer (2, 512), played (2, 512);
    juce::MidiBuffer midi;
    played.clear();

    for (int b = 0; b < 48000 * 4 / 512; ++b)
    {
        buffer.makeCopyOf (played);
        p.processBlock (buffer, midi);
        played.makeCopyOf (buffer);
    }

    // The timer notices the take is done; the loader works it out and saves it.
    const auto stage = [&] { return p.captureStatus()["stage"].toString(); };
    REQUIRE (testing::pumpUntil ([&] { return stage() != "playing" && stage() != "working"; }, 60000));
    INFO (p.captureStatus()["message"].toString());
    REQUIRE (stage() == "idle");

    const auto saved = folder.findChildFiles (juce::File::findFiles, false, "*.wav");
    REQUIRE (! saved.isEmpty());

    if (! folderExisted)
        CHECK (saved.size() == 1);

    const auto file = *std::max_element (saved.begin(), saved.end(), [] (const auto& a, const auto& b)
    {
        return a.getCreationTime() < b.getCreationTime();
    });

    CHECK (p.captureStatus()["message"].toString().contains (file.getFileName()));

    // Then it is loaded like any other file.
    REQUIRE (testing::pumpUntil ([&] { return p.getUiState().getProperty (UiIDs::irPath).toString() == file.getFullPathName(); }));
    CHECK (p.chosenSpaceId() == "user");
    CHECK (p.impulseResponseInfo()["name"].toString() == file.getFileNameWithoutExtension());
    REQUIRE (testing::pumpUntil ([&] { return playingName (p) == file.getFileNameWithoutExtension(); }));

    p.releaseResources();
    file.deleteFile();

    if (! folderExisted)
        folder.deleteRecursively();
}

TEST_CASE ("A recording made with the saved sweep becomes a space, and plays", "[plugin][messageloop][capture][sweepfile]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();

    ScopedHome home;
    const auto folder = settings::capturesFolder();
    const auto folderExisted = folder.isDirectory();
    const auto dir = scratch ("drenched-recorded-sweep");
    juce::Array<juce::File> made; // in the person's own folder where HOME isn't the test's

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 512);
    settle (p);

    const auto status = [&p] { return p.captureStatus(); };
    const auto stage = [&] { return status()["stage"].toString(); };
    const auto done = [&] { return stage() != "working"; };

    auto options = std::make_unique<juce::DynamicObject>();
    options->setProperty ("sweepSeconds", 5);
    options->setProperty ("tailSeconds", 3);
    options->setProperty ("speakers", 1);
    auto saved = 0;
    p.saveSweepAsync (juce::var (options.release()), dir.getChildFile ("Sweeps"), [&saved] { ++saved; });
    REQUIRE (testing::pumpUntil ([&saved] { return saved > 0; }));

    const auto sweeps = dir.getChildFile ("Sweeps").findChildFiles (juce::File::findFiles, false);
    REQUIRE (sweeps.size() == 1);
    CHECK (stage() == "idle");
    CHECK (status()["message"].toString() == "Saved as " + sweeps[0].getFileName() + " in " + sweeps[0].getParentDirectory().getFullPathName() + ".");
    CHECK (status()["loaded"] == juce::var (false));

    // Played in a room with a few reflections, and recorded from a second before to a second
    // after. In a noisy room, there is something to say about it.
    const auto recorded = [&] (const juce::String& name, float noise)
    {
        juce::WavAudioFormat wav;
        const std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (sweeps[0].createInputStream().release(), true));
        REQUIRE (reader != nullptr);
        const auto length = static_cast<int> (reader->lengthInSamples);
        juce::AudioBuffer<float> sweep (1, length), room (1, length + 96000);
        REQUIRE (reader->read (&sweep, 0, length, 0, true, false));
        room.clear();

        for (int tap = 0; tap < 12; ++tap)
            room.addFrom (0, 48000 + tap * 700 + (tap * 131) % 400, sweep, 0, 0, length, 0.5f * std::pow (0.6f, static_cast<float> (tap)));

        juce::Random random (5);

        for (int n = 0; n < room.getNumSamples(); ++n)
            room.addSample (0, n, noise * (random.nextFloat() - 0.5f));

        const auto file = dir.getChildFile (name);
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (room, 0, room.getNumSamples()));
        return file;
    };

    const auto newest = [&]
    {
        const auto path = p.getUiState().getProperty (UiIDs::irPath).toString();
        made.addIfNotAlreadyThere (juce::File (path));
        return juce::File (path);
    };

    const auto quiet = recorded ("Nave.wav", 0.0f);

    SECTION ("chosen, then a noisy one")
    {
        p.useRecordingAsync (quiet, false);
        CHECK (stage() == "working");
        CHECK (status()["recording"] == juce::var (true));
        CHECK (status()["message"].toString() == "Looking for the sweep in Nave.wav.");

        // It says how far it has come, and never goes back.
        auto furthest = 0.0;
        auto forwards = true;
        REQUIRE (testing::pumpUntil ([&]
        {
            const auto now = static_cast<double> (status()["progress"]);
            forwards = forwards && (now >= furthest || done());
            furthest = std::max (furthest, now);
            return done();
        }, 60000));
        CHECK (forwards);
        CHECK (furthest <= 1.0);

        INFO (status()["message"].toString());
        REQUIRE (stage() == "idle");
        CHECK (status()["loaded"] == juce::var (true));
        CHECK (status()["remark"].toString().isEmpty());
        REQUIRE (testing::pumpUntil ([&] { return p.getUiState().getProperty (UiIDs::irName).toString().startsWith ("Nave 20"); }));
        const auto first = newest();
        CHECK (first.getParentDirectory() == folder);
        CHECK (status()["message"].toString() == "Saved as " + first.getFileName() + " in " + folder.getFullPathName() + ".");
        REQUIRE (testing::pumpUntil ([&] { return playingName (p) == first.getFileNameWithoutExtension(); }));

        p.useRecordingAsync (recorded ("Street.wav", 0.2f), false);
        REQUIRE (testing::pumpUntil (done, 60000));
        INFO (status()["message"].toString());
        CHECK (status()["loaded"] == juce::var (true));
        CHECK (status()["remark"].toString().isNotEmpty());
        REQUIRE (testing::pumpUntil ([&] { return playingName (p).startsWith ("Street 20"); }));
        newest();

        // What was said about it is gone once something else is captured, and it plays on.
        p.useRecordingAsync (dir.getChildFile ("gone.wav"), true);
        CHECK (status()["remark"].toString().isEmpty());
        REQUIRE (testing::pumpUntil (done, 60000));
        CHECK (stage() == "failed");
        CHECK (status()["message"].toString().contains ("gone.wav"));
        CHECK (status()["loaded"] == juce::var (false));
        settle (p);
        CHECK (p.getUiState().getProperty (UiIDs::irName).toString().startsWith ("Street 20"));
        CHECK (playingName (p).startsWith ("Street 20"));
    }

    SECTION ("dropped, which gives only its name and bytes")
    {
        juce::MemoryBlock bytes;
        REQUIRE (quiet.loadFileAsData (bytes));
        p.useRecordingAsync (recordedCapture::Recording ({ dir.getChildFile ("not there").getChildFile ("Dropped.wav") }, { bytes }), false);
        REQUIRE (testing::pumpUntil (done, 60000));
        INFO (status()["message"].toString());
        CHECK (status()["loaded"] == juce::var (true));
        REQUIRE (testing::pumpUntil ([&] { return playingName (p).startsWith ("Dropped 20"); }));
        newest();
    }

   #if JUCE_LINUX
    SECTION ("while it is worked out, another space can be chosen")
    {
        // A pipe is a file that keeps whoever reads it waiting until something is written to it.
        const auto pipe = dir.getChildFile ("Long.wav");
        REQUIRE (::mkfifo (pipe.getFullPathName().toRawUTF8(), 0600) == 0);
        const auto end = ::open (pipe.getFullPathName().toRawUTF8(), O_RDWR);
        REQUIRE (end >= 0);

        p.useRecordingAsync (pipe, false);
        p.loadImpulseResponseAsync (quiet);
        const auto played = testing::pumpUntil ([&] { return playingName (p) == "Nave"; });
        CHECK (played);
        CHECK (stage() == "working");

        const char nothing[64] {};
        CHECK (::write (end, nothing, sizeof (nothing)) == static_cast<ssize_t> (sizeof (nothing)));
        const auto over = testing::pumpUntil (done);
        ::close (end);
        REQUIRE (over);
        CHECK (stage() == "failed");
    }
   #endif

    SECTION ("stopped, or let go with the plugin")
    {
        const auto before = folder.getNumberOfChildFiles (juce::File::findFiles);
        p.useRecordingAsync (quiet, false);
        p.cancelCapture();
        REQUIRE (testing::pumpUntil (done, 60000));
        CHECK (stage() == "idle");
        CHECK (status()["message"].toString() == "Stopped.");
        CHECK (status()["loaded"] == juce::var (false));

        {
            testing::Plugin other;
            other->useRecordingAsync (quiet, false);
        }

        testing::dispatchWaiting();
        CHECK (folder.getNumberOfChildFiles (juce::File::findFiles) == before);
    }

    p.releaseResources();
    dir.deleteRecursively();

    for (const auto& file : made)
        file.deleteFile();

    if (! folderExisted)
        folder.deleteRecursively();
}

TEST_CASE ("Matching a recording there isn't the memory to listen to says so", "[match][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();

    if (! testing::AllocationCounter::seesMalloc())
        SKIP ("JUCE's own allocations can't be refused in this build");

    // Listening to a many-channel recording takes a block of every channel at once: 16 MB
    // for 64 channels. Out of memory (a 32-bit host above all), the loader thread must hand
    // back an error: an exception there is swallowed, and the page would wait for ever.
    const auto dir = scratch ("drenched-match-memory");
    const auto file = dir.getChildFile ("many channels.wav");

    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (file.createOutputStream().release(), 48000.0, 64, 16, {}, 0));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> silence (64, 48000);
        silence.clear();

        for (int second = 0; second < 6; ++second)
            REQUIRE (writer->writeFromAudioSampleBuffer (silence, 0, silence.getNumSamples()));
    }

    auto plugin = std::make_unique<testing::Plugin>();
    juce::var answer;
    bool answered = false;

    {
        const testing::RefusedAllocations noRoom (16u << 20);

        testing::onMessageThread ([&]
        {
            (*plugin)->matchRoomAsync (file, [&] (const juce::var& result)
            {
                answer = result;
                answered = true;
            });
        });

        testing::pumpUntil ([&] { return answered; }, 20000);
    }

    REQUIRE (answered);
    CHECK (answer["error"].toString().contains ("enough memory"));
    CHECK (answer["error"].toString().contains (file.getFileName()));

    plugin.reset();
    dir.deleteRecursively();
}
