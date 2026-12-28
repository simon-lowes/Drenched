#pragma once

#include "StartingPreset.h"
#include "ExportedIr.h"
#include "OwnFiles.h"
#include "DroppedFile.h"
#include "HeldControls.h"
#include "HostKeys.h"
#include "ParameterWatch.h"
#include "PluginProcessor.h"
#include "ReportSender.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace drenched
{

/** The events the window sends the page (source/ui/js/app.js listens for each). */
namespace PageEvents
{
    inline const juce::Identifier state { "state" };
    inline const juce::Identifier meters { "meters" };
    inline const juce::Identifier capture { "capture" };
    inline const juce::Identifier licence { "licence" };
    inline const juce::Identifier matched { "matched" };
    inline const juce::Identifier analysis { "analysis" };
    inline const juce::Identifier spectrum { "spectrum" };
    inline const juce::Identifier ringing { "ringing" };
    inline const juce::Identifier pasted { "pasted" };
    inline const juce::Identifier dropFailed { "dropFailed" };
    inline const juce::Identifier dropRead { "dropRead" };
    inline const juce::Identifier report { "report" };
    inline const juce::Identifier described { "described" };
    inline const juce::Identifier tempo { "tempo" };
    inline const juce::Identifier spots { "spots" };
    inline const juce::Identifier newer { "newer" };
    inline const juce::Identifier recent { "recent" };
    inline const juce::Identifier library { "library" };
    inline const juce::Identifier presets { "presets" };
    inline const juce::Identifier ownIrs { "irs" };
    inline const juce::Identifier ownIrDetails { "irsDetails" };
    inline const juce::Identifier history { "history" };
    inline const juce::Identifier listening { "listening" };
    inline const juce::Identifier app { "app" };

    /** Every one, for the record the interface tests check the page against. */
    inline juce::StringArray all()
    {
        return { state.toString(), meters.toString(), capture.toString(), licence.toString(), matched.toString(),
                 analysis.toString(), spectrum.toString(), pasted.toString(), dropFailed.toString(), dropRead.toString(), report.toString(),
                 described.toString(), tempo.toString(), spots.toString(), newer.toString(), recent.toString(),
                 library.toString(), presets.toString(), ownIrs.toString(), ownIrDetails.toString(), history.toString(), ringing.toString(),
                 listening.toString(), app.toString() };
    }
}

/** What the page's messages do: each event the page sends, turned into parameter changes,
    gestures, saved interface state and calls on the processor and the licence.

    This is the window's side of the bridge without the web view, so it can be tested on its
    own (tests/plugin/PageMessageTests.cpp). The few things only the window can do (send the
    page an event, open a file chooser, reach the clipboard or the browser, start its timer)
    it asks of its Window. DrenchedEditor registers a listener for every name in names().
    Message thread only. */
class PageMessages
{
public:
    /** What the messages need of the window. DrenchedEditor is one; tests fake it. */
    struct Window
    {
        virtual ~Window() = default;

        /** Sends the page an event (one of PageEvents). */
        virtual void send (const juce::Identifier& event, const juce::var& payload) = 0;

        /** The page has loaded: send it everything and start keeping it up to date. */
        virtual void pageReady() = 0;

        /** The interface state the page shows (the scenes, say) has changed. */
        virtual void interfaceChanged() = 0;

        /** A capture has started or stopped. */
        virtual void captureChanged() = 0;

        /** The decay displays have opened or closed. */
        virtual void displaysOpened (bool open) = 0;

        /** Opens the Waterfall in a window of its own, or brings it to the front: view is what
            its main panel shows first (energy, wave or early). */
        virtual void openDisplayWindow (const juce::String& view) = 0;

        /** Opens the file chooser for an impulse response (keep: a session's missing file). */
        virtual void chooseImpulseResponse (bool keepSettings) = 0;

        /** The folder of their own impulse responses the person chose, or {}. */
        virtual juce::File ownIrFolder() = 0;

        /** Opens the chooser for that folder; PageMessages::ownIrFolderChosen follows. */
        virtual void chooseOwnIrFolder() = 0;

        /** Opens the file chooser for a recording to match a room from. */
        virtual void chooseRecordingToMatch() = 0;

        /** Opens the file chooser for a recording, of the sweep Drenched saves or a hand
            clap, to capture a space from. */
        virtual void chooseRecordingToCapture (bool clap) = 0;

        /** Opens the file chooser for a photograph to describe a room from. */
        virtual void choosePhoto() = 0;

        /** Opens the file chooser for a picture of an impulse response of the person's own;
            PageMessages::ownPictureChosen follows. */
        virtual void chooseOwnPicture() = 0;

        /** A look was chosen: new windows open in it. */
        virtual void lookChosen (const juce::String& skin) = 0;

        /** The tips have been seen (closed, however): they are not offered again. */
        virtual void tipsSeen() = 0;

        /** The page changed a preference kept per computer (settings::savePrefs): an object
            holding only known keys, such as { helpTags: false } or { hiddenTips: ["wet"] }. */
        virtual void prefsChanged (const juce::var& prefs) = 0;

        /** The spaces used lately, by id and the latest first, kept per computer
            (settings::loadRecent), and one that now counts as used (see noticeUse). */
        virtual juce::StringArray recentSpaces() = 0;
        virtual void spaceUsed (const juce::String& id) = 0;

        /** The preset new instances open with, kept per computer (settings::loadStartingPreset). */
        virtual StartingPreset startingPreset() = 0;
        virtual void startingPresetChosen (const StartingPreset&) = 0;

        virtual void openInBrowser (const juce::URL&) = 0;

        /** Shows a folder in the Finder or Explorer. */
        virtual void showFolder (const juce::File&) = 0;

        virtual void copyToClipboard (const juce::String&) = 0;
        virtual juce::String clipboardText() = 0;

        /** A key the page has no use for: the host's (Space for play, say). */
        virtual void passKey (const HostKeys::Key&) = 0;

        /** The corner of the page is dragged, which changes the window's size: the button went
            down on it, the mouse moved, or it was double-clicked for the usual size. */
        enum class Corner { taken, moved, usualSize };
        virtual void cornerDragged (Corner) = 0;
    };

    /** importFolder is where copies of dropped impulse responses are kept, crashFolder
        where crash reports wait to be sent (crashReports), presetFolder where the person's
        presets are (Presets.h). */
    PageMessages (DrenchedProcessor&, LicenceManager&, ReportSender&, ParameterWatch&, Window&,
                  juce::File importFolder, juce::File crashFolder, juce::File presetFolder);

    ~PageMessages()
    {
        stopListing->store (true);
        stopMeasuring->store (true);
        stopExport.store (true);
        pictureAsked->fetch_add (1);

        // However long one takes to read: a thread ended by force could take the host with it.
        if (painter != nullptr)
            painter->removeAllJobs (true, -1);
    }

    /** The person chose another folder of their own impulse responses: lists it. */
    void ownIrFolderChosen();

    /** The person chose a picture for the impulse response the window was asked for one for:
        keeps a copy beside it (see OwnPicture.h). */
    void ownPictureChosen (const juce::File& picture);

    /** Looks for the picture beside the person's own impulse response when another one plays than
        when it last looked, or (again) whenever it may have a new one. The window hears of it by
        interfaceChanged(), and calls this whenever the interface state has changed. */
    void noticePicture (bool again = false);

    /** What the page is told of the impulse response that plays (impulseResponseInfo()), with
        what it needs to show its picture and to ask for another: its id, and the picture's
        address, name and whether it is that one's own. */
    juce::var withPicture (juce::var impulseResponse);

    /** The JPEG file at the address the page was given for the picture; null for any other. */
    const juce::MemoryBlock* pictureAt (const juce::String& path) const;

    /** Every event name the page may send, which the window listens for. */
    static juce::StringArray names();

    /** Does what the page's message says. False for a name that isn't one of names(). */
    bool handle (const juce::String& name, const juce::var& payload);

    /** True while a ui message is being applied, so the window doesn't send it back. */
    bool isSettingInterface() const noexcept { return settingInterface; }

    /** The controls the page holds in a drag. */
    HeldControls& heldControls() noexcept { return held; }

    /** Interface state keys the page may set (each a UiIDs property). */
    static juce::StringArray interfaceKeys();

    /** What the report window shows: the sender's status, and whether a crash report is
        waiting (crash: its time, crashText: the report). With details, also exactly what
        a report would send about this setup. */
    juce::var reportInfo (bool withDetails) const;

    /** The report as plain text, for Copy instead (and the clipboard when sending fails). */
    juce::String reportText (const juce::String& description, bool crash) const;

    /** Sends the page the spots of the room it last asked about again, if they have
        changed since (a download moved on). The window's timer calls this. */
    void refreshSpots();

    /** Sends the page the library again once a newer space has been downloaded, and the
        spaces published since this build (while the page has asked for them) when they
        change. The window's timer calls this. */
    void refreshNewer();

    /** Tells the page where its sound check is up to (SoundCheck::State), when that has
        changed: state (off, waiting, playing or stopped, the host running no audio) and
        whether it goes on until it is stopped (again). The window's timer calls this. */
    void refreshListening();

    /** The space has changed some other way than by a message (an impulse response was read,
        a room described), which can be undone too. The window calls this whenever the
        interface state has changed. */
    void noticeSpace();

    /** Tells the window which space is used (Window::spaceUsed): one that has been the space
        for usedAfter ms, or that the window closes on, so those only passed on the way to it
        aren't told. Nor is the one a new instance opens with, until it is chosen. The window
        calls this from its timer, with the time in ms, and as it closes. */
    void noticeUse (double now, bool closing = false);
    static constexpr double usedAfter = 5000.0;

private:
    void onHistory (bool redo);
    void recordChange (const juce::String& message, const juce::ValueTree& before);
    void recordSpace (bool ofPreset);
    juce::String nameOfChange (const juce::StringArray& keys) const;
    void sendHistory (const juce::String& done = {});
    void onReady (const juce::var&);
    void onParams (const juce::var&);
    void onGesture (const juce::var&);
    void onUi (const juce::var&);
    void onPrefs (const juce::var&);
    void onDropIr (const juce::var&);
    void onDescribe (const juce::var&);
    void onDescribePhoto (const juce::var&);
    void onScene (const juce::String& action, const juce::var&);
    void onPreset (const juce::String& action, const juce::var&);
    void loadPreset (const juce::ValueTree& settings, const juce::String& name, bool ready, bool added = false);
    void addPresets (const juce::var& files);

    /** The impulse response file a loaded preset plays that isn't on this computer: its name,
        the name of the sender's copy of it, and its size (0 if the preset doesn't say). */
    struct MissingFile
    {
        juce::String name, copy;
        juce::int64 bytes;
    };

    void sendPresets (const juce::String& message = {}, bool failed = false, const MissingFile& missing = {});
    void listOwnIrs();
    void sendOwnIrs();
    void loadOwnIr (const juce::String& id);
    void measureOwnIrs (const juce::var& ids);
    void saveAsIr (bool trueStereo);
    void savedAsIr (const juce::String& message, bool failed);
    void onPicture (const juce::var&);
    void keepPicture (const juce::File& impulseResponse, const juce::MemoryBlock& jpeg);
    void pictureSaid (const juce::String& message, bool failed);
    void inBackground (std::function<void()> job);
    void onPasteText (const juce::var&);
    void onListen (const juce::var&);
    void onReportSend (const juce::var&);
    void noteStep (const juce::String& name, const juce::var&);

    using Handler = std::function<void (PageMessages&, const juce::var&)>;
    static const std::vector<std::pair<const char*, Handler>>& table();

    DrenchedProcessor& processor;
    LicenceManager& licence;
    ReportSender& reports;
    juce::AudioProcessorValueTreeState& state;
    ParameterWatch& watch;
    Window& window;
    const juce::File importFolder, crashFolder, presetFolder;
    const juce::File exportFolder { importFolder.getSiblingFile ("Exports") }; // reverbs saved as files
    const juce::File sweepFolder { importFolder.getSiblingFile ("Sweeps") };   // sweeps to play elsewhere
    juce::String presetChosen; // the preset last loaded or saved in this window
    juce::String readyChosen;  // or the ready-made one (ReadyMade.h)
    juce::ValueTree beforePreset; // the settings the last preset loaded replaced
    ownFiles::Listing ownIrs; // as last read from the disk
    bool ownIrsRead = false;
    int ownIrsAsked = 0; // so only the last reading asked for is kept
    std::shared_ptr<std::atomic<bool>> stopListing = std::make_shared<std::atomic<bool>> (false);
    std::shared_ptr<std::atomic<bool>> stopMeasuring = std::make_shared<std::atomic<bool>> (false);
    std::atomic<bool> stopExport { false };
    std::unique_ptr<ExportedIr> exporting; // the reverb being saved as a file, if one is
    juce::String exportSaid;               // how the last one went, until the page has it
    bool exportFailed = false;

    /** The picture of the person's own impulse response that the page shows. */
    struct Picture
    {
        juce::File of;    // the impulse response
        juce::File file;  // {} when it has none
        juce::Time changed;
        juce::int64 bytes = 0;
        bool own = false; // it has the impulse response's name
        juce::MemoryBlock jpeg; // as the page shows it
        juce::String address;   // where the page finds that: another for every picture
    };

    std::shared_ptr<const Picture> picture = std::make_shared<Picture>();
    int pictureEvent = -1; // UiIDs::irEvent when it was last looked for
    std::shared_ptr<std::atomic<int>> pictureAsked = std::make_shared<std::atomic<int>> (0); // so only the last look for it counts
    juce::File pictureFor; // the impulse response the window was asked for a picture of
    std::unique_ptr<juce::ThreadPool> lister;  // these two are made when first wanted; last, so
    std::unique_ptr<juce::ThreadPool> painter; // their jobs end before what they use
    juce::String spotsRoom; // the room whose spots the page has open, if any
    int sentSpotsVersion = -1;
    bool newerWanted = false; // the page shows the spaces published since this build
    int sentNewerVersion = -1;
    int sentLibrary; // library::added() when the page last had the library
    std::optional<std::pair<SoundCheck::State, bool>> sentListening; // the page's, or none to send it anyway

    struct InUse
    {
        juce::String id;             // the space when noticeUse last looked
        std::optional<double> since; // the time it was first seen, in ms
        bool untold = false;         // it hasn't been told, and will be if it stays
        bool chosen = false;         // it became the space with the window open
    };

    InUse inUse;

    HeldControls held { state };
    juce::ValueTree seen;      // the settings when the history last looked
    bool presetJustAdded = false; // the last step was a preset dropped on the window, whose file may follow
    int seenScene = 0;
    int seenClears = 0;        // SettingsHistory::timesCleared, then
    bool historyPaused = false; // A and B being switched, which switching back undoes
    juce::String sentHistory { "\n" }; // what Undo and Redo last said: at first, nothing to do
    DroppedFile dropped;
    juce::String droppedInPlaceOf; // the missing file it stands in for, if it keeps the settings
    juce::String droppedRecording; // "sweep" or "clap" for a recording to capture a space from, else {}
    std::shared_ptr<int> alive = std::make_shared<int> (0); // guards what is handed back later, once the window may have closed
    bool settingInterface = false;
    juce::String lastStep;

    JUCE_DECLARE_NON_COPYABLE (PageMessages)
};

} // namespace drenched
