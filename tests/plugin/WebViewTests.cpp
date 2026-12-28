#include <catch2/catch_test_macros.hpp>

#include <DisplayWindow.h>
#include <WebView.h>
#include <WindowSize.h>

#include <cstdlib>

using drenched::webView::Navigation;
using drenched::webView::navigationFor;

// JUCE serves the interface from juce://juce.backend/ on macOS and Linux and from
// https://juce.backend/ on Windows. The window must show nothing else: every page in it gets
// the native bridge.
TEST_CASE ("The plugin window shows only the interface's own page", "[webview]")
{
    for (const juce::String root : { "juce://juce.backend/", "https://juce.backend/" })
    {
        INFO (root);

        SECTION ("its own page and files load")
        {
            CHECK (navigationFor (root, root) == Navigation::load);
            CHECK (navigationFor (root + "?k=anodised#anodised", root) == Navigation::load);
            CHECK (navigationFor (root + "js/app.js", root) == Navigation::load);
            CHECK (navigationFor (root.toUpperCase(), root) == Navigation::load);
            CHECK (navigationFor ("about:blank", root) == Navigation::load);
        }

        SECTION ("a file dropped past the page goes to the plugin")
        {
            CHECK (navigationFor ("file:///Users/me/Hall.wav", root) == Navigation::openFile);
            CHECK (navigationFor ("FILE:///C:/IRs/Hall.wav", root) == Navigation::openFile);
        }

        SECTION ("a web page opens in the person's browser")
        {
            CHECK (navigationFor ("https://zenodo.org/records/4116247", root) == Navigation::openInBrowser);
        }

        SECTION ("a host that only starts like the interface's is someone else's")
        {
            const auto lookalike = root.upToLastOccurrenceOf ("/", false, false) + ".example.com/";
            CHECK (navigationFor (lookalike, root) != Navigation::load);
            CHECK (navigationFor (root.dropLastCharacters (1) + "@example.com/", root) != Navigation::load);
        }

        SECTION ("nothing else opens at all")
        {
            for (const juce::String url : { "http://example.com/", "javascript:alert(1)", "data:text/html,<p>x",
                                            "blob:https://juce.backend/1", "about:srcdoc", "ftp://example.com/",
                                            "juce://other.backend/", "",
                                            "file://evil/share/Hall.wav",
                                            "file:////evil/share/Hall.wav",
                                            "file:///%5C%5Cevil%5Cshare%5CHall.wav",
                                            "file:///?/UNC/evil/share/Hall.wav",
                                            "file:///?/GlobalRoot/Device/Mup/evil/share/Hall.wav" })
            {
                INFO (url);
                CHECK (navigationFor (url, root) == Navigation::refuse);
            }
        }
    }

    SECTION ("with no root known, only a blank page loads")
    {
        CHECK (navigationFor ("juce://juce.backend/", "") == Navigation::refuse);
        CHECK (navigationFor ("about:blank", "") == Navigation::load);
    }
}

TEST_CASE ("The display's own window opens beside the plugin's, whole and on the screen", "[webview]")
{
    using drenched::DisplayWindow;
    using Area = juce::Rectangle<int>;

    const auto whole = [] (Area place, Area screen)
    {
        INFO (place.toString() << " on " << screen.toString());
        CHECK (screen.contains (place));
        CHECK (std::abs (place.getWidth() * DisplayWindow::designHeight - place.getHeight() * DisplayWindow::designWidth) <= DisplayWindow::designWidth);
    };

    SECTION ("to its right where there is room, else to its left")
    {
        const Area wide { 0, 0, 2560, 1440 };
        const Area left { 100, 200, 1200, 760 }, right { 1300, 200, 1200, 760 };

        CHECK (DisplayWindow::placeBeside (left, wide) == Area { 1312, 200, 900, 560 });
        CHECK (DisplayWindow::placeBeside (right, wide) == Area { 388, 200, 900, 560 });
    }

    SECTION ("over its middle on a screen with room for neither")
    {
        const Area laptop { 0, 25, 1440, 800 };
        const auto place = DisplayWindow::placeBeside ({ 120, 40, 1200, 760 }, laptop);

        whole (place, laptop);
        CHECK (place.getWidth() == DisplayWindow::designWidth);
        CHECK (std::abs (place.getCentreX() - 720) <= 1);
    }

    SECTION ("smaller on a small screen, and on a second one to the left of the first")
    {
        const Area small { 0, 0, 800, 480 }, second { -1920, 0, 1920, 1080 };

        whole (DisplayWindow::placeBeside ({ 0, 0, 900, 570 }, small), small);
        whole (DisplayWindow::placeBeside ({ -1900, 900, 900, 570 }, second), second);
    }
}

TEST_CASE ("The plugin's window opens no larger than the screen has room for", "[webview]")
{
    using drenched::WindowSize;
    using Area = juce::Rectangle<int>;

    WindowSize size { false };

    SECTION ("as it was left, where there is room")
    {
        CHECK (size.take (1200, { 0, 0, 1920, 1032 }) == 1200);
        CHECK (size.take (1000, { 0, 0, 1920, 1032 }) == 1000);
        CHECK (size.take (2400, { 0, 0, 3840, 2112 }) == 2400);
    }

    SECTION ("smaller on a laptop, with its title bar and its bottom right corner on the screen")
    {
        // What the task bar leaves of 1920 by 1080 at 150%, of 1366 by 768 and of 1024 by 768.
        for (const Area screen : { Area { 0, 0, 1280, 672 }, Area { 0, 0, 1366, 720 }, Area { 0, 0, 1024, 720 } })
        {
            INFO (screen.toString());
            const auto width = size.take (WindowSize::designWidth, screen);

            CHECK (width >= WindowSize::minWidth);
            CHECK (width < screen.getWidth());
            CHECK (size.heightFor (width) + 60 <= screen.getHeight());
        }
    }

    SECTION ("never too small to read, or larger than it can be")
    {
        CHECK (size.take (1200, { 0, 0, 800, 480 }) == WindowSize::minWidth);
        CHECK (size.take (100, { 0, 0, 1920, 1032 }) == WindowSize::minWidth);
        CHECK (size.take (9000, { 0, 0, 7680, 4320 }) == WindowSize::maxWidth);
    }

    SECTION ("as it was left where nothing is known of the screen")
    {
        CHECK (size.take (2000, {}) == 2000);
    }

    SECTION ("a width taken for want of room isn't kept until the person takes another")
    {
        const auto width = size.take (2000, { 0, 0, 1280, 672 });
        REQUIRE (width < 2000);

        CHECK_FALSE (size.isToBeKept (width));
        CHECK_FALSE (size.isToBeKept (width + 1)); // a host's rounding
        CHECK (size.isToBeKept (width - 10));
        CHECK (size.isToBeKept (width));
    }

    SECTION ("one there was room for is, once the window has opened")
    {
        CHECK_FALSE (size.isToBeKept (WindowSize::minWidth));
        CHECK (size.isToBeKept (size.take (1200, { 0, 0, 1920, 1032 })));
        CHECK_FALSE (size.isToBeKept (0));
    }

    SECTION ("and in the app, with the strip below, as large as in a DAW where there is room")
    {
        WindowSize app { true };

        CHECK (app.heightFor (1200) == size.heightFor (1200) + 36);
        CHECK (app.take (1200, { 0, 0, 1920, 1032 }) == 1200);

        // On a small screen a DAW's own rows of buttons take more of it than the strip does.
        const auto width = app.take (1200, { 0, 0, 1280, 672 });
        CHECK (width >= size.take (1200, { 0, 0, 1280, 672 }));
        CHECK (app.heightFor (width) + 32 <= 672);
    }
}
