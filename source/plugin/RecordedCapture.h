#pragma once

#include <drenched/RecordedSweep.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>

namespace drenched
{

/** Capturing a space where Drenched isn't: the sweep to take there, and what to make of the
    recording that comes back. */
namespace recordedCapture
{
    /** Keeps the sweep to play there in folder, as a WAV file named for its settings. {} with
        error set when it can't be written. */
    juce::File saveSweep (const SweepFile& sweep, const juce::File& folder, juce::String& error);

    struct Result
    {
        /** The space, as an impulse response that loads like any other; {} when it was
            stopped or there is an error. More than two microphones that heard a speaker on
            each side make a set of two files (see SplitFiles.h), "Nave {L,R}.wav". */
        juce::File file;

        juce::String remark; // what could be better about it
        juce::String error;
    };

    /** Works out the space from a recording of the sweep played there, or of a hand clap, and
        saves it in folder under the recording's name. One dropped on the interface gives no
        path: `dropped` is then its bytes, and `recording` only names it. `goOn` is told how
        far it has come, from 0 to 1, and answers whether to go on. Takes a while: not on the
        message thread. Throws std::bad_alloc when there isn't the memory. */
    Result workOut (const juce::File& recording, const juce::MemoryBlock* dropped, bool clap, const juce::File& folder,
                    const std::function<bool (double progress)>& goOn);
}

} // namespace drenched
