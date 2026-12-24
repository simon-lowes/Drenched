#pragma once

#include "Presets.h"
#include "ReadyMade.h"

namespace drenched
{

/** The preset new instances open with, if the person chose one: kept per computer (Settings.h)
    as the list it is in and its name, never in a session. A session replaces everything it set. */
struct StartingPreset
{
    juce::String name; // empty: new instances open as Drenched comes
    bool ready = false; // one Drenched comes with, rather than the person's own

    bool operator== (const StartingPreset& other) const { return name == other.name && ready == other.ready; }

    /** As the settings file keeps it: "own:Vocal", "ready:Vocal plate", or nothing. */
    juce::String toString() const { return name.isEmpty() ? juce::String() : (ready ? "ready:" : "own:") + name; }

    static StartingPreset fromString (const juce::String& kept)
    {
        const auto list = kept.upToFirstOccurrenceOf (":", false, false);

        if (list != "ready" && list != "own")
            return {};

        return { kept.fromFirstOccurrenceOf (":", false, false), list == "ready" };
    }

    /** What it holds now, or an invalid tree if there is none, it has gone or it can't be read. */
    juce::ValueTree settings (const juce::File& folder) const
    {
        if (name.isEmpty())
            return {};

        if (ready)
        {
            const auto* preset = readyMade::find (name);
            return preset != nullptr ? readyMade::settings (*preset) : juce::ValueTree();
        }

        juce::String problem;
        const auto file = presets::find (folder, name);
        return file != juce::File() ? presets::read (file, problem) : juce::ValueTree();
    }
};

} // namespace drenched
