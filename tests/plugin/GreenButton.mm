#include "GreenButton.h"

#import <AppKit/AppKit.h>

namespace testing
{

void pressGreenButton (juce::ComponentPeer& peer)
{
    auto* const window = [static_cast<NSView*> (peer.getNativeHandle()) window];
    const auto screen = [[window screen] visibleFrame];
    [window setFrame: [[window delegate] windowWillUseStandardFrame: window defaultFrame: screen] display: YES];
}

} // namespace testing
