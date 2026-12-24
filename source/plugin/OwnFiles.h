#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <vector>

namespace drenched
{

/** The person's own impulse response files, listed for the Your own IRs window: those in the
    folder they chose and the folders inside it, and those Drenched kept for them. */
namespace ownFiles
{
    /** What Drenched reads, as a file chooser takes it. */
    inline constexpr const char* wildcard = "*.wav;*.wave;*.amb;*.aif;*.aiff;*.flac;*.sofa";

    inline constexpr int mostListed = 3000;
    inline constexpr int mostLookedAt = 100000; // files of any kind, so a whole disk chosen by mistake ends

    struct Folder
    {
        juce::File folder;
        juce::String label; // what its files are listed under
    };

    struct Entry
    {
        juce::File file;
        juce::String group; // its folder's label, and the folder inside that it is in
    };

    struct Listing
    {
        std::vector<Entry> files;
        bool more = false; // there were too many to list them all
    };

    /** The files in the folders, in the folders' order, then by the folder inside and by name.
        A file two folders hold is listed once. Reads the disk: not on the message thread.
        Ends early once stop is set. */
    Listing list (const std::vector<Folder>& folders, const std::atomic<bool>& stop);

    /** What the page calls a file: it never sees or sends a path. */
    juce::String idOf (const juce::File& file);
}

} // namespace drenched
