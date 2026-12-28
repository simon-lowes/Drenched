#include "MessageLoop.h"
#include "PretendedComputer.h"

#include <AppAudio.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using Catch::Matchers::WithinAbs;
using drenched::AppAudio;

/*  What the standalone app plays through and hears (AppAudio.h), on a computer that is only pretended. */

using testing::Computer;

namespace
{
    using Permission = AppAudio::Permission;

    /** The app from its start to its end, as StandaloneApp.cpp and JUCE's StandalonePluginHolder
        have it. */
    struct App
    {
        App (Computer& computer, juce::PropertySet& settingsToUse, Permission permissionNow = Permission::given)
            : devices (computer), settings (settingsToUse), permission (permissionNow)
        {
            AppAudio::takeOver (settings);
            mute = settings.getBoolValue ("shouldMuteInput", true);
            devices.initialise (0, 0, settings.getXmlValue ("audioSetup").get(), true);
            REQUIRE (computer.opened.isEmpty());
            audio = std::make_unique<AppAudio> (devices, settings, mute, AppAudio::Outside
            {
                [this] { return permission; },
                [this] (std::function<void (bool)> toAnswer) { ++timesAsked; answer = std::move (toAnswer); },
                [this] { ++changes; }
            });
            audio->follow();
        }

        ~App()
        {
            audio = nullptr;
            settings.setValue ("audioSetup", devices.createStateXml().get());
            settings.setValue ("shouldMuteInput", static_cast<bool> (mute.getValue()));
        }

        /** Other devices are connected now, which the system says. */
        void devicesChanged()
        {
            devices.type->callDeviceChangeListeners();
            devices.dispatchPendingMessages();
        }

        /** The input that is open and its channels, such as "Built-in 11", or nothing. */
        juce::String heard() const
        {
            const auto setup = devices.getAudioDeviceSetup();
            return devices.getCurrentAudioDevice() == nullptr || setup.inputDeviceName.isEmpty()
                       ? juce::String()
                       : setup.inputDeviceName + " " + setup.inputChannels.toString (2);
        }

        juce::String playing() const
        {
            auto* const device = devices.getCurrentAudioDevice();
            return device != nullptr && device->isPlaying() ? devices.getAudioDeviceSetup().outputDeviceName : juce::String();
        }

        juce::String channels() const { return devices.getAudioDeviceSetup().outputChannels.toString (2); }

        /** How loud the app says its input is, after a block with every open input at 0.5. */
        float level()
        {
            dynamic_cast<testing::Device&> (*devices.getCurrentAudioDevice()).play (0.5f);
            return audio->level();
        }

        juce::var state() const       { return audio->state (true); }
        juce::var offered() const     { return state()["audio"]; }
        juce::String message() const  { return state()["message"]["title"].toString(); }

        testing::MidiDevices midi; // before the device manager
        testing::Devices devices;
        juce::PropertySet& settings;
        Permission permission;
        juce::Value mute;
        std::function<void (bool)> answer;
        int timesAsked = 0, changes = 0;
        std::unique_ptr<AppAudio> audio;
    };
}

TEST_CASE ("The app starts with its output alone, whatever input it had", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;

    {
        App app (computer, settings);
        CHECK_FALSE (app.audio->isOn());
        CHECK (app.playing() == "Speakers");
        CHECK (app.timesAsked == 0);
        CHECK (computer.opened == juce::StringArray { "Speakers" });
    }

    // As JUCE's own app saved it, with an input that it would open at once.
    settings.setValue ("audioSetup", R"(<DEVICESETUP deviceType="Pretended" audioOutputDeviceName="Interface" audioInputDeviceName="Interface"
                                                     audioDeviceRate="44100.0" audioDeviceBufferSize="256" audioDeviceInChans="1100"
                                                     audioDeviceOutChans="1100"/>)");
    computer.opened.clear();

    {
        App app (computer, settings);
        CHECK (app.playing() == "Interface");
        CHECK (app.channels() == "1100");
        CHECK (app.devices.getAudioDeviceSetup().sampleRate == 44100.0);
        CHECK (app.devices.getAudioDeviceSetup().bufferSize == 256);
        CHECK (computer.inputsOpened.isEmpty());

        // It is still the one to hear.
        app.audio->switchInput (true);
        CHECK (app.heard() == "Interface 1100");
        CHECK (app.playing() == "Interface");
    }

    // It was on when the app closed.
    computer.opened.clear();
    App app (computer, settings);
    CHECK (app.heard() == "Interface 1100");
    CHECK (app.playing() == "Interface");
}

TEST_CASE ("The app asks for the microphone once, when its input is switched on", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings, Permission::notAsked);
    REQUIRE (app.timesAsked == 0);

    app.audio->switchInput (true);
    app.audio->follow();
    CHECK (app.timesAsked == 1);
    CHECK (app.state()["input"] == "asking");
    CHECK (app.playing() == "Speakers");
    CHECK (computer.inputsOpened.isEmpty());

    SECTION ("and opens the input when it may")
    {
        app.permission = Permission::given;
        const auto before = app.changes;
        app.answer (true);
        CHECK (app.changes > before);
        CHECK (app.heard() == "Built-in 11");
        CHECK (app.playing() == "Speakers");
        CHECK (app.state()["input"] == "on");
        CHECK (app.state()["heard"] == "Built-in");
        CHECK (app.message().isEmpty());

        // Asks again only when macOS has been told to forget the answer.
        app.audio->switchInput (false);
        app.audio->switchInput (true);
        CHECK (app.timesAsked == 1);
        app.audio->switchInput (false);
        app.permission = Permission::notAsked;
        app.audio->switchInput (true);
        CHECK (app.timesAsked == 2);
    }

    SECTION ("and opens nothing when it was switched off again before the answer")
    {
        app.audio->switchInput (false);
        app.permission = Permission::given;
        app.answer (true);
        CHECK (computer.inputsOpened.isEmpty());
        CHECK (app.state()["input"] == "off");

        app.audio->switchInput (true);
        CHECK (app.heard() == "Built-in 11");
        CHECK (app.timesAsked == 1);
    }

    SECTION ("and says nothing of a no to an input that is off again")
    {
        app.audio->switchInput (false);
        app.permission = Permission::refused;
        app.answer (false);
        CHECK (app.state()["input"] == "off");
        CHECK (app.message().isEmpty());
    }

    SECTION ("and switches it off again when it may not")
    {
        app.permission = Permission::refused;
        app.answer (false);
        CHECK (app.state()["input"] == "off");
        CHECK (app.message() == "Drenched can't hear your input");
        app.audio->seen();
        CHECK (app.message().isEmpty());

        // macOS asks only once: from now on the app itself says it.
        app.audio->switchInput (true);
        CHECK (app.state()["input"] == "off");
        CHECK (app.message() == "Drenched can't hear your input");
        CHECK (app.timesAsked == 1);
        CHECK (computer.inputsOpened.isEmpty());
        CHECK (app.playing() == "Speakers");
    }

    SECTION ("and forgets the answer when it has quit by then")
    {
        const auto answer = app.answer;
        app.audio = nullptr;
        answer (true);
        CHECK (computer.inputsOpened.isEmpty());
    }
}

TEST_CASE ("Switching the app's input off closes it", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    app.audio->switchInput (true);
    REQUIRE (app.heard() == "Built-in 11");
    CHECK_FALSE (static_cast<bool> (app.mute.getValue()));

    app.audio->switchInput (false);
    CHECK (app.heard().isEmpty());
    CHECK (app.playing() == "Speakers");
    CHECK (static_cast<bool> (app.mute.getValue()));

    // JUCE looks for another output when this one goes, and for as many inputs as it was last asked for.
    computer.inputsOpened.clear();
    computer.outputs.removeString ("Speakers");
    app.devicesChanged();
    CHECK (app.playing() == "Headphones");
    CHECK (computer.inputsOpened.isEmpty());
}

TEST_CASE ("The app says how loud its input is, and which it would be", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    CHECK (app.level() == 0.0f);
    CHECK (app.state()["microphone"] == "Built-in");
    app.audio->pick ("input", "Interface");
    CHECK (app.state()["microphone"] == "Interface");
    CHECK (app.heard().isEmpty());

    app.audio->switchInput (true);
    CHECK_THAT (app.level(), WithinAbs (0.5, 0.001));
    CHECK (app.state()["microphone"] == "Interface");

    // A picked one that isn't connected isn't what would be heard.
    computer.inputs.removeString ("Interface");
    app.devicesChanged();
    CHECK (app.state()["microphone"] == "Built-in");

    app.audio->switchInput (false);
    CHECK (app.level() == 0.0f);
    computer.inputs.clear();
    CHECK (app.state()["microphone"] == "");

    // Nor does the last level stay when all of it closes.
    computer.inputs.add ("Built-in");
    app.audio->switchInput (true);
    CHECK_THAT (app.level(), WithinAbs (0.5, 0.001));
    app.devices.closeAudioDevice();
    CHECK (app.audio->level() == 0.0f);
}

TEST_CASE ("The app follows the system's own devices until the person picks one", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    // On a Mac nobody says so: the app looks once a second.
    computer.ownOutput = "Headphones";
    app.audio->follow();
    CHECK (app.playing() == "Headphones");

    app.audio->switchInput (true);
    REQUIRE (app.heard() == "Built-in 11");
    computer.inputs.insert (0, "Headset");
    computer.ownInput = "Headset";
    app.audio->follow();
    CHECK (app.heard() == "Headset 11");
    CHECK (app.playing() == "Headphones");

    app.audio->pick ("output", "Interface");
    app.audio->pick ("input", "Built-in");
    CHECK (app.playing() == "Interface");
    CHECK (app.heard() == "Built-in 11");

    computer.ownOutput = "Speakers";
    computer.ownInput = "Interface";
    computer.opened.clear();
    app.audio->follow();
    CHECK (app.playing() == "Interface");
    CHECK (app.heard() == "Built-in 11");
    CHECK (computer.opened.isEmpty());

    // The system's own again.
    app.audio->pick ("output", "");
    app.audio->pick ("input", "");
    CHECK (app.playing() == "Speakers");
    CHECK (app.heard() == "Interface 11");
}

TEST_CASE ("The app plays on when its output is unplugged, and uses the picked one again", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;

    {
        App app (computer, settings);
        app.audio->pick ("output", "Interface");
        REQUIRE (app.playing() == "Interface");

        computer.outputs.removeString ("Interface");
        app.devicesChanged();
        CHECK (app.playing() == "Speakers");
        CHECK (app.offered()["output"] == "Interface");
        CHECK (app.message().isEmpty());

        // Nor is anything left when the last one goes, until there is one.
        computer.outputs.clear();
        app.devicesChanged();
        CHECK (app.playing().isEmpty());
        CHECK (app.state()["output"] == "");
        app.audio->follow();
        computer.outputs = { "Speakers" };
        app.devicesChanged();
        CHECK (app.playing() == "Speakers");
    }

    // Kept, also when it isn't there as the app starts.
    computer.opened.clear();
    App app (computer, settings);
    CHECK (app.playing() == "Speakers");
    computer.outputs.add ("Interface");
    app.devicesChanged();
    CHECK (app.playing() == "Interface");
}

TEST_CASE ("The app plays through the system's own output when the picked one won't open", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    computer.busy.add ("Interface");
    app.audio->pick ("output", "Interface");
    CHECK (app.playing() == "Speakers");
    CHECK (app.message() == "Interface can't be opened");
    CHECK (app.offered()["output"] == "Interface");

    // Which it doesn't try over and over.
    computer.opened.clear();
    app.audio->seen();
    app.audio->follow();
    computer.inputs.add ("Headset");
    app.devicesChanged();
    CHECK (computer.opened.isEmpty());
    CHECK (app.message().isEmpty());

    SECTION ("until it has been away")
    {
        computer.busy.clear();
        computer.outputs.removeString ("Interface");
        app.devicesChanged();
        CHECK (app.playing() == "Speakers");
        computer.outputs.add ("Interface");
        app.devicesChanged();
        CHECK (app.playing() == "Interface");
    }

    SECTION ("or is picked again")
    {
        computer.busy.clear();
        app.audio->pick ("output", "Interface");
        CHECK (app.playing() == "Interface");
        CHECK (app.message().isEmpty());
    }

    SECTION ("and with the input on, that stays on")
    {
        app.audio->switchInput (true);
        app.audio->pick ("output", "Headphones");
        REQUIRE (app.playing() == "Headphones");
        app.audio->pick ("output", "Interface");
        CHECK (app.playing() == "Speakers");
        CHECK (app.heard() == "Built-in 11");
        CHECK (app.message() == "Interface can't be opened");
    }

    SECTION ("and says when none will open")
    {
        computer.busy.add ("Speakers");
        app.audio->pick ("output", "");
        CHECK (app.playing().isEmpty());
        CHECK (app.message() == "The audio output can't be opened");

        // Nor does it try that one over and over, but again once other devices are there.
        computer.opened.clear();
        app.audio->follow();
        CHECK (computer.opened.isEmpty());
        computer.outputs.add ("Dock");
        app.audio->follow();
        CHECK (computer.opened == juce::StringArray { "Speakers" });

        computer.busy.clear();
        app.audio->pick ("output", "Headphones");
        CHECK (app.playing() == "Headphones");
        CHECK (app.message().isEmpty());

        app.audio->switchInput (true);
        REQUIRE (app.heard() == "Built-in 11");
        computer.busy.add ("Speakers");
        app.audio->pick ("output", "");
        CHECK (app.message() == "The audio output can't be opened");
        computer.opened.clear();
        app.audio->follow();
        CHECK (computer.opened.isEmpty());
    }
}

TEST_CASE ("The input picked for the app is the one that opens again", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;

    {
        App app (computer, settings);

        // Also when it is picked while the input is off, which opens nothing.
        app.audio->pick ("input", "Interface");
        CHECK (computer.inputsOpened.isEmpty());
        app.audio->switchInput (true);
        CHECK (app.heard() == "Interface 11");

        app.audio->pick ("inputChannels", "2:2");
        CHECK (app.heard() == "Interface 1100");
        app.audio->pick ("inputChannels", "3:1");
        CHECK (app.heard() == "Interface 1000");
        app.audio->switchInput (false);
        CHECK (app.heard().isEmpty());
        app.audio->switchInput (true);
        CHECK (app.heard() == "Interface 1000");
    }

    // Kept while it isn't connected.
    computer.inputs.removeString ("Interface");
    computer.opened.clear();

    {
        App app (computer, settings);
        CHECK (app.heard() == "Built-in 11");
        CHECK (app.offered()["input"] == "Interface");
    }

    computer.inputs.add ("Interface");
    computer.opened.clear();
    App app (computer, settings);
    CHECK (app.heard() == "Interface 1000");

    // Another device starts with its first two channels.
    app.audio->pick ("input", "Built-in");
    CHECK (app.heard() == "Built-in 11");
    app.audio->pick ("input", "Interface");
    CHECK (app.heard() == "Interface 11");

    // And its channels, once picked, bring it with them.
    computer.ownInput = "Interface";
    app.audio->pick ("input", "");
    CHECK (app.offered()["input"] == "");
    app.audio->pick ("inputChannels", "2:2");
    CHECK (app.offered()["input"] == "Interface");
    CHECK (app.heard() == "Interface 1100");
}

TEST_CASE ("The app plays on when there is no input to open", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;

    SECTION ("because another app has it")
    {
        computer.busy.add ("Built-in");
        App app (computer, settings);
        app.audio->switchInput (true);
        CHECK (app.message() == "The audio input can't be opened");
        CHECK (app.state()["message"]["text"].toString().startsWith ("Another app is using it"));
        CHECK_FALSE (app.audio->isOn());
        CHECK (app.heard().isEmpty());
        CHECK (app.playing() == "Speakers");

        computer.opened.clear();
        app.audio->follow();
        CHECK (computer.opened.isEmpty());

        computer.busy.clear();
        app.audio->switchInput (true);
        CHECK (app.heard() == "Built-in 11");
        CHECK (app.message().isEmpty());
    }

    SECTION ("because the computer has none")
    {
        computer.inputs.clear();
        App app (computer, settings);
        app.audio->switchInput (true);
        CHECK (app.message() == "There is no audio input");
        CHECK_FALSE (app.audio->isOn());
        CHECK (app.playing() == "Speakers");
    }

    SECTION ("because the last one was unplugged")
    {
        App app (computer, settings);
        app.audio->switchInput (true);
        computer.inputs.removeString ("Built-in");
        app.devicesChanged();
        CHECK (app.heard() == "Interface 11");
        CHECK (app.message().isEmpty());

        computer.inputs.clear();
        app.devicesChanged();
        CHECK (app.heard().isEmpty());
        CHECK (app.playing() == "Speakers");
        CHECK (app.message() == "There is no audio input");
        CHECK_FALSE (app.audio->isOn());
    }
}

TEST_CASE ("The app's outputs are picked in pairs, which belong to their device", "[appaudio]")
{
    Computer computer;
    computer.ownOutput = "Interface";
    juce::PropertySet settings;
    App app (computer, settings);

    const auto options = app.offered()["outputOptions"];
    REQUIRE (options.size() == 2);
    CHECK (options[0]["name"] == "Output 1 + 2");
    CHECK (options[1]["name"] == "Output 3 + 4");
    CHECK (app.offered()["outputChannels"] == options[0]["v"]);

    app.audio->pick ("outputChannels", options[1]["v"]);
    CHECK (app.channels() == "1100");
    CHECK (app.offered()["outputChannels"] == options[1]["v"]);
    CHECK (app.offered()["output"] == "Interface");

    app.audio->pick ("output", "Headphones");
    CHECK (app.channels() == "11");
    app.audio->pick ("output", "Interface");
    CHECK (app.channels() == "11");

    // A device can lose some, as interfaces do at high sample rates.
    app.audio->pick ("outputChannels", "2:2");
    REQUIRE (app.channels() == "1100");
    computer.interfaceChannels = 2;
    app.audio->pick ("rate", 96000);
    CHECK (app.channels() == "11");
    CHECK (app.playing() == "Interface");

    // Each input by itself as well: a microphone on the first one is no stereo pair.
    computer.interfaceChannels = 4;
    app.audio->pick ("input", "Interface");
    app.audio->switchInput (true);
    const auto inputs = app.offered()["inputOptions"];
    REQUIRE (inputs.size() == 6);
    CHECK (inputs[1]["name"] == "Mic 3 + 4");
    CHECK (inputs[2]["name"] == "Mic 1");

    // It can lose inputs as well.
    app.audio->pick ("output", "Interface");
    app.audio->pick ("inputChannels", "3:1");
    REQUIRE (app.heard() == "Interface 1000");
    computer.interfaceChannels = 2;
    app.audio->pick ("rate", 44100);
    CHECK (app.heard() == "Interface 11");

    // The one output of a device is offered by itself.
    computer.interfaceChannels = 1;
    CHECK (app.offered()["outputOptions"].size() == 1);
    CHECK (app.offered()["outputOptions"][0]["name"] == "Output 1");
}

TEST_CASE ("The app's sample rate and buffer are the device's own until they are picked", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);
    CHECK (app.state()["rate"] == juce::var (48000.0));
    CHECK (app.state()["buffer"] == juce::var (512));
    CHECK (app.offered()["rate"] == juce::var (0.0));
    CHECK (app.offered()["buffer"] == juce::var (0));
    CHECK (app.offered()["rates"].size() == 3);
    CHECK (app.offered()["buffers"].size() == 3);

    app.audio->pick ("rate", 96000);
    app.audio->pick ("buffer", 128);
    CHECK (app.state()["rate"] == juce::var (96000.0));
    CHECK (app.state()["buffer"] == juce::var (128));
    CHECK (app.offered()["rate"] == juce::var (96000.0));
    CHECK (app.offered()["buffer"] == juce::var (128));

    app.audio->pick ("output", "Headphones");
    CHECK (app.state()["rate"] == juce::var (96000.0));

    // A device keeps the rate it was given; another one has its own.
    app.audio->pick ("rate", 0);
    app.audio->pick ("buffer", 0);
    CHECK (app.offered()["rate"] == juce::var (0.0));
    CHECK (app.state()["rate"] == juce::var (96000.0));
    CHECK (app.state()["buffer"] == juce::var (512));
    app.audio->pick ("output", "Speakers");
    CHECK (app.state()["rate"] == juce::var (48000.0));

    // The page is trusted with nothing else.
    app.audio->pick ("output", "");
    app.audio->switchInput (true);
    app.audio->pick ("rate", "nonsense");
    app.audio->pick ("buffer", -5);

    for (const auto* channels : { "-1:2", "0:0", "0:3", "2000:2", "nonsense", "" })
    {
        app.audio->pick ("outputChannels", channels);
        app.audio->pick ("inputChannels", channels);
    }

    CHECK (app.offered()["rate"] == juce::var (0.0));
    CHECK (app.offered()["buffer"] == juce::var (0));
    CHECK (app.offered()["output"] == "");
    CHECK (app.offered()["input"] == "");
    CHECK (app.playing() == "Speakers");
    CHECK (app.channels() == "11");
    CHECK (app.heard() == "Built-in 11");
}

TEST_CASE ("The app's audio driver can be picked where there are several", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;

    {
        App app (computer, settings);
        CHECK (app.offered()["drivers"].size() == 2);
        CHECK (app.offered()["driver"] == "Pretended");

        app.audio->pick ("output", "Headphones");
        const auto before = juce::Time::getMillisecondCounter();
        app.audio->pick ("driver", "Pretended faster");
        CHECK (juce::Time::getMillisecondCounter() - before < 1000);
        CHECK (app.devices.getCurrentAudioDevice()->getTypeName() == "Pretended faster");
        CHECK (app.playing() == "Headphones");
    }

    computer.opened.clear();
    App app (computer, settings);
    CHECK (app.devices.getCurrentAudioDevice()->getTypeName() == "Pretended faster");
    CHECK (app.offered()["driver"] == "Pretended faster");

    // One with no devices is offered only while it is the one picked.
    computer.secondDriverHasDevices = false;
    CHECK (app.offered()["drivers"].size() == 2);
    app.audio->pick ("driver", "Pretended");
    CHECK (app.offered()["drivers"].size() == 1);
    CHECK (app.playing() == "Headphones");
}

TEST_CASE ("The app looks for devices afresh when Audio settings opens", "[appaudio]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);
    const auto before = app.changes;

    computer.timesLooked = 0;
    computer.outputs.insert (0, "Dock");
    computer.ownOutput = "Dock";
    app.audio->look();
    CHECK (computer.timesLooked == 1);
    CHECK (app.playing() == "Dock");
    CHECK (app.changes > before);
}

TEST_CASE ("The app notices other devices by itself", "[appaudio][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();

    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);
    testing::dispatchWaiting(); // what opening the first one sent
    const auto before = app.changes;

    computer.ownOutput = "Headphones";
    CHECK (testing::pumpUntil ([&] { return app.playing() == "Headphones"; }));
    CHECK (app.changes > before);

    computer.outputs.removeString ("Headphones");
    app.devices.type->callDeviceChangeListeners();
    CHECK (testing::pumpUntil ([&] { return app.playing() == "Speakers"; }));
}
