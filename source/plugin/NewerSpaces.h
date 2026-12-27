#pragma once

#include "Library.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>
#include <vector>

namespace drenched
{

/** A recorded space published after this build of the plugin: its manifest entry, as
    library/library.json would have it, and its files, which are downloaded on request,
    checked against their sizes and SHA-256, then play as the bundled spaces do. Listed in
    the spaces.json beside them (library/spaces.json names where that is), which the plugin
    fetches at most once a day and keeps, so downloaded spaces play offline too. */
struct NewerSpace
{
    juce::String id;        // stable: sessions save it
    juce::var info;         // the manifest entry
    juce::String file;      // <id>.flac
    juce::String sha256;
    juce::int64 bytes = 0;
    juce::String spatialFile; // <id>.foa.flac, or empty for a space with no B-format original
    juce::String spatialSha256;
    juce::int64 spatialBytes = 0;

    juce::int64 totalBytes() const noexcept { return bytes + spatialBytes; }
};

/** The newest Drenched for its users to install, as a listing names it. */
struct NewestRelease
{
    juce::String version; // digits and dots, such as 0.2.0
    int build = 0;        // counts up with every build

    bool operator== (const NewestRelease&) const = default;
};

namespace newerSpaces
{
    /** Where the newer spaces are listed and downloaded from (ends in a slash), or empty. */
    juce::String base();

    /** The folder downloaded spaces and the kept listing are in: Drenched/Spaces in the
        user's application data. */
    juce::File folder();

    /** For tests: another base and folder (empty: the usual ones). */
    void useForTesting (const juce::String& base, const juce::File& folder);

    /** Every newer space listed so far, downloaded or not, in the listing's order. Reads
        the kept listing, and adds the spaces already downloaded to the library, on first use. */
    std::vector<NewerSpace> listed();

    /** The listed space with this id, if there is one. */
    std::optional<NewerSpace> find (const juce::String& id);

    /** Adds every listed space whose files are in the folder, and sound, to the library
        (a damaged file is deleted, so it can be downloaded again). Returns how many it
        added. Done once by itself, with the kept listing; for tests. */
    int restore();

    /** Goes up whenever a newer space is listed or added to the library. */
    int version();

    /** Whether it is time to look for newer spaces: there is somewhere to look, no check
        is going, and the listing was fetched over a day ago (or never). */
    bool dueForCheck();

    /** Fetches the newest spaces.json, blocking, lists the spaces it has that aren't listed
        (an id already listed keeps what it names) and keeps it. `added` is how many it
        listed. Returns an empty string, or what went wrong. Not on the message thread. */
    juce::String check (int& added);

    /** Lists the spaces a spaces.json's text has, as check() does with the one it fetches. */
    juce::String readListing (const juce::String& text, int& added);

    /** The newest Drenched the listing names ("latest", which it need not have), if it is
        newer than this build; nothing for a build with no number (0). It is only told about,
        never fetched, and the listing can't say where to get it. */
    std::optional<NewestRelease> releaseAfter (int thisBuild);

    /** Downloads a listed space's files, blocking, checks them, keeps them and adds the
        space to the library. `progress` is told the bytes so far and the total, and returns
        false to stop. Returns an empty string, or what went wrong. Not on the message thread. */
    juce::String download (const juce::String& id, const std::function<bool (juce::int64, juce::int64)>& progress);
}

} // namespace drenched
