#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

/*  A plugin with a single setting, for the tests of the standalone app's session and window. */

namespace testing
{

class PretendedPlugin final : public juce::AudioProcessor
{
public:
    explicit PretendedPlugin (int startsWith = 0, juce::String savesAs = "PRETENDED") : setting (startsWith), tag (std::move (savesAs)) {}

    void getStateInformation (juce::MemoryBlock& saved) override
    {
        juce::XmlElement xml (tag);
        xml.setAttribute ("setting", setting);
        copyXmlToBinary (xml, saved);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (const auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (tag))
            setting = xml->getIntAttribute ("setting");
    }

    const juce::String getName() const override                       { return "Pretended"; }
    void prepareToPlay (double, int) override                         {}
    void releaseResources() override                                  {}
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override                      { return 0.0; }
    bool acceptsMidi() const override                                 { return false; }
    bool producesMidi() const override                                { return false; }
    juce::AudioProcessorEditor* createEditor() override               { return new Editor (*this); }
    bool hasEditor() const override                                   { return true; }
    int getNumPrograms() override                                     { return 1; }
    int getCurrentProgram() override                                  { return 0; }
    void setCurrentProgram (int) override                             {}
    const juce::String getProgramName (int) override                  { return {}; }
    void changeProgramName (int, const juce::String&) override        {}

    int setting;

private:
    struct Editor final : juce::AudioProcessorEditor
    {
        explicit Editor (juce::AudioProcessor& p) : AudioProcessorEditor (p)
        {
            setResizable (true, false);
            setResizeLimits (150, 100, 6000, 4000);
            getConstrainer()->setFixedAspectRatio (1.5);
            setSize (300, 200);
            setWantsKeyboardFocus (true); // as Drenched's does in the app
        }
    };

    const juce::String tag;
};

} // namespace testing
