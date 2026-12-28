#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace drenched
{

/** Gives the title bar that the system draws on this window a colour, and writing that can be
    read on it. macOS and Windows 11 take any colour; Windows 10 has a dark title bar and a light
    one; on Linux it is the desktop's own. */
void colourTitleBar (juce::ComponentPeer& window, juce::Colour ground);

/** Whether what is written on this colour has to be light. */
inline bool isDark (juce::Colour ground) { return ground.getPerceivedBrightness() < 0.5f; }

} // namespace drenched
