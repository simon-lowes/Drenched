#include "PageMessages.h"

#include <drenched/SceneNet.h>

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <utility>

#include "CrashReports.h"
#include "OwnPicture.h"
#include "Photo.h"
#include "Presets.h"
#include "ReadyMade.h"
#include "Settings.h"
#include "SettingsHistory.h"
#include "SplitFiles.h"

namespace drenched
{

namespace
{
    template <typename Fn>
    void forEachProperty (const juce::var& object, Fn&& fn)
    {
        if (auto* obj = object.getDynamicObject())
            for (const auto& prop : obj->getProperties())
                fn (prop.name.toString(), prop.value);
    }

    /** Which of `count` a solo message names: a whole number from 0. Anything else (out of
        range, a fraction, not a number) is none of them, never a guess. */
    std::optional<std::size_t> placeOf (const juce::var& named, std::size_t count)
    {
        if (! (named.isInt() || named.isInt64() || named.isDouble()))
            return std::nullopt;

        const auto value = static_cast<double> (named);

        if (! std::isfinite (value) || value != std::floor (value) || value < 0.0 || value >= static_cast<double> (count))
            return std::nullopt;

        return static_cast<std::size_t> (value);
    }

    int soloBandOf (const juce::var& band)
    {
        const auto place = placeOf (band, WetEqualiser::numBands);
        return place.has_value() ? static_cast<int> (*place) : WetEqualiser::noSolo;
    }

    /** The speakers in a speakerSolo message's list, a bit for each. */
    std::uint32_t soloSpeakersOf (const juce::var& list)
    {
        std::uint32_t speakers = 0;

        if (const auto* places = list.getArray())
            for (const auto& named : *places)
                if (const auto place = placeOf (named, maxChannels); place.has_value())
                    speakers |= 1u << *place;

        return speakers;
    }
}

PageMessages::PageMessages (DrenchedProcessor& p, LicenceManager& l, ReportSender& r, ParameterWatch& w, Window& win,
                            juce::File imports, juce::File crashes, juce::File presetFiles)
    : processor (p),
      licence (l),
      reports (r),
      state (p.getState()),
      watch (w),
      window (win),
      importFolder (std::move (imports)),
      crashFolder (std::move (crashes)),
      presetFolder (std::move (presetFiles)),
      sentLibrary (library::added()),
      inUse { p.chosenSpaceId(), std::nullopt, p.hasSession(), false }
{
}

const std::vector<std::pair<const char*, PageMessages::Handler>>& PageMessages::table()
{
    using M = PageMessages;
    using V = const juce::var&;

    static const std::vector<std::pair<const char*, Handler>> handlers {
        { "ready",    [] (M& m, V v) { m.onReady (v); } },
        { "params",   [] (M& m, V v) { m.onParams (v); } },
        { "gesture",  [] (M& m, V v) { m.onGesture (v); } },
        { "ui",       [] (M& m, V v) { m.onUi (v); } },
        { "rig",      [] (M& m, V v) { m.processor.applyRigMessage (v); m.window.interfaceChanged(); } },
        { "loadIr",   [] (M& m, V v) { m.window.chooseImpulseResponse (static_cast<bool> (v["keep"])); } },
        { "dropIr",   [] (M& m, V v) { m.onDropIr (v); } },
        { "match",    [] (M& m, V)   { m.window.chooseRecordingToMatch(); } },
        { "describe",      [] (M& m, V v) { m.onDescribe (v); } },
        { "describePhoto", [] (M& m, V v) { m.onDescribePhoto (v); } },
        { "displays", [] (M& m, V v) { m.window.displaysOpened (static_cast<bool> (v.getProperty ("open", false))); } },
        { "displayWindow", [] (M& m, V v)
          {
              const auto view = v.getProperty ("view", {}).toString();
              m.window.openDisplayWindow (juce::StringArray { "energy", "wave", "early" }.contains (view) ? view : juce::String ("energy"));
          } },
        // Hear one EQ band alone while its node is held or its Solo is on (band -1: all of them).
        { "eqSolo",   [] (M& m, V v) { m.processor.setEqSolo (soloBandOf (v.getProperty ("band", WetEqualiser::noSolo))); } },
        // Where the room rings on, for the page to set a band of the EQ at each.
        { "eqRinging", [] (M& m, V)
          {
              m.processor.findRingingAsync ([&m, guard = std::weak_ptr<int> (m.alive)] (const juce::var& list)
              {
                  if (guard.expired())
                      return;

                  auto object = std::make_unique<juce::DynamicObject>();
                  object->setProperty ("list", list);
                  m.window.send (PageEvents::ringing, juce::var (object.release()));
              });
          } },
        { "wetOnly",  [] (M& m, V v) { const auto on = v.getProperty ("on", false); m.processor.setWetOnly (on.isBool() && static_cast<bool> (on)); } },
        // Hear the reverb in some of the output's speakers alone, by their places (an empty list: all of them).
        { "speakerSolo", [] (M& m, V v) { m.processor.setSpeakerSolo (soloSpeakersOf (v["speakers"])); } },
        // Hear the space through a dry sound (drySounds::ids) while the host is stopped; without one, stop.
        { "listen",      [] (M& m, V v) { m.onListen (v); } },
        { "sceneStore",  [] (M& m, V v) { m.onScene ("store", v); } },
        { "sceneRename", [] (M& m, V v) { m.onScene ("rename", v); } },
        { "sceneDelete", [] (M& m, V v) { m.onScene ("delete", v); } },
        { "sceneRecall", [] (M& m, V v) { m.onScene ("recall", v); } },
        // Undo, redo, and a pause while the page switches between A and B, which is no step.
        { "undo",         [] (M& m, V)   { m.onHistory (false); } },
        { "redo",         [] (M& m, V)   { m.onHistory (true); } },
        { "historyPause", [] (M& m, V v) { m.historyPaused = static_cast<bool> (v.getProperty ("on", false)); } },
        // The person's own presets, listed when the page opens them and after each change.
        // The person's own impulse responses, a folder of them listed and played from the page.
        { "irsOpen",   [] (M& m, V)   { m.listOwnIrs(); m.noticePicture (true); } },
        { "irsFolder", [] (M& m, V)   { m.window.chooseOwnIrFolder(); } },
        { "irsLoad",   [] (M& m, V v) { m.loadOwnIr (v.getProperty ("id", "").toString()); } },
        { "irsMeasure", [] (M& m, V v) { m.measureOwnIrs (v["ids"]); } },
        { "irsSave",   [] (M& m, V v) { m.saveAsIr (static_cast<bool> (v.getProperty ("trueStereo", false))); } },
        // The picture of the one that plays: another one, or none.
        { "irsPicture", [] (M& m, V v) { m.onPicture (v); } },
        { "presetsOpen",   [] (M& m, V)   { m.sendPresets(); } },
        { "presetsFolder", [] (M& m, V)   { m.presetFolder.createDirectory(); m.window.showFolder (m.presetFolder); } },
        { "presetSave",    [] (M& m, V v) { m.onPreset ("save", v); } },
        { "presetAdd",     [] (M& m, V v) { m.addPresets (v["files"]); } },
        { "presetUpdate",  [] (M& m, V v) { m.onPreset ("update", v); } },
        { "presetLoad",    [] (M& m, V v) { m.onPreset ("load", v); } },
        { "presetReady",   [] (M& m, V v) { m.onPreset ("ready", v); } },
        { "presetBack",    [] (M& m, V v) { m.onPreset ("back", v); } },
        { "presetRename",  [] (M& m, V v) { m.onPreset ("rename", v); } },
        { "presetStart",   [] (M& m, V v) { m.onPreset ("start", v); } },
        { "presetDelete",  [] (M& m, V v) { m.onPreset ("delete", v); } },
        { "startCapture",  [] (M& m, V v) { m.processor.startCapture (v); m.window.captureChanged(); } },
        { "cancelCapture", [] (M& m, V)   { m.processor.cancelCapture(); m.window.captureChanged(); } },
        // Capturing with a recorder or phone: the sweep to play there, and what it recorded.
        { "saveSweep",     [] (M& m, V v)
          {
              m.processor.saveSweepAsync (v, m.sweepFolder, [&m, guard = std::weak_ptr<int> (m.alive)]
              {
                  if (! guard.expired())
                      m.window.showFolder (m.sweepFolder);
              });
              m.window.captureChanged();
          } },
        { "useRecording",  [] (M& m, V v) { m.window.chooseRecordingToCapture (v["method"].toString() == "clap"); } },
        { "licenceOpen",       [] (M& m, V)   { m.licence.open(); } },
        { "licenceActivate",   [] (M& m, V v) { m.licence.activate (v["licence"].toString()); } },
        { "licenceCode",       [] (M& m, V v) { m.licence.useCode (v["code"].toString()); } },
        { "licenceDeactivate", [] (M& m, V)   { m.licence.deactivate(); } },
        { "licencePage",       [] (M& m, V)   { m.window.openInBrowser (juce::URL (m.licence.status()["page"].toString())); } },
        // Some hosts keep copy and paste shortcuts from reaching a plugin window, so the page
        // has its own buttons for them, served by the system clipboard.
        { "copyText",   [] (M& m, V v) { m.window.copyToClipboard (v["text"].toString()); } },
        { "copyReport", [] (M& m, V v) { m.window.copyToClipboard (m.reportText (v.getProperty ("description", "").toString(),
                                                                                static_cast<bool> (v.getProperty ("crash", false)))); } },
        // Report a bug: the window opens (and is told what a report sends), a report is sent
        // to the relay, or a waiting crash report is let go unsent.
        { "reportOpen",  [] (M& m, V)   { m.reports.reset(); m.window.send (PageEvents::report, m.reportInfo (true)); } },
        { "reportSend",  [] (M& m, V v) { m.onReportSend (v); } },
        { "reportDismissCrash", [] (M& m, V)
            {
                if (const auto crash = crashReports::pending (m.crashFolder))
                    crashReports::handled (crash->file);
                m.window.send (PageEvents::report, m.reportInfo (false));
            } },
        // The extra captured spots of a library room: listed while the page shows them,
        // chosen (downloaded first if need be), or downloaded.
        { "spots",        [] (M& m, V v) { m.spotsRoom = v["room"].toString(); m.sentSpotsVersion = -1; m.refreshSpots(); } },
        { "spotChoose",   [] (M& m, V v) { m.processor.chooseSpot (v["room"].toString(), v["spot"].toString()); m.refreshSpots(); } },
        { "spotDownload", [] (M& m, V v) { m.processor.downloadSpot (v["room"].toString(), v["spot"].toString()); m.refreshSpots(); } },
        // The recorded spaces published since this build: listed while the page shows
        // them, and downloaded on request.
        { "newer",      [] (M& m, V v) { m.newerWanted = static_cast<bool> (v.getProperty ("open", true)); m.sentNewerVersion = -1; m.refreshNewer(); } },
        { "spaceGet",   [] (M& m, V v) { m.processor.downloadSpace (v["id"].toString()); m.refreshNewer(); } },
        { "recent",     [] (M& m, V)   { m.window.send (PageEvents::recent, m.window.recentSpaces()); } },
        { "pasteText",  [] (M& m, V v) { m.onPasteText (v); } },
        // A key pressed in the window that the page has no use for.
        { "hostKey",    [] (M& m, V v)
          {
              if (const auto key = HostKeys::read (v))
                  m.window.passKey (*key);
          } },
        { "corner",     [] (M& m, V v)
          {
              const auto what = v.toString();

              if (what == "taken")       m.window.cornerDragged (Window::Corner::taken);
              else if (what == "moved")  m.window.cornerDragged (Window::Corner::moved);
              else if (what == "usual")  m.window.cornerDragged (Window::Corner::usualSize);
          } },
        // The standalone app's audio devices and sessions.
        { "app",        [] (M& m, V v)
          {
              if (auto* app = m.processor.app())
                  app->handle (v);
          } },
        { "tipsSeen",   [] (M& m, V)   { m.window.tipsSeen(); } },
        { "prefs",      [] (M& m, V v) { m.onPrefs (v); } },
    };

    return handlers;
}

juce::StringArray PageMessages::names()
{
    juce::StringArray out;

    for (const auto& [name, handler] : table())
        out.add (name);

    return out;
}

juce::StringArray PageMessages::interfaceKeys()
{
    return { "spaceId", "morphSpace", "locks", "mode", "view", "graph", "speakers", "skin", "tempo" };
}

bool PageMessages::handle (const juce::String& name, const juce::var& payload)
{
    for (const auto& [each, handler] : table())
    {
        if (name == each)
        {
            noteStep (name, payload);

            // The messages that change what a scene or preset keeps.
            static const juce::StringArray changing { "params", "ui", "rig", "spotChoose", "sceneRecall", "presetAdd", "presetLoad", "presetReady", "presetBack" };

            if (! changing.contains (name))
            {
                handler (*this, payload);
                return true;
            }

            const auto before = processor.currentSettings();
            handler (*this, payload);
            recordChange (name, before);
            return true;
        }
    }

    return false;
}

//==============================================================================
void PageMessages::onReady (const juce::var&)
{
    // A page that reloaded mid-drag can't end that drag, or its solo.
    held.releaseAll();
    processor.setEqSolo (WetEqualiser::noSolo);
    processor.setWetOnly (false);
    processor.setSpeakerSolo (0);
    processor.stopTestSound();
    window.pageReady();
    sentListening.reset();
    refreshListening();

    historyPaused = false;
    seen = processor.currentSettings();
    seenScene = juce::roundToInt (state.getRawParameterValue (ParamIDs::scene)->load());
    seenClears = processor.history().timesCleared();
    sentHistory = "?";
    sendHistory();
}

juce::String PageMessages::nameOfChange (const juce::StringArray& keys) const
{
    const auto has = [&keys] (const juce::Identifier& key) { return keys.contains (key.toString()); };

    if (has (SceneIDs::spaceId) || has (SceneIDs::irPath) || has (UiIDs::roomSize))
        return "Space";

    if (keys.size() == 1)
        if (const auto* parameter = state.getParameter (keys[0]))
            return parameter->getName (64);

    const auto all = [&keys] (auto&& is) { return std::all_of (keys.begin(), keys.end(), is); };

    if (all ([] (const juce::String& key) { return key == SettingsHistory::mics.toString() || key == SceneIDs::spots.toString(); }))
        return "Mics";

    if (all ([] (const juce::String& key) { return key == SceneIDs::speakers.toString(); }))
        return "Reverb speakers";

    if (has (SceneIDs::morphSpace))
        return "Morph";

    if (all ([] (const juce::String& key) { return key.startsWith ("decay"); }))
        return "Decay";

    if (all ([] (const juce::String& key) { return key.startsWith ("eq"); }))
        return "Wet EQ";

    return "Settings";
}

void PageMessages::recordChange (const juce::String& message, const juce::ValueTree& before)
{
    using Join = SettingsHistory::Join;
    seen = processor.currentSettings();
    seenScene = juce::roundToInt (state.getRawParameterValue (ParamIDs::scene)->load());
    seenClears = processor.history().timesCleared();

    if (! SettingsHistory::differences (before, seen).isEmpty())
        presetJustAdded = message == "presetAdd";

    if (historyPaused)
        return;

    // Choosing a space sends its settings, then the space itself.
    const auto whole = message.startsWith ("preset") || message == "sceneRecall";
    const auto join = whole ? Join::never : held.any() ? Join::held : message == "ui" ? Join::follows : Join::nearby;

    processor.history().record (before, seen, join, [&] (const juce::StringArray& keys)
    {
        return whole ? juce::String (message == "sceneRecall" ? "Scene" : "Preset") : nameOfChange (keys);
    });

    sendHistory();
}

void PageMessages::noticeSpace()
{
    recordSpace (false);
}

void PageMessages::noticeUse (double now, bool closing)
{
    if (const auto id = processor.chosenSpaceId(); id != inUse.id)
        inUse = { id, now, true, true };

    if (! inUse.since.has_value())
        inUse.since = now;

    if (! inUse.untold || ! (closing ? inUse.chosen : now - *inUse.since >= usedAfter))
        return;

    inUse.untold = false;

    // Their own files have a list of their own, and a described room has no lasting id.
    if (inUse.id != "user" && inUse.id != "described" && DrenchedProcessor::knownSpaceId (inUse.id))
        window.spaceUsed (inUse.id);
}

/** Records a space that came some other way than by a message. The file dropped with a preset
    is part of the step that added it, so one Undo takes back both. */
void PageMessages::recordSpace (bool ofPreset)
{
    const auto now = processor.currentSettings();
    const auto scene = juce::roundToInt (state.getRawParameterValue (ParamIDs::scene)->load());
    const auto before = std::exchange (seen, now);

    // The host moving the scene parameter is its automation, and a session it has loaded a new start:
    // neither is something to undo.
    const auto sameScene = std::exchange (seenScene, scene) == scene;
    const auto clears = processor.history().timesCleared();
    const auto sameSession = std::exchange (seenClears, clears) == clears;

    if (sameScene && sameSession && before.isValid() && ! historyPaused)
    {
        // The space, and the decay it brought: anything else that moved was the host's doing.
        SettingsHistory::Change change { {}, now, {} };

        for (const auto& key : SettingsHistory::differences (before, now))
            if (state.getParameter (key) == nullptr ? key != SettingsHistory::mics.toString() && key != SceneIDs::speakers.toString()
                                                    : key.startsWith ("decay"))
                change.keys.add (key);

        if (nameOfChange (change.keys) == "Space")
        {
            using Join = SettingsHistory::Join;
            presetJustAdded = false;
            processor.history().record (before, SettingsHistory::with (before, change), ofPreset ? Join::held : Join::never,
                                        [&] (const juce::StringArray& keys) { return ofPreset ? juce::String ("Preset") : nameOfChange (keys); });
        }
    }

    sendHistory();
}

void PageMessages::onHistory (bool redo)
{
    auto& history = processor.history();

    // Not under a control that is being dragged.
    if (held.any() || ! (redo ? history.canRedo() : history.canUndo()))
        return sendHistory();

    const auto change = redo ? history.redo() : history.undo();
    presetJustAdded = false;
    processor.playChange (change);
    seen = processor.currentSettings();
    window.interfaceChanged();
    sentHistory = {};
    sendHistory ((redo ? "Redone: " : "Undone: ") + change.label);
}

void PageMessages::sendHistory (const juce::String& done)
{
    const auto& history = processor.history();
    const auto now = history.undoLabel() + "\n" + history.redoLabel();

    if (done.isEmpty() && now == sentHistory)
        return;

    sentHistory = now;
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("undo", history.undoLabel());
    object->setProperty ("redo", history.redoLabel());
    object->setProperty ("done", done);
    window.send (PageEvents::history, juce::var (object.release()));
}

void PageMessages::onParams (const juce::var& payload)
{
    forEachProperty (payload, [this] (const juce::String& id, const juce::var& value)
    {
        auto* parameter = state.getParameter (id);

        if (parameter == nullptr || ! (value.isDouble() || value.isInt() || value.isInt64()))
            return;

        const auto inGesture = held.isHeld (id);

        if (! inGesture)
            parameter->beginChangeGesture();

        parameter->setValueNotifyingHost (parameter->convertTo0to1 (static_cast<float> (static_cast<double> (value))));

        if (! inGesture)
            parameter->endChangeGesture();

        // The page already shows it, so only host and preset changes travel back.
        watch.noteShown (id);
    });
}

void PageMessages::onGesture (const juce::var& payload)
{
    const auto begin = static_cast<bool> (payload.getProperty ("begin", false));
    const auto ids = payload.getProperty ("ids", juce::var());

    if (auto* array = ids.getArray())
    {
        for (const auto& idVar : *array)
        {
            if (begin)
            {
                if (! held.any())
                    processor.history().close(); // each drag is a step of its own

                held.hold (idVar.toString());
            }
            else
                held.release (idVar.toString());
        }
    }
}

/** A preference the page keeps per computer: only the keys the settings know, helpTags read as a
    boolean, hiddenTips as a list of catalogue keys (anything else in it dropped), news as a
    whole number and favourite as a space's id, starred or not, so the page
    can never write anything else into the settings file. */
void PageMessages::onPrefs (const juce::var& payload)
{
    static const juce::StringArray known { "helpTags" };
    auto out = std::make_unique<juce::DynamicObject>();

    forEachProperty (payload, [&out] (const juce::String& key, const juce::var& value)
    {
        if (known.contains (key) && (value.isBool() || value.isInt() || value.isDouble()))
            out->setProperty (key, static_cast<bool> (value));

        if (key == "hiddenTips" && value.isArray())
        {
            juce::Array<juce::var> keys;

            for (auto& k : *value.getArray())
                if (k.isString() && settings::isTipKey (k.toString()) && keys.size() < settings::maxHiddenTips)
                    keys.addIfNotAlreadyThere (k);

            out->setProperty (key, keys);
        }

        if (key == "sound" && drySounds::exists (value.toString()))
            out->setProperty (key, value.toString());

        if (key == "news" && value.isInt() && static_cast<int> (value) > 0)
            out->setProperty (key, value);

        if (key == "favourite" && settings::isSpaceId (value["id"].toString()))
        {
            auto star = std::make_unique<juce::DynamicObject>();
            star->setProperty ("id", value["id"].toString());
            star->setProperty ("on", static_cast<bool> (value["on"]));
            out->setProperty (key, juce::var (star.release()));
        }
    });

    if (out->getProperties().size() > 0)
        window.prefsChanged (juce::var (out.release()));
}

void PageMessages::onUi (const juce::var& payload)
{
    auto ui = processor.getUiState();
    settingInterface = true;

    forEachProperty (payload, [this, &ui] (const juce::String& key, const juce::var& value)
    {
        if (key == "spaceId")    ui.setProperty (UiIDs::spaceId, value.toString(), nullptr);
        else if (key == "morphSpace") ui.setProperty (UiIDs::morphSpace, value.toString().substring (0, 128), nullptr); // "" for none
        else if (key == "locks") ui.setProperty (UiIDs::locks, value.toString(), nullptr);
        else if (key == "mode")  ui.setProperty (UiIDs::mode, value.toString(), nullptr);
        else if (key == "view")  ui.setProperty (UiIDs::view, value.toString(), nullptr);
        else if (key == "graph") ui.setProperty (UiIDs::graph, value.toString() == "eq" ? "eq" : "decay", nullptr); // only the two graphs there are
        else if (key == "speakers") ui.setProperty (UiIDs::speakers, value.toString().substring (0, 1024), nullptr);
        else if (key == "tempo") processor.setOwnTempo (static_cast<double> (value)); // only the standalone app has one
        else if (key == "skin")
        {
            ui.setProperty (UiIDs::skin, value.toString(), nullptr);
            window.lookChosen (value.toString());
        }
    });

    settingInterface = false;
}

void PageMessages::onDropIr (const juce::var& payload)
{
    const auto stage = payload["stage"].toString();
    const auto id = static_cast<int> (payload["id"]);
    const auto name = dropped.fileName();
    auto ok = true;

    juce::String why; // the files dropped together aren't one impulse response

    if (stage == "start")
    {
        const auto keep = static_cast<bool> (payload["keep"]);
        const auto isRecording = payload["recording"].toString().isNotEmpty();

        if (const auto* files = payload["files"].getArray())
        {
            juce::StringArray names;
            std::vector<std::pair<juce::String, juce::int64>> wanted;

            for (const auto& file : *files)
            {
                names.add (file["name"].toString());
                wanted.push_back ({ file["name"].toString(), static_cast<juce::int64> (file["size"]) });
            }

            if (isRecording)
            {
                ok = splitFiles::tracksOf (names, why).has_value() && dropped.start (id, splitFiles::inSentence (names), wanted, keep);
            }
            else
            {
                const auto set = DrenchedProcessor::importedPath (importFolder, names, why);
                ok = set != juce::File() && dropped.start (id, splitFiles::labelOf (set), wanted, keep);
            }
        }
        else
        {
            ok = dropped.start (id, payload["name"].toString(), static_cast<juce::int64> (payload["size"]), keep);
        }

        droppedInPlaceOf = processor.getUiState().getProperty (UiIDs::irPath).toString();
        droppedRecording = payload["recording"].toString();
    }
    else if (stage == "piece")
        ok = dropped.add (id, payload["data"].toString());
    else if (stage == "cancel")
        dropped.cancel (id);
    else if (stage == "end" && dropped.complete (id) && droppedRecording.isNotEmpty())
    {
        std::vector<juce::File> files;
        std::vector<juce::MemoryBlock> bytes;

        for (auto& file : dropped.takeAll())
        {
            files.push_back (importFolder.getChildFile (juce::File::createLegalFileName (file.name)));
            bytes.push_back (std::move (file.data));
        }

        processor.useRecordingAsync (recordedCapture::Recording (std::move (files), std::move (bytes)), droppedRecording == "clap");
        window.captureChanged();
    }
    else if (stage == "end" && dropped.complete (id))
    {
        const auto inPlaceOf = dropped.keepsSettings() ? std::optional (droppedInPlaceOf) : std::nullopt;
        processor.importImpulseResponseAsync (dropped.takeAll(), inPlaceOf, importFolder,
                                              [this, name, id, guard = std::weak_ptr<int> (alive)] (const juce::String& error, bool plays)
        {
            if (guard.expired())
                return;

            if (plays && presetJustAdded)
                recordSpace (true);

            auto read = std::make_unique<juce::DynamicObject>();
            read->setProperty ("drop", id);
            read->setProperty ("name", name);
            read->setProperty ("error", error);
            read->setProperty ("plays", plays);
            read->setProperty ("id", plays ? ownFiles::idOf (processor.playingOwnFile()) : juce::String());
            window.send (PageEvents::dropRead, juce::var (read.release()));
        });
    }
    else if (stage == "end")
        ok = ! dropped.isCurrent (id); // a drop abandoned earlier has said so already

    if (! ok)
    {
        dropped.cancel (id);
        auto reply = std::make_unique<juce::DynamicObject>();
        reply->setProperty ("name", stage == "start" ? payload["name"].toString() : name);
        reply->setProperty ("why", why);
        reply->setProperty ("large", stage == "start" && why.isEmpty()); // no room for it: the file chooser reads only what it needs
        window.send (PageEvents::dropFailed, juce::var (reply.release()));
    }
}

void PageMessages::onDescribe (const juce::var& payload)
{
    const auto apply = static_cast<bool> (payload.getProperty ("apply", false));
    const auto result = processor.describeRoom (payload.getProperty ("words", "").toString(),
                                                payload.getProperty ("name", "").toString(), apply);
    window.send (PageEvents::described, result);

    if (apply)
        window.interfaceChanged();
}

void PageMessages::onDescribePhoto (const juce::var& payload)
{
    // A photograph dropped on the window comes scaled by the page; otherwise the window
    // asks for one.
    const auto encoded = payload.getProperty ("rgb", "").toString();

    if (encoded.isEmpty())
    {
        window.choosePhoto();
        return;
    }

    juce::MemoryOutputStream decoded;
    const auto wanted = static_cast<std::size_t> (SceneNet::side * SceneNet::side * 3);
    const auto ok = juce::Base64::convertFromBase64 (decoded, encoded) && decoded.getDataSize() == wanted;
    const auto name = payload.getProperty ("name", "").toString().substring (0, 200);

    if (! ok)
    {
        auto reply = std::make_unique<juce::DynamicObject>();
        reply->setProperty ("name", name);
        reply->setProperty ("error", "the picture didn't reach the plugin whole");
        window.send (PageEvents::described, juce::var (reply.release()));
        return;
    }

    std::vector<std::uint8_t> rgb (wanted);
    std::memcpy (rgb.data(), decoded.getData(), wanted);

    std::weak_ptr<int> guard = alive;
    processor.describePhotoAsync (name, std::move (rgb), [this, guard] (const juce::var& result)
    {
        if (guard.expired())
            return;

        window.send (PageEvents::described, result);

        if (result["error"].isVoid())
            window.interfaceChanged();
    });
}

namespace
{
    /** The name of a missing file, for the page to know it by when it is dropped, or the
        names of a set's files. */
    juce::var namesToMatch (const juce::String& fileName)
    {
        const auto names = splitFiles::namesOf (fileName);
        return names.isEmpty() ? juce::var (fileName) : juce::var (names);
    }
}

void PageMessages::sendPresets (const juce::String& message, bool failed, const MissingFile& missing)
{
    juce::Array<juce::var> list;

    for (const auto& file : presets::all (presetFolder))
    {
        juce::String problem;
        const auto settings = presets::read (file, problem);
        auto entry = std::make_unique<juce::DynamicObject>();
        entry->setProperty ("name", file.getFileNameWithoutExtension());
        entry->setProperty ("space", settings.isValid() ? processor.spaceNameOf (settings) : juce::String());
        entry->setProperty ("problem", problem);
        list.add (juce::var (entry.release()));
    }

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("list", list);
    juce::Array<juce::var> ready;

    for (const auto& preset : readyMade::all())
    {
        auto entry = std::make_unique<juce::DynamicObject>();
        entry->setProperty ("name", preset.name);
        entry->setProperty ("group", preset.group);
        entry->setProperty ("space", processor.spaceNameOf (readyMade::settings (preset)));
        ready.add (juce::var (entry.release()));
    }

    object->setProperty ("ready", ready);
    object->setProperty ("current", presetChosen);
    object->setProperty ("currentReady", readyChosen);
    const auto starting = window.startingPreset();
    object->setProperty ("start", starting.ready ? juce::String() : starting.name);
    object->setProperty ("startReady", starting.ready ? starting.name : juce::String());
    object->setProperty ("back", beforePreset.isValid());
    object->setProperty ("message", message);
    object->setProperty ("failed", failed);
    object->setProperty ("missing", namesToMatch (missing.name));
    object->setProperty ("missingCopy", namesToMatch (missing.copy));
    object->setProperty ("missingBytes", missing.bytes);
    window.send (PageEvents::presets, juce::var (object.release()));
}

void PageMessages::ownIrFolderChosen()
{
    ownIrsRead = false;
    listOwnIrs();
}

void PageMessages::listOwnIrs()
{
    sendOwnIrs(); // what it had, at once

    if (lister == nullptr)
        lister = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withThreadName ("Drenched files").withNumberOfThreads (1));

    // An earlier reading still under way is of no more use. The page asks again for what it
    // shows once it has the new list.
    stopMeasuring->store (true);
    stopListing->store (true);
    stopListing = std::make_shared<std::atomic<bool>> (false);

    const auto chosen = window.ownIrFolder();
    std::vector<ownFiles::Folder> folders;

    if (chosen != juce::File())
        folders.push_back ({ chosen, chosen.getFileName().isNotEmpty() ? chosen.getFileName() : chosen.getFullPathName() });

    folders.push_back ({ settings::capturesFolder(), "Captured with Drenched" });
    folders.push_back ({ exportFolder, "Saved from Drenched" });
    folders.push_back ({ importFolder, "Dropped on Drenched" });

    lister->addJob ([this, folders, stop = stopListing, asked = ++ownIrsAsked, guard = std::weak_ptr<int> (alive)]
    {
        auto found = ownFiles::list (folders, *stop);

        if (stop->load())
            return;

        juce::MessageManager::callAsync ([this, asked, guard, found = std::move (found)]() mutable
        {
            if (guard.expired() || asked != ownIrsAsked)
                return;

            ownIrs = std::move (found);
            ownIrsRead = true;
            sendOwnIrs();
        });
    });
}

void PageMessages::sendOwnIrs()
{
    juce::Array<juce::var> list;

    for (const auto& entry : ownIrs.files)
    {
        auto row = std::make_unique<juce::DynamicObject>();
        row->setProperty ("id", ownFiles::idOf (entry.file));
        row->setProperty ("name", entry.name);
        row->setProperty ("group", entry.group);
        list.add (juce::var (row.release()));
    }

    const auto chosen = window.ownIrFolder();
    const auto playing = processor.getUiState().getProperty (UiIDs::irPath).toString();
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("list", list);
    object->setProperty ("folder", chosen == juce::File() ? juce::String() : chosen.getFullPathName());
    object->setProperty ("missing", ownIrsRead && chosen != juce::File() && ! chosen.isDirectory());
    object->setProperty ("reading", ! ownIrsRead);
    object->setProperty ("more", ownIrs.more);
    object->setProperty ("current", juce::File::isAbsolutePath (playing) ? ownFiles::idOf (juce::File (playing)) : juce::String());
    object->setProperty ("saving", exporting != nullptr);
    object->setProperty ("said", std::exchange (exportSaid, {}));
    object->setProperty ("failed", exportFailed);
    window.send (PageEvents::ownIrs, juce::var (object.release()));
}

void PageMessages::saveAsIr (bool trueStereo)
{
    if (exporting != nullptr)
        return; // one at a time

    // After the trial the reverb is silent, and so would the file be.
    if (! licence.isAudioAllowed())
        return savedAsIr ("The trial has ended, so there is no reverb to save. Enter your licence number first.", true);

    const auto name = processor.spaceNameOf (processor.currentSettings());
    const auto credit = creditFor (processor);

    try
    {
        exporting = std::make_unique<ExportedIr> (processor, trueStereo ? ExportedIr::Kind::trueStereo : ExportedIr::Kind::stereo);
    }
    catch (const std::exception&)
    {
        return savedAsIr ("There isn't enough memory to save this reverb.", true);
    }

    if (lister == nullptr)
        lister = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withThreadName ("Drenched files").withNumberOfThreads (1));

    stopMeasuring->store (true); // the page asks again

    lister->addJob ([this, name, credit, guard = std::weak_ptr<int> (alive)]
    {
        juce::String message;
        auto failed = true;

        try
        {
            const auto response = exporting->render (stopExport);

            if (stopExport.load())
                return;

            if (response.empty())
            {
                message = "There is no reverb to save: nothing was heard.";
            }
            else if (const auto file = DrenchedProcessor::writeCapture (response, exporting->sampleRate(), exportFolder, name, credit); file == juce::File())
            {
                message = "The file couldn't be saved in " + exportFolder.getFullPathName() + ". Is the disk full?";
            }
            else
            {
                failed = false;
                message = "Saved in " + exportFolder.getFullPathName() + "."
                        + (credit.isEmpty() ? juce::String() : " Its details hold the recording's credit: give it if you share the file.");
            }
        }
        catch (const std::exception&)
        {
            message = "There isn't enough memory to save this reverb.";
        }

        juce::MessageManager::callAsync ([this, guard, message, failed]
        {
            if (! guard.expired())
                savedAsIr (message, failed);
        });
    });

    sendOwnIrs();
}

void PageMessages::savedAsIr (const juce::String& message, bool failed)
{
    exporting.reset();
    exportSaid = message;
    exportFailed = failed;
    listOwnIrs(); // tells the page, and finds the new file
}

//==============================================================================
// The picture of the person's own impulse response

void PageMessages::inBackground (std::function<void()> job)
{
    // Not the lister's thread, which may be measuring a few thousand files.
    if (painter == nullptr)
        painter = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withThreadName ("Drenched pictures").withNumberOfThreads (1));

    painter->addJob (std::move (job));
}

void PageMessages::noticePicture (bool again)
{
    const auto of = processor.playingOwnFile();
    const auto event = static_cast<int> (processor.getUiState().getProperty (UiIDs::irEvent, 0));

    if (! again && of == picture->of && event == pictureEvent)
        return;

    if (of != picture->of)
    {
        auto none = std::make_shared<Picture>();
        none->of = of;
        picture = std::move (none);
    }

    pictureEvent = event;
    const auto asked = pictureAsked->fetch_add (1) + 1; // one still being looked for is of no more use

    if (of == juce::File())
        return;

    const juce::Array<juce::File> ofAllSorts { settings::capturesFolder(), exportFolder, importFolder };

    inBackground ([this, of, ofAllSorts, had = picture, asked, last = pictureAsked, guard = std::weak_ptr<int> (alive)]
    {
        if (asked != last->load())
            return;

        auto next = std::make_shared<Picture>();
        next->of = of;

        if (const auto found = ownPicture::find (of, ofAllSorts); found.file != juce::File())
        {
            next->changed = found.file.getLastModificationTime();
            next->bytes = found.file.getSize();

            if (found.file == had->file && next->changed == had->changed && next->bytes == had->bytes)
            {
                next->jpeg = had->jpeg;
                next->address = had->address;
            }
            else
            {
                try
                {
                    // As large as the pictures of Drenched's own spaces, or a little larger; a
                    // wide view keeps its length.
                    next->jpeg = Photo::read (found.file, 4096, 1024, ownPicture::mostBytes).dimmed().toJpeg (0.85f);
                    next->address = "/own-picture/" + juce::SHA256 (next->jpeg).toHexString() + ".jpg";
                }
                catch (const std::exception&)
                {
                    // One that can't be read is no picture.
                }
            }

            if (! next->jpeg.isEmpty())
            {
                next->file = found.file;
                next->own = found.own;
            }
        }

        juce::MessageManager::callAsync ([this, guard, asked, next = std::shared_ptr<const Picture> (std::move (next))]
        {
            if (guard.expired() || asked != pictureAsked->load())
                return;

            const auto isNew = next->file != picture->file || next->address != picture->address || next->own != picture->own;
            picture = next;

            if (isNew)
                window.interfaceChanged();
        });
    });
}

juce::var PageMessages::withPicture (juce::var impulseResponse)
{
    const auto playing = processor.playingOwnFile();
    auto* object = impulseResponse.getDynamicObject();

    if (object == nullptr || playing == juce::File())
        return impulseResponse;

    object->setProperty ("id", ownFiles::idOf (playing));

    if (picture->of == playing && picture->file != juce::File())
    {
        auto shown = std::make_unique<juce::DynamicObject>();
        shown->setProperty ("src", picture->address);
        shown->setProperty ("name", picture->file.getFileName());
        shown->setProperty ("own", picture->own);
        object->setProperty ("picture", juce::var (shown.release()));
    }

    return impulseResponse;
}

const juce::MemoryBlock* PageMessages::pictureAt (const juce::String& path) const
{
    return path.isNotEmpty() && path == picture->address ? &picture->jpeg : nullptr;
}

void PageMessages::onPicture (const juce::var& payload)
{
    // The page names the impulse response it showed when the person asked.
    const auto file = processor.playingOwnFile();

    if (file == juce::File() || ownFiles::idOf (file) != payload["id"].toString())
        return pictureSaid ("That impulse response doesn't play any more, so its picture wasn't changed.", true);

    if (static_cast<bool> (payload.getProperty ("choose", false)))
    {
        pictureFor = file;
        window.chooseOwnPicture();
        return;
    }

    if (static_cast<bool> (payload.getProperty ("remove", false)))
    {
        juce::String why;
        const auto name = picture->own ? picture->file.getFileName() : juce::String ("The picture");
        const auto done = ownPicture::remove (file, why);
        return pictureSaid (done ? name + " is in the bin." : why, ! done);
    }

    // A photograph dropped on the window, which the page has made a JPEG file of a sensible size.
    juce::MemoryOutputStream bytes;
    const auto decoded = juce::Base64::convertFromBase64 (bytes, payload["jpeg"].toString());
    const auto header = readPictureHeader (static_cast<const std::uint8_t*> (bytes.getData()), bytes.getDataSize());

    if (! decoded || header.format != PictureHeader::Format::jpeg || ! pictureCanBeRead (header))
        return pictureSaid ("The picture didn't reach the plugin whole. Try again, or choose it with the button.", true);

    keepPicture (file, bytes.getMemoryBlock());
}

void PageMessages::ownPictureChosen (const juce::File& chosen)
{
    inBackground ([this, chosen, of = pictureFor, guard = std::weak_ptr<int> (alive)]
    {
        juce::MemoryBlock jpeg;
        juce::String why;

        try
        {
            // Large enough for the largest window, and no larger: the photograph stays where it was.
            jpeg = Photo::read (chosen, 4096, 1440).toJpeg (0.9f);
        }
        catch (const std::exception& e)
        {
            why = juce::String::fromUTF8 (e.what());
        }

        juce::MessageManager::callAsync ([this, guard, chosen, of, jpeg, why]
        {
            if (guard.expired())
                return;

            if (jpeg.isEmpty())
                pictureSaid (chosen.getFileName() + " couldn't be used: " + (why.isNotEmpty() ? why : juce::String ("there isn't enough memory")) + ".", true);
            else
                keepPicture (of, jpeg);
        });
    });
}

void PageMessages::keepPicture (const juce::File& impulseResponse, const juce::MemoryBlock& jpeg)
{
    juce::String why;
    const auto kept = ownPicture::keep (impulseResponse, jpeg, why);
    pictureSaid (kept ? "The picture is saved beside " + splitFiles::labelOf (impulseResponse) + ", as " + splitFiles::nameOf (impulseResponse) + ".jpg." : why, ! kept);
}

void PageMessages::pictureSaid (const juce::String& message, bool failed)
{
    exportSaid = message;
    exportFailed = failed;
    sendOwnIrs();
    noticePicture (true);
}

void PageMessages::loadOwnIr (const juce::String& id)
{
    // Only a file that was listed: the page can't name any other.
    for (const auto& entry : ownIrs.files)
        if (ownFiles::idOf (entry.file) == id)
            return processor.loadImpulseResponseAsync (entry.file);
}

/** Measures the files the page is showing, and tells it as they are done. What it showed
    before is of no more use to it. */
void PageMessages::measureOwnIrs (const juce::var& ids)
{
    constexpr int mostAtOnce = ownFiles::mostListed; // all of them, when the page sorts by length
    const auto* wanted = ids.getArray();

    if (wanted == nullptr || lister == nullptr)
        return;

    std::set<juce::String> asked;

    for (const auto& id : *wanted)
        if (static_cast<int> (asked.size()) < mostAtOnce)
            asked.insert (id.toString());

    std::vector<juce::File> files;

    // Only files that were listed, in the list's order.
    for (const auto& entry : ownIrs.files)
        if (asked.contains (ownFiles::idOf (entry.file)))
            files.push_back (entry.file);

    stopMeasuring->store (true);
    stopMeasuring = std::make_shared<std::atomic<bool>> (false);

    lister->addJob ([this, files = std::move (files), stop = stopMeasuring, guard = std::weak_ptr<int> (alive)]
    {
        juce::Array<juce::var> done;
        auto told = juce::Time::getMillisecondCounter();

        for (size_t i = 0; i < files.size() && ! stop->load(); ++i)
        {
            const auto details = ownFiles::detailsOf (files[i]);
            auto row = std::make_unique<juce::DynamicObject>();
            row->setProperty ("id", ownFiles::idOf (files[i]));
            row->setProperty ("decay", details.decaySeconds);
            row->setProperty ("kind", details.kind);
            done.add (juce::var (row.release()));

            if (const auto now = juce::Time::getMillisecondCounter(); now - told >= 250 || i + 1 == files.size())
            {
                told = now;

                juce::MessageManager::callAsync ([this, guard, list = std::exchange (done, {})]
                {
                    if (guard.expired())
                        return;

                    auto object = std::make_unique<juce::DynamicObject>();
                    object->setProperty ("list", list);
                    window.send (PageEvents::ownIrDetails, juce::var (object.release()));
                });
            }
        }
    });
}

void PageMessages::loadPreset (const juce::ValueTree& settings, const juce::String& name, bool ready, bool added)
{
    const auto before = processor.currentSettings();
    const auto held = processor.playPreset (settings);
    beforePreset = before;
    presetChosen = ready ? juce::String() : name;
    readyChosen = ready ? name : juce::String();
    window.interfaceChanged();
    MissingFile missing { DrenchedProcessor::missingFileOf (settings), {}, 0 };
    juce::String lacking;

    if (missing.name.isNotEmpty())
    {
        // The sender's copy has another name when they had two files of the same one.
        missing.copy = splitFiles::clipped (settings.getProperty (SceneIDs::irCopy).toString());
        missing.bytes = static_cast<juce::int64> (settings.getProperty (SceneIDs::irBytes, 0));
        auto byName = settings.createCopy();
        byName.removeProperty (SceneIDs::irBytes, nullptr);
        const auto several = ! splitFiles::namesOf (missing.name).isEmpty();

        lacking << " The impulse response it plays, " << splitFiles::inWords (missing.name);

        if (missing.copy.isNotEmpty() && ! missing.copy.equalsIgnoreCase (missing.name))
            lacking << (several ? ", or its copies " : " or its copy ") << splitFiles::inWords (missing.copy);

        lacking << ", couldn't be found on this computer";

        if (DrenchedProcessor::missingFileOf (byName).isEmpty())
            lacking << (several ? ", which has other files of those names" : ", which has another file of that name");

        lacking << (several ? ". Drop those files on this window together, then choose Update to keep them with the preset."
                            : ". Drop that file on this window, then choose Update to keep it with the preset.");
    }

    sendPresets (name + (added ? " is in your presets, and loaded." : " loaded.")
                     + (held.isEmpty() ? juce::String() : " Locked and held: " + held.joinIntoString (", ") + ".") + lacking,
                 false, missing);
}

void PageMessages::addPresets (const juce::var& files)
{
    juce::StringArray added, refused;
    juce::String problem, why;

    for (int i = 0; i < juce::jmin (files.size(), presets::mostListed); ++i)
    {
        const auto name = files[i].getProperty ("name", "").toString();
        const auto file = presets::add (presetFolder, name, files[i].getProperty ("text", "").toString(), problem);

        if (file != juce::File())
        {
            added.addIfNotAlreadyThere (file.getFileNameWithoutExtension());
        }
        else
        {
            refused.add (presets::usableName (name));
            why = problem;
        }
    }

    // One is there to be heard; of several, none is more wanted than the others.
    if (added.size() == 1 && refused.isEmpty())
        if (const auto settings = presets::read (presets::find (presetFolder, added[0]), problem); settings.isValid())
            return loadPreset (settings, added[0], false, true);

    if (added.isEmpty() && refused.size() == 1)
        return sendPresets (refused[0] + " wasn't added. " + why, true);

    juce::String message;

    if (! added.isEmpty())
        message << added.joinIntoString (", ") << (added.size() == 1 ? " is" : " are") << " in your presets.";

    if (! refused.isEmpty())
        message << (message.isEmpty() ? "" : " ") << "Not added: " << refused.joinIntoString (", ") << ". " << why;

    sendPresets (message, ! refused.isEmpty());
}

namespace
{
    /** Added to what is said of a preset just saved. */
    juce::String withoutCopy (const juce::File& preset)
    {
        return presets::lacksCopy (preset) ? " Its impulse response couldn't be copied into the presets folder, so it plays only on this computer." : "";
    }
}

void PageMessages::onPreset (const juce::String& action, const juce::var& payload)
{
    const auto name = payload.getProperty ("name", "").toString();

    if (action == "save")
    {
        const auto settings = processor.currentSettings();
        const auto file = presets::saveNew (presetFolder, name.trim().isNotEmpty() ? name : processor.spaceNameOf (settings), settings);

        if (file == juce::File())
            return sendPresets ("The preset couldn't be saved. Check there is room on the disk, and that Drenched may write to " + presetFolder.getFullPathName() + ".", true);

        presetChosen = file.getFileNameWithoutExtension();
        readyChosen = {};
        return sendPresets ("Saved as " + presetChosen + "." + withoutCopy (file));
    }

    if (action == "ready")
    {
        const auto* preset = readyMade::find (name);

        if (preset == nullptr)
            return sendPresets ("That preset is no longer there.", true);

        // Levels set for this project's speakers and tracks aren't the preset's to change.
        const auto now = processor.currentSettings();
        auto settings = readyMade::settings (*preset);

        for (const auto& kept : { juce::Identifier (ParamIDs::output), SceneIDs::speakers, juce::Identifier (ParamIDs::duckSidechain) })
            settings.setProperty (kept, now.getProperty (kept), nullptr);

        return loadPreset (settings, name, true);
    }

    if (action == "back")
    {
        if (beforePreset.isValid())
        {
            processor.playPreset (std::exchange (beforePreset, {}), false);
            presetChosen = {};
            readyChosen = {};
            window.interfaceChanged();
        }

        return sendPresets ("Back to the settings you had.");
    }

    // The preset new instances open with, or none: how Drenched comes.
    if (action == "start" && ! static_cast<bool> (payload.getProperty ("on", true)))
    {
        window.startingPresetChosen ({});
        return sendPresets ("New instances open as Drenched comes.");
    }

    if (action == "start" && static_cast<bool> (payload.getProperty ("ready", false)))
    {
        if (readyMade::find (name) == nullptr)
            return sendPresets ("That preset is no longer there.", true);

        window.startingPresetChosen ({ name, true });
        return sendPresets ("New instances open with " + name + ".");
    }

    const auto file = presets::find (presetFolder, name);

    if (file == juce::File())
        return sendPresets ("That preset is no longer there.", true);

    const auto found = file.getFileNameWithoutExtension();

    if (action == "update")
    {
        if (! presets::write (file, processor.currentSettings()))
            return sendPresets (found + " couldn't be saved, and is as it was.", true);

        presetChosen = found;
        readyChosen = {};
        return sendPresets (found + " now holds the current settings." + withoutCopy (file));
    }

    if (action == "load")
    {
        juce::String problem;
        const auto settings = presets::read (file, problem);

        if (! settings.isValid())
            return sendPresets (problem, true);

        return loadPreset (settings, found, false);
    }

    if (action == "start")
    {
        juce::String problem;

        if (! presets::read (file, problem).isValid())
            return sendPresets (problem, true);

        window.startingPresetChosen ({ found, false });
        return sendPresets ("New instances open with " + found + ".");
    }

    const auto starts = window.startingPreset() == StartingPreset { found, false };

    if (action == "rename")
    {
        juce::String problem;
        const auto renamed = presets::rename (presetFolder, found, payload.getProperty ("to", "").toString(), problem);

        if (renamed == juce::File())
            return sendPresets (problem, true);

        if (presetChosen == found)
            presetChosen = renamed.getFileNameWithoutExtension();

        if (starts)
            window.startingPresetChosen ({ renamed.getFileNameWithoutExtension(), false });

        return sendPresets();
    }

    if (action == "delete")
    {
        if (! presets::remove (file))
            return sendPresets (found + " couldn't be deleted.", true);

        if (presetChosen == found)
            presetChosen = {};

        if (starts)
            window.startingPresetChosen ({});

        return sendPresets (found + " deleted." + (starts ? " New instances open as Drenched comes." : ""));
    }
}

void PageMessages::onScene (const juce::String& action, const juce::var& payload)
{
    const auto number = static_cast<int> (payload.getProperty ("number", 0));
    const auto name = payload.getProperty ("name", "").toString();

    if (action == "store")
    {
        if (const auto stored = processor.storeScene (number, name); stored > 0 && number == 0)
            processor.recallScene (stored); // a new scene is the one playing
    }
    else if (action == "rename")
    {
        processor.renameScene (number, name);
    }
    else if (action == "delete")
    {
        processor.deleteScene (number);
    }
    else if (action == "recall")
    {
        processor.recallScene (number);
    }

    window.interfaceChanged();
}

void PageMessages::onPasteText (const juce::var& payload)
{
    auto reply = std::make_unique<juce::DynamicObject>();
    reply->setProperty ("target", payload["target"]);
    reply->setProperty ("text", window.clipboardText().substring (0, 4096));
    window.send (PageEvents::pasted, juce::var (reply.release()));
}

void PageMessages::onListen (const juce::var& payload)
{
    const auto again = payload["again"];

    if (const auto sound = payload["sound"].toString(); sound.isNotEmpty())
        processor.playTestSound (sound, again.isBool() && static_cast<bool> (again));
    else
        processor.stopTestSound();

    // Told whatever came of it: the page may show what it asked for already.
    sentListening.reset();
    refreshListening();
}

void PageMessages::refreshListening()
{
    const auto& check = processor.getSoundCheck();
    const std::pair now { check.state(), check.playsAgain() };

    if (now == sentListening)
        return;

    static constexpr const char* names[] { "off", "waiting", "playing", "stopped" };

    sentListening = now;
    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("state", names[static_cast<int> (now.first)]);
    object->setProperty ("again", now.second);
    window.send (PageEvents::listening, juce::var (object.release()));
}

//==============================================================================
// Report a bug

void PageMessages::noteStep (const juce::String& name, const juce::var& payload)
{
    juce::String what;

    if (name == "gesture" || name == "copyText" || name == "pasteText" || name == "eqSolo" || name == "wetOnly" || name == "speakerSolo" || name == "recent" || name == "hostKey" || name == "corner")
        return;

    if (name == "params" || name == "ui")
    {
        juce::StringArray changed;

        forEachProperty (payload, [&] (const juce::String& id, const juce::var& value)
        {
            if (changed.size() < 6)
                changed.add (name == "ui" && value.isString() ? id + " " + value.toString().substring (0, 40) : id);
        });

        what = (name == "params" ? "changed " : "interface: ") + changed.joinIntoString (", ");
    }
    else if (name == "dropIr")
    {
        if (payload.getProperty ("stage", "").toString() != "start")
            return;

        what = "dropped a file on the window";
    }
    else if (name == "describePhoto")
    {
        what = payload.hasProperty ("rgb") ? "dropped a photograph on the window" : "chose Photograph a room";
    }
    else if (name == "describe")
    {
        if (! static_cast<bool> (payload.getProperty ("apply", false)))
            return;

        what = "described a room in words";
    }
    else
    {
        what = name == "ready" ? juce::String ("window opened") : name;
    }

    // A drag sends the same change many times; once is enough.
    if (what != lastStep)
        crashReports::step (lastStep = what);
}

void PageMessages::refreshNewer()
{
    if (library::added() != sentLibrary)
    {
        sentLibrary = library::added();
        window.send (PageEvents::library, library::forInterface());
    }

    if (! newerWanted || processor.newerSpacesVersion() == sentNewerVersion)
        return;

    sentNewerVersion = processor.newerSpacesVersion();
    window.send (PageEvents::newer, processor.newerSpacesInfo());
}

void PageMessages::refreshSpots()
{
    if (spotsRoom.isEmpty() || processor.spotsVersion() == sentSpotsVersion)
        return;

    sentSpotsVersion = processor.spotsVersion();
    window.send (PageEvents::spots, processor.spotsInfo (spotsRoom));
}

juce::var PageMessages::reportInfo (bool withDetails) const
{
    auto info = reports.status();
    auto* object = info.getDynamicObject();
    const auto crash = crashReports::pending (crashFolder);

    object->setProperty ("crash", crash.has_value() ? juce::var (crash->when.formatted ("%d %b %Y, %H:%M")) : juce::var (false));
    object->setProperty ("server", ReportSender::server().isNotEmpty());

    if (withDetails)
    {
        object->setProperty ("details", processor.bugReportDetails());
        object->setProperty ("steps", crashReports::recentSteps());
        object->setProperty ("crashText", crash.has_value() ? crash->text : juce::String());
    }

    return info;
}

juce::String PageMessages::reportText (const juce::String& description, bool crash) const
{
    juce::StringArray parts;
    parts.add ("What I was doing:\n" + (description.trim().isNotEmpty() ? description.trim() : juce::String ("(not written)")));
    parts.add ("Setup:\n" + processor.bugReportDetails());

    if (const auto steps = crashReports::recentSteps(); steps.isNotEmpty())
        parts.add ("What Drenched last did:\n" + steps);

    if (crash)
        if (const auto pending = crashReports::pending (crashFolder))
            parts.add ("Crash:\n" + pending->text);

    return parts.joinIntoString ("\n\n");
}

void PageMessages::onReportSend (const juce::var& payload)
{
    const auto description = payload.getProperty ("description", "").toString().trim().substring (0, 8000);
    const auto crash = static_cast<bool> (payload.getProperty ("crash", false)) ? crashReports::pending (crashFolder)
                                                                                : std::optional<crashReports::Crash>();

    // A bug report says what happened; a crash report has the crash.
    if (description.isEmpty() && ! crash.has_value())
        return;

    auto* object = new juce::DynamicObject();
    object->setProperty ("kind", crash.has_value() ? "crash" : "bug");
    object->setProperty ("description", description);
    object->setProperty ("replyTo", payload.getProperty ("replyTo", "").toString().trim().substring (0, 254));
    object->setProperty ("details", processor.bugReportDetails());
    object->setProperty ("steps", crashReports::recentSteps());

    if (crash.has_value())
        object->setProperty ("crash", crash->text);

    // Once it has arrived, the crash report is done with.
    std::function<void()> onSent;

    if (crash.has_value())
        onSent = [file = crash->file] { crashReports::handled (file); };

    crashReports::step (crash.has_value() ? "sent a crash report" : "sent a bug report");
    reports.send (juce::var (object), std::move (onSent));
}

} // namespace drenched
