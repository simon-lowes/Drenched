#include "InterfacePage.h"

namespace drenched
{

// macOS has one of its own (InterfacePage.mm).

void InterfacePage::takeKeyboard()
{
   #if JUCE_LINUX || JUCE_BSD
    // The web view is a component inside this one. A page nobody has clicked takes no keys until
    // something in it is given the keyboard, which a step into it with the Tab key does.
    for (auto* view : getChildren())
    {
        view->grabKeyboardFocus();
        view->focusGainedWithDirection (focusChangedByTabKey, FocusChangeDirection::forward);
    }
   #else
    focusGainedWithDirection (focusChangedDirectly, FocusChangeDirection::unknown);
   #endif
}

} // namespace drenched
