#pragma once

#include <drenched/RecordedSweep.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>
#include <vector>

namespace drenched
{

/** Capturing a space where Drenched isn't: the sweep to take there, and what to make of the
    recording that comes back. */
namespace recordedCapture
{
    /** Keeps the sweep to play there in folder, as a WAV file named for its settings. {} with
        error set when it can't be written. */
    juce::File saveSweep (const SweepFile& sweep, const juce::File& folder, juce::String& error);

    /** What a recorder brought back: a file, or one for each of its inputs (see
        splitFiles::tracksOf). Files dropped on the interface give no path, so those come with
        their bytes, and `files` only names them. */
    struct Recording
    {
        Recording (juce::File file) : files { std::move (file) } {}
        explicit Recording (std::vector<juce::File> all, std::vector<juce::MemoryBlock> dropped = {}) : files (std::move (all)), bytes (std::move (dropped)) {}

        /** As a sentence has it: "Nave L.wav and Nave R.wav". */
        juce::String inWords() const;

        std::vector<juce::File> files;
        std::vector<juce::MemoryBlock> bytes; // one for each file, or none
    };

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
        saves it in folder under the recording's name. `goOn` is told how far it has come,
        from 0 to 1, and answers whether to go on. Takes a while: not on the message thread.
        Throws std::bad_alloc when there isn't the memory. */
    Result workOut (const Recording& recording, bool clap, const juce::File& folder,
                    const std::function<bool (double progress)>& goOn);
}

} // namespace drenched
