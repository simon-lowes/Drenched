#include "RecordedCapture.h"
#include "ChannelLayouts.h"
#include "PluginProcessor.h"
#include "SplitFiles.h"

#include <drenched/ClapCapture.h>

namespace drenched::recordedCapture
{

namespace
{
    using Channels = std::vector<std::vector<float>>;

    /** A recording opened for reading, as one file however many it is in. */
    struct Opened
    {
        std::unique_ptr<juce::AudioFormatReader> reader;
        std::optional<AmbisonicFormat> bFormat;
        juce::String name; // what the space is to be called
    };

    /** Opens it, or says why it can't be used. */
    Opened open (const Recording& recording, juce::String& error)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
        juce::StringArray names;

        for (std::size_t n = 0; n < recording.files.size(); ++n)
        {
            const auto& file = recording.files[n];
            readers.emplace_back (recording.bytes.empty() ? formats.createReaderFor (file)
                                                          : formats.createReaderFor (std::make_unique<juce::MemoryInputStream> (recording.bytes[n], false)));
            names.add (file.getFileName());

            if (readers.back() == nullptr || readers.back()->numChannels < 1 || ! (readers.back()->sampleRate > 0.0))
            {
                error = file.getFileName() + " isn't an audio file Drenched can read. Use WAV, AIFF or FLAC.";
                return {};
            }
        }

        if (readers.size() == 1)
        {
            const auto& file = recording.files.front();
            const auto bFormat = channelLayouts::bFormatOf (file, readers.front()->metadataValues, static_cast<int> (readers.front()->numChannels));
            return { std::move (readers.front()), bFormat, file.getFileNameWithoutExtension() };
        }

        const auto tracks = splitFiles::tracksOf (names, error);

        if (! tracks.has_value())
            return {};

        std::vector<std::unique_ptr<juce::AudioFormatReader>> inOrder;
        const auto channelsOf = [] (unsigned int count) { return juce::String (count) + (count == 1 ? " channel" : " channels"); };
        juce::uint32 channels = 0;

        for (const auto& track : tracks->files)
        {
            const auto& reader = *readers[track.file];
            const auto& first = *readers[tracks->files.front().file];
            const auto both = [&] (const juce::String& saysFirst, const juce::String& saysThis)
            {
                return names[static_cast<int> (tracks->files.front().file)] + saysFirst + " and " + names[static_cast<int> (track.file)] + saysThis;
            };

            if (! juce::exactlyEqual (reader.sampleRate, first.sampleRate))
                error = both (" is at " + juce::String (juce::roundToInt (first.sampleRate)) + " Hz", " is at " + juce::String (juce::roundToInt (reader.sampleRate)) + " Hz")
                      + ". The files of one recording have to be at the same sample rate.";
            else if (track.channels > 0 && reader.numChannels != track.channels)
                error = names[static_cast<int> (track.file)] + " has " + channelsOf (reader.numChannels) + ". By its name it should have " + (track.channels == 1 ? "one." : "two.");
            else if (track.channels == 0 && reader.numChannels != first.numChannels)
                error = both (" has " + channelsOf (first.numChannels), " has " + channelsOf (reader.numChannels)) + ", so they aren't one recording.";

            // Inputs recorded together stop together. Two takes would be two rooms' worth of
            // guesses about where the microphones stood.
            else if (const auto difference = static_cast<double> (std::abs (reader.lengthInSamples - first.lengthInSamples)) / reader.sampleRate; difference > 0.1)
                error = both ({}, {}) + " aren't equally long, so they weren't recorded together. Load the files of one take.";

            if (error.isNotEmpty())
                return {};

            channels += reader.numChannels;
        }

        for (const auto& track : tracks->files)
            inOrder.push_back (std::move (readers[track.file]));

        const auto isWhole = channels == 4 || channels == 9 || channels == 16;
        return { splitFiles::join (std::move (inOrder)), isWhole ? tracks->bFormat : std::nullopt, tracks->name.isNotEmpty() ? tracks->name : juce::String ("Recording") };
    }

    /** The channels from `start` on, into the vectors that aren't empty. */
    bool read (juce::AudioFormatReader& reader, std::size_t start, Channels& into)
    {
        std::vector<float*> to;
        std::size_t count = 0;

        for (auto& channel : into)
        {
            to.push_back (channel.empty() ? nullptr : channel.data());
            count = std::max (count, channel.size());
        }

        return reader.read (to.data(), static_cast<int> (to.size()), static_cast<juce::int64> (start), static_cast<int> (count));
    }

    /** The best clap in a recording's first minutes, and the room's answer to it. */
    Channels clapIn (juce::AudioFormatReader& reader, int channels, const std::function<bool (double)>& goOn)
    {
        constexpr double longestSeconds = 180.0, longestRoom = 30.0;
        constexpr juce::int64 mostSamples = 1 << 26; // 256 MB, over all the channels

        const auto length = std::min ({ reader.lengthInSamples, static_cast<juce::int64> (longestSeconds * reader.sampleRate), mostSamples / channels });
        Channels heard (static_cast<std::size_t> (channels), std::vector<float> (static_cast<std::size_t> (std::max<juce::int64> (0, length))));

        if (! goOn (0.0))
            return {};

        if (length > 0 && ! read (reader, 0, heard))
            throw ClapProblem ("This recording can't be read to its end. Copy it from the recorder again.");

        if (! goOn (0.5))
            return {};

        auto clap = extractClap (heard, reader.sampleRate);

        for (auto& channel : clap)
            channel.resize (std::min (channel.size(), static_cast<std::size_t> (longestRoom * reader.sampleRate)));

        return clap;
    }

    float peakOf (const std::vector<float>& x)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (x.data(), static_cast<int> (x.size()));
        return std::max (std::abs (range.getStart()), std::abs (range.getEnd()));
    }

    /** One file's channels for each speaker, or one for both when the loader has a way to
        read that: as true stereo. */
    std::vector<Channels> filesFor (Channels heard, int speakers, bool bFormat)
    {
        const auto microphones = heard.size() / static_cast<std::size_t> (speakers);

        if (speakers == 2 && microphones == 1)
            return { { heard[0], heard[0], heard[1], heard[1] } };

        if (speakers == 2 && microphones == 2)
            return { std::move (heard) };

        std::vector<Channels> files;

        for (int s = 0; s < speakers; ++s)
        {
            const auto first = std::make_move_iterator (heard.begin() + static_cast<std::ptrdiff_t> (microphones) * s);
            Channels file (first, first + static_cast<std::ptrdiff_t> (microphones));

            // Four channels would be taken for true stereo, so these go around an empty centre.
            if (microphones == 4 && ! bFormat)
                file.insert (file.begin() + 2, std::vector<float> (file[0].size()));

            files.push_back (std::move (file));
        }

        return files;
    }

    juce::File save (const std::vector<Channels>& files, double rate, const juce::File& folder, const juce::String& name, std::optional<AmbisonicFormat> bFormat)
    {
        if (files.size() == 1)
            return DrenchedProcessor::writeCapture (files[0], rate, folder, name, {}, bFormat);

        // Named alike, date and all, so that they are found to belong together.
        const auto named = DrenchedProcessor::captureName (name);
        std::vector<FileBytes> pair;

        for (std::size_t side = 0; side < 2; ++side)
            pair.push_back ({ named + (side == 0 ? " L.wav" : " R.wav"), DrenchedProcessor::waveFile (files[side], rate, {}, bFormat) });

        juce::String error;
        return DrenchedProcessor::keepImportedFiles (folder, pair, error);
    }
}

juce::String Recording::inWords() const
{
    juce::StringArray names;

    for (const auto& file : files)
        names.add (file.getFileName());

    return splitFiles::inSentence (names);
}

juce::File saveSweep (const SweepFile& sweep, const juce::File& folder, juce::String& error)
{
    const auto signal = sweepFileSignal (sweep);
    juce::MemoryBlock data;

    {
        // 16 bits, which every phone and player takes.
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (data, false);
        const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                             .withSampleRate (SweepFile::sampleRate)
                                                             .withNumChannels (sweep.speakers)
                                                             .withBitsPerSample (16));
        std::vector<const float*> pointers;

        for (const auto& channel : signal)
            pointers.push_back (channel.data());

        if (writer == nullptr || ! writer->writeFromFloatArrays (pointers.data(), sweep.speakers, static_cast<int> (signal[0].size())))
        {
            error = "There isn't enough memory to save the sweep.";
            return {};
        }
    }

    return DrenchedProcessor::keepImportedFile (folder, "Drenched sweep " + juce::String (juce::roundToInt (sweep.sweepSeconds)) + " s - ring-out "
                                                            + juce::String (juce::roundToInt (sweep.tailSeconds)) + " s - "
                                                            + (sweep.speakers == 2 ? "left then right" : "one speaker") + ".wav",
                                                data, error);
}

Result workOut (const Recording& recording, bool clap, const juce::File& folder,
                const std::function<bool (double progress)>& goOn)
{
    constexpr int mostChannels = 64;
    Result result;
    const auto opened = open (recording, result.error);
    const auto& reader = opened.reader;
    const auto& bFormat = opened.bFormat;

    if (reader == nullptr)
        return result;

    if (clap && ! (reader->sampleRate >= 8000.0 && reader->sampleRate <= 384000.0))
    {
        result.error = "Drenched can't use a recording at this sample rate. Record at 48 kHz.";
        return result;
    }

    const auto channels = static_cast<int> (std::min (reader->numChannels, static_cast<unsigned int> (mostChannels)));
    auto rate = reader->sampleRate;
    auto speakers = 1;
    Channels heard;

    try
    {
        if (clap)
        {
            heard = clapIn (*reader, channels, goOn);

            // An input with nothing plugged in would leave its side of the room silent.
            auto loudest = 0.0f;

            for (const auto& channel : heard)
                loudest = std::max (loudest, peakOf (channel));

            if (! bFormat.has_value())
                std::erase_if (heard, [&] (const auto& channel) { return peakOf (channel) < 0.01f * loudest; });
        }
        else
        {
            SweepRecording sweep;
            sweep.sampleRate = rate;
            sweep.channels = static_cast<std::size_t> (channels);
            sweep.length = static_cast<std::size_t> (std::max<juce::int64> (0, reader->lengthInSamples));
            sweep.together = bFormat.has_value();
            sweep.read = [&reader] (std::size_t start, Channels& into) { return read (*reader, start, into); };

            auto response = extractSweep (sweep, goOn);
            heard = std::move (response.channels);
            rate = SweepFile::sampleRate;
            speakers = std::max (1, response.speakers);
            result.remark = response.remark;
        }
    }
    catch (const SweepProblem& problem)
    {
        result.error = problem.what();
    }
    catch (const ClapProblem& problem)
    {
        result.error = problem.what();
    }

    if (heard.empty())
        return result;

    const auto files = filesFor (std::move (heard), speakers, bFormat.has_value());

    if (const auto count = static_cast<int> (files[0].size()); count > 2 && count != 4 && ! bFormat.has_value() && channelLayouts::fileLayout ({}, count).empty())
    {
        result.error = "Drenched can't tell where " + juce::String (count) + " microphones stood. Load a recording with up to eight, or with ten or twelve.";
        return result;
    }

    result.file = save (files, rate, folder, opened.name.substring (0, 80), bFormat);

    if (result.file == juce::File())
        result.error = "The space couldn't be saved in " + folder.getFullPathName() + ". Is the disk full?";

    return result;
}

} // namespace drenched::recordedCapture
