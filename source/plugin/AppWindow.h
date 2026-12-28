#pragma once

#include "WindowShape.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>

namespace drenched
{

/** The standalone app's window: the plugin's interface in one of the system's own windows, with
    a title bar in the ground colour of the look (see colourTitleBar). */
class AppWindow final : public juce::DocumentWindow
{
public:
    /** Opens where it was when it last closed. closed is called when the person closes it. */
    AppWindow (juce::AudioProcessor&, juce::PropertySet& settings, std::function<void()> closed);
    ~AppWindow() override;

    /** Colours the title bar, and that of the next start, before the page is there to say. */
    void wear (juce::Colour ground);

    void closeButtonPressed() override { closed(); }

    /** Where a window of this size opens that was last at `last` (none: in the middle): wholly
        in this part of a screen, with its title bar. */
    static juce::Rectangle<int> place (juce::Rectangle<int> size, std::optional<juce::Point<int>> last, juce::Rectangle<int> screen);

private:
    juce::PropertySet& settings;
    std::function<void()> closed;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    WindowShape shape;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AppWindow)
};

} // namespace drenched
