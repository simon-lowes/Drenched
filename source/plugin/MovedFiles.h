#pragma once

#include "SplitFiles.h"

#include <juce_core/juce_core.h>

#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

namespace drenched::movedFiles
{
    /** Longer than any system lets a path be. */
    inline constexpr int longestPath = 32767;

    /** Whether an ordinary file is there. Not a folder, nor a device or a pipe, which a path
        from someone else could name (/dev/zero) and which may have no end, or keep whoever
        opens it waiting. */
    inline bool isOrdinaryFile (const juce::File& file)
    {
       #if JUCE_LINUX
        struct stat64 info; // in 32 bits the plain one fails on a large disk

        if (::stat64 (file.getFullPathName().toRawUTF8(), &info) != 0 || ! S_ISREG (info.st_mode))
            return false;
       #elif ! JUCE_WINDOWS
        struct stat info;

        if (::stat (file.getFullPathName().toRawUTF8(), &info) != 0 || ! S_ISREG (info.st_mode))
            return false;
       #endif

        return file.existsAsFile();
    }

    /** Whether an impulse response is there, of this many bytes if that is known (above 0): an
        ordinary file, or every file of a set (see SplitFiles.h). */
    inline bool isFile (const juce::File& path, juce::int64 bytes = 0)
    {
        for (const auto& file : splitFiles::filesAt (path))
            if (! isOrdinaryFile (file))
                return false;

        return bytes <= 0 || splitFiles::bytesOf (path) == bytes;
    }

    /** Whether a backslash-normalised path is a plain local Windows extended path
        (\\?\X:\... with an ASCII drive letter and no ".." traversal segments). */
    inline bool isLocalLongPath (const juce::String& p)
    {
        if (! p.startsWith ("\\\\?\\") || p.length() < 7)
            return false;

        const auto drive = p[4];
        const bool isLetter = (drive >= 'A' && drive <= 'Z') || (drive >= 'a' && drive <= 'z');

        if (! isLetter || p[5] != ':' || p[6] != '\\')
            return false;

        auto parts = juce::StringArray::fromTokens (p.substring (7), "\\", "");
        return ! parts.contains ("..");
    }

    /** A path that names another computer or an unsafe Windows namespace: a network share
        (\\host\share\..., //host/share/..., \\?\UNC\host\share\..., file://host/share/...),
        or a Windows device / NT namespace path (\\.\..., \\?\GlobalRoot\..., \\?\Global\UNC\...,
        \\?\Volume{...}). On Windows, merely looking at one can connect to another computer and
        sign in to it as this user, so a session or scene from someone else must not make
        Drenched do that. Only a plain local long path (\\?\C:\...) is exempt. */
    inline bool isNetworkPath (const juce::String& path)
    {
        const auto p = path.replaceCharacter ('/', '\\');

        if (p.startsWithIgnoreCase ("file:\\\\"))
        {
            auto after = p.substring (7);

            if (after.startsWithIgnoreCase ("localhost\\"))
                after = after.substring (9);

            if (! after.startsWith ("\\"))
                return true;

            const auto inner = after.substring (1);

            if (inner.startsWith ("\\\\"))
                return isNetworkPath (inner);

            if (inner.startsWith ("\\"))
                return isNetworkPath ("\\" + inner);

            if (inner.startsWith ("?\\") || inner.startsWith (".\\"))
                return isNetworkPath ("\\\\" + inner);

            return false;
        }

        return p.startsWith ("\\\\") && ! isLocalLongPath (p);
    }

    /** The share a network path is on, as \\host\share in lower case; {} for any other path,
        and for a device, NT namespace, or file:// path, which is never trusted. */
    inline juce::String shareOf (const juce::String& path)
    {
        if (! isNetworkPath (path))
            return {};

        const auto p = path.replaceCharacter ('/', '\\');

        if (! p.startsWith ("\\\\"))
            return {};

        auto rest = p.substring (2);

        if (rest.startsWithIgnoreCase ("?\\UNC\\"))
            rest = rest.substring (6);
        else if (rest.startsWith (".\\") || rest.startsWith ("?\\"))
            return {};

        auto parts = juce::StringArray::fromTokens (rest, "\\", "");
        parts.removeEmptyStrings();

        if (parts.size() < 2)
            return {};

        return ("\\\\" + parts[0] + "\\" + parts[1]).toLowerCase();
    }

    /** Whether a path may be opened as it stands: any local path, or a path on one of the
        shares given (those this person has chosen files from on this computer). */
    inline bool mayOpen (const juce::String& path, const juce::StringArray& trustedShares)
    {
        if (! isNetworkPath (path))
            return true;

        const auto share = shareOf (path);
        return share.isNotEmpty() && trustedShares.contains (share);
    }

    /** Finds a file a session names that isn't where the session says: a session made on
        another computer or user account, or a file moved since. In order, it tries the saved
        path; the same place under this account's home folder (whatever followed Users/<name>/
        or home/<name>/, with either kind of slash, so Mac, Windows and Linux sessions all
        work); then a file of the same name in each of the folders given. Returns {} when
        none exists. A saved path on a network share is only tried if the share is one of
        trustedShares (see mayOpen). With the file's size in bytes, one of another size is
        another file that happens to have its name, and is passed over. */
    inline juce::File find (const juce::String& savedPath, const juce::File& home, const juce::Array<juce::File>& folders,
                            const juce::StringArray& trustedShares = {}, juce::int64 bytes = 0)
    {
        if (savedPath.length() > longestPath)
            return {};

        if (juce::File::isAbsolutePath (savedPath) && mayOpen (savedPath, trustedShares) && isFile (juce::File (savedPath), bytes))
            return juce::File (savedPath);

        auto parts = juce::StringArray::fromTokens (savedPath.replaceCharacter ('\\', '/'), "/", "");
        parts.removeEmptyStrings();

        if (parts.isEmpty() || parts.contains (".."))
            return {};

        for (int i = 0; i + 2 < parts.size(); ++i)
        {
            if (! parts[i].equalsIgnoreCase ("Users") && ! parts[i].equalsIgnoreCase ("home"))
                continue;

            const auto separator = juce::File::getSeparatorString();

            if (const juce::File file (home.getFullPathName() + separator + parts.joinIntoString (separator, i + 2)); isFile (file, bytes))
                return file;

            break;
        }

        for (const auto& folder : folders)
            if (const auto file = folder.getChildFile (parts[parts.size() - 1]); isFile (file, bytes))
                return file;

        return {};
    }
}
