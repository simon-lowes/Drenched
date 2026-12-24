#include "MessageLoop.h"
#include "PageTestHelpers.h"

#include <OwnFiles.h>

#include <catch2/catch_test_macros.hpp>

using namespace drenched;

namespace
{
    struct Folders
    {
        Folders() { REQUIRE (root.createDirectory().wasOk()); }
        ~Folders() { root.deleteRecursively(); }

        void add (const juce::String& path) const
        {
            const auto file = root.getChildFile (path);
            REQUIRE (file.getParentDirectory().createDirectory().wasOk());
            REQUIRE (file.replaceWithText ("x"));
        }

        juce::File root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("drenched-own-files", {}, false);
    };

    juce::StringArray shown (const ownFiles::Listing& listing)
    {
        juce::StringArray out;

        for (const auto& entry : listing.files)
            out.add (entry.group + ": " + entry.file.getFileName());

        return out;
    }
}

TEST_CASE ("The person's own impulse responses are listed by folder and by name, and nothing else is", "[ownfiles]")
{
    Folders f;

    for (const auto* path : { "Mine/Hall 10.wav", "Mine/Hall 2.WAV", "Mine/notes.txt", "Mine/._Hall 2.wav", "Mine/.hidden.wav",
                              "Mine/Plates/Old/Gold.aiff", "Mine/Plates/Bright.flac", "Kept/Drop.sofa" })
        f.add (path);

    const std::atomic<bool> stop { false };
    const auto mine = f.root.getChildFile ("Mine");
    const std::vector<ownFiles::Folder> folders { { mine, "Mine" }, { f.root.getChildFile ("Nowhere"), "Gone" },
                                                  { f.root.getChildFile ("Kept"), "Dropped" }, { mine.getChildFile ("Plates"), "Again" } };
    const auto listing = ownFiles::list (folders, stop);

    CHECK (shown (listing) == juce::StringArray { "Mine: Hall 2.WAV", "Mine: Hall 10.wav", "Mine/Plates: Bright.flac",
                                                  "Mine/Plates/Old: Gold.aiff", "Dropped: Drop.sofa" });
    CHECK_FALSE (listing.more);
    CHECK (ownFiles::idOf (listing.files[0].file) != ownFiles::idOf (listing.files[1].file));

    const std::atomic<bool> stopped { true };
    CHECK (ownFiles::list (folders, stopped).files.empty());
}

TEST_CASE ("A folder with too many files lists as many as it may and says there are more", "[ownfiles]")
{
    Folders f;

    for (int i = 0; i < ownFiles::mostListed + 5; ++i)
        f.root.getChildFile (juce::String (i) + ".wav").create();

    const std::atomic<bool> stop { false };
    const auto listing = ownFiles::list ({ { f.root, "Many" } }, stop);
    CHECK (listing.files.size() == static_cast<size_t> (ownFiles::mostListed));
    CHECK (listing.more);
}
