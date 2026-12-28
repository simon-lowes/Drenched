#include "PluginTestHelpers.h"

#include <Content.h>
#include <Library.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>

using namespace drenched;

namespace
{
    const juce::File sourceTree = juce::File (DRENCHED_SESSIONS_DIR).getParentDirectory().getParentDirectory();

    /** Two folders to look in, gone again afterwards. */
    struct TwoFolders
    {
        juce::File both = testing::ownTempFile ("drenched-content");
        juce::File first = both.getChildFile ("first"), second = both.getChildFile ("second");

        TwoFolders()
        {
            REQUIRE (first.createDirectory().wasOk());
            REQUIRE (second.createDirectory().wasOk());
        }

        ~TwoFolders() { both.deleteRecursively(); }
    };

    std::string wordsIn (const content::Bytes& file) { return file.asText().toStdString(); }
}

TEST_CASE ("A build has every file of its own, byte for byte", "[content]")
{
    CHECK (content::missing() == 0);

    struct Kind { const char* folder; const char* files; int atLeast; };
    int howMany = 0;

    for (const auto& kind : { Kind { "library/ir", "*.flac", 70 }, Kind { "library/sounds", "*.flac", 6 }, Kind { "library/scene", "*.drsn", 1 },
                              Kind { "source/ui/spaces", "*.jpg;*.webp;*.png", 90 }, Kind { "source/ui/js", "*.js", 5 }, Kind { "source/ui", "*.html;*.css;*.woff2", 5 } })
    {
        const auto files = sourceTree.getChildFile (kind.folder).findChildFiles (juce::File::findFiles, true, kind.files);
        INFO (kind.folder);
        CHECK (files.size() >= kind.atLeast);

        for (const auto& file : files)
        {
            juce::MemoryBlock want;
            REQUIRE (file.loadFileAsData (want));

            const auto found = content::find (file.getFileName());
            INFO (file.getFileName());
            REQUIRE (found.data != nullptr);
            REQUIRE (static_cast<size_t> (found.size) == want.getSize());
            REQUIRE (std::memcmp (found.data, want.getData(), want.getSize()) == 0);
            ++howMany;
        }
    }

    CHECK (howMany > 200);

    for (const auto* name : { "", ".", "..", "no-such-file.jpg", "rooms", "rooms/sp-york-minster.jpg", "../index.html" })
    {
        INFO (name);
        CHECK (content::find (name).data == nullptr);
        CHECK (content::find (name).size == 0);
    }
}

TEST_CASE ("The recorded spaces are the ones in the list, each with its recording", "[content]")
{
    const auto list = juce::JSON::parse (sourceTree.getChildFile ("library/library.json").loadFileAsString());
    REQUIRE (list.isArray());
    REQUIRE (static_cast<int> (library::spaces().size()) == list.size());

    for (int i = 0; i < list.size(); ++i)
    {
        const auto& space = library::spaces()[static_cast<size_t> (i)];
        INFO (space.id);
        CHECK (space.id == list[i]["id"].toString());
        CHECK (space.data != nullptr);
        CHECK (static_cast<bool> (space.info["spatial"]) == sourceTree.getChildFile ("library/ir/" + space.id + ".foa.flac").existsAsFile());
    }
}

TEST_CASE ("Files are looked for in one folder after another", "[content]")
{
    const TwoFolders at;
    REQUIRE (at.first.getChildFile ("both.txt").replaceWithText ("the first one"));
    REQUIRE (at.second.getChildFile ("both.txt").replaceWithText ("the second one"));
    REQUIRE (at.second.getChildFile ("second.txt").replaceWithText ("only there"));
    REQUIRE (at.second.getChildFile ("empty.txt").create().wasOk());
    REQUIRE (at.both.getChildFile ("outside.txt").replaceWithText ("none of ours"));

    ContentFolders folders ({ at.both.getChildFile ("not there"), at.first, at.second });

    CHECK (wordsIn (folders.find ("both.txt")) == "the first one");
    CHECK (wordsIn (folders.find ("second.txt")) == "only there");
    CHECK (folders.has ("second.txt"));

    // The same bytes each time, not another copy.
    CHECK (folders.find ("second.txt").data == folders.find ("second.txt").data);

    CHECK (folders.find ("empty.txt").data == nullptr);
    CHECK (folders.find ("neither.txt").data == nullptr);
    CHECK_FALSE (folders.has ("neither.txt"));

    // Never anything but a file in the folder itself.
    for (const auto* name : { "../outside.txt", "..\\outside.txt", "..", ".", "", "/etc/hostname", "C:\\outside.txt" })
    {
        INFO (name);
        CHECK (folders.find (name).data == nullptr);
        CHECK_FALSE (folders.has (name));
    }

    // One that comes later is found later: nothing remembers that it wasn't there.
    REQUIRE (at.first.getChildFile ("neither.txt").replaceWithText ("here now"));
    CHECK (wordsIn (folders.find ("neither.txt")) == "here now");
}

#if ! JUCE_WINDOWS // which won't delete a file that is in use; its builds have no such folder
TEST_CASE ("A file in use lasts when an installer replaces the folder", "[content]")
{
    const TwoFolders at;
    const auto file = at.second.getChildFile ("hall.flac");
    REQUIRE (file.replaceWithText ("the hall as it was"));

    ContentFolders folders ({ at.second });
    const auto before = folders.find ("hall.flac");
    REQUIRE (wordsIn (before) == "the hall as it was");

    REQUIRE (at.second.deleteRecursively());
    CHECK (wordsIn (before) == "the hall as it was");

    REQUIRE (at.second.createDirectory().wasOk());
    REQUIRE (file.replaceWithText ("quite another hall"));
    CHECK (wordsIn (before) == "the hall as it was");
    CHECK (folders.find ("hall.flac").data == before.data);
}
#endif
