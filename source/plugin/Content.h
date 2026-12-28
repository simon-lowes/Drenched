#pragma once

#include <juce_core/juce_core.h>

#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace drenched
{

/** Drenched's own files: the page of its window, the recorded spaces and their pictures, the
    test sounds and the scene model. Each is found by its name alone, which no other has.

    On Windows and Linux they are all in the plugin's binary. On a Mac the large ones are files
    instead (DRENCHED_CONTENT_IN_FILES), as its installer holds four formats for two processors
    each: a copy in all eight made most of a download of 549 MB. They are looked for in the
    bundle itself first, so one that was built or copied with its files inside works wherever it
    is, and then where the installer puts them once for all four formats. */
namespace content
{
    struct Bytes
    {
        const char* data = nullptr;
        int size = 0;

        juce::String asText() const { return juce::String::fromUTF8 (data, size); }
    };

    /** A file's bytes, which stay where they are for as long as the process lasts; no data if
        there is no such file. Not on the audio thread. */
    Bytes find (const juce::String& name);

    /** How many of the files this build needs can't be found. Only a Mac whose shared folder was
        moved or deleted has any. Looks once and remembers. */
    int missing();
}

/** Files looked for in one folder after another, and mapped into memory rather than read: a
    recording takes up memory only once it is wanted. For any thread but the audio thread. */
class ContentFolders
{
public:
    explicit ContentFolders (std::vector<juce::File> inThisOrder);

    /** The file from the first folder that has it. Its bytes stay as they are for as long as
        this lasts, whatever becomes of the file meanwhile (an installer deletes the old files
        before it puts new ones there). */
    content::Bytes find (const juce::String& name);

    bool has (const juce::String& name) const;

private:
    juce::File fileFor (const juce::String& name) const;

    const std::vector<juce::File> folders;
    std::mutex lock;
    std::map<juce::String, std::unique_ptr<juce::MemoryMappedFile>> mapped;
};

} // namespace drenched
