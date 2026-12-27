#pragma once

#include <juce_graphics/juce_graphics.h>

#include <algorithm>
#include <cstdlib>

namespace drenched
{

/** The size of the plugin's window, which keeps the shape every look is designed in.

    It opens as wide as it was left, but no larger than the screen has room for: what makes it
    smaller is its bottom right corner, which must never start beyond the edge. A width taken
    only for want of room isn't kept, so on a larger screen it opens as it was left. */
class WindowSize
{
public:
    static constexpr int designWidth = 1200;
    static constexpr int designHeight = 760;
    static constexpr int minWidth = 900;
    static constexpr int maxWidth = 2400;

    static int heightFor (int width)
    {
        return juce::roundToInt (width * static_cast<double> (designHeight) / designWidth);
    }

    /** The width to take, for a window left at `wanted`, on a screen where windows have this much room. */
    int take (int wanted, juce::Rectangle<int> screen)
    {
        // What a DAW puts round the interface: its title bar and a row or two of buttons, and an edge.
        constexpr int above = 80, beside = 16;

        wanted = std::clamp (wanted, minWidth, maxWidth);
        const auto room = screen.isEmpty() ? maxWidth
                                           : std::min (screen.getWidth() - beside, (screen.getHeight() - above) * designWidth / designHeight);
        const auto width = std::max (minWidth, std::min (wanted, room));

        opened = true;
        forWantOfRoom = width < wanted ? width : 0;
        return width;
    }

    /** Whether to keep the width the window has now: not while it opens, nor one it had to take. */
    bool isToBeKept (int width)
    {
        // A host that scales the window can make it a pixel or two different.
        if (! opened || std::abs (width - forWantOfRoom) <= 2)
            return false;

        forWantOfRoom = 0;
        return width >= minWidth;
    }

private:
    bool opened = false;
    int forWantOfRoom = 0;
};

} // namespace drenched
