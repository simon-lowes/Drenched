#pragma once

#include <juce_core/juce_core.h>

namespace drenched
{

/** The picture a person gives an impulse response of their own: a JPEG, PNG or GIF file beside it,
    so that it is found again on any computer the folder is copied to, and any they put there
    themselves is found as well. Everything here reads or writes the disk. */
namespace ownPicture
{
    /** The largest file that is read, unasked, for the page to show. */
    inline constexpr juce::int64 mostBytes = 64 * 1024 * 1024;

    struct Found
    {
        juce::File file;  // {} when there is none
        bool own = false; // it has the impulse response's name, so it is that one's alone
    };

    /** The picture for an impulse response (a file, or the path of a set: see SplitFiles.h):

          one of its name: "Hall far.jpg" for "Hall far.wav", or for "Hall far L.wav" with
          "Hall far R.wav";
          else the one with the longest name that its own begins with: "Hall.jpg";
          else the only picture in the folder, unless that has the name of another impulse
          response there. Not in the folders given, nor in one that holds all sorts (the desktop,
          say): a picture there may have nothing to do with it.

        Not on the message thread. */
    Found find (const juce::File& impulseResponse, const juce::Array<juce::File>& ofAllSorts);

    /** Puts a picture, a JPEG file's bytes, beside the impulse response under its name. The one
        it had by that name goes to the bin. False, and why in words, if that can't be done. */
    bool keep (const juce::File& impulseResponse, const juce::MemoryBlock& jpeg, juce::String& why);

    /** Puts the picture of its own name in the bin. The same. */
    bool remove (const juce::File& impulseResponse, juce::String& why);
}

} // namespace drenched
