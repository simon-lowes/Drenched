#include "MessageLoop.h"
#include "PageTestHelpers.h"

#include <LicenceManager.h>
#include <OwnFiles.h>
#include <PageMessages.h>
#include <Photo.h>
#include <Settings.h>

#include <drenched/SceneNet.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>

using namespace drenched;
using Catch::Matchers::ContainsSubstring;

/*  The window's side of the bridge to the page (PageMessages): what each event the page
    sends does to the parameters, the gestures the host sees, the interface state, the
    scenes, the licence and the window. Messages are written as the page writes them and
    parsed as JSON, so numbers, true and null arrive as they do from the web view.

    The record the interface tests check the page against, tests/ui/bridge.json (every
    parameter with its range, and every event name each side uses), is made here: the
    last test fails when it is out of date, and DRENCHED_UPDATE_SESSIONS=1 rewrites it. */

namespace
{
    /** What a host hears of change gestures and values, per parameter id. */
    struct Host final : juce::AudioProcessorListener
    {
        explicit Host (DrenchedProcessor& p) : processor (p) { processor.addListener (this); }
        ~Host() override { processor.removeListener (this); }

        juce::String idOf (int index) const
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (processor.getParameters()[index]);
            return ranged != nullptr ? ranged->paramID : juce::String();
        }

        void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float) override { ++changes[idOf (index)]; }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int index) override { ++begins[idOf (index)]; ++holding[idOf (index)]; }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int index) override { ++ends[idOf (index)]; --holding[idOf (index)]; }

        bool holdsNothing() const
        {
            for (const auto& [id, count] : holding)
                if (count != 0)
                    return false;

            return true;
        }

        DrenchedProcessor& processor;
        std::map<juce::String, int> changes, begins, ends, holding;
    };

    /** A licence manager that never reads the computer's licence file or reaches the server. */
    struct OfflineLicence
    {
        OfflineLicence()
        {
            LicenceManager::Environment e;
            e.today = [] { return std::int64_t { 20758 }; };
            e.file = file;
            e.post = [] (const juce::String&, const juce::var&) { return LicenceManager::Reply {}; };
            manager = std::make_unique<LicenceManager> (e);
        }

        ~OfflineLicence()
        {
            manager.reset();
            file.deleteFile();
        }

        juce::File file = testing::ownTempFile ("drenched-page", ".licence");
        std::unique_ptr<LicenceManager> manager;
    };

    /** A plugin, a window and the messages between them. */
    struct Bridge
    {
        explicit Bridge (juce::AudioProcessor::WrapperType loadedAs = juce::AudioProcessor::wrapperType_Undefined)
            : plugin (loadedAs), watch (plugin->getState()), messages (*plugin, *licence.manager, reports, watch, window, importFolder, crashFolder, presetFolder) {}
        ~Bridge() { importFolder.getParentDirectory().deleteRecursively(); crashFolder.getParentDirectory().deleteRecursively(); presetFolder.getParentDirectory().deleteRecursively(); }

        bool send (const juce::String& name, const juce::String& json = "{}") { return messages.handle (name, testing::fromPage (json)); }

        float plain (const juce::String& id) { return plugin->getState().getRawParameterValue (id)->load(); }

        juce::var ui (const juce::Identifier& key) { return plugin->getUiState().getProperty (key); }

        testing::Plugin plugin;
        OfflineLicence licence;
        ParameterWatch watch;
        testing::FakeWindow window;
        juce::File importFolder = testing::ownTempFile ("drenched-page-drops").getChildFile ("Imported");
        juce::File crashFolder = testing::ownTempFile ("drenched-page-crashes").getChildFile ("Crash reports");
        juce::File presetFolder = testing::ownTempFile ("drenched-page-presets").getChildFile ("Presets");
        // The relay, answering 200 to everything; what it was sent is kept.
        std::shared_ptr<juce::StringArray> posted = std::make_shared<juce::StringArray>();
        std::shared_ptr<std::atomic<int>> relayStatus = std::make_shared<std::atomic<int>> (200);
        ReportSender reports { [posted = posted, status = relayStatus] (const juce::String& json)
                               {
                                   static std::mutex lock;
                                   const std::lock_guard guard (lock);
                                   posted->add (json);
                                   return status->load();
                               } };
        PageMessages messages;
    };

    juce::RangedAudioParameter& parameter (Bridge& b, const juce::String& id)
    {
        auto* p = b.plugin->getState().getParameter (id);
        REQUIRE (p != nullptr);
        return *p;
    }

    bool updating() { return std::getenv ("DRENCHED_UPDATE_SESSIONS") != nullptr; }

    bool near (float a, float b) { return std::abs (a - b) <= 1.0e-3f * std::max (1.0f, std::abs (b)); }
}

TEST_CASE ("params sets each parameter to the plain value the page sends", "[bridge]")
{
    Bridge b;
    Host host (*b.plugin);

    for (const auto& id : ParamIDs::all())
    {
        INFO (id);
        auto& p = parameter (b, id);

        // A value the parameter can hold, written in its own units, not the host's 0 to 1.
        const auto wanted = p.convertFrom0to1 (p.convertTo0to1 (p.convertFrom0to1 (0.37f)));
        REQUIRE (b.send ("params", "{\"" + id + "\": " + juce::String (wanted, 6) + "}"));

        CHECK (near (b.plain (id), wanted));

        // One gesture around it, so a host writing automation in touch mode takes it.
        CHECK (host.begins[id] == 1);
        CHECK (host.ends[id] == 1);
    }

    CHECK (host.holdsNothing());

    SECTION ("plain, so a value in the host's 0 to 1 means that value")
    {
        b.send ("params", R"({"size": 1, "output": 0.5, "wetHighCut": 0.9})");
        CHECK (near (b.plain (ParamIDs::size), 50.0f)); // the lowest size there is, not the largest
        CHECK (near (b.plain (ParamIDs::output), 0.5f));
        CHECK (near (b.plain (ParamIDs::wetHighCut), 1000.0f));
    }

    SECTION ("several in one message")
    {
        b.send ("params", R"({"mix": 12, "predelay": 40, "freeze": 1, "decay1k": 4.5})");
        CHECK (near (b.plain (ParamIDs::mix), 12.0f));
        CHECK (near (b.plain (ParamIDs::predelay), 40.0f));
        CHECK (near (b.plain (ParamIDs::freeze), 1.0f));
        CHECK (near (b.plain (ParamIDs::decay[4]), 4.5f));
    }

    SECTION ("past either end, the nearest end")
    {
        b.send ("params", R"({"mix": 250, "output": -100})");
        CHECK (near (b.plain (ParamIDs::mix), 100.0f));
        CHECK (near (b.plain (ParamIDs::output), -24.0f));
    }
}

TEST_CASE ("params ignores ids it doesn't know and values that aren't numbers", "[bridge]")
{
    Bridge b;
    Host host (*b.plugin);
    const auto mix = b.plain (ParamIDs::mix), size = b.plain (ParamIDs::size), output = b.plain (ParamIDs::output);

    CHECK (b.send ("params", R"({"Mix": 90, "nosuch": 1, "mix": "50", "size": true, "output": null, "decay1k": [2], "predelay": {"v": 3}})"));
    CHECK (b.send ("params", R"([1, 2, 3])"));
    CHECK (b.send ("params", R"("mix")"));

    CHECK (near (b.plain (ParamIDs::mix), mix));
    CHECK (near (b.plain (ParamIDs::size), size));
    CHECK (near (b.plain (ParamIDs::output), output));
    CHECK (host.changes.empty());
    CHECK (host.begins.empty());
    CHECK (b.window.calls() == 0);
}

TEST_CASE ("What the page sets isn't sent back to it, and what the host sets is", "[bridge]")
{
    Bridge b;
    b.watch.takeChanges (false, [] (const juce::String&, float) {});
    REQUIRE_FALSE (b.watch.anyChanged());

    b.send ("params", R"({"mix": 64})");
    CHECK_FALSE (b.watch.anyChanged());

    auto& mix = parameter (b, ParamIDs::mix);
    mix.setValueNotifyingHost (mix.convertTo0to1 (20.0f));
    CHECK (b.watch.anyChanged());
}

TEST_CASE ("A drag takes its controls once and lets them go when it ends, or when the page reloads", "[bridge][gestures]")
{
    Bridge b;
    Host host (*b.plugin);

    b.send ("gesture", R"({"ids": ["mix", "decay63", "decay125", "nosuch"], "begin": true})");
    CHECK (host.begins[ParamIDs::mix] == 1);
    CHECK (host.begins[ParamIDs::decay[0]] == 1);
    CHECK (host.begins[ParamIDs::decay[1]] == 1);
    CHECK (b.messages.heldControls().isHeld (ParamIDs::mix));

    // Values during the drag are inside its gesture: no gesture each.
    b.send ("params", R"({"mix": 10})");
    b.send ("params", R"({"mix": 20, "decay63": 3})");
    b.send ("gesture", R"({"ids": ["mix"], "begin": true})");
    CHECK (host.begins[ParamIDs::mix] == 1);
    CHECK (host.ends[ParamIDs::mix] == 0);
    CHECK (near (b.plain (ParamIDs::mix), 20.0f));

    SECTION ("the drag ends")
    {
        b.send ("gesture", R"({"ids": ["mix", "decay63", "decay125"], "begin": false})");
        b.send ("gesture", R"({"ids": ["mix"], "begin": false})");
        CHECK (host.ends[ParamIDs::mix] == 1);
        CHECK (host.holdsNothing());
        CHECK (b.window.ready == 0);
    }

    SECTION ("the page reloads mid-drag, and can't end it")
    {
        CHECK (b.send ("ready"));
        CHECK (host.holdsNothing());
        CHECK_FALSE (b.messages.heldControls().isHeld (ParamIDs::mix));
        CHECK (b.window.ready == 1);
    }

    SECTION ("the window closes mid-drag")
    {
        {
            PageMessages other (*b.plugin, *b.licence.manager, b.reports, b.watch, b.window, b.importFolder, b.crashFolder, b.presetFolder);
            other.handle ("gesture", testing::fromPage (R"({"ids": ["size"], "begin": true})"));
            CHECK (host.holding[ParamIDs::size] == 1);
        }

        CHECK (host.holding[ParamIDs::size] == 0);
    }
}

TEST_CASE ("ui sets the interface state the page owns, and nothing else", "[bridge]")
{
    Bridge b (juce::AudioProcessor::wrapperType_Standalone); // which has a tempo of its own besides
    auto tree = b.plugin->getUiState();

    // While it is set, the window knows not to send it back (DrenchedEditor::valueTreePropertyChanged).
    struct Watcher final : juce::ValueTree::Listener
    {
        explicit Watcher (const PageMessages& m) : messages (m) {}
        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& key) override { seen[key.toString()] = messages.isSettingInterface(); }
        const PageMessages& messages;
        std::map<juce::String, bool> seen;
    } watcher (b.messages);

    tree.addListener (&watcher);

    REQUIRE (b.send ("ui", R"({"spaceId": "chapel", "locks": "mix,decay", "mode": "stage", "view": "section",
                               "speakers": "-3 10;0 0", "skin": "catalogue", "graph": "eq", "morphSpace": "modelled-room", "tempo": 96.5})"));
    CHECK (b.ui (UiIDs::spaceId) == "chapel");
    CHECK (b.ui (UiIDs::morphSpace) == "modelled-room");
    CHECK (b.ui (UiIDs::graph) == "eq");
    CHECK (b.ui (UiIDs::locks) == "mix,decay");
    CHECK (b.ui (UiIDs::mode) == "stage");
    CHECK (b.ui (UiIDs::view) == "section");
    CHECK (b.ui (UiIDs::speakers) == "-3 10;0 0");
    CHECK (b.ui (UiIDs::skin) == "catalogue");
    CHECK (b.window.looks == juce::StringArray { "catalogue" });
    CHECK (b.plugin->ownTempo() == 96.5);
    CHECK_FALSE (b.messages.isSettingInterface());

    // Every key the page may send is one that is set, and set while the window knows it.
    for (const auto& key : PageMessages::interfaceKeys())
    {
        INFO (key);
        CHECK (watcher.seen.count (key) == 1);
        CHECK (watcher.seen[key]);
    }

    CHECK (watcher.seen.size() == static_cast<size_t> (PageMessages::interfaceKeys().size()));

    SECTION ("unknown keys, and keys the plugin sets itself, are refused")
    {
        watcher.seen.clear();
        const auto before = tree.createCopy();

        b.send ("ui", R"({"width": 2400, "irPath": "/etc/passwd", "irName": "x", "irError": "x", "irEvent": 9,
                         "space": 3, "lx": 10, "Skin": "aperture", "spaceID": "hall", "nosuch": "x"})");

        CHECK (watcher.seen.empty());
        CHECK (tree.isEquivalentTo (before));
        CHECK (b.window.looks.size() == 1);
    }

    SECTION ("speaker trims are kept to 1024 characters")
    {
        b.send ("ui", "{\"speakers\": \"" + juce::String::repeatedString ("-3 10;", 400) + "\"}");
        CHECK (b.ui (UiIDs::speakers).toString().length() == 1024);
    }

    SECTION ("the graph is one of the two there are; anything else is the decay graph")
    {
        b.send ("ui", R"({"graph": "decay"})");
        CHECK (b.ui (UiIDs::graph) == "decay");

        for (const auto* json : { R"({"graph": "EQ"})", R"({"graph": 1})", R"({"graph": ["eq"]})", R"({"graph": null})" })
        {
            INFO (json);
            b.send ("ui", R"({"graph": "eq"})");
            b.send ("ui", json);
            CHECK (b.ui (UiIDs::graph) == "decay");
        }

        b.send ("ui", "{\"graph\": \"" + juce::String::repeatedString ("eq", 100000) + "\"}");
        CHECK (b.ui (UiIDs::graph) == "decay");
    }

    SECTION ("the tempo stays one, and a plugin takes none but its host's")
    {
        for (const auto* json : { R"({"tempo": 0})", R"({"tempo": "fast"})", R"({"tempo": null})", R"({"tempo": [90]})", R"({"tempo": 1e300})" })
        {
            INFO (json);
            b.send ("ui", json);
            CHECK (b.plugin->ownTempo() == 96.5);
        }

        Bridge inHost;
        inHost.send ("ui", R"({"tempo": 96.5})");
        CHECK_FALSE (inHost.plugin->getUiState().hasProperty (UiIDs::tempo));
    }

    tree.removeListener (&watcher);
}

TEST_CASE ("The scene messages store, rename, delete and recall scenes", "[bridge][scenes]")
{
    Bridge b;
    const auto names = [&b]
    {
        juce::StringArray out;
        const auto list = b.plugin->sceneList();

        for (const auto& scene : *list.getArray())
            out.add (scene["number"].toString() + " " + scene["name"].toString());

        return out;
    };

    b.send ("params", R"({"mix": 42})");
    REQUIRE (b.send ("sceneStore", R"({"number": 0, "name": ""})"));
    CHECK (names() == juce::StringArray { "1 Scene 1" }); // named for its number
    CHECK (near (b.plain (ParamIDs::scene), 1.0f)); // a new scene is the one playing
    CHECK (b.window.interface == 1);

    b.send ("params", R"({"mix": 7})");
    b.send ("sceneStore", R"({"number": 0, "name": "Wide"})");
    CHECK (names() == juce::StringArray { "1 Scene 1", "2 Wide" });
    CHECK (near (b.plain (ParamIDs::scene), 2.0f));

    b.send ("sceneRename", R"({"number": 1, "name": "Close"})");
    CHECK (names() == juce::StringArray { "1 Close", "2 Wide" });

    b.send ("sceneRecall", R"({"number": 1})");
    CHECK (near (b.plain (ParamIDs::mix), 42.0f));
    CHECK (near (b.plain (ParamIDs::scene), 1.0f));

    // Updating a scene keeps the one playing.
    b.send ("params", R"({"mix": 55})");
    b.send ("sceneStore", R"({"number": 2})");
    CHECK (near (b.plain (ParamIDs::scene), 1.0f));
    b.send ("sceneRecall", R"({"number": 2})");
    CHECK (near (b.plain (ParamIDs::mix), 55.0f));

    b.send ("sceneDelete", R"({"number": 1})");
    CHECK (names() == juce::StringArray { "2 Wide" });

    // Each one has the window send the page the new list.
    CHECK (b.window.interface == 7);

    SECTION ("a scene that isn't there changes nothing")
    {
        b.send ("sceneRecall", R"({"number": 9})");
        b.send ("sceneDelete", R"({"number": 9})");
        b.send ("sceneRecall", R"({})");
        CHECK (names() == juce::StringArray { "2 Wide" });
        CHECK (near (b.plain (ParamIDs::mix), 55.0f));
    }
}

TEST_CASE ("Undo and redo take back what the page changed, tell it what is next, and leave the rest alone", "[bridge][history]")
{
    Bridge b;
    Host host (*b.plugin);
    double time = 0.0;
    b.plugin->history().now = [&time] { return time; };
    b.send ("ready");

    const auto offered = [&b] (const char* which)
    {
        for (auto message = b.window.sent.rbegin(); message != b.window.sent.rend(); ++message)
            if (message->first == "history")
                return message->second[which].toString();

        return juce::String ("never sent");
    };

    CHECK (offered ("undo").isEmpty());
    b.send ("undo"); // nothing to undo
    const auto mix = b.plain (ParamIDs::mix);
    const auto space = b.ui (UiIDs::spaceId).toString();

    // One drag of Mix, in three messages.
    b.send ("gesture", R"({"ids": ["mix"], "begin": true})");

    for (const auto* json : { R"({"mix": 60})", R"({"mix": 70})", R"({"mix": 80})" })
    {
        b.send ("params", json);
        time += 2000;
    }

    b.send ("undo"); // not under the pointer
    CHECK (near (b.plain (ParamIDs::mix), 80.0f));
    b.send ("gesture", R"({"ids": ["mix"], "begin": false})");
    CHECK (offered ("undo") == parameter (b, ParamIDs::mix).getName (64));

    SECTION ("a control goes back in one step, as one change to the host, and nothing else is told")
    {
        parameter (b, ParamIDs::size).setValueNotifyingHost (1.0f); // the host's automation
        const auto automated = b.plain (ParamIDs::size);
        host.begins.clear();
        host.ends.clear();
        b.send ("undo");
        CHECK (near (b.plain (ParamIDs::mix), mix));
        CHECK (near (b.plain (ParamIDs::size), automated));
        CHECK (host.begins[ParamIDs::mix] == 1);
        CHECK (host.begins.size() == 1);
        CHECK (host.holdsNothing());
        CHECK (offered ("undo").isEmpty());
        CHECK (offered ("done").startsWith ("Undone: "));

        b.send ("redo");
        CHECK (near (b.plain (ParamIDs::mix), 80.0f));
        CHECK (offered ("redo").isEmpty());
    }

    SECTION ("a space comes back with the settings it had")
    {
        b.send ("params", R"({"decay500": 9, "predelay": 44})");
        time += 1;
        b.send ("ui", R"({"spaceId": "algorithm-plate"})");
        CHECK (offered ("undo") == "Space");
        b.send ("undo");
        CHECK (b.ui (UiIDs::spaceId).toString() == space);
        CHECK_FALSE (near (b.plain (ParamIDs::predelay), 44.0f));
        CHECK (near (b.plain (ParamIDs::mix), 80.0f));
        b.send ("redo");
        CHECK (b.ui (UiIDs::spaceId).toString() == "algorithm-plate");
        CHECK (near (b.plain (ParamIDs::predelay), 44.0f));
    }

    SECTION ("a preset is one step")
    {
        b.send ("presetReady", R"({"name": "Gated drums"})");
        CHECK (offered ("undo") == "Preset");
        b.send ("undo");
        CHECK (near (b.plain (ParamIDs::mix), 80.0f));
        CHECK (near (b.plain (ParamIDs::gate), 0.0f));
        CHECK (b.ui (UiIDs::spaceId).toString() == space);
    }

    SECTION ("a preset dropped on the window is one step too, and adding several is none")
    {
        const auto was = offered ("undo");
        const auto size = b.plain (ParamIDs::size);
        const auto file = [] (const char* name) { return juce::String (R"({"name": ")") + name + R"(", "text": "<DrenchedPreset format=\"1\"><scene spaceId=\"modelled-plate\" mix=\"33\" size=\"70\"/></DrenchedPreset>"})"; };

        b.send ("presetAdd", "{\"files\": [" + file ("One") + ", " + file ("Two") + "]}");
        b.messages.noticeSpace(); // as the window does once the page has been told
        CHECK (offered ("undo") == was);

        b.send ("presetAdd", "{\"files\": [" + file ("Theirs") + "]}");
        b.messages.noticeSpace();
        REQUIRE (near (b.plain (ParamIDs::mix), 33.0f));
        CHECK (offered ("undo") == "Preset");
        b.send ("undo");
        CHECK (near (b.plain (ParamIDs::mix), 80.0f));
        CHECK (near (b.plain (ParamIDs::size), size));
        CHECK (b.ui (UiIDs::spaceId).toString() == space);
        CHECK (offered ("undo") == was);
    }

    SECTION ("the look, the locks and switching between A and B are no steps")
    {
        const auto was = offered ("undo");
        b.send ("ui", R"({"locks": "mix", "view": "section"})");
        b.send ("historyPause", R"({"on": true})");
        b.send ("params", R"({"mix": 5, "size": 60})");
        b.send ("historyPause", R"({"on": false})");
        CHECK (offered ("undo") == was);
        CHECK (offered ("redo").isEmpty());
    }

    SECTION ("a space that changes some other way can be undone, one the host's scene brings can't")
    {
        time += 5000;
        b.plugin->getUiState().setProperty (UiIDs::spaceId, "modelled-chapel", nullptr); // as a described room arrives
        b.messages.noticeSpace();
        CHECK (offered ("undo") == "Space");
        b.send ("undo");
        CHECK (b.ui (UiIDs::spaceId).toString() == space);

        b.plugin->storeScene (3, "Three");
        b.plugin->getUiState().setProperty (UiIDs::spaceId, "modelled-chapel", nullptr);
        parameter (b, ParamIDs::scene).setValueNotifyingHost (parameter (b, ParamIDs::scene).convertTo0to1 (3.0f));
        b.messages.noticeSpace();
        CHECK_FALSE (offered ("undo") == "Space");
    }

    SECTION ("loading a session forgets the steps")
    {
        // One with the space that plays, and one with another
        for (const auto* saved : { space.toRawUTF8(), "modelled-chapel" })
        {
            DrenchedProcessor other;
            other.getUiState().setProperty (UiIDs::spaceId, saved, nullptr);
            juce::MemoryBlock session;
            other.getStateInformation (session);
            b.plugin->setStateInformation (session.getData(), static_cast<int> (session.getSize()));
            CHECK (b.ui (UiIDs::spaceId).toString() == saved);
            CHECK_FALSE (b.plugin->history().canUndo());
            b.messages.noticeSpace(); // as the window does once the page has been told
            CHECK (offered ("undo").isEmpty());

            // A space that comes after it is a step again
            time += 5000;
            b.plugin->getUiState().setProperty (UiIDs::spaceId, "modelled-room", nullptr);
            b.messages.noticeSpace();
            CHECK (offered ("undo") == "Space");
        }
    }
}

TEST_CASE ("A key the page has no use for goes to the window, and is kept nowhere", "[bridge][hostkeys]")
{
    Bridge b;
    const auto offered = b.window.calls();
    const auto steps = [&b] { return b.messages.reportInfo (true)["steps"].toString(); };
    const auto before = steps();

    CHECK (b.send ("hostKey", R"({"code": "KeyS", "keyCode": 83, "down": true, "repeat": false, "shift": true, "ctrl": true, "alt": false, "meta": false})"));
    CHECK (b.send ("hostKey", R"({"code": "KeyS", "keyCode": 83, "down": false, "repeat": false, "shift": false, "ctrl": false, "alt": false, "meta": false})"));

    REQUIRE (b.window.keys.size() == 2);
    CHECK (b.window.keys[0].virtualKey == 83);
    CHECK ((b.window.keys[0].down && b.window.keys[0].shift && b.window.keys[0].control));
    CHECK_FALSE (b.window.keys[1].down);

    // Not a key: nothing is asked of the window.
    CHECK (b.send ("hostKey"));
    CHECK (b.send ("hostKey", R"({"code": "Tab", "keyCode": 9, "down": true})"));
    CHECK (b.send ("hostKey", R"("Space")"));
    CHECK (b.window.calls() == offered + 2);

    // What someone types for their host is no business of a bug report's.
    CHECK (steps() == before);
    b.send ("displays");
    CHECK (steps() != before);
}

TEST_CASE ("The page's corner asks the window for another size, and nothing else does", "[bridge]")
{
    Bridge b;
    using Corner = PageMessages::Window::Corner;
    const auto before = b.messages.reportInfo (true)["steps"].toString();

    for (const auto* what : { "taken", "moved", "moved", "usual", "larger" })
        CHECK (b.messages.handle ("corner", what));

    CHECK (b.send ("corner", R"({"width": 9000})"));

    CHECK (b.send ("corner"));
    CHECK ((b.window.corner == std::vector<Corner> { Corner::taken, Corner::moved, Corner::moved, Corner::usualSize }));

    // A bug report lists what was done, and a drag would fill it.
    CHECK (b.messages.reportInfo (true)["steps"].toString() == before);
}

TEST_CASE ("The person's own impulse responses are listed for the page and played by what it calls them", "[bridge][ownfiles][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    const auto folder = b.importFolder.getSiblingFile ("Mine");
    const auto last = [&b]() -> juce::var
    {
        for (auto message = b.window.sent.rbegin(); message != b.window.sent.rend(); ++message)
            if (message->first == "irs")
                return message->second;

        return {};
    };
    const auto idOf = [&last] (const juce::String& name)
    {
        const auto listing = last();
        const auto* list = listing["list"].getArray();

        if (list != nullptr)
            for (const auto& row : *list)
                if (row["name"].toString() == name)
                    return row["id"].toString();

        return juce::String();
    };

    std::vector<std::vector<float>> impulse (2, std::vector<float> (24000));

    for (size_t i = 0; i < impulse[0].size(); ++i)
        impulse[0][i] = impulse[1][i] = (i % 2 == 0 ? 0.5f : -0.5f) * std::exp (-static_cast<float> (i) / 3000.0f);

    const auto good = DrenchedProcessor::writeCapture (impulse, 48000.0, folder.getChildFile ("Inside"));
    REQUIRE (good.existsAsFile());
    REQUIRE (folder.getChildFile ("Broken.wav").replaceWithText ("not a sound"));

    b.send ("ready");
    b.send ("irsFolder");
    CHECK (b.window.chosen == std::vector<juce::String> { "folder" });
    b.window.irFolder = folder;
    b.messages.ownIrFolderChosen(); // as the window says once a folder is chosen
    CHECK (static_cast<bool> (last()["reading"]));
    REQUIRE (testing::pumpUntil ([&] { return ! static_cast<bool> (last()["reading"]); }));
    CHECK (last()["folder"].toString() == folder.getFullPathName());
    CHECK_FALSE (static_cast<bool> (last()["missing"]));
    REQUIRE (idOf (good.getFileName()).isNotEmpty());

    SECTION ("one plays, and Undo brings back the space there was")
    {
        const auto space = b.ui (UiIDs::spaceId).toString();
        b.send ("irsLoad", "{\"id\": \"" + idOf (good.getFileName()) + "\"}");
        REQUIRE (testing::pumpUntil ([&] { return b.ui (UiIDs::irPath).toString() == good.getFullPathName(); }));
        CHECK (b.ui (UiIDs::spaceId).toString() == "user");
        b.messages.noticeSpace(); // as the window does when the interface state changes
        b.send ("irsOpen");
        CHECK (last()["current"].toString() == idOf (good.getFileName()));

        b.send ("undo");
        CHECK (b.ui (UiIDs::spaceId).toString() == space);
    }

    SECTION ("the picture beside the one that plays is shown, and can be changed and taken away")
    {
        const auto photo = juce::File (DRENCHED_TEST_DATA_DIR).getChildFile ("scene").getChildFile ("chapel-sideways.jpg");
        const auto beside = good.withFileExtension ("jpg");
        const auto told = [&b] { return b.messages.withPicture (b.plugin->impulseResponseInfo()); };
        const auto said = [&last] { return last()["said"].toString(); };
        const auto failed = [&last] { return static_cast<bool> (last()["failed"]); };

        // Another space has none, and the page can't ask for one.
        b.messages.noticePicture();
        CHECK (told().isVoid());
        b.send ("irsPicture", R"({"id": "", "choose": true})");
        CHECK (failed());
        CHECK (b.window.chosen.size() == 1); // the folder, above

        b.send ("irsLoad", "{\"id\": \"" + idOf (good.getFileName()) + "\"}");
        REQUIRE (testing::pumpUntil ([&] { return b.plugin->playingOwnFile() == good; }));
        const auto id = told()["id"].toString();
        CHECK (id == idOf (good.getFileName()));
        CHECK_FALSE (told().hasProperty ("picture"));

        // One the person puts there shows when they look again.
        REQUIRE (photo.copyFileTo (beside));
        const auto changes = b.window.interface;
        b.send ("irsOpen");
        REQUIRE (testing::pumpUntil ([&] { return told().hasProperty ("picture"); }));
        CHECK (b.window.interface == changes + 1);
        CHECK (told()["picture"]["name"].toString() == beside.getFileName());
        CHECK (static_cast<bool> (told()["picture"]["own"]));
        const auto address = told()["picture"]["src"].toString();
        REQUIRE (b.messages.pictureAt (address) != nullptr);
        const auto shown = Photo::read (*b.messages.pictureAt (address), 4096);
        CHECK (shown.width == 224);
        CHECK (std::accumulate (shown.rgb.begin(), shown.rgb.end(), 0.0) / static_cast<double> (shown.rgb.size()) < 64.0);
        CHECK (b.messages.pictureAt ("/own-picture/0.jpg") == nullptr);
        CHECK (b.messages.pictureAt ({}) == nullptr);

        // Looking again changes nothing.
        b.send ("irsOpen");
        testing::pumpFor (200);
        CHECK (b.window.interface == changes + 1);
        CHECK (told()["picture"]["src"].toString() == address);

        // One dropped on the window comes as a JPEG file, and is kept as it comes.
        REQUIRE (beside.deleteFile());
        const auto bytesOf = [] (const juce::File& file)
        {
            juce::MemoryBlock bytes;
            file.loadFileAsData (bytes);
            return bytes;
        };
        const auto jpeg = bytesOf (photo);
        const auto encoded = juce::Base64::toBase64 (jpeg.getData(), jpeg.getSize());
        b.send ("irsPicture", "{\"id\": \"" + id + "\", \"jpeg\": \"" + encoded + "\"}");
        CHECK (said().contains ("saved beside " + good.getFileName()));
        CHECK_FALSE (failed());
        CHECK ((bytesOf (beside) == jpeg));

        // What isn't one changes nothing, nor does one meant for another file.
        b.send ("irsPicture", "{\"id\": \"" + id + "\", \"jpeg\": \"AQIDBAU=\"}");
        CHECK (said().contains ("whole"));
        CHECK (failed());
        b.send ("irsPicture", "{\"id\": \"" + id + "\"}");
        CHECK (failed());
        b.send ("irsPicture", "{\"id\": \"abc\", \"jpeg\": \"" + encoded + "\"}");
        CHECK (failed());
        b.send ("irsPicture", R"({"id": "abc", "remove": true})");
        CHECK (failed());
        CHECK ((bytesOf (beside) == jpeg));

        // One the person chooses is copied upright, at a sensible size.
        REQUIRE (beside.deleteFile());
        b.send ("irsPicture", "{\"id\": \"" + id + "\", \"choose\": true}");
        CHECK (b.window.chosen.back() == "picture");
        b.messages.ownPictureChosen (folder.getChildFile ("Broken.wav"));
        REQUIRE (testing::pumpUntil ([&] { return said().contains ("Broken.wav couldn't be used"); }));
        CHECK (failed());
        CHECK_FALSE (beside.exists());
        b.messages.ownPictureChosen (photo);
        REQUIRE (testing::pumpUntil ([&] { return beside.existsAsFile(); }));
        CHECK (said().contains ("saved beside"));
        CHECK (Photo::read (beside, 4096).width == 224);
        REQUIRE (testing::pumpUntil ([&] { return static_cast<bool> (told()["picture"]["own"]); }));

        // Taken away: it is in the bin, or where there is none it stays, and that is said.
        b.send ("irsPicture", "{\"id\": \"" + id + "\", \"remove\": true}");
        CHECK (failed() == beside.existsAsFile());
        CHECK (said().contains (beside.getFileName()));
        REQUIRE (testing::pumpUntil ([&] { return told().hasProperty ("picture") == beside.existsAsFile(); }));

        // With another space, the picture is no longer to be had.
        const auto lastAddress = told()["picture"]["src"].toString();
        b.send ("ui", R"({"spaceId": "modelled-hall"})");
        b.messages.noticePicture();
        CHECK (b.plugin->playingOwnFile() == juce::File());
        CHECK (b.messages.pictureAt (lastAddress) == nullptr);
    }

    SECTION ("the page is told how long each file it shows rings, and only of files it was given")
    {
        b.send ("irsMeasure", "{\"ids\": [\"" + idOf ("Broken.wav") + "\", \"" + idOf (good.getFileName()) + "\", \"/etc/passwd\", 7]}");
        juce::Array<juce::var> told;

        const auto gather = [&]
        {
            told.clear();

            for (const auto& [name, message] : b.window.sent)
                if (name == "irsDetails")
                    told.addArray (*message["list"].getArray());

            return told.size() >= 2;
        };

        REQUIRE (testing::pumpUntil (gather));
        testing::pumpFor (50);
        gather();
        REQUIRE (told.size() == 2);

        for (const auto& row : told)
        {
            const auto isGood = row["id"].toString() == idOf (good.getFileName());
            CHECK (row["kind"].toString() == (isGood ? "Stereo" : ""));
            CHECK ((static_cast<double> (row["decay"]) > 0.0) == isGood);
        }

        b.send ("irsMeasure", R"({"ids": "all"})");
        b.send ("irsMeasure", "7");
    }

    SECTION ("a broken one says so, and the space stays")
    {
        const auto space = b.ui (UiIDs::spaceId).toString();
        b.send ("irsLoad", "{\"id\": \"" + idOf ("Broken.wav") + "\"}");
        REQUIRE (testing::pumpUntil ([&] { return b.ui (UiIDs::irError).toString().isNotEmpty(); }));
        CHECK (b.ui (UiIDs::spaceId).toString() == space);
    }

    SECTION ("the reverb being heard is saved as a file, and listed")
    {
        b.send ("irsSave", R"({"trueStereo": false})");
        CHECK (static_cast<bool> (last()["saving"]));
        REQUIRE (testing::pumpUntil ([&] { return ! static_cast<bool> (last()["saving"]); }, 60000));
        CHECK_FALSE (static_cast<bool> (last()["failed"]));

        const auto saved = b.importFolder.getSiblingFile ("Exports").findChildFiles (juce::File::findFiles, false, "*.wav");
        REQUIRE (saved.size() == 1);
        REQUIRE (testing::pumpUntil ([&] { return idOf (saved[0].getFileName()).isNotEmpty(); }));
    }

    SECTION ("nothing the list doesn't hold is ever opened")
    {
        const auto event = b.ui (UiIDs::irEvent);
        b.send ("irsLoad", R"({"id": "/etc/passwd"})");
        b.send ("irsLoad", R"({"id": ""})");
        b.send ("irsLoad", R"({"id": 7})");
        testing::pumpFor (50);
        CHECK (b.ui (UiIDs::irEvent) == event);
    }

    SECTION ("a folder that has gone is said to be missing")
    {
        b.window.irFolder = folder.getChildFile ("Unplugged");
        b.messages.ownIrFolderChosen();
        REQUIRE (testing::pumpUntil ([&] { return ! static_cast<bool> (last()["reading"]); }));
        CHECK (static_cast<bool> (last()["missing"]));
    }
}

TEST_CASE ("The preset messages save, load, rename, update and delete presets, each answered with the list", "[bridge][presets]")
{
    Bridge b;
    const auto last = [&b]
    {
        for (auto message = b.window.sent.rbegin(); message != b.window.sent.rend(); ++message)
            if (message->first == "presets")
                return message->second;

        FAIL ("the list was never sent");
        return juce::var();
    };
    const auto names = [&last]
    {
        juce::StringArray out;
        const auto list = last()["list"];

        for (const auto& preset : *list.getArray())
            out.add (preset["name"].toString());

        return out;
    };

    REQUIRE (b.send ("presetsOpen"));
    CHECK (names().isEmpty()); // no folder yet

    b.send ("ui", R"({"spaceId": "modelled-plate"})");
    b.send ("params", R"({"mix": 42})");
    REQUIRE (b.send ("presetSave", R"({"name": "Vocal"})"));
    CHECK (names() == juce::StringArray { "Vocal" });
    CHECK (last()["current"].toString() == "Vocal");
    CHECK_FALSE (static_cast<bool> (last()["failed"]));

    b.send ("presetSave", R"({"name": " "})"); // named for its space
    CHECK (last()["current"].toString() == last()["list"][0]["space"].toString());
    CHECK (names().size() == 2);
    const auto other = last()["current"].toString();

    b.send ("params", R"({"mix": 7})");
    b.send ("ui", R"({"spaceId": "modelled-hall"})");
    REQUIRE (b.send ("presetLoad", R"({"name": "Vocal"})"));
    CHECK (near (b.plain (ParamIDs::mix), 42.0f));
    CHECK (b.ui (UiIDs::spaceId).toString() == "modelled-plate");
    CHECK (b.window.interface == 1); // the window sends the page the space

    b.send ("params", R"({"mix": 55})");
    b.send ("presetUpdate", R"({"name": "Vocal"})");
    b.send ("params", R"({"mix": 7})");
    b.send ("presetLoad", R"({"name": "Vocal"})");
    CHECK (near (b.plain (ParamIDs::mix), 55.0f));

    b.send ("presetRename", R"({"name": "Vocal", "to": "Lead"})");
    CHECK (names().contains ("Lead"));
    CHECK_FALSE (names().contains ("Vocal"));
    CHECK (last()["current"].toString() == "Lead");

    b.send ("presetRename", juce::JSON::toString (juce::JSON::parse (R"({"name": "Lead", "to": ")" + other + R"("})")));
    CHECK (static_cast<bool> (last()["failed"]));
    CHECK (names().contains ("Lead"));

    b.send ("presetDelete", R"({"name": "Lead"})");
    CHECK (names() == juce::StringArray { other });
    CHECK (last()["current"].toString().isEmpty());

    b.send ("presetsFolder");
    CHECK (b.window.opened == juce::StringArray { b.presetFolder.getFullPathName() });

    SECTION ("a ready-made preset loads, leaves the project's levels alone, and can be gone back from")
    {
        CHECK (last()["ready"].size() >= 30);
        b.send ("params", R"({"mix": 61, "output": -5})");
        b.send ("ui", R"({"speakers": "-3,10;0,0"})");
        b.send ("presetReady", R"({"name": "Vocal plate"})");
        CHECK (last()["currentReady"].toString() == "Vocal plate");
        CHECK (static_cast<bool> (last()["back"]));
        CHECK (near (b.plain (ParamIDs::mix), 20.0f));
        CHECK (near (b.plain (ParamIDs::output), -5.0f));
        CHECK (b.ui (UiIDs::speakers).toString() == "-3,10;0,0");
        CHECK (b.ui (UiIDs::spaceId).toString() == "algorithm-plate");

        b.send ("presetBack");
        CHECK (near (b.plain (ParamIDs::mix), 61.0f));
        CHECK (b.ui (UiIDs::spaceId).toString() == "modelled-plate");
        CHECK_FALSE (static_cast<bool> (last()["back"]));

        b.send ("presetReady", R"({"name": "Gone"})");
        CHECK (static_cast<bool> (last()["failed"]));
    }

    SECTION ("new instances open with a preset, followed when it is renamed and let go when it is deleted")
    {
        CHECK (last()["start"].toString().isEmpty());
        b.send ("params", R"({"mix": 23})");
        b.send ("presetStart", R"({"name": "Vocal plate", "ready": true, "on": true})");
        CHECK (last()["startReady"].toString() == "Vocal plate");
        CHECK (last()["start"].toString().isEmpty());
        CHECK (near (b.plain (ParamIDs::mix), 23.0f)); // this instance stays as it is

        b.send ("presetSave", R"({"name": "Mine"})");
        b.send ("presetStart", R"({"name": "Mine", "ready": false, "on": true})");
        CHECK (last()["start"].toString() == "Mine");
        CHECK (last()["startReady"].toString().isEmpty());

        for (const auto* gone : { R"({"name": "Gone", "on": true})", R"({"name": "Mine", "ready": true, "on": true})" })
        {
            b.send ("presetStart", gone);
            CHECK (static_cast<bool> (last()["failed"]));
            CHECK (last()["start"].toString() == "Mine");
        }

        b.send ("presetRename", R"({"name": "Mine", "to": "Ours"})");
        CHECK (last()["start"].toString() == "Ours");
        b.send ("presetSave", R"({"name": "Other"})");
        b.send ("presetDelete", R"({"name": "Other"})");
        CHECK (last()["start"].toString() == "Ours");
        b.send ("presetDelete", R"({"name": "Ours"})");
        CHECK (last()["start"].toString().isEmpty());
        CHECK (last()["message"].toString().contains ("as Drenched comes"));

        b.send ("presetStart", R"({"name": "Vocal plate", "ready": true, "on": true})");
        b.send ("presetStart", R"({"name": "Vocal plate", "ready": true, "on": false})");
        CHECK (b.window.starting == StartingPreset {});
    }

    SECTION ("preset files dropped on the window are added, and one alone is loaded")
    {
        const auto drop = [&b] (std::initializer_list<std::pair<const char*, juce::String>> files)
        {
            juce::Array<juce::var> list;

            for (const auto& [name, text] : files)
            {
                auto entry = std::make_unique<juce::DynamicObject>();
                entry->setProperty ("name", name);
                entry->setProperty ("text", text);
                list.add (juce::var (entry.release()));
            }

            auto object = std::make_unique<juce::DynamicObject>();
            object->setProperty ("files", list);
            return b.send ("presetAdd", juce::JSON::toString (juce::var (object.release())));
        };
        const auto text = [] (const juce::String& settings) { return "<DrenchedPreset format=\"1\"><scene " + settings + "/></DrenchedPreset>"; };

        b.send ("params", R"({"mix": 12})");
        REQUIRE (drop ({ { "Theirs", text ("spaceId=\"modelled-plate\" mix=\"33\"") } }));
        CHECK (last()["current"].toString() == "Theirs");
        CHECK (names().contains ("Theirs"));
        CHECK (near (b.plain (ParamIDs::mix), 33.0f));
        CHECK (static_cast<bool> (last()["back"]));
        CHECK (last()["missing"].toString().isEmpty());

        drop ({ { "One", text ("spaceId=\"modelled-hall\" mix=\"1\"") }, { "Two", text ("spaceId=\"modelled-hall\" mix=\"2\"") } });
        CHECK (names().contains ("One"));
        CHECK (names().contains ("Two"));
        CHECK (near (b.plain (ParamIDs::mix), 33.0f));

        drop ({ { "Three", text ("spaceId=\"modelled-hall\"") }, { "Broken", "no" } });
        CHECK (names().contains ("Three"));
        CHECK_FALSE (names().contains ("Broken"));
        CHECK (static_cast<bool> (last()["failed"]));
        CHECK (last()["message"].toString().contains ("Broken"));

        drop ({ { "Broken", "no" } });
        CHECK (static_cast<bool> (last()["failed"]));
        CHECK (near (b.plain (ParamIDs::mix), 33.0f));

        // Its impulse response is on the sender's computer, of either kind.
        for (const auto* path : { "C:\\Users\\Them\\IRs\\Their hall.wav", "/Users/them/IRs/Their hall.wav" })
        {
            drop ({ { "Own", text ("spaceId=\"user\" irName=\"Their hall\" irPath=\"" + juce::String (path) + "\"") } });
            CHECK (last()["missing"].toString() == "Their hall.wav");
            CHECK (last()["missingCopy"].toString().isEmpty());
            CHECK_FALSE (static_cast<bool> (last()["failed"]));
        }

        // The copy they send has another name if they had two files called the same.
        drop ({ { "Numbered", text ("spaceId=\"user\" irPath=\"/Users/them/IRs/Their hall.wav\" irCopy=\"Their hall 2.wav\"") } });
        CHECK (last()["missing"].toString() == "Their hall.wav");
        CHECK (last()["missingCopy"].toString() == "Their hall 2.wav");
        CHECK (last()["message"].toString().contains ("Their hall.wav or its copy Their hall 2.wav"));
        CHECK_FALSE (last()["message"].toString().contains ("another file of that name"));
        CHECK (static_cast<int> (last()["missingBytes"]) == 0);

        // Another file with its name is here, told apart by its size.
        const auto mine = testing::ownTempFile ("drenched-page-mine", ".wav");
        REQUIRE (mine.replaceWithText ("mine"));
        const auto playing = [&] (int bytes) { return text ("spaceId=\"user\" irPath=\"" + mine.getFullPathName() + "\" irBytes=\"" + juce::String (bytes) + "\""); };
        drop ({ { "Same name", playing (5) } });
        CHECK (last()["missing"].toString() == mine.getFileName());
        CHECK (static_cast<int> (last()["missingBytes"]) == 5);
        CHECK (last()["message"].toString().contains ("which has another file of that name"));
        drop ({ { "Same file", playing (4) } });
        CHECK (last()["missing"].toString().isEmpty());
        REQUIRE (mine.deleteFile());

        for (const auto* junk : { R"({})", R"({"files": 3})", R"({"files": [1, null, {}]})" })
            CHECK (b.send ("presetAdd", junk));
    }

    SECTION ("a preset that isn't there, or can't be read, changes nothing and says so")
    {
        REQUIRE (b.presetFolder.getChildFile ("Broken.drenchedpreset").replaceWithText ("<DrenchedPreset"));
        b.send ("params", R"({"mix": 12})");

        for (const auto* json : { R"({"name": "Gone"})", R"({"name": "Broken"})", R"({"name": "../Gone"})", R"({})" })
        {
            b.send ("presetLoad", json);
            CHECK (static_cast<bool> (last()["failed"]));
            CHECK (last()["message"].toString().isNotEmpty());
            CHECK (near (b.plain (ParamIDs::mix), 12.0f));
        }

        CHECK (names().contains ("Broken")); // listed, so it can be deleted
        b.send ("presetDelete", R"({"name": "Broken"})");
        CHECK_FALSE (names().contains ("Broken"));
    }

    SECTION ("a folder that can't be written says so")
    {
        REQUIRE (b.presetFolder.deleteRecursively());
        REQUIRE (b.presetFolder.replaceWithText ("a file in its place"));
        b.send ("presetSave", R"({"name": "Vocal"})");
        CHECK (static_cast<bool> (last()["failed"]));
        CHECK (last()["message"].toString().contains (b.presetFolder.getFullPathName()));
    }
}

TEST_CASE ("eqSolo listens to one EQ band alone until the page lets go, reloads, or the window closes", "[bridge]")
{
    Bridge b;
    Host host (*b.plugin);
    CHECK (b.plugin->eqSoloBand() == WetEqualiser::noSolo);

    REQUIRE (b.send ("eqSolo", R"({"band": 3})"));
    CHECK (b.plugin->eqSoloBand() == 3);
    b.send ("eqSolo", R"({"band": 11})");
    CHECK (b.plugin->eqSoloBand() == 11);

    // A solo is heard, not kept: it is no parameter, and no part of the session.
    CHECK (host.changes.empty());
    juce::MemoryBlock session;
    b.plugin->getStateInformation (session);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
    REQUIRE (xml != nullptr);
    CHECK_FALSE (xml->toString().containsIgnoreCase ("solo"));

    b.send ("eqSolo", R"({"band": -1})");
    CHECK (b.plugin->eqSoloBand() == WetEqualiser::noSolo);
    b.send ("eqSolo");
    CHECK (b.plugin->eqSoloBand() == WetEqualiser::noSolo);

    // Only a whole band number the engine has: anything else is no solo, never a guess
    // (an out-of-range band once left the dry sound muted with no band heard alone).
    for (const auto* json : { R"({"band": 12})", R"({"band": -2})", R"({"band": 2.5})", R"({"band": 1e10})",
                              R"({"band": -1e10})", R"({"band": "3"})", R"({"band": true})", R"({"band": [3]})",
                              R"({"band": null})" })
    {
        INFO (json);
        b.send ("eqSolo", R"({"band": 3})");
        REQUIRE (b.plugin->eqSoloBand() == 3);
        b.send ("eqSolo", json);
        CHECK (b.plugin->eqSoloBand() == WetEqualiser::noSolo);
    }

    // The page reloading (its solo button gone) ends a solo too.
    b.send ("eqSolo", R"({"band": 0})");
    CHECK (b.plugin->eqSoloBand() == 0);
    b.send ("ready");
    CHECK (b.plugin->eqSoloBand() == WetEqualiser::noSolo);
}

TEST_CASE ("wetOnly mutes the dry sound until the page lets go or reloads, and is never kept", "[bridge]")
{
    Bridge b;
    Host host (*b.plugin);
    CHECK_FALSE (b.plugin->isWetOnly());

    REQUIRE (b.send ("wetOnly", R"({"on": true})"));
    CHECK (b.plugin->isWetOnly());
    CHECK (host.changes.empty());
    juce::MemoryBlock session;
    b.plugin->getStateInformation (session);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
    REQUIRE (xml != nullptr);
    CHECK_FALSE (xml->toString().containsIgnoreCase ("wetOnly"));

    // Anything but true lets the dry sound play.
    for (const auto* json : { R"({"on": false})", R"({"on": 1})", R"({"on": "true"})", R"({"on": null})", "{}" })
    {
        INFO (json);
        b.send ("wetOnly", R"({"on": true})");
        REQUIRE (b.plugin->isWetOnly());
        b.send ("wetOnly", json);
        CHECK_FALSE (b.plugin->isWetOnly());
    }

    b.send ("wetOnly", R"({"on": true})");
    b.send ("ready");
    CHECK_FALSE (b.plugin->isWetOnly());
}

TEST_CASE ("speakerSolo hears speakers alone until the page lets go or reloads, and is never kept", "[bridge]")
{
    Bridge b;
    Host host (*b.plugin);
    CHECK (b.plugin->soloedSpeakers() == 0u);

    REQUIRE (b.send ("speakerSolo", R"({"speakers": [0, 4]})"));
    CHECK (b.plugin->soloedSpeakers() == 17u);
    CHECK (host.changes.empty());
    juce::MemoryBlock session;
    b.plugin->getStateInformation (session);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
    REQUIRE (xml != nullptr);
    CHECK_FALSE (xml->toString().containsIgnoreCase ("solo"));

    // Only the places an output can have.
    b.send ("speakerSolo", R"({"speakers": [15, 16, -1, 1.5, "2", true, null, [3], 1e10]})");
    CHECK (b.plugin->soloedSpeakers() == 1u << 15);

    for (const auto* json : { R"({"speakers": []})", R"({"speakers": 3})", R"({"speakers": "1"})", R"({"speakers": null})", "{}" })
    {
        INFO (json);
        b.send ("speakerSolo", R"({"speakers": [1]})");
        REQUIRE (b.plugin->soloedSpeakers() == 2u);
        b.send ("speakerSolo", json);
        CHECK (b.plugin->soloedSpeakers() == 0u);
    }

    b.send ("speakerSolo", R"({"speakers": [1]})");
    b.send ("ready");
    CHECK (b.plugin->soloedSpeakers() == 0u);
}

TEST_CASE ("listen plays a dry sound until the page stops it or reloads, and the page hears how it goes", "[bridge][soundcheck]")
{
    Bridge b;
    Host host (*b.plugin);
    const auto state = [&b] { return b.plugin->getSoundCheck().state(); };

    /** What the page was told last, and how often it has been told anything. */
    const auto told = [&b]
    {
        const auto& [event, payload] = b.window.sent.back();
        return event == "listening" ? payload["state"].toString() + (static_cast<bool> (payload["again"]) ? " again" : "") : event;
    };

    REQUIRE (b.send ("listen", R"({"sound": "drums", "again": true})"));
    CHECK (state() == SoundCheck::State::waiting);
    CHECK (told() == "waiting again");
    CHECK (host.changes.empty());

    // Only news is sent, and it is sent from the window's timer.
    const auto sent = b.window.sent.size();
    b.messages.refreshListening();
    CHECK (b.window.sent.size() == sent);
    b.plugin->stopTestSound();
    CHECK (b.window.sent.size() == sent);
    b.messages.refreshListening();
    CHECK (told() == "off again");

    // Only true goes on for ever, and only a sound there is plays; the page is told either way.
    for (const auto* json : { R"({"sound": "snare"})", R"({"sound": "snare", "again": 1})", R"({"sound": "snare", "again": "true"})", R"({"sound": "snare", "again": false})" })
    {
        INFO (json);
        b.send ("listen", json);
        CHECK (told() == "waiting");
    }

    for (const auto* json : { R"({"sound": "cowbell"})", R"({"sound": ""})", R"({"sound": null})", R"({"sound": ["drums"]})", R"({"again": true})", "{}", "3" })
    {
        INFO (json);
        b.send ("listen", R"({"sound": "voice"})");
        REQUIRE (state() == SoundCheck::State::waiting);
        const auto count = b.window.sent.size();
        b.send ("listen", json);
        CHECK (state() == SoundCheck::State::off);
        CHECK (b.window.sent.size() == count + 1);
        CHECK (told() == "off");
    }

    // A page that starts afresh shows it off, and is told so once the window has sent it everything.
    b.send ("listen", R"({"sound": "voice"})");
    b.send ("ready");
    CHECK (state() == SoundCheck::State::off);
    CHECK (std::any_of (b.window.sent.end() - 2, b.window.sent.end(), [] (const auto& each) { return each.first == "listening" && each.second["state"] == "off"; }));
}

TEST_CASE ("The window's own messages go to the window", "[bridge]")
{
    Bridge b;

    b.send ("loadIr");
    b.send ("loadIr", R"({"keep": true})");
    b.send ("match");
    CHECK (b.window.chosen == std::vector<juce::String> { "new", "keep", "match" });

    b.send ("displays", R"({"open": true})");
    b.send ("displays", R"({"open": false})");
    b.send ("displays");
    CHECK (b.window.displays == std::vector<bool> { true, false, false });

    // A display kept open in a window of its own starts on the view it had, if it is one.
    b.send ("displayWindow", R"({"view": "early"})");
    b.send ("displayWindow", R"({"view": "<b>"})");
    b.send ("displayWindow");
    CHECK (b.window.displayViews == std::vector<juce::String> { "early", "energy", "energy" });

    b.send ("copyText", R"({"text": "ABC-123"})");
    CHECK (b.window.clipboard == "ABC-123");

    b.send ("copyReport", R"({"description": "Froze the tail"})");
    CHECK (b.window.clipboard.startsWith ("What I was doing:\nFroze the tail\n\nSetup:\n" + b.plugin->bugReportDetails() + "\n\n"));
    b.send ("copyReport");
    CHECK (b.window.clipboard.startsWith ("What I was doing:\n(not written)\n\nSetup:\nDrenched "));

    b.window.clipboard = juce::String::repeatedString ("x", 5000);
    b.send ("pasteText", R"({"target": "licKey"})");
    REQUIRE (b.window.sent.size() == 1);
    CHECK (b.window.sent[0].first == "pasted");
    CHECK (b.window.sent[0].second["target"] == "licKey");
    CHECK (b.window.sent[0].second["text"].toString().length() == 4096);

    b.send ("licencePage");
    CHECK (b.window.opened == juce::StringArray { b.licence.manager->status()["page"].toString() });

    // The tips were closed: the window remembers, so they are offered once.
    b.send ("tipsSeen");
    b.send ("tipsSeen", R"({"anything": 1})");
    CHECK (b.window.tips == 2);

    // A preference kept per computer: known keys only, read as booleans; nothing else gets
    // through to the settings file, and an empty or junk message asks nothing of the window.
    b.send ("prefs", R"({"helpTags": false})");
    b.send ("prefs", R"({"helpTags": 1, "skin": "evil", "path": "/etc/passwd"})");
    b.send ("prefs", R"({"helpTags": "no"})");
    b.send ("prefs", R"({"other": true})");
    b.send ("prefs", R"([1, 2])");
    b.send ("prefs");
    REQUIRE (b.window.prefs.size() == 2);
    CHECK (b.window.prefs[0].getDynamicObject()->getProperties().size() == 1);
    CHECK (static_cast<bool> (b.window.prefs[0]["helpTags"]) == false);
    CHECK (b.window.prefs[1].getDynamicObject()->getProperties().size() == 1);
    CHECK (static_cast<bool> (b.window.prefs[1]["helpTags"]) == true);

    // The tags hidden one at a time: a list of catalogue keys; anything that is not one is
    // dropped (other types, odd characters, too long, repeats), and a non-list is ignored.
    b.window.prefs.clear();
    b.send ("prefs", R"({"hiddenTips": ["wet", "act:freeze", "wet", 3, "../etc", "a\nb", "x y", ""]})");
    b.send ("prefs", R"({"hiddenTips": "wet"})");
    b.send ("prefs", R"({"hiddenTips": []})");
    REQUIRE (b.window.prefs.size() == 2);
    auto* kept = b.window.prefs[0]["hiddenTips"].getArray();
    REQUIRE (kept != nullptr);
    CHECK (kept->size() == 2);
    CHECK ((*kept)[0] == juce::var ("wet"));
    CHECK ((*kept)[1] == juce::var ("act:freeze"));
    REQUIRE (b.window.prefs[1]["hiddenTips"].getArray() != nullptr);
    CHECK (b.window.prefs[1]["hiddenTips"].getArray()->isEmpty());

    // How far What's new was read: a whole number above none.
    b.window.prefs.clear();
    b.send ("prefs", R"({"news": 248})");
    b.send ("prefs", R"({"news": 0})");
    b.send ("prefs", R"({"news": -3})");
    b.send ("prefs", R"({"news": "248"})");
    b.send ("prefs", R"({"news": 2.5})");
    REQUIRE (b.window.prefs.size() == 1);
    CHECK (b.window.prefs[0]["news"] == juce::var (248));

    // The dry sound spaces are heard with: only one there is.
    b.window.prefs.clear();
    b.send ("prefs", R"({"sound": "speech"})");
    b.send ("prefs", R"({"sound": "cowbell"})");
    b.send ("prefs", R"({"sound": 3})");
    REQUIRE (b.window.prefs.size() == 1);
    CHECK (b.window.prefs[0]["sound"] == "speech");

    // One space starred or not; what is not a space's id never gets through.
    b.window.prefs.clear();
    b.send ("prefs", R"({"favourite": {"id": "stpauls-ortf", "on": true, "more": 1}})");
    b.send ("prefs", R"({"favourite": {"id": "../etc", "on": true}})");
    b.send ("prefs", R"({"favourite": "stpauls-ortf"})");
    b.send ("prefs", R"({"favourite": {"on": true}})");
    REQUIRE (b.window.prefs.size() == 1);
    CHECK (b.window.prefs[0]["favourite"]["id"].toString() == "stpauls-ortf");
    CHECK (static_cast<bool> (b.window.prefs[0]["favourite"]["on"]));
    CHECK (b.window.prefs[0]["favourite"].getDynamicObject()->getProperties().size() == 2);

    const juce::TemporaryFile temporary (".settings");
    {
        juce::PropertiesFile one (temporary.getFile(), {});
        settings::keepFavourite (one, "stpauls-ortf", true);
        settings::keepFavourite (one, "modelled-hall", true);
        settings::keepFavourite (one, "stpauls-ortf", true); // starred twice, kept once
        settings::keepFavourite (one, "a\nb", true);
        CHECK (settings::loadFavourites (one) == juce::StringArray { "modelled-hall", "stpauls-ortf" });
        settings::keepFavourite (one, "modelled-hall", false);
        REQUIRE (one.save());
    }
    juce::PropertiesFile again (temporary.getFile(), {});
    CHECK (settings::loadFavourites (again) == juce::StringArray { "stpauls-ortf" });

    juce::String longKey;
    longKey = longKey.paddedRight ('a', 49);
    CHECK (drenched::settings::isTipKey ("act:freeze"));
    CHECK_FALSE (drenched::settings::isTipKey (longKey));
    CHECK_FALSE (drenched::settings::isTipKey ("a/b"));
}

TEST_CASE ("A space counts as used once it has been chosen for a while, or the window closes on it", "[bridge][recent]")
{
    using Ids = juce::StringArray;

    Bridge b;
    auto use = [&b] (const juce::String& id) { b.send ("ui", R"({"spaceId": ")" + id + R"("})"); };
    const auto first = b.plugin->chosenSpaceId();

    // A new instance's own space doesn't count, however long it plays.
    b.messages.noticeUse (1000.0);
    b.messages.noticeUse (60000.0);
    CHECK (b.window.recent.isEmpty());

    // One chosen does, once, after a while; one passed on the way to it doesn't.
    use ("modelled-chapel");
    b.messages.noticeUse (61000.0);
    b.messages.noticeUse (61000.0 + PageMessages::usedAfter - 1.0);
    use ("modelled-hall");
    b.messages.noticeUse (70000.0);
    b.messages.noticeUse (70000.0 + PageMessages::usedAfter - 1.0);
    CHECK (b.window.recent.isEmpty());
    b.messages.noticeUse (70000.0 + PageMessages::usedAfter);
    b.messages.noticeUse (90000.0);
    CHECK (b.window.recent == Ids { "modelled-hall" });

    // The first one again is a choice like any other, and so is an algorithm.
    use (first);
    b.messages.noticeUse (100000.0);
    b.messages.noticeUse (110000.0);
    use ("algorithm-plate");
    b.messages.noticeUse (120000.0);
    b.messages.noticeUse (130000.0);
    CHECK (b.window.recent == Ids { "algorithm-plate", first, "modelled-hall" });

    // Their own file, a described room and a space this build doesn't have aren't kept here.
    for (const auto* id : { "user", "described", "not-a-space" })
    {
        b.plugin->getUiState().setProperty (UiIDs::spaceId, id, nullptr);
        b.messages.noticeUse (140000.0);
        b.messages.noticeUse (150000.0);
        b.messages.noticeUse (150000.0, true);
    }

    CHECK (b.window.recent.size() == 3);

    // The page is told the list when it asks, the latest first.
    b.window.sent.clear();
    b.send ("recent");
    REQUIRE (b.window.sent.size() == 1);
    CHECK (b.window.sent[0].first == "recent");
    REQUIRE (b.window.sent[0].second.isArray());
    REQUIRE (b.window.sent[0].second.size() == 3);
    CHECK (b.window.sent[0].second[0] == juce::var ("algorithm-plate"));

    // Closing the window settles on the space, however short a time it has been chosen.
    b.window.recent.clear();
    use ("modelled-room");
    b.messages.noticeUse (160000.0, true);
    CHECK (b.window.recent == Ids { "modelled-room" });
}

TEST_CASE ("The space of a session counts as used once its window has been open a while", "[bridge][recent]")
{
    juce::MemoryBlock session;
    {
        testing::Plugin saved;
        saved->getUiState().setProperty (UiIDs::spaceId, "modelled-chapel", nullptr);
        saved->getStateInformation (session);
    }

    Bridge b;
    CHECK_FALSE (b.plugin->hasSession());
    b.plugin->setStateInformation (session.getData(), static_cast<int> (session.getSize()));
    CHECK (b.plugin->hasSession());

    PageMessages messages (*b.plugin, *b.licence.manager, b.reports, b.watch, b.window, b.importFolder, b.crashFolder, b.presetFolder);
    messages.noticeUse (1000.0);
    messages.noticeUse (2000.0, true); // looked at and closed: nothing chosen
    CHECK (b.window.recent.isEmpty());
    messages.noticeUse (1000.0 + PageMessages::usedAfter);
    CHECK (b.window.recent == juce::StringArray { "modelled-chapel" });
}

TEST_CASE ("The spaces used lately are kept by id, the latest first, each once and not without end", "[bridge][recent]")
{
    const juce::TemporaryFile temporary (".settings");
    {
        juce::PropertiesFile file (temporary.getFile(), {});
        CHECK (settings::loadRecent (file).isEmpty());

        for (const auto* id : { "stpauls-ortf", "modelled-hall", "a\nb", "../etc", "", "stpauls-ortf" })
            settings::keepRecent (file, id);

        CHECK (settings::loadRecent (file) == juce::StringArray { "stpauls-ortf", "modelled-hall" });

        for (int n = 0; n < 2 * settings::maxRecent; ++n)
            settings::keepRecent (file, "space-" + juce::String (n));

        REQUIRE (file.save());
    }

    juce::PropertiesFile again (temporary.getFile(), {});
    REQUIRE (settings::loadRecent (again).size() == settings::maxRecent);
    CHECK (settings::loadRecent (again)[0] == "space-" + juce::String (2 * settings::maxRecent - 1));
    CHECK (settings::loadFavourites (again).isEmpty());

    // A file changed by hand gives only what could be a space's id.
    again.setValue ("recentSpaces", "ok-1\n<b>\nok-1\n\nok-2");
    CHECK (settings::loadRecent (again) == juce::StringArray { "ok-1", "ok-2" });
}

TEST_CASE ("Report a bug shows what a report sends, and sends it to the relay", "[bridge][report][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;

    // Opening the window says exactly what would be sent about this setup.
    b.send ("reportOpen");
    REQUIRE (b.window.sent.size() == 1);
    CHECK (b.window.sent[0].first == "report");
    const auto info = b.window.sent[0].second;
    CHECK (info["state"] == "idle");
    CHECK (info["details"] == b.plugin->bugReportDetails());
    CHECK (info["crash"] == juce::var (false));
    CHECK (info["steps"].toString().contains ("reportOpen"));

    // Nothing written, nothing sent.
    b.send ("reportSend", R"({"description": "  "})");
    CHECK (b.posted->isEmpty());

    b.send ("params", R"({"mix": 40})");
    b.send ("reportSend", R"({"description": "Freeze stuck on", "replyTo": "tester@example.org"})");
    CHECK (b.reports.status()["state"] == "sending");
    REQUIRE (testing::pumpUntil ([&] { return b.reports.status()["state"] == "sent"; }));
    REQUIRE (b.posted->size() == 1);

    const auto report = juce::JSON::parse ((*b.posted)[0]);
    CHECK (report["kind"] == "bug");
    CHECK (report["description"] == "Freeze stuck on");
    CHECK (report["replyTo"] == "tester@example.org");
    CHECK (report["details"] == b.plugin->bugReportDetails());
    CHECK (report["steps"].toString().contains ("changed mix"));
    CHECK_FALSE (report.hasProperty ("crash"));
    CHECK (b.reports.status()["message"].toString().startsWith ("Sent."));

    // The relay can't be reached: the page is told, in words.
    b.relayStatus->store (0);
    b.send ("reportSend", R"({"description": "Again"})");
    REQUIRE (testing::pumpUntil ([&] { return b.reports.status()["state"] == "failed"; }));
    CHECK (b.reports.status()["message"].toString().startsWith ("Couldn't reach the report server"));

    // Opening the window again forgets the last answer.
    b.send ("reportOpen");
    CHECK (b.reports.status()["state"] == "idle");
}

TEST_CASE ("A waiting crash report is offered, sent with the report, then let go", "[bridge][report][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    REQUIRE (b.crashFolder.createDirectory());
    const auto file = b.crashFolder.getChildFile ("crash-1800000000.txt");
    REQUIRE (file.replaceWithText ("Drenched crashed: signal 11 (SIGSEGV)"));

    const auto shown = b.messages.reportInfo (false);
    CHECK (shown["crash"].toString().contains ("2027"));
    CHECK_FALSE (shown.hasProperty ("crashText"));

    b.send ("reportOpen");
    CHECK (b.window.sent.back().second["crashText"] == "Drenched crashed: signal 11 (SIGSEGV)");

    b.send ("copyReport", R"({"crash": true})");
    CHECK (b.window.clipboard.endsWith ("Crash:\nDrenched crashed: signal 11 (SIGSEGV)"));

    // A crash report needs no description, and it is deleted once it has arrived.
    b.relayStatus->store (502);
    b.send ("reportSend", R"({"crash": true})");
    REQUIRE (testing::pumpUntil ([&] { return b.reports.status()["state"] == "failed"; }));
    CHECK (file.existsAsFile());

    b.relayStatus->store (200);
    b.send ("reportSend", R"({"crash": true, "description": "Loading a big IR"})");
    REQUIRE (testing::pumpUntil ([&] { return b.reports.status()["state"] == "sent"; }));
    const auto report = juce::JSON::parse (b.posted->strings.getLast());
    CHECK (report["kind"] == "crash");
    CHECK (report["crash"] == "Drenched crashed: signal 11 (SIGSEGV)");
    CHECK (report["description"] == "Loading a big IR");
    CHECK_FALSE (file.existsAsFile());
    CHECK (b.messages.reportInfo (false)["crash"] == juce::var (false));

    // Or the person lets it go without sending it.
    REQUIRE (file.replaceWithText ("another"));
    b.send ("reportDismissCrash");
    CHECK_FALSE (file.existsAsFile());
    CHECK (b.window.sent.back().first == "report");
    CHECK (b.window.sent.back().second["crash"] == juce::var (false));
}

TEST_CASE ("Capture messages start and stop a capture, and the window shows it", "[bridge]")
{
    Bridge b;

    // Not prepared to play, so there is nothing to capture through: it fails, and says so.
    b.send ("startCapture", R"({"method": "clap", "listenSeconds": 4})");
    CHECK (b.window.capture == 1);
    CHECK (b.plugin->captureStatus()["stage"] == "failed");
    CHECK (b.plugin->captureStatus()["message"].toString().contains ("no audio input"));

    b.send ("cancelCapture");
    CHECK (b.window.capture == 2);

    // With a recorder or phone, the window asks which recording.
    b.send ("useRecording", R"({"method": "sweep"})");
    b.send ("useRecording", R"({"method": "clap"})");
    b.send ("useRecording");
    CHECK (b.window.chosen == std::vector<juce::String> { "sweep", "clap", "sweep" });
}

TEST_CASE ("In the standalone app the page's words about it go to the app, and a plug-in has nobody for them", "[bridge][app]")
{
    struct App final : AppControls
    {
        juce::var state() override { return {}; }
        void handle (const juce::var& message) override { heard.add (juce::JSON::toString (message, true)); }
        float inputLevel() const override { return 0.0f; }

        juce::StringArray heard;
    };

    App app;
    Bridge b;
    CHECK (b.plugin->app() == nullptr);
    CHECK (b.send ("app", R"({"do": "input", "on": true})")); // a message it knows, all the same

    app.giveTo (*b.plugin);
    CHECK (b.plugin->app() == &app);
    CHECK (b.send ("app", R"({"do": "pick", "what": "buffer", "choice": 256})"));
    REQUIRE (app.heard.size() == 1);
    CHECK (app.heard[0] == R"({"do": "pick", "what": "buffer", "choice": 256})");

    // There is no track to speak of there.
    b.send ("startCapture", R"({"method": "clap", "listenSeconds": 4})");
    CHECK (b.plugin->captureStatus()["stage"] == "failed");
    CHECK (b.plugin->captureStatus()["message"].toString().contains ("Audio settings"));
}

TEST_CASE ("The licence messages go to the licence manager", "[bridge][licence]")
{
    // The licence itself is tested in drenched_licence_tests (LicenceManagerTests.cpp), in
    // a build where it is checked. Here, in whichever build this is: an empty number is
    // refused with a message, or ignored in a beta build, which has no licence.
    Bridge b;

    b.send ("licenceActivate", R"({"licence": ""})");
    const auto status = b.licence.manager->status();

    if (LicenceManager::isBeta())
    {
        CHECK (status["state"] == "beta");
        CHECK (status["message"].toString().isEmpty());
    }
    else
    {
        CHECK_THAT (status["message"].toString().toStdString(), ContainsSubstring ("Type your licence number"));
    }

    b.send ("licenceCode", R"({"code": "DRN1.not-a-code"})");

    if (LicenceManager::isBeta())
        CHECK (b.licence.manager->status()["message"].toString().isEmpty());
    else
        CHECK_THAT (b.licence.manager->status()["message"].toString().toStdString(), ContainsSubstring ("isn't a whole activation code"));

    b.send ("licenceOpen");
    CHECK (b.licence.manager->status()["message"].toString().isEmpty());

    b.send ("licenceDeactivate"); // nothing to give back
    CHECK_FALSE (static_cast<bool> (b.licence.manager->status()["busy"]));
}

TEST_CASE ("A drop the plugin can't take is refused, and the page told", "[bridge][drop]")
{
    Bridge b;

    SECTION ("too large to send")
    {
        b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "huge.wav", "size": 99999999999})");
        REQUIRE (b.window.sent.size() == 1);
        CHECK (b.window.sent[0].first == "dropFailed");
        CHECK (b.window.sent[0].second["name"] == "huge.wav");
        CHECK (static_cast<bool> (b.window.sent[0].second["large"]));
    }

    SECTION ("a piece that isn't base64, or runs past the size")
    {
        b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "hall.wav", "size": 3})");
        b.send ("dropIr", R"({"stage": "piece", "id": 6, "data": "!!!"})"); // another drop's: ignored
        CHECK (b.window.sent.empty());

        b.send ("dropIr", R"({"stage": "piece", "id": 5, "data": "AQIDBAU="})");
        REQUIRE (b.window.sent.size() == 1);
        CHECK (b.window.sent[0].first == "dropFailed");
        CHECK (b.window.sent[0].second["name"] == "hall.wav");
        CHECK_FALSE (static_cast<bool> (b.window.sent[0].second["large"]));

        // Abandoned, so its end says nothing more.
        b.send ("dropIr", R"({"stage": "end", "id": 5})");
        CHECK (b.window.sent.size() == 1);
    }

    SECTION ("files that aren't one impulse response, with why")
    {
        b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "Hall L.wav and Plate.wav", "size": 7, "files": [{"name": "Hall L.wav", "size": 3}, {"name": "Plate.wav", "size": 4}]})");
        REQUIRE (b.window.sent.size() == 1);
        CHECK (b.window.sent[0].first == "dropFailed");
        CHECK (b.window.sent[0].second["name"] == "Hall L.wav and Plate.wav");
        CHECK (b.window.sent[0].second["why"].toString().startsWith ("Drenched can't tell from their names"));
        CHECK_FALSE (static_cast<bool> (b.window.sent[0].second["large"]));

        // Nothing it sends after that is for anything.
        b.send ("dropIr", R"({"stage": "piece", "id": 5, "data": "AQID"})");
        b.send ("dropIr", R"({"stage": "end", "id": 5})");
        CHECK (b.window.sent.size() == 1);
        CHECK_FALSE (b.importFolder.exists());
    }

    SECTION ("a set too large to send, or of files that don't say what they are")
    {
        b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "Hall", "size": 600000000, "files": [{"name": "Hall L.wav", "size": 300000000}, {"name": "Hall R.wav", "size": 300000000}]})");
        REQUIRE (b.window.sent.size() == 1);
        CHECK (static_cast<bool> (b.window.sent[0].second["large"]));
        CHECK (b.window.sent[0].second["why"].toString().isEmpty());

        for (const auto* files : { "[]", "[1, null]", "[{}, {}]", R"([{"name": ["Hall L.wav"], "size": "x"}, {"size": 4}])", R"([{"name": "Hall L.wav", "size": -1}, {"name": "Hall R.wav", "size": 4}])" })
        {
            INFO (files);
            b.window.sent.clear();
            b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "Hall", "files": )" + juce::String (files) + "}");
            REQUIRE (b.window.sent.size() == 1);
            CHECK (b.window.sent[0].first == "dropFailed");
        }
    }

    SECTION ("cancelled")
    {
        b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "hall.wav", "size": 3})");
        b.send ("dropIr", R"({"stage": "cancel", "id": 5})");
        b.send ("dropIr", R"({"stage": "end", "id": 5})");
        CHECK (b.window.sent.empty());
        CHECK_FALSE (b.importFolder.exists());
    }

    SECTION ("ended before all of it arrived")
    {
        b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "hall.wav", "size": 3})");
        b.send ("dropIr", R"({"stage": "piece", "id": 5, "data": "AQI="})");
        b.send ("dropIr", R"({"stage": "end", "id": 5})");
        REQUIRE (b.window.sent.size() == 1);
        CHECK (b.window.sent[0].first == "dropFailed");
    }
}

namespace
{
    /** A tenth of a second of decaying noise as a WAV file's bytes. */
    juce::MemoryBlock smallPlate (int channels = 2, int seed = 3)
    {
        juce::MemoryBlock data;
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (new juce::MemoryOutputStream (data, false), 48000.0, static_cast<unsigned int> (channels), 24, {}, 0));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> ir (channels, 4800);
        juce::Random random (seed);

        for (int ch = 0; ch < channels; ++ch)
            for (int n = 0; n < ir.getNumSamples(); ++n)
                ir.setSample (ch, n, (random.nextFloat() - 0.5f) * std::exp (-n / 800.0f));

        REQUIRE (writer->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples()));
        writer.reset(); // which finishes the file
        return data;
    }

    /** Sends plate.wav as the page does, in two pieces. */
    void dropPlate (Bridge& b, const juce::MemoryBlock& data, bool keepSettings)
    {
        const auto half = data.getSize() / 2;
        const auto piece = [&] (size_t from, size_t to) { return juce::Base64::toBase64 (static_cast<const char*> (data.getData()) + from, to - from); };

        b.send ("dropIr", "{\"stage\": \"start\", \"id\": 8, \"name\": \"plate.wav\", \"size\": " + juce::String (static_cast<juce::int64> (data.getSize()))
                              + (keepSettings ? ", \"keep\": true}" : "}"));
        b.send ("dropIr", "{\"stage\": \"piece\", \"id\": 8, \"data\": \"" + piece (0, half) + "\"}");
        b.send ("dropIr", "{\"stage\": \"piece\", \"id\": 8, \"data\": \"" + piece (half, data.getSize()) + "\"}");
        b.send ("dropIr", R"({"stage": "end", "id": 8})");
    }
}

namespace
{
    /** Sends files as the page does those dropped together: a start that names each, then the
        bytes of all of them, in pieces. */
    void dropTogether (Bridge& b, const std::vector<FileBytes>& files, bool keepSettings)
    {
        juce::Array<juce::var> list;
        juce::MemoryBlock all;

        for (const auto& file : files)
        {
            auto entry = std::make_unique<juce::DynamicObject>();
            entry->setProperty ("name", file.name);
            entry->setProperty ("size", static_cast<juce::int64> (file.data.getSize()));
            list.add (juce::var (entry.release()));
            all.append (file.data.getData(), file.data.getSize());
        }

        auto start = std::make_unique<juce::DynamicObject>();
        start->setProperty ("stage", "start");
        start->setProperty ("id", 9);
        start->setProperty ("name", "those");
        start->setProperty ("size", static_cast<juce::int64> (all.getSize()));
        start->setProperty ("files", list);
        start->setProperty ("keep", keepSettings);
        b.send ("dropIr", juce::JSON::toString (juce::var (start.release())));

        for (size_t at = 0; at < all.getSize(); at += 10000)
            b.send ("dropIr", "{\"stage\": \"piece\", \"id\": 9, \"data\": \""
                                  + juce::Base64::toBase64 (static_cast<const char*> (all.getData()) + at, std::min<size_t> (10000, all.getSize() - at)) + "\"}");

        b.send ("dropIr", R"({"stage": "end", "id": 9})");
    }
}

TEST_CASE ("The files of a set dropped together are kept together and played as one", "[bridge][drop][split][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    const auto left = smallPlate (1, 1), right = smallPlate (1, 2);
    dropTogether (b, { { "Hall R.wav", right }, { "Hall L.wav", left } }, false);
    CHECK (b.window.sent.empty());
    REQUIRE (testing::pumpUntil ([&] { return ! b.window.sent.empty(); }));

    CHECK (b.window.sent[0].first == "dropRead");
    CHECK (b.window.sent[0].second["name"] == "Hall L+R.wav");
    CHECK (b.window.sent[0].second["error"].toString().isEmpty());
    CHECK (static_cast<bool> (b.window.sent[0].second["plays"]));
    CHECK (b.ui (UiIDs::irPath).toString() == b.importFolder.getChildFile ("Hall {L,R}.wav").getFullPathName());
    CHECK (b.plugin->impulseResponseInfo()["name"].toString() == "Hall");
    CHECK (static_cast<int> (b.plugin->impulseResponseInfo()["ch"]) == 2);

    juce::MemoryBlock keptLeft, keptRight;
    CHECK (b.importFolder.getChildFile ("Hall L.wav").loadFileAsData (keptLeft));
    CHECK (b.importFolder.getChildFile ("Hall R.wav").loadFileAsData (keptRight));
    CHECK (keptLeft == left);
    CHECK (keptRight == right);
}

TEST_CASE ("A preset that plays a split impulse response asks for all of its files, and takes them together", "[bridge][drop][split][presets][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    b.send ("ready");
    const auto left = smallPlate (1, 1), right = smallPlate (1, 2);
    const auto bytes = juce::String (static_cast<juce::int64> (left.getSize() + right.getSize()));
    const auto add = [&b] (const juce::String& scene)
    {
        b.window.sent.clear();
        b.send ("presetAdd", "{\"files\": [{\"name\": \"Theirs\", \"text\": \"<DrenchedPreset format=\\\"1\\\"><scene spaceId=\\\"user\\\" "
                                 + scene.replace ("\"", "\\\"") + "/></DrenchedPreset>\"}]}");

        for (const auto& [event, payload] : b.window.sent)
            if (event == "presets")
                return payload;

        return juce::var();
    };
    const auto namesIn = [] (const juce::var& list)
    {
        juce::StringArray names;

        for (int n = 0; n < list.size(); ++n)
            names.add (list[n].toString());

        return names;
    };

    const auto asked = add ("irPath=\"/nowhere/Hall {L,R}.wav\" irCopy=\"Hall 2 {L,R}.wav\" irBytes=\"" + bytes + "\"");
    CHECK (namesIn (asked["missing"]) == juce::StringArray { "Hall L.wav", "Hall R.wav" });
    CHECK (namesIn (asked["missingCopy"]) == juce::StringArray { "Hall 2 L.wav", "Hall 2 R.wav" });
    CHECK (asked["missingBytes"].toString() == bytes);
    CHECK_THAT (asked["message"].toString().toStdString(),
                ContainsSubstring ("The impulse response it plays, Hall L.wav and Hall R.wav, or its copies Hall 2 L.wav and Hall 2 R.wav, couldn't be found on this computer. "
                                   "Drop those files on this window together, then choose Update to keep them with the preset."));
    REQUIRE (static_cast<bool> (b.plugin->impulseResponseInfo()["missing"]));

    dropTogether (b, { { "Hall 2 L.wav", left }, { "Hall 2 R.wav", right } }, true);
    REQUIRE (testing::pumpUntil ([&] { return ! static_cast<bool> (b.plugin->impulseResponseInfo()["missing"]); }));
    CHECK (b.plugin->impulseResponseInfo()["name"].toString() == "Hall 2");
    CHECK (b.ui (UiIDs::irPath).toString() == b.importFolder.getChildFile ("Hall 2 {L,R}.wav").getFullPathName());
}

TEST_CASE ("The sweep is saved beside the other folders, which is then shown", "[bridge][capture][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    const auto folder = b.importFolder.getSiblingFile ("Sweeps");

    b.send ("saveSweep", R"({"speakers": 2, "sweepSeconds": 5, "tailSeconds": 3})");
    REQUIRE (testing::pumpUntil ([&] { return ! b.window.opened.isEmpty(); }));
    CHECK (b.window.opened == juce::StringArray { folder.getFullPathName() });
    CHECK (folder.getChildFile ("Drenched sweep 5 s - ring-out 3 s - left then right.wav").existsAsFile());
    CHECK (b.plugin->captureStatus()["message"].toString().startsWith ("Saved as Drenched sweep 5 s"));

    // Saved again, the page is told so again.
    b.send ("saveSweep", R"({"speakers": 2, "sweepSeconds": 5, "tailSeconds": 3})");
    CHECK (b.window.capture == 2);
    CHECK (b.plugin->captureStatus()["message"].toString().isEmpty());
    REQUIRE (testing::pumpUntil ([&] { return b.window.opened.size() == 2; }));
    CHECK (b.plugin->captureStatus()["message"].toString().startsWith ("Saved as Drenched sweep 5 s"));
    CHECK (folder.getNumberOfChildFiles (juce::File::findFiles) == 1); // the same file

    // One there is no sweep like is said to have failed, and shows no folder.
    b.send ("saveSweep", R"({"speakers": 1, "sweepSeconds": 7, "tailSeconds": 3})");
    REQUIRE (testing::pumpUntil ([&] { return b.plugin->captureStatus()["stage"] == "failed"; }));
    CHECK (b.window.opened.size() == 2);
}

TEST_CASE ("A recording dropped for a capture is worked out, not loaded as it is", "[bridge][drop][capture][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    const auto spaceBefore = b.plugin->chosenSpaceId();

    b.send ("dropIr", R"({"stage": "start", "id": 3, "name": "../Nave: one.wav", "size": 5, "recording": "clap"})");
    b.send ("dropIr", R"({"stage": "piece", "id": 3, "data": "AQIDBAU="})");
    CHECK (b.window.capture == 0);
    b.send ("dropIr", R"({"stage": "end", "id": 3})");
    CHECK (b.window.capture == 1);
    CHECK (b.plugin->captureStatus()["stage"] == "working");
    CHECK (b.plugin->captureStatus()["message"] == "Looking for the clap in ..Nave one.wav.");

    REQUIRE (testing::pumpUntil ([&] { return b.plugin->captureStatus()["stage"] == "failed"; }));
    CHECK (b.plugin->captureStatus()["message"].toString().contains ("isn't an audio file Drenched can read"));
    CHECK (b.window.sent.empty());
    CHECK_FALSE (b.importFolder.exists()); // nothing of it is kept
    CHECK (b.plugin->chosenSpaceId() == spaceBefore);

    // With a file for each microphone, every one of them gets there, and its own bytes with it.
    b.send ("dropIr", R"({"stage": "start", "id": 4, "name": "Nave_Tr3.wav and Nave_Tr4.wav", "size": 5, "recording": "sweep",
                          "files": [{"name": "Nave_Tr3.wav", "size": 2}, {"name": "Nave_Tr4.wav", "size": 3}]})");
    b.send ("dropIr", R"({"stage": "piece", "id": 4, "data": "AQIDBAU="})");
    b.send ("dropIr", R"({"stage": "end", "id": 4})");
    CHECK (b.window.capture == 2);
    CHECK (b.plugin->captureStatus()["message"] == "Looking for the sweep in Nave_Tr3.wav and Nave_Tr4.wav.");
    REQUIRE (testing::pumpUntil ([&] { return b.plugin->captureStatus()["stage"] == "failed"; }));
    CHECK (b.plugin->captureStatus()["message"].toString().startsWith ("Nave_Tr3.wav isn't an audio file"));
    CHECK (b.window.sent.empty());

    // Files that aren't one recording are refused before any of them is sent.
    b.send ("dropIr", R"({"stage": "start", "id": 5, "name": "Near.wav and Far.wav", "size": 5, "recording": "sweep",
                          "files": [{"name": "Near.wav", "size": 2}, {"name": "Far.wav", "size": 3}]})");
    REQUIRE (b.window.sent.size() == 1);
    CHECK (b.window.sent[0].first == "dropFailed");
    CHECK (b.window.sent[0].second["why"].toString().contains ("which microphone each file is"));
    CHECK (b.window.sent[0].second["large"] == juce::var (false));
    b.window.sent.clear();

    // The next drop is a file like any other again.
    dropPlate (b, smallPlate(), false);
    CHECK (testing::pumpUntil ([&] { return b.plugin->impulseResponseInfo()["name"].toString().contains ("plate"); }));
}

TEST_CASE ("A whole dropped file is kept in the import folder and loaded", "[bridge][drop][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    const auto data = smallPlate();
    dropPlate (b, data, false);
    CHECK (b.window.sent.empty());

    const auto kept = b.importFolder.getChildFile ("plate.wav");
    CHECK (testing::pumpUntil ([&] { return b.plugin->impulseResponseInfo()["name"].toString().contains ("plate"); }));

    juce::MemoryBlock read;
    REQUIRE (kept.loadFileAsData (read));
    CHECK (read == data);

    REQUIRE (b.window.sent.size() == 1);
    CHECK (b.window.sent[0].first == "dropRead");
    CHECK (b.window.sent[0].second["name"] == "plate.wav");
    CHECK (b.window.sent[0].second["error"].toString().isEmpty());
    CHECK (static_cast<bool> (b.window.sent[0].second["plays"]));
}

TEST_CASE ("The impulse response dropped with a preset is part of the step that added it", "[bridge][drop][history][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;
    b.send ("ready");
    b.send ("params", R"({"mix": 80})");
    const auto space = b.ui (UiIDs::spaceId).toString();
    const auto told = [&b] (const char* event, const char* which)
    {
        for (auto message = b.window.sent.rbegin(); message != b.window.sent.rend(); ++message)
            if (message->first == event)
                return message->second[which].toString();

        return juce::String ("never sent");
    };
    const auto dropped = [&]
    {
        b.window.sent.clear();
        dropPlate (b, smallPlate(), true);
        CHECK (testing::pumpUntil ([&] { return told ("dropRead", "name") == "plate.wav"; }));
        CHECK_FALSE (static_cast<bool> (b.plugin->impulseResponseInfo()["missing"]));
        b.messages.noticeSpace(); // as the window does a moment later
    };

    // Outside the macro: Microsoft's preprocessor can't quote a raw string with \" in it.
    const auto theirs = R"({"files": [{"name": "Theirs", "text": "<DrenchedPreset format=\"1\"><scene spaceId=\"user\" mix=\"33\" irPath=\"/nowhere/plate.wav\" irBytes=\"9\"/></DrenchedPreset>"}]})";
    REQUIRE (b.send ("presetAdd", theirs));
    REQUIRE (told ("presets", "missing") == "plate.wav");
    REQUIRE (static_cast<bool> (b.plugin->impulseResponseInfo()["missing"]));

    SECTION ("which one Undo takes back, and one Redo brings back playing")
    {
        dropped();
        b.send ("undo");
        CHECK (told ("history", "done") == "Undone: Preset");
        CHECK (b.ui (UiIDs::spaceId).toString() == space);
        CHECK (near (b.plain (ParamIDs::mix), 80.0f));

        b.send ("redo");
        CHECK (near (b.plain (ParamIDs::mix), 33.0f));
        CHECK (b.ui (UiIDs::irPath).toString() == b.importFolder.getChildFile ("plate.wav").getFullPathName());
        CHECK_FALSE (b.plugin->getUiState().hasProperty (UiIDs::irBytes));
    }

    SECTION ("unless something else was changed in between")
    {
        b.send ("params", R"({"mix": 50})");
        dropped();
        b.send ("undo");
        CHECK (told ("history", "done") == "Undone: Space");
        CHECK (near (b.plain (ParamIDs::mix), 50.0f));
        CHECK (static_cast<bool> (b.plugin->impulseResponseInfo()["missing"]));
    }
}

TEST_CASE ("describe turns words into a room, and applies it when asked", "[bridge][describe]")
{
    Bridge b;
    b.send ("ui", R"({"spaceId": "stpauls-hall"})");
    b.window.sent.clear();
    b.window.interface = 0;

    SECTION ("a preview changes nothing")
    {
        REQUIRE (b.send ("describe", R"({"words": "small tiled bathroom", "apply": false})"));
        REQUIRE (b.window.sent.size() == 1);
        const auto& [event, room] = b.window.sent[0];
        CHECK (event == "described");
        CHECK (room["kind"].toString() == "room");
        CHECK (room["place"].toString().contains ("bathroom"));
        CHECK (room["from"].toString() == "words");
        CHECK_FALSE (static_cast<bool> (room["applied"]));
        CHECK (static_cast<bool> (room["known"]));
        CHECK (room["bands"].size() == 8);
        CHECK (static_cast<double> (room["W"]) > 0.5);
        CHECK (room["understood"].size() == 3);
        CHECK (room["mat"].toString().containsIgnoreCase ("tiles"));
        CHECK (b.ui (UiIDs::spaceId).toString() == "stpauls-hall");
        CHECK (b.ui (UiIDs::roomSize).isVoid());
        CHECK (b.window.interface == 0);
    }

    SECTION ("applied, the described room is the space, named as asked")
    {
        REQUIRE (b.send ("describe", R"({"words": "stone cathedral, long and narrow", "name": "Nave", "apply": true})"));
        REQUIRE (b.window.sent.size() == 1);
        const auto& room = b.window.sent[0].second;
        CHECK (room["name"].toString() == "Nave");
        CHECK (room["kind"].toString() == "chapel"); // the modelled space it borrows from
        CHECK (room["place"].toString().contains ("cathedral"));
        CHECK (static_cast<bool> (room["applied"]));
        CHECK (static_cast<double> (room["D"]) > static_cast<double> (room["W"]));
        CHECK (b.ui (UiIDs::spaceId).toString() == "described");
        CHECK (b.ui (UiIDs::roomName).toString() == "Nave");
        CHECK (b.ui (UiIDs::roomKind).toString() == "chapel");
        CHECK (b.ui (UiIDs::roomPlace).toString().contains ("cathedral"));
        CHECK (b.ui (UiIDs::roomWords).toString() == "stone cathedral, long and narrow");
        CHECK (b.ui (UiIDs::roomFrom).toString() == "words");
        CHECK (juce::StringArray::fromTokens (b.ui (UiIDs::roomSize).toString(), " ", "").size() == 3);
        CHECK (juce::StringArray::fromTokens (b.ui (UiIDs::roomDecay).toString(), " ", "").size() == 8);
        CHECK (b.window.interface == 1);

        // What the plugin keeps of the room is what it told the page.
        const auto kept = b.plugin->describedRoomInfo();
        CHECK (kept["name"].toString() == "Nave");
        CHECK (kept["place"].toString() == room["place"].toString());
        CHECK (near (static_cast<float> (kept["W"]), static_cast<float> (room["W"])));
        CHECK (near (static_cast<float> (kept["bands"][3]), static_cast<float> (room["bands"][3])));
    }

    SECTION ("nothing understood is still a room, and says so")
    {
        REQUIRE (b.send ("describe", R"({"words": "zxqv", "apply": false})"));
        const auto& room = b.window.sent[0].second;
        CHECK_FALSE (static_cast<bool> (room["known"]));
        CHECK (room["understood"].size() == 0);
        CHECK (room["bands"].size() == 8);
    }

    SECTION ("words are trimmed and cut, a name too")
    {
        const auto words = juce::String::repeatedString ("hall ", 200);
        b.send ("describe", "{\"words\": \"  " + words + "\", \"name\": \"" + juce::String::repeatedString ("n", 100) + "\", \"apply\": true}");
        CHECK (b.ui (UiIDs::roomWords).toString().length() <= 400);
        CHECK (b.ui (UiIDs::roomName).toString().length() == 64);
    }
}

TEST_CASE ("describePhoto asks the window for a photograph, or reads the one the page sends", "[bridge][describe]")
{
    Bridge b;

    SECTION ("no picture: the window chooses one")
    {
        REQUIRE (b.send ("describePhoto", R"({})"));
        CHECK (b.window.chosen == std::vector<juce::String> { "photo" });
        CHECK (b.window.sent.empty());
    }

    SECTION ("a picture that isn't whole is refused")
    {
        REQUIRE (b.send ("describePhoto", R"({"name": "kitchen.jpg", "rgb": "AQIDBAU="})"));
        CHECK (b.window.chosen.empty());
        REQUIRE (b.window.sent.size() == 1);
        CHECK (b.window.sent[0].first == "described");
        CHECK (b.window.sent[0].second["name"].toString() == "kitchen.jpg");
        CHECK (b.window.sent[0].second["error"].toString().isNotEmpty());
        CHECK (b.window.interface == 0);
    }

    SECTION ("a picture that isn't base64 is refused")
    {
        REQUIRE (b.send ("describePhoto", R"({"name": "kitchen.jpg", "rgb": "!!!"})"));
        REQUIRE (b.window.sent.size() == 1);
        CHECK (b.window.sent[0].second["error"].toString().isNotEmpty());
    }
}

TEST_CASE ("A whole photograph the page sends is looked at in the background, then is the room", "[bridge][describe][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;

    const auto file = juce::File (DRENCHED_TEST_DATA_DIR).getChildFile ("scene").getChildFile ("chapel.rgb");
    juce::MemoryBlock rgb;
    REQUIRE (file.loadFileAsData (rgb));
    REQUIRE (rgb.getSize() == static_cast<size_t> (SceneNet::side * SceneNet::side * 3));

    REQUIRE (b.send ("describePhoto", "{\"name\": \"chapel.jpg\", \"rgb\": \"" + juce::Base64::toBase64 (rgb.getData(), rgb.getSize()) + "\"}"));
    CHECK (b.window.sent.empty()); // looked at in the background
    REQUIRE (testing::pumpUntil ([&] { return ! b.window.sent.empty(); }, 60000));

    REQUIRE (b.window.sent.size() == 1);
    const auto& room = b.window.sent[0].second;
    CHECK (room["error"].isVoid());
    CHECK (room["name"].toString() == "chapel.jpg");
    CHECK (room["from"].toString() == "photo");
    CHECK (room["kind"].toString() == "chapel");
    CHECK (static_cast<bool> (room["applied"]));
    REQUIRE (room["seen"].size() == 5);
    CHECK (room["seen"][0]["name"].toString() == "church/indoor");
    CHECK (static_cast<double> (room["seen"][0]["probability"]) > 0.8);
    CHECK (b.ui (UiIDs::spaceId).toString() == "described");
    CHECK (b.ui (UiIDs::roomFrom).toString() == "photo");
    CHECK (b.ui (UiIDs::roomName).toString() == "chapel.jpg");
    CHECK (b.window.interface == 1);
}

namespace
{
    /** A JPEG of a picture given as rows of RGB, with an Exif segment saying the
        orientation, as a camera writes it. */
    juce::MemoryBlock jpegWithOrientation (const std::vector<std::uint8_t>& rgb, int width, int height, int orientation)
    {
        juce::Image image (juce::Image::RGB, width, height, false);

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const auto* p = rgb.data() + static_cast<size_t> ((y * width + x) * 3);
                image.setPixelAt (x, y, juce::Colour (p[0], p[1], p[2]));
            }

        juce::MemoryOutputStream encoded;
        juce::JPEGImageFormat jpeg;
        jpeg.setQuality (0.97f);
        REQUIRE (jpeg.writeImageToStream (image, encoded));

        // Exif, big-endian: IFD0 with the one tag.
        const std::uint8_t exif[] { 0xFF, 0xE1, 0x00, 0x22, 'E', 'x', 'i', 'f', 0, 0,
                                    'M', 'M', 0, 42, 0, 0, 0, 8,
                                    0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, static_cast<std::uint8_t> (orientation), 0, 0,
                                    0, 0, 0, 0 };
        juce::MemoryBlock out;
        out.append (encoded.getData(), 2); // the start of image
        out.append (exif, sizeof (exif));
        out.append (static_cast<const char*> (encoded.getData()) + 2, encoded.getDataSize() - 2);
        return out;
    }

    juce::var lookAtFile (Bridge& b, const juce::File& file)
    {
        juce::var result;
        auto done = false;
        b.plugin->describePhotoAsync (file, [&] (const juce::var& r) { result = r; done = true; });
        REQUIRE (testing::pumpUntil ([&] { return done; }, 60000));
        return result;
    }
}

TEST_CASE ("A picture file that says it is enormous is refused before it is decoded", "[bridge][describe][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;

    // A PNG of 1,000,000 x 1,000,000 pixels in a few kilobytes: decoding it would want
    // 4 TB, which JUCE's PNG reader does not check before writing.
    juce::MemoryOutputStream png;
    const std::uint8_t signature[] { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    png.write (signature, sizeof (signature));
    juce::MemoryOutputStream ihdr;
    ihdr.write ("IHDR", 4);
    ihdr.writeIntBigEndian (1000000);
    ihdr.writeIntBigEndian (1000000);
    const std::uint8_t format[] { 8, 2, 0, 0, 0 };
    ihdr.write (format, sizeof (format));
    png.writeIntBigEndian (13);
    png.write (ihdr.getData(), ihdr.getDataSize());
    png.writeIntBigEndian (0); // the check, unread
    juce::MemoryBlock zeros (4096, true);
    png.writeIntBigEndian (static_cast<int> (zeros.getSize()));
    png.write ("IDAT", 4);
    png.write (zeros.getData(), zeros.getSize());
    png.writeIntBigEndian (0);

    const juce::TemporaryFile temp (".png");
    REQUIRE (temp.getFile().replaceWithData (png.getData(), png.getDataSize()));

    const auto result = lookAtFile (b, temp.getFile());
    CHECK (result["error"].toString().contains ("isn't one it can read"));
    CHECK (b.ui (UiIDs::spaceId).toString() != "described");

    // And a file that is no picture at all says the same.
    const juce::TemporaryFile text (".jpg");
    REQUIRE (text.getFile().replaceWithText ("not a picture"));
    CHECK (lookAtFile (b, text.getFile())["error"].toString().contains ("isn't one it can read"));
}

TEST_CASE ("A chosen photograph a phone stored on its side is looked at upright", "[bridge][describe][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Bridge b;

    // The picture is kept in the repository, so that an ordinary run reads a JPEG as the
    // plugin does and never writes one: the JPEG writer JUCE carries shifts negative
    // numbers, which the undefined behaviour sanitizer stops at.
    // DRENCHED_UPDATE_SESSIONS=1 makes the picture again.
    const auto scenes = juce::File (DRENCHED_TEST_DATA_DIR).getChildFile ("scene");
    const auto kept = scenes.getChildFile ("chapel-sideways.jpg");

    if (updating())
    {
        juce::MemoryBlock upright;
        REQUIRE (scenes.getChildFile ("chapel.rgb").loadFileAsData (upright));
        constexpr int side = SceneNet::side;
        const auto* u = static_cast<const std::uint8_t*> (upright.getData());

        // As a phone stores a portrait shot: a quarter turn anticlockwise, orientation 6.
        std::vector<std::uint8_t> stored (upright.getSize());

        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                for (int c = 0; c < 3; ++c)
                    stored[static_cast<size_t> (((side - 1 - x) * side + y) * 3 + c)] = u[(y * side + x) * 3 + c];

        const auto jpeg = jpegWithOrientation (stored, side, side, 6);
        REQUIRE (kept.replaceWithData (jpeg.getData(), jpeg.getSize()));
    }

    REQUIRE (kept.existsAsFile());
    const auto room = lookAtFile (b, kept);
    REQUIRE (room["error"].isVoid());
    REQUIRE (room["seen"].size() == 5);
    CHECK (room["seen"][0]["name"].toString() == "church/indoor");
    CHECK (room["kind"].toString() == "chapel");
}

TEST_CASE ("Every event name the page may send is handled, and no other", "[bridge]")
{
    Bridge b;
    const auto names = PageMessages::names();

    auto once = names;
    once.removeDuplicates (false);
    CHECK (once == names);
    CHECK (names.contains ("params"));

    for (const auto* name : { "", "Params", "scene", "sceneStore ", "licenceactivate", "state", "nosuch" })
    {
        INFO (name);
        CHECK_FALSE (b.send (name, R"({"mix": 1})"));
    }

    CHECK (b.window.calls() == 0);
}

TEST_CASE ("The record the interface tests follow is up to date", "[bridge]")
{
    // tests/ui/bridge.test.mjs moves every control the page has and checks each message it
    // sends against this: every parameter id and range (the page sends values in the
    // parameter's own units), every event name the window listens for, every event the
    // window sends the page, and the interface keys ui takes. The interface tests run
    // without building the plugin, so the record is kept in the repository.
    testing::Plugin plugin;
    auto& state = plugin->getState();

    // Six significant digits, and zero for a value within float rounding of zero: a default of
    // 0 read back through the 0 to 1 range comes out as about 3e-7 on some platforms (macOS).
    const auto number = [] (float v, float span)
    {
        if (std::abs (v) < span * 1.0e-5f)
            v = 0.0f;

        return juce::var (juce::String::formatted ("%.6g", static_cast<double> (v)).getDoubleValue());
    };
    const auto list = [] (const juce::StringArray& items)
    {
        juce::Array<juce::var> array;

        for (const auto& item : items)
            array.add (item);

        return juce::JSON::toString (juce::var (array), true);
    };

    juce::StringArray lines { "{",
                              "  \"about\": \"Made by tests/plugin/PageMessageTests.cpp from ParamIDs, PageMessages and PageEvents; "
                              "rewrite it with DRENCHED_UPDATE_SESSIONS=1 drenched_plugin_tests [bridge]\",",
                              "  \"parameters\": [" };

    for (const auto& id : ParamIDs::all())
    {
        auto* p = state.getParameter (id);
        REQUIRE (p != nullptr);
        const auto& range = p->getNormalisableRange();

        auto* object = new juce::DynamicObject();
        object->setProperty ("id", id);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p))
        {
            object->setProperty ("kind", "choice");
            juce::Array<juce::var> choices;

            for (const auto& c : choice->choices)
                choices.add (c);

            object->setProperty ("choices", choices);
        }
        else
        {
            object->setProperty ("kind", dynamic_cast<juce::AudioParameterBool*> (p) != nullptr ? "bool"
                                         : dynamic_cast<juce::AudioParameterInt*> (p) != nullptr ? "int" : "float");
        }

        const auto span = range.end - range.start;
        object->setProperty ("min", number (range.start, span));
        object->setProperty ("max", number (range.end, span));
        object->setProperty ("step", number (range.interval, span));
        object->setProperty ("default", number (p->convertFrom0to1 (p->getDefaultValue()), span));
        lines.add ("    " + juce::JSON::toString (juce::var (object), true) + (id == ParamIDs::all()[ParamIDs::all().size() - 1] ? "" : ","));
    }

    lines.add ("  ],");
    lines.add ("  \"toPlugin\": " + list (PageMessages::names()) + ",");
    lines.add ("  \"toPage\": " + list (PageEvents::all()) + ",");
    lines.add ("  \"interfaceKeys\": " + list (PageMessages::interfaceKeys()) + ",");
    lines.add ("  \"ownTempo\": { \"min\": " + juce::String (juce::roundToInt (tempoSync::slowestOwn)) + ", \"max\": " + juce::String (juce::roundToInt (tempoSync::fastestOwn))
               + ", \"usual\": " + juce::String (juce::roundToInt (tempoSync::usualOwn)) + " },");
    lines.add ("  \"sounds\": " + list ({ drySounds::ids.data(), static_cast<int> (drySounds::ids.size()) }) + ",");
    lines.add ("  \"rigOps\": " + list (rig::opNames()) + ",");
    lines.add ("  \"rigErrors\": " + list (rig::errorCodes()) + ",");
    lines.add ("  \"hostKeys\": " + list (HostKeys::codes()));
    lines.add ("}");

    const auto wanted = lines.joinIntoString ("\n") + "\n";
    const auto file = juce::File (DRENCHED_UI_TESTS_DIR).getChildFile ("bridge.json");

    // The record must be JSON the interface tests can read.
    REQUIRE (juce::JSON::parse (wanted).isObject());

    if (updating())
    {
        file.replaceWithText (wanted, false, false, "\n");
        return;
    }

    INFO ("tests/ui/bridge.json is out of date: an id, a range or an event name changed. Rewrite it with "
          "DRENCHED_UPDATE_SESSIONS=1 drenched_plugin_tests [bridge] and run the interface tests (tests/ui).");
    CHECK (file.loadFileAsString().removeCharacters ("\r") == wanted);
}
