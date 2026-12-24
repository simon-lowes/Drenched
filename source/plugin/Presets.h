#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace drenched
{

/** The person's own presets: a file each, in one folder, so any session can load them and
    they can be copied to another computer or sent to someone.

    A preset holds what a scene holds (SceneIDs, and DrenchedProcessor::currentSettings) and
    goes by its file's name, so one renamed or copied in the Finder or Explorer is renamed or
    copied here. A file may come from anyone, so reading one takes nothing on trust. */
namespace presets
{
    inline constexpr const char* extension = ".drenchedpreset";

    /** The format this version writes, and the newest it reads. A file says in minReader
        which version is needed to read it. A setting added later needs no new version: a
        preset without it plays its default. */
    inline constexpr int format = 1;

    inline constexpr int longestName = 64;
    inline constexpr int mostListed = 2000;
    inline constexpr juce::int64 largestFile = 1024 * 1024;

    /** The name as a file can carry it on every system: characters no file name may hold
        become a dash. "Preset" if nothing is left of it. */
    juce::String usableName (const juce::String& wanted);

    /** Every preset's file, by name. */
    juce::Array<juce::File> all (const juce::File& folder);

    /** The preset with this name, whatever its capitals, or {}. Looks through the folder
        rather than making a path from the name, so no name reaches a file outside it. */
    juce::File find (const juce::File& folder, const juce::String& name);

    /** The settings the file holds. Invalid if it can't be read, with why in problem. */
    juce::ValueTree read (const juce::File& file, juce::String& problem);

    /** Saves settings as a new preset, numbered if the name is taken ("Hall 2"), and returns
        its file, or {} if it couldn't be written. */
    juce::File saveNew (const juce::File& folder, const juce::String& name, const juce::ValueTree& settings);

    /** Writes settings to file, replacing it only once they are written in full. */
    bool write (const juce::File& file, const juce::ValueTree& settings);

    /** Renames a preset. Returns its file now, or {} with why in problem: a name another
        preset has is refused, never written over. */
    juce::File rename (const juce::File& folder, const juce::String& from, const juce::String& to, juce::String& problem);

    /** Puts the file in the system's bin, or deletes it where there is none. */
    bool remove (const juce::File& file);
}

} // namespace drenched
