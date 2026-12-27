#include "NewerSpaces.h"

#include "WholeFile.h"

#include <DrenchedLibrary.h>
#include <drenched/Spaces.h>

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace drenched
{
namespace newerSpaces
{

int restore();

namespace
{
    constexpr const char* keptName = "spaces.json";
    constexpr juce::int64 largestListing = 16 * 1024 * 1024;
    constexpr juce::int64 largestFile = 256 * 1024 * 1024;

    std::mutex lock;
    // Ids the plugin has spaces for besides its library: own files, described rooms,
    // modelled rooms and algorithms.
    juce::StringArray reservedIds()
    {
        juce::StringArray ids { "user", "described" };

        for (const auto& space : bundledSpaces)
            ids.add (space.id);

        for (const auto& algorithm : algorithmSpaces)
            ids.add (algorithm.id);

        return ids;
    }

    juce::StringArray reserved = reservedIds();

    // The listed spaces hold juce::vars. A DynamicObject made first has JUCE's leak
    // detector make its counter before them, so the counter outlives them and never
    // reports them as leaked when the program ends.
    std::vector<NewerSpace>& listedSpaces()
    {
        struct Held
        {
            juce::var anchor { new juce::DynamicObject() };
            std::vector<NewerSpace> spaces;
        };

        static Held held;
        return held.spaces;
    }

    std::vector<NewerSpace>& spaces = listedSpaces();
    std::optional<NewestRelease> newest;
    juce::String testingBase;
    juce::File testingFolder;
    std::atomic<int> changes { 0 };
    std::atomic<bool> checking { false };
    std::once_flag keptRead;

    juce::String hashOf (const juce::MemoryBlock& data)
    {
        return juce::SHA256 (data).toHexString().toLowerCase();
    }

    bool isHash (const juce::String& text)
    {
        return text.length() == 64 && text.containsOnly ("0123456789abcdef");
    }

    // Only the licences the bundled library may use: no share-alike, non-commercial or
    // no-derivatives terms, whatever a listing says.
    bool allowedLicence (const juce::String& licence)
    {
        if (licence == "MIT" || licence == "CC0 1.0" || licence == "BSD-2-Clause" || licence == "BSD-3-Clause")
            return true;

        return licence.startsWith ("CC BY ") && licence.substring (6).containsOnly ("0123456789.")
            && licence.length() > 6;
    }

    bool positive (const juce::var& value)
    {
        if (! (value.isDouble() || value.isInt() || value.isInt64()))
            return false;

        const auto number = static_cast<double> (value);
        return std::isfinite (number) && number > 0.0;
    }

    // A space from a listing, if it is one this build can list: a stable id nothing else
    // has, the entry the interface needs (name, credit, an allowed licence, eight decay
    // bands, a size) and files named after it with sizes and checksums.
    std::optional<NewerSpace> parseSpace (const juce::var& entry)
    {
        NewerSpace space;
        space.id = entry["id"].toString();
        space.file = entry["file"].toString();
        space.sha256 = entry["sha256"].toString().toLowerCase();
        space.bytes = static_cast<juce::int64> (entry["bytes"]);
        space.spatialFile = entry["spatialFile"].toString();
        space.spatialSha256 = entry["spatialSha256"].toString().toLowerCase();
        space.spatialBytes = static_cast<juce::int64> (entry["spatialBytes"]);

        if (space.id.isEmpty() || space.id.length() > 64 || ! space.id.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789-")
            || reserved.contains (space.id) || library::spaces().end() != std::find_if (library::spaces().begin(), library::spaces().end(),
                                                                                       [&] (const LibrarySpace& s) { return s.id == space.id; }))
            return std::nullopt;

        if (entry["name"].toString().isEmpty() || entry["credit"].toString().isEmpty()
            || ! allowedLicence (entry["licence"].toString()) || ! entry["licenceUrl"].toString().startsWith ("https://"))
            return std::nullopt;

        const auto* bands = entry["bands"].getArray();

        if (bands == nullptr || bands->size() != 8 || ! std::all_of (bands->begin(), bands->end(), positive))
            return std::nullopt;

        for (const auto* size : { "W", "D", "H" })
            if (! positive (entry[size]))
                return std::nullopt;

        if (space.file != space.id + ".flac" || ! isHash (space.sha256) || space.bytes <= 0 || space.bytes > largestFile)
            return std::nullopt;

        if (space.spatialFile.isNotEmpty()
            && (space.spatialFile != space.id + ".foa.flac" || ! isHash (space.spatialSha256) || space.spatialBytes <= 0
                || space.spatialBytes > largestFile))
            return std::nullopt;

        if (space.spatialFile.isEmpty())
            space.spatialBytes = 0;

        // The entry as the interface gets it: without the download fields.
        auto info = juce::JSON::parse (juce::JSON::toString (entry));

        if (auto* fields = info.getDynamicObject())
            for (const auto* field : { "file", "sha256", "bytes", "spatialFile", "spatialSha256", "spatialBytes" })
                fields->removeProperty (field);

        space.info = info;
        return space;
    }

    std::vector<NewerSpace> parse (const juce::String& text)
    {
        std::vector<NewerSpace> found;
        juce::var json;

        if (! juce::JSON::parse (text, json).wasOk() || static_cast<int> (json["format"]) != 1)
            return found;

        if (const auto* entries = json["spaces"].getArray())
            for (const auto& entry : *entries)
                if (auto space = parseSpace (entry))
                    found.push_back (*space);

        return found;
    }

    // "latest": { "version": "0.2.0", "build": 520 }, or nothing if it isn't just that: its
    // words are shown in the interface.
    std::optional<NewestRelease> parseNewest (const juce::var& json)
    {
        const auto version = json["latest"]["version"], build = json["latest"]["build"];

        if (! version.isString() || ! build.isInt() || static_cast<int> (build) <= 0)
            return std::nullopt;

        const auto text = version.toString();
        const auto parts = juce::StringArray::fromTokens (text, ".", {});

        if (text.length() > 16 || ! text.containsOnly ("0123456789.") || parts.size() < 2 || parts.contains (""))
            return std::nullopt;

        return NewestRelease { text, static_cast<int> (build) };
    }

    juce::String builtBase()
    {
        int size = 0;
        const auto* data = DrenchedLibrary::getNamedResource ("spaces_json", size);

        if (data == nullptr)
            return {};

        auto url = juce::JSON::parse (juce::String::fromUTF8 (data, size))["base"].toString();

        if (url.isNotEmpty() && ! url.endsWithChar ('/'))
            url << '/';

        return url.startsWith ("https://") ? url : juce::String();
    }

    // The caller holds the lock.
    void setNewest (const juce::var& json)
    {
        if (auto found = parseNewest (json); found != newest)
        {
            newest = std::move (found);
            changes.fetch_add (1);
        }
    }

    // Adds what isn't listed yet; returns how many. The caller holds the lock.
    int addListed (const std::vector<NewerSpace>& found)
    {
        int added = 0;

        for (const auto& space : found)
        {
            if (std::any_of (spaces.begin(), spaces.end(), [&] (const NewerSpace& other) { return other.id == space.id; }))
                continue;

            spaces.push_back (space);
            ++added;
        }

        if (added > 0)
            changes.fetch_add (1);

        return added;
    }

    bool readChecked (const juce::File& file, juce::int64 bytes, const juce::String& sha256, juce::MemoryBlock& data)
    {
        data.reset();
        return file.existsAsFile() && file.getSize() == bytes && file.loadFileAsData (data) && hashOf (data) == sha256;
    }

    // A listed space whose files are here and sound: into the library. A damaged file is
    // deleted, so it can be downloaded again.
    bool addToLibrary (const NewerSpace& space)
    {
        if (library::find (space.id) != nullptr)
            return true;

        const auto file = folder().getChildFile (space.file), spatialFile = folder().getChildFile (space.spatialFile);
        juce::MemoryBlock recording, spatial;

        if (! readChecked (file, space.bytes, space.sha256, recording))
        {
            if (file.existsAsFile() && file.getSize() == space.bytes)
                file.deleteFile();

            return false;
        }

        if (space.spatialFile.isNotEmpty() && ! readChecked (spatialFile, space.spatialBytes, space.spatialSha256, spatial))
        {
            if (spatialFile.existsAsFile() && spatialFile.getSize() == space.spatialBytes)
                spatialFile.deleteFile();

            return false;
        }

        if (library::add (space.info, std::move (recording), std::move (spatial)) == nullptr)
            return false;

        changes.fetch_add (1);
        return true;
    }

    void readKept()
    {
        std::call_once (keptRead, []
        {
            const auto kept = folder().getChildFile (keptName);

            if (! kept.existsAsFile() || kept.getSize() > largestListing)
                return;

            {
                const auto text = kept.loadFileAsString();
                const std::lock_guard guard (lock);
                addListed (parse (text));
                setNewest (juce::JSON::parse (text));
            }

            restore();
        });
    }

    // Downloads one file to memory, checking its size as it comes and its checksum at the end.
    juce::String fetch (const juce::String& url, juce::int64 bytes, const juce::String& sha256, const juce::String& name,
                        juce::MemoryBlock& data, juce::int64 doneBefore, juce::int64 total,
                        const std::function<bool (juce::int64, juce::int64)>& progress)
    {
        auto stream = juce::URL (url).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                             .withConnectionTimeoutMs (15000));

        if (stream == nullptr)
            return "Drenched couldn't reach the download. Check your internet connection and try again.";

        juce::HeapBlock<char> buffer (65536);

        for (;;)
        {
            const auto read = stream->read (buffer.get(), 65536);

            if (read < 0)
                return "The download of " + name + " stopped. Try again.";

            if (read == 0)
                break;

            data.append (buffer.get(), static_cast<size_t> (read));

            if (static_cast<juce::int64> (data.getSize()) > bytes)
                return name + " isn't the recording Drenched expects, so it wasn't kept.";

            if (progress && ! progress (doneBefore + static_cast<juce::int64> (data.getSize()), total))
                return "Stopped.";

            if (stream->isExhausted())
                break;
        }

        if (static_cast<juce::int64> (data.getSize()) < bytes)
            return "The download of " + name + " stopped. Try again.";

        if (hashOf (data) != sha256)
            return name + " isn't the recording Drenched expects, so it wasn't kept.";

        return {};
    }

    bool keep (const juce::File& target, const juce::MemoryBlock& data)
    {
        return target.getParentDirectory().createDirectory() && wholeFile::write (target, data);
    }
}

juce::String base()
{
    {
        const std::lock_guard guard (lock);

        if (testingBase.isNotEmpty())
            return testingBase;
    }

    static const auto built = builtBase();
    return built;
}

juce::File folder()
{
    {
        const std::lock_guard guard (lock);

        if (testingFolder != juce::File())
            return testingFolder;
    }

    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Drenched").getChildFile ("Spaces");
}

void useForTesting (const juce::String& newBase, const juce::File& newFolder)
{
    const std::lock_guard guard (lock);
    testingBase = newBase;
    testingFolder = newFolder;
}

int restore()
{
    std::vector<NewerSpace> found;

    {
        const std::lock_guard guard (lock);
        found = spaces;
    }

    int restored = 0;

    for (const auto& space : found)
        if (library::find (space.id) == nullptr && addToLibrary (space))
            ++restored;

    return restored;
}

std::vector<NewerSpace> listed()
{
    readKept();
    const std::lock_guard guard (lock);
    return spaces;
}

std::optional<NewerSpace> find (const juce::String& id)
{
    for (const auto& space : listed())
        if (space.id == id)
            return space;

    return std::nullopt;
}

int version()
{
    readKept();
    return changes.load();
}

bool dueForCheck()
{
    if (base().isEmpty() || checking.load())
        return false;

    const auto kept = folder().getChildFile (keptName);
    return ! kept.existsAsFile()
        || juce::Time::getCurrentTime() - kept.getLastModificationTime() > juce::RelativeTime::days (1.0);
}

juce::String readListing (const juce::String& text, int& added)
{
    readKept();
    added = 0;
    juce::var json;

    if (! juce::JSON::parse (text, json).wasOk() || static_cast<int> (json["format"]) != 1 || json["spaces"].getArray() == nullptr)
        return "The list of spaces couldn't be read.";

    const auto found = parse (text);
    const std::lock_guard guard (lock);
    added = addListed (found);
    setNewest (json);
    return {};
}

std::optional<NewestRelease> releaseAfter (int thisBuild)
{
    readKept();
    const std::lock_guard guard (lock);
    return thisBuild > 0 && newest.has_value() && newest->build > thisBuild ? newest : std::nullopt;
}

juce::String check (int& added)
{
    added = 0;
    const auto from = base();

    if (from.isEmpty())
        return "Newer spaces can't be downloaded yet.";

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
        return "Drenched couldn't reach the list of spaces. Check your internet connection.";

    juce::MemoryOutputStream text;

    if (text.writeFromInputStream (*stream, largestListing + 1) > largestListing)
        return "The list of spaces is larger than Drenched expects, so it wasn't read.";

    const auto received = text.toString();

    if (const auto error = readListing (received, added); error.isNotEmpty())
        return error;

    if (! keep (folder().getChildFile (keptName), juce::MemoryBlock (received.toRawUTF8(), received.getNumBytesAsUTF8())))
        return "Drenched couldn't keep the list of spaces. Check there is room on the disk.";

    return {};
}

juce::String download (const juce::String& id, const std::function<bool (juce::int64, juce::int64)>& progress)
{
    const auto space = find (id);

    if (! space.has_value())
        return "That space isn't listed.";

    const auto name = space->info["name"].toString();

    if (library::find (id) != nullptr)
        return {};

    const auto from = base();

    if (from.isEmpty())
        return "Newer spaces can't be downloaded yet.";

    juce::MemoryBlock recording, spatial;

    if (auto error = fetch (from + space->file, space->bytes, space->sha256, name, recording, 0, space->totalBytes(), progress);
        error.isNotEmpty())
        return error;

    if (space->spatialFile.isNotEmpty())
        if (auto error = fetch (from + space->spatialFile, space->spatialBytes, space->spatialSha256, name, spatial, space->bytes,
                                space->totalBytes(), progress);
            error.isNotEmpty())
            return error;

    if (! keep (folder().getChildFile (space->file), recording)
        || (space->spatialFile.isNotEmpty() && ! keep (folder().getChildFile (space->spatialFile), spatial)))
        return "Drenched couldn't save " + name + ". Check there is room on the disk.";

    if (library::add (space->info, std::move (recording), std::move (spatial)) == nullptr && library::find (id) == nullptr)
        return name + " couldn't be read.";

    changes.fetch_add (1);
    return {};
}

} // namespace newerSpaces
} // namespace drenched
