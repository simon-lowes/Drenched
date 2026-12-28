#include "TitleBar.h"

#import <AppKit/AppKit.h>

namespace drenched
{

void colourTitleBar (juce::ComponentPeer& peer, juce::Colour ground)
{
    auto* const window = [static_cast<NSView*> (peer.getNativeHandle()) window];

    // A clear title bar shows the window's own background, and its writing goes by the appearance.
    [window setTitlebarAppearsTransparent: YES];
    [window setBackgroundColor: [NSColor colorWithSRGBRed: ground.getFloatRed()
                                                    green: ground.getFloatGreen()
                                                     blue: ground.getFloatBlue()
                                                    alpha: 1.0]];
    [window setAppearance: [NSAppearance appearanceNamed: isDark (ground) ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua]];
}

} // namespace drenched
