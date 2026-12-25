#include "Library.h"
#include "ChannelLayouts.h"

#include <DrenchedLibrary.h>

#include <atomic>
#include <deque>
#include <limits>
#include <stdexcept>

namespace drenched
{

std::shared_ptr<const RecordedResponse> prepareFromReader (juce::AudioFormatReader& reader, const juce::String& name,
                                                           const juce::String& displayName, juce::String& error,
                                                           std::optional<AmbisonicFormat> bFormat, bool spotCapture,
                                                           const SpeakerLayout& speakers, int sources, std::optional<double> goodFor)
{
    constexpr double maxSeconds = 31.0; // the engine keeps 30 s once the silence is trimmed

    // Checked before reading, as the engine would refuse it anyway: a damaged
    // header's huge rate would otherwise ask for a huge read.
    if (! (reader.sampleRate >= 8000.0 && reader.sampleRate <= 384000.0))
    {
        error = "The file's sample rate isn't one Drenched can use.";
        return nullptr;
    }

    const auto channels = static_cast<int> (reader.numChannels);
    const auto length = static_cast<int> (std::min<juce::int64> (reader.lengthInSamples,
                                                                   static_cast<juce::int64> (maxSeconds * reader.sampleRate)));

    if (channels < 1 || length <= 0)
    {
        error = displayName + " has no audio in it.";
        return nullptr;
    }

    if (channels > sources * static_cast<int> (maxChannels))
    {
        error = displayName + " has " + juce::String (channels) + " channels. One impulse response can have up to " + juce::String (maxChannels) + ".";
        return nullptr;
    }

    try
    {
        // Read a block at a time straight into the channels: a whole-file buffer
        // as well would double what a long, many-channel file needs.
        constexpr int block = 65536;
        std::vector<std::vector<float>> audio (static_cast<size_t> (channels), std::vector<float> (static_cast<size_t> (length)));
        juce::AudioBuffer<float> buffer (channels, std::min (block, length));

        for (int pos = 0; pos < length; pos += block)
        {
            const auto n = std::min (block, length - pos);

            if (! reader.read (&buffer, 0, n, pos, true, true))
            {
                error = "Drenched couldn't read " + displayName + ".";
                return nullptr;
            }

            for (int c = 0; c < channels; ++c)
                std::copy_n (buffer.getReadPointer (c), n, audio[static_cast<size_t> (c)].begin() + pos);
        }

        if (spotCapture)
            return prepareSpotCapture (audio, reader.sampleRate, name.toStdString(), goodFor);

        if (bFormat.has_value())
            return prepareAmbisonicResponse (audio, reader.sampleRate, name.toStdString(), *bFormat, sources, goodFor);

        const auto layout = ! speakers.empty()                               ? speakers
                          : channels == 1 || channels == 2 || channels == 4 ? SpeakerLayout {}
                                                                            : channelLayouts::fileLayout (reader.getChannelLayout(), channels);
        return prepareRecordedResponse (audio, reader.sampleRate, name.toStdString(), layout, goodFor);
    }
    catch (const std::invalid_argument& e)
    {
        error = juce::String (e.what());
    }
    catch (const std::exception&) // std::bad_alloc, most likely
    {
        error = displayName + " is too large to load.";
    }

    return nullptr;
}

namespace library
{

namespace
{
    std::vector<LibrarySpace> build()
    {
        std::vector<LibrarySpace> result;
        int manifestSize = 0;
        const auto* manifest = DrenchedLibrary::getNamedResource ("library_json", manifestSize);

        if (manifest == nullptr)
            return result;

        const auto entries = juce::JSON::parse (juce::String::fromUTF8 (manifest, manifestSize));

        for (const auto& entry : *entries.getArray())
        {
            const auto id = entry["id"].toString();
            LibrarySpace space;
            space.id = id;
            space.info = entry;

            for (int i = 0; i < DrenchedLibrary::namedResourceListSize; ++i)
            {
                if (id + ".flac" == DrenchedLibrary::originalFilenames[i])
                    space.data = DrenchedLibrary::getNamedResource (DrenchedLibrary::namedResourceList[i], space.size);
                else if (id + ".foa.flac" == DrenchedLibrary::originalFilenames[i])
                    space.spatialData = DrenchedLibrary::getNamedResource (DrenchedLibrary::namedResourceList[i], space.spatialSize);
            }

            if (space.data == nullptr)
                continue;

            if (auto* fields = entry.getDynamicObject())
                fields->setProperty ("spatial", space.spatialData != nullptr);

            result.push_back (space);
        }

        return result;
    }
}

const std::vector<LibrarySpace>& spaces()
{
    static const auto all = build();
    return all;
}

namespace
{
    std::mutex downloadedLock;

    // Appended to only, so pointers to them last. They hold juce::vars and MemoryBlocks:
    // one of each made first has JUCE's leak detector make its counters before them, so
    // the counters outlive them and never report them as leaked when the program ends.
    std::deque<LibrarySpace>& downloadedHeld()
    {
        struct Held
        {
            juce::var anchor { new juce::DynamicObject() };
            juce::MemoryBlock blockAnchor;
            std::deque<LibrarySpace> spaces;
        };

        static Held held;
        return held.spaces;
    }

    std::deque<LibrarySpace>& downloadedSpaces = downloadedHeld();
    std::atomic<int> addedCount { 0 };

    bool isFlac (const juce::MemoryBlock& data)
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, false), true));
        return reader != nullptr && reader->lengthInSamples > 0;
    }
}

std::vector<const LibrarySpace*> downloaded()
{
    const std::lock_guard lock (downloadedLock);
    std::vector<const LibrarySpace*> list;

    for (const auto& space : downloadedSpaces)
        list.push_back (&space);

    return list;
}

int added()
{
    return addedCount.load();
}

const LibrarySpace* add (const juce::var& info, juce::MemoryBlock recording, juce::MemoryBlock spatial)
{
    const auto id = info["id"].toString();

    if (id.isEmpty() || ! isFlac (recording) || (spatial.getSize() > 0 && ! isFlac (spatial)))
        return nullptr;

    for (const auto& space : spaces())
        if (space.id == id)
            return nullptr;

    // Its own copy of the entry, marked as the bundled ones are.
    auto entry = juce::JSON::parse (juce::JSON::toString (info));

    if (auto* fields = entry.getDynamicObject())
    {
        fields->setProperty ("spatial", spatial.getSize() > 0);
        fields->setProperty ("downloaded", true);
    }

    LibrarySpace space;
    space.id = id;
    space.info = entry;
    space.file = std::make_shared<const juce::MemoryBlock> (std::move (recording));
    space.data = static_cast<const char*> (space.file->getData());
    space.size = static_cast<int> (space.file->getSize());

    if (spatial.getSize() > 0)
    {
        space.spatialFile = std::make_shared<const juce::MemoryBlock> (std::move (spatial));
        space.spatialData = static_cast<const char*> (space.spatialFile->getData());
        space.spatialSize = static_cast<int> (space.spatialFile->getSize());
    }

    const std::lock_guard lock (downloadedLock);

    for (const auto& other : downloadedSpaces)
        if (other.id == id)
            return nullptr;

    downloadedSpaces.push_back (std::move (space));
    addedCount.fetch_add (1);
    return &downloadedSpaces.back();
}

const LibrarySpace* find (const juce::String& id)
{
    for (const auto& space : spaces())
        if (space.id == id)
            return &space;

    for (const auto* space : downloaded())
        if (space->id == id)
            return space;

    return nullptr;
}

juce::var forInterface()
{
    juce::Array<juce::var> list;

    for (const auto& space : spaces())
        list.add (space.info);

    for (const auto* space : downloaded())
        list.add (space->info);

    return list;
}

namespace
{
    /** How many seconds after its direct sound a space's recording is the room's own: to its
        end, unless the manifest says its makers faded it out while the room could be heard. */
    double goodFor (const LibrarySpace& space)
    {
        const auto until = static_cast<double> (space.info["soundsUntil"]);
        return until > 0.0 ? until : std::numeric_limits<double>::infinity();
    }

    std::shared_ptr<const RecordedResponse> decode (const LibrarySpace& space, const char* data, int size, juce::String& error,
                                                    bool spotCapture)
    {
        const auto name = space.info["name"].toString();
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, static_cast<size_t> (size), false), true));

        if (reader == nullptr)
        {
            error = "The recording of " + name + " is damaged. Reinstall Drenched.";
            return nullptr;
        }

        // A long recording decoded in a 32-bit host can run out of memory; nothing above
        // expects an exception, and on a loader thread it would end the host.
        try
        {
            return prepareFromReader (*reader, name, name, error, std::nullopt, spotCapture, {}, 1, goodFor (space));
        }
        catch (const std::exception&)
        {
            error = "There isn't enough memory to load " + name + ".";
            return nullptr;
        }
    }
}

std::shared_ptr<const RecordedResponse> load (const LibrarySpace& space, juce::String& error)
{
    return decode (space, space.data, space.size, error, false);
}

std::shared_ptr<const RecordedResponse> loadSpatial (const LibrarySpace& space, juce::String& error)
{
    if (space.spatialData == nullptr)
        return nullptr;

    return decode (space, space.spatialData, space.spatialSize, error, true);
}

} // namespace library
} // namespace drenched
