#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_data_structures/juce_data_structures.h>

#include <functional>

namespace drenched
{

/** The standalone app's audio input, open only while it is heard.

    JUCE's app opens the input as it starts, muted or not, and that costs the person something
    either way. macOS asks about the microphone there and then, and holds the app, which has no
    window yet, until that is answered. Bluetooth headphones lose sound quality for as long as
    their microphone is open. So this app starts with its output alone (see setAside()), opens
    the input when Mute audio input is switched off, and closes it when that is switched on.

    Everything here happens on the message thread. */
class AppInput final : private juce::Value::Listener,
                       private juce::ChangeListener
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

        /** Tells the person why there is no input. */
        std::function<void (const juce::String& heading, const juce::String& message)> tell;
    };

    /** Takes the input out of the audio setup JUCE saved, before a device manager reads it, and
        keeps which one it was. */
    static void setAside (juce::PropertySet& settings);

    /** For a device manager that has started with no inputs. Call follow() once the window shows. */
    AppInput (juce::AudioDeviceManager& devices, juce::PropertySet& settings, const juce::Value& mute, Outside outside);
    ~AppInput() override;

    /** Opens or closes the input, as the mute switch now says. */
    void follow();

private:
    using Setup = juce::AudioDeviceManager::AudioDeviceSetup;

    void valueChanged (juce::Value&) override { follow(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    bool isMuted() const { return static_cast<bool> (mute.getValue()); }

    void ask();
    void refuse();
    void open();
    void close();
    void playAlone (Setup);
    void giveUp (const juce::String& heading, const juce::String& message);
    void rememberIfPicked (const Setup&);
    Setup withInput (Setup) const;

    juce::AudioDeviceManager& devices;
    juce::PropertySet& settings;
    juce::Value mute;
    Outside outside;
    bool asking = false, opened = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (AppInput)
    JUCE_DECLARE_NON_COPYABLE (AppInput)
};

} // namespace drenched
