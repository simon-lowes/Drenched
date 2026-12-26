#include "HostKeys.h"

#include <cstdint>
#include <cstdlib>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif JUCE_LINUX
 #include <xcb/xcb.h>
#endif

namespace drenched
{

namespace
{
    struct Place
    {
        const char* code;
        int evdev, scan;
        bool extended;
    };

    /** A key of the first PC keyboards: Linux numbers it by its scan code. */
    constexpr Place first (const char* code, int number) { return { code, number, number, false }; }

    /** A key later keyboards added beside one of those, whose scan code it has with a prefix. */
    constexpr Place added (const char* code, int evdev, int scan) { return { code, evdev, scan, true }; }

    /*  The keys the host may be given, by the page's names for their places on the keyboard
        (HOST_KEY in app.js has the same ones). Not here: Tab, which moves round the window's
        own controls; the keys that do nothing alone; and those the system uses itself. */
    constexpr Place places[] {
        first ("Escape", 1),
        first ("Digit1", 2), first ("Digit2", 3), first ("Digit3", 4), first ("Digit4", 5), first ("Digit5", 6),
        first ("Digit6", 7), first ("Digit7", 8), first ("Digit8", 9), first ("Digit9", 10), first ("Digit0", 11),
        first ("Minus", 12), first ("Equal", 13), first ("Backspace", 14),
        first ("KeyQ", 16), first ("KeyW", 17), first ("KeyE", 18), first ("KeyR", 19), first ("KeyT", 20),
        first ("KeyY", 21), first ("KeyU", 22), first ("KeyI", 23), first ("KeyO", 24), first ("KeyP", 25),
        first ("BracketLeft", 26), first ("BracketRight", 27), first ("Enter", 28),
        first ("KeyA", 30), first ("KeyS", 31), first ("KeyD", 32), first ("KeyF", 33), first ("KeyG", 34),
        first ("KeyH", 35), first ("KeyJ", 36), first ("KeyK", 37), first ("KeyL", 38),
        first ("Semicolon", 39), first ("Quote", 40), first ("Backquote", 41), first ("Backslash", 43),
        first ("KeyZ", 44), first ("KeyX", 45), first ("KeyC", 46), first ("KeyV", 47), first ("KeyB", 48),
        first ("KeyN", 49), first ("KeyM", 50), first ("Comma", 51), first ("Period", 52), first ("Slash", 53),
        first ("NumpadMultiply", 55), first ("Space", 57),
        first ("F1", 59), first ("F2", 60), first ("F3", 61), first ("F4", 62), first ("F5", 63),
        first ("F6", 64), first ("F7", 65), first ("F8", 66), first ("F9", 67), first ("F10", 68),
        first ("Numpad7", 71), first ("Numpad8", 72), first ("Numpad9", 73), first ("NumpadSubtract", 74),
        first ("Numpad4", 75), first ("Numpad5", 76), first ("Numpad6", 77), first ("NumpadAdd", 78),
        first ("Numpad1", 79), first ("Numpad2", 80), first ("Numpad3", 81), first ("Numpad0", 82), first ("NumpadDecimal", 83),
        first ("IntlBackslash", 86), first ("F11", 87), first ("F12", 88),

        added ("NumpadEnter", 96, 0x1c), added ("NumpadDivide", 98, 0x35),
        added ("Home", 102, 0x47), added ("ArrowUp", 103, 0x48), added ("PageUp", 104, 0x49),
        added ("ArrowLeft", 105, 0x4b), added ("ArrowRight", 106, 0x4d),
        added ("End", 107, 0x4f), added ("ArrowDown", 108, 0x50), added ("PageDown", 109, 0x51),
        added ("Insert", 110, 0x52), added ("Delete", 111, 0x53),

        { "F13", 183, 0x64, false }, { "F14", 184, 0x65, false }, { "F15", 185, 0x66, false }, { "F16", 186, 0x67, false },
        { "F17", 187, 0x68, false }, { "F18", 188, 0x69, false }, { "F19", 189, 0x6a, false }, { "F20", 190, 0x6b, false },
        { "F21", 191, 0x6c, false }, { "F22", 192, 0x6d, false }, { "F23", 193, 0x6e, false }, { "F24", 194, 0x76, false },
    };
}

std::optional<HostKeys::Key> HostKeys::read (const juce::var& message)
{
    const auto code = message["code"].toString();
    const auto number = message["keyCode"];

    // 229 is a key an input method is still making something of. 0 is one the web view has
    // no number for, as WebKitGTK has none for some letters: X goes by the key's place alone.
    if (! number.isInt() || static_cast<int> (number) < 0 || static_cast<int> (number) > 254 || static_cast<int> (number) == 229)
        return {};

    for (const auto& place : places)
    {
        if (code != place.code)
            continue;

        Key key;
        key.evdev = place.evdev;
        key.scan = place.scan;
        key.extended = place.extended;
        key.virtualKey = number;
        key.down = message["down"];
        key.repeat = key.down && static_cast<bool> (message["repeat"]);
        key.shift = message["shift"];
        key.control = message["ctrl"];
        key.alt = message["alt"];
        key.command = message["meta"];
        return key;
    }

    return {};
}

juce::StringArray HostKeys::codes()
{
    juce::StringArray all;

    for (const auto& place : places)
        all.add (place.code);

    return all;
}

//==============================================================================
#if JUCE_LINUX

/*  A connection to the X server of this class's own, through XCB rather than Xlib: a window of
    the host's can go away at any moment, and an error about one on a connection of Xlib's
    goes to whatever error handler the process has, which in a GTK host quits the host. Here
    errors come back as answers. libxcb is loaded as JUCE loads the other X libraries, so a
    computer without one can still load the plugin. */
struct HostKeys::Server
{
    Server()
    {
        load (connect, "xcb_connect");
        load (failed, "xcb_connection_has_error");
        load (disconnect, "xcb_disconnect");
        load (generateId, "xcb_generate_id");
        load (createWindow, "xcb_create_window");
        load (changeProperty, "xcb_change_property_checked");
        load (internAtom, "xcb_intern_atom");
        load (internAtomReply, "xcb_intern_atom_reply");
        load (getProperty, "xcb_get_property");
        load (getPropertyReply, "xcb_get_property_reply");
        load (queryTree, "xcb_query_tree");
        load (queryTreeReply, "xcb_query_tree_reply");
        load (queryPointer, "xcb_query_pointer");
        load (queryPointerReply, "xcb_query_pointer_reply");
        load (sendEvent, "xcb_send_event_checked");
        load (requestCheck, "xcb_request_check");
        load (pollForEvent, "xcb_poll_for_event");

        if (! loaded)
            return;

        // Never null, even when there is no server to reach.
        connection = connect (nullptr, nullptr);

        if (usable())
        {
            const juce::String name ("WM_STATE");

            if (const auto atom = owned (internAtomReply (connection, internAtom (connection, 0, static_cast<std::uint16_t> (name.length()), name.toRawUTF8()), nullptr)))
                windowState = atom->atom;
        }
    }

    ~Server()
    {
        if (connection != nullptr)
            disconnect (connection);
    }

    bool usable() const { return connection != nullptr && failed (connection) == 0; }

    bool send (const Key& key, xcb_window_t ours)
    {
        const auto host = usable() ? hostWindowAround (ours) : xcb_window_t { XCB_NONE };

        if (host == XCB_NONE)
            return false;

        const auto pointer = owned (queryPointerReply (connection, queryPointer (connection, host), nullptr));

        if (pointer == nullptr)
            return false;

        // The keys held come from the page, as they were when this one was pressed; Caps Lock,
        // Num Lock and the keyboard's layout from the server.
        constexpr std::uint16_t locks = XCB_KEY_BUT_MASK_LOCK | XCB_KEY_BUT_MASK_MOD_2 | XCB_KEY_BUT_MASK_MOD_3 | XCB_KEY_BUT_MASK_MOD_5;
        constexpr std::uint16_t layout = 0x6000;
        const auto state = (pointer->mask & (locks | layout)) | (key.shift ? XCB_KEY_BUT_MASK_SHIFT : 0) | (key.control ? XCB_KEY_BUT_MASK_CONTROL : 0)
                         | (key.alt ? XCB_KEY_BUT_MASK_MOD_1 : 0) | (key.command ? XCB_KEY_BUT_MASK_MOD_4 : 0);

        xcb_key_press_event_t event {};
        event.response_type = key.down ? XCB_KEY_PRESS : XCB_KEY_RELEASE;
        event.detail = static_cast<xcb_keycode_t> (key.evdev + 8);
        event.time = now (pointer->root);
        event.root = pointer->root;
        event.event = host;
        event.root_x = pointer->root_x;
        event.root_y = pointer->root_y;
        event.event_x = pointer->win_x;
        event.event_y = pointer->win_y;
        event.state = static_cast<std::uint16_t> (state);
        event.same_screen = 1;

        // With no event mask it goes to the program that made the window: the host.
        const auto sent = sendEvent (connection, 0, host, XCB_EVENT_MASK_NO_EVENT, reinterpret_cast<const char*> (&event));
        return owned (requestCheck (connection, sent)) == nullptr && usable();
    }

private:
    struct Free
    {
        void operator() (void* answer) const { std::free (answer); }
    };

    /** XCB's answers are the caller's to free. */
    template <typename Answer>
    static std::unique_ptr<Answer, Free> owned (Answer* answer) { return std::unique_ptr<Answer, Free> (answer); }

    template <typename Function>
    void load (Function*& function, const char* name)
    {
        function = library.getFunction<Function> (name);
        loaded = loaded && function != nullptr;
    }

    /** The host's window that ours is in: the nearest round it that the window manager looks after
        (those have a WM_STATE), or the outermost when it looks after none of them. None when
        ours is that window itself. */
    xcb_window_t hostWindowAround (xcb_window_t ours)
    {
        for (auto window = ours;;)
        {
            const auto stateAsked = getProperty (connection, 0, window, windowState, XCB_GET_PROPERTY_TYPE_ANY, 0, 0);
            const auto treeAsked = queryTree (connection, window);
            const auto state = owned (getPropertyReply (connection, stateAsked, nullptr));
            const auto tree = owned (queryTreeReply (connection, treeAsked, nullptr));

            if (tree == nullptr)
                return XCB_NONE;

            const auto managed = state != nullptr && state->type != XCB_NONE;

            if (managed || tree->parent == tree->root || tree->parent == XCB_NONE)
                return window != ours ? window : xcb_window_t { XCB_NONE };

            window = tree->parent;
        }
    }

    /** The server's clock, which key events carry: some hosts tell a key held from one pressed
        twice by it. The server tells the time only in events, so a window that is never shown
        has a property changed (by nothing at all) to be told of it. */
    xcb_timestamp_t now (xcb_window_t root)
    {
        if (timeWindow == XCB_NONE)
        {
            const std::uint32_t wanted = XCB_EVENT_MASK_PROPERTY_CHANGE;
            timeWindow = generateId (connection);
            createWindow (connection, 0, timeWindow, root, -1, -1, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &wanted);
        }

        owned (requestCheck (connection, changeProperty (connection, XCB_PROP_MODE_APPEND, timeWindow, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8, 0, nullptr)));

        // By the time the server has answered for the change, the event it made has come too.
        xcb_timestamp_t time = XCB_CURRENT_TIME;

        while (const auto event = owned (pollForEvent (connection)))
            if ((event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY)
                time = reinterpret_cast<const xcb_property_notify_event_t*> (event.get())->time;

        return time;
    }

    juce::DynamicLibrary library { "libxcb.so.1" };
    bool loaded = true;

    decltype (xcb_connect)* connect = nullptr;
    decltype (xcb_connection_has_error)* failed = nullptr;
    decltype (xcb_disconnect)* disconnect = nullptr;
    decltype (xcb_generate_id)* generateId = nullptr;
    decltype (xcb_create_window)* createWindow = nullptr;
    decltype (xcb_change_property_checked)* changeProperty = nullptr;
    decltype (xcb_intern_atom)* internAtom = nullptr;
    decltype (xcb_intern_atom_reply)* internAtomReply = nullptr;
    decltype (xcb_get_property)* getProperty = nullptr;
    decltype (xcb_get_property_reply)* getPropertyReply = nullptr;
    decltype (xcb_query_tree)* queryTree = nullptr;
    decltype (xcb_query_tree_reply)* queryTreeReply = nullptr;
    decltype (xcb_query_pointer)* queryPointer = nullptr;
    decltype (xcb_query_pointer_reply)* queryPointerReply = nullptr;
    decltype (xcb_send_event_checked)* sendEvent = nullptr;
    decltype (xcb_request_check)* requestCheck = nullptr;
    decltype (xcb_poll_for_event)* pollForEvent = nullptr;

    xcb_connection_t* connection = nullptr;
    xcb_atom_t windowState = XCB_NONE;
    xcb_window_t timeWindow = XCB_NONE;

    JUCE_DECLARE_NON_COPYABLE (Server)
};

bool HostKeys::pass (const Key& key, void* pluginWindow)
{
    // Made again if the connection was lost.
    if (server == nullptr || ! server->usable())
        server = std::make_unique<Server>();

    return server->send (key, static_cast<xcb_window_t> (reinterpret_cast<std::uintptr_t> (pluginWindow)));
}

#else

struct HostKeys::Server {};

bool HostKeys::pass ([[maybe_unused]] const Key& key, [[maybe_unused]] void* pluginWindow)
{
   #if JUCE_WINDOWS
    // As a JUCE window hands on a key that nothing in it has used: posted to the window it is in.
    const auto host = GetAncestor (static_cast<HWND> (pluginWindow), GA_PARENT);

    if (host == nullptr || host == GetDesktopWindow() || key.virtualKey == 0)
        return false;

    const auto system = (key.alt && ! key.control) || key.virtualKey == VK_F10;
    const auto message = key.down ? (system ? WM_SYSKEYDOWN : WM_KEYDOWN) : (system ? WM_SYSKEYUP : WM_KEYUP);

    // One press, the key's place, whether Alt is held, whether it was down before, and
    // whether it is coming up.
    auto details = std::uint32_t { 1 } | static_cast<std::uint32_t> (key.scan) << 16;
    details |= key.extended ? 1u << 24 : 0u;
    details |= key.alt ? 1u << 29 : 0u;
    details |= key.repeat || ! key.down ? 1u << 30 : 0u;
    details |= ! key.down ? 1u << 31 : 0u;

    return PostMessageW (host, static_cast<UINT> (message), static_cast<WPARAM> (key.virtualKey), static_cast<LPARAM> (details)) != 0;
   #else
    return false;
   #endif
}

#endif

HostKeys::HostKeys() = default;
HostKeys::~HostKeys() = default;

} // namespace drenched
