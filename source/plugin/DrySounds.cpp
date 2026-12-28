#include "DrySounds.h"
#include "Content.h"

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

    const auto file = content::find (id + ".flac");

    if (file.data == nullptr)
        return nullptr;

    juce::FlacAudioFormat flac;
    const std::unique_ptr<juce::AudioFormatReader> reader (
        flac.createReaderFor (new juce::MemoryInputStream (file.data, static_cast<size_t> (file.size), false), true));

    if (reader == nullptr)
        return nullptr;

    juce::AudioBuffer<float> audio (1, static_cast<int> (reader->lengthInSamples));
    reader->read (&audio, 0, audio.getNumSamples(), 0, true, false);

    const auto* samples = audio.getReadPointer (0);
    auto resampled = resampleChannels ({ std::vector<float> (samples, samples + audio.getNumSamples()) }, reader->sampleRate, sampleRate);
    return std::make_shared<const std::vector<float>> (std::move (resampled.front()));
}

} // namespace drenched
