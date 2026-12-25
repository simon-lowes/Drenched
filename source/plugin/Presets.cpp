#include "Presets.h"

#include "MovedFiles.h"
#include "Parameters.h"
#include "Settings.h"
#include "SplitFiles.h"
#include "WholeFile.h"

#include <algorithm>
#include <vector>

namespace drenched::presets
{

namespace
{
    const juce::Identifier outer { "DrenchedPreset" };
    const juce::Identifier formatID { "format" };
    const juce::Identifier minReaderID { "minReader" };

    // More than any rig needs, and few enough that a file nesting every one of them inside
    // the last can't exhaust the stack of the code that reads it.
    constexpr int mostElements = 2000;

    // Most systems take 255 bytes in a file name, and a character can be four. This leaves
    // room for an ending.
    constexpr size_t mostNameBytes = 200;

    /** Names Windows keeps for devices, with any extension. */
    bool isDeviceName (const juce::String& name)
    {
        const auto stem = name.upToFirstOccurrenceOf (".", false, false).trim().toUpperCase();

        if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL")
            return true;

        return stem.length() == 4 && (stem.startsWith ("COM") || stem.startsWith ("LPT")) && juce::String::fromUTF8 ("0123456789\xc2\xb9\xc2\xb2\xc2\xb3").containsChar (stem[3]); // superscript 1 to 3 count too
    }

    /** Whether some system refuses the character in a file's name. */
    bool isRefused (juce::juce_wchar character)
    {
        return character < 32 || character == 127 || juce::String ("\\/:*?\"<>|").containsChar (character);
    }

    /** Whether a name from someone else is only that, for a file in the folder it is looked
        for in: not a path, a device, a hidden file or somebody's home folder. */
    bool isPlainName (const juce::String& name)
    {
        if (name.isEmpty() || name != splitFiles::clipped (name) || name.startsWithChar ('.') || name.startsWithChar ('~') || isDeviceName (name))
            return false;

        for (auto c = name.getCharPointer(); ! c.isEmpty(); ++c)
            if (isRefused (*c))
                return false;

        return true;
    }

    juce::File fileFor (const juce::File& folder, const juce::String& name)
    {
        return folder.getChildFile (usableName (name) + extension);
    }

    bool playsOwnFile (const juce::ValueTree& settings)
    {
        return settings.getProperty (SceneIDs::spaceId).toString() == "user";
    }

    /** The size of the file the settings play, or 0 if they were saved without it. */
    juce::int64 bytesOf (const juce::ValueTree& settings)
    {
        return static_cast<juce::int64> (settings.getProperty (SceneIDs::irBytes, 0));
    }

    /** The file the settings name, if it is there and may be looked at (see movedFiles::mayOpen). */
    juce::File namedFile (const juce::ValueTree& settings)
    {
        const auto path = settings.getProperty (SceneIDs::irPath).toString();

        if (! juce::File::isAbsolutePath (path) || ! movedFiles::mayOpen (path, settings::loadTrustedShares()))
            return {};

        const juce::File file (path);
        return movedFiles::isFile (file, bytesOf (settings)) ? file : juce::File();
    }

    /** The copy a preset in folder says it has, or {}. Only a plain name is looked for, so a
        preset from someone else can't name a file anywhere but among the copies, and one of
        another size is a copy some other preset has under that name. */
    juce::File copyNamed (const juce::File& folder, const juce::ValueTree& settings)
    {
        const auto name = settings.getProperty (SceneIDs::irCopy).toString();
        const auto parts = splitFiles::namesOf (name);

        if (! isPlainName (name) || ! std::all_of (parts.begin(), parts.end(), isPlainName))
            return {};

        const auto file = folder.getChildFile (copies).getChildFile (name);
        return movedFiles::isFile (file, bytesOf (settings)) ? file : juce::File();
    }

    /** Keeps a copy of source in folder, or finds the one already there, and returns its name;
        {} if it can't be written. A file that isn't the same is never written over. The files
        of a set (see SplitFiles.h) are kept under one name. */
    juce::String keepCopy (const juce::File& source, const juce::File& folder)
    {
        if (! folder.createDirectory())
            return {};

        const auto files = splitFiles::filesAt (source);
        const auto isSet = files.size() > 1;
        const auto stem = usableName (splitFiles::nameOf (source));

        for (int number = 1; number <= mostListed; ++number)
        {
            const auto numbered = number > 1 ? stem + " " + juce::String (number) : stem;
            const auto name = isSet ? splitFiles::renamed (source.getFileName(), numbered) : numbered + source.getFileExtension();

            if (name.isEmpty())
                return {};

            const auto copy = folder.getChildFile (name);
            const auto parts = isSet ? splitFiles::filesOf (copy) : std::vector<juce::File> { copy };
            std::vector<size_t> toWrite;
            auto taken = isSet && copy.exists();

            for (size_t n = 0; n < parts.size() && ! taken; ++n)
            {
                if (! parts[n].exists())
                    toWrite.push_back (n);
                else
                    taken = parts[n] != files[n] && ! (parts[n].existsAsFile() && parts[n].getSize() == files[n].getSize() && parts[n].hasIdenticalContentTo (files[n]));
            }

            if (taken)
                continue;

            for (size_t w = 0; w < toWrite.size(); ++w)
            {
                if (wholeFile::copy (files[toWrite[w]], parts[toWrite[w]]))
                    continue;

                // Not half of a set.
                for (size_t written = 0; written < w; ++written)
                    parts[toWrite[written]].deleteFile();

                return {};
            }

            return name;
        }

        return {};
    }
}

juce::String usableName (const juce::String& wanted)
{
    juce::String name;

    for (auto c = wanted.getCharPointer(); ! c.isEmpty(); ++c)
    {
        const auto character = *c;
        name += isRefused (character) ? juce::juce_wchar ('-') : character;
    }

    name = name.trim().substring (0, longestName);

    while (name.getNumBytesAsUTF8() > mostNameBytes)
        name = name.dropLastCharacters (1);

    // A leading dot hides a file, a leading ~ is somebody's home folder, and Windows drops
    // dots and spaces from the end.
    name = name.trimCharactersAtStart (". ~").trimCharactersAtEnd (". ");

    if (name.isEmpty())
        return "Preset";

    // Whatever follows the first dot, it's what comes before it that names the device.
    if (isDeviceName (name))
        return name.upToFirstOccurrenceOf (".", false, false).trimEnd() + " preset" + name.fromFirstOccurrenceOf (".", true, false);

    return name;
}

juce::Array<juce::File> all (const juce::File& folder)
{
    juce::Array<juce::File> files;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, juce::String ("*") + extension, juce::File::findFiles | juce::File::ignoreHiddenFiles))
    {
        files.add (entry.getFile());

        if (files.size() >= mostListed)
            break;
    }

    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0;
    });

    return files;
}

namespace
{
juce::File findIn (const juce::Array<juce::File>& files, const juce::String& name)
{
    juce::File other;

    for (const auto& file : files)
    {
        if (file.getFileNameWithoutExtension() == name)
            return file;

        if (file.getFileNameWithoutExtension().equalsIgnoreCase (name))
            other = file;
    }

    return other;
}
}

juce::File find (const juce::File& folder, const juce::String& name)
{
    return findIn (all (folder), name);
}

namespace
{
/** The settings in a preset file's text, as they were saved, or invalid with why in problem. */
juce::ValueTree parse (const juce::String& text, juce::String& problem)
{
    problem = "This preset can't be read. Its file may be damaged.";

    // Drenched writes no document type or entities, which can name other files on the
    // computer or grow without end.
    if (text.contains ("<!"))
        return {};

    int elements = 0;

    for (auto c = text.getCharPointer(); ! c.isEmpty(); ++c)
        if (*c == '<' && ++elements > mostElements * 2)
            return {};

    const auto xml = juce::parseXML (text);

    if (xml == nullptr || ! xml->hasTagName (outer.toString()))
        return {};

    const auto tree = juce::ValueTree::fromXml (*xml);

    if (static_cast<int> (tree.getProperty (minReaderID, 1)) > format)
    {
        problem = "This preset needs a newer Drenched.";
        return {};
    }

    const auto settings = tree.getChildWithName (SceneIDs::scene);

    if (! settings.isValid() || settings.getProperty (SceneIDs::spaceId).toString().isEmpty())
        return {};

    // No setting is as long as this, and a path of a million folders takes minutes to look for.
    for (int i = 0; i < settings.getNumProperties(); ++i)
        if (settings.getProperty (settings.getPropertyName (i)).toString().length() > movedFiles::longestPath)
            return {};

    problem = {};
    return settings.createCopy();
}

/** A name for a new preset that no other has: numbered if it is taken. If one of those that
    have it holds just this text, that one is given in same, and its name returned. */
juce::String freeName (const juce::File& folder, const juce::String& name, const juce::String& text = {}, juce::File* same = nullptr)
{
    const auto files = all (folder);
    const auto wanted = usableName (name);
    auto free = wanted;

    for (int number = 2;; ++number)
    {
        const auto taken = findIn (files, free);

        if (taken == juce::File())
            return free;

        if (same != nullptr && taken.getSize() <= largestFile && taken.loadFileAsString() == text)
        {
            *same = taken;
            return free;
        }

        const auto suffix = " " + juce::String (number);
        auto stem = wanted.substring (0, longestName - suffix.length());

        while (stem.getNumBytesAsUTF8() + suffix.getNumBytesAsUTF8() > mostNameBytes)
            stem = stem.dropLastCharacters (1);

        free = stem.trimEnd() + suffix;
    }
}
}

juce::ValueTree read (const juce::File& file, juce::String& problem)
{
    if (! file.existsAsFile() || file.getSize() > largestFile)
    {
        problem = "This preset can't be read. Its file may be damaged.";
        return {};
    }

    auto found = parse (file.loadFileAsString(), problem);

    if (found.isValid() && playsOwnFile (found))
        if (const auto copy = copyNamed (file.getParentDirectory(), found); copy != juce::File())
            if (const auto named = namedFile (found); named == juce::File() || splitFiles::bytesOf (named) != splitFiles::bytesOf (copy))
                found.setProperty (SceneIDs::irPath, copy.getFullPathName(), nullptr);

    return found;
}

juce::File saveNew (const juce::File& folder, const juce::String& name, const juce::ValueTree& settings)
{
    const auto file = fileFor (folder, freeName (folder, name));

    // Something else may have the name, such as a folder; it is never written over.
    if (file.exists() || ! folder.createDirectory() || ! write (file, settings))
        return {};

    return file;
}

juce::File add (const juce::File& folder, const juce::String& name, const juce::String& text, juce::String& problem)
{
    if (static_cast<juce::int64> (text.getNumBytesAsUTF8()) > largestFile)
    {
        problem = "This preset can't be read. Its file may be damaged.";
        return {};
    }

    if (! parse (text, problem).isValid())
        return {};

    juce::File same;
    const auto file = fileFor (folder, freeName (folder, name, text, &same));

    // Dropped twice, or from the folder itself.
    if (same != juce::File())
        return same;

    if (file.exists() || ! folder.createDirectory() || ! wholeFile::write (file, text))
    {
        problem = "The preset couldn't be added. Check there is room on the disk, and that Drenched may write to " + folder.getFullPathName() + ".";
        return {};
    }

    return file;
}

bool write (const juce::File& file, const juce::ValueTree& settings)
{
    juce::ValueTree tree (outer);
    tree.setProperty (formatID, format, nullptr);
    tree.setProperty (minReaderID, 1, nullptr);
    auto kept = settings.createCopy();
    kept.removeProperty (SceneIDs::irCopy, nullptr);

    if (playsOwnFile (kept))
    {
        if (const auto source = namedFile (kept); source != juce::File())
        {
            kept.setProperty (SceneIDs::irBytes, splitFiles::bytesOf (source), nullptr);

            if (const auto name = keepCopy (source, file.getSiblingFile (copies)); name.isNotEmpty())
                kept.setProperty (SceneIDs::irCopy, name, nullptr);
        }
    }

    tree.appendChild (kept, nullptr);

    const auto xml = tree.createXml();

    if (xml == nullptr)
        return false;

    return wholeFile::write (file, xml->toString());
}

bool lacksCopy (const juce::File& file)
{
    juce::String problem;
    const auto settings = read (file, problem);
    return settings.isValid() && playsOwnFile (settings) && copyNamed (file.getParentDirectory(), settings) == juce::File();
}

juce::File rename (const juce::File& folder, const juce::String& from, const juce::String& to, juce::String& problem)
{
    problem = "That preset is no longer there.";
    const auto file = find (folder, from);

    if (file == juce::File())
        return {};

    const auto target = fileFor (folder, to);
    const auto name = target.getFileNameWithoutExtension();

    if (target.getFullPathName() == file.getFullPathName())
    {
        problem = {};
        return file;
    }

    for (const auto& other : all (folder))
    {
        if (other != file && other.getFileNameWithoutExtension().equalsIgnoreCase (name))
        {
            problem = "There is already a preset called " + other.getFileNameWithoutExtension() + ".";
            return {};
        }
    }

    problem = "The preset couldn't be renamed.";

    // Moving a file first deletes what is there. Where capitals don't count, that is the
    // preset itself when only its capitals change, so it goes by way of another name.
    const auto between = folder.getNonexistentChildFile ("renaming", ".tmp", false);

    if (! file.moveFileTo (between))
        return {};

    if (target.exists() || ! between.moveFileTo (target))
    {
        between.moveFileTo (file);
        return {};
    }

    problem = {};
    return target;
}

bool remove (const juce::File& file)
{
    return file.existsAsFile() && (file.moveToTrash() || file.deleteFile());
}

} // namespace drenched::presets
