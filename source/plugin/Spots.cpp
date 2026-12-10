#include "Spots.h"

#include "Library.h"

#include <DrenchedLibrary.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

#include <mutex>

namespace drenched
{
namespace spots
{

namespace
{
    struct Listing
    {
        std::vector<Spot> spots;
        juce::StringPairArray bundled; // room -> name of its bundled spot
        juce::String base;
    };

    Listing build()
    {
        Listing listing;
        int size = 0;
        const auto* data = DrenchedLibrary::getNamedResource ("spots_json", size);

        if (data == nullptr)
            return listing;

        const auto json = juce::JSON::parse (juce::String::fromUTF8 (data, size));
        listing.base = json["base"].toString();

        if (auto* rooms = json["rooms"].getDynamicObject())
        {
            for (const auto& room : rooms->getProperties())
            {
                const auto id = room.name.toString();

                // Only for a room the plugin has, captured in B-format.
                if (const auto* space = library::find (id); space == nullptr || space->spatialData == nullptr)
                    continue;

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
                        if (spot.id.isNotEmpty() && spot.bytes > 0 && spot.sha256.length() == 64
                            && spot.file.matchesWildcard ("*.foa.flac", true) && ! spot.file.contains ("..")
                            && ! spot.file.startsWith ("/") && ! spot.file.containsChar ('\\') && ! spot.file.containsChar (':'))
                            listing.spots.push_back (spot);
                    }
                }
            }
        }

        return listing;
    }

    const Listing& listing()
    {
        static const auto built = build();
        return built;
    }

    std::mutex testingLock;
    juce::String testingBase;
    juce::File testingFolder;
    std::deque<Spot> testingSpots; // appended to only, so pointers to them last

    juce::String hashOf (const juce::MemoryBlock& data)
    {
        return juce::SHA256 (data).toHexString().toLowerCase();
    }
}

const std::vector<Spot>& all()
{
    return listing().spots;
}

std::vector<const Spot*> of (const juce::String& room)
{
    std::vector<const Spot*> found;

    for (const auto& spot : all())
        if (spot.room == room)
            found.push_back (&spot);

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
    return of (room).empty() ? juce::String() : listing().bundled[room];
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

    return prepareFromReader (*reader, spot.name, spot.name, error, std::nullopt, true);
}

juce::String download (const Spot& spot, const std::function<bool (juce::int64, juce::int64)>& progress)
{
    const auto from = base();

    if (from.isEmpty())
        return "Extra spots can't be downloaded yet.";

    const auto target = fileOf (spot);

    if (! target.getParentDirectory().createDirectory())
        return "Drenched couldn't make a folder for " + spot.name + ".";

    const auto temporary = target.getSiblingFile (target.getFileName() + ".part");
    temporary.deleteFile();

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

    if (! temporary.replaceWithData (data.getData(), data.getSize()) || ! temporary.moveFileTo (target))
    {
        temporary.deleteFile();
        return "Drenched couldn't save " + spot.name + ". Check there is room on the disk.";
    }

    return {};
}

} // namespace spots
} // namespace drenched
