#pragma once

#include "InterfacePage.h"
#include "WindowShape.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>

namespace drenched
{

/** The Waterfall in a window of its own, to keep open beside the DAW's: the interface's page
    again, showing that display alone. It belongs to the plugin window (DrenchedEditor), which
    feeds it, hides it when it is hidden itself and closes it when it closes. */
class DisplayWindow final : public juce::DocumentWindow
{
public:
    /** The page's size in this view (displayAlone in app.js). The window keeps its shape. */
    static constexpr int designWidth = 900;
    static constexpr int designHeight = 560;
    static constexpr int minWidth = 540;
    static constexpr int maxWidth = 2400;

    /** The options are the page's, its event listeners among them. closed is called, later than
        the click, when the person closes the window; it may delete it. The window opens to the
        right of the area beside, on the screen, or else to its left, or else over its middle. */
    DisplayWindow (const juce::WebBrowserComponent::Options&, juce::Rectangle<int> beside, std::function<void()> closed);

    void send (const juce::Identifier& event, const juce::var& payload);

    void closeButtonPressed() override;
    int getDesktopWindowStyleFlags() const override;

    /** Where a window of this size opens beside another on a screen. */
    static juce::Rectangle<int> placeBeside (juce::Rectangle<int> beside, juce::Rectangle<int> screen);

private:
    InterfacePage page;
    juce::ComponentBoundsConstrainer limits;
    WindowShape shape { *this, limits };
    std::function<void()> onClosed;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DisplayWindow)
};

} // namespace drenched
