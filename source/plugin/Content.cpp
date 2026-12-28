#include "Content.h"

#include <DrenchedLibrary.h>
#include <DrenchedUI.h>

#if DRENCHED_CONTENT_IN_FILES
 #include "ContentNames.h" // made by CMakeLists.txt
#endif

#include <utility>

namespace drenched
{

ContentFolders::ContentFolders (std::vector<juce::File> inThisOrder)
    : folders (std::move (inThisOrder))
{
}

juce::File ContentFolders::fileFor (const juce::String& name) const
{
    // A name and nothing else: never a way out of the folder.
    if (name.isEmpty() || name.startsWithChar ('.') || name.containsAnyOf ("/\\:"))
        return {};

    for (const auto& folder : folders)
        if (const auto file = folder.getChildFile (name); file.existsAsFile())
            return file;

    return {};
}

bool ContentFolders::has (const juce::String& name) const
{
    return fileFor (name) != juce::File();
}

content::Bytes ContentFolders::find (const juce::String& name)
{
    const std::lock_guard held (lock);
    auto found = mapped.find (name);

    if (found == mapped.end())
    {
        const auto file = fileFor (name);

        if (file == juce::File())
            return {};

        auto map = std::make_unique<juce::MemoryMappedFile> (file, juce::MemoryMappedFile::readOnly);

        if (map->getData() == nullptr || map->getSize() == 0)
            return {};

        found = mapped.emplace (name, std::move (map)).first;
    }

    return { static_cast<const char*> (found->second->getData()), static_cast<int> (found->second->getSize()) };
}

namespace content
{

namespace
{
    using Embedded = std::map<juce::String, Bytes>;

    template <typename GetResource>
    void addAll (Embedded& to, const char* const* names, const char* const* fileNames, int howMany, GetResource&& get)
    {
        for (int i = 0; i < howMany; ++i)
        {
            Bytes bytes;
            bytes.data = get (names[i], bytes.size);
            to.emplace (juce::String::fromUTF8 (fileNames[i]), bytes);
        }
    }

    // What the binary holds: names the same as in the source tree.
    const Embedded& embedded()
    {
        static const auto all = []
        {
            Embedded files;
            addAll (files, DrenchedUI::namedResourceList, DrenchedUI::originalFilenames, DrenchedUI::namedResourceListSize, DrenchedUI::getNamedResource);
            addAll (files, DrenchedLibrary::namedResourceList, DrenchedLibrary::originalFilenames, DrenchedLibrary::namedResourceListSize,
                    DrenchedLibrary::getNamedResource);
            return files;
        }();

        return all;
    }

   #if DRENCHED_CONTENT_IN_FILES
    ContentFolders& folders()
    {
        // Never destroyed: a host that quits without closing its plug-ins has threads of ours
        // still reading them.
        static auto& all = *new ContentFolders ([]
        {
            const auto bundle = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
            const auto binary = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

            return std::vector { bundle.getChildFile ("Contents/Resources/Content"),
                                 binary.getSiblingFile ("Content"), // a program that isn't a bundle: the tests
                                 juce::File ("/Library/Application Support/Drenched/Content") };
        }());

        return all;
    }
   #endif
}

Bytes find (const juce::String& name)
{
    if (const auto found = embedded().find (name); found != embedded().end())
        return found->second;

   #if DRENCHED_CONTENT_IN_FILES
    return folders().find (name);
   #else
    return {};
   #endif
}

int missing()
{
   #if DRENCHED_CONTENT_IN_FILES
    static const auto howMany = []
    {
        int gone = 0;

        for (const auto* name : contentNames)
            if (! folders().has (name))
                ++gone;

        return gone;
    }();

    return howMany;
   #else
    return 0;
   #endif
}

} // namespace content

} // namespace drenched
