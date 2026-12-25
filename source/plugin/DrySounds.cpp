#include "DrySounds.h"

#include <DrenchedLibrary.h>

#include <drenched/RecordedResponse.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>
#include <utility>
#include <vector>

namespace drenched
{

TestSound::Recording drySounds::at (const juce::String& id, double sampleRate)
{
    if (! exists (id))
        return nullptr;

    for (int i = 0; i < DrenchedLibrary::namedResourceListSize; ++i)
    {
        if (id + ".flac" != DrenchedLibrary::originalFilenames[i])
            continue;

        int size = 0;
        const auto* data = DrenchedLibrary::getNamedResource (DrenchedLibrary::namedResourceList[i], size);
        juce::FlacAudioFormat flac;
        const std::unique_ptr<juce::AudioFormatReader> reader (
            flac.createReaderFor (new juce::MemoryInputStream (data, static_cast<size_t> (size), false), true));

        if (reader == nullptr)
            return nullptr;

        juce::AudioBuffer<float> audio (1, static_cast<int> (reader->lengthInSamples));
        reader->read (&audio, 0, audio.getNumSamples(), 0, true, false);

        const auto* samples = audio.getReadPointer (0);
        auto resampled = resampleChannels ({ std::vector<float> (samples, samples + audio.getNumSamples()) }, reader->sampleRate, sampleRate);
        return std::make_shared<const std::vector<float>> (std::move (resampled.front()));
    }

    return nullptr;
}

} // namespace drenched
