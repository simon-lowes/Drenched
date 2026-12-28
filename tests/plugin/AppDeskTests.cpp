#include "PluginTestHelpers.h"
#include "PretendedComputer.h"
#include "PretendedPlugin.h"

#include <AppDesk.h>
#include <AppWindow.h>
#include <PluginProcessor.h>
#include <TitleBar.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdlib>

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
        window.setSize (300, 200);
        CHECK (plugin.getActiveEditor()->getWidth() == 300);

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
