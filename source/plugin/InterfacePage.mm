#include "InterfacePage.h"

#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>

namespace drenched
{

void InterfacePage::takeKeyboard()
{
    auto* const peer = getPeer();

    if (peer == nullptr)
        return;

    // JUCE takes the keyboard for its own view whenever the window comes to the front, and its web view
    // then thinks that the page has given it up, and doesn't take it back.
    auto* const view = static_cast<NSView*> (peer->getNativeHandle());

    for (NSView* child in [view subviews])
        if ([child isKindOfClass: [WKWebView class]])
            [[view window] makeFirstResponder: child];
}

} // namespace drenched
