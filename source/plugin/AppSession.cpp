#include "AppSession.h"
#include "Presets.h"

#include <utility>

namespace drenched
{

namespace
{
    constexpr auto lastFileKey = "lastStateFile"; // JUCE's own app kept it under this name too

    /** The tag of what a plugin saves, which says whose it is. */
    juce::String tagOf (const juce::MemoryBlock& saved)
    {
        const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
        return xml != nullptr ? xml->getTagName() : juce::String();
    }
}

AppSession::AppSession (juce::AudioProcessor& processorToUse, juce::PropertySet& settingsToUse, NewInstance makesNew, std::function<void()> tellsChange)
    : processor (processorToUse),
      settings (settingsToUse),
      newInstance (std::move (makesNew)),
      changed (std::move (tellsChange))
{
}

juce::MemoryBlock AppSession::settingsNow()
{
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    return saved;
}

void AppSession::replaceWith (const juce::MemoryBlock& session)
{
    before = settingsNow();
    processor.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
}

void AppSession::startAnew()
{
    juce::MemoryBlock fresh;

    if (const auto instance = newInstance())
        instance->getStateInformation (fresh);

    replaceWith (fresh);
    say ("A new session.", "Go back returns to the one before it.");
}

void AppSession::open (const juce::File& file)
{
    constexpr auto largest = 64 * 1024 * 1024; // sessions take a few hundred kilobytes
    juce::MemoryBlock session;

    if (file.hasFileExtension (presets::extension))
        return say ("That is a preset.", "Open it in Presets, or drop it on this window.", true);

    if (file.getSize() > largest || ! file.loadFileAsData (session))
        return say (file.getFileName() + " can't be read.", "Nothing has changed.", true);

    if (tagOf (session) != tagOf (settingsNow()))
        return say (file.getFileName() + " isn't a Drenched session.", "Nothing has changed.", true);

    replaceWith (session);
    settings.setValue (lastFileKey, file.getFullPathName());
    say (file.getFileNameWithoutExtension() + " is open.", "Go back returns to the session before it.");
}

void AppSession::save (const juce::File& chosen)
{
    auto file = chosen;

    // The system asks before it replaces a file, but not of one with a name that it wasn't given.
    if (! file.hasFileExtension (extension))
        file = file.getSiblingFile (file.getFileName() + extension).getNonexistentSibling();

    const auto session = settingsNow();

    if (! file.replaceWithData (session.getData(), session.getSize()))
        return say (file.getFileName() + " can't be saved there.", "Choose another folder, or make room on the disk.", true);

    settings.setValue (lastFileKey, file.getFullPathName());
    say ("Saved.", file.getFileName() + " holds this session.");
}

void AppSession::goBack()
{
    if (before.isEmpty())
        return;

    replaceWith (juce::MemoryBlock (before));
    say ("Back to the session before.", "Go back again returns to the other one.");
}

juce::File AppSession::startingFolder() const
{
    const auto last = juce::File (settings.getValue (lastFileKey)).getParentDirectory();

    if (last.isDirectory())
        return last;

    // A new account on Linux may have no Documents.
    const auto documents = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    return documents.isDirectory() ? documents : juce::File::getSpecialLocation (juce::File::userHomeDirectory);
}

void AppSession::chooseToOpen()
{
    using Browser = juce::FileBrowserComponent;
    const juce::File last (settings.getValue (lastFileKey));

    // Every file can be chosen: older ones have no ending.
    choose ("Open a session", last.existsAsFile() ? last : startingFolder(), "*",
            Browser::openMode | Browser::canSelectFiles, &AppSession::open);
}

void AppSession::chooseToSave()
{
    using Browser = juce::FileBrowserComponent;
    choose ("Save this session", startingFolder().getChildFile (juce::String ("Drenched session") + extension), juce::String ("*") + extension,
            Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting, &AppSession::save);
}

void AppSession::choose (const juce::String& heading, const juce::File& startingAt, const juce::String& pattern, int flags, void (AppSession::*then) (const juce::File&))
{
    if (chooser != nullptr)
        return; // already open

    chooser = std::make_unique<juce::FileChooser> (heading, startingAt, pattern);
    chooser->launchAsync (flags, [self = juce::WeakReference<AppSession> (this), then] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();

        // The chooser is still at work here, so it goes later.
        juce::MessageManager::callAsync ([self, then, file]
        {
            if (self == nullptr)
                return;

            self->chooser = nullptr;

            if (file != juce::File())
                (self.get()->*then) (file);
        });
    });
}

void AppSession::say (const juce::String& newTitle, const juce::String& newText, bool isFailure)
{
    title = newTitle;
    text = newText;
    failed = isFailure;
    ++timesSaid;
    changed();
}

juce::var AppSession::state() const
{
    auto* const object = new juce::DynamicObject();
    const juce::var result (object);
    object->setProperty ("back", ! before.isEmpty());

    if (timesSaid > 0)
    {
        auto* const said = new juce::DynamicObject();
        said->setProperty ("n", timesSaid);
        said->setProperty ("title", title);
        said->setProperty ("text", text);
        said->setProperty ("failed", failed);
        object->setProperty ("said", said);
    }

    return result;
}

} // namespace drenched
