#include "AppWindow.h"
#include "TitleBar.h"

#if JUCE_LINUX || JUCE_BSD
 #include <DrenchedUI.h>
#endif

#include <utility>

namespace drenched
{

namespace
{
    constexpr auto xKey = "windowX", yKey = "windowY"; // as JUCE's own app kept them
    constexpr auto groundKey = "windowGround";

    juce::Colour lastGround (const juce::PropertySet& settings)
    {
        return juce::Colour::fromString (settings.getValue (groundKey, "ff141619")).withAlpha (1.0f);
    }
}

AppWindow::AppWindow (juce::AudioProcessor& processor, juce::PropertySet& settingsToUse, std::function<void()> tellsClosed)
    : DocumentWindow (processor.getName(), lastGround (settingsToUse), minimiseButton | closeButton, false),
      settings (settingsToUse),
      closed (std::move (tellsClosed)),
      editor (processor.createEditorAndMakeActive())
{
    setUsingNativeTitleBar (true);
    setWantsKeyboardFocus (false); // so that the interface gets it whenever this window does
    setResizable (true, false);
    setConstrainer (editor->getConstrainer()); // which keeps the interface's shape
    setContentNonOwned (editor.get(), true);

    std::optional<juce::Point<int>> last;

    if (settings.containsKey (xKey) && settings.containsKey (yKey))
        last = juce::Point<int> (settings.getIntValue (xKey), settings.getIntValue (yKey));

    const auto& displays = juce::Desktop::getInstance().getDisplays();

    if (const auto* display = last ? displays.getDisplayForPoint (last->toFloat()) : displays.getPrimaryDisplay())
        setBounds (place (getBounds(), last, display->userBounds.toNearestInt()));

    addToDesktop();
    wear (getBackgroundColour());

   #if JUCE_LINUX || JUCE_BSD
    // Elsewhere the system finds it in the app's own file.
    if (auto* peer = getPeer())
        peer->setIcon (juce::ImageFileFormat::loadFrom (DrenchedUI::windowsmall_png, static_cast<size_t> (DrenchedUI::windowsmall_pngSize)));
   #endif

    setVisible (true);
}

AppWindow::~AppWindow()
{
    if (! isMinimised())
    {
        settings.setValue (xKey, getX());
        settings.setValue (yKey, getY());
    }

    setConstrainer (nullptr); // it is the editor's, which goes before this window does
    clearContentComponent();
    editor->getAudioProcessor()->editorBeingDeleted (editor.get());
}

void AppWindow::wear (juce::Colour ground)
{
    settings.setValue (groundKey, ground.toString());
    setBackgroundColour (ground);

    if (auto* peer = getPeer())
        colourTitleBar (*peer, ground);
}

juce::Rectangle<int> AppWindow::place (juce::Rectangle<int> size, std::optional<juce::Point<int>> last, juce::Rectangle<int> screen)
{
    constexpr auto titleBar = 32; // the system's own is above what JUCE takes for the window

    const auto room = screen.withTrimmedTop (titleBar);
    return (last ? size.withPosition (*last) : size.withCentre (room.getCentre())).constrainedWithin (room);
}

} // namespace drenched
