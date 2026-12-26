#pragma once

#include <juce_core/juce_core.h>

#include <memory>
#include <optional>

namespace drenched
{

/** The host's own keys, pressed while Drenched's window has the keyboard: Space for play,
    Home for return to zero and so on.

    The interface is a web page, and on Windows and Linux a key that reaches the web view
    goes no further, whether the page has a use for it or not. So the page sends the plugin
    each key it has none for (hostKey in app.js), and this gives it to the host's window that
    Drenched's own is in, as though it had been pressed there. On a Mac the web view hands
    the keys the page leaves back to the host itself, and nothing comes here.

    Message thread only. */
class HostKeys
{
public:
    /** A key going down or coming up, as the page tells of it. */
    struct Key
    {
        int evdev = 0;          // Linux's number for the key (linux/input-event-codes.h)
        int scan = 0;           // Windows' scan code for it ...
        bool extended = false;  // ... and whether that one has the prefix E0
        int virtualKey = 0;     // Windows' name for what the key means now: the page's keyCode

        bool down = false;
        bool repeat = false;    // down already, and held
        bool shift = false, control = false, alt = false, command = false;
    };

    HostKeys();
    ~HostKeys();

    /** The key in a message of the page's, or nothing when it isn't one the host may have. */
    static std::optional<Key> read (const juce::var& message);

    /** The keys read() takes, by the page's names for them (KeyboardEvent.code). */
    static juce::StringArray codes();

    /** Gives the key to the host's window that a window of the plugin's is in. False when it
        is in none (the standalone app's window is its own), or the key couldn't be given. */
    bool pass (const Key& key, void* pluginWindow);

private:
    // Linux: a connection of its own to the X server, made when the first key is passed on.
    struct Server;
    std::unique_ptr<Server> server;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HostKeys)
};

} // namespace drenched
