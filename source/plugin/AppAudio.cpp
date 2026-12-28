#include "AppAudio.h"

#include <cmath>
#include <utility>

namespace drenched
{

namespace
{
    constexpr int numInputs = 2, numOutputs = 2;

    /** Where the app's settings keep what the person picked. What isn't there is the system's own. */
    namespace Picks
    {
        constexpr auto driver = "audioDriver";
        constexpr auto output = "audioOutput";
        constexpr auto outputChannels = "audioOutputChannels"; // "2:2" is two of them, after the first two
        constexpr auto input = "audioInput";
        constexpr auto inputChannels = "audioInputChannels";
        constexpr auto rate = "audioRate";
        constexpr auto buffer = "audioBuffer";
    }

    juce::String channelsText (int first, int count)
    {
        return juce::String (first) + ":" + juce::String (count);
    }

    /** The channels as JUCE takes them, none if the text says none. */
    juce::BigInteger channelsFrom (const juce::String& text)
    {
        juce::BigInteger channels;
        const auto first = text.upToFirstOccurrenceOf (":", false, false).getIntValue();
        const auto count = text.fromFirstOccurrenceOf (":", false, false).getIntValue();

        if (first >= 0 && first < 1024 && (count == 1 || count == 2))
            channels.setRange (first, count, true);

        return channels;
    }

    /** "Output 1" and "Output 2" together: "Output 1 + 2". */
    juce::String pairName (const juce::String& a, const juce::String& b)
    {
        int shared = 0;

        for (int i = 0; i < juce::jmin (a.length(), b.length()) && a[i] == b[i]; ++i)
            if (a[i] == ' ')
                shared = i + 1;

        return a + " + " + b.substring (shared);
    }

    juce::var option (const juce::String& value, const juce::String& name)
    {
        auto* const object = new juce::DynamicObject();
        object->setProperty ("v", value);
        object->setProperty ("name", name);
        return object;
    }

    /** The pairs these channels make, and each by itself, to pick from. */
    juce::Array<juce::var> channelOptions (const juce::StringArray& names, bool alsoSingle)
    {
        juce::Array<juce::var> options;

        for (int i = 0; i + 1 < names.size(); i += 2)
            options.add (option (channelsText (i, 2), pairName (names[i], names[i + 1])));

        if (alsoSingle || options.isEmpty())
            for (int i = 0; i < names.size(); ++i)
                options.add (option (channelsText (i, 1), names[i]));

        return options;
    }

    template <typename Value>
    juce::Array<juce::var> toVars (const Value& values)
    {
        juce::Array<juce::var> vars;

        for (const auto& value : values)
            vars.add (value);

        return vars;
    }
}

void AppAudio::takeOver (juce::PropertySet& settings)
{
    constexpr auto setupKey = "audioSetup";
    const auto saved = settings.getXmlValue (setupKey);
    settings.removeValue (setupKey);

    if (saved == nullptr)
        return;

    const auto keep = [&settings] (const char* pick, const juce::String& value)
    {
        if (value.isNotEmpty())
            settings.setValue (pick, value);
    };

    // JUCE writes a bit for each channel, and nothing for the first two.
    const auto channels = [&saved] (const char* attribute) -> juce::String
    {
        juce::BigInteger bits;
        bits.parseString (saved->getStringAttribute (attribute), 2);
        return bits.isZero() ? juce::String() : channelsText (bits.findNextSetBit (0), juce::jmin (2, bits.countNumberOfSetBits()));
    };

    keep (Picks::driver, saved->getStringAttribute ("deviceType"));
    keep (Picks::output, saved->getStringAttribute ("audioOutputDeviceName"));
    keep (Picks::outputChannels, channels ("audioDeviceOutChans"));
    keep (Picks::input, saved->getStringAttribute ("audioInputDeviceName"));
    keep (Picks::inputChannels, channels ("audioDeviceInChans"));
    keep (Picks::rate, saved->getStringAttribute ("audioDeviceRate"));
    keep (Picks::buffer, saved->getStringAttribute ("audioDeviceBufferSize"));
}

AppAudio::AppAudio (juce::AudioDeviceManager& devicesToUse, juce::PropertySet& settingsToUse, const juce::Value& muteToUse, Outside outsideToUse)
    : devices (devicesToUse),
      settings (settingsToUse),
      mute (muteToUse),
      outside (std::move (outsideToUse))
{
    devices.addChangeListener (this);

    // Not every system says when its own output has become another.
    startTimer (1000);
}

AppAudio::~AppAudio()
{
    devices.removeChangeListener (this);
}

void AppAudio::follow()
{
    auto there = names (false);

    if (! there.contains (unusable))
        unusable.clear();

    there.addArray (names (true));
    const auto choice = choose (mayHear());

    // What didn't open is tried again only when there are other devices, or another choice.
    if (asked == choice && (isOpen() || (! opened && there == namesThen)))
        return;

    asked = choice;
    namesThen = there;
    open (choice);
    opened = isOpen();
}

bool AppAudio::mayHear()
{
    if (! isOn())
        return false;

    if (outside.permission() == Permission::notAsked)
        ask();

    if (outside.permission() == Permission::refused)
        refuse();

    return isOn() && outside.permission() == Permission::given;
}

void AppAudio::ask()
{
    if (std::exchange (asking, true))
        return;

    outside.ask ([self = juce::WeakReference<AppAudio> (this)] (bool given)
    {
        if (self == nullptr)
            return;

        self->asking = false;

        // The switch may have moved back while the person thought.
        if (! given && self->isOn())
            self->refuse();

        self->follow();
        self->outside.changed();
    });
}

void AppAudio::refuse()
{
    mute = true;
    say ("Drenched can't hear your input",
         "macOS doesn't let Drenched use the microphone, and to macOS every audio input is one. Switch Drenched on in "
         "System Settings > Privacy & Security > Microphone, then switch the input on again.");
}

juce::AudioIODeviceType* AppAudio::driver() const
{
    for (auto* type : devices.getAvailableDeviceTypes())
        if (type->getTypeName() == picked (Picks::driver))
            return type;

    return devices.getCurrentDeviceTypeObject();
}

juce::StringArray AppAudio::names (bool inputs) const
{
    auto* const type = driver();
    return type != nullptr ? type->getDeviceNames (inputs) : juce::StringArray();
}

juce::String AppAudio::systemsOwn (bool input) const
{
    auto* const type = driver();
    return type != nullptr ? type->getDeviceNames (input)[type->getDefaultDeviceIndex (input)] : juce::String();
}

AppAudio::Choice AppAudio::choose (bool hears) const
{
    Choice choice;
    choice.hears = hears;
    choice.driver = driver() != nullptr ? driver()->getTypeName() : juce::String();
    choice.rate = picked (Picks::rate).getDoubleValue();
    choice.buffer = picked (Picks::buffer).getIntValue();
    choice.output = systemsOwn (false);

    // One that isn't connected now is kept for when it is.
    if (const auto output = picked (Picks::output); output != unusable && names (false).contains (output))
    {
        choice.output = output;
        choice.outputChannels = picked (Picks::outputChannels);
    }

    if (! hears)
        return choice;

    if (const auto input = picked (Picks::input); names (true).contains (input))
    {
        choice.input = input;
        choice.inputChannels = picked (Picks::inputChannels);
    }
    else
    {
        choice.systemInput = systemsOwn (true);
    }

    return choice;
}

void AppAudio::open (const Choice& choice)
{
    auto error = start (choice);

    if (error.isEmpty() && (isHearing() || ! choice.hears))
        return;

    if (choice.hears)
    {
        const auto withInput = error;
        asked = choose (false);
        error = start (*asked);

        if (error.isEmpty())
        {
            mute = true;

            if (withInput.isEmpty())
                say ("There is no audio input", "Connect a microphone or an audio interface, then switch the input on again.");
            else
                say ("The audio input can't be opened", withInput + "\n\nPick another one here, then switch the input on again.");

            return;
        }

        asked = choice;
    }

    if (const auto instead = systemsOwn (false); choice.output != instead)
    {
        unusable = choice.output;
        say (choice.output + " can't be opened", error + "\n\nDrenched plays through " + instead + " instead.");
        return follow();
    }

    say ("The audio output can't be opened", error + "\n\nPick another one here.");
}

/** Opens these devices, and says why if it can't. */
juce::String AppAudio::start (const Choice& choice)
{
    if (choice.driver != devices.getCurrentAudioDeviceType())
    {
        // With a device open, JUCE would wait a second and a half for the system to settle.
        devices.closeAudioDevice();
        devices.setCurrentAudioDeviceType (choice.driver, false);
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    setup.outputDeviceName = choice.output;
    setup.inputDeviceName = choice.input;
    setup.sampleRate = choice.rate;
    setup.bufferSize = choice.buffer;
    setup.outputChannels = channelsFrom (choice.outputChannels);
    setup.inputChannels = channelsFrom (choice.inputChannels);
    setup.useDefaultOutputChannels = setup.outputChannels.isZero();
    setup.useDefaultInputChannels = setup.inputChannels.isZero();

    // Without an input's name, JUCE finds one that works with this output.
    const auto error = devices.initialise (choice.hears ? numInputs : 0, numOutputs, nullptr, false, {}, &setup).trim();

    // A device can have fewer channels than when some were picked, and would be open and silent.
    const auto now = devices.getAudioDeviceSetup();
    const auto noneLeft = [] (const juce::BigInteger& wanted, const juce::BigInteger& open) { return ! wanted.isZero() && open.isZero(); };

    if (error.isEmpty() && isOpen() && (noneLeft (setup.outputChannels, now.outputChannels) || noneLeft (setup.inputChannels, now.inputChannels)))
    {
        auto withFirst = choice;
        withFirst.outputChannels = withFirst.inputChannels = juce::String();
        return start (withFirst);
    }

    return error;
}

void AppAudio::switchInput (bool on)
{
    if (on == isOn())
        return;

    mute = ! on;
    seen();
    follow();
    outside.changed();
}

void AppAudio::pick (const juce::String& what, const juce::var& choice)
{
    const auto keep = [this] (const char* key, const juce::String& value)
    {
        if (value.isEmpty())
            settings.removeValue (key);
        else
            settings.setValue (key, value);
    };

    const auto now = devices.getAudioDeviceSetup();

    if (what == "driver")
    {
        keep (Picks::driver, choice.toString());
    }
    else if (what == "output" || what == "input")
    {
        keep (what == "output" ? Picks::output : Picks::input, choice.toString());
        keep (what == "output" ? Picks::outputChannels : Picks::inputChannels, {});
    }
    else if (what == "outputChannels" && ! channelsFrom (choice.toString()).isZero())
    {
        // They are this device's, so it is picked with them.
        keep (Picks::output, now.outputDeviceName);
        keep (Picks::outputChannels, choice.toString());
    }
    else if (what == "inputChannels" && ! channelsFrom (choice.toString()).isZero())
    {
        keep (Picks::input, now.inputDeviceName);
        keep (Picks::inputChannels, choice.toString());
    }
    else if (what == "rate" || what == "buffer")
    {
        const auto value = static_cast<double> (choice);
        keep (what == "rate" ? Picks::rate : Picks::buffer, std::isfinite (value) && value > 0.0 ? choice.toString() : juce::String());
    }

    seen();
    unusable.clear();
    asked.reset();
    follow();
    outside.changed();
}

void AppAudio::look()
{
    if (auto* const type = driver())
        type->scanForDevices();

    follow();
    outside.changed();
}

void AppAudio::say (const juce::String& newHeading, const juce::String& newText)
{
    heading = newHeading;
    text = newText;
}

void AppAudio::seen()
{
    say ({}, {});
}

juce::var AppAudio::state (bool choices) const
{
    auto* const object = new juce::DynamicObject();
    const juce::var result (object);
    auto* const device = devices.getCurrentAudioDevice();
    const auto setup = device != nullptr ? devices.getAudioDeviceSetup() : juce::AudioDeviceManager::AudioDeviceSetup();
    const auto next = choose (true); // what would open with the input on

    object->setProperty ("input", asking ? "asking" : isOn() ? "on" : "off");
    object->setProperty ("heard", setup.inputDeviceName);
    object->setProperty ("microphone", setup.inputDeviceName.isNotEmpty() ? setup.inputDeviceName : next.input + next.systemInput);
    object->setProperty ("output", setup.outputDeviceName);
    object->setProperty ("rate", setup.sampleRate);
    object->setProperty ("buffer", setup.bufferSize);

    if (heading.isNotEmpty())
    {
        auto* const message = new juce::DynamicObject();
        message->setProperty ("title", heading);
        message->setProperty ("text", text);
        object->setProperty ("message", message);
    }

    if (! choices)
        return result;

    auto* const offered = new juce::DynamicObject();
    object->setProperty ("audio", offered);

    juce::StringArray drivers;

    for (const auto* type : devices.getAvailableDeviceTypes())
        if (type == driver() || ! (type->getDeviceNames (false).isEmpty() && type->getDeviceNames (true).isEmpty()))
            drivers.add (type->getTypeName());

    offered->setProperty ("drivers", toVars (drivers));
    offered->setProperty ("driver", driver() != nullptr ? driver()->getTypeName() : juce::String());

    for (const auto isInput : { false, true })
    {
        const juce::String side (isInput ? "input" : "output");
        const auto channelNames = device == nullptr ? juce::StringArray() : isInput ? device->getInputChannelNames() : device->getOutputChannelNames();
        const auto open = isInput ? setup.inputChannels : setup.outputChannels;

        offered->setProperty (side + "s", toVars (names (isInput)));
        offered->setProperty (side, picked (isInput ? Picks::input : Picks::output));
        offered->setProperty (side + "System", systemsOwn (isInput));
        offered->setProperty (side + "Options", channelOptions (channelNames, isInput));
        offered->setProperty (side + "Channels", open.isZero() ? juce::String()
                                                               : channelsText (open.findNextSetBit (0), juce::jmin (2, open.countNumberOfSetBits())));
    }

    offered->setProperty ("rates", toVars (device != nullptr ? device->getAvailableSampleRates() : juce::Array<double>()));
    offered->setProperty ("rate", picked (Picks::rate).getDoubleValue());
    offered->setProperty ("buffers", toVars (device != nullptr ? device->getAvailableBufferSizes() : juce::Array<int>()));
    offered->setProperty ("buffer", picked (Picks::buffer).getIntValue());
    return result;
}

} // namespace drenched
