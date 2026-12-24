#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <memory>
#include <optional>
#include <vector>

namespace drenched
{

class DrenchedProcessor;

/** The reverb as it is set now, played into an impulse response file for another
    convolution reverb, a sampler or someone without Drenched.

    A second processor, in no host, takes the settings and plays an impulse as an offline
    bounce does, so the file holds what the plugin plays: decay, EQ, mics and all. Only the
    reverberation is wanted, so Mix is all wet and Output 0 dB, and what an impulse response
    can't hold (Freeze, Ducking, Bypass) is off. Movement is caught as it is at one moment.

    Made and destroyed on the message thread; render() runs on any one thread but the
    audio thread, while this object lasts. */
class ExportedIr
{
public:
    /** stereo: two channels, left and right, both inputs fed at once, which every tool
        reads. trueStereo: four, left to left, left to right, right to left, right to right. */
    enum class Kind { stereo, trueStereo };

    ExportedIr (DrenchedProcessor& source, Kind kind);
    ~ExportedIr();

    /** Plays it. Empty if `stop` was set, or if nothing was heard. */
    std::vector<std::vector<float>> render (const std::atomic<bool>& stop);

    double sampleRate() const noexcept { return rate; }

    /** The most a file holds, as other tools (and Drenched) read no more. */
    static constexpr double longestSeconds = 30.0;

private:
    struct Tempo final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override;
        double bpm = 0.0;
    };

    Tempo tempo; // before the processor, which points to it
    std::unique_ptr<DrenchedProcessor> twin;
    const Kind kind;
    double rate = 48000.0;
};

/** Who must be credited when a reverb with these settings is passed on: the recordings of
    the space and, while Morph is up, of the morph space. {} when none is a recording that
    came with Drenched. Message thread. */
juce::String creditFor (DrenchedProcessor& source);

} // namespace drenched
