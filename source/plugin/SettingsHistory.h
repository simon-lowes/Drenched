#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include <functional>
#include <vector>

namespace drenched
{

/** What the person has changed in the window, step by step, to undo and redo. Settings are
    given as a scene or preset holds them (DrenchedProcessor::currentSettings). A step keeps
    only what it changed, so undoing it leaves alone whatever has moved since: the host's
    automation, say. One drag, or a run of small changes to one control, is one step.

    It belongs to the processor, so it lasts while the window is closed, and is forgotten
    when the host loads a session. Message thread only. */
class SettingsHistory
{
public:
    /** Some settings at one end of a step: those in keys, at their values in settings (or
        without one there, if it has none). The mics are the key "rig". */
    struct Change
    {
        juce::StringArray keys;
        juce::ValueTree settings;
        juce::String label; // what the step changed, for the button: "Mix"
    };

    /** Which changes belong with the one before them. */
    enum class Join
    {
        nearby,  // the same settings again within a moment: a wheel, an arrow key held down
        held,    // while a control is held, everything since it was taken
        follows, // the rest of a change that came in two messages, such as a new space
        never
    };

    using Namer = std::function<juce::String (const juce::StringArray& keys)>;

    /** Notes a change from before to after; nothing is kept if they are the same. */
    void record (const juce::ValueTree& before, const juce::ValueTree& after, Join join, const Namer& nameOf);

    /** The next change starts a step of its own. */
    void close() noexcept { closed = true; }

    void clear();

    /** How often it has been cleared, which tells whether the settings are still of the same session. */
    int timesCleared() const noexcept { return cleared; }

    bool canUndo() const noexcept { return position > 0; }
    bool canRedo() const noexcept { return position < steps.size(); }

    juce::String undoLabel() const { return canUndo() ? steps[position - 1].label : juce::String(); }
    juce::String redoLabel() const { return canRedo() ? steps[position].label : juce::String(); }

    /** Steps back or forward, returning what to set. Only when canUndo or canRedo. */
    Change undo();
    Change redo();

    /** What differs between two sets of settings. */
    static juce::StringArray differences (const juce::ValueTree& a, const juce::ValueTree& b);

    /** Settings with a change made to them. */
    static juce::ValueTree with (const juce::ValueTree& settings, const Change& change);

    static constexpr size_t mostSteps = 100;
    static inline const juce::Identifier mics { "rig" };

    std::function<double()> now = [] { return juce::Time::getMillisecondCounterHiRes(); }; // the tests' own clock

private:
    struct Step
    {
        juce::StringArray keys;
        juce::ValueTree before, after;
        juce::String label;
    };

    std::vector<Step> steps;
    size_t position = 0; // the steps before it are done, those from it on undone
    bool closed = true;
    double lastChange = 0.0;
    int cleared = 0;
};

} // namespace drenched
