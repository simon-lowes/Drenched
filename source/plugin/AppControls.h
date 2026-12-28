#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>

namespace drenched
{

/** What the interface offers in the standalone app and nowhere else: the audio devices and the
    sessions, which a DAW sees to itself. The app has these (AppDesk) and gives them to the
    processor before the window is made; in a plug-in there are none, and the page shows nothing
    of them. Message thread only. */
class AppControls
{
public:
    virtual ~AppControls() = default;

    /** What the page shows of them. */
    virtual juce::var state() = 0;

    /** Does what the page's "app" message says. */
    virtual void handle (const juce::var& message) = 0;

    /** How loud the audio input is now, from 0 to 1, before a test sound joins it. */
    virtual float inputLevel() const = 0;

    /** Called when state() may be different. The interface's window sets it while it is open. */
    std::function<void()> onChange;

    /** Gives them to the plugin that this processor is. */
    void giveTo (juce::AudioProcessor&);
};

} // namespace drenched
