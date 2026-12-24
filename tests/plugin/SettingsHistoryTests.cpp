#include <catch2/catch_test_macros.hpp>

#include <Parameters.h>
#include <RigState.h>
#include <SettingsHistory.h>

using namespace drenched;
using Join = SettingsHistory::Join;

namespace
{
    juce::ValueTree settings (double mix, double size = 100.0, const char* space = "a")
    {
        juce::ValueTree tree (SceneIDs::scene);
        tree.setProperty (ParamIDs::mix, mix, nullptr);
        tree.setProperty (ParamIDs::size, size, nullptr);
        tree.setProperty (SceneIDs::spaceId, space, nullptr);
        return tree;
    }

    juce::ValueTree withMic (juce::ValueTree tree, double x, int rev)
    {
        juce::ValueTree kept (rig::tree), mic ("mic");
        kept.setProperty ("rev", rev, nullptr);
        mic.setProperty ("x", x, nullptr);
        kept.appendChild (mic, nullptr);
        tree.appendChild (kept, nullptr);
        return tree;
    }

    struct History : SettingsHistory
    {
        History() { now = [this] { return time; }; }

        void note (const juce::ValueTree& before, const juce::ValueTree& after, Join join = Join::nearby)
        {
            record (before, after, join, [] (const juce::StringArray& keys) { return keys.joinIntoString ("+"); });
        }

        double time = 0.0;
    };
}

TEST_CASE ("Undo and redo step through changes, each touching only what it changed", "[history]")
{
    History h;
    CHECK_FALSE (h.canUndo());
    h.note (settings (20), settings (20));
    CHECK_FALSE (h.canUndo()); // nothing changed

    h.note (settings (20), settings (50));
    h.time += 5000;
    h.note (settings (50), settings (50, 80));
    CHECK (h.undoLabel() == "size");

    // The host has moved Mix since: undoing Size leaves it there.
    auto now = SettingsHistory::with (settings (66, 80), h.undo());
    CHECK (SettingsHistory::differences (now, settings (66, 100)).isEmpty());
    CHECK (h.redoLabel() == "size");
    CHECK (h.undoLabel() == "mix");

    now = SettingsHistory::with (now, h.undo());
    CHECK (SettingsHistory::differences (now, settings (20, 100)).isEmpty());
    CHECK_FALSE (h.canUndo());

    now = SettingsHistory::with (now, h.redo());
    now = SettingsHistory::with (now, h.redo());
    CHECK (SettingsHistory::differences (now, settings (50, 80)).isEmpty());
    CHECK_FALSE (h.canRedo());

    // A new change after an undo: what was undone is gone.
    h.undo();
    h.note (settings (50), settings (51));
    CHECK_FALSE (h.canRedo());

    h.clear();
    CHECK_FALSE (h.canUndo());
}

TEST_CASE ("Changes that belong together are one step", "[history]")
{
    History h;

    SECTION ("a drag, however slow, until the control is taken again")
    {
        for (int i = 0; i < 5; ++i, h.time += 3000)
            h.note (settings (20 + i), settings (21 + i), Join::held);

        h.close();
        h.note (settings (25), settings (30), Join::held);
        CHECK (static_cast<double> (h.undo().settings[ParamIDs::mix]) == 25.0);
        CHECK (static_cast<double> (h.undo().settings[ParamIDs::mix]) == 20.0);
        CHECK_FALSE (h.canUndo());
    }

    SECTION ("a run of wheel clicks, but not one after a pause, nor another control")
    {
        h.note (settings (20), settings (21));
        h.time += 300;
        h.note (settings (21), settings (22));
        h.time += 300;
        h.note (settings (22), settings (22, 90)); // another control
        h.time += 600;
        h.note (settings (22, 90), settings (22, 80));
        CHECK (static_cast<double> (h.undo().settings[ParamIDs::size]) == 90.0);
        CHECK (static_cast<double> (h.undo().settings[ParamIDs::size]) == 100.0);
        CHECK (static_cast<double> (h.undo().settings[ParamIDs::mix]) == 20.0);
        CHECK_FALSE (h.canUndo());
    }

    SECTION ("a space and the settings it brought")
    {
        h.note (settings (20), settings (20, 90));
        h.time += 2;
        h.note (settings (20, 90), settings (20, 90, "b"), Join::follows);
        const auto change = h.undo();
        CHECK (SettingsHistory::differences (SettingsHistory::with (settings (20, 90, "b"), change), settings (20)).isEmpty());
        CHECK_FALSE (h.canUndo());
    }

    SECTION ("a control clicked on and off again at once is no step")
    {
        h.note (settings (20), settings (30));
        h.note (settings (30), settings (20));
        CHECK_FALSE (h.canUndo());
    }

    SECTION ("a change after an undo starts afresh")
    {
        h.note (settings (20), settings (30));
        h.time += 5000;
        h.note (settings (30), settings (40));
        h.undo();
        h.note (settings (30), settings (35));
        CHECK (static_cast<double> (h.undo().settings[ParamIDs::mix]) == 30.0);
        CHECK (static_cast<double> (h.undo().settings[ParamIDs::mix]) == 20.0);
    }
}

TEST_CASE ("The mics are undone whole, and their count of edits is no change", "[history]")
{
    History h;
    const auto none = settings (20), one = withMic (settings (20), 1.0, 1), moved = withMic (settings (20), 2.0, 2);
    h.note (one, withMic (settings (20), 1.0, 7));
    CHECK_FALSE (h.canUndo());

    h.note (none, one, Join::never);
    h.note (one, moved, Join::never);
    auto now = SettingsHistory::with (moved, h.undo());
    CHECK (SettingsHistory::differences (now, one).isEmpty());
    now = SettingsHistory::with (now, h.undo());
    CHECK_FALSE (now.getChildWithName (rig::tree).isValid());
}

TEST_CASE ("Only so many steps are kept, the oldest forgotten first", "[history]")
{
    History h;

    for (int i = 0; i < static_cast<int> (SettingsHistory::mostSteps) + 10; ++i)
        h.note (settings (i), settings (i + 1), Join::never);

    double oldest = -1.0;
    size_t steps = 0;

    for (; h.canUndo(); ++steps)
        oldest = h.undo().settings[ParamIDs::mix];

    CHECK (steps == SettingsHistory::mostSteps);
    CHECK (oldest == 10.0);
}
