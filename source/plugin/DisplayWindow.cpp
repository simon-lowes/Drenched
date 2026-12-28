#include "DisplayWindow.h"

#include <algorithm>
#include <utility>

namespace drenched
{

DisplayWindow::DisplayWindow (const juce::WebBrowserComponent::Options& options, juce::Rectangle<int> beside, std::function<void()> closed)
    : DocumentWindow ("Drenched Waterfall", juce::Colours::black, DocumentWindow::closeButton, false),
      page (options),
      onClosed (std::move (closed))
{
    setUsingNativeTitleBar (true);
    setContentNonOwned (&page, false);
    setResizable (true, false);
    limits.setSizeLimits (minWidth, minWidth * designHeight / designWidth, maxWidth, maxWidth * designHeight / designWidth);
    limits.setFixedAspectRatio (static_cast<double> (designWidth) / designHeight);
    setConstrainer (&shape);

    if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (beside))
        setBounds (placeBeside (beside, display->userArea));
    else
        setSize (designWidth, designHeight);

    // Over the DAW's window, or the first click there would hide it.
    setAlwaysOnTop (true);
    addToDesktop();
    setVisible (true);
    page.goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
}

juce::Rectangle<int> DisplayWindow::placeBeside (juce::Rectangle<int> beside, juce::Rectangle<int> screen)
{
    constexpr int gap = 12, titleBar = 32;

    // No larger than the screen has room for, in the same shape.
    const auto width = std::max (minWidth, std::min ({ designWidth, screen.getWidth(), (screen.getHeight() - titleBar) * designWidth / designHeight }));
    const auto size = juce::Rectangle<int> (width, width * designHeight / designWidth);
    auto place = size.withCentre (beside.getCentre());

    if (beside.getRight() + gap + width <= screen.getRight())
        place = size.withPosition (beside.getRight() + gap, beside.getY());
    else if (beside.getX() - gap - width >= screen.getX())
        place = size.withPosition (beside.getX() - gap - width, beside.getY());

    return place.constrainedWithin (screen.withTrimmedTop (titleBar));
}

void DisplayWindow::send (const juce::Identifier& event, const juce::var& payload)
{
    page.emitEventIfBrowserIsVisible (event, payload);
}

void DisplayWindow::closeButtonPressed()
{
    // The window may go with this, so not from inside its own click.
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<DisplayWindow> (this)]
    {
        if (safe != nullptr && safe->onClosed != nullptr)
            std::exchange (safe->onClosed, {})();
    });
}

int DisplayWindow::getDesktopWindowStyleFlags() const
{
    const auto usual = DocumentWindow::getDesktopWindowStyleFlags();

   #if JUCE_MAC
    // There a window that never takes the keyboard leaves it where it was, so Space goes on
    // starting and stopping the DAW. Elsewhere the page passes on the keys (HostKeys).
    return usual | juce::ComponentPeer::windowIgnoresKeyPresses;
   #else
    return usual;
   #endif
}

} // namespace drenched
