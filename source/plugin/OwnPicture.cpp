#include "OwnPicture.h"

#include "MovedFiles.h"
#include "SplitFiles.h"

#include <algorithm>
#include <vector>

namespace drenched::ownPicture
{

namespace
{
    constexpr auto pictures = "jpg;jpeg;png;gif"; // the first of these is taken when there are several
    constexpr auto impulseResponses = "wav;wave;amb;aif;aiff;flac;sofa";
    constexpr int mostLookedAt = 20000; // files of any kind

    juce::String nameOf (const juce::File& picture)
    {
        return picture.getFileName().upToLastOccurrenceOf (".", false, false);
    }

    int order (const juce::File& picture)
    {
        const auto kinds = juce::StringArray::fromTokens (pictures, ";", "");
        return kinds.indexOf (picture.getFileName().fromLastOccurrenceOf (".", false, false), true);
    }

    /** Whether a name begins with another as a word or words of it: "Hall far" and "Hall2" with
        "Hall", but not "Hallway". */
    bool beginsWith (const juce::String& name, const juce::String& start)
    {
        using Char = juce::CharacterFunctions;

        if (start.isEmpty() || name.length() <= start.length() || ! name.startsWithIgnoreCase (start))
            return false;

        const auto next = name[start.length()], last = start.getLastCharacter();
        return ! Char::isLetterOrDigit (next) || (Char::isDigit (next) && ! Char::isDigit (last));
    }

    /** Folders people keep all sorts in. */
    bool holdsAllSorts (const juce::File& folder)
    {
        using File = juce::File;

        for (const auto place : { File::userHomeDirectory, File::userDocumentsDirectory, File::userDesktopDirectory,
                                  File::userMusicDirectory, File::userMoviesDirectory, File::userPicturesDirectory, File::tempDirectory })
            if (folder == File::getSpecialLocation (place))
                return true;

        return folder == File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads")
            || folder == folder.getParentDirectory(); // a disk's root
    }

    struct Listed
    {
        std::vector<juce::File> pictures, impulseResponses;
        bool all = true;
    };

    Listed list (const juce::File& folder)
    {
        Listed out;
        int lookedAt = 0;

        for (const auto& item : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFiles))
        {
            if (++lookedAt > mostLookedAt)
            {
                out.all = false;
                break;
            }

            const auto file = item.getFile();

            // macOS leaves a "._" file beside each one on disks of other kinds.
            if (item.isHidden() || file.getFileName().startsWithChar ('.'))
                continue;

            if (file.hasFileExtension (pictures))
                out.pictures.push_back (file);
            else if (file.hasFileExtension (impulseResponses))
                out.impulseResponses.push_back (file);
        }

        // In an order that is the same on every computer.
        std::sort (out.pictures.begin(), out.pictures.end(), [] (const juce::File& a, const juce::File& b)
        {
            const auto names = nameOf (a).compareNatural (nameOf (b));
            return names != 0 ? names < 0 : order (a) < order (b);
        });

        return out;
    }

    /** The pictures of its own name: one, or more if it has been given a .jpg and a .png. */
    std::vector<juce::File> ownOnes (const Listed& listed, const juce::String& name)
    {
        std::vector<juce::File> out;

        for (const auto& picture : listed.pictures)
            if (nameOf (picture).equalsIgnoreCase (name))
                out.push_back (picture);

        std::stable_sort (out.begin(), out.end(), [] (const juce::File& a, const juce::File& b) { return order (a) < order (b); });
        return out;
    }

    /** To the bin, and never deleted for good: Windows does that to a file on a drive with no
        bin, such as one on the network, without a word. */
    bool intoBin (const juce::File& file, juce::String& why)
    {
       #if JUCE_WINDOWS
        const auto hasBin = file.isOnHardDisk();
       #else
        constexpr auto hasBin = true;
       #endif

        if (hasBin && file.moveToTrash() && ! file.exists())
            return true;

        why = file.getFileName() + " couldn't be put in the bin, so it was left where it is, in " + file.getParentDirectory().getFullPathName() + ".";
        return false;
    }
}

Found find (const juce::File& impulseResponse, const juce::Array<juce::File>& ofAllSorts)
{
    const auto folder = impulseResponse.getParentDirectory();

    if (impulseResponse == juce::File() || ! folder.isDirectory())
        return {};

    const auto name = splitFiles::nameOf (impulseResponse);
    const auto listed = list (folder);

    for (const auto& picture : ownOnes (listed, name))
        if (movedFiles::isOrdinaryFile (picture))
            return { picture, true };

    juce::File nearest;

    for (const auto& picture : listed.pictures)
        if (beginsWith (name, nameOf (picture)) && nameOf (picture).length() > nameOf (nearest).length() && movedFiles::isOrdinaryFile (picture))
            nearest = picture;

    if (nearest != juce::File())
        return { nearest, false };

    if (! listed.all || listed.pictures.size() != 1 || ofAllSorts.contains (folder) || holdsAllSorts (folder))
        return {};

    const auto& only = listed.pictures.front();
    const auto its = splitFiles::filesAt (impulseResponse); // a set's own files are no other's

    const auto anothers = std::any_of (listed.impulseResponses.begin(), listed.impulseResponses.end(), [&only, &its] (const juce::File& file)
    {
        const auto theirs = file.getFileNameWithoutExtension();
        return std::find (its.begin(), its.end(), file) == its.end()
            && (theirs.equalsIgnoreCase (nameOf (only)) || beginsWith (theirs, nameOf (only)));
    });

    return anothers || ! movedFiles::isOrdinaryFile (only) ? Found() : Found { only, false };
}

bool keep (const juce::File& impulseResponse, const juce::MemoryBlock& jpeg, juce::String& why)
{
    const auto folder = impulseResponse.getParentDirectory();
    const auto name = splitFiles::nameOf (impulseResponse);
    // Put together by hand: getChildFile takes a name that begins with ~ for somebody's home folder.
    const juce::File picture (juce::File::addTrailingSeparator (folder.getFullPathName()) + name + ".jpg");
    const juce::TemporaryFile written (picture, juce::TemporaryFile::useHiddenFile);

    // Whole first, so that a full disk costs nobody the picture they had.
    if (! folder.isDirectory() || ! written.getFile().replaceWithData (jpeg.getData(), jpeg.getSize()))
    {
        why = "The picture couldn't be saved in " + folder.getFullPathName() + ". Is the disk full, or the folder one that can't be changed?";
        return false;
    }

    for (const auto& earlier : ownOnes (list (folder), name))
        if (! intoBin (earlier, why))
            return false;

    // Moving a file onto another deletes that, whatever it is.
    if (! picture.exists() && ! picture.isSymbolicLink() && written.getFile().moveFileTo (picture))
        return true;

    why = "The picture couldn't be saved as " + picture.getFullPathName() + ".";
    return false;
}

bool remove (const juce::File& impulseResponse, juce::String& why)
{
    for (const auto& picture : ownOnes (list (impulseResponse.getParentDirectory()), splitFiles::nameOf (impulseResponse)))
        if (! intoBin (picture, why))
            return false;

    return true;
}

} // namespace drenched::ownPicture
