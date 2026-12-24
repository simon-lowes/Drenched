#include "OwnFiles.h"

#include <algorithm>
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

    for (const auto& [folder, label] : folders)
    {
        if (! folder.isDirectory())
            continue;

        std::vector<Entry> found;

        for (const auto& item : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::noCycles))
        {
            if (stop.load())
                return out;

            if (++lookedAt > mostLookedAt || out.files.size() + found.size() >= static_cast<size_t> (mostListed))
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

            const auto inside = file.getParentDirectory() == folder
                                  ? juce::String()
                                  : file.getParentDirectory().getRelativePathFrom (folder).replaceCharacter ('\\', '/');
            found.push_back ({ file, inside.isEmpty() ? label : label + "/" + inside });
        }

        std::sort (found.begin(), found.end(), [] (const Entry& a, const Entry& b)
        {
            const auto groups = a.group.compareNatural (b.group);
            return groups != 0 ? groups < 0 : a.file.getFileName().compareNatural (b.file.getFileName()) < 0;
        });

        out.files.insert (out.files.end(), found.begin(), found.end());

        if (out.more)
            break;
    }

    return out;
}

} // namespace drenched::ownFiles
