#include "MessageLoop.h"
#include "PageTestHelpers.h"

#include <OwnFiles.h>
#include <PluginProcessor.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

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

TEST_CASE ("A file's decay is measured, and measured again once the file changes", "[ownfiles]")
{
    Folders f;

    // Noise that falls 60 dB in the seconds given, in as many channels as asked.
    const auto write = [&f] (int channels, float seconds)
    {
        std::mt19937 random (4);
        std::normal_distribution<float> noise (0.0f, 0.1f);
        std::vector<std::vector<float>> sound (static_cast<size_t> (channels), std::vector<float> (static_cast<size_t> (72000)));

        for (auto& channel : sound)
            for (size_t n = 0; n < channel.size(); ++n)
                channel[n] = noise (random) * std::pow (10.0f, -3.0f * static_cast<float> (n) / (48000.0f * seconds));

        return DrenchedProcessor::writeCapture (sound, 48000.0, f.root);
    };

    const auto file = write (2, 0.8f);
    REQUIRE (file.existsAsFile());
    const auto details = ownFiles::detailsOf (file);
    CHECK (details.kind == "Stereo");
    CHECK (std::abs (details.decaySeconds - 0.8f) < 0.08f);

    const auto longer = write (4, 1.2f);
    CHECK (ownFiles::detailsOf (longer).kind == "True stereo");
    CHECK (std::abs (ownFiles::detailsOf (longer).decaySeconds - 1.2f) < 0.12f);

    REQUIRE (longer.copyFileTo (file));
    CHECK (ownFiles::detailsOf (file).kind == "True stereo");

    f.add ("Broken.wav");
    f.add ("Map.sofa");
    CHECK (ownFiles::detailsOf (f.root.getChildFile ("Broken.wav")).kind.isEmpty());
    CHECK (ownFiles::detailsOf (f.root.getChildFile ("Map.sofa")).kind == "SOFA");
    CHECK (ownFiles::detailsOf (f.root.getChildFile ("Gone.wav")).kind.isEmpty());
}
