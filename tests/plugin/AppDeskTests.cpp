#include "GreenButton.h"
#include "PluginTestHelpers.h"
#include "PretendedComputer.h"
#include "PretendedPlugin.h"

#include <AppDesk.h>
#include <AppWindow.h>
#include <PluginProcessor.h>
#include <TitleBar.h>
#include <WindowShape.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

#if JUCE_LINUX
 #include <xcb/xcb.h>
#endif

using namespace drenched;

/*  What the interface offers in the standalone app (AppDesk.h), and the app's window. */

namespace
{
    struct App
    {
        App()
        {
            devices.initialise (0, 0, nullptr, true);
            desk.onChange = [this] { ++changes; };
            audio.follow();
        }

        void told (const juce::String& json) { desk.handle (juce::JSON::parse (json)); }

        testing::Computer computer;
        testing::MidiDevices midi; // before the device manager
        testing::Devices devices { computer };
        testing::PretendedPlugin plugin { 7 };
        juce::PropertySet settings;
        juce::Value mute { true };
        std::vector<juce::Colour> worn;
        int changes = 0;

        AppAudio audio { devices, settings, mute, { [] { return AppAudio::Permission::given; }, nullptr, [] {} } };
        AppSession session { plugin, settings, [] { return std::make_unique<testing::PretendedPlugin> (1); }, [] {} };
        AppDesk desk { audio, session, [this] (juce::Colour ground) { worn.push_back (ground); } };
    };

    std::string sizeOf (juce::Rectangle<int> area) { return (juce::String (area.getWidth()) + " x " + juce::String (area.getHeight())).toStdString(); }

    /** What the system puts round a window: its title bar and edges. */
    juce::BorderSize<int> frameOf (juce::Component& window)
    {
       #if JUCE_LINUX
        // There a window manager does that and says how much it took. The tests' own screen has
        // none, so they say it.
        const std::unique_ptr<xcb_connection_t, decltype (&xcb_disconnect)> server { xcb_connect (nullptr, nullptr), &xcb_disconnect };
        constexpr std::string_view name = "_NET_FRAME_EXTENTS";
        const std::array<std::uint32_t, 4> leftRightTopBottom { 3, 5, 29, 7 };

        auto* const named = xcb_intern_atom_reply (server.get(), xcb_intern_atom (server.get(), false, name.size(), name.data()), nullptr);
        REQUIRE (named != nullptr);
        const auto said = xcb_change_property_checked (server.get(), XCB_PROP_MODE_REPLACE,
                                                       static_cast<xcb_window_t> (reinterpret_cast<std::uintptr_t> (window.getPeer()->getNativeHandle())),
                                                       named->atom, XCB_ATOM_CARDINAL, 32, static_cast<std::uint32_t> (leftRightTopBottom.size()), leftRightTopBottom.data());
        std::free (named);
        REQUIRE (xcb_request_check (server.get(), said) == nullptr);

        // JUCE looks for it as it sizes the window.
        const auto size = window.getBounds();
        window.setSize (size.getWidth() * 2, size.getHeight() * 2);
        window.setSize (size.getWidth(), size.getHeight());
       #endif

        const auto frame = window.getPeer()->getFrameSizeIfPresent();
        REQUIRE (frame);
        return *frame;
    }
}

TEST_CASE ("The interface switches and picks the app's audio devices", "[appdesk]")
{
    App app;
    CHECK (app.desk.state()["output"] == "Speakers");
    CHECK (app.desk.state()["input"] == "off");
    CHECK (app.desk.state()["audio"].isVoid());

    app.told (R"({"do": "input", "on": true})");
    CHECK (app.desk.state()["heard"] == "Built-in");
    CHECK (app.changes > 0);
    dynamic_cast<testing::Device&> (*app.devices.getCurrentAudioDevice()).play (0.25f);
    CHECK_THAT (app.desk.inputLevel(), Catch::Matchers::WithinAbs (0.25, 0.001));
    app.told (R"({"do": "input", "on": false})");
    CHECK (app.desk.state()["heard"] == "");

    // What there is to pick from goes along only while it is shown.
    app.told (R"({"do": "audio", "open": true})");
    CHECK (app.desk.state()["audio"]["outputs"].size() == 3);
    app.told (R"({"do": "pick", "what": "output", "choice": "Headphones"})");
    CHECK (app.desk.state()["output"] == "Headphones");
    app.told (R"({"do": "pick", "what": "buffer", "choice": 128})");
    CHECK (static_cast<int> (app.desk.state()["buffer"]) == 128);
    app.told (R"({"do": "audio", "open": false})");
    CHECK (app.desk.state()["audio"].isVoid());

    app.computer.busy.add ("Interface");
    app.told (R"({"do": "pick", "what": "output", "choice": "Interface"})");
    CHECK (app.desk.state()["message"]["title"] == "Interface can't be opened");
    app.told (R"({"do": "seen"})");
    CHECK (app.desk.state()["message"].isVoid());
}

TEST_CASE ("The interface starts a new session and goes back", "[appdesk]")
{
    App app;
    app.told (R"({"do": "new"})");
    CHECK (app.plugin.setting == 1);
    CHECK (static_cast<bool> (app.desk.state()["session"]["back"]));
    app.told (R"({"do": "back"})");
    CHECK (app.plugin.setting == 7);
}

TEST_CASE ("The interface dresses the app's title bar in the look's colour", "[appdesk]")
{
    App app;
    app.told (R"({"do": "wear", "ground": "#f4EDe0"})");
    REQUIRE (app.worn.size() == 1);
    CHECK (app.worn[0] == juce::Colour (0xfff4ede0));

    CHECK (isDark (juce::Colour (0xff141619)));
    CHECK_FALSE (isDark (app.worn[0]));

    // Nothing else is a colour, or a thing to do.
    for (const auto* odd : { R"({"do": "wear"})", R"({"do": "wear", "ground": "#f4e"})", R"({"do": "wear", "ground": "#f4ede0ff"})",
                             R"({"do": "wear", "ground": "f4ede0"})", R"({"do": "wear", "ground": "#xyzxyz"})", R"({"do": "quit"})", "{}", "[]", "3" })
        app.told (odd);

    CHECK (app.worn.size() == 1);
    CHECK (app.plugin.setting == 7);
    CHECK (app.desk.state()["input"] == "off");
}

TEST_CASE ("The app gives the plugin what its window offers, and a DAW gives none", "[appdesk]")
{
    App app;
    DrenchedProcessor plugin;
    CHECK (plugin.app() == nullptr);

    app.desk.giveTo (app.plugin); // no Drenched
    app.desk.giveTo (plugin);
    CHECK (plugin.app() == &app.desk);
}

TEST_CASE ("The app's window opens where it was, wholly on the screen", "[appdesk]")
{
    using Area = juce::Rectangle<int>;
    constexpr auto titleBar = 32;
    const Area size { 1200, 796 }, screen { 0, 25, 1920, 1015 };

    CHECK (AppWindow::place (size, juce::Point<int> { 300, 100 }, screen) == Area { 300, 100, 1200, 796 });

    const auto middle = AppWindow::place (size, {}, screen);
    CHECK (middle.getCentreX() == screen.getCentreX());
    CHECK (middle.withTop (middle.getY() - titleBar).getCentreY() == screen.getCentreY());

    // Left on a screen that has gone, or mostly off one.
    for (const auto last : { juce::Point<int> { 3000, 100 }, { -900, 200 }, { 200, 1000 }, { 200, -400 } })
    {
        const auto placed = AppWindow::place (size, last, screen);
        CHECK (placed.getWidth() == size.getWidth());
        CHECK (placed.getHeight() == size.getHeight());
        CHECK (screen.contains (placed.withTop (placed.getY() - titleBar)));
    }
}

TEST_CASE ("The app's window keeps its place, its shape and its colour", "[appdesk][display]")
{
    if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
    {
        REQUIRE (std::getenv ("DRENCHED_NEEDS_DISPLAY") == nullptr);
        SKIP ("no display");
    }

    testing::PretendedPlugin plugin;
    juce::PropertySet settings;
    auto timesClosed = 0;

    {
        AppWindow window (plugin, settings, [&] { ++timesClosed; });
        CHECK (window.isVisible());
        CHECK (window.isUsingNativeTitleBar());
        CHECK (window.getWidth() == 300);
        CHECK (window.getHeight() == 200);
        REQUIRE (plugin.getActiveEditor() != nullptr);

        // The keyboard is the interface's, whenever the system gives it to the window.
        for (int times = 0; times < 2; ++times)
        {
            window.getPeer()->handleFocusGain();
            CHECK (plugin.getActiveEditor()->hasKeyboardFocus (false));
            window.getPeer()->handleFocusLoss();
            CHECK_FALSE (plugin.getActiveEditor()->hasKeyboardFocus (true));
        }

        // The window follows the interface, and the interface the window.
        plugin.getActiveEditor()->setSize (360, 240);
        CHECK (window.getWidth() == 360);
        CHECK (window.getHeight() == 240);
        window.setSize (300, 200);
        CHECK (plugin.getActiveEditor()->getWidth() == 300);
        CHECK (plugin.getActiveEditor()->getHeight() == 200);

        window.setTopLeftPosition (120, 90);
        window.wear (juce::Colour (0xfff4ede0));
        window.closeButtonPressed();
        CHECK (timesClosed == 1);
    }

    CHECK (plugin.getActiveEditor() == nullptr);
    AppWindow again (plugin, settings, [] {});
    CHECK (again.getX() == 120);
    CHECK (again.getY() == 90);
    CHECK (again.getBackgroundColour() == juce::Colour (0xfff4ede0));
}

TEST_CASE ("The app's window counts neither its title bar nor its edges into its shape", "[appdesk][display]")
{
    if (juce::Desktop::getInstance().getDisplays().displays.isEmpty())
    {
        REQUIRE (std::getenv ("DRENCHED_NEEDS_DISPLAY") == nullptr);
        SKIP ("no display");
    }

    testing::PretendedPlugin plugin; // three to two, from 150 x 100 to 6000 x 4000
    juce::PropertySet settings;
    AppWindow window (plugin, settings, [] {});
    const auto frame = frameOf (window);
    const auto& peer = *window.getPeer();
    CHECK (frame.getTop() > 0);

    // As a corner is dragged, the system asks for the whole window.
    const auto dragged = [&] (int width, int height)
    {
        const auto whole = frame.addedTo (window.getBounds());
        auto asked = whole.withSize (frame.getLeftAndRight() + width, frame.getTopAndBottom() + height);
        peer.getConstrainer()->checkBounds (asked, whole, whole.expanded (10000), false, false, true, true);
        CHECK (asked.getPosition() == whole.getPosition());
        return sizeOf (frame.subtractedFrom (asked));
    };

    CHECK (dragged (450, 10) == "450 x 300");
    CHECK (dragged (10, 390) == "585 x 390");
    CHECK (dragged (10, 10) == "150 x 100");
    CHECK (dragged (9000, 9000) == "6000 x 4000");

    // Nor does it on a Mac when its green button makes it as large as the screen has room for.
    const auto screen = juce::Desktop::getInstance().getDisplays().getDisplayForRect (window.getScreenBounds())->userBounds.toNearestInt();
    const auto* const shape = dynamic_cast<const WindowShape*> (peer.getConstrainer());
    REQUIRE (shape != nullptr);
    const auto largest = shape->largestIn (screen), inside = frame.subtractedFrom (largest);
    INFO ("on a screen of " << sizeOf (screen) << " it is " << sizeOf (largest));
    CHECK (sizeOf (inside.withHeight (juce::roundToInt (inside.getWidth() / 1.5))) == sizeOf (inside));
    CHECK (largest.getWidth() <= screen.getWidth());
    CHECK (largest.getHeight() <= screen.getHeight());
    CHECK ((largest.getWidth() == screen.getWidth() || largest.getHeight() == screen.getHeight()));
    CHECK (shape->getMaximumWidth() == largest.getWidth());
    CHECK (shape->getMaximumHeight() == largest.getHeight());

   #if JUCE_MAC
    testing::pressGreenButton (*window.getPeer());
    CHECK (sizeOf (window.getBounds()) == sizeOf (inside));
    CHECK (screen.contains (frame.addedTo (window.getBounds())));
   #endif
}

TEST_CASE ("A window grows in its shape as far as a screen has room for it", "[appdesk]")
{
    juce::Component window;
    juce::ComponentBoundsConstrainer inside;
    inside.setSizeLimits (150, 100, 3000, 2000);
    inside.setFixedAspectRatio (1.5);
    const WindowShape shape (window, inside);

    CHECK (sizeOf (shape.largestIn ({ 0, 25, 1440, 876 })) == "1314 x 876"); // as high as the screen
    CHECK (sizeOf (shape.largestIn ({ -900, 0, 900, 1600 })) == "900 x 600"); // as wide
    CHECK (sizeOf (shape.largestIn ({ 0, 0, 5120, 2880 })) == "3000 x 2000"); // as large as it goes
    CHECK (sizeOf (shape.largestIn ({ 0, 0, 120, 90 })) == "150 x 100"); // no smaller, too large as that is
}
