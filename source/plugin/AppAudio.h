#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_data_structures/juce_data_structures.h>

#include <functional>
#include <optional>

namespace drenched
{

/** What the standalone app plays through, and what it hears.

    JUCE's AudioDeviceManager opens the devices, and this chooses them. It keeps what the person
    picked apart from what is open, for JUCE's own app falls short in three ways:

    - What they didn't pick should be the system's own, also when that changes. JUCE doesn't
      notice on a Mac that headphones have taken over from the speakers, and falls silent when
      the output it chose by itself is unplugged.
    - A device they picked should be used again once it is back.
    - The input should be open only while it is heard. macOS asks about the microphone as soon as
      an input opens, and Bluetooth headphones lose sound quality for as long as theirs is. So
      the app starts with its output alone, and opens the input when that is switched on.

    Everything here happens on the message thread. */
class AppAudio final : private juce::ChangeListener,
                       private juce::Timer
{
public:
    enum class Permission { given, refused, notAsked };

    /** What it needs from the system and the window. */
    struct Outside
    {
        /** Whether the system lets the app hear its inputs. */
        std::function<Permission()> permission;

        /** Has the system ask the person, and hands on the answer, on the message thread. */
        std::function<void (std::function<void (bool given)>)> ask;

        /** Something in state() may be different now. */
        std::function<void()> changed;
    };

    /** Takes the devices that JUCE's own app saved out of its settings, before a device manager
        opens them, and keeps them as the person's picks. */
    static void takeOver (juce::PropertySet& settings);

    /** For a device manager with nothing open. mute is the switch that silences the input. */
    AppAudio (juce::AudioDeviceManager&, juce::PropertySet& settings, const juce::Value& mute, Outside);
    ~AppAudio() override;

    /** Opens what the app should play through and hear now, if that isn't open already. */
    void follow();

    bool isOn() const { return ! static_cast<bool> (mute.getValue()); }

    /** Switches the input on or off. */
    void switchInput (bool on);

    /** Picks a "driver", "output", "outputChannels", "input", "inputChannels", "rate" or
        "buffer": one that state() offers, or none ("" or 0) for the system's own. */
    void pick (const juce::String& what, const juce::var& choice);

    /** Has the system say again which devices there are. */
    void look();

    /** How loud the input is, from 0 to 1. */
    float level() const { return isHearing() ? static_cast<float> (meter->getCurrentLevel()) : 0.0f; }

    /** The person has read the message. */
    void seen();

    /** What the window shows, and with choices what there is to pick from. */
    juce::var state (bool choices) const;

private:
    /** What to open. Without an input, JUCE finds one; without a rate or buffer, it is the device's own. */
    struct Choice
    {
        juce::String driver, output, outputChannels, input, inputChannels;
        juce::String systemInput; // to notice another one, when the person picked none
        double rate = 0.0;
        int buffer = 0;
        bool hears = false;

        bool operator== (const Choice&) const = default;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override { follow(); outside.changed(); }
    void timerCallback() override                                   { follow(); outside.changed(); }

    bool mayHear();
    void ask();
    void refuse();
    Choice choose (bool hears) const;
    void open (const Choice&);
    juce::String start (const Choice&);
    void say (const juce::String& heading, const juce::String& text);

    bool isOpen() const { return devices.getCurrentAudioDevice() != nullptr; }
    bool isHearing() const { return isOpen() && devices.getAudioDeviceSetup().inputDeviceName.isNotEmpty(); }

    juce::AudioIODeviceType* driver() const;
    juce::StringArray names (bool inputs) const;
    juce::String systemsOwn (bool input) const;
    juce::String picked (const char* key) const { return settings.getValue (key); }

    juce::AudioDeviceManager& devices;
    juce::PropertySet& settings;
    juce::Value mute;
    Outside outside;
    const juce::AudioDeviceManager::LevelMeter::Ptr meter { devices.getInputLevelGetter() };

    std::optional<Choice> asked; // the last to be opened
    juce::StringArray namesThen; // and the devices there were
    bool opened = false;         // and whether it did: if it isn't open now, the system took it away
    juce::String unusable;       // the picked output, once it has refused to open
    juce::String heading, text;  // what the person should know
    bool asking = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (AppAudio)
    JUCE_DECLARE_NON_COPYABLE (AppAudio)
};

} // namespace drenched
