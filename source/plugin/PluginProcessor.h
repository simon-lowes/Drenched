#pragma once

#ifndef DRENCHED_LISTENER_MOVE
 #define DRENCHED_LISTENER_MOVE 0
#endif

#include "AppControls.h"
#include "ChannelLayouts.h"
#include "DroppedFile.h"
#include "Library.h"
#include "LicenceManager.h"
#include "Parameters.h"
#include "RecordedCapture.h"
#include "RigState.h"
#include "NewerSpaces.h"
#include "SettingsHistory.h"
#include "SoundCheck.h"
#include "Spots.h"

#include <drenched/ConvolutionReverb.h>
#include <drenched/KernelBuilder.h>
#include <drenched/LoadMeter.h>
#include <drenched/PlayedThrough.h>
#include <drenched/RecordedResponse.h>
#include <drenched/ResponseAnalysis.h>
#include <drenched/Ringing.h>
#include <drenched/Spaces.h>
#include <drenched/SweepCapture.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <clap-juce-extensions/clap-juce-extensions.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace drenched
{

class DrenchedProcessor final : public juce::AudioProcessor,
                                public clap_juce_extensions::clap_properties,
                                public clap_juce_extensions::clap_juce_audio_processor_capabilities,
                                private juce::Timer,
                                private juce::ValueTree::Listener
{
public:
    DrenchedProcessor();
    ~DrenchedProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    /** Real-time safe: no allocation, locks or blocking calls, which RealtimeSanitizer
        checks (drenched/Realtime.h), except bouncing offline (isNonRealtime), where the
        host waits for each block and a change is built in it. */
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) DRENCHED_NONBLOCKING override;
    using AudioProcessor::processBlock;

    /** Bypassed, only the dry sound plays, delayed by the same latency as when the
        reverb plays, so the host's latency compensation stays right. The reverb
        fades out and back in rather than clicking. Real-time safe as processBlock is. */
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) DRENCHED_NONBLOCKING override;
    using AudioProcessor::processBlockBypassed;

    /** The Bypass parameter: the interface's Bypass button and the host's bypass switch.
        While it is on, processBlock plays as processBlockBypassed does. */
    juce::AudioProcessorParameter* getBypassParameter() const override;

    /** Pages of eight knobs for a controller (KnobPages.h), in CLAP hosts that take them. */
    bool supportsRemoteControls() const noexcept override { return true; }
    std::uint32_t remoteControlsPageCount() noexcept override;
    bool remoteControlsPageFill (std::uint32_t pageIndex, juce::String& sectionName, std::uint32_t& pageID, juce::String& pageName,
                                 std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT>& knobs) noexcept override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    /** The version written into every saved session. Raise it when the meaning of
        saved state changes, and teach migrateState() to bring older sessions up to it.
        1: the first versioned sessions (0.1); sessions without a version are from the
        betas before it and need nothing else. */
    static constexpr int stateVersion = 4;

    /** A session saved by a newer Drenched (its minReader is above stateVersion) or one
        naming a space this build doesn't have plays differently here; the interface says so.
        Its original values are kept when it is saved again. */
    bool savedByNewer();

    /** Whether the host has loaded a session here, or this is a new instance. Message thread. */
    bool hasSession() const noexcept { return sessionLoaded; }
    static bool knownSpaceId (const juce::String& id);

    /** The rates the plugin prepares at: a host's rate outside them is taken as the nearest. */
    static constexpr double lowestRate = 8000.0, highestRate = 768000.0;

    /** The page changed the mic rig (RigState.h): applies the message, all or nothing, and
        keeps the outcome for the page (rigAck). Message thread. */
    rig::Ack applyRigMessage (const juce::var& message);
    juce::var lastRigAck() const { return rigAck.toVar(); }

    /** The mics the main kernel and the lanes play, as built from the session. */
    std::vector<VirtualMic> playingMics() const;

    /** Whether a group lane is running (a group with mics is in it). */
    bool laneRunning (int slot) const noexcept { return laneActive[static_cast<size_t> (slot)].load(); }

    /** The plugin's outputs after the main one: one per mic group lane ("Mic group N"),
        off until the host turns them on. A lane plays on its own when its group asks to
        and the host gives that output channels; otherwise it plays in the main mix. */
    static constexpr int firstGroupBus = 1;

    /** The input after the main one: a sidechain Ducking can follow. Off until the host
        turns it on; the standalone app has none. */
    static constexpr int sidechainBus = 1;

    /** "none" in a format without a sidechain, else "on" or "off" as the host has it.
        Message thread. */
    juce::String sidechainState() const;

    /** After the group outputs, one more, also off until the host turns it on: the same
        room in Ambisonics (AmbiX, first to third order), beside whatever the main output
        plays, for a VR or 360 mix or a bed made at the same time as the stereo one. It
        plays what the main output would if it were set to that Ambisonic layout: the
        chosen space, the morph space, the mic groups and the dry sound. A group on its
        own output is on it too: it is the whole mix, as a sound field. */
    static constexpr int ambisonicBus = firstGroupBus + micGroupSlots;

    /** The Ambisonic output's order as prepared, or 0 while it is off or absent. */
    int ambisonicOutputOrder() const noexcept { return ambiOrder.load(); }

    /** The buses: main input and output, and the group outputs in the formats that can
        turn them on and off (not Audio Units or the standalone app). */
    static BusesProperties busesProperties();

    /** For each group lane, the output channels the host gives it, as the host numbers
        them ("3-4", "5", ...), or "" when that output is off; an empty list when this format
        has no group outputs. Message thread. */
    juce::var groupOutputNames() const;

    /** Whether this build lets a mic group move at a recorded room's captured spot
        (DRENCHED_LISTENER_MOVE, off until a patent attorney clears it): elsewhere it only turns there. */
    static constexpr bool movesAtSpot() noexcept { return DRENCHED_LISTENER_MOVE != 0; }

    /** Whether a group lane plays on its own output now (its group asks to, and the output
        was on when the host last prepared the plugin). */
    bool laneOnOwnOutput (int slot) const noexcept;

    /** Brings a loaded session up to date before it replaces the current state. */
    void migrateState (juce::ValueTree& session) const;

    juce::AudioProcessorValueTreeState& getState() noexcept { return state; }

    /** The interface's session state (space, locks, view, skin), kept inside the plugin state. */
    juce::ValueTree getUiState();

    /** The licence on this computer, shared by every instance. Message thread. */
    LicenceManager& getLicence() noexcept { return *licence; }

    /** What the window offers in the standalone app alone: null in a DAW. Message thread. */
    AppControls* app() const noexcept { return appControls; }
    void setApp (AppControls* controls) noexcept { appControls = controls; }

    /** Engine-side space indices: the modelled spaces come first, then a loaded impulse
        response, then the chosen library recording. The interface and sessions use ids. */
    static constexpr int userSpace = static_cast<int> (bundledSpaces.size());
    static constexpr int librarySpace = userSpace + 1;
    /** The algorithms follow, in algorithmSpaces' order. */
    static constexpr int algorithmBase = librarySpace + 1;

    /** The id of the chosen space: a library id, a modelled id or "user". */
    juce::String chosenSpaceId();
    static juce::String chosenSpaceId (const juce::ValueTree& ui);

    /** The space Morph moves to, from the interface state: "" when there is none or it is
        one Morph can't move to (an own file, a described room, or the chosen space). */
    juce::String chosenMorphId();

    /** Whether Morph has its space to play: one is chosen and its room built. From any thread. */
    /** Whether Morph moves the late reverberation alone, the chosen space keeping its early
        reflections. */
    bool morphsTailOnly() const noexcept { return params.morphTail.load() >= 0.5f; }

    bool morphReady() const noexcept { return morphActive.load() && morphReverb.hasRoom(); }

    /** The extra spot chosen in a library room (an id from spots.json), or empty for its
        bundled spot. It plays once it has been downloaded. */
    static juce::String chosenSpot (const juce::ValueTree& ui, const juce::String& room);

    /** Chooses which captured spot of a library room the rig's mics stand at: an extra
        spot's id, or empty for the bundled one. Saved with the session. Message thread. */
    void chooseSpot (const juce::String& room, const juce::String& spot);

    /** Starts downloading an extra spot, if it isn't downloaded or downloading already.
        Message thread. */
    void downloadSpot (const juce::String& room, const juce::String& spot);

    /** A room's spots for the interface: which is chosen, which are downloaded, and how a
        download is going. Message thread. */
    juce::var spotsInfo (const juce::String& room);

    /** Goes up whenever spotsInfo() would answer differently (a download moved on). */
    int spotsVersion() const { return spotsChanged.load() + spots::newer(); }

    /** The recorded spaces published since this build that aren't downloaded yet, for the
        interface: each one's entry, size and how its download is going. Looks for newer
        ones in the background, at most once a day. Message thread. */
    juce::var newerSpacesInfo();

    /** Downloads a newer space in the background; once it is here it is a library space
        like the bundled ones, and if it is the chosen space it starts to play. Message thread. */
    void downloadSpace (const juce::String& id);

    /** Goes up whenever newerSpacesInfo() would answer differently. */
    int newerSpacesVersion() const { return spaceDownloadsChanged.load() + newerSpaces::version(); }

    /** Reads and analyses an impulse response file on a background thread, then (on the
        message thread) plays it, sets the decay graph to its measured decay (unless
        keepSettings, for finding a session's missing file) and saves its path in the
        session. A file that can't be used leaves an error in the interface state instead.
        Message thread only. */
    void loadImpulseResponseAsync (const juce::File& file, bool keepSettings = false);

    /** What the person should know of the impulse response loaded last: that other files
        belong with it. Usually "". Message thread. */
    const juce::String& impulseResponseRemark() const noexcept { return irRemark; }

    /** The same for what the person picked in a file chooser: a file, or together the files of
        a set (see SplitFiles.h). Any others together are refused, saying why where a file that
        can't be read says it. Where a session's missing set is looked for, one of its files
        stands for them all if the rest are beside it. */
    void loadChosenFilesAsync (const std::vector<juce::File>& files, bool keepSettings);

    /** The same for a file dropped on the interface, or the files of a set, which arrive as
        their names and bytes: keeps a copy in folder (see keepImportedFiles) and loads that.
        One dropped in place of a missing file, given by the path the settings name it by,
        keeps the settings, and plays only if they still name that path once it has been read.
        Then calls `done` with why it can't be used ({} if it can) and whether it plays.
        Message thread only. */
    void importImpulseResponseAsync (std::vector<FileBytes> files, std::optional<juce::String> inPlaceOf, const juce::File& folder,
                                     std::function<void (const juce::String& error, bool plays)> done = {});

    void importImpulseResponseAsync (const juce::String& fileName, juce::MemoryBlock data,
                                     std::optional<juce::String> inPlaceOf, const juce::File& folder,
                                     std::function<void (const juce::String& error, bool plays)> done = {});

    /** Keeps a dropped file's bytes in folder under its name: the file already there when it
        holds the same bytes, so dropping a file again adds no copy, otherwise a new file,
        numbered when the name is taken. {} with error set when it can't be written. */
    static juce::File keepImportedFile (const juce::File& folder, const juce::String& fileName,
                                        const juce::MemoryBlock& data, juce::String& error);

    /** The path in folder of the set that files of these names make there together, or {} with
        why they don't in problem. Doesn't look at the disk. */
    static juce::File importedPath (const juce::File& folder, const juce::StringArray& names, juce::String& problem);

    /** The same as keepImportedFile for the files of a set, which stay together: when a name is
        taken they are all numbered. Returns the set's path. */
    static juce::File keepImportedFiles (const juce::File& folder, const std::vector<FileBytes>& files, juce::String& error);

    /** The bytes of a 32-bit float WAV file of an impulse response, with `credit` in its
        details, which also say if it is B-format. None when it can't be made. */
    static juce::MemoryBlock waveFile (const std::vector<std::vector<float>>& channels, double sampleRate,
                                       const juce::String& credit = {}, std::optional<AmbisonicFormat> bFormat = {});

    /** What a capture made now is called, without an ending: `name`, as far as a file can
        have it, then the date and time. */
    static juce::String captureName (const juce::String& name);

    /** Writes an impulse response as such a WAV file in folder, under such a name. {} when it
        can't be written whole, leaving no file behind. */
    static juce::File writeCapture (const std::vector<std::vector<float>>& channels, double sampleRate,
                                    const juce::File& folder, const juce::String& name = "Capture",
                                    const juce::String& credit = {}, std::optional<AmbisonicFormat> bFormat = {});

    /** The same for a scene's file: plays it without changing the decay graph, and only if
        the session still wants that file when it has loaded. Until then the room stays as it
        was, rather than playing the last file with the scene's settings. */
    void loadSceneImpulseResponseAsync (const juce::File& file);

    /** What loadSceneImpulseResponseAsync does once the file is read: plays it, built at
        once, if the scene's file is still the one chosen. Message thread only. */
    void sceneImpulseResponseRead (const juce::File& file, std::shared_ptr<const RecordedResponse> loaded,
                                   const juce::String& error);

    /** Decodes and prepares a file, or finds it already prepared (see RecordingCache). On
        failure returns null and says why in `error`. Any thread but the audio thread. */
    static std::shared_ptr<const RecordedResponse> readImpulseResponse (const juce::File& file, juce::String& error);

    /** Match a room: listens to a recording on a background thread for how long the room it
        was made in rings (see RoomListener), then calls `done` on the message thread with the
        result for the interface: the decay per band (bands), how many decays each band was
        heard in (heard), the closest space (spaceId, spaceName) and the seconds listened to;
        or with error, saying why the recording could not be matched. Message thread only. */
    void matchRoomAsync (const juce::File& file, std::function<void (const juce::var&)> done);

    /** The same, at once: what matchRoomAsync hands back. Allocates and takes a while; any
        thread but the audio thread. */
    static juce::var matchRecording (const juce::File& file);

    /** Describe a room: the room the words describe (see RoomDescription.h), as the
        interface takes it: name, kind, place, W, D, H (metres), mat, bands (eight decay
        seconds), pre (ms), dist and el (percent), words, understood (the words used), known
        (whether a kind of room was named) and from ("words" or "photo"). With `apply` it
        becomes the chosen space, "described", which the session and scenes keep by its
        size and decay, so it plays the same whatever a later version makes of the words.
        `name` names the space; empty, the words do. Message thread only. */
    juce::var describeRoom (const juce::String& words, const juce::String& name, bool apply, const juce::String& from = "words");

    /** The described room the session holds, as describeRoom gives it, or void. */
    juce::var describedRoomInfo();

    /** Describe a room from a photograph: looks at it on the analysis thread (SceneNet.h:
        the kind of place and what it is made of), then on the message thread describes
        the room that gives, applies it, and calls `done` with what describeRoom gives plus
        "seen" (the kinds of place the model saw, likeliest first, each with name and
        probability), or with "error" when the picture can't be read. The file is read and
        scaled on that thread; the other form takes a picture already scaled to
        SceneNet::side square, three bytes a pixel. Message thread only. */
    void describePhotoAsync (const juce::File& file, std::function<void (const juce::var&)> done);
    void describePhotoAsync (const juce::String& name, std::vector<std::uint8_t> rgb, std::function<void (const juce::var&)> done);

    /** The stored scenes for the interface, by number: number, name and the space's name.
        Message thread only. */
    juce::var sceneList();

    /** Stores every setting and the space as scene `number` (replacing what it held), or
        with 0 as the lowest free number. Returns the number, or 0 when all are taken. An
        empty name keeps the scene's old name, or names a new one "Scene n". Message thread. */
    int storeScene (int number, const juce::String& name);

    void renameScene (int number, const juce::String& name);
    void deleteScene (int number);

    /** Sets every setting and the space to scene `number`'s and moves the scene parameter
        to it, telling the host. Automating the scene parameter does the same within a
        timer tick (see followSceneParameter), or, bouncing, before the block it changes at
        (see followSceneOffline). Does nothing for an empty number. loadNow reads the
        scene's recording before returning rather than in the background. Message thread. */
    void recallScene (int number, bool loadNow = false);

    /** Every setting a scene or a preset keeps, as they are now: the parameters (but those
        SceneIDs::isStored leaves out), the space and the mics. Message thread only. */
    juce::ValueTree currentSettings();

    /** Plays the settings of a preset, telling the host. Its file may be damaged or made by
        hand, so a value that isn't a number takes its default and one out of range the
        nearest in it. The scene parameter stays as it is. Controls locked in the interface
        hold their values, as they do when the space changes (holdLocked); returns their
        names. Message thread only. */
    juce::StringArray playPreset (const juce::ValueTree& settings, bool holdLocked = true);

    /** Opens a new instance with these settings (the starting preset) rather than as Drenched
        comes. For when a host makes the instance, before it loads a session: nothing is
        marked changed, and there is nothing to undo. Message thread only. */
    void startWith (const juce::ValueTree& settings);

    /** What the person has changed in the window, to undo and redo (PageMessages keeps it). */
    SettingsHistory& history() noexcept { return settingsHistory; }

    /** Plays the change that undoing or redoing gave. Only the parameters it names are
        touched and told to the host, each as a change of its own. Message thread only. */
    void playChange (const SettingsHistory::Change& change);

    /** The name of the space that settings (a scene or a preset) play. */
    juce::String spaceNameOf (const juce::ValueTree& settings) const;

    /** The name of the impulse response file that settings play, if it can't be found on this
        computer, where they name it or anywhere it may have moved to, or only another file of
        its name can; otherwise {}. */
    static juce::String missingFileOf (const juce::ValueTree& settings);

    /** Recalls the scene the scene parameter has moved to, if it has moved since the last
        recall or session load. Called by the timer; public for tests. Message thread. */
    void followSceneParameter();

    /** What a bug report needs to say about where Drenched is running: the version and
        build, the plug-in format, the host, the computer, the audio settings, the space and
        the look. Plain text, one fact per line. Message thread only. */
    juce::String bugReportDetails();

    /** This build's version, such as 0.1.0, and its number, which counts up with every
        build (0 for a local one). */
    static juce::String versionNumber();
    static int buildNumber();

    /** The first lines of a bug report: version and build, format, host and computer. */
    juce::String aboutThisBuild() const;

    /** The loaded impulse response for the interface: name, channels, rate, measured decay
        and room size, or whether its file is missing. Void when none is loaded. */
    juce::var impulseResponseInfo();

    /** The impulse response of the person's own that is the space, once it has been read: a file,
        or the path of a set (see SplitFiles.h). {} while any other space is, or its file is missing. */
    juce::File playingOwnFile();

    /** The length in seconds the playing response was shortened to so it fits in a
        32-bit process, or 0 when it plays in full (see KernelBuilder). From any thread. */
    double shortenedSeconds() const noexcept { return builder->shortenedTo(); }

    /** Changes whenever a new response starts playing. From any thread. */
    std::uint64_t responseVersion() const noexcept { return builder->buildCount(); }

    /** Waits up to timeoutMs (0: only asks) until the builder has built every room asked of it
        so far (see KernelBuilder::waitUntilIdle); whether it has. A moved control reaches
        the builder from the timer, so tests run that first. Never on the audio thread. */
    bool waitForBuilder (int timeoutMs) const
    {
        auto idle = builder->waitUntilIdle (std::chrono::milliseconds (timeoutMs));

        for (const auto& lane : laneBuilders)
            idle = lane->waitUntilIdle (std::chrono::milliseconds (timeoutMs)) && idle;

        idle = ambiBuilder->waitUntilIdle (std::chrono::milliseconds (timeoutMs)) && idle;
        idle = ambiMorphBuilder->waitUntilIdle (std::chrono::milliseconds (timeoutMs)) && idle;

        for (const auto& lane : ambiLaneBuilders)
            idle = lane->waitUntilIdle (std::chrono::milliseconds (timeoutMs)) && idle;
        return morphBuilder->waitUntilIdle (std::chrono::milliseconds (timeoutMs)) && idle;
    }

    /** Whether the room built last is the one the settings, the space and the output
        speakers ask for now. False before anything is prepared and while the chosen
        recording is still being read. Message thread. */
    bool roomIsCurrent() const;

    /** For tests: whether the plugin still has work going on in the background (a file or
        recording read, a room matched or analysed, a room to build). Once there is none,
        what that work handed to the message thread is already waiting there. */
    bool hasBackgroundWork() const;

    /** The recording the playing response was built from, a library space's or a file's;
        null for a modelled space or before anything has been built. From any thread. */
    std::shared_ptr<const RecordedResponse> playingRecording() const;

    /** The decay displays: analyses the playing response on a background thread (see
        analyseResponse), then calls `done` on the message thread with the result for the
        interface (analysisToVar), or with void when nothing has been built. Message thread. */
    void analyseResponseAsync (std::function<void (const juce::var&)> done);

    /** The rooms playing now and the level of each: the chosen space, each mic group that has
        a lane, and the Morph space. Empty while any of them is still being read or built.
        Message thread. */
    std::vector<PlayedRoom> playingRooms() const;

    /** Finds what rings on in the reverb as it plays (see playingRooms and findRinging) on a
        background thread, then calls `done` on the message thread with it as the interface
        takes it: a list of up to four of frequency (f), gain in dB (g) and q, strongest first.
        void when there is nothing to listen to, or the rooms have changed since. What the wet
        low cut and high cut take away is left out. Message thread. */
    void findRingingAsync (std::function<void (const juce::var&)> done);

    /** An analysis as the interface takes it: seconds, the band centres (bands), the
        waterfall (rows of dB, sliceSeconds apart), the decay curve (decay, decayStep), the
        waveform of it all and of its start (wave and early: seconds, and the low and high
        of left and right in hundred-thousandths of the loudest sample) and the measured rt60 per octave band, in tenths of a dB or millisecond. */
    static juce::var analysisToVar (const ResponseAnalysis& analysis);

    /** The live spectrum of the reverb alone, third-octave levels in dB. Message thread only. */
    SpectrumTap::Levels wetSpectrum();

    /** Measures a space: plays a sine sweep from the outputs (the left one, or left then
        right) while recording the inputs, then works out the impulse response, saves it as a
        WAV file in the captures folder and loads it like any other file. options: speakers
        (1 or 2), sweepSeconds, tailSeconds and levelDb. With method "clap" it instead
        listens for listenSeconds and keeps the best hand clap it heard (see extractClap).
        Message thread only. */
    void startCapture (const juce::var& options);

    /** Keeps the sweep to capture a space with a recorder or phone in folder (options:
        speakers, sweepSeconds and tailSeconds; see SweepFile), says so in captureStatus and
        calls done if it was kept. Message thread only. */
    void saveSweepAsync (const juce::var& options, const juce::File& folder, std::function<void()> done);

    /** Works out a space from a recording made with one, of that sweep or (clap) of a hand
        clap, then saves and loads it as startCapture does. Message thread only. */
    void useRecordingAsync (recordedCapture::Recording recording, bool clap);

    /** Stops a capture that is playing, or working out a recording. Message thread only. */
    void cancelCapture();

    /** Where a capture is up to, for the interface: stage (idle, playing, working or
        failed), progress from 0 to 1 while playing or working out a recording, the loudest
        input so far in dB, a message, and once a space is loaded, loaded and what could
        have been better about it (remark). */
    juce::var captureStatus() const;

    /** Peak input and output levels since the last call, in linear gain, then reset to zero.
        Read from the message thread by the editor's meters. */
    struct Peaks { float inL, inR, outL, outR; };
    Peaks takePeaks() noexcept;

    /** How much of each block's time this instance takes, for the CPU readout. Any thread. */
    LoadMeter::Snapshot load() const noexcept { return loadMeter.read(); }

    /** The host's tempo in BPM at the last block played, or 0 when it gave none a host could
        play at. In the standalone app, the session's own tempo, or 0 if it has none. Any thread;
        the editor sends it to the page for the synced pre-delay. */
    double hostTempoBpm() const noexcept { return hostTempo.load (std::memory_order_relaxed); }

    /** The tempo of the standalone app's session, as no host gives it one: in BPM, or 0 in a
        session from before the app had one, which plays its milliseconds as it did then.
        Nothing at all in a host. Message thread only. */
    std::optional<double> ownTempo();
    void setOwnTempo (double bpm);

    /** Each output channel's peak since the last call, the same way, in the bus's order. */
    std::array<float, maxChannels> takeSpeakerPeaks() noexcept;

    /** The output bus's speakers by their short names (L, R, C, LFE, Ls, ...), and which
        of them carry reverberation (all but the LFE). Message thread only. */
    juce::var outputSpeakerNames() const;

    /** Hears one EQ band's part of the reverberation alone (WetEqualiser::noSolo: all of it).
        A listening aid for the window: not saved, and bounces play every band. */
    void setEqSolo (int band) noexcept { eqSolo.store (band, std::memory_order_relaxed); }
    int eqSoloBand() const noexcept { return eqSolo.load (std::memory_order_relaxed); }

    /** Hears the reverberation without the dry sound. A listening aid for the window, as
        setEqSolo is: not saved, and a bounce plays the mix as it is set. */
    void setWetOnly (bool on) noexcept { wetOnly.store (on, std::memory_order_relaxed); }
    bool isWetOnly() const noexcept { return wetOnly.load (std::memory_order_relaxed); }

    /** Hears the reverberation in some of the output's speakers alone, muted ones too, and
        without the dry sound: a bit for each, in the bus's order (0: all play as they are
        set). A listening aid for the window, as setEqSolo is. */
    void setSpeakerSolo (std::uint32_t speakers) noexcept { speakerSolo.store (speakers, std::memory_order_relaxed); }
    std::uint32_t soloedSpeakers() const noexcept { return speakerSolo.load (std::memory_order_relaxed); }

    /** Hears the space through a dry sound while the host is stopped, once or (again) until
        stopTestSound(); see SoundCheck. Not while a capture plays. Message thread, as the two
        after it. */
    void playTestSound (const juce::String& sound, bool again);
    void stopTestSound() { soundCheck.stop(); }
    const SoundCheck& getSoundCheck() const noexcept { return soundCheck; }

private:
    void timerCallback() override;

    /** What the impulse response should be built from, given the parameters and the chosen
        space; nothing while the chosen recording is still loading. */
    std::optional<ImpulseResponseRequest> currentRequest (double sampleRate) const;
    void fillSettings (ImpulseResponseRequest& request, double sampleRate) const; // what every space shares: the controls, outputs, latency

    /** The latency Low CPU asks for at a sample rate, or 0, and telling the host when it has
        changed: on any thread the host loads a session or prepares from. */
    int wantedLatency (double sampleRate) const;
    void updateLatency();
    std::atomic<int> toldLatency { 0 };
    std::atomic<bool> tellingLatency { false };

    /** Copies the chosen space and listener position out of the interface state, for other
        threads. Message thread only (or while nothing else runs, as in the constructor). */
    void cacheUiState();

    /** What the host's transport says of the block it hands over: its tempo, if it is one a
        host could play at, and whether it runs. The standalone app's session has the tempo
        there. Audio thread. */
    struct Transport
    {
        std::optional<double> bpm;
        bool runs = false;
    };

    Transport hostTransport() const;
    float predelayMs (float requested, std::optional<double> bpm);

    static std::shared_ptr<const RecordedResponse> readImpulseResponseFile (const juce::File& file, juce::String& error);
    static std::shared_ptr<const RecordedResponse> readSofaFile (const juce::File& file, juce::String& error);

    /** After a session loads: reloads the impulse response the interface state `ui` names,
        if it isn't loaded already, and points `ui` at where the file was found. Any thread,
        given a `ui` that thread owns. */
    void restoreImpulseResponse (juce::ValueTree ui);

    /** What setStateInformation does with a session once it is on the message thread: makes
        it the state (unless invalid) and the room it describes the one that plays. */
    void applySession (const juce::ValueTree& session);

    /** Applies a session the host loaded on another thread, if one is waiting. Message thread. */
    void applyPendingSession();

    /** Makes sure the chosen library recording is the one loaded: at once when `now` (a
        session loading before playback), otherwise on the loader thread. */
    void loadLibrarySpace (const juce::String& id, bool now, const juce::String& spot);

    void applyLoadedImpulseResponse (const juce::File& file, std::shared_ptr<const RecordedResponse> loaded, const juce::String& error,
                                     bool measuredDecay = true, const juce::String& remark = {});

    juce::ValueTree scenes();
    juce::ValueTree findScene (int number);
    void applySettings (const juce::ValueTree& scene, bool loadNow, const juce::StringArray* only = nullptr); // only: the parameters to set, or all
    SettingsHistory settingsHistory;
    juce::String spaceName (const juce::String& id, const juce::String& irName, const juce::String& roomName = {}) const;

    /** The modelled space a described room of a kind is built on. */
    static int describedBase (const juce::String& kind) noexcept;

    /** A described room's size from the interface state, or zeros when none is chosen. */
    static std::array<float, 3> describedSize (const juce::ValueTree& ui, const juce::String& chosenId);

    /** Looks at a photograph on the analysis thread and hands the room it describes to the
        message thread; `read` makes the scaled picture (or throws with what went wrong). */
    void lookAtPhotoAsync (const juce::String& name, std::function<std::vector<std::uint8_t>()> read,
                           std::function<void (const juce::var&)> done);
    // The scene parameter's value at the last recall or session load. Read by the audio
    // thread while bouncing (see followSceneOffline).
    std::atomic<int> followedScene { 0 };

    /** Bouncing: recalls the scene the scene parameter has moved to before the block plays,
        with its recording read and its room built, so the change lands at the same block in
        every bounce. Audio thread, offline only. */
    void followSceneOffline();

    /** Notices a capture that has finished playing, then deconvolves and saves it on the
        loader thread. Message thread. */
    void pollCapture();

    /** processBlock, or with bypassed only the dry sound, in time. */
    void render (juce::AudioBuffer<float>& buffer, bool bypassed);

    /** Bouncing offline: builds the room now if its settings changed. Audio thread. */
    void buildChangedRoom (int numSamples);
    juce::int64 offlineSinceBuild = 0; // samples since buildChangedRoom last built, audio thread

    juce::AudioProcessorValueTreeState state;

    /** A parameter as the processor reads it. A host that sends something that
        isn't a number gets the parameter's default instead, so the reverb keeps
        playing. */
    class Setting
    {
    public:
        Setting() = default;
        Setting (std::atomic<float>* valueIn, float fallbackIn) noexcept : value (valueIn), fallback (fallbackIn) {}

        float load() const noexcept
        {
            const auto v = value->load (std::memory_order_relaxed);
            return std::isfinite (v) ? v : fallback;
        }

    private:
        std::atomic<float>* value = nullptr;
        float fallback = 0.0f;
    };

    struct Params
    {
        Setting mix;
        Setting output;
        Setting predelay;
        Setting predelaySync;
        Setting predelayNote;
        Setting size;
        Setting brightness;
        Setting earlyLate;
        Setting distance;
        Setting wetLowCut;
        Setting wetHighCut;
        Setting width;
        Setting ducking;
        Setting monoBelow;
        Setting freeze;
        Setting crossover;
        Setting living;
        Setting movement;
        Setting movementRate;
        Setting reverse;
        Setting gate;
        Setting attack;
        Setting directLevel;
        Setting directDelay;
        Setting directColour;
        Setting crossFeed;
        Setting diffusion;
        Setting density;
        Setting closeFar;
        Setting shimmer;
        Setting shimmerInterval;
        Setting duckSidechain;
        Setting duckReturn;
        Setting levelMatch;
        Setting duckFocus;
        Setting gateNote;
        Setting deEss;
        Setting drive;
        Setting echo, echoTime, echoNote;
        Setting through, throughAmount;
        Setting morph;
        Setting morphTail;
        std::array<Setting, micGroupSlots> micGroupLevel {}, micGroupMute {};
        std::array<Setting, micGroupSlots> micGroupAcross {}, micGroupAlong {}, micGroupTurn {};
        Setting cloudSize;
        Setting listenerX;
        Setting sourceX;
        Setting lowCpu;
        Setting scene;
        Setting bypass;
        Setting decayLink;
        std::array<Setting, 8> decay {}, decayRight {};
        std::array<Setting, 12> eqFrequency {}, eqGain {}, eqQ {}, eqShape {}, eqOn {};
    } params;

    // The EQ band the window is listening to alone (WetEqualiser::noSolo: none). Not a
    // parameter: it is a listening aid, never saved, and ignored while bouncing.
    std::atomic<int> eqSolo { -1 };
    std::atomic<bool> wetOnly { false };
    std::atomic<std::uint32_t> speakerSolo { 0 };
    std::atomic<double> hostTempo { 0.0 }; // written by the audio thread (predelayMs), and by cacheUiState in the standalone app
    std::atomic<double> sessionTempo { 0.0 }; // ownTempo, for the audio thread

    // The session as the message thread last saw it, for hosts that save from a thread of
    // their own: the state's value tree belongs to the message thread. The timer copies it
    // when it has changed; getStateInformation adds the parameters as they are at the time.
    // A session the host loaded on another thread waits in pendingSession for the timer.
    mutable std::mutex savedLock;
    juce::ValueTree savedSession, pendingSession;
    std::atomic<bool> sessionChanged { true };
    mutable std::atomic<bool> newerSession { false }; // the loaded session asked for a newer reader
    bool sessionLoaded = false;
    std::atomic<bool> sessionWaiting { false }; // pendingSession holds one
    void keepSessionForSaving();

    /** Bouncing: applies a session the host loaded on another thread before the block
        plays, as followSceneOffline does a scene, so the bounce plays the session loaded
        rather than the one before it until the timer runs. Audio thread, offline only. */
    void applySessionOffline();

    // Changes to the session that aren't parameters (scenes, speaker trims, the space,
    // locks, view and skin), which the timer tells the host of so it knows the project has
    // changed. Parameters reach the host by themselves. quietChanges marks the changes
    // that aren't the person's: a session loading and what follows from it, and scenes
    // recalled by the scene parameter, which plays back like any automation. Both belong
    // to the message thread, as the state's value tree does.
    bool hostShouldMarkChanged = false;
    bool quietChanges = false;
    void noteChangeForHost() noexcept;

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override;
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override;
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { sessionChanged.store (true); }
    void valueTreeRedirected (juce::ValueTree&) override { sessionChanged.store (true); }

    // The output speakers, for kernel requests. Written in prepareToPlay, read by the timer.
    mutable std::mutex layoutLock;
    SpeakerLayout outputSpeakers = layouts::stereo();

    std::atomic<int> spaceIndex { 0 };
    std::atomic<float> describedWidth { 0.0f }, describedDepth { 0.0f }, describedHeight { 0.0f }; // the described room's, when chosen
    std::atomic<LoadedLevel> loadedLevel { LoadedLevel::fileRate }; // the session's, kept by cacheUiState
    std::atomic<LoadedEnd> loadedEnd { LoadedEnd::natural };        // likewise
    std::atomic<double> preparedRate { 0.0 };

    // The loaded impulse response, shared with the builder through requests. Read and
    // written on the message thread and in prepareToPlay and setStateInformation, never on
    // the audio thread.
    mutable std::mutex recordedLock;
    std::shared_ptr<const RecordedResponse> recorded;
    juce::String recordedPath;
    bool recordedMissing = false;
    juce::String recordedWanted; // a scene's file still being read, which the room waits for

    // The chosen library recording, shared with the builder the same way. libraryWanted is
    // the id asked for most recently, so a slow load that is no longer wanted is dropped.
    std::shared_ptr<const RecordedResponse> libraryResponse;
    std::shared_ptr<const RecordedResponse> librarySpatial; // its B-format original, or null
    juce::String libraryLoadedId, libraryWanted;
    juce::String libraryLoadedSpot, libraryWantedSpot; // the extra spot with them, or empty for the bundled one

    // chosenSpaceId() as cacheUiState last read it, for a host that prepares on its own
    // thread: only the message thread may read the interface state.
    juce::String keptSpaceId, keptSpot;

    // Extra spot downloads, by "room/spot": bytes so far and the total, or what went wrong.
    struct SpotDownload { juce::int64 done = 0, total = 0; bool going = false; juce::String error; };
    std::map<juce::String, SpotDownload> spotDownloads; // message thread
    std::atomic<int> spotsChanged { 0 };
    std::map<juce::String, SpotDownload> spaceDownloads; // message thread
    std::atomic<int> spaceDownloadsChanged { 0 };
    void checkForNewerSpaces();
    std::atomic<bool> spotsClosing { false };

    /** At most once a day, while the interface asks about a room's spots: looks for spots
        listed since this build, in the background. */
    void checkForNewerSpots();
    juce::ThreadPool downloader { juce::ThreadPoolOptions{}.withThreadName ("Drenched spots").withNumberOfThreads (1) };

    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withThreadName ("Drenched IR loader").withNumberOfThreads (1) };
    juce::ThreadPool analyser { juce::ThreadPoolOptions{}.withThreadName ("Drenched analysis").withNumberOfThreads (1) };
    std::shared_ptr<int> lifetime = std::make_shared<int> (0); // guards callbacks posted by the loader and analyser

    // Capturing a space. The recorder runs in the audio callback; the stage and message
    // are the message thread's. While working, the loader thread reads the recordings, so
    // no new capture starts until it is done.
    enum class CaptureStage { idle, playing, working, failed };
    CaptureRecorder capture;
    CaptureStage captureStage = CaptureStage::idle;
    juce::String captureMessage, captureRemark;
    bool captureLoaded = false; // the message is about a space that was loaded
    bool captureFromRecording = false;
    std::atomic<bool> captureInterrupted { false };
    std::atomic<float> recordingProgress { 0.0f };
    std::atomic<bool> recordingStopped { false };

    /** Works out recordings made elsewhere. A long one takes a while, which the loader's
        spaces shouldn't wait for. Made when first wanted. */
    std::unique_ptr<juce::ThreadPool> recordingReader;

    /** Sets where a capture is up to. Message thread. */
    void setCapture (CaptureStage stage, const juce::String& message);

    SoundCheck soundCheck;
    int soundCheckChannels = 2; // of the main input, that it plays into. Written in prepareToPlay.
    PlayedThrough through;      // what the sound comes through on its way in; audio thread
    SoundCheck::Reverb reverbNow() const; // message thread
    juce::String irRemark;  // what there is to say of the impulse response loaded last; message thread
    int filesBeingRead = 0; // impulse responses chosen that don't play yet; message thread

    juce::SharedResourcePointer<LicenceManager> licence;
    AppControls* appControls = nullptr;

    ConvolutionReverb reverb;
    std::unique_ptr<KernelBuilder> builder; // after reverb: stops before it is destroyed

    // The mic rig (RigState.h). The mics the kernels play, as the message thread last read
    // them from the session; the main kernel plays those in no group lane, and each lane
    // has its own wet-only reverb, summed at its group's level (micGroupNLevel, Mute and
    // Close/Far). A lane no group uses is not run.
    mutable std::mutex rigLock;
    std::vector<VirtualMic> rigMics;                          // guarded by rigLock
    std::array<ConvolutionReverb, micGroupSlots> laneReverbs;
    std::array<std::unique_ptr<KernelBuilder>, micGroupSlots> laneBuilders; // after laneReverbs
    std::array<std::atomic<bool>, micGroupSlots> laneActive {};
    std::array<std::atomic<bool>, micGroupSlots> laneRestart {};
    std::array<std::atomic<int>, micGroupSlots> laneSide {};
    std::array<std::atomic<bool>, micGroupSlots> laneOwn {};   // its group asks for the lane's own output
    std::array<float, micGroupSlots> laneGainNow {};           // audio thread: each lane's gain in the main mix, gliding
    std::array<float, micGroupSlots> laneOwnGainNow {};        // ... and on its own output

    // Each lane's own output, as prepared: where its channels start in the block, how many,
    // and how the lane's channels (the main output's speakers) fold onto them. Written in
    // prepareToPlay, read by the audio thread, which checks the block still has them.
    struct GroupOutput
    {
        int first = -1, channels = 0;
        channelLayouts::Fold fold {};
    };

    std::array<GroupOutput, micGroupSlots> groupOutputs {};
    juce::AudioBuffer<float> laneInput, laneWork;              // a stretch of the block's input, and a lane's copy of it
    static constexpr int laneChunk = 2048;                     // the most samples the lanes take at a time

    // The sidechain's channels in the block (written in prepareToPlay), and its level through
    // a stretch, which every reverb ducks by, with its left and right (or every other
    // channel) as they are, for ducking only the frequencies it has.
    struct Sidechain
    {
        int first = -1, channels = 0;
    };

    Sidechain sidechain;
    std::vector<float> duckKey;
    std::array<std::vector<float>, 2> duckSides;
    bool sidechainConnected() const;
    void fillDuckKey (const juce::AudioBuffer<float>& buffer, int start, int n) noexcept;
    rig::Ack rigAck;                                           // the last rig message's outcome (message thread)

    void cacheRig();
    std::optional<ImpulseResponseRequest> laneRequest (int slot, double sampleRate) const;
    void requestLanes (double sampleRate, bool settle, bool now);
    void renderWithLanes (juce::AudioBuffer<float>& buffer, int numSamples, int mainChannels, const ReverbControls& controls,
                          float morphTarget) noexcept;

    // Morph (ParamIDs::morph): a second, wet-only reverb playing the morph space
    // (UiIDs::morphSpace) beside the chosen one, the two crossfading at equal power. It is
    // built whenever a morph space is chosen, so Morph moves at once, but runs only while
    // Morph is up: at 0 % the plugin plays and costs as it did before morphing.
    ConvolutionReverb morphReverb;
    std::unique_ptr<KernelBuilder> morphBuilder; // after morphReverb
    std::atomic<bool> morphActive { false };     // a morph space is chosen and asked for
    std::atomic<int> morphIndex { -1 };          // the morph space, as spaceIndex counts them, or -1 for none
    float morphGainNow = 0.0f;                   // audio thread: its gain in the mix, gliding
    bool morphIdle = true;                       // audio thread: not running, so it starts from silence
    int morphFadeIn = 0;                         // audio thread: samples of its input faded in since it started
    std::shared_ptr<const RecordedResponse> morphResponse; // a recorded morph space, guarded by recordedLock
    juce::String morphLoadedId, morphWanted;               // the same
    juce::String keptMorphId;                              // chosenMorphId() as cacheUiState last read it (recordedLock)

    static int indexOfSpace (const juce::String& id);
    void loadMorphSpace (const juce::String& id, bool now);
    std::optional<ImpulseResponseRequest> morphRequest (double sampleRate) const;
    void requestMorph (double sampleRate, bool settle, bool now);

    // The Ambisonic output (ambisonicBus): a third reverb, the chosen room built for the
    // bus's Ambisonic layout, fed the same input and controls as the main one. Prepared and
    // built only while the host has the output on, so without it nothing runs or changes.
    ConvolutionReverb ambiReverb;
    std::unique_ptr<KernelBuilder> ambiBuilder; // after ambiReverb
    std::atomic<int> ambiOrder { 0 };           // as prepared; 0 = off
    SpeakerLayout ambiSpeakers;                 // its channels, guarded by layoutLock
    int ambiFirst = -1, ambiChannels = 0;       // where they are in the block (prepareToPlay)
    int ambiInputs = 0;                         // input channels it reads
    juce::AudioBuffer<float> ambiWork;          // audio thread: a stretch of input, played through it

    // ... and the morph space for it, built and run beside the main morph reverb (requestMorph).
    ConvolutionReverb ambiMorphReverb;
    std::unique_ptr<KernelBuilder> ambiMorphBuilder; // after ambiMorphReverb
    std::atomic<bool> ambiMorphActive { false };     // a morph space is asked for on it

    bool ambiMorphReady() const noexcept { return ambiMorphActive.load() && ambiMorphReverb.hasRoom(); }

    // ... and each mic group lane for it, built beside the lane (requestLanes) and played
    // at the lane's gain.
    std::array<ConvolutionReverb, micGroupSlots> ambiLaneReverbs;
    std::array<std::unique_ptr<KernelBuilder>, micGroupSlots> ambiLaneBuilders; // after ambiLaneReverbs
    std::array<std::atomic<bool>, micGroupSlots> ambiLaneActive {};

    void requestAmbisonic (double sampleRate, bool settle, bool now);

    std::array<std::atomic<float>, 4> peaks { 0.0f, 0.0f, 0.0f, 0.0f };
    LoadMeter loadMeter;
    std::array<std::atomic<float>, maxChannels> speakerPeaks {};

    // Each output speaker's reverb level and delay, from the interface state, and a bit for
    // each that is muted.
    std::array<std::atomic<float>, maxChannels> speakerLevelDb {}, speakerDelayMs {};
    std::atomic<std::uint32_t> mutedSpeakers { 0 };
    std::uint32_t reverbSpeakers = 0; // a bit for each that plays reverberation. Written in prepareToPlay.

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrenchedProcessor)
};

} // namespace drenched
