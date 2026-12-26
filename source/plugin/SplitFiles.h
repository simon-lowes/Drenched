#pragma once

#include <drenched/Ambisonics.h>
#include <drenched/SpeakerLayout.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>
#include <optional>
#include <vector>

namespace drenched
{

/** An impulse response kept in several files, one for each microphone, speaker or ambisonic
    channel, as many libraries and Pro Tools have them: "Hall L.wav" with "Hall R.wav".

    Such a set goes by one path, that of its files with what tells them apart in braces:
    "Hall {L,R}.wav". There is no file of that name, but whatever names a file (a session, a
    scene, a preset, the list of the person's own files) can name a set by it, and nothing
    has to be copied or joined first. A file that does have such a name is just a file.

    What a set is comes from its names alone, in any order, and sessions rely on it: a name
    understood one way must always be understood that way (see SplitFileTests.cpp).
      LL LR RL RR   true stereo, a file from each side's source to each side's microphone;
      W X Y Z       B-format, taken as FuMa, or as AmbiX if the rest of the name says so;
      L R           stereo or, when each is a stereo file, true stereo; when each is a
                    surround or B-format recording, a source on that side heard in all of it;
      L R C LFE...  surround, any speakers that include the left and right;
      1 2 3...      the channels of one file, in that order. */
namespace splitFiles
{
    /** The names of a set's files, in the order they are named; empty for the name of anything
        else. */
    juce::StringArray namesOf (const juce::String& fileName);

    /** The files of a set, the same way. Doesn't look at the disk. */
    std::vector<juce::File> filesOf (const juce::File& path);

    /** What there is to open for a path: the file itself, or a set's files. Looks at the
        disk, but only for a path that reads as a set's. */
    std::vector<juce::File> filesAt (const juce::File& path);

    /** The size of the file, or of a set's files together. */
    juce::int64 bytesOf (const juce::File& path);

    /** A name without its extension and, for a set's, without what tells its files apart
        either: "Hall". Empty if that leaves nothing. */
    juce::String stemOf (const juce::String& fileName);

    /** What the space is called: its stem or, if that is empty, its folder's name. Looks at
        the disk, but only for a path that reads as a set's. */
    juce::String nameOf (const juce::File& path);

    /** The name to list it under: a file's own, or for a set "Hall L+R.wav". */
    juce::String labelOf (const juce::File& path);

    /** Names as a sentence has them: "Hall L.wav and Hall R.wav", or the first two "and 4 more". */
    juce::String inSentence (const juce::StringArray& names);

    /** A file's name as a sentence has it: for a set, "Hall L.wav and Hall R.wav". */
    juce::String inWords (const juce::String& fileName);

    /** The same for those of its files that aren't there. Looks at the disk. */
    juce::String missingInWords (const juce::File& path);

    /** A name that may have come from anyone, cut to the longest any file has. A set's stays
        whole: it can be longer, but not without end. */
    juce::String clipped (const juce::String& fileName);

    /** Another name for a set of the same kind, its files in the same order: "New {L,R}.wav".
        For a file, New with its extension. Empty if a set can't have that name. */
    juce::String renamed (const juce::String& fileName, const juce::String& name);

    /** The path for files chosen together to be one impulse response: a set's, or the file's
        own if there is only one. {} when they aren't a set, with the reason for the person. */
    juce::File pathFor (const std::vector<juce::File>& files, juce::String& problem);

    /** The files given, with those that clearly belong together as sets in their place. Less
        is taken for a set here than in pathFor(), as nobody has said that these belong
        together: "Church Front" and "Church Rear", or 1 and 2, may be two places in it.
        Names decide, but the first file of a surround set is looked into as well: with one
        channel it is a microphone's, and with two a recording from there. Reads the disk:
        not on the message thread. */
    std::vector<juce::File> gather (const std::vector<juce::File>& files);

    /** The files in its folder that clearly belong with this one, as gather() has it, for one
        opened without them: "Hall R.wav" for Hall L.wav. Empty for a file that is whole on its
        own, and for a set's path. Reads the disk: not on the message thread. */
    juce::StringArray othersOf (const juce::File& file);

    /** An impulse response opened for reading: one file, or a set as if it were one. */
    struct Opened
    {
        std::unique_ptr<juce::AudioFormatReader> reader; // null if it can't be read
        std::optional<AmbisonicFormat> bFormat;          // when it is a B-format recording
        SpeakerLayout speakers;                          // whose channels a surround set has; empty for anything else
        int sources = 1;                                 // 2 for a whole recording like that of a source on the left, then one on the right
    };

    /** Opens it, or says why it can't be read. Reads the disk: not on the message thread. */
    Opened open (const juce::File& path, juce::String& error);

    /** The files of one recording made with several microphones, as a recorder or DAW that
        writes a file for each input leaves them. No session names these, and nobody keeps
        them as a set, so they are read more freely than an impulse response's: inputs can be
        any numbers ("Nave_Tr3", "Nave_Tr4"). */
    struct Tracks
    {
        struct Track
        {
            size_t file = 0;     // which of the names
            size_t channels = 0; // how many it has to have by its name; 0 for any number
        };

        std::vector<Track> files; // in the order of the channels they make together
        juce::String name;        // what they are of, "Nave"; may be empty
        std::optional<AmbisonicFormat> bFormat;
    };

    /** What the names of two or more files chosen as one recording say, or {} with the reason
        for the person. Doesn't look at the disk. */
    std::optional<Tracks> tracksOf (const juce::StringArray& fileNames, juce::String& problem);

    /** Files read as the channels of one: each one's in turn, silent after its end. */
    std::unique_ptr<juce::AudioFormatReader> join (std::vector<std::unique_ptr<juce::AudioFormatReader>> readers);
}

} // namespace drenched
