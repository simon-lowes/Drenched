#include "WindowShape.h"

namespace drenched
{

WindowShape::WindowShape (juce::Component& windowToKeep, juce::ComponentBoundsConstrainer& insideToKeep)
    : window (windowToKeep), inside (insideToKeep)
{
    window.addComponentListener (this);
}

WindowShape::~WindowShape()
{
    window.removeComponentListener (this);

    // The window may still be on the screen.
    if (auto* peer = window.getPeer(); peer != nullptr && peer->getConstrainer() == this)
        peer->setConstrainer (nullptr);
}

juce::BorderSize<int> WindowShape::getAdditionalBorder() const
{
    if (const auto* peer = window.getPeer())
        if (const auto frame = peer->getFrameSizeIfPresent())
            return *frame;

    return {};
}

juce::Rectangle<int> WindowShape::largestIn (juce::Rectangle<int> screen) const
{
    const auto frame = getAdditionalBorder();
    const auto room = frame.subtractedFrom (screen);

    // The shape follows the side that is moved.
    const auto shaped = [&] (bool byWidth)
    {
        auto size = room;
        inside.checkBounds (size, room, screen, false, false, ! byWidth, byWidth);
        return size;
    };

    const auto asWide = shaped (true);
    return frame.addedTo (asWide.getHeight() <= room.getHeight() ? asWide : shaped (false)).withZeroOrigin();
}

void WindowShape::followScreen()
{
    // The green button in a Mac's title bar makes a window as large as this says, as far as the
    // screen has room for it, whatever its shape. Nothing else goes by it: for the rest JUCE
    // asks the constrainer inside.
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (window.getScreenBounds()))
    {
        const auto largest = largestIn (display->userBounds.toNearestInt());
        setMaximumSize (largest.getWidth(), largest.getHeight());
    }
}

} // namespace drenched
