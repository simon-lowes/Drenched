#pragma once

#include <drenched/RecordedResponse.h>

#include <juce_core/juce_core.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

namespace drenched
{

/** A captured spot of a B-format room beyond the one bundled with the plugin: where else
    the room was recorded, or with the source somewhere else. Listed in library/spots.json
    (built by tools/library/build_spots.py) and downloaded on request, one file each, which
    is checked against its size and SHA-256 before it plays. */
struct Spot
{
    juce::String room;   // the library space's id
    juce::String id;     // stable: sessions save it
    juce::String name;   // for the interface
    juce::String file;   // its path under the download base and the local folder
    juce::String sha256; // lowercase hex
    juce::int64 bytes = 0;
};

namespace spots
{
    /** Every extra spot this build lists in the rooms the plugin has, in spots.json's order. */
    std::vector<const Spot*> all();

    /** A room's extra spots, in order. None until the plugin has the room: those of a space
        published later are there as soon as it is downloaded. */
    std::vector<const Spot*> of (const juce::String& room);

    /** The spot with this id in this room, or null. */
    const Spot* find (const juce::String& room, const juce::String& id);

    /** What the room's bundled spot is called, or empty for a room with no extra spots. */
    juce::String bundledName (const juce::String& room);

    /** Where the spots are downloaded from (spots.json's "base", ending in a slash), or
        empty while they have nowhere to come from. */
    juce::String base();

    /** The folder downloaded spots are kept in: Drenched/Spots in the user's application
        data. */
    juce::File folder();

    /** For tests: another download base and folder (empty: the usual ones). */
    void useForTesting (const juce::String& base, const juce::File& folder);

    /** For tests: a spot listed as if spots.json had it, for as long as the process runs. */
    void addForTesting (const Spot& spot);

    /** Where the spot is kept once downloaded. */
    juce::File fileOf (const Spot& spot);

    /** Whether the spot's file is there at its full size. Cheap; its checksum is checked
        when it is read. */
    bool downloaded (const Spot& spot);

    /** Reads and prepares a downloaded spot. Returns null, with the reason in `error`, if
        it isn't there or isn't the file spots.json lists (a damaged one is deleted, so it
        can be downloaded again). Allocates; never on the audio thread. */
    std::shared_ptr<const RecordedResponse> load (const Spot& spot, juce::String& error);

    /** How many spots have been listed since this build of the plugin: from the newest
        spots.json, which is kept in the spots folder once fetched. Goes up, never down. */
    int newer();

    /** Whether it is time to look for newer spots: they can be downloaded, no check is
        going, and the newest list was fetched over a day ago (or never). */
    bool dueForCheck();

    /** Fetches the newest spots.json from beside the spots, blocking, adds the spots it
        lists that aren't listed yet (an id already listed keeps what it names), and keeps
        it for next time. `added` is how many it added. Returns an empty string, or what
        went wrong, in a sentence. Not on the message thread. */
    juce::String check (int& added);

    /** Adds the spots a spots.json's text lists that aren't listed yet, as check() does
        with the one it fetches. Returns what went wrong, if it couldn't be read. */
    juce::String readListing (const juce::String& text, int& added);

    /** Downloads a spot, blocking: to a temporary file, checked, then moved into place.
        `progress` is told the bytes so far and the total, and returns false to stop.
        Returns an empty string, or what went wrong, in a sentence. Not on the message
        thread. */
    juce::String download (const Spot& spot, const std::function<bool (juce::int64, juce::int64)>& progress);
}

} // namespace drenched
