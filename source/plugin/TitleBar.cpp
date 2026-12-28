#include "TitleBar.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dwmapi.h>
 #pragma comment(lib, "dwmapi.lib")
#endif

namespace drenched
{

#if JUCE_WINDOWS

void colourTitleBar (juce::ComponentPeer& peer, juce::Colour ground)
{
    const auto set = [window = static_cast<HWND> (peer.getNativeHandle())] (DWMWINDOWATTRIBUTE what, DWORD value)
    {
        DwmSetWindowAttribute (window, what, &value, sizeof (value)); // an older Windows refuses what it doesn't know
    };

    const auto colour = RGB (ground.getRed(), ground.getGreen(), ground.getBlue());

    set (DWMWA_USE_IMMERSIVE_DARK_MODE, isDark (ground) ? TRUE : FALSE); // its buttons too
    set (DWMWA_CAPTION_COLOR, colour);
    set (DWMWA_BORDER_COLOR, colour);
}

#else

void colourTitleBar (juce::ComponentPeer&, juce::Colour) {}

#endif

} // namespace drenched
