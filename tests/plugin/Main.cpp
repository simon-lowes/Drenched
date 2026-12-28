#include "PluginTestHelpers.h"

#include <NewerSpaces.h>

#include <catch2/catch_session.hpp>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <iostream>

#if JUCE_LINUX
 #include <xcb/xcb.h>

 #include <cstdint>
 #include <memory>
 #include <string_view>
#endif

namespace
{
    /** JUCE's assertions, and the leaks its leak detector finds, reach the logger in a
        Debug build (JUCE_LOG_ASSERTIONS, set in the top-level CMakeLists.txt), and are
        only printed: JUCE carries on. Here one a test didn't expect (see
        testing::ExpectJuceAssertions) fails the run. The tests carry on to the end, which
        then fails; one after the tests, as a leak found when the program closes is,
        ends it at once with an error. CTest runs each test case on its own, so it knows
        which one it was. Release builds have no assertions, so nothing changes there. */
    class AssertionLog final : public juce::Logger
    {
    public:
        void logMessage (const juce::String& message) override
        {
            std::cerr << message << std::endl;

            if (! message.startsWith ("JUCE Assertion failure"))
                return;

            if (testing::ExpectJuceAssertions::active())
                return;

            unexpected.fetch_add (1);

            if (finished.load())
            {
                std::cerr << "An unexpected JUCE assertion after the tests finished (a leak?)" << std::endl;
                std::_Exit (EXIT_FAILURE);
            }
        }

        std::atomic<int> unexpected { 0 };
        std::atomic<bool> finished { false };
    };

   #if JUCE_LINUX
    /** JUCE asks the X server for names that every window manager brings, and the server ends
        a program that uses one it doesn't know. Under Xvfb, where the tests that open a window
        run, there is no window manager, so the tests bring the names. They last for as long as
        somebody is connected to the server, so this is. */
    class WindowManagersNames final
    {
    public:
        WindowManagersNames()
        {
            for (const std::string_view name : { "WM_PROTOCOLS", "WM_STATE", "_NET_WM_STATE" })
            {
                const auto asked = xcb_intern_atom (server.get(), false, static_cast<std::uint16_t> (name.size()), name.data());
                std::free (xcb_intern_atom_reply (server.get(), asked, nullptr));
            }
        }

    private:
        std::unique_ptr<xcb_connection_t, decltype (&xcb_disconnect)> server { xcb_connect (nullptr, nullptr), &xcb_disconnect };
    };
   #endif
}

/** The tests run on the message thread, as a host calls a plugin's state and setup
    functions. Waiting on a dispatch loop from another thread hangs on macOS, where the
    loop needs a full application. Nothing runs the loop by itself: tests that need what
    the plugin hands to the message thread run it with testing::pumpUntil (MessageLoop.h),
    on Linux and Windows. */
int main (int argc, char* argv[])
{
    // Plugins made by the tests leave crash reports alone (CrashReportTests.cpp sets the
    // handler up in child processes of its own). DRENCHED_CRASH_REPORTS=1 turns them on.
   #if JUCE_WINDOWS
    if (std::getenv ("DRENCHED_CRASH_REPORTS") == nullptr)
        _putenv_s ("DRENCHED_CRASH_REPORTS", "0");
   #else
    setenv ("DRENCHED_CRASH_REPORTS", "0", 0);
   #endif

    // A write to a pipe or socket whose other end has closed raises SIGPIPE, which ends
    // the process. JUCE's message queue on Linux is a socketpair, and twice in the
    // sanitizer job (2026-11-05, 2026-12-06) a test case died this way as it closed, with
    // no sanitizer report: a message posted after the queue's reading end had gone.
    // Ignored, that late write fails with EPIPE, which JUCE's postMessage already
    // disregards (it never reads write's result).
   #if ! JUCE_WINDOWS
    std::signal (SIGPIPE, SIG_IGN);
   #endif

    // Newer spaces are never looked for online, nor read from this computer's own folder:
    // a session naming a space the tests haven't got looks in a folder that isn't there
    // (one per run, as test cases run as processes side by side), quickly.
    drenched::newerSpaces::useForTesting ("file:///drenched-tests-no-newer-spaces/",
                                juce::File::getSpecialLocation (juce::File::tempDirectory)
                                    .getChildFile ("drenched-tests-newer-spaces-" + juce::Uuid().toString()));

    // Never deleted: the leak detector reports once main has returned.
    static auto* const log = new AssertionLog();
    juce::Logger::setCurrentLogger (log);

   #if JUCE_LINUX
    const WindowManagersNames names;
   #endif

    auto result = 0;

    {
        juce::ScopedJuceInitialiser_GUI juce;
        result = Catch::Session().run (argc, argv);
    }

    if (const auto count = log->unexpected.load(); count > 0)
    {
        std::cerr << count << " unexpected JUCE assertion" << (count == 1 ? "" : "s") << " (see above)" << std::endl;

        if (result == 0)
            result = EXIT_FAILURE;
    }

    log->finished.store (true);
    return result;
}
