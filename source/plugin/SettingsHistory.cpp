#include "SettingsHistory.h"

#include "Parameters.h"
#include "RigState.h"

namespace drenched
{

namespace
{
    constexpr double nearbyMs = 500.0, followsMs = 100.0;

    /** Copies one setting, or its absence, from one set of settings to another. */
    void copySetting (const juce::ValueTree& from, juce::ValueTree& to, const juce::String& key)
    {
        if (key != SettingsHistory::mics.toString())
        {
            if (from.hasProperty (key))
                to.setProperty (key, from.getProperty (key), nullptr);
            else
                to.removeProperty (key, nullptr);

            return;
        }

        to.removeChild (to.getChildWithName (rig::tree), nullptr);

        if (const auto kept = from.getChildWithName (rig::tree); kept.isValid())
            to.appendChild (kept.createCopy(), nullptr);
    }

    /** The rig without its count of edits, which goes up even when a mic goes back where it was. */
    juce::ValueTree rigOf (const juce::ValueTree& settings)
    {
        auto kept = settings.getChildWithName (rig::tree).createCopy();

        if (kept.isValid())
            kept.removeProperty ("rev", nullptr);

        return kept;
    }

    bool isEmptyRig (const juce::ValueTree& tree) { return tree.getNumChildren() == 0; }
}

juce::StringArray SettingsHistory::differences (const juce::ValueTree& a, const juce::ValueTree& b)
{
    juce::StringArray keys;

    for (int i = 0; i < a.getNumProperties(); ++i)
        if (const auto name = a.getPropertyName (i); ! b.hasProperty (name) || a.getProperty (name) != b.getProperty (name))
            keys.add (name.toString());

    for (int i = 0; i < b.getNumProperties(); ++i)
        if (const auto name = b.getPropertyName (i); ! a.hasProperty (name))
            keys.add (name.toString());

    const auto rigA = rigOf (a), rigB = rigOf (b);

    if (! (isEmptyRig (rigA) && isEmptyRig (rigB)) && ! rigA.isEquivalentTo (rigB))
        keys.add (mics.toString());

    return keys;
}

juce::ValueTree SettingsHistory::with (const juce::ValueTree& settings, const Change& change)
{
    auto result = settings.createCopy();

    for (const auto& key : change.keys)
        copySetting (change.settings, result, key);

    return result;
}

void SettingsHistory::record (const juce::ValueTree& before, const juce::ValueTree& after, Join join, const Namer& nameOf)
{
    const auto keys = differences (before, after);

    if (keys.isEmpty())
        return;

    const auto time = now();
    const auto since = time - lastChange;
    lastChange = time;
    steps.resize (position); // what was undone can't be redone after a new change

    const auto sameKeys = [&]
    {
        for (const auto& key : keys)
            if (! steps.back().keys.contains (key))
                return false;

        return true;
    };

    const auto joins = ! steps.empty() && ! closed
                       && (join == Join::held
                           || (join == Join::follows && since < followsMs)
                           || (join != Join::never && since < nearbyMs && sameKeys()));
    closed = false;

    if (! joins)
    {
        if (steps.size() >= mostSteps)
            steps.erase (steps.begin());

        steps.push_back ({ {}, juce::ValueTree (SceneIDs::scene), juce::ValueTree (SceneIDs::scene), {} });
    }

    auto& step = steps.back();

    for (const auto& key : keys)
    {
        if (! step.keys.contains (key))
        {
            step.keys.add (key);
            copySetting (before, step.before, key);
        }

        copySetting (after, step.after, key);
    }

    // A control brought back to where it was has changed nothing. While it is still held
    // the step stays, as it may move again.
    if (join != Join::held && differences (step.before, step.after).isEmpty())
    {
        steps.pop_back();
        closed = true;
    }
    else
    {
        step.label = nameOf (step.keys);
    }

    position = steps.size();
}

void SettingsHistory::clear()
{
    steps.clear();
    position = 0;
    closed = true;
    ++cleared;
}

SettingsHistory::Change SettingsHistory::undo()
{
    jassert (canUndo());
    closed = true;
    const auto& step = steps[--position];
    return { step.keys, step.before, step.label };
}

SettingsHistory::Change SettingsHistory::redo()
{
    jassert (canRedo());
    closed = true;
    const auto& step = steps[position++];
    return { step.keys, step.after, step.label };
}

} // namespace drenched
