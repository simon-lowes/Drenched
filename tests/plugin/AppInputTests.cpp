#include "MessageLoop.h"
#include "PluginTestHelpers.h"

#include <AppInput.h>

#include <catch2/catch_test_macros.hpp>

using drenched::AppInput;

/*  The standalone app's audio input (AppInput.h), on a computer that is only pretended: its
    devices open at once and make no sound, and it writes down every input that is opened. */

namespace
{
    struct Computer
    {
        juce::StringArray outputs { "Speakers", "Headphones", "Interface" };
        juce::StringArray inputs { "Built-in", "Interface" };
        juce::StringArray busy, inputsOpened;
    };

    class Device final : public juce::AudioIODevice
    {
    public:
        Device (Computer& of, const juce::String& out, const juce::String& in)
            : AudioIODevice (out.isNotEmpty() ? out : in, "Pretended"), computer (of), output (out), input (in)
        {
        }

        ~Device() override { close(); }

        juce::StringArray getOutputChannelNames() override      { return channels (output); }
        juce::StringArray getInputChannelNames() override       { return channels (input); }
        juce::Array<double> getAvailableSampleRates() override  { return { 44100.0, 48000.0 }; }
        juce::Array<int> getAvailableBufferSizes() override     { return { 256, 512 }; }
        int getDefaultBufferSize() override                     { return 512; }

        juce::String open (const juce::BigInteger& in, const juce::BigInteger& out, double rate, int size) override
        {
            close();

            if (computer.busy.contains (input))
                return "Another app is using it";

            if (input.isNotEmpty())
                computer.inputsOpened.add (input);

            activeIn = in;
            activeOut = out;
            sampleRate = rate;
            blockSize = size;
            isRunning = true;
            return {};
        }

        void close() override                                   { stop(); isRunning = false; }
        bool isOpen() override                                  { return isRunning; }

        void start (juce::AudioIODeviceCallback* toStart) override
        {
            callback = toStart;

            if (callback != nullptr)
                callback->audioDeviceAboutToStart (this);
        }

        void stop() override
        {
            if (auto* toStop = std::exchange (callback, nullptr))
                toStop->audioDeviceStopped();
        }

        bool isPlaying() override                               { return callback != nullptr; }
        juce::String getLastError() override                    { return {}; }
        int getCurrentBufferSizeSamples() override              { return blockSize; }
        double getCurrentSampleRate() override                  { return sampleRate; }
        int getCurrentBitDepth() override                       { return 24; }
        juce::BigInteger getActiveOutputChannels() const override { return activeOut; }
        juce::BigInteger getActiveInputChannels() const override  { return activeIn; }
        int getOutputLatencyInSamples() override                { return 0; }
        int getInputLatencyInSamples() override                 { return 0; }

    private:
        static juce::StringArray channels (const juce::String& name)
        {
            return name.isEmpty() ? juce::StringArray() : juce::StringArray { "1", "2", "3", "4" };
        }

        Computer& computer;
        const juce::String output, input;
        juce::BigInteger activeIn, activeOut;
        double sampleRate = 48000.0;
        int blockSize = 512;
        bool isRunning = false;
        juce::AudioIODeviceCallback* callback = nullptr;
    };

    class DeviceType final : public juce::AudioIODeviceType
    {
    public:
        explicit DeviceType (Computer& of) : AudioIODeviceType ("Pretended"), computer (of) {}

        void scanForDevices() override {}
        juce::StringArray getDeviceNames (bool inputs) const override   { return inputs ? computer.inputs : computer.outputs; }
        int getDefaultDeviceIndex (bool) const override                 { return 0; }
        int getIndexOfDevice (juce::AudioIODevice*, bool) const override { return -1; }
        bool hasSeparateInputsAndOutputs() const override               { return true; }

        juce::AudioIODevice* createDevice (const juce::String& output, const juce::String& input) override
        {
            return new Device (computer, output, input);
        }

        using AudioIODeviceType::callDeviceChangeListeners;

    private:
        Computer& computer;
    };

    class Devices final : public juce::AudioDeviceManager
    {
    public:
        explicit Devices (Computer& of) : computer (of) {}

        void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& types) override
        {
            types.add (type = new DeviceType (computer));
        }

        Computer& computer;
        DeviceType* type = nullptr;
    };

    /** The first device manager has JUCE look for MIDI devices, and in a Debug build JUCE then
        complains, once, where Linux has no sequencer. This looks before it, and expects that. */
    struct MidiDevices
    {
        MidiDevices()
        {
            const testing::ExpectJuceAssertions noSequencer;
            juce::MidiInput::getAvailableDevices();
        }
    };

    /** The app from its start to its end, as StandaloneApp.cpp and JUCE's StandalonePluginHolder
        have it. */
    struct App
    {
        App (Computer& computer, juce::PropertySet& settingsToUse, AppInput::Permission permissionNow = AppInput::Permission::given)
            : devices (computer), settings (settingsToUse), permission (permissionNow)
        {
            AppInput::setAside (settings);
            mute = settings.getBoolValue ("shouldMuteInput", true);
            devices.initialise (0, 2, settings.getXmlValue ("audioSetup").get(), true);
            input = std::make_unique<AppInput> (devices, settings, mute, AppInput::Outside
            {
                [this] { return permission; },
                [this] (std::function<void (bool)> toAnswer) { ++timesAsked; answer = std::move (toAnswer); },
                [this] (const juce::String& heading, const juce::String&) { told.add (heading); }
            });
            input->follow();
        }

        ~App()
        {
            input = nullptr;
            settings.setValue ("audioSetup", devices.createStateXml().get());
            settings.setValue ("shouldMuteInput", static_cast<bool> (mute.getValue()));
        }

        /** Without the message loop, which would tell AppInput. */
        void setMuted (bool shouldBeMuted)
        {
            mute = shouldBeMuted;
            input->follow();
        }

        /** In the settings window. */
        void pickOutput (const juce::String& name)
        {
            auto setup = devices.getAudioDeviceSetup();
            setup.outputDeviceName = name;
            REQUIRE (devices.setAudioDeviceSetup (setup, true).isEmpty());
            devices.dispatchPendingMessages();
        }

        void pickInput (const juce::String& name, const juce::String& channels = {})
        {
            auto setup = devices.getAudioDeviceSetup();
            setup.inputDeviceName = name;
            setup.useDefaultInputChannels = channels.isEmpty();

            if (channels.isNotEmpty())
                setup.inputChannels.parseString (channels, 2);

            REQUIRE (devices.setAudioDeviceSetup (setup, true).isEmpty());
            devices.dispatchPendingMessages();
        }

        /** The input that is open and its channels, such as "Built-in 11", or nothing. */
        juce::String heard() const
        {
            const auto setup = devices.getAudioDeviceSetup();
            return setup.inputDeviceName.isEmpty() ? juce::String()
                                                   : setup.inputDeviceName + " " + setup.inputChannels.toString (2);
        }

        juce::String playing() const
        {
            auto* const device = devices.getCurrentAudioDevice();
            return device != nullptr && device->isPlaying() ? devices.getAudioDeviceSetup().outputDeviceName : juce::String();
        }

        bool muted() const { return static_cast<bool> (mute.getValue()); }

        MidiDevices midi; // before the device manager
        Devices devices;
        juce::PropertySet& settings;
        AppInput::Permission permission;
        juce::Value mute;
        std::function<void (bool)> answer;
        int timesAsked = 0;
        juce::StringArray told;
        std::unique_ptr<AppInput> input;
    };
}

TEST_CASE ("The app starts with its output alone, whatever input it had", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;

    {
        App app (computer, settings);
        CHECK (app.muted());
        CHECK (app.playing() == "Speakers");
        CHECK (app.timesAsked == 0);
    }

    // As JUCE's own app saved it, with an input that it would open at once.
    settings.setValue ("audioSetup", R"(<DEVICESETUP deviceType="Pretended" audioOutputDeviceName="Headphones" audioInputDeviceName="Interface" audioDeviceInChans="1100"/>)");

    {
        App app (computer, settings);
        CHECK (app.playing() == "Headphones");
        CHECK (computer.inputsOpened.isEmpty());

        // It is still the one to hear.
        app.setMuted (false);
        CHECK (app.heard() == "Interface 1100");
        CHECK (app.playing() == "Headphones");
    }

    // The mute was off when the app closed.
    App app (computer, settings);
    CHECK (app.heard() == "Interface 1100");
}

TEST_CASE ("The app asks for the microphone once, when its input is switched on", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings, AppInput::Permission::notAsked);
    REQUIRE (app.timesAsked == 0);

    app.setMuted (false);
    app.input->follow();
    CHECK (app.timesAsked == 1);
    CHECK (app.playing() == "Speakers");
    CHECK (computer.inputsOpened.isEmpty());

    SECTION ("and opens the input when it may")
    {
        app.permission = AppInput::Permission::given;
        app.answer (true);
        CHECK (app.heard() == "Built-in 11");
        CHECK (app.playing() == "Speakers");
        CHECK_FALSE (app.muted());
        CHECK (app.told.isEmpty());

        // Asks again only when macOS has been told to forget the answer.
        app.setMuted (true);
        app.setMuted (false);
        CHECK (app.timesAsked == 1);
        app.setMuted (true);
        app.permission = AppInput::Permission::notAsked;
        app.setMuted (false);
        CHECK (app.timesAsked == 2);
    }

    SECTION ("and opens nothing when it was muted again before the answer")
    {
        app.setMuted (true);
        app.permission = AppInput::Permission::given;
        app.answer (true);
        CHECK (computer.inputsOpened.isEmpty());

        app.setMuted (false);
        CHECK (app.heard() == "Built-in 11");
        CHECK (app.timesAsked == 1);
    }

    SECTION ("and mutes it again when it may not")
    {
        app.permission = AppInput::Permission::refused;
        app.answer (false);
        CHECK (app.muted());
        CHECK (app.told == juce::StringArray { "Drenched can't hear your input" });

        // macOS asks only once: from now on the app itself says it.
        app.setMuted (false);
        CHECK (app.muted());
        CHECK (app.told.size() == 2);
        CHECK (app.timesAsked == 1);
        CHECK (computer.inputsOpened.isEmpty());
        CHECK (app.playing() == "Speakers");
    }

    SECTION ("and forgets the answer when it has quit by then")
    {
        const auto answer = app.answer;
        app.input = nullptr;
        answer (true);
        CHECK (computer.inputsOpened.isEmpty());
    }
}

TEST_CASE ("Muting the app's input closes it", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    app.setMuted (false);
    REQUIRE (app.heard() == "Built-in 11");

    app.setMuted (true);
    CHECK (app.heard().isEmpty());
    CHECK (app.playing() == "Speakers");

    // Neither was picked, so both stay whatever the system prefers.
    CHECK (app.devices.createStateXml() == nullptr);

    computer.inputs.insert (0, "Headset");
    app.setMuted (false);
    CHECK (app.heard() == "Headset 11");
}

TEST_CASE ("No input opens when the app's muted input meets a change of devices", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    app.setMuted (false);
    app.pickOutput ("Headphones");
    app.setMuted (true);
    REQUIRE (app.playing() == "Headphones");
    computer.inputsOpened.clear();

    // JUCE looks for another output, and for as many inputs as it was last asked for.
    computer.outputs.removeString ("Headphones");
    app.devices.type->callDeviceChangeListeners();
    CHECK (app.playing() == "Speakers");
    CHECK (computer.inputsOpened.isEmpty());
}

TEST_CASE ("The input picked for the app is the one that opens again", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;

    {
        App app (computer, settings);
        app.setMuted (false);
        app.pickInput ("Interface", "1100");

        app.setMuted (true);
        CHECK (app.heard().isEmpty());
        app.setMuted (false);
        CHECK (app.heard() == "Interface 1100");

        // Also when this wasn't picked again.
        app.setMuted (true);
        app.setMuted (false);
        CHECK (app.heard() == "Interface 1100");
        app.setMuted (true);
    }

    // Kept while it isn't connected.
    computer.inputs.removeString ("Interface");

    {
        App app (computer, settings);
        app.setMuted (false);
        CHECK (app.heard() == "Built-in 11");
        app.setMuted (true);
    }

    computer.inputs.add ("Interface");
    App app (computer, settings);
    app.setMuted (false);
    CHECK (app.heard() == "Interface 1100");
}

TEST_CASE ("An input picked for the app while it is muted is heard once it isn't", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    app.pickInput ("Interface");
    CHECK (app.muted());

    app.setMuted (false);
    CHECK (app.heard() == "Interface 11");
    app.setMuted (true);
    app.setMuted (false);
    CHECK (app.heard() == "Interface 11");
}

TEST_CASE ("Picking no input for the app mutes it, also the next time", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;

    {
        App app (computer, settings);
        app.setMuted (false);
        app.pickInput ({});
        CHECK (app.muted());
    }

    computer.inputsOpened.clear();
    App app (computer, settings);
    CHECK (app.muted());
    CHECK (computer.inputsOpened.isEmpty());
}

TEST_CASE ("The app plays on when there is no input to open", "[appinput]")
{
    Computer computer;
    juce::PropertySet settings;

    SECTION ("because another app has it")
    {
        computer.busy.add ("Built-in");
        App app (computer, settings);
        app.setMuted (false);
        CHECK (app.told == juce::StringArray { "The audio input can't be opened" });
        CHECK (app.muted());
        CHECK (app.heard().isEmpty());
        CHECK (app.playing() == "Speakers");

        computer.busy.clear();
        app.setMuted (false);
        CHECK (app.heard() == "Built-in 11");
    }

    SECTION ("because the computer has none")
    {
        computer.inputs.clear();
        App app (computer, settings);
        app.setMuted (false);
        CHECK (app.told == juce::StringArray { "There is no audio input" });
        CHECK (app.muted());
        CHECK (app.playing() == "Speakers");
    }
}

TEST_CASE ("The app's mute switch alone opens and closes its input", "[appinput][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();

    Computer computer;
    juce::PropertySet settings;
    App app (computer, settings);

    app.mute = false;
    CHECK (testing::pumpUntil ([&] { return app.heard() == "Built-in 11"; }));

    app.mute = true;
    CHECK (testing::pumpUntil ([&] { return app.heard().isEmpty(); }));
    CHECK (app.playing() == "Speakers");
}
