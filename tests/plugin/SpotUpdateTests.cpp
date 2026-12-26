// Spots listed since a build of the plugin: read from the newest spots.json beside the
// spots, kept for next time, and never changing what an id already names.

#include <Library.h>
#include <Spots.h>

#include <juce_core/juce_core.h>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace drenched;

namespace
{
    juce::String entry (const juce::String& id, const juce::String& file, const juce::String& sha, juce::int64 bytes = 1000)
    {
        return "{\"id\":\"" + id + "\",\"name\":\"Newer " + id + "\",\"file\":\"" + file + "\",\"bytes\":"
               + juce::String (bytes) + ",\"sha256\":\"" + sha + "\"}";
    }

    juce::String listing (const juce::String& room, const juce::StringArray& entries, int format = 1)
    {
        return "{\"format\":" + juce::String (format) + ",\"base\":\"https://example.invalid/\",\"rooms\":{\"" + room
               + "\":{\"bundled\":\"The bundled spot\",\"spots\":[" + entries.joinIntoString (",") + "]}}}";
    }

    const juce::String sha = juce::String::repeatedString ("a", 64);
}

TEST_CASE ("Spots listed since the build are added, kept and never change an id", "[spots]")
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("drenched-spot-updates-" + juce::Uuid().toString());
    root.deleteRecursively();
    const auto server = root.getChildFile ("server"), store = root.getChildFile ("store");
    REQUIRE (server.createDirectory());
    const auto base = juce::URL (server).toString (false) + "/";

    SECTION ("A listing adds only spots that are new, well formed and in a B-format room")
    {
        const auto before = spots::newer();
        const auto count = spots::of ("york-dixon").size();
        REQUIRE (spots::find ("york-dixon", "newer-a") == nullptr);

        // A listed id keeps what it names, whatever a newer listing says.
        const Spot* listed = spots::all().empty() ? nullptr : spots::all().front();
        juce::StringArray entries { entry ("newer-a", "york-dixon.newer-a.foa.flac", sha),
                                    entry ("bad-path", "../york-dixon.bad.foa.flac", sha),
                                    entry ("bad-type", "york-dixon.bad.wav", sha),
                                    entry ("bad-sha", "york-dixon.bad-sha.foa.flac", "xyz"),
                                    entry ("bad-size", "york-dixon.bad-size.foa.flac", sha, 0),
                                    entry ("too-big", "york-dixon.too-big.foa.flac", sha, juce::int64 (256) * 1024 * 1024 + 1) };
        int added = -1;
        CHECK (spots::readListing (listing ("york-dixon", entries), added) == "");
        CHECK (added == 1);

        if (listed != nullptr)
        {
            const auto keep = listed->sha256;
            CHECK (spots::readListing (listing (listed->room, { entry (listed->id, listed->file, sha) }), added) == "");
            CHECK (added == 0);
            CHECK (spots::find (listed->room, listed->id)->sha256 == keep);
        }

        const auto* newer = spots::find ("york-dixon", "newer-a");
        REQUIRE (newer != nullptr);
        CHECK (newer->name == "Newer newer-a");
        CHECK (newer->bytes == 1000);
        CHECK (spots::of ("york-dixon").size() == count + 1);
        CHECK (spots::bundledName ("york-dixon").isNotEmpty());
        CHECK (spots::newer() == before + 1);

        // Read again: nothing more. Another format or text that isn't a listing: nothing at all.
        CHECK (spots::readListing (listing ("york-dixon", entries), added) == "");
        CHECK (added == 0);
        CHECK (spots::readListing (listing ("york-dixon", { entry ("format-2", "y.foa.flac", sha) }, 2), added).isNotEmpty());
        CHECK (spots::readListing ("not json", added).isNotEmpty());
        CHECK (added == 0);
        CHECK (spots::find ("york-dixon", "format-2") == nullptr);
        CHECK (spots::newer() == before + 1);
    }

    SECTION ("A room the plugin hasn't shows its spots as soon as its space is downloaded, not before")
    {
        const juce::String room = "newer-room-with-spots";
        int added = -1;
        CHECK (spots::readListing (listing (room, { entry ("seat", room + ".seat.foa.flac", sha) }), added) == "");
        CHECK (added == 1);
        CHECK (spots::of (room).empty());
        CHECK (spots::find (room, "seat") == nullptr);
        CHECK (spots::bundledName (room) == "");

        const auto* like = library::find ("york-dixon");
        REQUIRE (like != nullptr);
        auto info = juce::JSON::parse (juce::JSON::toString (like->info));
        info.getDynamicObject()->setProperty ("id", room);
        REQUIRE (library::add (info, { like->data, static_cast<size_t> (like->size) },
                               { like->spatialData, static_cast<size_t> (like->spatialSize) }) != nullptr);
        CHECK (spots::of (room).size() == 1);
        CHECK (spots::find (room, "seat") != nullptr);
        CHECK (spots::bundledName (room) == "The bundled spot");

        // A room captured in stereo alone never has any.
        const auto& spaces = library::spaces();
        const auto stereo = std::find_if (spaces.begin(), spaces.end(), [] (const LibrarySpace& s) { return s.spatialData == nullptr; });
        REQUIRE (stereo != spaces.end());
        CHECK (spots::readListing (listing (stereo->id, { entry ("seat", stereo->id + ".seat.foa.flac", sha) }), added) == "");
        CHECK (spots::of (stereo->id).empty());
    }

    SECTION ("A check fetches the listing from beside the spots and keeps it for a day")
    {
        spots::useForTesting (base, store);
        const auto kept = store.getChildFile ("spots.json");
        CHECK (spots::dueForCheck());

        // Nothing there: said so, nothing kept, and it is still due.
        int added = -1;
        CHECK (spots::check (added).isNotEmpty());
        CHECK (added == 0);
        CHECK_FALSE (kept.exists());
        CHECK (spots::dueForCheck());

        const auto text = listing ("york-dixon", { entry ("newer-b", "york-dixon.newer-b.foa.flac", sha) });
        REQUIRE (server.getChildFile ("spots.json").replaceWithText (text));
        CHECK (spots::check (added) == "");
        CHECK (added == 1);
        CHECK (spots::find ("york-dixon", "newer-b") != nullptr);
        CHECK (kept.loadFileAsString() == text);
        CHECK_FALSE (spots::dueForCheck());

        // A day later it looks again; a listing that can't be read leaves the kept one.
        REQUIRE (kept.setLastModificationTime (juce::Time::getCurrentTime() - juce::RelativeTime::days (2.0)));
        CHECK (spots::dueForCheck());
        REQUIRE (server.getChildFile ("spots.json").replaceWithText ("{\"format\":1,\"rooms\":"));
        CHECK (spots::check (added).isNotEmpty());
        CHECK (kept.loadFileAsString() == text);
    }

    spots::useForTesting ({}, {});
    root.deleteRecursively();
}
