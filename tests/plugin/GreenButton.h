#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace testing
{

/** Does with a window what a click on the green button in its title bar does, without the
    animation (macOS). */
void pressGreenButton (juce::ComponentPeer&);

} // namespace testing
