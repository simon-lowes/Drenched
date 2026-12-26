#include <HostKeys.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <vector>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif JUCE_LINUX
 #include <xcb/xcb.h>
#endif

using namespace drenched;

/*  The host's own keys (HostKeys.h): which of the page's messages are one, and that a key
    given to the host reaches the right one of its windows, whole. What a host does with it is
    its own affair; Ardour, Audacity and Qtractor were tried by hand.

    The tests that make windows need a display on Linux, and are skipped without one. CI runs
    them once more under Xvfb, with DRENCHED_NEEDS_DISPLAY set, where skipping is failing. */

namespace
{
    /** A key as the page tells of it. */
    juce::String told (const juce::String& code, int keyCode, const juce::String& more = "\"down\": true")
    {
        return "{\"code\": \"" + code + "\", \"keyCode\": " + juce::String (keyCode) + ", " + more + "}";
    }

    std::optional<HostKeys::Key> readOf (const juce::String& json)
    {
        return HostKeys::read (juce::JSON::parse (json));
    }

    HostKeys::Key keyOf (const juce::String& json)
    {
        const auto key = readOf (json);
        REQUIRE (key.has_value());
        return *key;
    }
}

TEST_CASE ("A key the page passes on is read whole", "[hostkeys]")
{
    const auto space = keyOf (told ("Space", 32, R"("down": true, "repeat": false, "shift": false, "ctrl": false, "alt": false, "meta": false)"));
    CHECK (space.evdev == 57);
    CHECK (space.scan == 57);
    CHECK_FALSE (space.extended);
    CHECK (space.virtualKey == 32);
    CHECK (space.down);
    CHECK_FALSE (space.repeat);
    CHECK_FALSE ((space.shift || space.control || space.alt || space.command));

    // The arrows and the keys over them share their scan codes with the number pad's.
    const auto home = keyOf (told ("Home", 36));
    const auto seven = keyOf (told ("Numpad7", 36));
    CHECK (home.scan == seven.scan);
    CHECK (home.extended);
    CHECK_FALSE (seven.extended);
    CHECK (home.evdev == 102);
    CHECK (seven.evdev == 71);

    CHECK (keyOf (told ("KeyZ", 90, R"("down": true, "ctrl": true)")).control);
    CHECK (keyOf (told ("KeyZ", 90, R"("down": true, "shift": true)")).shift);
    CHECK (keyOf (told ("KeyZ", 90, R"("down": true, "alt": true)")).alt);
    CHECK (keyOf (told ("KeyZ", 90, R"("down": true, "meta": true)")).command);
    CHECK (keyOf (told ("KeyZ", 90, R"("down": true, "repeat": true)")).repeat);

    // Coming up, it repeats nothing.
    const auto up = keyOf (told ("KeyZ", 90, R"("down": false, "repeat": true)"));
    CHECK_FALSE (up.down);
    CHECK_FALSE (up.repeat);

    // WebKitGTK has no number for some letters of other alphabets; X needs none.
    CHECK (keyOf (told ("Semicolon", 0)).evdev == 39);
}

TEST_CASE ("Every key has a place of its own on the keyboard", "[hostkeys]")
{
    const auto codes = HostKeys::codes();
    std::vector<int> numbers, scans;

    for (const auto& code : codes)
    {
        INFO (code);
        const auto key = keyOf (told (code, 65));

        CHECK ((key.evdev >= 1 && key.evdev <= 247)); // X has 8 more, in a byte
        CHECK ((key.scan >= 1 && key.scan <= 0x7f));

        const auto scan = key.scan + (key.extended ? 0x100 : 0);
        CHECK (std::find (numbers.begin(), numbers.end(), key.evdev) == numbers.end());
        CHECK (std::find (scans.begin(), scans.end(), scan) == scans.end());
        numbers.push_back (key.evdev);
        scans.push_back (scan);
    }

    CHECK (codes.size() == 26 + 10 + 24 + 4 + 6 + 4 + 16 + 12);
}

TEST_CASE ("What isn't a key for the host is not read as one", "[hostkeys]")
{
    // The page keeps these to itself: Tab goes round the window, and the rest do nothing alone.
    for (const auto* code : { "Tab", "ShiftLeft", "ControlLeft", "AltLeft", "MetaLeft", "CapsLock", "NumLock", "PrintScreen", "", "space", "Key", "KeyAA", "F0", "F25" })
    {
        INFO (code);
        CHECK_FALSE (readOf (told (code, 65)).has_value());
    }

    for (const auto number : { -1, 229, 255, 256, 100000 })
    {
        INFO (number);
        CHECK_FALSE (readOf (told ("KeyA", number)).has_value());
    }

    for (const auto* json : { "{}", "[]", "[1, 2]", "null", "\"Space\"", "32", R"({"code": "Space"})", R"({"code": "Space", "keyCode": "32"})", R"({"code": "Space", "keyCode": null})",
                              R"({"code": 57, "keyCode": 32})", R"({"code": ["Space"], "keyCode": 32})", R"({"keyCode": 32, "down": true})" })
    {
        INFO (json);
        CHECK_FALSE (readOf (json).has_value());
    }
}

//==============================================================================
#if JUCE_LINUX

namespace
{
    /** A host's end of it: a program of its own, as far as the X server can tell, with the
        windows that the plugin's is put in. */
    class XHost
    {
    public:
        XHost() : connection (xcb_connect (nullptr, nullptr))
        {
            // Xvfb starts afresh whenever its last program has gone, as it does between these
            // tests, and turns new ones away meanwhile.
            for (auto tries = 0; tries < 50 && std::getenv ("DISPLAY") != nullptr && xcb_connection_has_error (connection) != 0; ++tries)
            {
                juce::Thread::sleep (40);
                xcb_disconnect (connection);
                connection = xcb_connect (nullptr, nullptr);
            }

            if (xcb_connection_has_error (connection) != 0)
            {
                if (std::getenv ("DRENCHED_NEEDS_DISPLAY") != nullptr)
                    FAIL ("There is no X display here, and this run is for the tests that need one");

                SKIP ("There is no X display here");
            }

            root = xcb_setup_roots_iterator (xcb_get_setup (connection)).data->root;
        }

        ~XHost() { xcb_disconnect (connection); }

        /** A window in another. The window manager's are marked as it marks them. */
        xcb_window_t window (xcb_window_t in, bool managed = false)
        {
            const auto id = xcb_generate_id (connection);
            xcb_create_window (connection, XCB_COPY_FROM_PARENT, id, in, 5, 7, 40, 30, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, XCB_COPY_FROM_PARENT, 0, nullptr);

            if (managed)
            {
                auto* answer = xcb_intern_atom_reply (connection, xcb_intern_atom (connection, 0, 8, "WM_STATE"), nullptr);
                const std::uint32_t normal[] { 1, XCB_NONE };
                xcb_change_property (connection, XCB_PROP_MODE_REPLACE, id, answer->atom, answer->atom, 32, 2, normal);
                std::free (answer);
            }

            settle();
            return id;
        }

        void close (xcb_window_t id)
        {
            xcb_destroy_window (connection, id);
            settle();
        }

        /** The keys that have come to its windows since it last looked. */
        std::vector<xcb_key_press_event_t> keys()
        {
            settle();
            std::vector<xcb_key_press_event_t> all;

            while (auto* event = xcb_poll_for_event (connection))
            {
                const auto type = event->response_type & 0x7f;
                CHECK ((type == XCB_KEY_PRESS || type == XCB_KEY_RELEASE));
                all.push_back (*reinterpret_cast<const xcb_key_press_event_t*> (event));
                std::free (event);
            }

            return all;
        }

        xcb_window_t root = XCB_NONE;

    private:
        /** Waits until the server has done all it was asked. */
        void settle() { std::free (xcb_get_input_focus_reply (connection, xcb_get_input_focus (connection), nullptr)); }

        xcb_connection_t* connection;
    };

    void* handleOf (xcb_window_t window) { return reinterpret_cast<void*> (static_cast<std::uintptr_t> (window)); }

    int typeOf (const xcb_key_press_event_t& event) { return event.response_type & 0x7f; }
}

TEST_CASE ("On Linux a key goes to the host's window, not to one between", "[hostkeys][display]")
{
    XHost host;
    HostKeys keys;

    // As the window managers that draw a frame have it: frame, the host's window, what it keeps for
    // plugins, the plugin's.
    const auto frame = host.window (host.root);
    const auto outer = host.window (frame, true);
    const auto container = host.window (outer);
    const auto ours = host.window (container);

    REQUIRE (keys.pass (keyOf (told ("Space", 32)), handleOf (ours)));
    REQUIRE (keys.pass (keyOf (told ("Space", 32, R"("down": false)")), handleOf (ours)));

    const auto came = host.keys();
    REQUIRE (came.size() == 2);
    CHECK (typeOf (came[0]) == XCB_KEY_PRESS);
    CHECK (typeOf (came[1]) == XCB_KEY_RELEASE);

    for (const auto& event : came)
    {
        CHECK (event.event == outer);
        CHECK (event.root == host.root);
        CHECK (event.detail == 65); // the space bar, on any X server that reads its keyboard from the kernel
        CHECK ((event.state & (XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | XCB_MOD_MASK_4)) == 0);
        CHECK (event.same_screen == 1);
        CHECK (event.time != XCB_CURRENT_TIME);
    }

    CHECK (came[1].time >= came[0].time);
}

TEST_CASE ("On Linux the keys held with it go along", "[hostkeys][display]")
{
    XHost host;
    HostKeys keys;
    const auto outer = host.window (host.root, true);
    const auto ours = host.window (outer);

    const auto heldWith = [&] (const juce::String& held)
    {
        INFO (held);
        REQUIRE (keys.pass (keyOf (told ("KeyS", 83, "\"down\": true, \"" + held + "\": true")), handleOf (ours)));
        const auto came = host.keys();
        REQUIRE (came.size() == 1);
        CHECK (came[0].detail == 39);
        return came[0].state & (XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | XCB_MOD_MASK_4);
    };

    CHECK (heldWith ("shift") == XCB_MOD_MASK_SHIFT);
    CHECK (heldWith ("ctrl") == XCB_MOD_MASK_CONTROL);
    CHECK (heldWith ("alt") == XCB_MOD_MASK_1);
    CHECK (heldWith ("meta") == XCB_MOD_MASK_4);
}

TEST_CASE ("On Linux a key finds the host's window with no window manager running", "[hostkeys][display]")
{
    XHost host;
    HostKeys keys;
    const auto outer = host.window (host.root);
    const auto ours = host.window (host.window (outer));

    REQUIRE (keys.pass (keyOf (told ("Home", 36)), handleOf (ours)));
    const auto came = host.keys();
    REQUIRE (came.size() == 1);
    CHECK (came[0].event == outer);
    CHECK (came[0].detail == 110);
}

TEST_CASE ("On Linux a window that is in no host's keeps its keys", "[hostkeys][display]")
{
    XHost host;
    HostKeys keys;
    const auto space = keyOf (told ("Space", 32));

    // The standalone app's, with and without a window manager and its frame.
    const auto alone = host.window (host.root);
    const auto managed = host.window (host.root, true);
    const auto framed = host.window (host.window (host.root), true);

    CHECK_FALSE (keys.pass (space, handleOf (alone)));
    CHECK_FALSE (keys.pass (space, handleOf (managed)));
    CHECK_FALSE (keys.pass (space, handleOf (framed)));
    CHECK_FALSE (keys.pass (space, handleOf (host.root)));
    CHECK_FALSE (keys.pass (space, nullptr));
    CHECK (host.keys().empty());

    // One that has gone, and then one that hasn't.
    const auto outer = host.window (host.root, true);
    const auto gone = host.window (outer), ours = host.window (outer);
    host.close (gone);
    CHECK_FALSE (keys.pass (space, handleOf (gone)));
    CHECK (host.keys().empty());
    CHECK (keys.pass (space, handleOf (ours)));
    CHECK (host.keys().size() == 1);
}

#elif JUCE_WINDOWS

namespace
{
    /** A window of the test's own, never shown. */
    struct Window
    {
        explicit Window (HWND in, DWORD style)
            : handle (CreateWindowExW (0, L"STATIC", L"", style, 0, 0, 40, 30, in, nullptr, GetModuleHandleW (nullptr), nullptr))
        {
            REQUIRE (handle != nullptr);
        }

        ~Window() { DestroyWindow (handle); }

        HWND handle;

        JUCE_DECLARE_NON_COPYABLE (Window)
    };

    /** The key messages waiting for a window and for those inside it: Windows gives both at once. */
    std::vector<MSG> keysWithin (HWND window)
    {
        std::vector<MSG> all;
        MSG message;

        while (PeekMessageW (&message, window, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE) != 0)
            all.push_back (message);

        return all;
    }

    std::uint32_t detailsOf (const MSG& message) { return static_cast<std::uint32_t> (message.lParam); }
}

TEST_CASE ("On Windows a key goes to the window that the plugin's is in", "[hostkeys]")
{
    Window outer (nullptr, WS_OVERLAPPEDWINDOW);
    Window container (outer.handle, WS_CHILD);
    Window ours (container.handle, WS_CHILD);
    HostKeys keys;

    const auto passed = [&] (const juce::String& json)
    {
        INFO (json);
        REQUIRE (keys.pass (keyOf (json), ours.handle));
        const auto came = keysWithin (outer.handle);
        REQUIRE (came.size() == 1);
        CHECK (came[0].hwnd == container.handle);
        return came[0];
    };

    const auto down = passed (told ("Space", VK_SPACE));
    CHECK (down.message == WM_KEYDOWN);
    CHECK (down.wParam == VK_SPACE);
    CHECK (detailsOf (down) == 0x00390001u);

    CHECK (detailsOf (passed (told ("Space", VK_SPACE, R"("down": true, "repeat": true)"))) == 0x40390001u);

    const auto up = passed (told ("Space", VK_SPACE, R"("down": false)"));
    CHECK (up.message == WM_KEYUP);
    CHECK (detailsOf (up) == 0xc0390001u);

    // Home, not the number pad's 7.
    const auto home = passed (told ("Home", VK_HOME));
    CHECK (home.wParam == VK_HOME);
    CHECK (detailsOf (home) == 0x01470001u);

    // Alt, and F10 without it, are messages of their own kind.
    const auto alt = passed (told ("KeyF", 'F', R"("down": true, "alt": true)"));
    CHECK (alt.message == WM_SYSKEYDOWN);
    CHECK (detailsOf (alt) == 0x20210001u);
    CHECK (passed (told ("KeyF", 'F', R"("down": false, "alt": true)")).message == WM_SYSKEYUP);
    CHECK (passed (told ("KeyF", 'F', R"("down": true, "alt": true, "ctrl": true)")).message == WM_KEYDOWN);

    const auto f10 = passed (told ("F10", VK_F10));
    CHECK (f10.message == WM_SYSKEYDOWN);
    CHECK (detailsOf (f10) == 0x00440001u);
}

TEST_CASE ("On Windows a window that is in no host's keeps its keys", "[hostkeys]")
{
    Window alone (nullptr, WS_OVERLAPPEDWINDOW);
    HostKeys keys;

    CHECK_FALSE (keys.pass (keyOf (told ("Space", VK_SPACE)), alone.handle));
    CHECK_FALSE (keys.pass (keyOf (told ("Space", VK_SPACE)), nullptr));
    CHECK (keysWithin (alone.handle).empty());

    // A key Windows has no name for can't be posted.
    Window ours (alone.handle, WS_CHILD);
    CHECK_FALSE (keys.pass (keyOf (told ("Semicolon", 0)), ours.handle));
    CHECK (keysWithin (alone.handle).empty());
}

#endif
