#pragma once

#include "DisplayWindow.h"
#include "InterfacePage.h"
#include "PageMessages.h"
#include "ParameterWatch.h"
#include "PluginProcessor.h"
#include "WindowSize.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <set>

namespace drenched
{

/** The plugin window: one web view showing the interface in source/ui, with every skin.

    The page owns the drawing and the interaction. This class owns the bridge: it serves the
    page's files from the binary, pushes parameter and session state to the page, and turns
    the page's events into parameter changes, gestures and saved interface state (what each
    event does is in PageMessages, which this window serves). */
class DrenchedEditor final : public juce::AudioProcessorEditor,
                             private PageMessages::Window,
                             private juce::ValueTree::Listener,
                             private juce::AsyncUpdater,
                             private juce::ChangeListener,
                             private juce::Timer
{
public:
    explicit DrenchedEditor (DrenchedProcessor&);
    ~DrenchedEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void focusGained (FocusChangeType) override;

private:
    /** Takes a width, or what there is room for on the screen this point is on. */
    void open (int width, juce::Point<int> where);

    /** Hands the keyboard on to the page, if this window has it. */
    void keyboardToPage();

    juce::WebBrowserComponent::Options pageOptions();
    juce::WebBrowserComponent::Options makeOptions();
    std::optional<juce::WebBrowserComponent::Resource> getResource (const juce::String& url) const;

    juce::var parameterValues (bool onlyChanged);
    juce::var uiValues();
    juce::var displayValues();
    void sendFullState();

    // PageMessages::Window
    void send (const juce::Identifier& event, const juce::var& payload) override;
    void pageReady() override;
    void interfaceChanged() override;
    void captureChanged() override;
    void displaysOpened (bool open) override;
    void openDisplayWindow (const juce::String& view) override;
    void chooseImpulseResponse (bool keepSettings) override;
    juce::File ownIrFolder() override;
    void chooseOwnIrFolder() override;
    void chooseRecordingToMatch() override;
    void chooseRecordingToCapture (bool clap) override;
    void choosePhoto() override;
    void chooseOwnPicture() override;
    void lookChosen (const juce::String& skin) override;
    void tipsSeen() override;
    void prefsChanged (const juce::var& prefs) override;
    juce::StringArray recentSpaces() override;
    void spaceUsed (const juce::String& id) override;
    StartingPreset startingPreset() override;
    void startingPresetChosen (const StartingPreset&) override;
    void openInBrowser (const juce::URL&) override;
    void showFolder (const juce::File&) override;
    void copyToClipboard (const juce::String&) override;
    juce::String clipboardText() override;
    void passKey (const HostKeys::Key&) override;
    void cornerDragged (Corner) override;

    void sendDisplays();
    void sendToDisplays (const juce::Identifier& event, const juce::var& payload);
    void sendCaptureStatus();
    void sendLicenceStatus();
    void sendApp();
    void keepWidth();

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeRedirected (juce::ValueTree&) override;
    void handleAsyncUpdate() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    DrenchedProcessor& processor;
    juce::AudioProcessorValueTreeState& state;

    // The parameters are looked at every tick, not listened to (see ParameterWatch).
    ParameterWatch watch { state };
    std::atomic<bool> uiDirty { true };
    bool pageLoaded = false;
    std::array<float, 4> meterDb { -60.0f, -60.0f, -60.0f, -60.0f };
    std::array<float, maxChannels> speakerDb = [] { std::array<float, maxChannels> a {}; a.fill (-60.0f); return a; }();
    bool metersWereLive = false;
    int ticksSinceCpu = 0; // the CPU readout goes out at 4 Hz or less, levels or not

    // The decay displays, while the page has one open: the live spectrum every tick, and
    // the response's analysis whenever a new response plays.
    bool displaysOpen = false, analysing = false;
    std::uint64_t analysedVersion = 0;
    bool analysedAny = false;
    double sentShortened = 0.0;
    double sentTempo = 0.0;
    juce::String sentLayout;
    juce::String sentSidechain;
    juce::String sentGroupOuts; // the group outputs the page was last told of, as JSON
    juce::String lastCaptureStatus;
    juce::String sentApp; // the standalone app's controls as the page was last told of them, as JSON

    std::unique_ptr<juce::FileChooser> chooser;
    bool choosing = false;

    // Gives the host the keys the page has no use for.
    HostKeys hostKeys;

    WindowSize size { processor.app() != nullptr };

    /** Where the mouse took the page's corner, and the size of the window then. */
    juce::Point<int> cornerTakenAt;
    juce::Rectangle<int> sizeWhenTaken;

    // Report a bug's sender, shared by every window in the process.
    juce::SharedResourcePointer<ReportSender> reports;

    // What the page's events do. Before the web view, whose listeners call it.
    PageMessages messages;

    InterfacePage web;

    // The Waterfall in a window of its own, while it is open, and whether its page has loaded and
    // is still to be told of a change of the space or the look.
    std::unique_ptr<DisplayWindow> displayWindow;
    bool displayLoaded = false;
    std::atomic<bool> displayDirty { false };

    // Shown instead of the page where the system has no web view to show it in.
    std::unique_ptr<juce::Component> missingWebView;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrenchedEditor)
};

} // namespace drenched
