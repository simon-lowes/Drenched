#include "Spots.h"

#include "Library.h"
#include "WholeFile.h"

#include <DrenchedLibrary.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <limits>
#include <mutex>

namespace drenched
{
namespace spots
{

namespace
{
    constexpr juce::int64 largestFile = 256 * 1024 * 1024;

    struct Listing
    {
        std::vector<Spot> spots;
        juce::StringPairArray bundled; // room -> name of its bundled spot
        juce::String base;
    };

    // A spots.json, bundled or newer. Entries with a file that isn't a path of its own are
    // left out. A room the plugin doesn't have is kept: its space may be downloaded yet.
    Listing parse (const juce::var& json)
    {
        Listing listing;
        listing.base = json["base"].toString();

        if (static_cast<int> (json["format"]) != 1)
            return listing;

        if (auto* rooms = json["rooms"].getDynamicObject())
        {
            for (const auto& room : rooms->getProperties())
            {
                const auto id = room.name.toString();
                listing.bundled.set (id, room.value["bundled"].toString());

                if (const auto* entries = room.value["spots"].getArray())
                {
                    for (const auto& entry : *entries)
                    {
                        Spot spot;
                        spot.room = id;
                        spot.id = entry["id"].toString();
                        spot.name = entry["name"].toString();
                        spot.file = entry["file"].toString();
                        spot.sha256 = entry["sha256"].toString().toLowerCase();
                        spot.bytes = static_cast<juce::int64> (entry["bytes"]);

                        // A path of its own under the folder: no "..", no absolute path.
                        if (spot.id.isNotEmpty() && spot.name.isNotEmpty() && spot.bytes > 0 && spot.bytes <= largestFile
                            && spot.sha256.length() == 64 && spot.sha256.containsOnly ("0123456789abcdef")
                            && spot.file.matchesWildcard ("*.foa.flac", true) && ! spot.file.contains ("..")
                            && ! spot.file.startsWith ("/") && ! spot.file.containsChar ('\\') && ! spot.file.containsChar (':'))
                            listing.spots.push_back (spot);
                    }
                }
            }
        }

        return listing;
    }

    Listing build()
    {
        int size = 0;
        const auto* data = DrenchedLibrary::getNamedResource ("spots_json", size);
        return data == nullptr ? Listing() : parse (juce::JSON::parse (juce::String::fromUTF8 (data, size)));
    }

    const Listing& listing()
    {
        static const auto built = build();
        return built;
    }

    // Spots listed since this build of the plugin: read from the copy of the newest
    // spots.json kept in the spots folder, or downloaded beside the spots themselves.
    // Appended to only, so pointers to them last; never one the bundled listing has.
    std::mutex newerLock;
    std::deque<Spot> newerSpots;
    juce::StringPairArray newerBundled;
    std::atomic<int> newerAdded { 0 };
    std::atomic<bool> checking { false };
    std::once_flag keptRead;

    constexpr const char* keptName = "spots.json";
    constexpr juce::int64 largestListing = 16 * 1024 * 1024;

    // Whether the plugin has the room, captured in B-format: asked each time, as a space
    // can be downloaded while the plugin is open.
    bool playable (const juce::String& room)
    {
        const auto* space = library::find (room);
        return space != nullptr && space->spatialData != nullptr;
    }

    // Adds what the listing has that isn't listed yet. Returns how many spots it added.
    int addNewer (const Listing& newer);

    void readKept();
    std::mutex testingLock;
    juce::String testingBase;
    juce::File testingFolder;
    std::deque<Spot> testingSpots; // appended to only, so pointers to them last

    juce::String hashOf (const juce::MemoryBlock& data)
    {
        return juce::SHA256 (data).toHexString().toLowerCase();
    }
}

std::vector<const Spot*> all()
{
    std::vector<const Spot*> found;

    for (const auto& spot : listing().spots)
        if (playable (spot.room))
            found.push_back (&spot);

    return found;
}

std::vector<const Spot*> of (const juce::String& room)
{
    readKept();
    std::vector<const Spot*> found;

    if (! playable (room))
        return found;

    for (const auto& spot : listing().spots)
        if (spot.room == room)
            found.push_back (&spot);

    {
        const std::lock_guard lock (newerLock);

        for (const auto& spot : newerSpots)
            if (spot.room == room)
                found.push_back (&spot);
    }

    const std::lock_guard lock (testingLock);

    for (const auto& spot : testingSpots)
        if (spot.room == room)
            found.push_back (&spot);

    return found;
}

const Spot* find (const juce::String& room, const juce::String& id)
{
    for (const auto* spot : of (room))
        if (spot->id == id)
            return spot;

    return nullptr;
}

void addForTesting (const Spot& spot)
{
    const std::lock_guard lock (testingLock);
    testingSpots.push_back (spot);
}

juce::String bundledName (const juce::String& room)
{
    if (of (room).empty())
        return {};

    if (const auto name = listing().bundled[room]; name.isNotEmpty())
        return name;

    const std::lock_guard lock (newerLock);
    return newerBundled[room];
}

juce::String base()
{
    {
        const std::lock_guard lock (testingLock);

        if (testingBase.isNotEmpty())
            return testingBase;
    }

    auto url = listing().base;

    if (url.isNotEmpty() && ! url.endsWithChar ('/'))
        url << '/';

    return url.startsWith ("https://") ? url : juce::String();
}

juce::File folder()
{
    {
        const std::lock_guard lock (testingLock);

        if (testingFolder != juce::File())
            return testingFolder;
    }

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Drenched").getChildFile ("Spots");
}

void useForTesting (const juce::String& newBase, const juce::File& newFolder)
{
    const std::lock_guard lock (testingLock);
    testingBase = newBase;
    testingFolder = newFolder;
}

namespace
{
    int addNewer (const Listing& newer)
    {
        int added = 0;
        const auto& built = listing().spots;
        const std::lock_guard lock (newerLock);

        for (const auto& spot : newer.spots)
        {
            const auto same = [&spot] (const Spot& other) { return other.room == spot.room && other.id == spot.id; };

            // An id never changes what it names: the first listing of it stands.
            if (std::any_of (built.begin(), built.end(), same) || std::any_of (newerSpots.begin(), newerSpots.end(), same))
                continue;

            newerSpots.push_back (spot);
            ++added;

            if (listing().bundled[spot.room].isEmpty() && newerBundled[spot.room].isEmpty())
                newerBundled.set (spot.room, newer.bundled[spot.room]);
        }

        if (added > 0)
            newerAdded.fetch_add (added);

        return added;
    }

    Listing parseText (const juce::String& text)
    {
        juce::var json;
        return juce::JSON::parse (text, json).wasOk() ? parse (json) : Listing();
    }

    void readKept()
    {
        std::call_once (keptRead, []
        {
            const auto kept = folder().getChildFile (keptName);

            if (kept.existsAsFile() && kept.getSize() <= largestListing)
                addNewer (parseText (kept.loadFileAsString()));
        });
    }
}

int newer()
{
    readKept();
    return newerAdded.load();
}

bool dueForCheck()
{
    if (base().isEmpty() || checking.load())
        return false;

    // The kept copy says when it was last fetched: once a day is plenty.
    const auto kept = folder().getChildFile (keptName);
    return ! kept.existsAsFile()
        || juce::Time::getCurrentTime() - kept.getLastModificationTime() > juce::RelativeTime::days (1.0);
}

juce::String readListing (const juce::String& text, int& added)
{
    readKept();
    const auto parsed = parseText (text);
    added = 0;

    if (parsed.spots.empty())
        return "The list of spots couldn't be read.";

    added = addNewer (parsed);
    return {};
}

juce::String check (int& added)
{
    added = 0;
    const auto from = base();

    if (from.isEmpty())
        return "Extra spots can't be downloaded yet.";

    if (checking.exchange (true))
        return "Already checking.";

    struct Done
    {
        ~Done() { checking.store (false); }
    } done;

    readKept();
    auto stream = juce::URL (from + keptName)
                      .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                              .withConnectionTimeoutMs (15000));

    if (stream == nullptr)
        return "Drenched couldn't reach the list of spots. Check your internet connection.";

    juce::MemoryOutputStream text;

    if (text.writeFromInputStream (*stream, largestListing + 1) > largestListing)
        return "The list of spots is larger than Drenched expects, so it wasn't read.";

    const auto received = text.toString();

    if (const auto error = readListing (received, added); error.isNotEmpty())
        return error;

    // Kept, so the newer spots are there next time without a connection (and the check
    // waits a day). Only a listing that read cleanly replaces the last one.
    const auto kept = folder().getChildFile (keptName);

    if (! kept.getParentDirectory().createDirectory() || ! wholeFile::write (kept, received))
        return "Drenched couldn't keep the list of spots. Check there is room on the disk.";

    return {};
}

juce::File fileOf (const Spot& spot)
{
    return folder().getChildFile (spot.file);
}

bool downloaded (const Spot& spot)
{
    const auto file = fileOf (spot);
    return file.existsAsFile() && file.getSize() == spot.bytes;
}

std::shared_ptr<const RecordedResponse> load (const Spot& spot, juce::String& error)
{
    const auto file = fileOf (spot);
    juce::MemoryBlock data;

    if (! downloaded (spot) || ! file.loadFileAsData (data))
    {
        error = spot.name + " hasn't been downloaded.";
        return nullptr;
    }

    if (hashOf (data) != spot.sha256)
    {
        file.deleteFile();
        error = spot.name + " was damaged, so it was deleted. Download it again.";
        return nullptr;
    }

    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, false), true));

    if (reader == nullptr)
    {
        error = spot.name + " couldn't be read.";
        return nullptr;
    }

    // A room's own to the end of the file: none was faded out while it could be heard.
    return prepareFromReader (*reader, spot.name, spot.name, error, std::nullopt, true, {}, 1, std::numeric_limits<double>::infinity());
}

juce::String download (const Spot& spot, const std::function<bool (juce::int64, juce::int64)>& progress)
{
    const auto from = base();

    if (from.isEmpty())
        return "Extra spots can't be downloaded yet.";

    if (spot.bytes <= 0 || spot.bytes > largestFile)
        return spot.name + " isn't the file Drenched expects, so it wasn't kept.";

    const auto target = fileOf (spot);

    if (! target.getParentDirectory().createDirectory())
        return "Drenched couldn't make a folder for " + spot.name + ".";

    const auto url = juce::URL (from + spot.file);
    auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                             .withConnectionTimeoutMs (15000));

    if (stream == nullptr)
        return "Drenched couldn't reach the download. Check your internet connection and try again.";

    juce::MemoryBlock data;
    juce::HeapBlock<char> buffer (65536);

    for (;;)
    {
        const auto read = stream->read (buffer.get(), 65536);

        if (read < 0)
            return "The download of " + spot.name + " stopped. Try again.";

        if (read == 0)
            break;

        data.append (buffer.get(), static_cast<size_t> (read));

        if (static_cast<juce::int64> (data.getSize()) > spot.bytes)
            return spot.name + " isn't the file Drenched expects, so it wasn't kept.";

        if (progress && ! progress (static_cast<juce::int64> (data.getSize()), spot.bytes))
            return "Stopped.";

        if (stream->isExhausted())
            break;
    }

    if (static_cast<juce::int64> (data.getSize()) != spot.bytes || hashOf (data) != spot.sha256)
        return static_cast<juce::int64> (data.getSize()) < spot.bytes
                   ? "The download of " + spot.name + " stopped. Try again."
                   : spot.name + " isn't the file Drenched expects, so it wasn't kept.";

    if (! wholeFile::write (target, data))
        return "Drenched couldn't save " + spot.name + ". Check there is room on the disk.";

    return {};
}

} // namespace spots
} // namespace drenched
