#include "OwnFiles.h"

#include "RecordingCache.h"
#include "SplitFiles.h"

#include <drenched/RecordedResponse.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <set>

namespace drenched::ownFiles
{

juce::String idOf (const juce::File& file)
{
    return juce::String::toHexString (file.getFullPathName().hashCode64());
}

Listing list (const std::vector<Folder>& folders, const std::atomic<bool>& stop)
{
    Listing out;
    std::set<juce::String> known;
    int lookedAt = 0;
    size_t gathered = 0;

    for (const auto& [folder, label] : folders)
    {
        if (! folder.isDirectory())
            continue;

        std::vector<juce::File> files;

        for (const auto& item : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles))
        {
            if (stop.load())
                return out;

            if (++lookedAt > mostLookedAt || gathered + files.size() >= static_cast<size_t> (mostGathered))
            {
                out.more = true;
                break;
            }

            const auto file = item.getFile();

            // macOS leaves a "._" file beside each one on disks of other kinds.
            if (item.isHidden() || file.getFileName().startsWithChar ('.')
                || ! file.hasFileExtension ("wav;wave;amb;aif;aiff;flac;sofa")
                || ! known.insert (file.getFullPathName()).second)
                continue;

            files.push_back (file);
        }

        gathered += files.size();
        std::vector<Entry> found;

        for (const auto& file : splitFiles::gather (files))
        {
            const auto inside = file.getParentDirectory() == folder
                                  ? juce::String()
                                  : file.getParentDirectory().getRelativePathFrom (folder).replaceCharacter ('\\', '/');
            found.push_back ({ file, splitFiles::labelOf (file), inside.isEmpty() ? label : label + "/" + inside });
        }

        if (stop.load())
            return out;

        std::sort (found.begin(), found.end(), [] (const Entry& a, const Entry& b)
        {
            const auto groups = a.group.compareNatural (b.group);
            return groups != 0 ? groups < 0 : a.name.compareNatural (b.name) < 0;
        });

        if (const auto room = static_cast<size_t> (mostListed) - out.files.size(); found.size() > room)
        {
            found.resize (room);
            out.more = true;
        }

        out.files.insert (out.files.end(), found.begin(), found.end());

        if (out.more)
            break;
    }

    return out;
}

namespace
{
    constexpr double mostMeasured = 12.0; // seconds
    constexpr size_t mostRemembered = 20000;

    Details measure (const juce::File& file)
    {
        if (file.hasFileExtension ("sofa"))
            return { 0.0f, "SOFA" };

        juce::String error;
        const auto opened = splitFiles::open (file, error);
        const auto& reader = opened.reader;

        if (reader == nullptr || reader->numChannels == 0 || ! (reader->sampleRate > 0.0) || reader->lengthInSamples <= 0)
            return {};

        const auto channels = static_cast<int> (reader->numChannels);
        const auto ambisonic = opened.bFormat.has_value();
        const auto trueStereo = channels == 4 && ! ambisonic && opened.speakers.empty();
        Details details;
        details.kind = ambisonic             ? juce::String ("B-format")
                       : channels == 1       ? juce::String ("Mono")
                       : channels == 2       ? juce::String ("Stereo")
                       : trueStereo          ? juce::String ("True stereo")
                       : opened.sources == 2 ? juce::String ("True surround")
                                             : juce::String (channels) + " channels";

        // Too short to have a decay, or made for something else than sound.
        const auto length = static_cast<int> (std::min (static_cast<double> (reader->lengthInSamples), mostMeasured * std::min (reader->sampleRate, 384000.0)));

        if (length < 1024 || channels > 64)
            return details;

        // A B-format file's first channel hears every direction; of a surround file, the front
        // pair. With a source on each side, that is how they heard the left one.
        const auto heard = ambisonic ? 1 : trueStereo ? 4 : std::min (channels, 2);
        juce::AudioBuffer<float> sound (heard, length);

        if (! reader->read (&sound, 0, length, 0, true, true))
            return details;

        std::array<std::vector<float>, 4> paths;

        for (int c = 0; c < heard; ++c)
            paths[static_cast<size_t> (c)].assign (sound.getReadPointer (c), sound.getReadPointer (c) + length);

        for (auto& path : paths)
            for (auto& x : path)
                if (! std::isfinite (x))
                    x = 0.0f;

        const auto bands = measureDecay (paths, reader->sampleRate);
        const auto seconds = 0.5f * (bands[3] + bands[4]); // as decayOf() in engine.js
        details.decaySeconds = std::isfinite (seconds) && seconds > 0.0f ? seconds : 0.0f;
        return details;
    }
}

Details detailsOf (const juce::File& file)
{
    static std::mutex mutex;
    static std::map<juce::String, Details> known;
    const auto key = RecordingCache::keyOf (file);

    {
        const std::lock_guard lock (mutex);

        if (const auto found = known.find (key); found != known.end())
            return found->second;
    }

    Details details;

    try
    {
        details = measure (file);
    }
    catch (const std::exception&)
    {
        return details; // out of memory: perhaps not the next time
    }

    const std::lock_guard lock (mutex);

    if (known.size() >= mostRemembered)
        known.clear();

    known[key] = details;
    return details;
}

} // namespace drenched::ownFiles
