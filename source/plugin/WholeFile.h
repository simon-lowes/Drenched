#pragma once

#include <juce_core/juce_core.h>

/*  Saving a file whole or not at all. juce::File's replaceWithData and replaceWithText don't
    look at whether the write went through: on a full disk they leave the file cut short, in
    place of what it held, and answer that all is well. Its copyFileTo does the same on
    Linux. */
namespace drenched::wholeFile
{
    /** Saves a file of so many bytes (above 0) in place of what is there. False when that
        fails, as on a full disk, and then what was there still is. */
    inline bool write (const juce::File& file, const void* data, size_t bytes)
    {
        const juce::TemporaryFile part (file, juce::TemporaryFile::useHiddenFile);

        return part.getFile().appendData (data, bytes)
               && part.getFile().getSize() == static_cast<juce::int64> (bytes) // what waits to be written until the file is closed isn't answered for
               && part.overwriteTargetFileWithTemporary();
    }

    inline bool write (const juce::File& file, const juce::MemoryBlock& data) { return write (file, data.getData(), data.getSize()); }
    inline bool write (const juce::File& file, const juce::String& text) { return write (file, text.toRawUTF8(), text.getNumBytesAsUTF8()); }

    /** Copies a file over another, on the same terms. */
    inline bool copy (const juce::File& file, const juce::File& to)
    {
        const juce::TemporaryFile part (to, juce::TemporaryFile::useHiddenFile);

        return file.copyFileTo (part.getFile())
               && part.getFile().getSize() == file.getSize()
               && part.overwriteTargetFileWithTemporary();
    }
}
