#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <new>
#include <utility>
#include <vector>

namespace drenched
{
    /** A file as the page hands it over: its name, and what is in it. */
    struct FileBytes
    {
        juce::String name;
        juce::MemoryBlock data;
    };

    /** A file dropped on the interface, as the page sends it: a start naming it and giving its
        size, then its bytes in base64 pieces, then an end (see app.js). The files of a set
        (see SplitFiles.h) are one drop too, their bytes one after the other. The web view can't
        tell the plugin where a dropped file is, only what is in it. Pieces of any other drop
        are ignored, so a drop that is replaced part way can't mix into the next. */
    class DroppedFile
    {
    public:
        /** The most the page sends; anything larger is loaded with the file chooser. */
        static constexpr juce::int64 largest = 512 * 1024 * 1024;

        /** Starts a drop. False, and nothing kept, for a size that can't be, or one there
            isn't the memory for (a 32-bit host has little room to spare). */
        bool start (int id, const juce::String& fileName, juce::int64 bytes, bool keepSettings)
        {
            return start (id, fileName, { { fileName, bytes } }, keepSettings);
        }

        /** The same for the files of a set, each with its name and size, under one name. */
        bool start (int id, const juce::String& setName, const std::vector<std::pair<juce::String, juce::int64>>& wanted, bool keepSettings)
        {
            *this = {};

            try
            {
                for (const auto& [fileName, bytes] : wanted)
                {
                    if (bytes < 0 || bytes > largest - static_cast<juce::int64> (total))
                    {
                        *this = {};
                        return false;
                    }

                    files.push_back ({ fileName, juce::MemoryBlock (static_cast<size_t> (bytes)) });
                    total += static_cast<size_t> (bytes);
                }
            }
            catch (const std::bad_alloc&)
            {
                *this = {};
                return false;
            }

            if (files.empty())
                return false;

            current = id;
            name = setName;
            keep = keepSettings;
            return true;
        }

        /** Adds the next piece. False, and the drop abandoned, when the piece isn't base64 or
            runs past the size the drop started with; true for a piece of another drop, which
            is ignored. */
        bool add (int id, const juce::String& base64)
        {
            if (! isCurrent (id))
                return true;

            juce::MemoryOutputStream piece;
            auto decoded = false;

            try
            {
                decoded = juce::Base64::convertFromBase64 (piece, base64);
            }
            catch (const std::bad_alloc&) {}

            if (! decoded || received + piece.getDataSize() > total)
            {
                *this = {};
                return false;
            }

            // One file's bytes end and the next one's begin wherever they do.
            const auto* from = static_cast<const char*> (piece.getData());

            for (auto left = piece.getDataSize(); left > 0;)
            {
                auto& into = files[filling].data;
                const auto here = std::min (left, into.getSize() - filled);
                into.copyFrom (from, static_cast<int> (filled), here);
                from += here;
                left -= here;
                filled += here;

                if (filled == into.getSize())
                {
                    ++filling;
                    filled = 0;
                }
            }

            received += piece.getDataSize();
            return true;
        }

        bool isCurrent (int id) const noexcept  { return current >= 0 && id == current; }

        /** Whether the drop with this id has all of its bytes. */
        bool complete (int id) const noexcept  { return isCurrent (id) && received == total; }

        void cancel (int id)                    { if (id == current) *this = {}; }

        const juce::String& fileName() const noexcept    { return name; }
        bool keepsSettings() const noexcept              { return keep; }

        /** The file's bytes, leaving nothing behind. */
        juce::MemoryBlock take()
        {
            auto all = takeAll();
            return all.empty() ? juce::MemoryBlock() : std::move (all.front().data);
        }

        /** The same for every file of the drop. */
        std::vector<FileBytes> takeAll()
        {
            auto all = std::move (files);
            *this = {};
            return all;
        }

    private:
        int current = -1;
        juce::String name;
        bool keep = false;
        std::vector<FileBytes> files;
        size_t total = 0, received = 0;
        size_t filling = 0, filled = 0; // the file the next byte is for, and what it has so far
    };
}
