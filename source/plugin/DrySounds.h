#pragma once

#include <drenched/TestSound.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>

namespace drenched
{

/** The dry recordings a space can be heard with while the host plays nothing: a few seconds
    each, made without a room (library/sounds, by tools/library/build_sounds.py). */
namespace drySounds
{
    /** Their ids, which are their files' names, in the order the interface lists them. */
    inline constexpr std::array<const char*, 6> ids { "drums", "snare", "guitar", "voice", "speech", "orchestra" };

    /** The one played until the person chooses another. */
    inline constexpr const char* first = ids[0];

    inline bool exists (const juce::String& id)
    {
        return std::any_of (ids.begin(), ids.end(), [&id] (const char* each) { return id == each; });
    }

    /** One of them at a sample rate, for TestSound; null if there is none by that id. It is
        read afresh each time, so not on the audio thread. */
    TestSound::Recording at (const juce::String& id, double sampleRate);
}

} // namespace drenched
