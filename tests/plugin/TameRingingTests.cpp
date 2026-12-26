#include "MessageLoop.h"
#include "PluginTestHelpers.h"

#include <drenched/PlayedRoom.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <vector>

using namespace drenched;

/*  Tame ringing: what rings on is looked for in everything the plugin plays together, the
    chosen space, its mic groups and the Morph space, living tails and all. */

namespace
{
    constexpr double rate = 48000.0;

    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        REQUIRE (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    /** An impulse response of your own: noise that dies away in 0.7 s, and 173 Hz that rings
        on for 2 s. */
    juce::File ringingFile (const juce::String& name, int channels)
    {
        const auto folder = testing::ownTempFile ("drenched-ringing");
        folder.createDirectory();
        const auto file = folder.getChildFile (name);
        constexpr int length = 60000;
        juce::AudioBuffer<float> buffer (channels, length);
        juce::Random random (7);
        const float gains[] { 1.0f, 0.9f, 0.4f, 0.6f };

        for (int c = 0; c < channels; ++c)
            for (int n = 0; n < length; ++n)
            {
                const auto t = n / rate;
                buffer.setSample (c, n, 0.4f * gains[c] * static_cast<float> ((random.nextFloat() * 2.0f - 1.0f) * std::pow (10.0, -3.0 * t / 0.7)
                                                                              + 0.15 * std::sin (2.0 * std::numbers::pi * 173.0 * t) * std::pow (10.0, -3.0 * t / 2.0)));
            }

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (file), rate, static_cast<unsigned int> (channels), 24, {}, 0));
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromAudioSampleBuffer (buffer, 0, length));
        return file;
    }

    /** A plugin that plays your own file, set up further and prepared, its rooms built. */
    void playOwn (testing::Plugin& p, const juce::File& file, const std::function<void (DrenchedProcessor&)>& more = {})
    {
        juce::MemoryBlock session;
        {
            testing::Plugin fresh;
            auto ui = fresh->getUiState();
            ui.setProperty (UiIDs::spaceId, "user", nullptr);
            ui.setProperty (UiIDs::irPath, file.getFullPathName(), nullptr);
            ui.setProperty (UiIDs::irName, file.getFileNameWithoutExtension(), nullptr);
            testing::onMessageThread ([&] { fresh->getStateInformation (session); });
        }

        testing::onMessageThread ([&]
        {
            p->setStateInformation (session.getData(), static_cast<int> (session.getSize()));
            set (*p, ParamIDs::mix, 100.0f);

            if (more)
                more (*p);

            p->prepareToPlay (rate, 512);
        });

        REQUIRE (testing::builderIdle (*p));
    }

    /** Two mics of the room in a group with a lane of its own, facing the sides, or in no lane. */
    void addMics (DrenchedProcessor& p, bool lane = true)
    {
        const auto mic = [] (const char* id, int pan)
        {
            return juce::String (R"({"op":"add","mic":{"id":")") + id + R"(","group":"room","anchor":{"free":{"x":4,"y":9,"z":3}},"aim":{"az":)"
                   + juce::String (-70 * pan) + R"(,"el":0},"pattern":0.5,"pan":)" + juce::String (pan) + "}}";
        };
        const auto message = juce::JSON::parse (R"({"seq":1,"base":0,"ops":[{"op":"add","group":{"id":"room","name":"Room","role":"room","closeFar":"far"}},)"
                                                + juce::String (lane ? R"({"op":"assignGroup","group":"room","slot":1},)" : "") + mic ("a", -1) + "," + mic ("b", 1) + "]}");
        REQUIRE (p.applyRigMessage (message).ok);
    }

    /** The frequencies found, or nothing if the answer was void. */
    std::optional<std::vector<double>> found (DrenchedProcessor& p, const std::function<void()>& meanwhile = {})
    {
        std::optional<juce::var> result;
        p.findRingingAsync ([&] (const juce::var& list) { result = list; });

        if (meanwhile)
            meanwhile();

        REQUIRE (testing::pumpUntil ([&] { return result.has_value(); }, 60000));

        if (! result->isArray())
            return std::nullopt;

        std::vector<double> hertz;
        CHECK (result->size() <= 4);

        for (const auto& ringing : *result->getArray())
        {
            hertz.push_back (ringing["f"]);
            CHECK (static_cast<double> (ringing["g"]) < 0.0);
            CHECK (static_cast<double> (ringing["g"]) >= -12.0);
            CHECK (static_cast<double> (ringing["q"]) >= 2.0);
            CHECK (static_cast<double> (ringing["q"]) <= 10.0);
        }

        return hertz;
    }

    bool rings (const std::optional<std::vector<double>>& at, double hertz)
    {
        REQUIRE (at.has_value());
        return std::any_of (at->begin(), at->end(), [hertz] (double f) { return std::abs (f / hertz - 1.0) < 0.01; });
    }
}

TEST_CASE ("What rings on in the room that plays is found, unless a wet cut takes it away", "[plugin][ringing][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto file = ringingFile ("own.wav", 2);
    testing::Plugin p;
    CHECK_FALSE (found (*p).has_value()); // nothing plays yet

    playOwn (p, file);
    CHECK (rings (found (*p), 173.0));

    set (*p, ParamIDs::wetLowCut, 300.0f);
    CHECK (rings (found (*p), 173.0));
    set (*p, ParamIDs::wetLowCut, 400.0f);
    CHECK_FALSE (rings (found (*p), 173.0));

    file.getParentDirectory().deleteRecursively();
}

TEST_CASE ("The Morph space rings as far as it is heard", "[plugin][ringing][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto file = ringingFile ("own.wav", 2);
    testing::Plugin p;
    playOwn (p, file, [] (DrenchedProcessor& processor)
    {
        processor.getUiState().setProperty (UiIDs::morphSpace, "modelled-hall", nullptr);
    });

    for (const auto& [morph, rooms, heard] : { std::tuple { 0.0f, 1, true }, std::tuple { 50.0f, 2, true }, std::tuple { 100.0f, 1, false } })
    {
        set (*p, ParamIDs::morph, morph);
        INFO ("Morph at " << morph << " %");
        CHECK (p->playingRooms().size() == static_cast<size_t> (rooms));
        CHECK (rings (found (*p), 173.0) == heard);
    }

    file.getParentDirectory().deleteRecursively();
}

TEST_CASE ("Mic groups ring as they are heard, though none of them is in the main mix's own room", "[plugin][ringing][rig][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto file = ringingFile ("own AmbiX.wav", 4);
    testing::Plugin p;
    playOwn (p, file, [] (DrenchedProcessor& processor) { addMics (processor); });
    REQUIRE (p->laneRunning (0));
    CHECK (rings (found (*p), 173.0));

    set (*p, ParamIDs::micGroupMute[0], 1.0f);
    CHECK_FALSE (rings (found (*p), 173.0));
    file.getParentDirectory().deleteRecursively();
}

TEST_CASE ("Nothing is said of a room that has gone by the time it has been listened to", "[plugin][ringing][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const auto file = ringingFile ("own.wav", 2);
    testing::Plugin p;
    playOwn (p, file);

    CHECK_FALSE (found (*p, [&] { set (*p, ParamIDs::size, 140.0f); }).has_value());

    // Nor of one that is still to be built, though it may be by the time of the answer.
    set (*p, ParamIDs::size, 120.0f);
    CHECK (p->playingRooms().empty());
    CHECK_FALSE (found (*p).has_value());
    REQUIRE (testing::pumpUntil ([&] { return ! p->playingRooms().empty(); }, 60000));
    CHECK (found (*p).has_value());
    file.getParentDirectory().deleteRecursively();
}

TEST_CASE ("The rooms listened to are what the plugin plays, at the levels it plays them", "[plugin][ringing][audio]")
{
    const auto tailOnly = GENERATE (false, true);
    INFO ("Morph moves " << (tailOnly ? "the tail alone" : "the whole room"));
    const auto file = ringingFile ("own AmbiX.wav", 4);
    testing::Plugin p;
    playOwn (p, file, [tailOnly] (DrenchedProcessor& processor)
    {
        addMics (processor);
        processor.getUiState().setProperty (UiIDs::morphSpace, "modelled-room", nullptr);
        set (processor, ParamIDs::morph, 35.0f);
        set (processor, ParamIDs::morphTail, tailOnly ? 1.0f : 0.0f);
        set (processor, ParamIDs::micGroupLevel[0], -4.0f);
        set (processor, ParamIDs::closeFar, -30.0f);
        set (processor, ParamIDs::predelay, 0.0f);
        set (processor, ParamIDs::wetLowCut, 20.0f);
        set (processor, ParamIDs::wetHighCut, 20000.0f);
    });

    const auto rooms = p->playingRooms();
    REQUIRE (rooms.size() == 3); // the main mix's own is silent: every mic is in the group
    const auto answers = playedTogether (rooms); // living tails are in PlayedRoomTests.cpp
    REQUIRE (answers.size() == 1);

    // Half a second of silence, so that every level has settled, and then a click on the left.
    juce::AudioBuffer<float> buffer (std::max (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()), 512);
    juce::MidiBuffer midi;
    auto played = 0.0, difference = 0.0;

    for (int block = 0; block < 47 + 94; ++block)
    {
        buffer.clear();

        if (block == 47)
            buffer.setSample (0, 0, 1.0f);

        p->processBlock (buffer, midi);

        if (block >= 47)
            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < 512; ++n)
                {
                    const auto at = static_cast<size_t> ((block - 47) * 512 + n);
                    const auto x = static_cast<double> (buffer.getSample (c, n));
                    const auto& path = answers[0].paths[static_cast<size_t> (c)];
                    played += x * x;
                    difference += std::pow (x - (at < path.size() ? static_cast<double> (path[at]) : 0.0), 2.0);
                }
    }

    REQUIRE (played > 0.0);
    INFO (10.0 * std::log10 (difference / played) << " dB apart");
    CHECK (difference < 1.0e-6 * played);
    file.getParentDirectory().deleteRecursively();
}
