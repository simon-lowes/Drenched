#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <utility>
#include <vector>

namespace drenched
{

/** The presets Drenched comes with: starting points for common jobs, in the spaces it
    comes with. They are part of the plugin rather than files, so they can't be changed;
    one worth keeping changed is saved as a preset of the person's own. No session refers
    to them, so they can be reworded, added to and improved. */
struct ReadyMade
{
    const char* group;
    const char* name;
    const char* spaceId;
    float decay; // how long the space rings, as a multiple of its own decay

    /** The parameters it sets, in their own units. The pre-delay it leaves out is the
        space's own; any other, its default. */
    std::vector<std::pair<const char*, float>> values;
};

namespace readyMade
{
    /** Every one, in the order they are listed, the groups together. */
    const std::vector<ReadyMade>& all();

    /** The one with this name, or null. */
    const ReadyMade* find (const juce::String& name);

    /** Its settings, as a scene or a preset file holds them (SceneIDs). */
    juce::ValueTree settings (const ReadyMade& preset);
}

} // namespace drenched
