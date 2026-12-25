#pragma once

#include <optional>

#include <drenched/RecordedResponse.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>
#include <mutex>
#include <vector>

namespace drenched
{

/** A recorded space bundled with the plugin: an impulse response from library/ir and
    its entry in library/library.json (name, where and how it was recorded, credit and
    licence, and its measured decay and size for the interface). */
struct LibrarySpace
{
    juce::String id;
    juce::var info;            // the manifest entry, passed to the interface as it is
    const char* data = nullptr; // the FLAC file, embedded in the binary
    int size = 0;

    // Its B-format original (library/ir/<id>.foa.flac, AmbiX), for the rig's mics at the
    // captured spot; null for a space not captured in B-format. info["spatial"] says so.
    const char* spatialData = nullptr;
    int spatialSize = 0;

    // A space published after this build and downloaded (see NewerSpaces.h): its files,
    // read into memory, which data and spatialData point into. Null for a bundled space.
    std::shared_ptr<const juce::MemoryBlock> file, spatialFile;
};

namespace library
{
    /** Every bundled recording, in the manifest's order. Built once, on first use. */
    const std::vector<LibrarySpace>& spaces();

    /** The spaces published after this build that have been downloaded, in the order
        they were added. They last as long as the process: pointers to them stay good. */
    std::vector<const LibrarySpace*> downloaded();

    /** Adds a downloaded space: its manifest entry and its files (the B-format one may be
        empty). Returns it, or null if a space with its id is there already or a file
        isn't FLAC. Not on the audio thread. */
    const LibrarySpace* add (const juce::var& info, juce::MemoryBlock recording, juce::MemoryBlock spatial);

    /** How many spaces add() has added: goes up, never down. */
    int added();

    /** The space with this id, bundled or downloaded, or null. */
    const LibrarySpace* find (const juce::String& id);

    /** The manifest entries, bundled then downloaded, for the interface. */
    juce::var forInterface();

    /** Decodes and prepares a bundled recording. Allocates; never on the audio thread.
        Returns null (with the reason in `error`) only if the build embedded a bad file. */
    std::shared_ptr<const RecordedResponse> load (const LibrarySpace& space, juce::String& error);

    /** Decodes and prepares a space's B-format original, or returns null for a space
        without one (or, with the reason in `error`, a bad file). Allocates. */
    std::shared_ptr<const RecordedResponse> loadSpatial (const LibrarySpace& space, juce::String& error);
}

/** Reads an impulse response from an audio reader and prepares it, up to 31 seconds of
    it, as B-format when `bFormat` says so, or as a library space's spot capture (four or
    eight AmbiX channels, prepareSpotCapture()) with `spotCapture`. `speakers` says which
    speaker each channel is for when that is known; otherwise it goes by the file's own
    layout or its number of channels. With two `sources` the channels are a whole surround
    or B-format recording of a source on the left, then one of a source on the right, and
    `speakers` those of one of them. `displayName` names it in error messages. `goodFor` is how
    many seconds of it are known to be a room's own, if any are (see measureRecordedEnd()). On
    failure returns null and says why. */
std::shared_ptr<const RecordedResponse> prepareFromReader (juce::AudioFormatReader& reader, const juce::String& name,
                                                           const juce::String& displayName, juce::String& error,
                                                           std::optional<AmbisonicFormat> bFormat = std::nullopt,
                                                           bool spotCapture = false,
                                                           const SpeakerLayout& speakers = {},
                                                           int sources = 1,
                                                           std::optional<double> goodFor = std::nullopt);

} // namespace drenched
