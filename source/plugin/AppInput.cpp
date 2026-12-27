#include "AppInput.h"

#include <utility>

namespace drenched
{

namespace
{
    constexpr int numInputs = 2, numOutputs = 2;

    /** Where JUCE's app keeps the devices the person picked, and the parts of that about the input. */
    constexpr auto setupKey = "audioSetup";
    constexpr auto setupInput = "audioInputDeviceName";
    constexpr auto setupInputChannels = "audioDeviceInChans";

    /** Where this keeps the input the person picked, while it isn't open. */
    constexpr auto inputKey = "inputDevice";
    constexpr auto inputChannelsKey = "inputChannels";
}

void AppInput::setAside (juce::PropertySet& settings)
{
    const auto setup = settings.getXmlValue (setupKey);

    if (setup == nullptr)
        return;

    if (const auto input = setup->getStringAttribute (setupInput); input.isNotEmpty())
    {
        settings.setValue (inputKey, input);
        settings.setValue (inputChannelsKey, setup->getStringAttribute (setupInputChannels));
    }

    setup->removeAttribute (setupInput);
    setup->removeAttribute (setupInputChannels);
    settings.setValue (setupKey, setup.get());
}

AppInput::AppInput (juce::AudioDeviceManager& devicesToUse, juce::PropertySet& settingsToUse, const juce::Value& muteToFollow, Outside outsideToUse)
    : devices (devicesToUse),
      settings (settingsToUse),
      mute (muteToFollow),
      outside (std::move (outsideToUse))
{
    mute.addListener (this);
    devices.addChangeListener (this);
}

AppInput::~AppInput()
{
    devices.removeChangeListener (this);
    mute.removeListener (this);
}

void AppInput::follow()
{
    if (isMuted())
        return close();

    switch (outside.permission())
    {
        case Permission::given:     return open();
        case Permission::notAsked:  return ask();
        case Permission::refused:   return refuse();
    }
}

void AppInput::ask()
{
    if (std::exchange (asking, true))
        return;

    outside.ask ([self = juce::WeakReference<AppInput> (this)] (bool given)
    {
        if (self == nullptr)
            return;

        self->asking = false;

        // The switch may have moved back while the person thought.
        if (self->isMuted())
            return;

        if (given)
            self->open();
        else
            self->refuse();
    });
}

void AppInput::refuse()
{
    giveUp ("Drenched can't hear your input",
            "macOS doesn't let Drenched use the microphone, and to macOS every audio input is one.\n\n"
            "Switch Drenched on in System Settings > Privacy & Security > Microphone, then switch "
            "Mute audio input off again.");
}

void AppInput::open()
{
    const auto before = devices.getAudioDeviceSetup();

    // Picked, with its channels, in the settings window.
    if (before.inputDeviceName.isNotEmpty() && ! before.inputChannels.isZero())
    {
        opened = true;
        return;
    }

    // Not setAudioDeviceSetup(), because this has JUCE choose an input that works with the
    // output when the person never picked one, and keeps how many channels to open when the
    // devices change.
    const auto wanted = withInput (before);
    const auto error = devices.initialise (numInputs, numOutputs, nullptr, false, {}, &wanted);

    if (error.isEmpty() && devices.getAudioDeviceSetup().inputDeviceName.isNotEmpty())
    {
        opened = true;
        return;
    }

    playAlone (before);

    if (error.isEmpty())
        return giveUp ("There is no audio input", "Connect a microphone or an audio interface, then switch Mute audio input off again.");

    giveUp ("The audio input can't be opened",
            error.trim() + "\n\nPick another one in Options > Audio/MIDI Settings, then switch Mute audio input off again.");
}

AppInput::Setup AppInput::withInput (Setup setup) const
{
    setup.useDefaultInputChannels = true;

    if (auto* const type = devices.getCurrentDeviceTypeObject(); type != nullptr && setup.inputDeviceName.isEmpty())
    {
        type->scanForDevices();

        // One that isn't connected now is kept for when it is.
        if (const auto picked = settings.getValue (inputKey); type->getDeviceNames (true).contains (picked))
        {
            setup.inputDeviceName = picked;
            setup.inputChannels.parseString (settings.getValue (inputChannelsKey), 2);
            setup.useDefaultInputChannels = setup.inputChannels.isZero();
        }
    }

    // Set also when they are the default ones, or JUCE would find nothing to change in the setup
    // of an input that was picked while muted, which it opened without any.
    if (setup.useDefaultInputChannels)
        setup.inputChannels.setRange (0, numInputs, true);

    return setup;
}

/** With no input left (the person picked none in the settings window, or the last one was
    unplugged) the switch says so too, or the app would open one again when it next starts. */
void AppInput::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (opened && devices.getAudioDeviceSetup().inputDeviceName.isEmpty())
        mute = true;
}

void AppInput::close()
{
    const auto now = devices.getAudioDeviceSetup();

    if (! std::exchange (opened, false) && now.inputDeviceName.isEmpty())
        return;

    rememberIfPicked (now);
    playAlone (now);
}

void AppInput::rememberIfPicked (const Setup& now)
{
    // An input JUCE chose isn't kept, so that next time it is again the one the system prefers.
    const auto picks = devices.createStateXml();

    if (picks == nullptr || now.inputDeviceName.isEmpty() || picks->getStringAttribute (setupInput) != now.inputDeviceName)
        return;

    settings.setValue (inputKey, now.inputDeviceName);
    settings.setValue (inputChannelsKey, now.useDefaultInputChannels ? juce::String() : now.inputChannels.toString (2));
}

/** The output of this setup, and no input: nor one when the devices change, which JUCE answers by
    opening as many channels as were asked for last. */
void AppInput::playAlone (Setup setup)
{
    setup.inputDeviceName.clear();
    setup.inputChannels.clear();
    setup.useDefaultInputChannels = false;

    // Only an output the person picked is kept as one.
    const auto picked = devices.createStateXml() != nullptr;

    if (devices.setAudioDeviceSetup (setup, picked).isNotEmpty())
        devices.initialise (0, numOutputs, nullptr, false);
}

void AppInput::giveUp (const juce::String& heading, const juce::String& message)
{
    mute = true;
    outside.tell (heading, message);
}

} // namespace drenched
