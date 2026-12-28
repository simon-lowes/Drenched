#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

namespace drenched
{

/** The standalone app's sessions. A DAW keeps the plugin's settings with its project; the app
    keeps them from one start to the next, and here the person starts anew, saves them as a file
    and opens one again. The settings that go are kept to go back to, so nobody has to be asked
    first. Message thread only. */
class AppSession
{
public:
    static constexpr auto extension = ".drenchedsession";

    /** Another instance of the plugin, just as it starts. */
    using NewInstance = std::function<std::unique_ptr<juce::AudioProcessor>()>;

    /** changed is called whenever state() is different. */
    AppSession (juce::AudioProcessor&, juce::PropertySet& settings, NewInstance, std::function<void()> changed);

    void startAnew();
    void open (const juce::File&);
    void save (const juce::File&);

    /** The same, of a file the person chooses. */
    void chooseToOpen();
    void chooseToSave();

    /** The folder they start in: where the last session was, or else among the person's documents. */
    juce::File startingFolder() const;

    /** Returns to the settings there were before the last session, and with a second call to it again. */
    void goBack();

    /** What the window shows: whether there is something to go back to, and what came of the last
        thing done here (n counts those). */
    juce::var state() const;

private:
    juce::MemoryBlock settingsNow();
    void replaceWith (const juce::MemoryBlock&);
    void say (const juce::String& title, const juce::String& text, bool failed = false);
    void choose (const juce::String& title, const juce::File& startingAt, const juce::String& pattern, int flags, void (AppSession::*then) (const juce::File&));

    juce::AudioProcessor& processor;
    juce::PropertySet& settings;
    NewInstance newInstance;
    std::function<void()> changed;

    juce::MemoryBlock before; // what goBack() returns to
    juce::String title, text; // what was last said
    bool failed = false;
    int timesSaid = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_WEAK_REFERENCEABLE (AppSession)
    JUCE_DECLARE_NON_COPYABLE (AppSession)
};

} // namespace drenched
