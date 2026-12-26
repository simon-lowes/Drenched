#pragma once

#include "PluginTestHelpers.h"

#include <PageMessages.h>

#include <utility>
#include <vector>

namespace testing
{
    /** Stands in for the plugin window behind PageMessages: records what the messages ask of
        it, and keeps a clipboard of its own so the computer's is never touched. */
    struct FakeWindow final : drenched::PageMessages::Window
    {
        void send (const juce::Identifier& event, const juce::var& payload) override { sent.emplace_back (event.toString(), payload); }
        void pageReady() override { ++ready; }
        void interfaceChanged() override { ++interface; }
        void captureChanged() override { ++capture; }
        void displaysOpened (bool open) override { displays.push_back (open); }
        void openDisplayWindow (const juce::String& view) override { displayViews.push_back (view); }
        void chooseImpulseResponse (bool keep) override { chosen.push_back (keep ? "keep" : "new"); }
        juce::File ownIrFolder() override { return irFolder; }
        void chooseOwnIrFolder() override { chosen.push_back ("folder"); }
        void chooseRecordingToMatch() override { chosen.push_back ("match"); }
        void chooseRecordingToCapture (bool clap) override { chosen.push_back (clap ? "clap" : "sweep"); }
        void choosePhoto() override { chosen.push_back ("photo"); }
        void chooseOwnPicture() override { chosen.push_back ("picture"); }
        void lookChosen (const juce::String& skin) override { looks.add (skin); }
        void tipsSeen() override { ++tips; }
        void prefsChanged (const juce::var& p) override { prefs.push_back (p); }
        juce::StringArray recentSpaces() override { return recent; }
        void spaceUsed (const juce::String& id) override { recent.insert (0, id); }
        drenched::StartingPreset startingPreset() override { return starting; }
        void startingPresetChosen (const drenched::StartingPreset& preset) override { starting = preset; }
        void openInBrowser (const juce::URL& url) override { opened.add (url.toString (true)); }
        void showFolder (const juce::File& folder) override { opened.add (folder.getFullPathName()); }
        void copyToClipboard (const juce::String& text) override { clipboard = text; }
        juce::String clipboardText() override { return clipboard; }
        void passKey (const drenched::HostKeys::Key& key) override { keys.push_back (key); }
        void cornerDragged (Corner what) override { corner.push_back (what); }

        /** How many times anything at all was asked. */
        size_t calls() const
        {
            return sent.size() + static_cast<size_t> (ready + interface + capture + tips) + displays.size() + displayViews.size() + chosen.size() + prefs.size() + keys.size()
                 + static_cast<size_t> (looks.size() + opened.size()) + (clipboard.isEmpty() ? 0u : 1u);
        }

        std::vector<std::pair<juce::String, juce::var>> sent;
        int ready = 0, interface = 0, capture = 0, tips = 0;
        std::vector<bool> displays;
        std::vector<juce::String> displayViews;
        std::vector<juce::var> prefs;
        std::vector<drenched::HostKeys::Key> keys;
        std::vector<Corner> corner;
        drenched::StartingPreset starting;
        std::vector<juce::String> chosen;
        juce::StringArray looks, opened, recent;
        juce::String clipboard;
        juce::File irFolder;
    };

    /** A message as the page sends it: through JSON, so numbers, true and null arrive as
        they do from the web view. */
    inline juce::var fromPage (const juce::String& json)
    {
        return juce::JSON::parse (json);
    }
}
