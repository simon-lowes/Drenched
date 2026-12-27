#pragma once

#include "DrySounds.h"
#include "MovedFiles.h"
#include "StartingPreset.h"

#include <juce_data_structures/juce_data_structures.h>

namespace drenched
{

/** Per-user settings that outlive a session: the default look (skin) a new instance opens
    with, and the folder impulse responses were last loaded from. Stored as a small XML file in the user's application data folder. */
namespace settings
{
    inline juce::PropertiesFile::Options options()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Drenched";
        o.filenameSuffix = "settings";
        o.folderName = "Drenched";
        o.osxLibrarySubFolder = "Application Support";
        o.commonToAllUsers = false;
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        return o;
    }

    inline constexpr auto defaultSkin = "aperture";

    inline juce::String loadDefaultSkin()
    {
        juce::PropertiesFile file (options());
        return file.getValue ("skin", defaultSkin);
    }

    inline void saveDefaultSkin (const juce::String& skin)
    {
        juce::PropertiesFile file (options());
        file.setValue ("skin", skin);
        file.saveIfNeeded();
    }

    /** Whether the tips (the tour the interface offers the first time it opens) have been
        seen on this computer, so they are offered once. */
    inline bool loadTipsSeen()
    {
        juce::PropertiesFile file (options());
        return file.getBoolValue ("tipsSeen", false);
    }

    inline void saveTipsSeen()
    {
        juce::PropertiesFile file (options());
        file.setValue ("tipsSeen", true);
        file.saveIfNeeded();
    }

    /** The most help tags the person can hide one at a time (there are far fewer controls). */
    constexpr int maxHiddenTips = 400;

    /** A help catalogue key, such as "wet" or "act:freeze": short, and only letters, digits and
        ':', '_' or '-', so nothing else can reach the settings file. */
    inline bool isTipKey (const juce::String& key)
    {
        return key.isNotEmpty() && key.length() <= 48
            && key.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:_-");
    }

    /** The most spaces the person can star. */
    constexpr int maxFavourites = 1000;

    /** A shipped or downloaded space's id: the only thing kept of a starred one. */
    inline bool isSpaceId (const juce::String& id)
    {
        return id.isNotEmpty() && id.length() <= 64 && id.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789-");
    }

    inline juce::StringArray loadFavourites (juce::PropertiesFile& file)
    {
        juce::StringArray ids;

        for (const auto& id : juce::StringArray::fromLines (file.getValue ("favourites")))
            if (isSpaceId (id) && ids.size() < maxFavourites)
                ids.addIfNotAlreadyThere (id);

        return ids;
    }

    /** Stars a space or takes its star off, leaving every other star as it is. */
    inline void keepFavourite (juce::PropertiesFile& file, const juce::String& id, bool on)
    {
        auto ids = loadFavourites (file);
        ids.removeString (id);

        if (on && isSpaceId (id) && ids.size() < maxFavourites)
            ids.add (id);

        file.setValue ("favourites", ids.joinIntoString ("\n"));
    }

    /** The most spaces remembered as used lately. */
    constexpr int maxRecent = 20;

    /** The spaces used lately on this computer, by id, the latest first (PageMessages::noticeUse
        says when one counts as used). */
    inline juce::StringArray loadRecent (juce::PropertiesFile& file)
    {
        juce::StringArray ids;

        for (const auto& id : juce::StringArray::fromLines (file.getValue ("recentSpaces")))
            if (isSpaceId (id) && ids.size() < maxRecent)
                ids.addIfNotAlreadyThere (id);

        return ids;
    }

    /** Puts a space at the head of them. */
    inline void keepRecent (juce::PropertiesFile& file, const juce::String& id)
    {
        auto ids = loadRecent (file);
        ids.removeString (id);

        if (isSpaceId (id))
            ids.insert (0, id);

        ids.removeRange (maxRecent, ids.size());
        file.setValue ("recentSpaces", ids.joinIntoString ("\n"));
    }

    inline juce::StringArray loadRecent()
    {
        juce::PropertiesFile file (options());
        return loadRecent (file);
    }

    inline void saveRecent (const juce::String& id)
    {
        juce::PropertiesFile file (options());
        keepRecent (file, id);
        file.saveIfNeeded();
    }

    /** The interface's own preferences, kept per computer and never in a session: whether the
        help tags show beside a control (helpTags, on by default), and the tags the person hid one
        at a time (hiddenTips, the catalogue keys, none by default), the ids of the spaces they
        starred (favourites), the dry sound they hear spaces with (sound, one of
        drySounds::ids), and how far they have read What's new (news, the number of its
        latest entry then, 0 if never). The page gets them in its initialisation data as an object and sends
        the ones it changes (the prefs event). */
    inline juce::var loadPrefs()
    {
        juce::PropertiesFile file (options());
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("helpTags", file.getBoolValue ("helpTags", true));

        juce::Array<juce::var> hidden;

        for (auto& key : juce::StringArray::fromLines (file.getValue ("hiddenTips")))
            if (isTipKey (key) && hidden.size() < maxHiddenTips)
                hidden.addIfNotAlreadyThere (key);

        o->setProperty ("hiddenTips", hidden);

        juce::Array<juce::var> favourites;

        for (const auto& id : loadFavourites (file))
            favourites.add (id);

        o->setProperty ("favourites", favourites);

        const auto sound = file.getValue ("sound");
        o->setProperty ("sound", drySounds::exists (sound) ? sound : juce::String (drySounds::first));
        o->setProperty ("news", juce::jmax (0, file.getIntValue ("news")));
        return juce::var (o.release());
    }

    /** Keeps the preferences the page sent: only the keys loadPrefs() knows, helpTags as a
        boolean, hiddenTips as a list of catalogue keys, the dry sound (sound), how far What's
        new was read (news, which only goes up), and one space
        starred or not (favourite, { id, on }), so two open windows never undo each other's
        stars. */
    inline void savePrefs (const juce::var& prefs)
    {
        if (auto* o = prefs.getDynamicObject())
        {
            juce::PropertiesFile file (options());

            if (o->hasProperty ("helpTags"))
                file.setValue ("helpTags", static_cast<bool> (o->getProperty ("helpTags")));

            if (auto* list = o->getProperty ("hiddenTips").getArray())
            {
                juce::StringArray keys;

                for (auto& k : *list)
                    if (k.isString() && isTipKey (k.toString()) && keys.size() < maxHiddenTips)
                        keys.addIfNotAlreadyThere (k.toString());

                file.setValue ("hiddenTips", keys.joinIntoString ("\n"));
            }

            if (const auto sound = o->getProperty ("sound").toString(); drySounds::exists (sound))
                file.setValue ("sound", sound);

            if (const auto news = static_cast<int> (o->getProperty ("news")); news > file.getIntValue ("news"))
                file.setValue ("news", news);

            const auto favourite = o->getProperty ("favourite");

            if (const auto id = favourite["id"].toString(); isSpaceId (id))
                keepFavourite (file, id, static_cast<bool> (favourite["on"]));

            file.saveIfNeeded();
        }
    }

    /** The preset new instances open with (StartingPreset.h). */
    inline StartingPreset loadStartingPreset()
    {
        juce::PropertiesFile file (options());
        return StartingPreset::fromString (file.getValue ("startingPreset"));
    }

    inline void saveStartingPreset (const StartingPreset& preset)
    {
        juce::PropertiesFile file (options());
        file.setValue ("startingPreset", preset.toString());
        file.saveIfNeeded();
    }

    /** The folder impulse responses were last loaded from, so the file chooser opens there. */
    inline juce::File loadIrFolder()
    {
        juce::PropertiesFile file (options());
        const juce::File folder (file.getValue ("irFolder"));
        return folder.isDirectory() ? folder : juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    }

    inline void saveIrFolder (const juce::File& folder)
    {
        juce::PropertiesFile file (options());
        file.setValue ("irFolder", folder.getFullPathName());
        file.saveIfNeeded();
    }

    /** The folder of the person's own impulse responses that the Your own IRs window lists, or
        {} if none is chosen. It is returned even while it isn't there (a disk unplugged). */
    inline juce::File loadIrLibrary()
    {
        juce::PropertiesFile file (options());
        const auto path = file.getValue ("irLibrary");
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    }

    inline void saveIrLibrary (const juce::File& folder)
    {
        juce::PropertiesFile file (options());
        file.setValue ("irLibrary", folder.getFullPathName());
        file.saveIfNeeded();
    }

    /** The network shares (\\host\share, lower case) this person has chosen impulse
        responses from on this computer. Only these are opened when a session or scene names
        a file on a share; see movedFiles::mayOpen. */
    inline juce::StringArray loadTrustedShares()
    {
        juce::PropertiesFile file (options());
        auto shares = juce::StringArray::fromLines (file.getValue ("trustedShares"));
        shares.removeEmptyStrings();
        return shares;
    }

    /** Remembers the share a file the person chose is on, if it is on one. */
    inline void trustShareOf (const juce::File& chosen)
    {
        const auto share = movedFiles::shareOf (chosen.getFullPathName());

        if (share.isEmpty())
            return;

        auto shares = loadTrustedShares();

        if (shares.contains (share))
            return;

        shares.insert (0, share);
        shares.removeRange (32, shares.size()); // the most recent few are plenty
        juce::PropertiesFile file (options());
        file.setValue ("trustedShares", shares.joinIntoString ("\n"));
        file.saveIfNeeded();
    }

    /** The folder recordings of rooms were last chosen from (Match a room, Capture a space). */
    inline juce::File loadMatchFolder()
    {
        juce::PropertiesFile file (options());
        const juce::File folder (file.getValue ("matchFolder"));
        return folder.isDirectory() ? folder : juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    }

    inline void saveMatchFolder (const juce::File& folder)
    {
        juce::PropertiesFile file (options());
        file.setValue ("matchFolder", folder.getFullPathName());
        file.saveIfNeeded();
    }

    /** The folder a photograph was last chosen from (Describe a room). */
    inline juce::File loadPhotoFolder()
    {
        juce::PropertiesFile file (options());
        const juce::File folder (file.getValue ("photoFolder"));
        return folder.isDirectory() ? folder : juce::File::getSpecialLocation (juce::File::userPicturesDirectory);
    }

    inline void savePhotoFolder (const juce::File& folder)
    {
        juce::PropertiesFile file (options());
        file.setValue ("photoFolder", folder.getFullPathName());
        file.saveIfNeeded();
    }

    /** Where captured spaces are saved: Documents/Drenched/Captures. */
    inline juce::File capturesFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Drenched").getChildFile ("Captures");
    }

    /** Where copies of impulse responses dropped on the interface are kept, since the
        interface can't say where a dropped file came from. */
    inline juce::File importedFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Drenched").getChildFile ("Imported");
    }

    /** Where the person's presets are kept (Presets.h): Documents/Drenched/Presets. */
    inline juce::File presetsFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Drenched").getChildFile ("Presets");
    }

    /** Where crash reports wait until they are sent or let go (crashReports): beside the
        settings file, in the user's application data. */
    inline juce::File crashFolder()
    {
        return options().getDefaultFile().getParentDirectory().getChildFile ("Crash reports");
    }

    /** Where the Windows WebView2 runtime may keep its cache for this plugin. */
    inline juce::File webViewDataFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            .getChildFile ("Drenched").getChildFile ("WebView2");
    }
}

} // namespace drenched
