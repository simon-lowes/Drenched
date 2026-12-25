#include "MessageLoop.h"
#include "PageTestHelpers.h"

#include <OwnFiles.h>
#include <PluginProcessor.h>
#include <SplitFiles.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <tuple>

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

        juce::File root = testing::ownTempFile ("drenched-own-files");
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

TEST_CASE ("The files of a split impulse response are one row of the list", "[ownfiles][split]")
{
    Folders f;

    for (const auto* path : { "Mine/Hall R.wav", "Mine/Hall L.wav", "Mine/Barn.wav", "Mine/Hall 2 LR.wav", "Mine/Hall 2 RL.wav", "Mine/Hall 2 LL.wav",
                              "Mine/Hall 2 RR.wav", "Mine/Old/Hall L.wav", "Mine/Hall 1.wav" })
        f.add (path);

    const std::atomic<bool> stop { false };
    const auto listing = ownFiles::list ({ { f.root.getChildFile ("Mine"), "Mine" } }, stop);
    juce::StringArray names;

    for (const auto& entry : listing.files)
        names.add (entry.group + ": " + entry.name);

    CHECK (names == juce::StringArray { "Mine: Barn.wav", "Mine: Hall 1.wav", "Mine: Hall 2 LL+LR+RL+RR.wav", "Mine: Hall L+R.wav", "Mine/Old: Hall L.wav" });
    CHECK (shown (listing)[2] == "Mine: Hall 2 {LL,LR,RL,RR}.wav");
    CHECK_FALSE (listing.more);
}

TEST_CASE ("A list cut short has no part of a split impulse response in it", "[ownfiles][split]")
{
    Folders f;

    for (int i = 0; i < ownFiles::mostListed + 5; ++i)
        for (const auto* side : { " L.wav", " R.wav" })
            f.root.getChildFile (juce::String (i) + side).create();

    const std::atomic<bool> stop { false };
    const auto listing = ownFiles::list ({ { f.root, "Many" } }, stop);
    CHECK (listing.files.size() == static_cast<size_t> (ownFiles::mostListed));
    CHECK (listing.more);
    CHECK (std::all_of (listing.files.begin(), listing.files.end(), [] (const ownFiles::Entry& entry) { return entry.name.endsWith (" L+R.wav"); }));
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

    // The files of a split one together, and again once any of them changes.
    const auto part = [&] (const char* name, int channels, float seconds)
    {
        const auto into = f.root.getChildFile (name);
        into.deleteFile();
        REQUIRE (write (channels, seconds).moveFileTo (into));
    };

    for (const auto& [set, channels, kind] : { std::tuple { "Hall {L,R}.wav", 1, "Stereo" }, std::tuple { "Hall {Left,Right}.wav", 2, "True stereo" },
                                               std::tuple { "Hall {LL,LR,RL,RR}.wav", 1, "True stereo" }, std::tuple { "Hall {W,X,Y,Z}.wav", 1, "B-format" },
                                               std::tuple { "Hall {FL,FR,BL,BR}.wav", 1, "4 channels" }, std::tuple { "Hall {FL,FR,FC}.wav", 1, "3 channels" },
                                               std::tuple { "Barn {L,R}.wav", 4, "True surround" }, std::tuple { "Barn {L,R}.wav", 6, "True surround" },
                                               std::tuple { "Barn AmbiX {L,R}.wav", 4, "B-format" } })
    {
        INFO (set);

        for (const auto& name : splitFiles::namesOf (set))
            part (name.toRawUTF8(), channels, 0.8f);

        const auto together = ownFiles::detailsOf (f.root.getChildFile (set));
        CHECK (together.kind == kind);
        CHECK (std::abs (together.decaySeconds - 0.8f) < 0.08f);
    }

    const auto split = f.root.getChildFile ("Hall {L,R}.wav");
    part ("Hall R.wav", 2, 0.8f);
    CHECK (ownFiles::detailsOf (split).kind.isEmpty()); // they don't fit together any more
    part ("Hall L.wav", 2, 0.8f);
    CHECK (ownFiles::detailsOf (split).kind == "True stereo");
    REQUIRE (f.root.getChildFile ("Hall L.wav").deleteFile());
    CHECK (ownFiles::detailsOf (split).kind.isEmpty());

    f.add ("Broken.wav");
    f.add ("Map.sofa");
    CHECK (ownFiles::detailsOf (f.root.getChildFile ("Broken.wav")).kind.isEmpty());
    CHECK (ownFiles::detailsOf (f.root.getChildFile ("Map.sofa")).kind == "SOFA");
    CHECK (ownFiles::detailsOf (f.root.getChildFile ("Gone.wav")).kind.isEmpty());
}
