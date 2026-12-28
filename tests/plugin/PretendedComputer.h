#pragma once

#include "PluginTestHelpers.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <utility>
#include <vector>

/*  A computer that is only pretended, for the tests of the standalone app: its audio devices open
    at once and make no sound, and it writes down what is opened. */

namespace testing
{
struct Computer
{
    juce::StringArray outputs { "Speakers", "Headphones", "Interface" };
    juce::StringArray inputs { "Built-in", "Interface" };
    juce::String ownOutput { "Speakers" }, ownInput { "Built-in" }; // the system's own
    juce::StringArray busy, opened, inputsOpened;
    int interfaceChannels = 4;
    bool secondDriverHasDevices = true;
    int timesLooked = 0; // for devices that have come or gone
};

class Device final : public juce::AudioIODevice
{
public:
    Device (Computer& of, const juce::String& driver, const juce::String& out, const juce::String& in)
        : AudioIODevice (out.isNotEmpty() ? out : in, driver), computer (of), output (out), input (in)
    {
    }

    ~Device() override { close(); }

    juce::StringArray getOutputChannelNames() override      { return channels (output, "Output "); }
    juce::StringArray getInputChannelNames() override       { return channels (input, "Mic "); }
    juce::Array<double> getAvailableSampleRates() override  { return { 44100.0, 48000.0, 96000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override     { return { 128, 256, 512 }; }
    int getDefaultBufferSize() override                     { return 512; }

    juce::String open (const juce::BigInteger& in, const juce::BigInteger& out, double rate, int size) override
    {
        close();

        for (const auto& used : { output, input })
            if (used.isNotEmpty())
            {
                computer.opened.add (used);

                if (computer.busy.contains (used))
                    return "Another app is using it";
            }

        if (input.isNotEmpty())
            computer.inputsOpened.add (input);

        activeOut = there (out, getOutputChannelNames());
        activeIn = there (in, getInputChannelNames());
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

    /** Plays one block, in which every open input is at this level. */
    void play (float level)
    {
        const std::vector<float> heard (static_cast<size_t> (blockSize), level);
        std::vector<float> played (heard.size());
        const float* const ins[] { heard.data(), heard.data() };
        float* const outs[] { played.data(), played.data() };

        if (callback != nullptr)
            callback->audioDeviceIOCallbackWithContext (ins, juce::jmin (2, activeIn.countNumberOfSetBits()), outs, 2, blockSize, {});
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
    juce::StringArray channels (const juce::String& device, const juce::String& kind) const
    {
        juce::StringArray names;

        for (int i = 1; i <= (device.isEmpty() ? 0 : device == "Interface" ? computer.interfaceChannels : 2); ++i)
            names.add (kind + juce::String (i));

        return names;
    }

    static juce::BigInteger there (juce::BigInteger wanted, const juce::StringArray& names)
    {
        wanted.setRange (names.size(), 64, false);
        return wanted;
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
    DeviceType (Computer& of, const juce::String& name) : AudioIODeviceType (name), computer (of) {}

    void scanForDevices() override                                    { ++computer.timesLooked; }

    juce::StringArray getDeviceNames (bool inputs) const override
    {
        if (getTypeName() == "Pretended faster" && ! computer.secondDriverHasDevices)
            return {};

        return inputs ? computer.inputs : computer.outputs;
    }

    int getIndexOfDevice (juce::AudioIODevice*, bool) const override  { return -1; }
    bool hasSeparateInputsAndOutputs() const override                 { return true; }

    int getDefaultDeviceIndex (bool input) const override
    {
        return juce::jmax (0, input ? computer.inputs.indexOf (computer.ownInput) : computer.outputs.indexOf (computer.ownOutput));
    }

    juce::AudioIODevice* createDevice (const juce::String& output, const juce::String& input) override
    {
        return new Device (computer, getTypeName(), output, input);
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
        types.add (type = new DeviceType (computer, "Pretended"));
        types.add (new DeviceType (computer, "Pretended faster"));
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

} // namespace testing
