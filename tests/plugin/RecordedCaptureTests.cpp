#include "PluginTestHelpers.h"

#include <ChannelLayouts.h>
#include <Library.h>
#include <RecordedCapture.h>
#include <SplitFiles.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <vector>

using namespace drenched;
using Catch::Matchers::WithinAbs;

/*  Capturing a space with a recorder or phone: the sweep Drenched saves to play there, and the
    files it makes of the recording. That the sweep is found in a recording, whatever the
    recorder did to it, is the engine's to test (tests/RecordedSweepTests.cpp); here it is what
    was recorded, by how many microphones and from how many speakers, that has to load. */

namespace
{
    using Channels = std::vector<std::vector<float>>;

    /** The way from a speaker to a microphone: how long the sound takes, in samples, and how
        loud it arrives. Quieter reflections follow it, their own for each. */
    struct Path
    {
        std::size_t delay;
        float gain;
    };

    /** What microphones hear of a sound with a channel for each speaker: paths[speaker][mic]. */
    Channels heard (const Channels& sound, const std::vector<std::vector<Path>>& paths)
    {
        constexpr std::size_t early = 40000, late = 40000;
        Channels out (paths[0].size(), std::vector<float> (sound[0].size() + early + late));
        std::mt19937 random (7);

        for (std::size_t s = 0; s < paths.size(); ++s)
            for (std::size_t m = 0; m < out.size(); ++m)
                for (std::size_t tap = 0; tap < 20; ++tap)
                {
                    const auto delay = early + paths[s][m].delay + tap * 600 + (tap == 0 ? 0 : random() % 500);
                    const auto gain = paths[s][m].gain * (tap == 0 ? 1.0f : 0.4f * std::pow (0.7f, static_cast<float> (tap)));

                    for (std::size_t n = 0; n < sound[s].size(); ++n)
                        out[m][n + delay] += gain * sound[s][n];
                }

        return out;
    }

    /** A sound file as a recorder writes one. */
    juce::File write (const juce::File& file, const Channels& channels, double rate = 48000.0,
                      const std::unordered_map<juce::String, juce::String>& metadata = {})
    {
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        REQUIRE (stream != nullptr);
        const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                             .withSampleRate (rate)
                                                             .withNumChannels (static_cast<int> (channels.size()))
                                                             .withBitsPerSample (24)
                                                             .withMetadataValues (metadata));
        REQUIRE (writer != nullptr);
        std::vector<const float*> pointers;

        for (const auto& channel : channels)
            pointers.push_back (channel.data());

        REQUIRE (writer->writeFromFloatArrays (pointers.data(), static_cast<int> (channels.size()), static_cast<int> (channels[0].size())));
        return file;
    }

    std::unique_ptr<juce::AudioFormatReader> open (const juce::File& file)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        REQUIRE (reader != nullptr);
        return reader;
    }

    Channels samplesOf (juce::AudioFormatReader& reader)
    {
        juce::AudioBuffer<float> buffer (static_cast<int> (reader.numChannels), static_cast<int> (reader.lengthInSamples));
        REQUIRE (reader.read (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), 0, buffer.getNumSamples()));
        Channels out;

        for (int c = 0; c < buffer.getNumChannels(); ++c)
            out.emplace_back (buffer.getReadPointer (c), buffer.getReadPointer (c) + buffer.getNumSamples());

        return out;
    }

    /** Where a response's direct sound is, and how loud. */
    Path directOf (const std::vector<float>& x)
    {
        const auto loudest = std::max_element (x.begin(), x.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); });
        return { static_cast<std::size_t> (loudest - x.begin()), *loudest };
    }

    recordedCapture::Result workOut (const recordedCapture::Recording& recording, bool clap, const juce::File& folder)
    {
        return recordedCapture::workOut (recording, clap, folder, [] (double) { return true; });
    }

    /** A folder of the test's own, gone when it ends. */
    struct Scratch
    {
        ~Scratch() { folder.deleteRecursively(); }
        const juce::File folder = testing::ownTempFile ("drenched-recorded-capture");
    };
}

TEST_CASE ("The sweep to play elsewhere is a WAV file any player takes", "[capture][sweepfile]")
{
    const Scratch scratch;
    const auto folder = scratch.folder.getChildFile ("Sweeps");
    juce::String error;
    const SweepFile sweep { 5.0, 3.0, 2 };

    const auto file = recordedCapture::saveSweep (sweep, folder, error);
    CHECK (error.isEmpty());
    REQUIRE (file.existsAsFile());
    CHECK (file.getParentDirectory() == folder);
    CHECK (file.getFileName() == "Drenched sweep 5 s - ring-out 3 s - left then right.wav");

    const auto reader = open (file);
    CHECK (reader->sampleRate == 48000.0);
    CHECK (reader->bitsPerSample == 16);
    CHECK_FALSE (reader->usesFloatingPointData);
    REQUIRE (reader->numChannels == 2);

    const auto saved = samplesOf (*reader);
    const auto signal = sweepFileSignal (sweep);
    REQUIRE (saved[0].size() == signal[0].size());
    auto furthest = 0.0f;

    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t n = 0; n < signal[c].size(); ++n)
            furthest = std::max (furthest, std::abs (saved[c][n] - signal[c][n]));

    CHECK (furthest < 1.01f / 32768.0f);

    // Saved again, it is the same file; each kind has a name of its own.
    CHECK (recordedCapture::saveSweep (sweep, folder, error) == file);
    CHECK (recordedCapture::saveSweep ({ 5.0, 3.0, 1 }, folder, error).getFileName() == "Drenched sweep 5 s - ring-out 3 s - one speaker.wav");
    CHECK (folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 2);

    const auto blocked = scratch.folder.getChildFile ("a file");
    blocked.replaceWithText ("x");
    CHECK (recordedCapture::saveSweep (sweep, blocked.getChildFile ("Sweeps"), error) == juce::File());
    CHECK (error.isNotEmpty());
}

TEST_CASE ("A recording of the sweep becomes an impulse response that loads as it was made", "[capture][sweepfile]")
{
    struct Case
    {
        const char* name;                      // the recording's
        std::vector<std::vector<Path>> paths;  // [speaker][microphone]
        std::vector<std::vector<int>> files;   // which path each of a file's channels is: speaker x microphones + microphone, or -1 for silence
        bool bFormat = false;
    };

    const auto made = GENERATE (values<Case> ({
        { "Mono", { { { 100, 0.3f } } }, { { 0 } } },
        { "Pair", { { { 100, 0.3f }, { 160, 0.2f } } }, { { 0, 1 } } },
        { "Mono from two speakers", { { { 100, 0.3f } }, { { 180, 0.2f } } }, { { 0, 0, 1, 1 } } },
        { "Pair from two speakers", { { { 100, 0.3f }, { 160, 0.2f } }, { { 170, 0.15f }, { 110, 0.25f } } }, { { 0, 1, 2, 3 } } },
        { "Quad", { { { 100, 0.3f }, { 160, 0.2f }, { 300, 0.1f }, { 340, 0.12f } } }, { { 0, 1, -1, 2, 3 } } },
        { "Three from two speakers", { { { 100, 0.3f }, { 160, 0.2f }, { 130, 0.25f } }, { { 170, 0.15f }, { 110, 0.28f }, { 140, 0.22f } } }, { { 0, 1, 2 }, { 3, 4, 5 } } },
        { "Quad from two speakers", { { { 100, 0.3f }, { 160, 0.2f }, { 300, 0.1f }, { 340, 0.12f } }, { { 170, 0.15f }, { 110, 0.28f }, { 350, 0.13f }, { 310, 0.09f } } }, { { 0, 1, -1, 2, 3 }, { 4, 5, -1, 6, 7 } } },
        { "Nave AmbiX", { { { 100, 0.3f }, { 100, 0.05f }, { 100, -0.002f }, { 100, 0.2f } } }, { { 0, 1, 2, 3 } }, true },
        { "Nave AmbiX from two speakers", { { { 100, 0.3f }, { 100, 0.05f }, { 100, -0.002f }, { 100, 0.2f } }, { { 120, 0.25f }, { 120, -0.06f }, { 120, 0.003f }, { 120, 0.18f } } }, { { 0, 1, 2, 3 }, { 4, 5, 6, 7 } }, true },
    }));

    const Scratch scratch;
    const auto folder = scratch.folder.getChildFile ("Captures");
    const SweepFile sweep { 5.0, 3.0, static_cast<int> (made.paths.size()) };
    const auto recording = write (scratch.folder.getChildFile (juce::String (made.name) + ".wav"), heard (sweepFileSignal (sweep), made.paths));

    INFO (made.name);
    const auto result = workOut (recording, false, folder);
    INFO (result.error);
    CHECK (result.error.isEmpty());
    INFO (result.remark);
    CHECK (result.remark.isEmpty());
    REQUIRE (result.file != juce::File());
    CHECK (result.file.getParentDirectory() == folder);
    CHECK (result.file.getFileName().startsWith (juce::String (made.name) + " 20"));

    const auto files = splitFiles::filesAt (result.file);
    REQUIRE (files.size() == made.files.size());
    CHECK (folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == static_cast<int> (files.size()));

    // Two go by one name, the left speaker's first.
    if (files.size() == 2)
    {
        const auto name = splitFiles::stemOf (result.file.getFileName());
        CHECK (files[0].getFileName() == name + " L.wav");
        CHECK (files[1].getFileName() == name + " R.wav");
    }

    const auto microphones = made.paths[0].size();
    Channels all;

    for (std::size_t f = 0; f < files.size(); ++f)
    {
        const auto file = files[f];
        const auto reader = open (file);
        const auto channels = samplesOf (*reader);
        REQUIRE (channels.size() == made.files[f].size());

        // Each channel is the path it should be: as late and as loud as that is next to the first.
        const auto pathOf = [&] (int which) { return made.paths[static_cast<std::size_t> (which) / microphones][static_cast<std::size_t> (which) % microphones]; };
        const auto first = directOf (channels[0]);
        const auto firstPath = pathOf (made.files[f][0]);

        for (std::size_t c = 0; c < channels.size(); ++c)
        {
            INFO ("file " << f << ", channel " << c);
            const auto direct = directOf (channels[c]);

            if (made.files[f][c] < 0)
            {
                CHECK (direct.gain == 0.0f);
                continue;
            }

            const auto path = pathOf (made.files[f][c]);
            CHECK (direct.delay + firstPath.delay == first.delay + path.delay);
            CHECK_THAT (direct.gain / first.gain, WithinAbs (path.gain / firstPath.gain, 0.01));
        }

        all.insert (all.end(), channels.begin(), channels.end());

        // Each loads for what it is, and says so in the file rather than only in its name.
        const auto plain = file.getSiblingFile ("plain.wav");
        REQUIRE (file.copyFileTo (plain));
        const auto format = channelLayouts::bFormatOf (plain, open (plain)->metadataValues, static_cast<int> (channels.size()));
        CHECK (format == (made.bFormat ? std::optional (AmbisonicFormat::ambiX) : std::nullopt));

        juce::String error;
        const auto loaded = prepareFromReader (*reader, "It", file.getFileName(), error, format);
        INFO (error);
        REQUIRE (loaded != nullptr);
        CHECK (loaded->ambisonic == made.bFormat);

        if (! made.bFormat && channels.size() != 1 && channels.size() != 2 && channels.size() != 4)
        {
            REQUIRE (loaded->speakers.size() == channels.size());

            // The empty centre stays empty, and the others keep their places and levels.
            for (std::size_t c = 0; c < channels.size(); ++c)
                CHECK_THAT (directOf (loaded->speakers[c]).gain / directOf (loaded->speakers[0]).gain, WithinAbs (directOf (channels[c]).gain / first.gain, 0.001));
        }
    }

    // And so does the whole: with a speaker on each side, what every microphone heard of each,
    // as early and as loud against the other as it was in the room.
    juce::String error;
    const auto whole = DrenchedProcessor::readImpulseResponse (result.file, error);
    INFO (error);
    REQUIRE (whole != nullptr);
    CHECK (whole->channels == static_cast<int> (all.size()));
    CHECK (whole->isTrueSurround() == (files.size() == 2));
    CHECK (whole->ambisonic == made.bFormat);

    if (files.size() == 2)
    {
        REQUIRE (whole->speakers.size() == all.size());

        for (std::size_t c = 0; c < all.size(); ++c)
        {
            INFO ("channel " << c);
            const auto played = directOf (whole->speakers[c]), firstPlayed = directOf (whole->speakers[0]);
            const auto was = directOf (all[c]), firstWas = directOf (all[0]);
            CHECK_THAT (played.gain / firstPlayed.gain, WithinAbs (was.gain / firstWas.gain, 0.001));

            if (std::abs (was.gain) > 0.01f)
                CHECK (played.delay + firstWas.delay == firstPlayed.delay + was.delay);
        }
    }
}

TEST_CASE ("The files of one recording are told apart by number or by place", "[capture][sweepfile][split]")
{
    struct Case
    {
        juce::StringArray names;
        juce::String of;                // what they are of,
        std::vector<std::size_t> order; // and which comes first
        std::optional<AmbisonicFormat> bFormat = {};
    };

    for (const auto& c : std::vector<Case> {
             // Numbers, whatever they start at and leave out
             { { "Nave_Tr2.WAV", "Nave_Tr1.WAV" }, "Nave", { 1, 0 } },
             { { "Nave_Tr4.wav", "Nave_Tr3.wav" }, "Nave", { 1, 0 } },
             { { "Track 10.wav", "Track 9.wav", "Track 12.wav" }, "Track", { 1, 0, 2 } },
             { { "Audio 1-01.wav", "Audio 2-01.wav" }, "Audio 01", { 0, 1 } },
             { { "260101_120000 Ch 5.wav", "260101_120000 Ch 6.wav" }, "260101_120000", { 0, 1 } },
             { { "2.wav", "1.wav" }, "", { 1, 0 } },
             { { "Nave S2.wav", "Nave S1.wav" }, "Nave S", { 1, 0 } },
             { { "Crypt AmbiX 1.wav", "Crypt AmbiX 2.wav", "Crypt AmbiX 3.wav", "Crypt AmbiX 4.wav" }, "Crypt AmbiX", { 0, 1, 2, 3 }, AmbisonicFormat::ambiX },

             // Places, in the order a surround file has them
             { { "Audio 1.R.wav", "Audio 1.L.wav" }, "Audio 1", { 1, 0 } },
             { { "Nave right mic.aif", "Nave left mic.AIF" }, "Nave mic", { 1, 0 } },
             { { "Nave Ls.wav", "Nave C.wav", "Nave R.wav", "Nave Rs.wav", "Nave L.wav" }, "Nave", { 4, 2, 1, 0, 3 } },
             { { "Nave Rear.wav", "Nave Front.wav" }, "Nave", { 1, 0 } },
             { { "a L.wav", "a R.wav", "a C.wav", "a LFE.wav", "a Lss.wav", "a Rss.wav", "a Lrs.wav", "a Rrs.wav" }, "a", { 0, 1, 2, 3, 6, 7, 4, 5 } },

             // B-format in its own order: FuMa's, or AmbiX's where the name says so
             { { "Nave Z.wav", "Nave Y.wav", "Nave X.wav", "Nave W.wav" }, "Nave", { 3, 2, 1, 0 }, AmbisonicFormat::fuMa },
             { { "Nave AmbiX W.wav", "Nave AmbiX X.wav", "Nave AmbiX Y.wav", "Nave AmbiX Z.wav" }, "Nave AmbiX", { 0, 2, 3, 1 }, AmbisonicFormat::ambiX },
         })
    {
        INFO (c.names.joinIntoString (", "));
        juce::String problem;
        const auto tracks = splitFiles::tracksOf (c.names, problem);
        INFO (problem);
        REQUIRE (tracks.has_value());
        CHECK (problem.isEmpty());
        CHECK (tracks->name == c.of);
        CHECK (tracks->bFormat == c.bFormat);
        std::vector<std::size_t> order;

        for (const auto& track : tracks->files)
            order.push_back (track.file);

        CHECK (order == c.order);
    }

    juce::StringArray seventeen;

    for (int n = 1; n <= 17; ++n)
        seventeen.add ("Nave " + juce::String (n) + ".wav");

    for (const auto& [names, words] : std::vector<std::pair<juce::StringArray, const char*>> {
             { { "Nave near.wav", "Nave far.wav" }, "can't tell from their names which microphone" },
             { { "Nave.wav", "Crypt.wav" }, "can't tell from their names which microphone" },
             { { "Nave M.wav", "Nave S.wav" }, "can't tell from their names which microphone" }, // mid and side aren't two places
             { { "Nave 1.wav", "Nave 01.wav" }, "can't tell from their names which microphone" },
             { { "Nave LL.wav", "Nave LR.wav", "Nave RL.wav", "Nave RR.wav" }, "can't tell from their names which microphone" },
             { { "Nave L.wav", "Nave R.wav", "Nave Ls.wav" }, "no file for the right to go with Nave Ls.wav" },
             { { "Nave L.wav", "Nave R.wav", "Nave Lw.wav", "Nave Rw.wav" }, "don't make a layout" },
             { { "Nave L.wav", "Nave R.flac" }, "of the same kind" },
             { seventeen, "up to 16 files, and that is 17" },
         })
    {
        INFO (names.joinIntoString (", "));
        juce::String problem;
        CHECK_FALSE (splitFiles::tracksOf (names, problem).has_value());
        INFO (problem);
        CHECK (problem.contains (words));
    }
}

TEST_CASE ("A recording with a file for each microphone makes the space that one file of them all does", "[capture][sweepfile][split]")
{
    struct Case
    {
        const char* name;                         // of the recording in one file
        std::vector<std::vector<Path>> paths;     // [speaker][microphone]
        std::vector<const char*> files;           // each file of the other's,
        std::vector<std::vector<std::size_t>> of; // and the microphones it has
        bool clap = false;
    };

    const auto made = GENERATE (values<Case> ({
        { "Nave", { { { 100, 0.3f }, { 160, 0.2f } } }, { "Nave_Tr4.wav", "Nave_Tr3.wav" }, { { 1 }, { 0 } } },
        { "Nave", { { { 100, 0.3f }, { 160, 0.2f } }, { { 170, 0.15f }, { 110, 0.25f } } }, { "Nave L.wav", "Nave R.wav" }, { { 0 }, { 1 } } },
        { "Nave", { { { 100, 0.3f }, { 160, 0.2f }, { 300, 0.1f }, { 340, 0.12f } } }, { "Nave Rear.wav", "Nave Front.wav" }, { { 2, 3 }, { 0, 1 } } },
        { "Nave AmbiX", { { { 100, 0.3f }, { 100, 0.05f }, { 100, -0.002f }, { 100, 0.2f } } },
          { "Nave AmbiX W.wav", "Nave AmbiX X.wav", "Nave AmbiX Y.wav", "Nave AmbiX Z.wav" }, { { 0 }, { 3 }, { 1 }, { 2 } } },
        { "Nave", { { { 100, 0.3f }, { 160, 0.2f } } }, { "Nave 1.wav", "Nave 2.wav" }, { { 0 }, { 1 } }, true },
    }));

    const Scratch scratch;
    auto signal = sweepFileSignal ({ 5.0, 3.0, static_cast<int> (made.paths.size()) });

    if (made.clap)
    {
        std::mt19937 random (5);
        signal = Channels (1, std::vector<float> (48000));

        for (std::size_t n = 0; n < 96; ++n)
            signal[0][n] = static_cast<float> (static_cast<double> (random()) / 2147483648.0 - 1.0);
    }

    const auto room = heard (signal, made.paths);
    const auto whole = workOut (write (scratch.folder.getChildFile (juce::String (made.name) + ".wav"), room), made.clap, scratch.folder.getChildFile ("Whole"));
    INFO (whole.error);
    REQUIRE (whole.file != juce::File());

    std::vector<juce::File> files;
    std::vector<juce::MemoryBlock> bytes;

    for (std::size_t n = 0; n < made.files.size(); ++n)
    {
        Channels own;

        for (const auto m : made.of[n])
            own.push_back (room[m]);

        files.push_back (write (scratch.folder.getChildFile ("Tracks").getChildFile (made.files[n]), own));
        REQUIRE (files.back().loadFileAsData (bytes.emplace_back()));
    }

    for (const auto isDropped : { false, true })
    {
        INFO (made.files[0] << (isDropped ? ", dropped" : ", chosen"));

        if (isDropped)
            scratch.folder.getChildFile ("Tracks").deleteRecursively();

        const auto folder = scratch.folder.getChildFile (isDropped ? "Dropped" : "Chosen");
        const auto split = workOut (recordedCapture::Recording (files, isDropped ? bytes : std::vector<juce::MemoryBlock>()), made.clap, folder);
        INFO (split.error);
        REQUIRE (split.file != juce::File());
        CHECK (split.remark == whole.remark);
        CHECK (split.file.getFileName().startsWith (juce::String (made.name) + " 20"));

        const auto one = open (whole.file), other = open (split.file);
        CHECK (samplesOf (*one) == samplesOf (*other));
        CHECK (one->sampleRate == other->sampleRate);
        CHECK (channelLayouts::bFormatOf (whole.file, one->metadataValues, static_cast<int> (one->numChannels))
               == channelLayouts::bFormatOf (split.file, other->metadataValues, static_cast<int> (other->numChannels)));
    }
}

TEST_CASE ("Files that weren't recorded together are not taken for one recording", "[capture][sweepfile][split]")
{
    const Scratch scratch;
    const auto folder = scratch.folder.getChildFile ("Captures");
    const auto silence = [] (std::size_t channels, std::size_t samples) { return Channels (channels, std::vector<float> (samples, 0.01f)); };
    const auto left = write (scratch.folder.getChildFile ("Nave L.wav"), silence (1, 96000));
    const auto first = write (scratch.folder.getChildFile ("Nave 1.wav"), silence (1, 96000));

    const auto check = [&] (std::vector<juce::File> files, const juce::String& words)
    {
        const auto result = workOut (recordedCapture::Recording (std::move (files)), false, folder);
        INFO (result.error);
        CHECK (result.error.contains (words));
        CHECK (result.file == juce::File());
        CHECK_FALSE (folder.exists());
    };

    const auto right = scratch.folder.getChildFile ("Nave R.wav"), second = scratch.folder.getChildFile ("Nave 2.wav");
    check ({ left, write (right, silence (1, 96000), 44100.0) }, "Nave L.wav is at 48000 Hz and Nave R.wav is at 44100 Hz. The files of one recording");
    check ({ left, write (right, silence (2, 96000)) }, "Nave R.wav has 2 channels. By its name it should have one.");
    check ({ first, write (second, silence (2, 96000)) }, "Nave 1.wav has 1 channel and Nave 2.wav has 2 channels, so they aren't one recording.");
    check ({ first, write (second, silence (1, 144000)) }, "Nave 1.wav and Nave 2.wav aren't equally long");
    check ({ first, scratch.folder.getChildFile ("Nave 3.wav") }, "Nave 3.wav isn't an audio file Drenched can read");
    check ({ first, left }, "can't tell from their names which microphone");

    // A few samples more or less are only how the recorder closes its files.
    check ({ first, write (second, silence (1, 96300)) }, "There is no Drenched sweep");
}

TEST_CASE ("B-format keeps its convention in the captured file", "[capture][sweepfile]")
{
    const Scratch scratch;
    const Channels channels (4, std::vector<float> (4800, 0.1f));

    for (const auto format : { AmbisonicFormat::ambiX, AmbisonicFormat::ambiXN3D, AmbisonicFormat::fuMa })
    {
        const auto file = DrenchedProcessor::writeCapture (channels, 48000.0, scratch.folder, "Nave", "Someone", format);
        REQUIRE (file.existsAsFile());
        const auto reader = open (file);
        CHECK (channelLayouts::bFormatOf (file, reader->metadataValues, 4) == format);
        CHECK (reader->metadataValues[juce::WavAudioFormat::riffInfoCopyright] == "Someone");
    }
}

TEST_CASE ("A clap recorded elsewhere loads too", "[capture][sweepfile]")
{
    const Scratch scratch;
    const auto folder = scratch.folder.getChildFile ("Captures");
    std::mt19937 random (3);
    const auto noise = [&random] { return static_cast<float> (static_cast<double> (random()) / 2147483648.0 - 1.0); };

    // Two minutes of a quiet room, with one clap in it a minute in. The recorder has four
    // tracks, the last two with nothing plugged in.
    constexpr std::size_t rate = 44100;
    Channels room (4, std::vector<float> (120 * rate));

    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t n = 0; n < room[c].size(); ++n)
        {
            const auto since = (static_cast<float> (n) - 60.0f * static_cast<float> (rate)) / static_cast<float> (rate);
            const auto clap = since < 0.0f ? 0.0f : since < 0.002f ? 1.0f : 0.3f * std::exp (-since / 0.1f);
            room[c][n] = noise() * (1.0e-5f + (c == 0 ? 0.6f : 0.3f) * clap);
        }

    const auto result = workOut (write (scratch.folder.getChildFile ("Nave clap.wav"), room, static_cast<double> (rate)), true, folder);
    INFO (result.error);
    REQUIRE (result.file.existsAsFile());
    CHECK (result.remark.isEmpty());

    const auto reader = open (result.file);
    CHECK (reader->sampleRate == static_cast<double> (rate));
    REQUIRE (reader->numChannels == 2);
    CHECK (reader->lengthInSamples == static_cast<juce::int64> (30 * rate)); // the rest of the recording is only silence
    const auto channels = samplesOf (*reader);
    CHECK_THAT (std::abs (directOf (channels[1]).gain / directOf (channels[0]).gain), WithinAbs (0.5, 0.05));
    CHECK (directOf (channels[0]).delay < rate / 50);

    juce::String error;
    CHECK (prepareFromReader (*reader, "It", "It", error, std::nullopt) != nullptr);
}

#if JUCE_MAC
TEST_CASE ("On a Mac a phone's own kind of recording is read, chosen or dropped", "[capture][sweepfile]")
{
    // An .m4a, as a phone's voice recorder makes: here the Mac's own converter does.
    const Scratch scratch;
    const auto wav = write (scratch.folder.getChildFile ("Nave.wav"), heard (sweepFileSignal ({ 5.0, 3.0, 1 }), { { { 100, 0.3f }, { 400, 0.15f } } }));
    const auto phone = wav.withFileExtension ("m4a");

    juce::ChildProcess converter;
    REQUIRE (converter.start (juce::StringArray { "/usr/bin/afconvert", "-f", "m4af", "-d", "aac", wav.getFullPathName(), phone.getFullPathName() }));
    REQUIRE (converter.waitForProcessToFinish (60000));
    INFO (converter.readAllProcessOutput());
    juce::MemoryBlock bytes;
    REQUIRE (phone.loadFileAsData (bytes));

    for (const auto isDropped : { false, true })
    {
        CAPTURE (isDropped);
        const auto result = workOut (isDropped ? recordedCapture::Recording ({ phone }, { bytes }) : phone, false, scratch.folder.getChildFile ("Captures"));
        INFO (result.error);
        REQUIRE (result.file.existsAsFile());
        const auto channels = samplesOf (*open (result.file));
        REQUIRE (channels.size() == 2);
        CHECK_THAT (std::abs (directOf (channels[1]).gain / directOf (channels[0]).gain), WithinAbs (0.5, 0.1));
        CHECK_THAT (static_cast<double> (directOf (channels[1]).delay) - static_cast<double> (directOf (channels[0]).delay), WithinAbs (300.0, 3.0));
    }
}
#endif

TEST_CASE ("What is wrong with a recording is said in words, and nothing is saved", "[capture][sweepfile]")
{
    const Scratch scratch;
    const auto folder = scratch.folder.getChildFile ("Captures");
    const SweepFile sweep { 5.0, 3.0, 1 };

    const auto check = [&] (const recordedCapture::Result& result, const char* words)
    {
        INFO (result.error);
        CHECK (result.error.contains (words));
        CHECK (result.file == juce::File());
        CHECK (folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0);
    };

    SECTION ("not a sound file")
    {
        const auto file = scratch.folder.getChildFile ("Nave.wav");
        scratch.folder.createDirectory();
        file.replaceWithText ("not audio");
        check (workOut (file, false, folder), "Nave.wav isn't an audio file Drenched can read");
        check (workOut (file.getSiblingFile ("gone.wav"), false, folder), "gone.wav isn't an audio file Drenched can read");

        const juce::MemoryBlock nothing;
        check (workOut (recordedCapture::Recording ({ file }, { nothing }), true, folder), "isn't an audio file");
    }

    SECTION ("nothing of the kind in it")
    {
        const auto file = write (scratch.folder.getChildFile ("Nave.wav"), Channels (1, std::vector<float> (48000 * 10, 0.0f)));
        check (workOut (file, false, folder), "There is no Drenched sweep");
        check (workOut (file, true, folder), "No clap stood out");
        const auto slow = write (scratch.folder.getChildFile ("Slow.wav"), Channels (1, std::vector<float> (60000, 0.1f)), 6000.0);
        check (workOut (slow, true, folder), "Record at 48 kHz");
    }

    SECTION ("microphones no layout has")
    {
        std::vector<std::vector<Path>> nine (1);

        for (std::size_t m = 0; m < 9; ++m)
            nine[0].push_back ({ 100 + 10 * m, 0.2f });

        const auto recording = write (scratch.folder.getChildFile ("Nine.wav"), heard (sweepFileSignal (sweep), nine));
        check (workOut (recording, false, folder), "where 9 microphones stood");
    }

    SECTION ("nowhere to save the space, or stopped")
    {
        const auto recording = write (scratch.folder.getChildFile ("Nave.wav"), heard (sweepFileSignal (sweep), { { { 100, 0.3f } } }));
        const auto blocked = scratch.folder.getChildFile ("a file");
        blocked.replaceWithText ("x");
        check (workOut (recording, false, blocked.getChildFile ("Captures")), "couldn't be saved");

        for (const auto clap : { false, true })
        {
            auto asked = 0;
            const auto stopped = recordedCapture::workOut (recording, clap, folder, [&asked] (double) { return ++asked < 2; });
            check (stopped, "");
            CHECK (stopped.error.isEmpty());
            CHECK (asked == 2);
        }
    }
}
