#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <vector>

namespace drenched
{

/** A photograph, upright as the camera saw it, three bytes a pixel. */
struct Photo
{
    std::vector<std::uint8_t> rgb;
    int width = 0, height = 0;

    /** Reads a JPEG, PNG or GIF file, halved until neither side is over longest. With shorter
        above 0, a picture whose shorter side is then still longer than that is made as small as
        has it that long.
        Throws std::runtime_error, saying why in words for the person, if it can't be read.
        Slow for a large picture, and it holds every pixel at once: not on the message thread. */
    static Photo read (const juce::MemoryBlock& file, int longest, int shorter = 0);

    /** The same for a file on the disk, of up to largestFile bytes. */
    static Photo read (const juce::File& file, int longest, int shorter = 0, juce::int64 largestFile = 256 * 1024 * 1024);

    /** The picture made as dark as those of Drenched's own spaces, for the page to write over: a
        bright photograph is brought down to their mean by a curve that keeps what is in its
        shadows apart, a dark one hardly changes, a large bright place (a window, the sky) is held
        down more than the rest, and the corners fall away a little. */
    Photo dimmed() const;

    /** As a JPEG file, with nothing in it but the picture. */
    juce::MemoryBlock toJpeg (float quality) const;
};

} // namespace drenched
