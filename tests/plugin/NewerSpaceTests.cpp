// Recorded spaces published after a build of the plugin: listed from the newest
// spaces.json, downloaded and checked on request, then played as the bundled ones are,
// offline too, and fetched by themselves for a session that names one.

#include "MessageLoop.h"
#include "PluginTestHelpers.h"

#include <Library.h>
#include <NewerSpaces.h>

#include <juce_cryptography/juce_cryptography.h>
#include <catch2/catch_test_macros.hpp>

using namespace drenched;

namespace
{
    juce::MemoryBlock bytesOf (const char* data, int size)
    {
        return juce::MemoryBlock (data, static_cast<size_t> (size));
    }

    juce::String shaOf (const juce::MemoryBlock& data)
    {
        return juce::SHA256 (data).toHexString().toLowerCase();
    }

    /** A listing entry for `id`, its files as given, with the fields a space needs. */
    juce::var entry (const juce::String& id, const juce::MemoryBlock& file, const juce::MemoryBlock* spatial = nullptr)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", id);
        o->setProperty ("name", "Newer " + id);
        o->setProperty ("place", "A room recorded after the build");
        o->setProperty ("kind", "hall");
        o->setProperty ("credit", "Test recordings");
        o->setProperty ("licence", "CC BY 4.0");
        o->setProperty ("licenceUrl", "https://creativecommons.org/licenses/by/4.0/");
        juce::Array<juce::var> bands;

        for (auto b : { 2.1, 2.0, 1.9, 1.8, 1.7, 1.5, 1.2, 0.9 })
            bands.add (b);

        o->setProperty ("bands", bands);
        o->setProperty ("W", 20.0);
        o->setProperty ("D", 30.0);
        o->setProperty ("H", 12.0);
        o->setProperty ("file", id + ".flac");
        o->setProperty ("bytes", static_cast<juce::int64> (file.getSize()));
        o->setProperty ("sha256", shaOf (file));

        if (spatial != nullptr)
        {
            o->setProperty ("spatialFile", id + ".foa.flac");
            o->setProperty ("spatialBytes", static_cast<juce::int64> (spatial->getSize()));
            o->setProperty ("spatialSha256", shaOf (*spatial));
        }

        return juce::var (o);
    }

    juce::String listing (const juce::Array<juce::var>& entries)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("format", 1);
        o->setProperty ("spaces", entries);
        return juce::JSON::toString (juce::var (o));
    }

    juce::var with (juce::var e, const juce::String& field, const juce::var& value)
    {
        auto copy = juce::JSON::parse (juce::JSON::toString (e));
        copy.getDynamicObject()->setProperty (field, value);
        return copy;
    }

    const LibrarySpace& stereoSpace()
    {
        for (const auto& space : library::spaces())
            if (space.spatialData == nullptr)
                return space;

        return library::spaces().front();
    }

    const LibrarySpace& bFormatSpace()
    {
        for (const auto& space : library::spaces())
            if (space.spatialData != nullptr)
                return space;

        return library::spaces().front();
    }

    struct Folders
    {
        Folders()
        {
            root.deleteRecursively();
            server.createDirectory();
            store.createDirectory();
            newerSpaces::useForTesting (juce::URL (server).toString (false) + "/", store);
        }

        ~Folders()
        {
            newerSpaces::useForTesting ("file:///drenched-tests-no-newer-spaces/", root.getChildFile ("none"));
            root.deleteRecursively();
        }

        // One folder per run: test cases run as processes side by side.
        const juce::File root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                    .getChildFile ("drenched-newer-spaces-" + juce::Uuid().toString());
        const juce::File server = root.getChildFile ("server"), store = root.getChildFile ("store");
    };
}

TEST_CASE ("A listing of newer spaces lists only spaces this build can take", "[newer]")
{
    const auto file = bytesOf (stereoSpace().data, stereoSpace().size);
    const auto good = entry ("newer-listed-a", file);
    const auto before = newerSpaces::version();

    juce::Array<juce::var> entries { good,
                                     entry (library::spaces().front().id, file), // a bundled space's id
                                     entry ("user", file),                       // an own file's
                                     entry ("modelled-hall", file),              // a modelled room's
                                     entry ("Upper-Case", file),
                                     with (entry ("newer-nc", file), "licence", "CC BY-NC 4.0"),
                                     with (entry ("newer-sa", file), "licence", "CC BY-SA 4.0"),
                                     with (entry ("newer-plain-url", file), "licenceUrl", "http://example.com"),
                                     with (entry ("newer-no-credit", file), "credit", ""),
                                     with (entry ("newer-bands", file), "bands", juce::Array<juce::var> { 1.0, 2.0 }),
                                     with (entry ("newer-size", file), "W", -3.0),
                                     with (entry ("newer-path", file), "file", "../newer-path.flac"),
                                     with (entry ("newer-name", file), "file", "other.flac"),
                                     with (entry ("newer-sha", file), "sha256", "abc"),
                                     with (entry ("newer-spatial", file), "spatialFile", "newer-spatial.wav") };
    int added = -1;
    REQUIRE (newerSpaces::readListing (listing (entries), added) == "");
    CHECK (added == 1);

    const auto listed = newerSpaces::find ("newer-listed-a");
    REQUIRE (listed.has_value());
    CHECK (listed->bytes == static_cast<juce::int64> (file.getSize()));
    CHECK (listed->spatialBytes == 0);
    CHECK (listed->info["name"].toString() == "Newer newer-listed-a");
    CHECK_FALSE (listed->info.hasProperty ("sha256")); // the interface gets the entry, not the download fields

    for (const auto& e : entries)
        if (e["id"].toString() != "newer-listed-a")
            CHECK_FALSE (newerSpaces::find (e["id"].toString()).has_value());

    CHECK (newerSpaces::version() > before);

    // Listed again, or with another file under the same id: nothing changes.
    CHECK (newerSpaces::readListing (listing ({ with (good, "sha256", juce::String::repeatedString ("b", 64)) }), added) == "");
    CHECK (added == 0);
    CHECK (newerSpaces::find ("newer-listed-a")->sha256 == shaOf (file));

    // Not a listing at all, or another format: said so.
    CHECK (newerSpaces::readListing ("{", added).isNotEmpty());
    CHECK (newerSpaces::readListing ("{\"format\":2,\"spaces\":[]}", added).isNotEmpty());

    // Not downloaded, so not in the library.
    CHECK (library::find ("newer-listed-a") == nullptr);
}

TEST_CASE ("A listing can name a newer Drenched, and nothing but its version and build", "[newer]")
{
    const auto naming = [] (const juce::String& latest)
    {
        return "{\"format\":1,\"spaces\":[]" + (latest.isEmpty() ? juce::String() : ",\"latest\":" + latest) + "}";
    };
    int added = 0;
    const auto before = newerSpaces::version();

    REQUIRE (newerSpaces::readListing (naming (R"({"version":"0.2.0","build":600})"), added) == "");
    CHECK (newerSpaces::version() > before); // so the interface hears of it
    REQUIRE (newerSpaces::releaseAfter (599).has_value());
    CHECK (newerSpaces::releaseAfter (599)->version == "0.2.0");
    CHECK (newerSpaces::releaseAfter (599)->build == 600);
    CHECK_FALSE (newerSpaces::releaseAfter (600).has_value());
    CHECK_FALSE (newerSpaces::releaseAfter (601).has_value());
    CHECK_FALSE (newerSpaces::releaseAfter (0).has_value()); // a local build has no number to go by

    const auto same = newerSpaces::version();
    REQUIRE (newerSpaces::readListing (naming (R"({"version":"0.2.0","build":600})"), added) == "");
    CHECK (newerSpaces::version() == same);

    // Anything else in its place names none, and the list still counts.
    for (const auto* wrong : { "", "3", "\"0.2.0\"", "[]", "{}", R"({"version":"0.2.0"})", R"({"build":600})", R"({"version":2,"build":600})",
                               R"({"version":"0.2.0","build":"600"})", R"({"version":"0.2.0","build":-1})", R"({"version":"0.2.0","build":0})",
                               R"({"version":"0.2.0","build":600.5})", R"({"version":"","build":600})", R"({"version":"2","build":600})",
                               R"({"version":"0..2","build":600})", R"({"version":"0.2.","build":600})", R"({"version":"0.2 now","build":600})",
                               R"({"version":"<b>0.2</b>","build":600})", R"({"version":"0.2.0000000000000000","build":600})" })
    {
        INFO (wrong);
        REQUIRE (newerSpaces::readListing (naming (R"({"version":"0.2.0","build":600})"), added) == "");
        REQUIRE (newerSpaces::releaseAfter (1).has_value());
        CHECK (newerSpaces::readListing (naming (wrong), added) == "");
        CHECK_FALSE (newerSpaces::releaseAfter (1).has_value());
    }
}

TEST_CASE ("A newer space downloads, is checked, joins the library and plays its files", "[newer][library]")
{
    Folders folders;
    const auto& stereo = bFormatSpace();
    const auto file = bytesOf (stereo.data, stereo.size);
    const auto spatial = bytesOf (stereo.spatialData, stereo.spatialSize);
    REQUIRE (folders.server.getChildFile ("newer-download.flac").replaceWithData (file.getData(), file.getSize()));
    REQUIRE (folders.server.getChildFile ("newer-download.foa.flac").replaceWithData (spatial.getData(), spatial.getSize()));

    // Fetched from beside the spaces, kept, and not due again for a day.
    REQUIRE (folders.server.getChildFile ("spaces.json").replaceWithText (listing ({ entry ("newer-download", file, &spatial) })));
    CHECK (newerSpaces::dueForCheck());
    int added = -1;
    REQUIRE (newerSpaces::check (added) == "");
    CHECK (added == 1);
    CHECK (folders.store.getChildFile ("spaces.json").existsAsFile());
    CHECK_FALSE (newerSpaces::dueForCheck());

    juce::int64 seen = 0, total = 0;
    const auto libraryBefore = library::added();
    REQUIRE (newerSpaces::download ("newer-download", [&] (juce::int64 done, juce::int64 all) { seen = done; total = all; return true; }) == "");
    CHECK (seen == static_cast<juce::int64> (file.getSize() + spatial.getSize()));
    CHECK (total == seen);
    CHECK (library::added() == libraryBefore + 1);
    CHECK (folders.store.getChildFile ("newer-download.flac").getSize() == static_cast<juce::int64> (file.getSize()));
    CHECK (folders.store.getChildFile ("newer-download.foa.flac").getSize() == static_cast<juce::int64> (spatial.getSize()));

    const auto* space = library::find ("newer-download");
    REQUIRE (space != nullptr);
    CHECK (static_cast<bool> (space->info["downloaded"]));
    CHECK (static_cast<bool> (space->info["spatial"]));
    CHECK (space->spatialData != nullptr);
    juce::String error;
    const auto response = library::load (*space, error);
    INFO (error);
    REQUIRE (response != nullptr);
    CHECK (library::loadSpatial (*space, error) != nullptr);

    // The interface's list has it, after the bundled spaces.
    const auto list = library::forInterface();
    CHECK ((*list.getArray())[list.size() - 1]["id"].toString() == "newer-download");

    // A second download of a space that is here does nothing.
    CHECK (newerSpaces::download ("newer-download", {}) == "");
    CHECK (library::added() == libraryBefore + 1);
}

TEST_CASE ("A newer space that isn't the file listed is never kept, and one kept plays offline", "[newer][library]")
{
    Folders folders;
    const auto& source = stereoSpace();
    const auto file = bytesOf (source.data, source.size);
    juce::MemoryBlock damaged (file);
    static_cast<char*> (damaged.getData())[damaged.getSize() / 2] ^= 0x5a;
    int added = 0;
    REQUIRE (newerSpaces::readListing (listing ({ entry ("newer-damaged", file), entry ("newer-kept", file) }), added) == "");

    // On the server as another file of the same size: refused, nothing kept, not in the library.
    REQUIRE (folders.server.getChildFile ("newer-damaged.flac").replaceWithData (damaged.getData(), damaged.getSize()));
    CHECK (newerSpaces::download ("newer-damaged", {}).isNotEmpty());
    CHECK_FALSE (folders.store.getChildFile ("newer-damaged.flac").exists());
    CHECK (library::find ("newer-damaged") == nullptr);

    // Not there at all: said so.
    CHECK (newerSpaces::download ("newer-kept", {}).isNotEmpty());

    // Stopped part way: nothing kept.
    REQUIRE (folders.server.getChildFile ("newer-damaged.flac").replaceWithData (file.getData(), file.getSize()));
    CHECK (newerSpaces::download ("newer-damaged", [] (juce::int64, juce::int64) { return false; }) == "Stopped.");
    CHECK_FALSE (folders.store.getChildFile ("newer-damaged.flac").exists());

   #if JUCE_LINUX
    // No room for it on the disk: said so, and nothing kept.
    {
        const testing::FullDisk full (1000);
        CHECK (newerSpaces::download ("newer-damaged", {}).isNotEmpty());
    }

    CHECK (folders.store.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
   #endif

    // Files already in the folder (downloaded in an earlier session) join the library with
    // no connection; a damaged one is deleted so it can be fetched again.
    REQUIRE (folders.store.getChildFile ("newer-kept.flac").replaceWithData (file.getData(), file.getSize()));
    REQUIRE (folders.store.getChildFile ("newer-damaged.flac").replaceWithData (damaged.getData(), damaged.getSize()));
    CHECK (newerSpaces::restore() == 1);
    CHECK (library::find ("newer-kept") != nullptr);
    CHECK (library::find ("newer-damaged") == nullptr);
    CHECK_FALSE (folders.store.getChildFile ("newer-damaged.flac").exists());
}

TEST_CASE ("A session naming a newer space fetches it, and plays it once it arrives", "[newer][plugin][messageloop][library]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    Folders folders;
    const auto& source = library::spaces().back();
    const auto file = bytesOf (source.data, source.size);
    REQUIRE (folders.server.getChildFile ("newer-session.flac").replaceWithData (file.getData(), file.getSize()));
    int added = 0;
    REQUIRE (newerSpaces::readListing (listing ({ entry ("newer-session", file) }), added) == "");
    REQUIRE (library::find ("newer-session") == nullptr);

    testing::Plugin plugin;
    auto& p = *plugin;
    p.prepareToPlay (48000.0, 512);

    // The interface lists it, not yet downloaded.
    bool offered = false;
    const auto before = p.newerSpacesInfo();

    for (const auto& space : *before["spaces"].getArray())
        offered = offered || space["id"].toString() == "newer-session";

    CHECK (offered);

    // A session saved where the space was downloaded names it.
    p.getUiState().setProperty (UiIDs::spaceId, "newer-session", nullptr);

    REQUIRE (testing::pumpUntil ([&p]
    {
        const auto recording = p.playingRecording();
        return recording != nullptr && juce::String (recording->name) == "Newer newer-session";
    }, static_cast<int> (testing::buildTimeout.count())));

    CHECK (library::find ("newer-session") != nullptr);

    const auto after = p.newerSpacesInfo();

    for (const auto& space : *after["spaces"].getArray())
        CHECK (space["id"].toString() != "newer-session");
}
