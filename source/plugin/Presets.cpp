#include "Presets.h"

#include "Parameters.h"

#include <algorithm>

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

    /** Names Windows keeps for devices, with any extension. */
    bool isDeviceName (const juce::String& name)
    {
        const auto stem = name.upToFirstOccurrenceOf (".", false, false).trim().toUpperCase();

        if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL")
            return true;

        return stem.length() == 4 && (stem.startsWith ("COM") || stem.startsWith ("LPT")) && juce::String::fromUTF8 ("0123456789\xc2\xb9\xc2\xb2\xc2\xb3").containsChar (stem[3]); // superscript 1 to 3 count too
    }

    juce::File fileFor (const juce::File& folder, const juce::String& name)
    {
        return folder.getChildFile (usableName (name) + extension);
    }
}

juce::String usableName (const juce::String& wanted)
{
    juce::String name;

    for (auto c = wanted.getCharPointer(); ! c.isEmpty(); ++c)
    {
        const auto character = *c;
        const auto refused = character < 32 || character == 127 || juce::String ("\\/:*?\"<>|").containsChar (character);
        name += refused ? juce::juce_wchar ('-') : character;
    }

    name = name.trim().substring (0, longestName);

    // Most systems take 255 bytes in a file name; a character can be four.
    while (name.getNumBytesAsUTF8() > 200)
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

juce::File find (const juce::File& folder, const juce::String& name)
{
    juce::File other;

    for (const auto& file : all (folder))
    {
        if (file.getFileNameWithoutExtension() == name)
            return file;

        if (file.getFileNameWithoutExtension().equalsIgnoreCase (name))
            other = file;
    }

    return other;
}

juce::ValueTree read (const juce::File& file, juce::String& problem)
{
    problem = "This preset can't be read. Its file may be damaged.";

    if (! file.existsAsFile() || file.getSize() > largestFile)
        return {};

    const auto text = file.loadFileAsString();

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

    problem = {};
    return settings.createCopy();
}

juce::File saveNew (const juce::File& folder, const juce::String& name, const juce::ValueTree& settings)
{
    const auto wanted = usableName (name);
    auto free = wanted;

    for (int number = 2; find (folder, free) != juce::File(); ++number)
    {
        const auto suffix = " " + juce::String (number);
        free = wanted.substring (0, longestName - suffix.length()).trimEnd() + suffix;
    }

    const auto file = fileFor (folder, free);

    // Something else may have the name, such as a folder; it is never written over.
    if (file.exists() || ! folder.createDirectory() || ! write (file, settings))
        return {};

    return file;
}

bool write (const juce::File& file, const juce::ValueTree& settings)
{
    juce::ValueTree tree (outer);
    tree.setProperty (formatID, format, nullptr);
    tree.setProperty (minReaderID, 1, nullptr);
    tree.appendChild (settings.createCopy(), nullptr);

    const auto xml = tree.createXml();

    if (xml == nullptr)
        return false;

    const auto text = xml->toString();
    return file.replaceWithData (text.toRawUTF8(), text.getNumBytesAsUTF8());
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
