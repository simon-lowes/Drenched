#include "PluginTestHelpers.h"

#include <Library.h>
#include <Presets.h>
#include <ReadyMade.h>
#include <SplitFiles.h>
#include <StartingPreset.h>

#include <drenched/Spaces.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>

using namespace drenched;

/*  Presets keep what a scene keeps, each in a file of its own that any session can load.
    The page's side of them is in PageMessageTests.cpp. */

namespace
{
    struct Folder
    {
        ~Folder() { parent.deleteRecursively(); }

        juce::File parent = testing::ownTempFile ("drenched-presets");
        juce::File dir = parent.getChildFile ("Presets");
    };

    float valueOf (DrenchedProcessor& p, const juce::String& id)
    {
        return p.getState().getRawParameterValue (id)->load();
    }

    void set (DrenchedProcessor& p, const juce::String& id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    juce::ValueTree settings (const juce::String& spaceId = "modelled-hall")
    {
        juce::ValueTree tree (SceneIDs::scene);
        tree.setProperty (SceneIDs::spaceId, spaceId, nullptr);
        return tree;
    }

    juce::StringArray names (const juce::File& folder)
    {
        juce::StringArray out;

        for (const auto& file : presets::all (folder))
            out.add (file.getFileNameWithoutExtension());

        return out;
    }

    juce::File put (const Folder& folder, const juce::String& name, const juce::String& text)
    {
        REQUIRE (folder.dir.createDirectory());
        const auto file = folder.dir.getChildFile (name + presets::extension);
        REQUIRE (file.replaceWithText (text));
        return file;
    }
}

TEST_CASE ("A preset loads every setting it keeps in another session", "[presets]")
{
    Folder folder;
    testing::Plugin first, second;
    juce::Random random (4);

    for (const auto& id : ParamIDs::all())
        if (id != ParamIDs::scene)
            first->getState().getParameter (id)->setValueNotifyingHost (random.nextFloat());

    first->getUiState().setProperty (UiIDs::spaceId, "modelled-plate", nullptr);
    first->getUiState().setProperty (UiIDs::speakers, "-3,10;0,0", nullptr);

    const auto file = presets::saveNew (folder.dir, "Everything", first->currentSettings());
    REQUIRE (file.existsAsFile());

    std::map<juce::String, float> before;

    for (const auto& id : ParamIDs::all())
        before[id] = valueOf (*second, id);

    juce::String problem;
    const auto read = presets::read (file, problem);
    REQUIRE (read.isValid());
    CHECK (problem.isEmpty());
    second->playPreset (read);

    for (const auto& id : ParamIDs::all())
    {
        INFO (id);
        const auto wanted = SceneIDs::isStored (id) ? valueOf (*first, id) : before[id];
        CHECK (std::abs (valueOf (*second, id) - wanted) <= 1.0e-4f * std::max (1.0f, std::abs (wanted)));
    }

    CHECK (second->getUiState().getProperty (UiIDs::spaceId).toString() == "modelled-plate");
    CHECK (second->getUiState().getProperty (UiIDs::speakers).toString() == "-3,10;0,0");
}

TEST_CASE ("A preset of one's own impulse response keeps a copy, and plays it when the file has moved or changed", "[presets]")
{
    Folder folder;
    const auto elsewhere = folder.parent.getChildFile ("elsewhere");
    REQUIRE (elsewhere.createDirectory());
    const auto file = elsewhere.getChildFile ("My hall.wav");
    REQUIRE (file.replaceWithText ("one hall"));
    const auto copies = folder.dir.getChildFile (presets::copies);
    const auto played = [] (const juce::File& preset) { juce::String problem; return presets::read (preset, problem).getProperty (SceneIDs::irPath).toString(); };
    auto own = settings ("user");
    own.setProperty (SceneIDs::irPath, file.getFullPathName(), nullptr);

    const auto first = presets::saveNew (folder.dir, "First", own);
    REQUIRE (first.existsAsFile());
    CHECK (copies.getChildFile ("My hall.wav").loadFileAsString() == "one hall");
    CHECK (played (first) == file.getFullPathName()); // the original, while it is there
    CHECK_FALSE (presets::lacksCopy (first));
    CHECK (names (folder.dir) == juce::StringArray { "First" });

    // The same file again needs no second copy; another of the same name gets one.
    REQUIRE (presets::write (first, own));
    CHECK (copies.getNumberOfChildFiles (juce::File::findFiles) == 1);
    REQUIRE (file.replaceWithText ("another hall"));
    const auto second = presets::saveNew (folder.dir, "Second", own);
    CHECK (copies.getChildFile ("My hall 2.wav").loadFileAsString() == "another hall");
    CHECK (played (second) == file.getFullPathName());
    CHECK (played (first) == copies.getChildFile ("My hall.wav").getFullPathName());

    // The folder on another computer, where the original never was.
    const auto moved = folder.parent.getChildFile ("Moved");
    REQUIRE (folder.dir.copyDirectoryTo (moved));
    REQUIRE (file.deleteFile());
    CHECK (juce::File (played (moved.getChildFile (second.getFileName()))) == moved.getChildFile (presets::copies).getChildFile ("My hall 2.wav"));

    // Saved again while it plays the copy, it is its own copy.
    auto fromCopy = settings ("user");
    fromCopy.setProperty (SceneIDs::irPath, copies.getChildFile ("My hall 2.wav").getFullPathName(), nullptr);
    const auto third = presets::saveNew (folder.dir, "Third", fromCopy);
    CHECK (copies.getNumberOfChildFiles (juce::File::findFiles) == 2);
    CHECK_FALSE (presets::lacksCopy (third));

    // Nothing to copy, or nowhere to put it: saved all the same, and known.
    CHECK (presets::lacksCopy (presets::saveNew (folder.dir, "Fourth", own)));
    CHECK_FALSE (presets::lacksCopy (presets::saveNew (folder.dir, "Fifth", settings())));
    REQUIRE (file.replaceWithText ("one hall"));
    REQUIRE (copies.deleteRecursively());
    REQUIRE (copies.replaceWithText ("a file in its place"));
    const auto sixth = presets::saveNew (folder.dir, "Sixth", own);
    CHECK (presets::lacksCopy (sixth));
    CHECK (played (sixth) == file.getFullPathName());
}

TEST_CASE ("A preset of a split impulse response keeps a copy of every file of it", "[presets][split]")
{
    Folder folder;
    const auto elsewhere = folder.parent.getChildFile ("elsewhere");
    REQUIRE (elsewhere.createDirectory());
    const auto left = elsewhere.getChildFile ("My_hall_L_48k.wav"), right = elsewhere.getChildFile ("My_hall_R_48k.wav");
    REQUIRE (left.replaceWithText ("left"));
    REQUIRE (right.replaceWithText ("right"));
    const auto copies = folder.dir.getChildFile (presets::copies);
    const auto count = [&copies] { return copies.getNumberOfChildFiles (juce::File::findFiles); };
    const auto reread = [] (const juce::File& preset) { juce::String problem; return presets::read (preset, problem); };
    const auto played = [&reread] (const juce::File& preset) { return reread (preset).getProperty (SceneIDs::irPath).toString(); };
    auto own = settings ("user");
    own.setProperty (SceneIDs::irPath, elsewhere.getChildFile ("My_hall_{L,R}_48k.wav").getFullPathName(), nullptr);

    const auto first = presets::saveNew (folder.dir, "First", own);
    REQUIRE (first.existsAsFile());
    CHECK (copies.getChildFile ("My_hall_48k L.wav").loadFileAsString() == "left");
    CHECK (copies.getChildFile ("My_hall_48k R.wav").loadFileAsString() == "right");
    CHECK (reread (first).getProperty (SceneIDs::irCopy).toString() == "My_hall_48k {L,R}.wav");
    CHECK (static_cast<int> (reread (first).getProperty (SceneIDs::irBytes)) == 9);
    CHECK (played (first) == own.getProperty (SceneIDs::irPath).toString());
    CHECK_FALSE (presets::lacksCopy (first));

    // The same again needs no more; one file that is another now, and both are kept beside them.
    REQUIRE (presets::write (first, own));
    CHECK (count() == 2);
    REQUIRE (right.replaceWithText ("another right"));
    const auto second = presets::saveNew (folder.dir, "Second", own);
    CHECK (count() == 4);
    CHECK (copies.getChildFile ("My_hall_48k 2 L.wav").loadFileAsString() == "left");
    CHECK (copies.getChildFile ("My_hall_48k 2 R.wav").loadFileAsString() == "another right");
    CHECK (played (second) == own.getProperty (SceneIDs::irPath).toString());
    CHECK (juce::File (played (first)) == copies.getChildFile ("My_hall_48k {L,R}.wav"));

    // On another computer, or once one of the originals has gone.
    const auto moved = folder.parent.getChildFile ("Moved");
    REQUIRE (folder.dir.copyDirectoryTo (moved));
    REQUIRE (left.deleteFile());
    CHECK (juce::File (played (second)) == copies.getChildFile ("My_hall_48k 2 {L,R}.wav"));
    CHECK (juce::File (played (moved.getChildFile (second.getFileName()))) == moved.getChildFile (presets::copies).getChildFile ("My_hall_48k 2 {L,R}.wav"));

    // Saved again while it plays the copies, they are its own.
    auto fromCopies = settings ("user");
    fromCopies.setProperty (SceneIDs::irPath, copies.getChildFile ("My_hall_48k 2 {L,R}.wav").getFullPathName(), nullptr);
    CHECK_FALSE (presets::lacksCopy (presets::saveNew (folder.dir, "Third", fromCopies)));
    CHECK (count() == 4);

    // Half of a copy is none.
    REQUIRE (copies.getChildFile ("My_hall_48k 2 L.wav").deleteFile());
    CHECK (presets::lacksCopy (second));

   #if JUCE_LINUX
    // Nor is half of one left where the disk is full.
    REQUIRE (left.replaceWithText ("a new left"));
    REQUIRE (right.replaceWithText (juce::String::repeatedString ("a new right", 1000)));

    {
        const testing::FullDisk full (5000);
        const auto kept = presets::saveNew (folder.dir, "Fourth", own);
        CHECK (kept.existsAsFile());
        CHECK (presets::lacksCopy (kept));
    }

    CHECK (count() == 3);
   #endif
}

TEST_CASE ("A preset finds its copy again whatever the impulse response is called", "[presets]")
{
    Folder folder;
    REQUIRE (folder.parent.createDirectory());

    for (const auto* name : { "Hall, big #2 @ 48k; v1^2.wav", "K\xc3\xb6ln.wav", "  Hall .wav", "Hall {near}, {1}.wav", "Hall, {L,R} #1.wav" })
    {
        INFO (name);
        const auto file = folder.parent.getChildFile (juce::String::fromUTF8 (name));
        const auto files = splitFiles::filesAt (file);

        for (const auto& part : files)
            REQUIRE (part.replaceWithText ("one hall"));

        auto own = settings ("user");
        own.setProperty (SceneIDs::irPath, file.getFullPathName(), nullptr);
        const auto preset = presets::saveNew (folder.dir, "Preset", own);

        for (const auto& part : files)
            REQUIRE (part.deleteFile());

        CHECK_FALSE (presets::lacksCopy (preset));
        juce::String problem;
        const juce::File played (presets::read (preset, problem).getProperty (SceneIDs::irPath).toString());
        CHECK (played.getParentDirectory() == folder.dir.getChildFile (presets::copies));
        CHECK (splitFiles::bytesOf (played) == static_cast<juce::int64> (8 * files.size()));
    }
}

TEST_CASE ("A preset from someone else doesn't play one's own impulse response of the same name", "[presets]")
{
    Folder theirs, own;
    const auto save = [] (const Folder& folder, const juce::String& hall)
    {
        const auto file = folder.parent.getChildFile ("Hall.wav");
        REQUIRE (folder.parent.createDirectory());
        REQUIRE (file.replaceWithText (hall));
        auto playing = settings ("user");
        playing.setProperty (SceneIDs::irPath, file.getFullPathName(), nullptr);
        return presets::saveNew (folder.dir, "Song", playing);
    };

    const auto mine = save (own, "my hall");
    const auto sent = save (theirs, "their hall, a longer one").loadFileAsString();
    REQUIRE (theirs.parent.deleteRecursively()); // on another computer

    // Both name a copy called Hall.wav, and only one is here.
    juce::String problem;
    const auto added = presets::add (own.dir, "Song", sent, problem);
    REQUIRE (added.getFileNameWithoutExtension() == "Song 2");
    const auto read = presets::read (added, problem);
    REQUIRE (read.getProperty (SceneIDs::irCopy).toString() == "Hall.wav");
    CHECK (static_cast<int> (read.getProperty (SceneIDs::irBytes)) == 24);
    CHECK (read.getProperty (SceneIDs::irPath).toString() == theirs.parent.getChildFile ("Hall.wav").getFullPathName());
    CHECK (DrenchedProcessor::missingFileOf (read) == "Hall.wav");
    CHECK (presets::lacksCopy (added));
    CHECK (DrenchedProcessor::missingFileOf (presets::read (mine, problem)).isEmpty());

    // Theirs arrives, and is kept beside one's own when the preset is saved with it.
    const auto arrived = own.parent.getChildFile ("Hall (1).wav");
    REQUIRE (arrived.replaceWithText ("their hall, a longer one"));
    auto playing = read.createCopy();
    playing.setProperty (SceneIDs::irPath, arrived.getFullPathName(), nullptr);
    CHECK (DrenchedProcessor::missingFileOf (playing).isEmpty());
    REQUIRE (presets::write (added, playing));
    REQUIRE (arrived.deleteFile());
    CHECK (juce::File (presets::read (added, problem).getProperty (SceneIDs::irPath).toString()).loadFileAsString() == "their hall, a longer one");
    CHECK (own.dir.getChildFile (presets::copies).getChildFile ("Hall.wav").loadFileAsString() == "my hall");
}

TEST_CASE ("A preset from elsewhere is added as it is, once, and never over another", "[presets]")
{
    Folder folder;
    const auto text = [] (const juce::String& space) { return "<DrenchedPreset format=\"1\"><scene spaceId=\"" + space + "\" later=\"kept\"/></DrenchedPreset>"; };
    juce::String problem;

    const auto first = presets::add (folder.dir, "Theirs", text ("modelled-hall"), problem);
    REQUIRE (first.existsAsFile());
    CHECK (first.loadFileAsString() == text ("modelled-hall")); // what this version doesn't know is kept
    CHECK (presets::add (folder.dir, "Theirs", text ("modelled-hall"), problem) == first);
    for (int again = 0; again < 2; ++again)
        CHECK (presets::add (folder.dir, "Theirs", text ("modelled-plate"), problem).getFileNameWithoutExtension() == "Theirs 2");

    CHECK (first.loadFileAsString() == text ("modelled-hall"));
    CHECK (presets::add (folder.dir, "../../Out", text ("modelled-hall"), problem).getParentDirectory() == folder.dir);
    CHECK (presets::all (folder.dir).size() == 3);

    for (const auto& bad : { juce::String(), juce::String ("not a preset"), juce::String ("<other/>"), juce::String ("<!DOCTYPE x>") + text ("modelled-hall"),
                             juce::String ("<DrenchedPreset minReader=\"99\"><scene spaceId=\"modelled-hall\"/></DrenchedPreset>"),
                             text ("modelled-hall") + juce::String::repeatedString (" ", static_cast<int> (presets::largestFile)) })
    {
        problem = {};
        CHECK (presets::add (folder.dir, "Bad", bad, problem) == juce::File());
        CHECK (problem.isNotEmpty());
    }

    CHECK (presets::all (folder.dir).size() == 3);
}

TEST_CASE ("A preset can't name a copy outside its folder", "[presets]")
{
    Folder folder;
    REQUIRE (folder.dir.getChildFile (presets::copies).createDirectory());

    for (const auto* name : { "secret.wav", "secret L.wav", "secret R.wav" })
        REQUIRE (folder.parent.getChildFile (name).replaceWithText ("secret"));

    for (const auto* name : { "beside.wav", "beside L.wav", "beside R.wav" })
        REQUIRE (folder.dir.getChildFile (name).replaceWithText ("beside"));

    for (const auto& name : { juce::String ("../beside.wav"), juce::String ("..\\beside.wav"), juce::String ("../../secret.wav"), juce::String (".."), juce::String ("."),
                              folder.parent.getChildFile ("secret.wav").getFullPathName(), juce::String ("//host/share/x.wav"), juce::String ("gone.wav"),
                              juce::String ("../beside {L,R}.wav"), juce::String ("..\\beside {L,R}.wav"), juce::String ("../../secret {L,R}.wav"),
                              folder.parent.getChildFile ("secret {L,R}.wav").getFullPathName(), juce::String ("~{L,R}.wav"), juce::String (".{L,R}.wav"),
                              juce::String ("gone {L,R}.wav"), "../beside.wav" + juce::String::repeatedString (" ", 5000) })
    {
        INFO (name);
        const auto file = put (folder, "Theirs", "<DrenchedPreset format=\"1\"><scene spaceId=\"user\" irPath=\"/nowhere/x.wav\" irCopy=\"" + name + "\"/></DrenchedPreset>");
        juce::String problem;
        CHECK (presets::read (file, problem).getProperty (SceneIDs::irPath).toString() == "/nowhere/x.wav");
        CHECK (presets::lacksCopy (file));
    }
}

TEST_CASE ("A starting preset is kept by its list and name, and gives nothing if it has gone", "[presets][start]")
{
    Folder folder;
    REQUIRE (presets::saveNew (folder.dir, "A: B", settings ("modelled-plate")).existsAsFile());
    const auto own = presets::all (folder.dir)[0].getFileNameWithoutExtension();
    const auto shipped = juce::String (readyMade::all().front().name);

    for (const auto& preset : { StartingPreset { own, false }, StartingPreset { shipped, true }, StartingPreset { "ready:x", false }, StartingPreset {} })
        CHECK (StartingPreset::fromString (preset.toString()) == preset);

    for (const auto* damaged : { "", "own", "Own:x", ":x", "own:" })
        CHECK_FALSE (StartingPreset::fromString (damaged).settings (folder.dir).isValid());

    CHECK (StartingPreset { own, false }.settings (folder.dir).getProperty (SceneIDs::spaceId).toString() == "modelled-plate");
    CHECK (StartingPreset { shipped, true }.settings (folder.dir).isValid());
    CHECK_FALSE (StartingPreset { shipped, false }.settings (folder.dir).isValid());
    CHECK_FALSE (StartingPreset { own, true }.settings (folder.dir).isValid());
    CHECK_FALSE (StartingPreset { "../A", false }.settings (folder.dir).isValid());

    put (folder, "Broken", "<DrenchedPreset");
    CHECK_FALSE (StartingPreset { "Broken", false }.settings (folder.dir).isValid());
}

TEST_CASE ("An instance made with a starting preset holds it, with nothing to undo", "[presets][start]")
{
    testing::Plugin plugin, plain;
    set (*plugin, ParamIDs::mix, 33.0f);
    auto wanted = plugin->currentSettings();
    wanted.setProperty (SceneIDs::spaceId, "modelled-plate", nullptr);

    testing::Plugin made;
    made->startWith (wanted);
    CHECK (std::abs (valueOf (*made, ParamIDs::mix) - 33.0f) < 0.01f);
    CHECK (made->chosenSpaceId() == "modelled-plate");
    CHECK_FALSE (made->history().canUndo());

    // What a host saves at once is what it opened with.
    juce::MemoryBlock saved;
    made->getStateInformation (saved);
    testing::Plugin loaded;
    loaded->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    CHECK (loaded->chosenSpaceId() == "modelled-plate");
    CHECK (std::abs (valueOf (*loaded, ParamIDs::mix) - 33.0f) < 0.01f);

    // No preset: as Drenched comes.
    testing::Plugin none;
    none->startWith ({});
    CHECK (none->chosenSpaceId() == plain->chosenSpaceId());
    CHECK (std::abs (valueOf (*none, ParamIDs::mix) - valueOf (*plain, ParamIDs::mix)) < 1.0e-6f);
}

TEST_CASE ("Loading a preset leaves the session's scenes and the Scene parameter alone", "[presets][scenes]")
{
    testing::Plugin plugin;
    set (*plugin, ParamIDs::mix, 20.0f);
    REQUIRE (plugin->storeScene (0, "Shot") == 1);
    plugin->recallScene (1);

    auto preset = settings();
    preset.setProperty (ParamIDs::mix, 77.0, nullptr);
    plugin->playPreset (preset);

    CHECK (std::abs (valueOf (*plugin, ParamIDs::mix) - 77.0f) < 0.01f);
    CHECK (std::abs (valueOf (*plugin, ParamIDs::scene) - 1.0f) < 0.01f);
    CHECK (plugin->sceneList().size() == 1);

    plugin->recallScene (1);
    CHECK (std::abs (valueOf (*plugin, ParamIDs::mix) - 20.0f) < 0.01f);
}

TEST_CASE ("A setting a preset doesn't have, or that isn't a number, plays its default, and one out of range the nearest in it", "[presets]")
{
    testing::Plugin plugin;
    set (*plugin, ParamIDs::ducking, 60.0f);
    set (*plugin, ParamIDs::width, 10.0f);

    auto preset = settings();
    preset.setProperty (ParamIDs::mix, 1.0e30, nullptr);
    preset.setProperty (ParamIDs::output, -1.0e30, nullptr);
    preset.setProperty (ParamIDs::width, std::numeric_limits<double>::quiet_NaN(), nullptr);
    plugin->playPreset (preset);

    CHECK (std::abs (valueOf (*plugin, ParamIDs::mix) - 100.0f) < 0.01f);
    CHECK (std::abs (valueOf (*plugin, ParamIDs::output) + 24.0f) < 0.01f);
    CHECK (std::abs (valueOf (*plugin, ParamIDs::width) - 100.0f) < 0.01f); // its default
    CHECK (std::abs (valueOf (*plugin, ParamIDs::ducking)) < 0.01f);        // likewise
}

TEST_CASE ("Saving a preset never writes over another", "[presets]")
{
    Folder folder;

    CHECK (presets::saveNew (folder.dir, "Hall", settings()).getFileNameWithoutExtension() == "Hall");
    CHECK (presets::saveNew (folder.dir, "Hall", settings()).getFileNameWithoutExtension() == "Hall 2");
    CHECK (presets::saveNew (folder.dir, "hall", settings()).getFileNameWithoutExtension() == "hall 3");

    const auto longest = juce::String::repeatedString ("x", presets::longestName);
    CHECK (presets::saveNew (folder.dir, longest, settings()).getFileNameWithoutExtension() == longest);
    CHECK (presets::saveNew (folder.dir, longest, settings()).getFileNameWithoutExtension() == longest.dropLastCharacters (2) + " 2");
    CHECK (names (folder.dir).size() == 5);

    // A name's bytes count too: a system takes 255 of them, and each of these characters is four.
    const auto wide = juce::String::repeatedString (juce::String::fromUTF8 ("\xf0\x9f\x8f\x9b"), presets::longestName);
    CHECK (presets::saveNew (folder.dir, wide, settings()).existsAsFile());
    CHECK (presets::saveNew (folder.dir, wide, settings()).getFileNameWithoutExtension().endsWith (" 2"));
    CHECK (names (folder.dir).size() == 7);
}

#if JUCE_LINUX
TEST_CASE ("On a full disk a preset isn't saved, and the one it was to replace stays as it was", "[presets]")
{
    Folder folder;
    const auto preset = presets::saveNew (folder.dir, "Kept", settings ("modelled-plate"));
    const auto held = preset.loadFileAsString();
    REQUIRE (held.isNotEmpty());
    juce::String problem;

    {
        const testing::FullDisk full (100);
        CHECK_FALSE (presets::write (preset, settings ("modelled-hall")));
        CHECK (presets::saveNew (folder.dir, "New", settings ("modelled-hall")) == juce::File());
        CHECK (presets::add (folder.dir, "Added", held, problem) == juce::File());
    }

    CHECK (problem.startsWith ("The preset couldn't be added. Check there is room on the disk"));
    CHECK (preset.loadFileAsString() == held);
    CHECK (folder.dir.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1);
}
#endif

TEST_CASE ("A preset's name can't leave its folder or be one the system refuses", "[presets]")
{
    Folder folder;

    for (const auto* name : { "../../escape", "/etc/passwd", "~root", "C:\\Windows\\x", ".hidden", "CON", "lpt1.x", "", "   ", "...", "a\nb", "end. ",
                              "\xf0\x9f\x8f\x9b\xf0\x9f\x8f\x9b caf\xc3\xa9" })
    {
        const auto wanted = juce::String::fromUTF8 (name);
        INFO (wanted);
        const auto file = presets::saveNew (folder.dir, wanted, settings());
        REQUIRE (file.existsAsFile());
        CHECK (file.getParentDirectory() == folder.dir);
        CHECK_FALSE (file.isHidden());
        CHECK (presets::find (folder.dir, file.getFileNameWithoutExtension()) == file);
    }

    CHECK (presets::usableName ("Hall 1/2") == "Hall 1-2");
    CHECK (presets::usableName ("CON") == "CON preset");
    CHECK (presets::usableName ("lpt1.x") == "lpt1 preset.x"); // checked here as only Windows refuses the file
    CHECK (presets::usableName ("Concert") == "Concert");
    CHECK (presets::usableName (juce::String::repeatedString (juce::String::fromUTF8 ("\xf0\x9f\x8f\x9b"), 64)).getNumBytesAsUTF8() <= 200);

    // A name from the page is looked for among the folder's presets, not made into a path.
    REQUIRE (folder.parent.getChildFile (juce::String ("outside") + presets::extension).replaceWithText ("x"));
    CHECK (presets::find (folder.dir, "../outside") == juce::File());
}

TEST_CASE ("Renaming a preset keeps what it holds and never replaces another", "[presets]")
{
    Folder folder;
    juce::String problem;
    presets::saveNew (folder.dir, "One", settings ("modelled-plate"));
    presets::saveNew (folder.dir, "Two", settings());

    CHECK (presets::rename (folder.dir, "One", "two", problem) == juce::File());
    CHECK (problem.contains ("already"));
    CHECK (names (folder.dir) == juce::StringArray { "One", "Two" });

    CHECK (presets::rename (folder.dir, "One", "ONE", problem).getFileNameWithoutExtension() == "ONE"); // only its capitals
    CHECK (presets::rename (folder.dir, "ONE", "Three", problem).existsAsFile());
    CHECK (problem.isEmpty());
    CHECK (names (folder.dir) == juce::StringArray { "Three", "Two" });
    CHECK (presets::read (presets::find (folder.dir, "Three"), problem)[SceneIDs::spaceId].toString() == "modelled-plate");

    CHECK (presets::rename (folder.dir, "Gone", "Four", problem) == juce::File());
    CHECK (problem.isNotEmpty());
}

TEST_CASE ("A damaged, newer or hostile preset file is refused", "[presets]")
{
    Folder folder;
    juce::String problem;
    const juce::String good ("<DrenchedPreset format=\"1\" minReader=\"1\"><scene spaceId=\"modelled-hall\" mix=\"50\"/></DrenchedPreset>");

    CHECK (presets::read (put (folder, "good", good), problem).isValid());

    const std::pair<const char*, juce::String> refused[] {
        { "empty", {} },
        { "cut short", good.dropLastCharacters (30) },
        { "not a preset", "<html><scene spaceId=\"modelled-hall\"/></html>" },
        { "no settings", "<DrenchedPreset format=\"1\"/>" },
        { "no space", "<DrenchedPreset><scene mix=\"50\"/></DrenchedPreset>" },
        { "entities", "<!DOCTYPE x [<!ENTITY a \"aaaa\">]>" + good },
        { "nested", "<DrenchedPreset>" + juce::String::repeatedString ("<scene>", 100000) },
        { "too large", good + juce::String::repeatedString (" ", static_cast<int> (presets::largestFile)) },
        { "endless path", good.replace ("mix=\"50\"", "irPath=\"" + juce::String::repeatedString ("/a", 20000) + "\"") },
    };

    for (const auto& [name, text] : refused)
    {
        INFO (name);
        CHECK_FALSE (presets::read (put (folder, name, text), problem).isValid());
        CHECK (problem.isNotEmpty());
    }

    CHECK_FALSE (presets::read (put (folder, "newer", good.replace ("minReader=\"1\"", "minReader=\"2\"")), problem).isValid());
    CHECK (problem.contains ("newer"));

    // A later format an old version can still play says so with minReader.
    CHECK (presets::read (put (folder, "later", good.replace ("format=\"1\"", "format=\"2\"")), problem).isValid());
}

TEST_CASE ("Controls locked in the interface hold through a preset", "[presets]")
{
    testing::Plugin plugin;
    set (*plugin, ParamIDs::mix, 100.0f);
    set (*plugin, ParamIDs::size, 80.0f);
    set (*plugin, ParamIDs::decay[3], 1.0f);
    set (*plugin, ParamIDs::decay[4], 1.0f);
    plugin->getUiState().setProperty (UiIDs::locks, "mix,decay", nullptr);

    auto preset = settings();
    preset.setProperty (ParamIDs::mix, 20.0, nullptr);
    preset.setProperty (ParamIDs::size, 120.0, nullptr);

    preset.setProperty (ParamIDs::decay[1], 8.0, nullptr);
    preset.setProperty (ParamIDs::decay[3], 4.0, nullptr);
    preset.setProperty (ParamIDs::decay[4], 4.0, nullptr);

    CHECK (plugin->playPreset (preset) == juce::StringArray { "Mix", "Decay" });
    CHECK (std::abs (valueOf (*plugin, ParamIDs::mix) - 100.0f) < 0.01f);
    CHECK (std::abs (valueOf (*plugin, ParamIDs::size) - 120.0f) < 0.01f);
    CHECK (std::abs (valueOf (*plugin, ParamIDs::decay[4]) - 1.0f) < 0.02f);
    CHECK (std::abs (valueOf (*plugin, ParamIDs::decay[1]) - 2.0f) < 0.02f); // the preset's curve, at the length held

    CHECK (plugin->playPreset (preset, false).isEmpty());
    CHECK (std::abs (valueOf (*plugin, ParamIDs::mix) - 20.0f) < 0.01f);
}

TEST_CASE ("Every ready-made preset names a space that comes with Drenched and settings it has, in range", "[presets]")
{
    testing::Plugin plugin;
    juce::StringArray seen, groups;

    for (const auto& preset : readyMade::all())
    {
        INFO (preset.name);
        CHECK_FALSE (seen.contains (preset.name));
        seen.add (preset.name);
        CHECK (readyMade::find (preset.name) == &preset);

        if (groups.isEmpty() || groups[groups.size() - 1] != preset.group)
        {
            CHECK_FALSE (groups.contains (preset.group)); // the groups are together
            groups.add (preset.group);
        }

        const juce::String space (preset.spaceId);
        const auto named = [&space] (const auto& each) { return space == each.id; };
        CHECK ((library::find (space) != nullptr || std::any_of (bundledSpaces.begin(), bundledSpaces.end(), named)
                || std::any_of (algorithmSpaces.begin(), algorithmSpaces.end(), named)));

        for (const auto& [id, value] : preset.values)
        {
            INFO (id);
            const auto* parameter = plugin->getState().getParameter (id);
            REQUIRE (parameter != nullptr);
            CHECK (SceneIDs::isStored (id));
            CHECK (value >= parameter->getNormalisableRange().start);
            CHECK (value <= parameter->getNormalisableRange().end);
        }

        // Loaded, it holds what it says.
        const auto settings = readyMade::settings (preset);
        plugin->playPreset (settings);
        CHECK (plugin->getUiState().getProperty (UiIDs::spaceId).toString() == space);

        for (const auto& [id, value] : preset.values)
            CHECK (std::abs (valueOf (*plugin, id) - value) <= 1.0e-3f * std::max (1.0f, std::abs (value)));
    }

    CHECK (seen.size() >= 30);
}

TEST_CASE ("Every ready-made preset plays: heard, finite and at a sensible level", "[presets]")
{
    for (const auto& preset : readyMade::all())
    {
        INFO (preset.name);
        testing::Plugin plugin;
        auto settings = readyMade::settings (preset);
        settings.setProperty (ParamIDs::mix, 100.0, nullptr); // the reverb alone
        settings.setProperty (SceneIDs::number, 1, nullptr);

        // As a scene, so its recording loads here and now rather than in the background.
        plugin->getState().state.getOrCreateChildWithName (SceneIDs::tree, nullptr).appendChild (settings, nullptr);
        plugin->recallScene (1, true);
        plugin->setNonRealtime (true);
        plugin->setPlayConfigDetails (2, 2, 48000.0, 512);
        plugin->prepareToPlay (48000.0, 512);

        juce::Random random (3);
        juce::MidiBuffer midi;
        double energy = 0.0, dry = 0.0;
        float peak = 0.0f;
        bool finite = true;

        for (int block = 0; block < 280; ++block) // 3 s: noise for 1 s, then what it leaves
        {
            juce::AudioBuffer<float> audio (std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), 512);
            audio.clear();

            for (int channel = 0; channel < 2 && block < 94; ++channel)
                for (int n = 0; n < 512; ++n)
                {
                    audio.setSample (channel, n, (random.nextFloat() - 0.5f) * 0.5f);
                    dry += juce::square (static_cast<double> (audio.getSample (channel, n)));
                }

            plugin->processBlock (audio, midi);

            for (int channel = 0; channel < 2; ++channel)
                for (int n = 0; n < 512; ++n)
                {
                    const auto sample = audio.getSample (channel, n);
                    finite = finite && std::isfinite (sample);
                    peak = std::max (peak, std::abs (sample));
                    energy += juce::square (static_cast<double> (sample));
                }
        }

        const auto level = 10.0 * std::log10 (std::max (energy / dry, 1.0e-12));
        UNSCOPED_INFO ("reverb " << level << " dB next to the dry sound, peak " << peak);
        CHECK (finite);
        CHECK (level > -30.0);
        CHECK (level < 12.0);
        CHECK (peak < 2.0f);
        if (std::getenv ("DRENCHED_PRINT_LEVELS") != nullptr)
            std::printf ("%-32s %6.1f dB  peak %.2f\n", preset.name, level, static_cast<double> (peak));
    }
}
