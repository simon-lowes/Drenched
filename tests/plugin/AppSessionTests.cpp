#include "PluginTestHelpers.h"
#include "PretendedPlugin.h"

#include <AppSession.h>

#include <catch2/catch_test_macros.hpp>

using drenched::AppSession;

/*  The standalone app's sessions (AppSession.h): starting anew, saving, opening and going back. */

namespace
{
    struct App
    {
        App()  { folder.createDirectory(); }
        ~App() { folder.deleteRecursively(); }

        juce::String title() const { return session.state()["said"]["title"].toString(); }
        bool failed() const        { return session.state()["said"]["failed"]; }
        int timesSaid() const      { return session.state()["said"]["n"]; }
        bool canGoBack() const     { return session.state()["back"]; }

        juce::File fileWith (const juce::String& name, const juce::MemoryBlock& data) const
        {
            const auto file = folder.getChildFile (name);
            REQUIRE (file.replaceWithData (data.getData(), data.getSize()));
            return file;
        }

        static juce::MemoryBlock savedBy (testing::PretendedPlugin other)
        {
            juce::MemoryBlock saved;
            other.getStateInformation (saved);
            return saved;
        }

        const juce::File folder = testing::ownTempFile ("drenched-sessions");
        testing::PretendedPlugin plugin { 7 };
        juce::PropertySet settings;
        int changes = 0;
        AppSession session { plugin, settings, [] { return std::make_unique<testing::PretendedPlugin> (1); }, [this] { ++changes; } };
    };
}

TEST_CASE ("A new session starts as the app comes, and the one before it can come back", "[appsession]")
{
    App app;
    CHECK_FALSE (app.canGoBack());
    CHECK (app.session.state()["said"].isVoid());

    app.session.goBack(); // to nothing
    CHECK (app.plugin.setting == 7);
    CHECK (app.changes == 0);

    app.session.startAnew();
    CHECK (app.plugin.setting == 1);
    CHECK (app.canGoBack());
    CHECK (app.title() == "A new session.");
    CHECK (app.changes == 1);

    app.plugin.setting = 2; // the person turns a knob
    app.session.goBack();
    CHECK (app.plugin.setting == 7);
    CHECK (app.canGoBack());

    app.session.goBack();
    CHECK (app.plugin.setting == 2);
    CHECK (app.timesSaid() == 3);
}

TEST_CASE ("A session is saved as a file and opened again", "[appsession]")
{
    App app;
    app.session.save (app.folder.getChildFile ("Choir")); // as typed, without its ending
    const auto file = app.folder.getChildFile ("Choir.drenchedsession");
    CHECK (file.existsAsFile());
    CHECK (app.title() == "Saved.");
    CHECK_FALSE (app.failed());
    CHECK (app.settings.getValue ("lastStateFile") == file.getFullPathName());

    app.plugin.setting = 9;
    app.session.open (file);
    CHECK (app.plugin.setting == 7);
    CHECK (app.title() == "Choir is open.");
    app.session.goBack();
    CHECK (app.plugin.setting == 9);

    // The system asked nobody about that one, whose name it wasn't given.
    app.session.save (app.folder.getChildFile ("Choir"));
    CHECK (app.folder.getChildFile ("Choir(2).drenchedsession").existsAsFile());
    app.session.open (file);
    CHECK (app.plugin.setting == 7);

    // This one it did ask about.
    app.plugin.setting = 11;
    app.session.save (file);
    app.plugin.setting = 0;
    app.session.open (file);
    CHECK (app.plugin.setting == 11);
    CHECK (app.folder.getNumberOfChildFiles (juce::File::findFiles) == 2);
}

TEST_CASE ("A session that JUCE's own app saved opens, whatever its name", "[appsession]")
{
    App app;
    app.session.open (app.fileWith ("my reverb", App::savedBy (testing::PretendedPlugin { 5 })));
    CHECK (app.plugin.setting == 5);
    CHECK_FALSE (app.failed());
}

TEST_CASE ("What isn't a session changes nothing and says so", "[appsession]")
{
    App app;
    const juce::String text ("Dear diary");
    const auto of = [] (const juce::String& words) { return juce::MemoryBlock (words.toRawUTF8(), words.getNumBytesAsUTF8()); };

    SECTION ("a file of something else")           { app.session.open (app.fileWith ("diary.txt", of (text))); }
    SECTION ("an empty one")                       { app.session.open (app.fileWith ("empty.drenchedsession", {})); }
    SECTION ("another plugin's")                   { app.session.open (app.fileWith ("other.drenchedsession", App::savedBy (testing::PretendedPlugin { 5, "OTHER" }))); }
    SECTION ("one that has gone")                  { app.session.open (app.folder.getChildFile ("gone.drenchedsession")); }
    SECTION ("a folder")                           { app.session.open (app.folder); }

    SECTION ("a preset, which has a window of its own")
    {
        app.session.open (app.fileWith ("Bright.drenchedpreset", of ("<PRESET/>")));
        CHECK (app.title() == "That is a preset.");
    }

    SECTION ("one far too large")
    {
        const auto file = app.fileWith ("huge.drenchedsession", App::savedBy (testing::PretendedPlugin { 5 }));
        juce::FileOutputStream out (file);
        REQUIRE ((out.setPosition (65 * 1024 * 1024) && out.writeByte (0)));
        out.flush();
        app.session.open (file);
    }

    CHECK (app.plugin.setting == 7);
    CHECK (app.failed());
    CHECK_FALSE (app.canGoBack());
    CHECK (app.settings.getValue ("lastStateFile").isEmpty());
}

TEST_CASE ("Sessions are looked for where the last one was, and always in a folder that is there", "[appsession]")
{
    App app;
    CHECK (app.session.startingFolder().isDirectory());

    const auto folder = app.folder.getChildFile ("Mixes");
    REQUIRE (folder.createDirectory().wasOk());
    app.session.save (folder.getChildFile ("Choir"));
    CHECK (app.session.startingFolder() == folder);

    REQUIRE (folder.deleteRecursively()); // or its disk has been taken out
    CHECK (app.session.startingFolder() != folder);
    CHECK (app.session.startingFolder().isDirectory());
}

TEST_CASE ("A session that can't be saved says so, and the one saved before it stays whole", "[appsession]")
{
    App app;

    SECTION ("where there is no folder")
    {
        app.session.save (app.fileWith ("a file", {}).getChildFile ("in it.drenchedsession"));
        CHECK (app.failed());
        CHECK (app.settings.getValue ("lastStateFile").isEmpty());
    }

   #if JUCE_LINUX
    SECTION ("on a full disk")
    {
        const auto file = app.folder.getChildFile ("Choir.drenchedsession");
        app.session.save (file);
        REQUIRE_FALSE (app.failed());
        app.plugin.setting = 9;

        {
            const testing::FullDisk full (10);
            app.session.save (file);
        }

        CHECK (app.failed());
        CHECK (app.folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 1);
        app.session.open (file);
        CHECK (app.plugin.setting == 7);
    }
   #endif
}
