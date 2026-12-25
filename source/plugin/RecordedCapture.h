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
        /** The space, as impulse responses that load like any other; none when it was
            stopped or there is an error. There are two when no one file can say what the
            microphones heard of each speaker: the left one's, then the right's. */
        juce::Array<juce::File> files;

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
