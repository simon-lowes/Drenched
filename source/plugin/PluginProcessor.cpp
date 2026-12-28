#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "CrashReports.h"
#include "KnobPages.h"
#include "Settings.h"
#include "ChannelLayouts.h"
#include "Content.h"
#include "MovedFiles.h"
#include "Photo.h"
#include "RecordedCapture.h"
#include "RecordingCache.h"
#include "SplitFiles.h"
#include "Spots.h"
#include "WholeFile.h"

#include <drenched/ClapCapture.h>
#include <drenched/Mix.h>
#include <drenched/RoomDescription.h>
#include <drenched/RoomMatch.h>
#include <drenched/SceneNet.h>
#include <drenched/SofaResponse.h>
#include <drenched/Spaces.h>
#include <drenched/SurroundResponse.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace drenched
{

namespace
{
    const juce::Identifier stateVersionID { "version" };
    // The oldest version that plays the session as saved (written only when that is
    // later than 2: algorithms need 3, a mic rig 4). Older readers say the session plays differently.
    const juce::Identifier minReaderID { "minReader" };
    constexpr int algorithmReader = 3;
    constexpr int rigReader = 4; // a session with a mic rig needs 4

    /** Whether the session or any of its scenes has a mic rig. */
    bool usesRig (const juce::ValueTree& tree)
    {
        if (tree.hasType (drenched::rig::tree))
            return true;

        for (const auto& child : tree)
            if (usesRig (child))
                return true;

        return false;
    }

    /** Whether the session or any of its scenes plays an algorithm. */
    bool usesAlgorithm (const juce::ValueTree& tree)
    {
        if (tree.getProperty (drenched::UiIDs::spaceId).toString().startsWith ("algorithm-"))
            return true;

        for (const auto& child : tree)
            if (usesAlgorithm (child))
                return true;

        return false;
    }

    /** When a room's early reflections give way to its late reverberation, for a morph of
        the tail alone. A delayed direct sound stays with the early reflections. */
    double tailStart (const drenched::ImpulseResponseRequest& room)
    {
        return std::max (drenched::mixingTimeSeconds (room), 0.001 * static_cast<double> (room.directDelayMs) + 0.002);
    }

    constexpr const char* stateType = "DrenchedState"; // the session's outermost tag

    // How loud a loaded response plays (see LoadedLevel). New instances write "fileRate"
    // and keep it in every session they save. A session saved before it was written
    // doesn't have it, and plays at the session rate's level, as it always did, however
    // often it is loaded and saved again.
    const juce::Identifier loadedLevelID { "loadedLevel" };
    constexpr const char* fileRateLevel = "fileRate";

    // How a loaded response ends (see LoadedEnd), kept the same way: new instances write
    // "natural", and a session saved before that was written cuts it off at its hiss still.
    const juce::Identifier loadedEndID { "loadedEnd" };
    constexpr const char* naturalEnd = "natural";

    /** Where the impulse response file is now that a session, scene or preset names: where it
        was saved, or where it most likely moved to (see MovedFiles.h). {} when it can't be
        found, or only another file of its name can. */
    juce::File findImpulseResponse (const juce::ValueTree& settings)
    {
        return movedFiles::find (settings.getProperty (SceneIDs::irPath).toString(), juce::File::getSpecialLocation (juce::File::userHomeDirectory),
                                 { settings::loadIrFolder(), settings::capturesFolder(), settings::importedFolder() },
                                 settings::loadTrustedShares(), static_cast<juce::int64> (settings.getProperty (SceneIDs::irBytes, 0)));
    }
}

juce::AudioProcessor::BusesProperties DrenchedProcessor::busesProperties()
{
    auto buses = BusesProperties()
                     .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput ("Output", juce::AudioChannelSet::stereo(), true);

    // One output per mic group lane, off until the host turns it on. An Audio Unit has no
    // outputs that are off (all of them are on, always), and Logic and GarageBand play only
    // the first output of an effect, so a group sent elsewhere would go silent there: the
    // Audio Units and the standalone app have no group outputs at all. The same goes for
    // the Ambisonic output after them (there, set the main output to Ambisonics instead).
    // Outputs are only ever added at the end, so a host's routing to the old ones holds.
    using W = juce::AudioProcessor;
    const auto loadedAs = juce::PluginHostType::getPluginLoadedAs();

    // What Ducking can follow instead of the main input. Off until the host turns it on (an
    // Audio Unit's is always on, and silent with nothing routed to it). The standalone app
    // has nowhere to route one from.
    if (loadedAs != W::wrapperType_Standalone)
        buses = buses.withInput ("Sidechain", juce::AudioChannelSet::stereo(), false);

    if (loadedAs != W::wrapperType_AudioUnit && loadedAs != W::wrapperType_AudioUnitv3 && loadedAs != W::wrapperType_Standalone)
    {
        for (int slot = 1; slot <= micGroupSlots; ++slot)
            buses = buses.withOutput ("Mic group " + juce::String (slot), juce::AudioChannelSet::stereo(), false);

        buses = buses.withOutput ("Ambisonic", juce::AudioChannelSet::ambisonic (1), false);
    }

    return buses;
}

DrenchedProcessor::DrenchedProcessor()
    : AudioProcessor (busesProperties()),
      state (*this, nullptr, stateType, createParameterLayout())
{
    const auto raw = [this] (const char* id)
    {
        auto* parameter = state.getParameter (id);
        return Setting (state.getRawParameterValue (id), parameter->convertFrom0to1 (parameter->getDefaultValue()));
    };

    params.mix = raw (ParamIDs::mix);
    params.output = raw (ParamIDs::output);
    params.predelay = raw (ParamIDs::predelay);
    params.predelaySync = raw (ParamIDs::predelaySync);
    params.predelayNote = raw (ParamIDs::predelayNote);
    params.size = raw (ParamIDs::size);
    params.brightness = raw (ParamIDs::brightness);
    params.earlyLate = raw (ParamIDs::earlyLate);
    params.distance = raw (ParamIDs::distance);
    params.wetLowCut = raw (ParamIDs::wetLowCut);
    params.wetHighCut = raw (ParamIDs::wetHighCut);
    params.width = raw (ParamIDs::width);
    params.ducking = raw (ParamIDs::ducking);
    params.monoBelow = raw (ParamIDs::monoBelow);
    params.freeze = raw (ParamIDs::freeze);
    params.crossover = raw (ParamIDs::crossover);
    params.living = raw (ParamIDs::living);
    params.movement = raw (ParamIDs::movement);
    params.movementRate = raw (ParamIDs::movementRate);
    params.reverse = raw (ParamIDs::reverse);
    params.gate = raw (ParamIDs::gate);
    params.attack = raw (ParamIDs::attack);
    params.directLevel = raw (ParamIDs::directLevel);
    params.directDelay = raw (ParamIDs::directDelay);
    params.directColour = raw (ParamIDs::directColour);
    params.crossFeed = raw (ParamIDs::crossFeed);
    params.diffusion = raw (ParamIDs::diffusion);
    params.density = raw (ParamIDs::density);
    params.closeFar = raw (ParamIDs::closeFar);
    params.shimmer = raw (ParamIDs::shimmer);
    params.shimmerInterval = raw (ParamIDs::shimmerInterval);
    params.duckSidechain = raw (ParamIDs::duckSidechain);
    params.duckReturn = raw (ParamIDs::duckReturn);
    params.levelMatch = raw (ParamIDs::levelMatch);
    params.duckFocus = raw (ParamIDs::duckFocus);
    params.gateNote = raw (ParamIDs::gateNote);
    params.deEss = raw (ParamIDs::deEss);
    params.drive = raw (ParamIDs::drive);
    params.echo = raw (ParamIDs::echo);
    params.echoTime = raw (ParamIDs::echoTime);
    params.echoNote = raw (ParamIDs::echoNote);
    params.through = raw (ParamIDs::through);
    params.throughAmount = raw (ParamIDs::throughAmount);
    params.morph = raw (ParamIDs::morph);
    params.morphTail = raw (ParamIDs::morphTail);

    for (size_t g = 0; g < params.micGroupLevel.size(); ++g)
    {
        params.micGroupLevel[g] = raw (ParamIDs::micGroupLevel[g]);
        params.micGroupMute[g] = raw (ParamIDs::micGroupMute[g]);
        params.micGroupAcross[g] = raw (ParamIDs::micGroupAcross[g]);
        params.micGroupAlong[g] = raw (ParamIDs::micGroupAlong[g]);
        params.micGroupTurn[g] = raw (ParamIDs::micGroupTurn[g]);
    }
    params.cloudSize = raw (ParamIDs::cloudSize);
    params.listenerX = raw (ParamIDs::listenerX);
    params.sourceX = raw (ParamIDs::sourceX);
    params.lowCpu = raw (ParamIDs::lowCpu);
    params.scene = raw (ParamIDs::scene);
    params.bypass = raw (ParamIDs::bypass);

    for (size_t band = 0; band < params.eqFrequency.size(); ++band)
    {
        params.eqFrequency[band] = raw (ParamIDs::eqFrequency[band]);
        params.eqGain[band] = raw (ParamIDs::eqGain[band]);
        params.eqQ[band] = raw (ParamIDs::eqQ[band]);
        params.eqShape[band] = raw (ParamIDs::eqShape[band]);
        params.eqOn[band] = raw (ParamIDs::eqOn[band]);
    }

    // A new instance opens on the first recorded space, with the graph on its measured decay.
    if (const auto& recordings = library::spaces(); ! recordings.empty())
    {
        getUiState().setProperty (UiIDs::spaceId, recordings.front().id, nullptr);

        if (const auto* bands = recordings.front().info["bands"].getArray())
            for (size_t band = 0; band < params.decay.size() && static_cast<int> (band) < bands->size(); ++band)
                for (const auto* id : { ParamIDs::decay[band], ParamIDs::decayRight[band] })
                    if (auto* parameter = state.getParameter (id))
                        parameter->setValueNotifyingHost (parameter->convertTo0to1 (static_cast<float> (static_cast<double> ((*bands)[static_cast<int> (band)]))));
    }

    setOwnTempo (tempoSync::usualOwn); // the standalone app's, whose sessions have a tempo of their own

    for (size_t band = 0; band < params.decay.size(); ++band)
    {
        params.decay[band] = raw (ParamIDs::decay[band]);
        params.decayRight[band] = raw (ParamIDs::decayRight[band]);
    }

    params.decayLink = raw (ParamIDs::decayLink);

    state.state.setProperty (loadedLevelID, fileRateLevel, nullptr);
    state.state.setProperty (loadedEndID, naturalEnd, nullptr);

    builder = std::make_unique<KernelBuilder> (reverb);

    for (size_t slot = 0; slot < laneBuilders.size(); ++slot)
        laneBuilders[slot] = std::make_unique<KernelBuilder> (laneReverbs[slot]);

    morphBuilder = std::make_unique<KernelBuilder> (morphReverb);
    ambiBuilder = std::make_unique<KernelBuilder> (ambiReverb);
    ambiMorphBuilder = std::make_unique<KernelBuilder> (ambiMorphReverb);

    for (size_t slot = 0; slot < ambiLaneBuilders.size(); ++slot)
        ambiLaneBuilders[slot] = std::make_unique<KernelBuilder> (ambiLaneReverbs[slot]);
    cacheUiState();
    state.state.addListener (this);
    keepSessionForSaving();
    startTimerHz (20);

    // A crash in Drenched leaves a report to offer next time (CrashReports.h). Tests that
    // crash on purpose turn it off with DRENCHED_CRASH_REPORTS=0.
    if (juce::SystemStats::getEnvironmentVariable ("DRENCHED_CRASH_REPORTS", "1") != "0")
        crashReports::install (settings::crashFolder(), aboutThisBuild());

    crashReports::step ("opened in " + juce::String (juce::PluginHostType().getHostDescription()));
}

DrenchedProcessor::~DrenchedProcessor()
{
    stopTimer();
    state.state.removeListener (this);
    lifetime.reset();

    // A capture still being worked out reads the recorder through this, so it has to end
    // before the recorder does: waiting for ever is better than freeing it under the job.
    loader.removeAllJobs (true, -1);
    recordingStopped.store (true);

    if (recordingReader != nullptr)
        recordingReader->removeAllJobs (true, -1);

    spotsClosing.store (true);
    downloader.removeAllJobs (true, -1);
    builder.reset();
}

double DrenchedProcessor::getTailLengthSeconds() const
{
    auto seconds = reverb.tailSeconds();

    // While Morph is up, the morph space rings too.
    if (morphActive.load() && params.morph.load() > 0.0f)
        seconds = std::max (seconds, morphReverb.tailSeconds());

    // CLAP counts the tail in samples, and its wrapper converts without a check, so a frozen
    // (endless) tail would reach the host as none at all and the host could stop the plugin
    // as soon as its input went quiet. INT32_MAX samples is how CLAP says endless.
    if (is_clap && std::isinf (seconds))
        if (const auto rate = getSampleRate() > 0.0 ? getSampleRate() : preparedRate.load(); rate > 0.0)
            return static_cast<double> (std::numeric_limits<std::int32_t>::max()) / rate;

    return seconds;
}

bool DrenchedProcessor::knownSpaceId (const juce::String& id)
{
    if (id == "user" || id == "described" || library::find (id) != nullptr)
        return true;

    for (const auto& space : bundledSpaces)
        if (id == space.id)
            return true;

    for (const auto& algorithm : algorithmSpaces)
        if (id == algorithm.id)
            return true;

    return false;
}

bool DrenchedProcessor::savedByNewer()
{
    const auto morphId = getUiState().getProperty (UiIDs::morphSpace, "").toString();
    return newerSession.load() || ! knownSpaceId (chosenSpaceId()) || ! rig::readable (getUiState())
           || (morphId.isNotEmpty() && ! knownSpaceId (morphId));
}

int DrenchedProcessor::indexOfSpace (const juce::String& id)
{
    if (library::find (id) != nullptr)
        return librarySpace;

    for (size_t i = 0; i < bundledSpaces.size(); ++i)
        if (id == bundledSpaces[i].id)
            return static_cast<int> (i);

    for (size_t i = 0; i < algorithmSpaces.size(); ++i)
        if (id == algorithmSpaces[i].id)
            return algorithmBase + static_cast<int> (i);

    return -1;
}

juce::String DrenchedProcessor::chosenMorphId()
{
    // Morph moves between two spaces the plugin has: a library recording, a modelled room
    // or an algorithm. An own file or a described room can be the chosen space, not the
    // morph space, and a space can't morph to itself.
    const auto id = getUiState().getProperty (UiIDs::morphSpace, "").toString();
    return indexOfSpace (id) >= 0 && id != chosenSpaceId() ? id : juce::String();
}

juce::String DrenchedProcessor::chosenSpaceId()
{
    return chosenSpaceId (getUiState());
}

juce::String DrenchedProcessor::chosenSpaceId (const juce::ValueTree& ui)
{
    const auto id = ui.getProperty (UiIDs::spaceId, "").toString();

    if (id.isNotEmpty())
        return id;

    // Sessions from before space ids saved the index into the modelled spaces, or the
    // slot after them for a loaded file.
    const auto index = juce::jlimit (0, userSpace, static_cast<int> (ui.getProperty (UiIDs::space, 0)));
    return index == userSpace ? juce::String ("user") : juce::String (bundledSpaces[static_cast<size_t> (index)].id);
}

void DrenchedProcessor::cacheUiState()
{
    auto ui = getUiState();
    const auto id = chosenSpaceId();

    // A space published after this build (a session from a computer that has it): fetched,
    // and it plays when it arrives. Until then the space plays as an unknown one does.
    if (! knownSpaceId (id) && id.isNotEmpty() && juce::MessageManager::existsAndIsCurrentThread())
    {
        if (newerSpaces::find (id).has_value())
            downloadSpace (id);
        else
            checkForNewerSpaces();
    }
    auto index = 0;

    if (id == "user")
        index = userSpace;
    else if (id == "described")
        index = describedBase (ui.getProperty (UiIDs::roomKind, "").toString());
    else if (library::find (id) != nullptr)
        index = librarySpace;
    else
    {
        for (size_t i = 0; i < bundledSpaces.size(); ++i)
            if (id == bundledSpaces[i].id)
                index = static_cast<int> (i);

        for (size_t i = 0; i < algorithmSpaces.size(); ++i)
            if (id == algorithmSpaces[i].id)
                index = algorithmBase + static_cast<int> (i);
    }

    const auto spot = chosenSpot (ui, id);

    if (index == librarySpace)
        loadLibrarySpace (id, false, spot);

    const auto metres = describedSize (ui, id);
    describedWidth.store (metres[0]);
    describedDepth.store (metres[1]);
    describedHeight.store (metres[2]);

    {
        const std::lock_guard lock (recordedLock);
        keptSpaceId = id;
        keptSpot = spot;
    }

    spaceIndex.store (index);
    loadedLevel.store (state.state.hasProperty (loadedLevelID) ? LoadedLevel::fileRate : LoadedLevel::sessionRate);
    loadedEnd.store (state.state.hasProperty (loadedEndID) ? LoadedEnd::natural : LoadedEnd::cut);
    const auto speakers = juce::StringArray::fromTokens (ui.getProperty (UiIDs::speakers, "").toString(), ";", "");
    std::uint32_t muted = 0;

    for (size_t k = 0; k < maxChannels; ++k)
    {
        // A level and a delay. A muted speaker's level is off, for versions before Mute too,
        // and the level it has without its mute comes third.
        auto set = k < static_cast<size_t> (speakers.size()) ? juce::StringArray::fromTokens (speakers[static_cast<int> (k)], " ", "")
                                                              : juce::StringArray();
        set.removeEmptyStrings();
        const auto level = set.size() > 2 ? set[2].getFloatValue() : set.size() > 0 ? set[0].getFloatValue() : 0.0f;
        const auto delay = set.size() > 1 ? set[1].getFloatValue() : 0.0f;
        speakerLevelDb[k].store (juce::jlimit (SpeakerTrim::minLevelDb, SpeakerTrim::maxLevelDb, std::isfinite (level) ? level : 0.0f));
        speakerDelayMs[k].store (juce::jlimit (0.0f, SpeakerTrim::maxDelayMs, std::isfinite (delay) ? delay : 0.0f));

        if (set.size() > 2)
            muted |= 1u << k;
    }

    mutedSpeakers.store (muted);

    // Kept as the host's too, which the window shows, also while no audio runs.
    if (const auto tempo = ownTempo())
    {
        sessionTempo.store (*tempo);
        hostTempo.store (*tempo);
    }

    const auto morphId = chosenMorphId();
    loadMorphSpace (morphId, false);

    {
        const std::lock_guard lock (recordedLock);
        keptMorphId = morphId;
    }

    morphIndex.store (morphId.isEmpty() ? -1 : indexOfSpace (morphId));
    cacheRig();
}

std::optional<ImpulseResponseRequest> DrenchedProcessor::currentRequest (double sampleRate) const
{
    ImpulseResponseRequest request;
    request.sampleRate = sampleRate;
    request.space = spaceIndex.load();
    request.roomMetres = { describedWidth.load(), describedDepth.load(), describedHeight.load() }; // zeros but for a described room

    if (request.space == userSpace)
    {
        // A loaded response, or the first bundled space while its file is missing.
        request.space = 0;
        const std::lock_guard lock (recordedLock);
        request.recorded = recorded;

        // A B-format file is its own captured spot: the rig's mics stand there.
        if (recorded != nullptr && recorded->ambisonic)
            request.spatial = recorded;

        if (recordedWanted.isNotEmpty())
            return std::nullopt;
    }
    else if (request.space == librarySpace)
    {
        // The chosen recording. Until it has loaded the room stays as it was, rather than
        // playing the last recording with the new space's settings (a scene's, say).
        request.space = 0;
        const std::lock_guard lock (recordedLock);
        request.recorded = libraryResponse;
        request.spatial = librarySpatial;

        if (libraryResponse == nullptr || libraryLoadedId != libraryWanted || libraryLoadedSpot != libraryWantedSpot)
            return std::nullopt;
    }

    else if (request.space >= algorithmBase)
    {
        // An algorithm: its shoebox for the early reflections, the living tail for the rest,
        // shaped by its two character settings, which no other space hears.
        const auto& algorithm = algorithmSpaces[static_cast<size_t> (std::min (request.space - algorithmBase,
                                                                               static_cast<int> (algorithmSpaces.size()) - 1))];
        request.space = 0;
        request.algorithmic = true;
        request.roomMetres = { algorithm.width, algorithm.depth, algorithm.height };
        request.diffusionPercent = params.diffusion.load();
        request.densityPercent = params.density.load();
    }

    // A modelled space plays the same in any session, so its requests don't differ by these.
    if (request.recorded != nullptr)
    {
        request.loadedLevel = loadedLevel.load();
        request.loadedEnd = loadedEnd.load();
    }

    fillSettings (request, sampleRate);

    // A modelled room is heard through the rig's mics, when the session has any, and so is
    // a recorded one captured in B-format, with every mic at the captured spot.
    if (! request.algorithmic && (request.recorded == nullptr || request.spatial != nullptr))
    {
        const std::lock_guard lock (rigLock);
        request.mics = rigMics;
    }

    // Each lane's automated move, only where there are mics to move, so it builds nothing
    // new for a session without them.
    if (! request.mics.empty())
        for (size_t g = 0; g < request.laneMoves.size(); ++g)
            request.laneMoves[g] = { params.micGroupAcross[g].load(), params.micGroupAlong[g].load(), params.micGroupTurn[g].load() };

    // At a captured spot those moves are heard only in a build that allows it.
    request.movesAtSpot = movesAtSpot() && request.spatial != nullptr && ! request.mics.empty();

    // For a morph of the tail alone, this space's early reflections have a level of their own.
    if (morphsTailOnly() && morphIndex.load() >= 0)
        request.splitSeconds = tailStart (request);

    return request;
}

void DrenchedProcessor::fillSettings (ImpulseResponseRequest& request, double sampleRate) const
{
    {
        const std::lock_guard lock (layoutLock);
        request.outputs = outputSpeakers;
    }

    request.listenerX = params.listenerX.load() / 100.0f;
    request.sourceX = params.sourceX.load() / 100.0f;
    request.sizePercent = params.size.load();
    request.distancePercent = params.distance.load();
    request.earlyLatePercent = params.earlyLate.load();
    request.livingPercent = params.living.load();
    request.reverse = params.reverse.load() >= 0.5f;
    request.gateMs = tempoSync::gateMs (params.gate.load(), static_cast<int> (std::lround (params.gateNote.load())), hostTempoBpm());
    request.attackMs = params.attack.load();
    request.directLevelDb = params.directLevel.load();
    request.directDelayMs = params.directDelay.load();
    request.directColourDb = params.directColour.load();
    request.crossFeedPercent = params.crossFeed.load();
    request.latencySamples = wantedLatency (sampleRate);
    request.matchLevel = params.levelMatch.load() >= 0.5f;

    for (size_t band = 0; band < params.decay.size(); ++band)
        request.decaySeconds[band] = params.decay[band].load();

    if (params.decayLink.load() < 0.5f)
        for (size_t band = 0; band < params.decayRight.size(); ++band)
            request.rightDecaySeconds[band] = params.decayRight[band].load();
}

std::optional<ImpulseResponseRequest> DrenchedProcessor::laneRequest (int slot, double sampleRate) const
{
    auto request = currentRequest (sampleRate);

    if (! request || ! playsMics (*request)
        || std::none_of (request->mics.begin(), request->mics.end(), [slot] (const VirtualMic& m) { return m.slot == slot; }))
        return std::nullopt;

    request->micSlot = slot;
    return request;
}

void DrenchedProcessor::requestLanes (double sampleRate, bool settle, bool now)
{
    for (int slot = 0; slot < micGroupSlots; ++slot)
    {
        const auto s = static_cast<size_t> (slot);
        const auto request = laneRequest (slot, sampleRate);

        // A lane that starts again starts from silence, not from where it stopped.
        if (request && ! laneActive[s].load())
            laneRestart[s].store (true);

        if (request)
        {
            try
            {
                if (now)
                {
                    if (request != laneBuilders[s]->lastBuilt())
                        laneBuilders[s]->buildNow (*request);
                }
                else
                {
                    laneBuilders[s]->request (*request, settle);
                }
            }
            catch (const std::exception&)
            {
                // Out of memory: the lane keeps what it had.
            }
        }

        // The lane for the Ambisonic output, when it is on.
        const auto onAmbisonic = request.has_value() && ambiOrder.load() > 0;

        if (onAmbisonic)
        {
            auto ambiRequest = *request;

            {
                const std::lock_guard lock (layoutLock);
                ambiRequest.outputs = ambiSpeakers;
            }

            try
            {
                if (now)
                {
                    if (ambiRequest != ambiLaneBuilders[s]->lastBuilt())
                        ambiLaneBuilders[s]->buildNow (ambiRequest);
                }
                else
                {
                    ambiLaneBuilders[s]->request (ambiRequest, settle);
                }
            }
            catch (const std::exception&)
            {
                // Out of memory: it keeps what it had.
            }
        }

        ambiLaneActive[s].store (onAmbisonic);
        laneActive[s].store (request.has_value());
    }
}

void DrenchedProcessor::requestAmbisonic (double sampleRate, bool settle, bool now)
{
    if (ambiOrder.load() <= 0)
        return;

    // The main room as asked for now, for the Ambisonic output's channels.
    auto request = currentRequest (sampleRate);

    if (! request)
        return;

    {
        const std::lock_guard lock (layoutLock);
        request->outputs = ambiSpeakers;
    }

    try
    {
        if (now)
        {
            if (request != ambiBuilder->lastBuilt())
                ambiBuilder->buildNow (*request);
        }
        else
        {
            ambiBuilder->request (*request, settle);
        }
    }
    catch (const std::exception&)
    {
        // Out of memory: the Ambisonic output keeps what it had.
    }
}

namespace
{
    /** A space's own decay, as choosing it sets the decay controls: a library recording's
        measured curve, a modelled room's or an algorithm's, or an own file's as measured. */
    std::optional<std::array<float, 8>> naturalDecay (const juce::String& id, const RecordedResponse* own)
    {
        std::array<float, 8> decay {};

        if (const auto* space = library::find (id))
        {
            const auto* bands = space->info["bands"].getArray();

            if (bands == nullptr || bands->size() != static_cast<int> (decay.size()))
                return std::nullopt;

            for (size_t b = 0; b < decay.size(); ++b)
                decay[b] = static_cast<float> (static_cast<double> ((*bands)[static_cast<int> (b)]));

            return decay;
        }

        for (const auto& space : bundledSpaces)
            if (id == space.id)
                return space.decaySeconds;

        for (const auto& algorithm : algorithmSpaces)
            if (id == algorithm.id)
                return algorithm.decaySeconds;

        if (id == "user" && own != nullptr)
            return own->room.decaySeconds;

        return std::nullopt;
    }
}

std::optional<ImpulseResponseRequest> DrenchedProcessor::morphRequest (double sampleRate) const
{
    const auto index = morphIndex.load();

    if (index < 0)
        return std::nullopt;

    ImpulseResponseRequest request;
    request.sampleRate = sampleRate;
    request.space = index;

    juce::String morphId, chosenId;
    std::shared_ptr<const RecordedResponse> own;

    {
        const std::lock_guard lock (recordedLock);
        morphId = keptMorphId;
        chosenId = keptSpaceId;
        own = recorded;

        if (index == librarySpace)
        {
            // Until the recording has loaded, the morph space plays on as it was.
            if (morphResponse == nullptr || morphLoadedId != morphId)
                return std::nullopt;

            request.space = 0;
            request.recorded = morphResponse;
        }
    }

    if (index >= algorithmBase)
    {
        const auto& algorithm = algorithmSpaces[static_cast<size_t> (std::min (index - algorithmBase,
                                                                               static_cast<int> (algorithmSpaces.size()) - 1))];
        request.space = 0;
        request.algorithmic = true;
        request.roomMetres = { algorithm.width, algorithm.depth, algorithm.height };

        // Moving from one algorithm to another, both keep the character set; from anything
        // else, the algorithm has its own.
        const auto fromAlgorithm = chosenId.startsWith ("algorithm-");
        request.diffusionPercent = fromAlgorithm ? params.diffusion.load() : algorithm.diffusionPercent;
        request.densityPercent = fromAlgorithm ? params.density.load() : algorithm.densityPercent;
    }

    if (request.recorded != nullptr)
    {
        request.loadedLevel = loadedLevel.load();
        request.loadedEnd = loadedEnd.load();
    }

    // A modelled morph room gets a diffuse field of its own, so that beside another
    // modelled room the two don't share their noise, which would sum up to 3 dB louder
    // half way. (Recordings and algorithms share nothing that matters.)
    if (index < userSpace)
        request.noiseSeed = 0x4D6F7270682D3031ull;

    fillSettings (request, sampleRate);

    // The morph space decays at its own curve, changed as the decay controls change the
    // chosen space's: each band by the same proportion. Without a curve to compare with
    // (a described room), it plays its own.
    const auto from = naturalDecay (chosenId, own.get());
    const auto to = naturalDecay (morphId, nullptr);

    if (to.has_value())
    {
        const auto scaled = [&from, &to] (std::array<float, 8>& decay)
        {
            for (size_t b = 0; b < decay.size(); ++b)
            {
                const auto ratio = from.has_value() && (*from)[b] > 0.0f && decay[b] > 0.0f ? decay[b] / (*from)[b] : 1.0f;
                decay[b] = std::clamp ((*to)[b] * ratio, 0.1f, 20.0f);
            }
        };

        scaled (request.decaySeconds);

        if (std::any_of (request.rightDecaySeconds.begin(), request.rightDecaySeconds.end(), [] (float d) { return d > 0.0f; }))
            scaled (request.rightDecaySeconds);
    }

    // Its tail takes over where the chosen space's early reflections end, so nothing is
    // missing between them, whichever room is the bigger.
    if (morphsTailOnly())
    {
        const auto chosen = currentRequest (sampleRate);
        request.splitSeconds = tailStart (chosen.has_value() ? *chosen : request);
    }

    // The mics belong to the chosen space: the morph space plays as it was captured or modelled.
    return request;
}

void DrenchedProcessor::requestMorph (double sampleRate, bool settle, bool now)
{
    if (morphIndex.load() < 0)
    {
        morphActive.store (false);
        ambiMorphActive.store (false);
        return;
    }

    const auto request = morphRequest (sampleRate);

    // A recording still loading: what plays, plays on.
    if (! request)
        return;

    try
    {
        if (now)
        {
            if (request != morphBuilder->lastBuilt())
                morphBuilder->buildNow (*request);
        }
        else
        {
            morphBuilder->request (*request, settle);
        }
    }
    catch (const std::exception&)
    {
        // Out of memory: the morph space plays as it was.
    }

    morphActive.store (true);

    // The Ambisonic output's morph space: the same, for its channels.
    if (ambiOrder.load() <= 0)
    {
        ambiMorphActive.store (false);
        return;
    }

    auto ambiRequest = *request;

    {
        const std::lock_guard lock (layoutLock);
        ambiRequest.outputs = ambiSpeakers;
    }

    try
    {
        if (now)
        {
            if (ambiRequest != ambiMorphBuilder->lastBuilt())
                ambiMorphBuilder->buildNow (ambiRequest);
        }
        else
        {
            ambiMorphBuilder->request (ambiRequest, settle);
        }
    }
    catch (const std::exception&)
    {
        // Out of memory: its morph space plays as it was.
    }

    ambiMorphActive.store (true);
}

void DrenchedProcessor::loadMorphSpace (const juce::String& id, bool now)
{
    const auto* space = library::find (id);

    {
        const std::lock_guard lock (recordedLock);

        if (space == nullptr)
        {
            morphWanted = {};
            morphLoadedId = {};
            morphResponse.reset();
            return;
        }

        if (morphLoadedId == id && morphResponse != nullptr)
        {
            morphWanted = id;
            return;
        }

        if (! now && morphWanted == id)
            return;

        morphWanted = id;
    }

    const auto read = [space, id]
    {
        auto& cache = RecordingCache::shared();
        auto response = cache.find (RecordingCache::keyOf (id));

        if (response == nullptr)
        {
            juce::String error;
            response = library::load (*space, error);
            cache.add (RecordingCache::keyOf (id), response);
        }

        return response;
    };

    // A space played recently is still prepared.
    if (now || RecordingCache::shared().find (RecordingCache::keyOf (id)) != nullptr)
    {
        auto loaded = read();
        const std::lock_guard lock (recordedLock);
        morphResponse = std::move (loaded);
        morphLoadedId = id;
        return;
    }

    std::weak_ptr<int> alive = lifetime;

    loader.addJob ([this, id, read, alive]
    {
        {
            const std::lock_guard lock (recordedLock);

            if (morphWanted != id || (morphLoadedId == id && morphResponse != nullptr))
                return;
        }

        auto loaded = read();

        juce::MessageManager::callAsync ([this, id, alive, loaded = std::move (loaded)]() mutable
        {
            if (alive.expired())
                return;

            {
                const std::lock_guard lock (recordedLock);

                if (morphWanted != id || (morphLoadedId == id && morphResponse != nullptr))
                    return;

                morphResponse = std::move (loaded);
                morphLoadedId = id;
            }

            if (const auto rate = preparedRate.load(); rate > 0.0 && ! isNonRealtime())
                requestMorph (rate, false, false);
        });
    });
}

void DrenchedProcessor::cacheRig()
{
    auto ui = getUiState();
    auto mics = rig::micsOf (ui);
    const auto lanes = rig::lanesOf (ui);

    for (size_t slot = 0; slot < lanes.size(); ++slot)
    {
        laneSide[slot].store (lanes[slot].side);
        laneOwn[slot].store (lanes[slot].ownOutput);
    }

    const std::lock_guard lock (rigLock);

    if (mics != rigMics)
        rigMics = std::move (mics);
}

std::vector<VirtualMic> DrenchedProcessor::playingMics() const
{
    const std::lock_guard lock (rigLock);
    return rigMics;
}

rig::Ack DrenchedProcessor::applyRigMessage (const juce::var& message)
{
    auto ui = getUiState();
    rigAck = rig::apply (ui, message);

    if (rigAck.ok)
    {
        cacheRig();
        hostShouldMarkChanged = true;

        // At once: a mic added or moved is heard without waiting for the timer.
        if (const auto rate = preparedRate.load(); rate > 0.0 && ! isNonRealtime())
        {
            if (auto request = currentRequest (rate))
                builder->request (*request, false);

            requestLanes (rate, false, false);
            requestAmbisonic (rate, false, false);
        }
    }

    return rigAck;
}

int DrenchedProcessor::wantedLatency (double sampleRate) const
{
    auto lowCpu = params.lowCpu.load() >= 0.5f;

    // A session waiting for the timer counts already: the host that loaded it may ask for the
    // delay, or start to bounce, before the timer comes to it.
    {
        const std::lock_guard lock (savedLock);

        if (pendingSession.isValid())
        {
            const auto saved = pendingSession.getChildWithProperty ("id", ParamIDs::lowCpu);
            lowCpu = saved.isValid() && static_cast<double> (saved.getProperty ("value")) >= 0.5;
        }
    }

    return lowCpu ? static_cast<int> (ConvolutionReverb::lowCpuLatency (sampleRate)) : 0;
}

void DrenchedProcessor::updateLatency()
{
    // The reverb delays its dry sound to match the running kernel, so the host only needs
    // telling; a new kernel with the new latency follows. One thread tells it at a time, and
    // the others don't wait for that: told, the host may come straight back in here to
    // prepare. The one that tells it looks again afterwards, so nothing is missed.
    for (;;)
    {
        const auto rate = preparedRate.load();

        if (rate <= 0.0 || wantedLatency (rate) == toldLatency.load() || tellingLatency.exchange (true))
            return;

        const auto wanted = wantedLatency (rate);
        toldLatency.store (wanted);
        setLatencySamples (wanted);
        tellingLatency.store (false);
    }
}

void DrenchedProcessor::timerCallback()
{
    applyPendingSession();

    // Bouncing, the audio thread follows the scene parameter itself, block by block.
    if (! isNonRealtime())
        followSceneParameter();

    cacheUiState();
    keepSessionForSaving();
    pollCapture();

    updateLatency();

    // Bouncing offline, render() builds changes itself, at the block they happen.
    if (const auto rate = preparedRate.load(); rate > 0.0 && ! isNonRealtime())
    {
        if (auto request = currentRequest (rate))
            builder->request (*request);

        requestLanes (rate, true, false);
        requestAmbisonic (rate, true, false);
        requestMorph (rate, true, false);
    }

    // After the space chosen has been asked for, which the sound waits for.
    if (isNonRealtime())
        soundCheck.stop();

    soundCheck.poll (juce::Time::getMillisecondCounterHiRes(), [this] { return reverbNow(); });

    // Once a tick, however many changes there were.
    if (std::exchange (hostShouldMarkChanged, false))
        updateHostDisplay (ChangeDetails{}.withNonParameterStateChanged (true));
}

static_assert (tempoSync::longestMs <= ConvolutionReverb::maxPredelaySeconds * 1000.0, "the delay line must hold every synced note");

DrenchedProcessor::Transport DrenchedProcessor::hostTransport() const
{
    Transport transport;

    if (auto* head = getPlayHead())
    {
        if (const auto position = head->getPosition())
        {
            transport.runs = position->getIsPlaying();

            if (const auto tempo = position->getBpm(); tempo.hasValue())
                transport.bpm = tempoSync::usableTempo (*tempo);
        }
    }

    if (! transport.bpm.has_value())
        transport.bpm = tempoSync::usableTempo (sessionTempo.load (std::memory_order_relaxed)); // 0 in a host

    return transport;
}

std::optional<double> DrenchedProcessor::ownTempo()
{
    if (wrapperType != wrapperType_Standalone)
        return std::nullopt;

    // A damaged session can hold anything.
    const auto bpm = tempoSync::usableTempo (static_cast<double> (getUiState().getProperty (UiIDs::tempo, 0.0)));
    return bpm.has_value() ? juce::jlimit (tempoSync::slowestOwn, tempoSync::fastestOwn, *bpm) : 0.0;
}

void DrenchedProcessor::setOwnTempo (double bpm)
{
    if (wrapperType == wrapperType_Standalone && tempoSync::usableTempo (bpm).has_value())
        getUiState().setProperty (UiIDs::tempo, juce::jlimit (tempoSync::slowestOwn, tempoSync::fastestOwn, bpm), nullptr);
}

float DrenchedProcessor::predelayMs (float requested, std::optional<double> bpm)
{
    // Kept for the interface, which shows a synced pre-delay as a note and its length at
    // this tempo. A bounce that starts before the tempo was ever heard builds a gate set as
    // a note before its first block plays, not a settling time into it.
    if (hostTempo.exchange (bpm.value_or (0.0), std::memory_order_relaxed) <= 0.0 && bpm.has_value() && params.gateNote.load() >= 0.5f)
        offlineSinceBuild = std::numeric_limits<juce::int64>::max() / 2;

    return tempoSync::predelayMs (requested, params.predelaySync.load() >= 0.5f,
                                  static_cast<int> (std::lround (params.predelayNote.load())), bpm);
}

//==============================================================================
std::shared_ptr<const RecordedResponse> DrenchedProcessor::readSofaFile (const juce::File& file, juce::String& error)
{
    // SOFA files of many room measurements can be large; this keeps the
    // whole file and its decoded responses within reason.
    constexpr juce::int64 maxBytes = 512 * 1024 * 1024;

    if (file.getSize() > maxBytes)
    {
        error = file.getFileName() + " is too large to load.";
        return nullptr;
    }

    try
    {
        juce::MemoryBlock data;

        if (! file.loadFileAsData (data) || data.getSize() == 0)
        {
            error = "Drenched couldn't read " + file.getFileName() + ".";
            return nullptr;
        }

        return prepareSofaResponse (data.getData(), data.getSize(), file.getFileNameWithoutExtension().toStdString());
    }
    catch (const std::invalid_argument& e)
    {
        error = juce::String (e.what());
    }
    catch (const std::exception&)
    {
        error = file.getFileName() + " is too large to load.";
    }

    return nullptr;
}

std::shared_ptr<const RecordedResponse> DrenchedProcessor::readImpulseResponse (const juce::File& file, juce::String& error)
{
    // A session or scene from someone else may name a file on their computer; looking at it
    // would sign in to that computer as this person. Shares chosen from here are fine.
    const auto name = splitFiles::inWords (file.getFileName());
    const auto several = splitFiles::filesOf (file).size() > 1;

    if (! movedFiles::mayOpen (file.getFullPathName(), settings::loadTrustedShares()))
    {
        error = name + (several ? " are" : " is") + " on a network share Drenched hasn't been used with on this computer. Load "
              + (several ? "them once yourself to use them." : "it once yourself to use it.");
        return nullptr;
    }

    if (! movedFiles::isFile (file))
    {
        error = "Drenched can't find " + splitFiles::missingInWords (file) + ".";
        return nullptr;
    }

    const auto key = RecordingCache::keyOf (file);

    if (auto kept = RecordingCache::shared().find (key))
        return kept;

    // Reading or preparing a large file can run out of memory, in a 32-bit host above all.
    // Nothing above this expects an exception: on a loader thread it would end the host.
    try
    {
        auto response = readImpulseResponseFile (file, error);
        RecordingCache::shared().add (key, response);
        return response;
    }
    catch (const std::exception&)
    {
        error = name + (several ? " are" : " is") + " too large to load.";
        return nullptr;
    }
}

std::shared_ptr<const RecordedResponse> DrenchedProcessor::readImpulseResponseFile (const juce::File& file, juce::String& error)
{
    if (file.hasFileExtension ("sofa"))
        return readSofaFile (file, error);

    const auto opened = splitFiles::open (file, error);

    if (opened.reader == nullptr)
        return nullptr;

    return prepareFromReader (*opened.reader, splitFiles::nameOf (file), splitFiles::inWords (file.getFileName()), error,
                              opened.bFormat, false, opened.speakers, opened.sources);
}

namespace
{
    juce::String spatialKey (const juce::String& id, const juce::String& spot)
    {
        return RecordingCache::keyOf (spot.isEmpty() ? id + ".foa" : id + ".spot." + spot);
    }

    /** The extra spot a library room plays at: the chosen one once it has been downloaded,
        otherwise none (its bundled spot). */
    juce::String spotToPlay (const juce::String& id, const juce::String& chosen)
    {
        const auto* spot = chosen.isEmpty() ? nullptr : spots::find (id, chosen);
        return spot != nullptr && spots::downloaded (*spot) ? chosen : juce::String();
    }

    /** A library space's recording and its B-format original (null if it has none, or
        if that file can't be read: the room then plays its main pair alone), from the
        cache where they are still there. Allocates; not on the audio thread. */
    std::pair<std::shared_ptr<const RecordedResponse>, std::shared_ptr<const RecordedResponse>> loadLibraryPair (const LibrarySpace& space,
                                                                                                                const juce::String& spot)
    {
        auto& cache = RecordingCache::shared();
        juce::String error;
        auto main = cache.find (RecordingCache::keyOf (space.id));

        if (main == nullptr)
        {
            main = library::load (space, error);
            cache.add (RecordingCache::keyOf (space.id), main);
        }

        std::shared_ptr<const RecordedResponse> spatial;

        // An extra spot that can't be read (damaged, say, and so deleted) plays the bundled one.
        if (const auto* extra = spot.isEmpty() || main == nullptr ? nullptr : spots::find (space.id, spot))
        {
            spatial = cache.find (spatialKey (space.id, spot));

            if (spatial == nullptr)
            {
                spatial = spots::load (*extra, error);

                if (spatial != nullptr)
                    cache.add (spatialKey (space.id, spot), spatial);
            }
        }

        if (spatial == nullptr && space.spatialData != nullptr && main != nullptr)
        {
            spatial = cache.find (spatialKey (space.id, {}));

            if (spatial == nullptr)
            {
                spatial = library::loadSpatial (space, error);
                cache.add (spatialKey (space.id, {}), spatial);
            }
        }

        return { std::move (main), std::move (spatial) };
    }
}

void DrenchedProcessor::loadLibrarySpace (const juce::String& id, bool now, const juce::String& chosen)
{
    const auto* space = library::find (id);

    if (space == nullptr)
        return;

    const auto spot = spotToPlay (id, chosen);

    {
        const std::lock_guard lock (recordedLock);

        // Chosen again while another space loads: that load is no longer wanted, and the
        // room this one plays is current again.
        if (libraryLoadedId == id && libraryLoadedSpot == spot && libraryResponse != nullptr)
        {
            libraryWanted = id;
            libraryWantedSpot = spot;
            return;
        }

        if (! now && libraryWanted == id && libraryWantedSpot == spot)
            return;

        libraryWanted = id;
        libraryWantedSpot = spot;
    }

    // A space played recently is still prepared.
    if (auto kept = RecordingCache::shared().find (RecordingCache::keyOf (id)))
    {
        auto keptSpatial = RecordingCache::shared().find (spatialKey (id, spot));

        if ((space->spatialData == nullptr && spot.isEmpty()) || keptSpatial != nullptr)
        {
            const std::lock_guard lock (recordedLock);
            libraryResponse = std::move (kept);
            librarySpatial = std::move (keptSpatial);
            libraryLoadedId = id;
            libraryLoadedSpot = spot;
            return;
        }
    }

    if (now)
    {
        auto loaded = loadLibraryPair (*space, spot);
        const std::lock_guard lock (recordedLock);
        libraryResponse = std::move (loaded.first);
        librarySpatial = std::move (loaded.second);
        libraryLoadedId = id;
        libraryLoadedSpot = spot;
        return;
    }

    std::weak_ptr<int> alive = lifetime;

    loader.addJob ([this, space, id, spot, alive]
    {
        // Clicking quickly through the browser queues a load per space; only the last
        // one chosen is worth reading.
        {
            const std::lock_guard lock (recordedLock);

            // Or it was read at once meanwhile, for a bounce.
            if (libraryWanted != id || libraryWantedSpot != spot
                || (libraryLoadedId == id && libraryLoadedSpot == spot && libraryResponse != nullptr))
                return;
        }

        auto loaded = loadLibraryPair (*space, spot);

        juce::MessageManager::callAsync ([this, id, spot, alive, loaded = std::move (loaded)]() mutable
        {
            if (alive.expired())
                return;

            {
                const std::lock_guard lock (recordedLock);

                // Another space was chosen meanwhile, or this one was read at once while
                // this read was going (prepareToPlay, as a new plugin is): it plays already,
                // so a second copy would only build the same room again.
                if (libraryWanted != id || libraryWantedSpot != spot
                    || (libraryLoadedId == id && libraryLoadedSpot == spot && libraryResponse != nullptr))
                    return;

                libraryResponse = std::move (loaded.first);
                librarySpatial = std::move (loaded.second);
                libraryLoadedId = id;
                libraryLoadedSpot = spot;
            }

            if (const auto rate = preparedRate.load(); rate > 0.0)
                if (auto request = currentRequest (rate))
                    builder->request (*request, false); // a choice, not a drag
        });
    });
}

juce::String DrenchedProcessor::chosenSpot (const juce::ValueTree& ui, const juce::String& room)
{
    for (const auto& entry : juce::StringArray::fromTokens (ui.getProperty (UiIDs::spots, "").toString(), ";", ""))
        if (entry.upToFirstOccurrenceOf ("/", false, false) == room)
            if (const auto id = entry.fromFirstOccurrenceOf ("/", false, false); spots::find (room, id) != nullptr)
                return id;

    return {};
}

void DrenchedProcessor::chooseSpot (const juce::String& room, const juce::String& spot)
{
    if (library::find (room) == nullptr || (spot.isNotEmpty() && spots::find (room, spot) == nullptr))
        return;

    // One entry a room, so each remembers its own spot; the bundled one needs none.
    auto ui = getUiState();
    juce::StringArray kept;

    for (const auto& entry : juce::StringArray::fromTokens (ui.getProperty (UiIDs::spots, "").toString(), ";", ""))
        if (entry.upToFirstOccurrenceOf ("/", false, false) != room)
            kept.add (entry);

    if (spot.isNotEmpty())
        kept.add (room + "/" + spot);

    ui.setProperty (UiIDs::spots, kept.joinIntoString (";"), nullptr);
    spotsChanged.fetch_add (1);
    cacheUiState();

    // Not yet downloaded: fetch it, and it plays when it arrives.
    if (const auto* extra = spot.isEmpty() ? nullptr : spots::find (room, spot); extra != nullptr && ! spots::downloaded (*extra))
        downloadSpot (room, spot);
}

void DrenchedProcessor::downloadSpot (const juce::String& room, const juce::String& spot)
{
    const auto* extra = spots::find (room, spot);

    if (extra == nullptr || spots::downloaded (*extra))
        return;

    const auto key = room + "/" + spot;

    if (spotDownloads[key].going)
        return;

    spotDownloads[key] = { 0, extra->bytes, true, {} };
    spotsChanged.fetch_add (1);
    std::weak_ptr<int> alive = lifetime;

    downloader.addJob ([this, extra, key, alive]
    {
        // Progress posted at most every 64 KB read, and only while the plug-in is open.
        const auto error = spots::download (*extra, [this, key, alive] (juce::int64 done, juce::int64 total)
        {
            if (spotsClosing.load())
                return false;

            juce::MessageManager::callAsync ([this, key, alive, done, total]
            {
                if (alive.expired())
                    return;

                auto& state = spotDownloads[key];
                state.done = done;
                state.total = total;
                spotsChanged.fetch_add (1);
            });
            return true;
        });

        juce::MessageManager::callAsync ([this, key, alive, error]
        {
            if (alive.expired())
                return;

            auto& state = spotDownloads[key];
            state.going = false;
            state.error = error;
            spotsChanged.fetch_add (1);

            // The chosen spot has arrived: the room moves to it.
            if (error.isEmpty())
                cacheUiState();
        });
    });
}

void DrenchedProcessor::checkForNewerSpots()
{
    if (! spots::dueForCheck())
        return;

    // Whatever it adds shows through spotsVersion(); a failed check tries again next time.
    downloader.addJob ([]
    {
        int added = 0;
        spots::check (added);
    });
}

void DrenchedProcessor::checkForNewerSpaces()
{
    if (! newerSpaces::dueForCheck())
        return;

    std::weak_ptr<int> alive = lifetime;

    downloader.addJob ([this, alive]
    {
        int added = 0;
        newerSpaces::check (added);

        // A session may have been waiting for the space it names to be listed.
        if (added > 0)
            juce::MessageManager::callAsync ([this, alive]
            {
                if (! alive.expired() && ! knownSpaceId (chosenSpaceId()) && newerSpaces::find (chosenSpaceId()).has_value())
                    downloadSpace (chosenSpaceId());
            });
    });
}

void DrenchedProcessor::downloadSpace (const juce::String& id)
{
    if (! newerSpaces::find (id).has_value() || library::find (id) != nullptr || spaceDownloads[id].going)
        return;

    spaceDownloads[id] = { 0, newerSpaces::find (id)->totalBytes(), true, {} };
    spaceDownloadsChanged.fetch_add (1);
    std::weak_ptr<int> alive = lifetime;

    downloader.addJob ([this, id, alive]
    {
        const auto error = newerSpaces::download (id, [this, id, alive] (juce::int64 done, juce::int64 total)
        {
            if (spotsClosing.load())
                return false;

            juce::MessageManager::callAsync ([this, id, alive, done, total]
            {
                if (alive.expired())
                    return;

                auto& download = spaceDownloads[id];
                download.done = done;
                download.total = total;
                spaceDownloadsChanged.fetch_add (1);
            });
            return true;
        });

        juce::MessageManager::callAsync ([this, id, alive, error]
        {
            if (alive.expired())
                return;

            auto& download = spaceDownloads[id];
            download.going = false;
            download.error = error;
            spaceDownloadsChanged.fetch_add (1);

            // The chosen space has arrived (a session's, say): it plays now.
            if (error.isEmpty() && chosenSpaceId() == id)
                cacheUiState();
        });
    });
}

juce::var DrenchedProcessor::newerSpacesInfo()
{
    checkForNewerSpaces();
    auto info = std::make_unique<juce::DynamicObject>();
    info->setProperty ("canDownload", newerSpaces::base().isNotEmpty());
    juce::Array<juce::var> list;

    for (const auto& space : newerSpaces::listed())
    {
        if (library::find (space.id) != nullptr)
            continue;

        auto entry = juce::JSON::parse (juce::JSON::toString (space.info));

        if (auto* fields = entry.getDynamicObject())
        {
            fields->setProperty ("bytes", space.totalBytes());

            if (const auto found = spaceDownloads.find (space.id); found != spaceDownloads.end())
            {
                fields->setProperty ("going", found->second.going);
                fields->setProperty ("done", found->second.done);

                if (found->second.error.isNotEmpty())
                    fields->setProperty ("error", found->second.error);
            }
        }

        list.add (entry);
    }

    info->setProperty ("spaces", list);

    // A newer Drenched than this one, for What's new to name.
    if (const auto newest = newerSpaces::releaseAfter (buildNumber()))
    {
        auto latest = std::make_unique<juce::DynamicObject>();
        latest->setProperty ("version", newest->version);
        latest->setProperty ("build", newest->build);
        info->setProperty ("latest", juce::var (latest.release()));
    }

    return juce::var (info.release());
}

juce::var DrenchedProcessor::spotsInfo (const juce::String& room)
{
    checkForNewerSpots();
    auto info = std::make_unique<juce::DynamicObject>();
    const auto chosen = chosenSpot (getUiState(), room);
    juce::String playing;

    {
        const std::lock_guard lock (recordedLock);

        if (libraryLoadedId == room)
            playing = libraryLoadedSpot;
    }

    info->setProperty ("room", room);
    info->setProperty ("bundled", spots::bundledName (room));
    info->setProperty ("chosen", chosen);
    info->setProperty ("playing", playing);
    info->setProperty ("canDownload", spots::base().isNotEmpty());

    juce::Array<juce::var> list;

    for (const auto* spot : spots::of (room))
    {
        auto entry = std::make_unique<juce::DynamicObject>();
        entry->setProperty ("id", spot->id);
        entry->setProperty ("name", spot->name);
        entry->setProperty ("bytes", spot->bytes);
        entry->setProperty ("have", spots::downloaded (*spot));

        if (const auto found = spotDownloads.find (room + "/" + spot->id); found != spotDownloads.end())
        {
            entry->setProperty ("going", found->second.going);
            entry->setProperty ("done", found->second.done);

            if (found->second.error.isNotEmpty())
                entry->setProperty ("error", found->second.error);
        }

        list.add (juce::var (entry.release()));
    }

    info->setProperty ("spots", list);
    return juce::var (info.release());
}

void DrenchedProcessor::loadImpulseResponseAsync (const juce::File& file, bool keepSettings)
{
    crashReports::step ("loading an impulse response (" + file.getFileExtension() + ", "
                        + juce::String (splitFiles::bytesOf (file) / 1024) + " KB)");
    std::weak_ptr<int> alive = lifetime;
    ++filesBeingRead;

    loader.addJob ([this, file, alive, keepSettings]
    {
        juce::String error;
        auto loaded = readImpulseResponse (file, error);
        juce::String remark;

        if (loaded != nullptr)
            if (const auto others = splitFiles::othersOf (file); ! others.isEmpty())
                remark = splitFiles::inSentence (others) + (others.size() == 1 ? " belongs" : " belong")
                         + " with it. Load them together to hear the whole recording.";

        juce::MessageManager::callAsync ([this, file, alive, loaded = std::move (loaded), error, remark, keepSettings]() mutable
        {
            if (alive.expired())
                return;

            --filesBeingRead;

            // A test sound that waited to be heard through it has nothing to play.
            if (loaded == nullptr && soundCheck.state() == SoundCheck::State::waiting)
                soundCheck.stop();

            applyLoadedImpulseResponse (file, std::move (loaded), error, ! keepSettings, remark);
        });
    });
}

void DrenchedProcessor::loadChosenFilesAsync (const std::vector<juce::File>& files, bool keepSettings)
{
    if (files.empty())
        return;

    juce::String problem;
    auto path = splitFiles::pathFor (files, problem);

    if (path == juce::File())
        return applyLoadedImpulseResponse ({}, nullptr, problem, false);

    if (keepSettings && files.size() == 1)
    {
        const auto missing = missingFileOf (currentSettings());

        if (splitFiles::namesOf (missing).contains (path.getFileName()))
            if (const auto set = path.getSiblingFile (missing); movedFiles::isFile (set))
                path = set;
    }

    loadImpulseResponseAsync (path, keepSettings);
}

void DrenchedProcessor::importImpulseResponseAsync (const juce::String& fileName, juce::MemoryBlock data,
                                                    std::optional<juce::String> inPlaceOf, const juce::File& folder,
                                                    std::function<void (const juce::String&, bool)> done)
{
    std::vector<FileBytes> files;
    files.push_back ({ fileName, std::move (data) });
    importImpulseResponseAsync (std::move (files), std::move (inPlaceOf), folder, std::move (done));
}

void DrenchedProcessor::importImpulseResponseAsync (std::vector<FileBytes> files, std::optional<juce::String> inPlaceOf, const juce::File& folder,
                                                    std::function<void (const juce::String&, bool)> done)
{
    std::weak_ptr<int> alive = lifetime;

    // Shared, as a job is copied and what it holds may be large.
    loader.addJob ([this, files = std::make_shared<const std::vector<FileBytes>> (std::move (files)), folder, alive,
                    inPlaceOf = std::move (inPlaceOf), done = std::move (done)]() mutable
    {
        juce::String error;
        juce::File file;
        std::shared_ptr<const RecordedResponse> loaded;

        try
        {
            file = keepImportedFiles (folder, *files, error);
            loaded = file != juce::File() ? readImpulseResponse (file, error) : nullptr;
        }
        catch (const std::exception&) // std::bad_alloc, comparing with a large file kept before
        {
            error = files->front().name + " is too large to load.";
        }

        juce::MessageManager::callAsync ([this, file, alive, loaded = std::move (loaded), error,
                                          inPlaceOf = std::move (inPlaceOf), done = std::move (done)]() mutable
        {
            if (alive.expired())
                return;

            // Another preset, scene or space may have been chosen while it was read, and has
            // no use for the file that the one before it was missing.
            const auto wanted = ! inPlaceOf.has_value()
                                || (chosenSpaceId() == "user" && getUiState().getProperty (UiIDs::irPath, "").toString() == *inPlaceOf);
            const auto plays = wanted && loaded != nullptr;

            if (wanted)
                applyLoadedImpulseResponse (file, std::move (loaded), error, ! inPlaceOf.has_value());

            if (done != nullptr)
                done (error, plays);
        });
    });
}

namespace
{
    /** What a dropped file is kept as: its name, less anything that isn't a plain file's (a
        leading ~ is somebody's home folder). */
    juce::String importedName (const juce::String& fileName)
    {
        const auto name = juce::File::createLegalFileName (fileName.fromLastOccurrenceOf ("/", false, false)
                                                                   .fromLastOccurrenceOf ("\\", false, false)).trim();

        return name.isEmpty() || name.startsWithChar ('.') || name.startsWithChar ('~') ? "Dropped" + name : name;
    }

    bool holds (const juce::File& file, const juce::MemoryBlock& data)
    {
        juce::MemoryBlock existing;

        return file.existsAsFile() && file.getSize() == static_cast<juce::int64> (data.getSize())
            && file.loadFileAsData (existing) && existing == data;
    }

    /** Whether a folder to keep `name` in is there or could be made, or why not. */
    bool canKeepIn (const juce::File& folder, const juce::String& name, juce::String& error)
    {
        const auto made = folder.createDirectory();

        if (made.failed())
            error = "Drenched can't keep a copy of " + name + " in " + folder.getFullPathName() + ": " + made.getErrorMessage();

        return made.wasOk();
    }

    juce::String notKept (const juce::File& folder, const juce::String& name)
    {
        return "Drenched can't keep a copy of " + name + " in " + folder.getFullPathName() + ". Is the disk full?";
    }
}

juce::File DrenchedProcessor::keepImportedFile (const juce::File& folder, const juce::String& fileName,
                                                const juce::MemoryBlock& data, juce::String& error)
{
    const auto name = importedName (fileName);

    if (data.isEmpty())
    {
        error = name + " is empty.";
        return {};
    }

    if (! canKeepIn (folder, name, error))
        return {};

    const auto plain = folder.getChildFile (name);
    auto file = plain;

    for (int n = 2; file.exists(); ++n)
    {
        if (holds (file, data))
            return file;

        file = folder.getChildFile (plain.getFileNameWithoutExtension() + " " + juce::String (n) + plain.getFileExtension());
    }

    if (! wholeFile::write (file, data))
    {
        error = notKept (folder, name);
        return {};
    }

    return file;
}

juce::File DrenchedProcessor::importedPath (const juce::File& folder, const juce::StringArray& names, juce::String& problem)
{
    std::vector<juce::File> files;

    for (const auto& name : names)
        files.push_back (folder.getChildFile (importedName (name)));

    return splitFiles::pathFor (files, problem);
}

juce::File DrenchedProcessor::keepImportedFiles (const juce::File& folder, const std::vector<FileBytes>& files, juce::String& error)
{
    if (files.size() == 1)
        return keepImportedFile (folder, files.front().name, files.front().data, error);

    juce::StringArray names;

    for (const auto& file : files)
    {
        names.add (importedName (file.name));

        if (file.data.isEmpty())
        {
            error = names[names.size() - 1] + " is empty.";
            return {};
        }
    }

    const auto set = importedPath (folder, names, error);

    if (set == juce::File() || ! canKeepIn (folder, splitFiles::inWords (set.getFileName()), error))
        return {};

    // What is in each of the set's files, in its order.
    std::vector<const juce::MemoryBlock*> data;

    for (const auto& name : splitFiles::namesOf (set.getFileName()))
        data.push_back (&files[static_cast<size_t> (names.indexOf (name))].data);

    // "L.wav" and "R.wav" are given a name, as one that was all ending is.
    const auto stem = splitFiles::stemOf (set.getFileName());
    const auto name = stem.isNotEmpty() ? stem : juce::String ("Dropped");
    auto fileName = stem.isNotEmpty() ? set.getFileName() : splitFiles::renamed (set.getFileName(), name);

    for (int n = 2; fileName.isNotEmpty(); ++n)
    {
        const auto path = folder.getChildFile (fileName);
        const auto parts = splitFiles::filesOf (path);
        std::vector<size_t> toWrite;
        auto free = ! path.exists();

        for (size_t p = 0; p < parts.size() && free; ++p)
        {
            if (! parts[p].exists())
                toWrite.push_back (p);
            else
                free = holds (parts[p], *data[p]);
        }

        if (! free)
        {
            fileName = splitFiles::renamed (set.getFileName(), name + " " + juce::String (n));
            continue;
        }

        for (size_t w = 0; w < toWrite.size(); ++w)
        {
            if (wholeFile::write (parts[toWrite[w]], *data[toWrite[w]]))
                continue;

            // Not half of a set, which would be taken for an impulse response of its own.
            for (size_t written = 0; written < w; ++written)
                parts[toWrite[written]].deleteFile();

            error = notKept (folder, splitFiles::inWords (fileName));
            return {};
        }

        return path;
    }

    error = notKept (folder, splitFiles::inWords (set.getFileName()));
    return {};
}

void DrenchedProcessor::loadSceneImpulseResponseAsync (const juce::File& file)
{
    std::weak_ptr<int> alive = lifetime;

    loader.addJob ([this, file, alive]
    {
        juce::String error;
        auto loaded = readImpulseResponse (file, error);

        juce::MessageManager::callAsync ([this, file, alive, loaded = std::move (loaded), error]() mutable
        {
            if (! alive.expired())
                sceneImpulseResponseRead (file, std::move (loaded), error);
        });
    });
}

void DrenchedProcessor::sceneImpulseResponseRead (const juce::File& file, std::shared_ptr<const RecordedResponse> loaded,
                                                  const juce::String& error)
{
    // The recall that asked for the file was the change, if it was the person's.
    const juce::ScopedValueSetter<bool> quiet (quietChanges, true);

    {
        const std::lock_guard lock (recordedLock);

        if (recordedWanted == file.getFullPathName())
            recordedWanted = {};
    }

    // Another scene, or the person, may have chosen something else meanwhile: another file,
    // or a space that isn't a file at all.
    if (getUiState().getProperty (UiIDs::irPath, "").toString() != file.getFullPathName() || chosenSpaceId() != "user")
        return;

    // A file that can't be read is missing, as it is when a session names one, rather than
    // leaving the last file playing under the scene's name.
    if (loaded == nullptr)
    {
        const std::lock_guard lock (recordedLock);
        recorded.reset();
        recordedPath = file.getFullPathName();
        recordedMissing = true;
    }

    applyLoadedImpulseResponse (file, std::move (loaded), error, false);

    // The scene changed rooms on the cut, so there is nothing to wait to settle.
    if (const auto rate = preparedRate.load(); rate > 0.0)
        if (auto request = currentRequest (rate))
            builder->request (*request, false);
}

//==============================================================================
juce::var DrenchedProcessor::matchRecording (const juce::File& file)
{
    constexpr double longestSeconds = 600.0; // enough to find the pauses in; more only takes longer
    constexpr double shortestSeconds = 5.0;
    constexpr int block = 65536;

    auto result = std::make_unique<juce::DynamicObject>();
    const auto failed = [&result] (const juce::String& why)
    {
        result->setProperty ("error", why);
        return juce::var (result.release());
    };

    if (! file.existsAsFile())
        return failed ("Drenched can't find " + file.getFileName() + ".");

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels < 1)
        return failed (file.getFileName() + " isn't an audio file Drenched can read. Use WAV, AIFF or FLAC.");

    const auto channels = static_cast<int> (std::min (reader->numChannels, 64u));
    const auto length = std::min (reader->lengthInSamples, static_cast<juce::int64> (longestSeconds * reader->sampleRate));

    if (static_cast<double> (length) < shortestSeconds * reader->sampleRate)
        return failed (file.getFileName() + " is too short. Choose a recording at least five seconds long.");

    RoomListener listener (reader->sampleRate);
    juce::AudioBuffer<float> buffer (channels, block);
    std::vector<float> mono (static_cast<size_t> (block));

    for (juce::int64 pos = 0; pos < length; pos += block)
    {
        const auto n = static_cast<int> (std::min<juce::int64> (block, length - pos));

        if (! reader->read (&buffer, 0, n, pos, true, true))
            return failed (file.getFileName() + " couldn't be read to the end.");

        std::fill (mono.begin(), mono.end(), 0.0f);

        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < n; ++i)
                mono[static_cast<size_t> (i)] += buffer.getSample (ch, i) / static_cast<float> (channels);

        listener.listen (mono.data(), static_cast<size_t> (n));
    }

    RoomEstimate heard;

    try
    {
        heard = listener.estimate();
    }
    catch (const RoomMatchProblem& problem)
    {
        return failed (problem.what());
    }

    // The closest space: a recorded one, or a modelled one.
    juce::String closestId, closestName;
    auto closest = std::numeric_limits<float>::max();

    const auto consider = [&] (const juce::String& id, const juce::String& name, const std::array<float, 8>& decay)
    {
        if (const auto distance = decayDistance (heard.decaySeconds, decay); distance < closest)
        {
            closest = distance;
            closestId = id;
            closestName = name;
        }
    };

    std::vector<const LibrarySpace*> recordings;

    for (const auto& space : library::spaces())
        recordings.push_back (&space);

    for (const auto* space : library::downloaded())
        recordings.push_back (space);

    for (const auto* space : recordings)
    {
        if (const auto* bands = space->info["bands"].getArray(); bands != nullptr && bands->size() == 8)
        {
            std::array<float, 8> decay {};

            for (size_t b = 0; b < 8; ++b)
                decay[b] = static_cast<float> (static_cast<double> ((*bands)[static_cast<int> (b)]));

            consider (space->id, space->info["name"].toString(), decay);
        }
    }

    for (const auto& space : bundledSpaces)
        consider (space.id, space.name, space.decaySeconds);

    juce::Array<juce::var> bands, counts;

    for (size_t b = 0; b < 8; ++b)
    {
        bands.add (static_cast<double> (heard.decaySeconds[b]));
        counts.add (heard.decaysHeard[b]);
    }

    result->setProperty ("bands", bands);
    result->setProperty ("heard", counts);
    result->setProperty ("spaceId", closestId);
    result->setProperty ("spaceName", closestName);
    result->setProperty ("file", file.getFileName());
    result->setProperty ("seconds", listener.secondsHeard());
    return juce::var (result.release());
}

void DrenchedProcessor::matchRoomAsync (const juce::File& file, std::function<void (const juce::var&)> done)
{
    std::weak_ptr<int> alive = lifetime;

    loader.addJob ([file, alive, done = std::move (done)]() mutable
    {
        juce::var result;

        // Listening allocates. Out of memory (a 32-bit host above all), the pool would
        // swallow the exception and the page wait for an answer that never comes, so it
        // says so instead, as the other loader jobs do.
        try
        {
            result = matchRecording (file);
        }
        catch (const std::exception&)
        {
            auto object = std::make_unique<juce::DynamicObject>();
            object->setProperty ("error", "There isn't enough memory to listen to " + file.getFileName() + ".");
            result = juce::var (object.release());
        }

        juce::MessageManager::callAsync ([alive, done = std::move (done), result = std::move (result)]
        {
            if (! alive.expired())
                done (result);
        });
    });
}

//==============================================================================
// Describe a room

namespace
{
    juce::String numbers (const float* values, std::size_t count)
    {
        juce::StringArray out;

        for (std::size_t i = 0; i < count; ++i)
            out.add (juce::String (static_cast<double> (values[i]), 3));

        return out.joinIntoString (" ");
    }

    juce::Array<juce::var> numbersOf (const juce::String& text)
    {
        juce::Array<juce::var> out;

        for (const auto& item : juce::StringArray::fromTokens (text, " ", ""))
            if (const auto value = item.getDoubleValue(); std::isfinite (value))
                out.add (value);

        return out;
    }
}

int DrenchedProcessor::describedBase (const juce::String& kind) noexcept
{
    // The modelled space whose early pattern and tail the described room borrows: the
    // open air borrows the hall's sparse early reflections, the underground the car park's,
    // the inside of a vehicle the small room's.
    for (size_t i = 0; i < bundledSpaces.size(); ++i)
        if (kind == juce::String (bundledSpaces[i].id).fromLastOccurrenceOf ("-", false, false))
            return static_cast<int> (i);

    if (kind == "outdoor")
        return describedBase ("hall");

    if (kind == "underground")
        return describedBase ("garage");

    return describedBase ("room");
}

std::array<float, 3> DrenchedProcessor::describedSize (const juce::ValueTree& ui, const juce::String& chosenId)
{
    std::array<float, 3> metres {};

    if (chosenId != "described")
        return metres;

    const auto sides = juce::StringArray::fromTokens (ui.getProperty (UiIDs::roomSize, "").toString(), " ", "");

    if (sides.size() != 3)
        return metres;

    for (int i = 0; i < 3; ++i)
    {
        const auto side = sides[i].getFloatValue();

        if (! std::isfinite (side) || side <= 0.0f)
            return {};

        metres[static_cast<size_t> (i)] = side;
    }

    return metres;
}

juce::var DrenchedProcessor::describeRoom (const juce::String& words, const juce::String& name, bool apply, const juce::String& from)
{
    const auto text = words.trim().substring (0, 400);
    const auto room = drenched::describeRoom (text.toStdString());
    const auto shown = name.trim().isNotEmpty() ? name.trim().substring (0, 64) : juce::String (room.name);
    const auto source = from == "photo" ? juce::String ("photo") : juce::String ("words");

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("name", shown);
    object->setProperty ("kind", juce::String (room.kind));
    object->setProperty ("place", juce::String (room.place));
    object->setProperty ("W", static_cast<double> (room.width));
    object->setProperty ("D", static_cast<double> (room.depth));
    object->setProperty ("H", static_cast<double> (room.height));
    object->setProperty ("mat", juce::String (room.materials));

    juce::Array<juce::var> bands;

    for (const auto t : room.decaySeconds)
        bands.add (static_cast<double> (t));

    object->setProperty ("bands", bands);
    object->setProperty ("pre", static_cast<double> (room.predelayMs));
    object->setProperty ("dist", static_cast<double> (room.distancePercent));
    object->setProperty ("el", static_cast<double> (room.earlyLatePercent));
    object->setProperty ("words", text);

    juce::Array<juce::var> understood;

    for (const auto& word : room.understood)
        understood.add (juce::String (word));

    object->setProperty ("understood", understood);
    object->setProperty ("known", room.knownRoom);
    object->setProperty ("from", source);
    object->setProperty ("applied", apply);

    if (apply)
    {
        auto ui = getUiState();
        const std::array<float, 3> size { room.width, room.depth, room.height };
        ui.setProperty (UiIDs::roomWords, text, nullptr);
        ui.setProperty (UiIDs::roomName, shown, nullptr);
        ui.setProperty (UiIDs::roomFrom, source, nullptr);
        ui.setProperty (UiIDs::roomKind, juce::String (room.kind), nullptr);
        ui.setProperty (UiIDs::roomSize, numbers (size.data(), size.size()), nullptr);
        ui.setProperty (UiIDs::roomDecay, numbers (room.decaySeconds.data(), room.decaySeconds.size()), nullptr);
        ui.setProperty (UiIDs::roomPredelay, static_cast<double> (room.predelayMs), nullptr);
        ui.setProperty (UiIDs::roomPlace, juce::String (room.place), nullptr);
        ui.setProperty (UiIDs::roomMaterials, juce::String (room.materials), nullptr);
        ui.setProperty (UiIDs::spaceId, "described", nullptr);
        cacheUiState();
    }

    return juce::var (object.release());
}

juce::var DrenchedProcessor::describedRoomInfo()
{
    auto ui = getUiState();

    if (! ui.hasProperty (UiIDs::roomSize))
        return {};

    const auto size = numbersOf (ui.getProperty (UiIDs::roomSize, "").toString());
    const auto bands = numbersOf (ui.getProperty (UiIDs::roomDecay, "").toString());

    if (size.size() != 3 || bands.size() != 8)
        return {};

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("name", ui.getProperty (UiIDs::roomName, "").toString());
    object->setProperty ("kind", ui.getProperty (UiIDs::roomKind, "").toString());
    object->setProperty ("place", ui.getProperty (UiIDs::roomPlace, "").toString());
    object->setProperty ("W", size[0]);
    object->setProperty ("D", size[1]);
    object->setProperty ("H", size[2]);
    object->setProperty ("mat", ui.getProperty (UiIDs::roomMaterials, "").toString());
    object->setProperty ("bands", bands);
    object->setProperty ("pre", static_cast<double> (ui.getProperty (UiIDs::roomPredelay, 0.0)));
    object->setProperty ("words", ui.getProperty (UiIDs::roomWords, "").toString());
    object->setProperty ("from", ui.getProperty (UiIDs::roomFrom, "words").toString());
    return juce::var (object.release());
}

void DrenchedProcessor::lookAtPhotoAsync (const juce::String& name, std::function<std::vector<std::uint8_t>()> read,
                                          std::function<void (const juce::var&)> done)
{
    std::weak_ptr<int> alive = lifetime;

    analyser.addJob ([this, name, alive, read = std::move (read), done = std::move (done)]() mutable
    {
        juce::String words, error;
        juce::Array<juce::var> seen;

        try
        {
            const auto rgb = read();

            if (rgb.size() != static_cast<std::size_t> (SceneNet::side * SceneNet::side * 3))
                throw std::runtime_error ("the picture is not the size the model takes");

            const auto file = content::find ("places365.drsn");

            if (file.data == nullptr)
                throw std::runtime_error ("the part of Drenched that looks at pictures is missing from this computer");

            // Read for each look: the model is only wanted now and then, and large.
            const SceneNet model (reinterpret_cast<const std::uint8_t*> (file.data), static_cast<std::size_t> (file.size));
            const auto reading = model.look (rgb.data());
            words = sceneWords (reading);

            for (const auto& category : reading.categories)
            {
                auto* object = new juce::DynamicObject();
                object->setProperty ("name", juce::String (category.name).replaceCharacter ('_', ' '));
                object->setProperty ("probability", static_cast<double> (category.probability));
                object->setProperty ("indoors", category.indoors);
                seen.add (juce::var (object));
            }
        }
        catch (const std::exception& e)
        {
            error = e.what();
        }

        juce::MessageManager::callAsync ([this, alive, name, words, error, seen, done = std::move (done)]
        {
            if (alive.expired())
                return;

            if (error.isNotEmpty())
            {
                auto object = std::make_unique<juce::DynamicObject>();
                object->setProperty ("name", name);
                object->setProperty ("error", error);
                done (juce::var (object.release()));
                return;
            }

            auto result = describeRoom (words, name, true, "photo");
            result.getDynamicObject()->setProperty ("seen", seen);
            done (result);
        });
    });
}

void DrenchedProcessor::describePhotoAsync (const juce::File& file, std::function<void (const juce::var&)> done)
{
    lookAtPhotoAsync (file.getFileNameWithoutExtension(), [file]
    {
        // A sensible size first, then every pixel counted into the model's 224 x 224.
        const auto photo = Photo::read (file, 2048);
        return scaleForSceneNet (photo.rgb.data(), photo.width, photo.height, 3, photo.width * 3);
    }, std::move (done));
}

void DrenchedProcessor::describePhotoAsync (const juce::String& name, std::vector<std::uint8_t> rgb, std::function<void (const juce::var&)> done)
{
    lookAtPhotoAsync (name, [rgb = std::move (rgb)] { return rgb; }, std::move (done));
}

std::shared_ptr<const RecordedResponse> DrenchedProcessor::playingRecording() const
{
    const auto built = builder->lastBuilt();
    return built ? built->recorded : nullptr;
}

bool DrenchedProcessor::roomIsCurrent() const
{
    const auto rate = preparedRate.load();

    if (rate <= 0.0)
        return false;

    const auto wanted = currentRequest (rate);
    return wanted.has_value() && wanted == builder->lastBuilt();
}

bool DrenchedProcessor::hasBackgroundWork() const
{
    // Each job posts what it hands back before it finishes, so once the pools are empty
    // it is already in the message queue.
    return loader.getNumJobs() > 0 || analyser.getNumJobs() > 0 || downloader.getNumJobs() > 0 || ! builder->waitUntilIdle (std::chrono::milliseconds (0));
}

void DrenchedProcessor::analyseResponseAsync (std::function<void (const juce::var&)> done)
{
    std::weak_ptr<int> alive = lifetime;
    auto responses = builder->lastResponses();

    analyser.addJob ([responses = std::move (responses), alive, done = std::move (done)]() mutable
    {
        juce::var result;

        try
        {
            if (responses != nullptr)
                result = analysisToVar (analyseResponse (*responses));
        }
        catch (const std::exception&) {} // std::bad_alloc: the displays stay as they were

        juce::MessageManager::callAsync ([alive, done = std::move (done), result = std::move (result)]
        {
            if (! alive.expired())
                done (result);
        });
    });
}

std::vector<PlayedRoom> DrenchedProcessor::playingRooms() const
{
    const auto rate = preparedRate.load();
    std::vector<PlayedRoom> rooms;

    if (rate <= 0.0)
        return rooms;

    // Whether that room plays as it should by now, or too quietly to matter.
    const auto add = [&rooms] (const std::optional<ImpulseResponseRequest>& wanted, const KernelBuilder& from, float gain,
                              float early, float late)
    {
        if (gain < 0.001f)
            return true;

        if (! wanted.has_value() || wanted != from.lastBuilt())
            return false;

        rooms.push_back (from.lastPlayed());
        rooms.back().gain = gain;
        rooms.back().early = early;
        rooms.back().late = late;
        return true;
    };

    // The chosen space and its lanes share the wet sound with the Morph space as in render().
    const auto share = equalPowerMix (morphIndex.load() >= 0 ? params.morph.load() / 100.0f : 0.0f);
    const auto tailOnly = morphsTailOnly();
    const auto chosen = tailOnly ? 1.0f : share.dry, chosenLate = tailOnly ? share.dry : 1.0f;
    auto ready = add (currentRequest (rate), *builder, chosen, 1.0f, chosenLate)
                 && add (morphRequest (rate), *morphBuilder, share.wet, tailOnly ? 0.0f : 1.0f, 1.0f);

    for (int slot = 0; slot < micGroupSlots; ++slot)
    {
        const auto s = static_cast<size_t> (slot);

        if (const auto wanted = laneRequest (slot, rate); wanted.has_value())
            ready = ready && add (wanted, *laneBuilders[s], chosen * rig::laneGain (params.micGroupLevel[s].load(), params.micGroupMute[s].load() >= 0.5f,
                                                                                    params.closeFar.load(), laneSide[s].load()),
                                  1.0f, chosenLate);
    }

    return ready ? rooms : std::vector<PlayedRoom>();
}

void DrenchedProcessor::findRingingAsync (std::function<void (const juce::var&)> done)
{
    // An octave beyond the wet low cut or high cut there is little left to ring.
    const auto lowest = 0.5 * static_cast<double> (params.wetLowCut.load()), highest = 2.0 * static_cast<double> (params.wetHighCut.load());

    analyser.addJob ([this, rooms = playingRooms(), movement = params.movement.load() / 100.0f, movementRate = params.movementRate.load(),
                      lowest, highest, alive = std::weak_ptr<int> (lifetime), done = std::move (done)]() mutable
    {
        juce::var result;

        try
        {
            if (const auto answers = playedTogether (rooms, movement, movementRate); ! answers.empty())
            {
                juce::Array<juce::var> list;

                for (const auto& ringing : findRinging (answers, 16))
                    if (ringing.hertz >= lowest && ringing.hertz <= highest && list.size() < 4)
                    {
                        auto entry = std::make_unique<juce::DynamicObject>();
                        entry->setProperty ("f", ringing.hertz);
                        entry->setProperty ("g", ringing.cutDb);
                        entry->setProperty ("q", ringing.q);
                        list.add (juce::var (entry.release()));
                    }

                result = list;
            }
        }
        catch (const std::exception&) {} // std::bad_alloc: the window says it couldn't

        juce::MessageManager::callAsync ([this, rooms = std::move (rooms), alive, done = std::move (done), result = std::move (result)]
        {
            if (alive.expired())
                return;

            // A cut belongs to the room it was found in, so not if that has gone.
            const auto now = playingRooms();
            const auto same = std::equal (rooms.begin(), rooms.end(), now.begin(), now.end(), [] (const PlayedRoom& a, const PlayedRoom& b)
            {
                return a.convolved == b.convolved && std::abs (a.gain - b.gain) < 0.1f && std::abs (a.early - b.early) < 0.1f
                       && std::abs (a.late - b.late) < 0.1f;
            });
            done (same ? result : juce::var());
        });
    });
}

juce::var DrenchedProcessor::analysisToVar (const ResponseAnalysis& analysis)
{
    const auto tenths = [] (double v) { return std::round (v * 10.0) / 10.0; };
    const auto list = [&tenths] (const auto& values)
    {
        juce::Array<juce::var> out;

        for (const auto v : values)
            out.add (tenths (static_cast<double> (v)));

        return juce::var (out);
    };

    juce::Array<juce::var> waterfall;

    for (const auto& slice : analysis.waterfall)
        waterfall.add (list (slice));

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("seconds", std::round (analysis.seconds * 1000.0) / 1000.0);
    object->setProperty ("bands", list (analysisBands));
    object->setProperty ("waterfall", waterfall);
    object->setProperty ("sliceSeconds", analysis.sliceSeconds);
    object->setProperty ("decay", list (analysis.decayDb));
    object->setProperty ("decayStep", analysis.decayStepSeconds);

    // Hundred-thousandths of the loudest sample, as whole numbers.
    const auto waveform = [] (const ResponseWaveform& drawn)
    {
        const auto samples = [] (const std::vector<float>& values)
        {
            juce::Array<juce::var> out;

            for (const auto v : values)
                out.add (juce::roundToInt (v * 100000.0f));

            return juce::var (out);
        };

        juce::Array<juce::var> low, high;

        for (const auto& channel : drawn.channels)
        {
            low.add (samples (channel.low));
            high.add (samples (channel.high));
        }

        auto view = std::make_unique<juce::DynamicObject>();
        view->setProperty ("seconds", drawn.seconds);
        view->setProperty ("low", low);
        view->setProperty ("high", high);
        return juce::var (view.release());
    };

    object->setProperty ("wave", waveform (analysis.waveform));
    object->setProperty ("early", waveform (analysis.earlyWaveform));

    juce::Array<juce::var> rt60;

    for (const auto v : analysis.rt60)
        rt60.add (std::round (static_cast<double> (v) * 1000.0) / 1000.0);

    object->setProperty ("rt60", rt60);
    return juce::var (object.release());
}

SpectrumTap::Levels DrenchedProcessor::wetSpectrum()
{
    const auto rate = preparedRate.load();
    return reverb.wetSpectrum().read (rate > 0.0 ? rate : 48000.0);
}

void DrenchedProcessor::applyLoadedImpulseResponse (const juce::File& file, std::shared_ptr<const RecordedResponse> loaded,
                                                    const juce::String& error, bool measuredDecay, const juce::String& remark)
{
    irRemark = remark;
    auto ui = getUiState();
    ui.setProperty (UiIDs::irEvent, static_cast<int> (ui.getProperty (UiIDs::irEvent, 0)) + 1, nullptr);

    if (loaded == nullptr)
    {
        ui.setProperty (UiIDs::irError, error, nullptr);
        return;
    }

    const auto measured = loaded->room.decaySeconds;

    {
        const std::lock_guard lock (recordedLock);
        recorded = std::move (loaded);
        recordedPath = file.getFullPathName();
        recordedMissing = false;
        recordedWanted = {}; // a file chosen meanwhile replaces a scene's still being read
    }

    ui.removeProperty (UiIDs::irError, nullptr);
    ui.removeProperty (UiIDs::irBytes, nullptr);
    ui.setProperty (UiIDs::irPath, file.getFullPathName(), nullptr);
    ui.setProperty (UiIDs::irName, splitFiles::nameOf (file), nullptr);

    // The graph opens on the room's own decay, so editing it reshapes from there; a
    // scene brings its own.
    for (size_t band = 0; band < (measuredDecay ? measured.size() : 0); ++band)
    {
        for (const auto* id : { ParamIDs::decay[band], ParamIDs::decayRight[band] })
        {
            if (auto* parameter = state.getParameter (id))
            {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (measured[band]));
                parameter->endChangeGesture();
            }
        }
    }

    ui.setProperty (UiIDs::spaceId, "user", nullptr);
    cacheUiState();
}

//==============================================================================
namespace
{
    juce::String savedAs (const juce::String& names, const juce::File& file)
    {
        return "Saved as " + names + " in " + file.getParentDirectory().getFullPathName() + ".";
    }
}

void DrenchedProcessor::startCapture (const juce::var& options)
{
    if (captureStage == CaptureStage::playing || captureStage == CaptureStage::working)
        return;

    const auto rate = preparedRate.load();
    const auto inputs = getMainBusNumInputChannels();
    const auto outputs = getMainBusNumOutputChannels();

    if (rate <= 0.0 || inputs < 1 || outputs < 1)
    {
        setCapture (CaptureStage::failed, app() != nullptr
                                              ? "Drenched has no audio device to play and record with. Choose one in Audio settings, then try again."
                                              : "This track has no audio input. Put Drenched on a track that records the room's microphone.");
        return;
    }

    if (options.getProperty ("method", "sweep").toString() == "clap")
    {
        const auto seconds = juce::jlimit (3.0, 30.0, static_cast<double> (options.getProperty ("listenSeconds", 10.0)));

        try
        {
            capture.prepareListening (seconds, rate, std::min (inputs, 2));
        }
        catch (const std::exception&)
        {
            setCapture (CaptureStage::failed, "There isn't enough memory to listen this long. Try a shorter time.");
            return;
        }

        captureInterrupted.store (false);
        soundCheck.stop();
        setCapture (CaptureStage::playing, "Listening. Clap once, sharply, where the sound would come from, then stay quiet while it dies away.");
        capture.start();
        return;
    }

    SweepSettings settings;
    settings.sampleRate = rate;
    settings.sweepSeconds = juce::jlimit (2.0, 30.0, static_cast<double> (options.getProperty ("sweepSeconds", 10.0)));
    settings.tailSeconds = juce::jlimit (1.0, 30.0, static_cast<double> (options.getProperty ("tailSeconds", 6.0)));
    settings.levelDb = juce::jlimit (-40.0f, -3.0f, static_cast<float> (options.getProperty ("levelDb", -12.0)));

    const auto speakers = juce::jlimit (1, std::min (outputs, 2), static_cast<int> (options.getProperty ("speakers", 1)));

    try
    {
        capture.prepare (std::make_shared<const SineSweep> (settings), speakers, std::min (inputs, 2));
    }
    catch (const std::exception&)
    {
        setCapture (CaptureStage::failed, "There isn't enough memory for a capture this long. Try a shorter sweep.");
        return;
    }

    captureInterrupted.store (false);
    soundCheck.stop();
    setCapture (CaptureStage::playing, speakers == 2 ? "Playing the sweep from the left speaker, then the right." : "Playing the sweep from the left speaker.");
    capture.start();
}

void DrenchedProcessor::playTestSound (const juce::String& sound, bool again)
{
    if (captureStage != CaptureStage::playing)
        soundCheck.play (sound, again, juce::Time::getMillisecondCounterHiRes());
}

SoundCheck::Reverb DrenchedProcessor::reverbNow() const
{
    using Room = SoundCheck::Reverb::Room;

    const auto wanted = currentRequest (preparedRate.load());
    const auto plays = wanted.has_value() && wanted == builder->lastBuilt() && waitForBuilder (0);
    return { ! wanted.has_value() || filesBeingRead > 0 ? Room::loading : plays ? Room::ready : Room::building, getTailLengthSeconds() };
}

void DrenchedProcessor::setCapture (CaptureStage stage, const juce::String& message)
{
    captureStage = stage;
    captureMessage = message;
    captureRemark = {};
    captureLoaded = captureFromRecording = false;
}

void DrenchedProcessor::cancelCapture()
{
    if (captureStage == CaptureStage::playing)
        capture.cancel();
    else if (captureFromRecording)
        recordingStopped.store (true);
}

juce::var DrenchedProcessor::captureStatus() const
{
    static constexpr const char* stages[] { "idle", "playing", "working", "failed" };

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("stage", stages[static_cast<int> (captureStage)]);
    object->setProperty ("progress", static_cast<double> (captureStage == CaptureStage::playing ? capture.progress()
                                                          : captureFromRecording ? recordingProgress.load() : 0.0f));
    object->setProperty ("peakDb", static_cast<double> (juce::Decibels::gainToDecibels (capture.inputPeak(), -100.0f)));
    object->setProperty ("message", captureMessage);
    object->setProperty ("recording", captureFromRecording);
    object->setProperty ("loaded", captureLoaded);
    object->setProperty ("remark", captureRemark);
    return juce::var (object.release());
}

void DrenchedProcessor::pollCapture()
{
    if (captureStage != CaptureStage::playing)
        return;

    const auto recorderState = capture.state();

    if (recorderState == CaptureRecorder::State::cancelled)
    {
        setCapture (CaptureStage::idle, "Capture stopped.");
        return;
    }

    if (recorderState != CaptureRecorder::State::finished)
    {
        if (recorderState == CaptureRecorder::State::idle && captureInterrupted.exchange (false))
            setCapture (CaptureStage::failed, "The audio settings changed during the capture. Please capture again.");

        return;
    }

    setCapture (CaptureStage::working, "Working out the impulse response.");

    std::weak_ptr<int> alive = lifetime;
    const auto peak = capture.inputPeak();

    loader.addJob ([this, alive, peak]
    {
        juce::String error;
        juce::File file;

        const auto clap = capture.sweep() == nullptr;

        // A clap capture picks its own clean clap, so a clipped one is only a problem if
        // every clap clipped; extractClap says so.
        if (peak < 1.0e-4f)
            error = "The microphone heard almost nothing. Check this track's input, then turn the speaker or mic gain up.";
        else if (peak >= 0.999f && ! clap)
            error = "The microphone clipped. Turn the speaker or the mic gain down and capture again.";

        if (error.isEmpty())
        {
            try
            {
                if (clap)
                {
                    file = writeCapture (extractClap (capture.recordings(), capture.sampleRate()), capture.sampleRate(), settings::capturesFolder());
                }
                else
                {
                    const auto& sweep = *capture.sweep();
                    file = writeCapture (deconvolveCapture (sweep, capture.recordings(), capture.speakers()), sweep.settings().sampleRate,
                                         settings::capturesFolder());
                }

                if (file == juce::File())
                    error = "The capture couldn't be saved in " + settings::capturesFolder().getFullPathName() + ". Is the disk full?";
            }
            catch (const ClapProblem& problem)
            {
                error = problem.what();
            }
            catch (const std::exception&)
            {
                error = "There isn't enough memory to work out this capture. Try a shorter sweep.";
            }
        }

        juce::MessageManager::callAsync ([this, alive, file, error]
        {
            if (alive.expired())
                return;

            if (error.isNotEmpty())
            {
                setCapture (CaptureStage::failed, error);
                return;
            }

            setCapture (CaptureStage::idle, savedAs (file.getFileName(), file));
            captureLoaded = true;
            loadImpulseResponseAsync (file);
        });
    });
}

void DrenchedProcessor::saveSweepAsync (const juce::var& options, const juce::File& folder, std::function<void()> done)
{
    SweepFile sweep;
    sweep.speakers = static_cast<int> (options.getProperty ("speakers", sweep.speakers));
    sweep.sweepSeconds = static_cast<double> (options.getProperty ("sweepSeconds", sweep.sweepSeconds));
    sweep.tailSeconds = static_cast<double> (options.getProperty ("tailSeconds", sweep.tailSeconds));
    std::weak_ptr<int> alive = lifetime;

    // What the last one came to goes, so that the same words after this one are news.
    if (captureStage != CaptureStage::playing && captureStage != CaptureStage::working)
        setCapture (CaptureStage::idle, {});

    loader.addJob ([this, alive, sweep, folder, done = std::move (done)]() mutable
    {
        juce::String error;
        juce::File file;

        try
        {
            file = recordedCapture::saveSweep (sweep, folder, error);
        }
        catch (const std::exception&)
        {
            error = "There isn't enough memory to save the sweep.";
        }

        juce::MessageManager::callAsync ([this, alive, file, error, done = std::move (done)]
        {
            if (alive.expired())
                return;

            // Unless a capture has started meanwhile, which has more to say.
            if (captureStage != CaptureStage::playing && captureStage != CaptureStage::working)
                setCapture (error.isEmpty() ? CaptureStage::idle : CaptureStage::failed,
                            error.isEmpty() ? savedAs (file.getFileName(), file) : error);

            if (error.isEmpty())
                done();
        });
    });
}

void DrenchedProcessor::useRecordingAsync (recordedCapture::Recording recording, bool clap)
{
    if (captureStage == CaptureStage::playing || captureStage == CaptureStage::working)
        return;

    setCapture (CaptureStage::working, "Looking for the " + juce::String (clap ? "clap" : "sweep") + " in " + recording.inWords() + ".");
    captureFromRecording = true;
    recordingProgress.store (0.0f);
    recordingStopped.store (false);
    std::weak_ptr<int> alive = lifetime;

    if (recordingReader == nullptr)
        recordingReader = std::make_unique<juce::ThreadPool> (juce::ThreadPoolOptions{}.withThreadName ("Drenched recordings").withNumberOfThreads (1));

    recordingReader->addJob ([this, alive, recording = std::move (recording), clap, folder = settings::capturesFolder()]
    {
        recordedCapture::Result result;

        try
        {
            result = recordedCapture::workOut (recording, clap, folder, [this] (double progress)
            {
                recordingProgress.store (static_cast<float> (progress));
                return ! recordingStopped.load();
            });
        }
        catch (const std::exception&)
        {
            result.error = "There isn't enough memory to work out the room from " + recording.inWords() + ".";
        }

        juce::MessageManager::callAsync ([this, alive, result]
        {
            if (alive.expired())
                return;

            if (result.error.isNotEmpty())
            {
                setCapture (CaptureStage::failed, result.error);
                return;
            }

            if (result.file == juce::File())
            {
                setCapture (CaptureStage::idle, "Stopped.");
                return;
            }

            setCapture (CaptureStage::idle, savedAs (splitFiles::inWords (result.file.getFileName()), result.file));
            captureLoaded = true;
            captureRemark = result.remark;
            loadImpulseResponseAsync (result.file);
        });
    });
}

juce::MemoryBlock DrenchedProcessor::waveFile (const std::vector<std::vector<float>>& channels, double sampleRate,
                                              const juce::String& credit, std::optional<AmbisonicFormat> bFormat)
{
    if (channels.empty() || channels.front().empty())
        return {};

    juce::MemoryBlock data;

    {
        std::unordered_map<juce::String, juce::String> details;

        if (credit.isNotEmpty())
            details = { { juce::WavAudioFormat::riffInfoCopyright, credit },
                        { juce::WavAudioFormat::riffInfoComment2, credit } };

        if (bFormat.has_value()) // read back by channelLayouts::bFormatOf
        {
            const auto fuMa = *bFormat == AmbisonicFormat::fuMa;
            details[juce::WavAudioFormat::aswgAmbisonicFormat] = "B-format";
            details[juce::WavAudioFormat::aswgAmbisonicChnOrder] = fuMa ? "FuMa" : "ACN";
            details[juce::WavAudioFormat::aswgAmbisonicNorm] = fuMa ? "MaxN" : *bFormat == AmbisonicFormat::ambiXN3D ? "N3D" : "SN3D";
        }

        juce::WavAudioFormat wav;
        const auto options = juce::AudioFormatWriterOptions{}
                                 .withSampleRate (sampleRate)
                                 .withNumChannels (static_cast<int> (channels.size()))
                                 .withBitsPerSample (32)
                                 .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)
                                 .withMetadataValues (details);

        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (data, false);
        auto writer = wav.createWriterFor (stream, options);

        if (writer == nullptr)
            return {};

        std::vector<const float*> pointers;

        for (const auto& c : channels)
            pointers.push_back (c.data());

        if (! writer->writeFromFloatArrays (pointers.data(), static_cast<int> (pointers.size()), static_cast<int> (channels.front().size())))
            return {};
    }

    return data;
}

juce::String DrenchedProcessor::captureName (const juce::String& name)
{
    return juce::File::createLegalFileName (name).substring (0, 100) + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
}

juce::File DrenchedProcessor::writeCapture (const std::vector<std::vector<float>>& channels, double sampleRate,
                                           const juce::File& folder, const juce::String& name, const juce::String& credit,
                                           std::optional<AmbisonicFormat> bFormat)
{
    // Made in memory and written in one go, so a full disk can't leave half a capture
    // behind looking like a whole one: the WAV header is only finished as the writer closes,
    // and a file stream's write errors don't reach the writer.
    const auto data = waveFile (channels, sampleRate, credit, bFormat);

    if (data.isEmpty() || folder.createDirectory().failed())
        return {};

    const auto file = folder.getNonexistentChildFile (captureName (name), ".wav", false);
    return wholeFile::write (file, data) ? file : juce::File();
}

void DrenchedProcessor::restoreImpulseResponse (juce::ValueTree ui)
{
    const auto path = ui.getProperty (UiIDs::irPath, "").toString();

    {
        const std::lock_guard lock (recordedLock);
        recordedWanted = {}; // the session's file, not a scene's

        if (path.isEmpty())
        {
            recorded.reset();
            recordedPath = {};
            recordedMissing = false;
            return;
        }

        if (path == recordedPath && recorded != nullptr && ! ui.hasProperty (UiIDs::irBytes))
            return;
    }

    // Sessions load this way before playback starts, so read it now: the first
    // bounce must already use it. A file that moved, or a session from another
    // computer, is looked for where it most likely is now.
    const auto file = findImpulseResponse (ui);
    juce::String error;
    auto loaded = file != juce::File() ? readImpulseResponse (file, error) : nullptr;
    const auto found = loaded != nullptr ? file.getFullPathName() : path;

    if (loaded != nullptr)
        ui.removeProperty (UiIDs::irBytes, nullptr);

    {
        const std::lock_guard lock (recordedLock);
        recorded = std::move (loaded);
        recordedPath = found;
        recordedMissing = recorded == nullptr;
    }

    // The session saves where it was found.
    if (found != path)
        ui.setProperty (UiIDs::irPath, found, nullptr);
}

juce::String DrenchedProcessor::versionNumber()
{
   #ifdef JucePlugin_VersionString
    return JucePlugin_VersionString;
   #else
    return "unknown";
   #endif
}

int DrenchedProcessor::buildNumber()
{
   #ifdef DRENCHED_BUILD_NUMBER
    return juce::String (DRENCHED_BUILD_NUMBER).getIntValue();
   #else
    return 0;
   #endif
}

juce::String DrenchedProcessor::aboutThisBuild() const
{
    const auto version = versionNumber();

   #ifdef DRENCHED_BUILD_NUMBER
    const juce::String number (DRENCHED_BUILD_NUMBER), commit (DRENCHED_COMMIT);
   #else
    const juce::String number, commit ("unknown");
   #endif
    const auto build = (number.isEmpty() ? juce::String ("local build") : "build " + number)
                       + " (" + commit + ")";

    juce::StringArray lines;
    lines.add ("Drenched " + version + (LicenceManager::isBeta() ? " beta" : "") + ", " + build + ", "
               + juce::String (static_cast<int> (sizeof (void*) * 8)) + "-bit");
    lines.add ("Format: " + juce::String (getWrapperTypeDescription (wrapperType)));
    lines.add ("Host: " + juce::String (juce::PluginHostType().getHostDescription()));
    lines.add ("System: " + juce::SystemStats::getOperatingSystemName() + ", "
               + juce::SystemStats::getCpuModel().trim() + ", "
               + juce::String (juce::SystemStats::getMemorySizeInMegabytes() / 1024.0, 1) + " GB");
    return lines.joinIntoString ("\n");
}

juce::String DrenchedProcessor::bugReportDetails()
{
    const auto layout = getBusesLayout();
    const auto ui = getUiState();
    const auto irName = ui.getProperty (UiIDs::irName, "").toString();
    const auto space = chosenSpaceId();

    juce::StringArray lines;
    lines.add (aboutThisBuild());
    lines.add ("Audio: " + juce::String (getSampleRate(), 0) + " Hz, buffer " + juce::String (getBlockSize())
               + ", latency " + juce::String (getLatencySamples()) + " samples"
               + (params.lowCpu.load() > 0.5f ? " (Low CPU)" : ""));
    lines.add ("Channels: " + layout.getMainInputChannelSet().getDescription() + " in, "
               + layout.getMainOutputChannelSet().getDescription() + " out");
    lines.add ("Space: " + (space == "user" ? "your IR " + irName
                            : space == "described" ? "described room \"" + ui.getProperty (UiIDs::roomName, "").toString() + "\" ("
                                                         + ui.getProperty (UiIDs::roomWords, "").toString() + "; "
                                                         + ui.getProperty (UiIDs::roomSize, "").toString() + " m)"
                            : space));

    if (const auto morphId = chosenMorphId(); morphId.isNotEmpty())
        lines.add ("Morph: " + juce::String (params.morph.load(), 1) + " % to " + morphId + (morphsTailOnly() ? ", the tail only" : ""));

    lines.add ("Look: " + ui.getProperty (UiIDs::skin, settings::loadDefaultSkin()).toString()
               + ", view " + ui.getProperty (UiIDs::mode, "studio").toString());

    if (const auto files = content::missing(); files > 0)
        lines.add ("Recordings and pictures missing from this computer: " + juce::String (files));

    if (const auto restarts = reverb.recoveries(); restarts > 0)
        lines.add ("Reverb restarted after a fault: " + juce::String (restarts) + (restarts == 1 ? " time" : " times"));

    return lines.joinIntoString ("\n");
}

juce::File DrenchedProcessor::playingOwnFile()
{
    if (chosenSpaceId() != "user")
        return {};

    const std::lock_guard lock (recordedLock);
    return recorded != nullptr && ! recordedMissing && juce::File::isAbsolutePath (recordedPath) ? juce::File (recordedPath) : juce::File();
}

juce::var DrenchedProcessor::impulseResponseInfo()
{
    auto ui = getUiState();
    const auto name = ui.getProperty (UiIDs::irName, "").toString();

    std::shared_ptr<const RecordedResponse> current;
    bool missing = false;

    {
        const std::lock_guard lock (recordedLock);
        current = recorded;
        missing = recordedMissing;
    }

    if (current == nullptr && ! missing)
        return {};

    auto object = std::make_unique<juce::DynamicObject>();
    object->setProperty ("name", current != nullptr ? juce::String (current->name) : name);
    object->setProperty ("missing", missing);

    juce::Array<juce::var> decay;

    for (size_t band = 0; band < params.decay.size(); ++band)
        decay.add (static_cast<double> (current != nullptr ? current->room.decaySeconds[band] : params.decay[band].load()));

    object->setProperty ("bands", decay);

    if (current != nullptr)
    {
        object->setProperty ("ch", current->channels);

        if (current->ambisonic)
            object->setProperty ("bformat", true);
        else if (current->isSurround())
            object->setProperty ("layout", channelLayouts::nameOf (current->layout));

        if (current->isTrueSurround())
            object->setProperty ("trueSurround", true); // a source on each side, in B-format too
        object->setProperty ("rate", current->responses.sampleRate);
        object->setProperty ("W", static_cast<double> (current->room.width));
        object->setProperty ("D", static_cast<double> (current->room.depth));
        object->setProperty ("H", static_cast<double> (current->room.height));
    }

    return juce::var (object.release());
}

//==============================================================================
juce::ValueTree DrenchedProcessor::scenes()
{
    return state.state.getOrCreateChildWithName (SceneIDs::tree, nullptr);
}

juce::ValueTree DrenchedProcessor::findScene (int number)
{
    return number > 0 ? scenes().getChildWithProperty (SceneIDs::number, number) : juce::ValueTree();
}

juce::String DrenchedProcessor::spaceName (const juce::String& id, const juce::String& irName, const juce::String& roomName) const
{
    if (id == "user")
        return irName.isNotEmpty() ? irName : juce::String ("Your impulse response");

    if (id == "described")
        return roomName.isNotEmpty() ? roomName : juce::String ("Described room");

    if (const auto* space = library::find (id))
        return space->info["name"].toString();

    for (const auto& space : bundledSpaces)
        if (id == space.id)
            return space.name;

    for (const auto& algorithm : algorithmSpaces)
        if (id == algorithm.id)
            return algorithm.name + juce::String (" (algorithm)");

    return id;
}

juce::String DrenchedProcessor::spaceNameOf (const juce::ValueTree& settings) const
{
    return spaceName (settings.getProperty (SceneIDs::spaceId).toString(),
                      settings.getProperty (SceneIDs::irName).toString(),
                      settings.getProperty (UiIDs::roomName).toString());
}

juce::String DrenchedProcessor::missingFileOf (const juce::ValueTree& settings)
{
    if (settings.getProperty (SceneIDs::spaceId).toString() != "user" || findImpulseResponse (settings) != juce::File())
        return {};

    const auto name = settings.getProperty (SceneIDs::irPath).toString().replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    return name.isNotEmpty() ? splitFiles::clipped (name) : juce::String ("a file with no name");
}

juce::var DrenchedProcessor::sceneList()
{
    juce::Array<juce::var> list;

    for (int number = 1; number <= SceneIDs::maxScenes; ++number)
    {
        if (const auto scene = findScene (number); scene.isValid())
        {
            auto object = std::make_unique<juce::DynamicObject>();
            object->setProperty ("number", number);
            object->setProperty ("name", scene.getProperty (SceneIDs::name).toString());
            object->setProperty ("space", spaceNameOf (scene));
            list.add (juce::var (object.release()));
        }
    }

    return list;
}

int DrenchedProcessor::storeScene (int number, const juce::String& name)
{
    if (number == 0)
        for (int free = 1; free <= SceneIDs::maxScenes && number == 0; ++free)
            if (! findScene (free).isValid())
                number = free;

    if (number < 1 || number > SceneIDs::maxScenes)
        return 0;

    auto scene = findScene (number);
    const auto oldName = scene.isValid() ? scene.getProperty (SceneIDs::name).toString() : juce::String();
    auto stored = currentSettings();
    stored.setProperty (SceneIDs::number, number, nullptr);
    stored.setProperty (SceneIDs::name, name.trim().isNotEmpty() ? name.trim().substring (0, 64)
                                        : oldName.isNotEmpty() ? oldName : "Scene " + juce::String (number), nullptr);

    if (scene.isValid())
        scene.copyPropertiesAndChildrenFrom (stored, nullptr);
    else
        scenes().appendChild (stored, nullptr);

    return number;
}

juce::ValueTree DrenchedProcessor::currentSettings()
{
    juce::ValueTree stored (SceneIDs::scene);

    for (const auto& id : ParamIDs::all())
        if (SceneIDs::isStored (id))
            if (auto* raw = state.getRawParameterValue (id); raw != nullptr && std::isfinite (raw->load()))
                stored.setProperty (id, static_cast<double> (raw->load()), nullptr);

    auto ui = getUiState();
    const auto spaceId = chosenSpaceId();
    stored.setProperty (SceneIDs::spaceId, spaceId, nullptr);
    stored.setProperty (SceneIDs::speakers, ui.getProperty (UiIDs::speakers, "").toString(), nullptr);

    if (spaceId == "user")
    {
        stored.setProperty (SceneIDs::irPath, ui.getProperty (UiIDs::irPath, "").toString(), nullptr);
        stored.setProperty (SceneIDs::irName, ui.getProperty (UiIDs::irName, "").toString(), nullptr);

        if (ui.hasProperty (UiIDs::irBytes))
            stored.setProperty (SceneIDs::irBytes, ui.getProperty (UiIDs::irBytes), nullptr);
    }
    else if (spaceId == "described")
    {
        // The room as described, so a scene or preset plays it however the room is described later.
        for (const auto* property : UiIDs::roomProperties)
            if (ui.hasProperty (*property))
                stored.setProperty (*property, ui.getProperty (*property), nullptr);
    }

    // The mics, as they are now: a copy of the rig, or none, which recalls as no mics.
    stored.setProperty (SceneIDs::keepsRig, true, nullptr);
    stored.setProperty (SceneIDs::spots, ui.getProperty (UiIDs::spots, "").toString(), nullptr);
    stored.setProperty (SceneIDs::morphSpace, ui.getProperty (UiIDs::morphSpace, "").toString(), nullptr);

    if (const auto rigNow = ui.getChildWithName (rig::tree); rigNow.isValid())
        stored.appendChild (rigNow.createCopy(), nullptr);

    return stored;
}

void DrenchedProcessor::renameScene (int number, const juce::String& name)
{
    if (auto scene = findScene (number); scene.isValid() && name.trim().isNotEmpty())
        scene.setProperty (SceneIDs::name, name.trim().substring (0, 64), nullptr);
}

void DrenchedProcessor::deleteScene (int number)
{
    // Other scenes keep their numbers, so automation that recalls them still does.
    if (auto scene = findScene (number); scene.isValid())
        scenes().removeChild (scene, nullptr);
}

void DrenchedProcessor::recallScene (int number, bool loadNow)
{
    const auto scene = findScene (number);

    if (! scene.isValid())
        return;

    followedScene = number;

    if (auto* parameter = state.getParameter (ParamIDs::scene); parameter != nullptr && juce::roundToInt (params.scene.load()) != number)
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (static_cast<float> (number)));
        parameter->endChangeGesture();
    }

    applySettings (scene, loadNow);
}

void DrenchedProcessor::playChange (const SettingsHistory::Change& change)
{
    std::vector<juce::AudioProcessorParameter*> moving;

    for (const auto& key : change.keys)
        if (auto* parameter = state.getParameter (key); parameter != nullptr && SceneIDs::isStored (key))
            moving.push_back (parameter);

    for (auto* parameter : moving)
        parameter->beginChangeGesture();

    if (moving.size() == static_cast<size_t> (change.keys.size()))
    {
        // Parameters alone, as if the person had moved them.
        for (const auto& key : change.keys)
            if (auto* parameter = state.getParameter (key); parameter != nullptr && change.settings.hasProperty (key))
                parameter->setValueNotifyingHost (parameter->convertTo0to1 (static_cast<float> (static_cast<double> (change.settings.getProperty (key)))));
    }
    else
    {
        applySettings (SettingsHistory::with (currentSettings(), change), false, &change.keys);
    }

    for (auto* parameter : moving)
        parameter->endChangeGesture();
}

juce::StringArray DrenchedProcessor::playPreset (const juce::ValueTree& settings, bool holdLocked)
{
    auto cleaned = settings.createCopy();

    for (const auto& id : ParamIDs::all())
    {
        const auto* parameter = state.getParameter (id);

        if (parameter == nullptr || ! cleaned.hasProperty (id))
            continue;

        const auto value = static_cast<double> (cleaned.getProperty (id));
        const auto& range = parameter->getNormalisableRange();

        if (std::isfinite (value))
            cleaned.setProperty (id, juce::jlimit (static_cast<double> (range.start), static_cast<double> (range.end), value), nullptr);
        else
            cleaned.removeProperty (id, nullptr);
    }

    juce::StringArray held;

    if (holdLocked)
    {
        const auto locks = juce::StringArray::fromTokens (getUiState().getProperty (UiIDs::locks, "").toString(), ",", "");
        const auto now = [this] (const juce::String& id) { return static_cast<double> (state.getRawParameterValue (id)->load()); };
        const auto hold = [&] (const char* key, const char* name, std::initializer_list<const char*> ids)
        {
            if (! locks.contains (key))
                return;

            for (const auto* id : ids)
                cleaned.setProperty (id, now (id), nullptr);

            held.add (name);
        };

        hold ("mix", "Mix", { ParamIDs::mix });
        hold ("pre", "Pre-delay", { ParamIDs::predelay, ParamIDs::predelaySync, ParamIDs::predelayNote });
        hold ("size", "Size", { ParamIDs::size });
        hold ("bright", "Brightness", { ParamIDs::brightness });
        hold ("el", "Early/Late", { ParamIDs::earlyLate });
        hold ("dist", "Distance", { ParamIDs::distance });

        // Decay is a curve, and the new space has its own: that is scaled to the length held,
        // as the interface does when the space changes.
        if (locks.contains ("decay"))
        {
            const auto wanted = [&] (const char* id)
            {
                return cleaned.hasProperty (id) ? static_cast<double> (cleaned.getProperty (id))
                                                : static_cast<double> (state.getParameterRange (id).convertFrom0to1 (state.getParameter (id)->getDefaultValue()));
            };
            const auto scale = (now (ParamIDs::decay[3]) + now (ParamIDs::decay[4])) / (wanted (ParamIDs::decay[3]) + wanted (ParamIDs::decay[4]));

            for (size_t band = 0; band < ParamIDs::decay.size(); ++band)
                for (const auto* id : { ParamIDs::decay[band], ParamIDs::decayRight[band] })
                    cleaned.setProperty (id, juce::jlimit (0.1, 20.0, wanted (id) * scale), nullptr);

            held.add ("Decay");
        }
    }

    applySettings (cleaned, false);
    return held;
}

void DrenchedProcessor::startWith (const juce::ValueTree& settings)
{
    if (! settings.isValid())
        return;

    const juce::ScopedValueSetter<bool> quiet (quietChanges, true);
    playPreset (settings, false);
    settingsHistory.clear();
    keepSessionForSaving();
}

void DrenchedProcessor::applySettings (const juce::ValueTree& scene, bool loadNow, const juce::StringArray* only)
{
    {
        const std::lock_guard lock (recordedLock);
        recordedWanted = {}; // until these settings' file needs reading
    }

    for (const auto& id : ParamIDs::all())
    {
        auto* parameter = state.getParameter (id);

        if (! SceneIDs::isStored (id) || parameter == nullptr || (only != nullptr && ! only->contains (id)))
            continue;

        // A parameter newer than the scene goes to its default, which is how the scene
        // sounded when it was stored.
        const auto value = static_cast<float> (static_cast<double> (scene.getProperty (id, juce::var())));

        if (! scene.hasProperty (id))
            parameter->setValueNotifyingHost (parameter->getDefaultValue());
        else if (std::isfinite (value))
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    auto ui = getUiState();
    const auto spaceId = scene.getProperty (SceneIDs::spaceId, "").toString();
    ui.setProperty (UiIDs::speakers, scene.getProperty (SceneIDs::speakers, "").toString(), nullptr);

    if (spaceId == "user")
    {
        // The scene names the file where it was when stored; it may have moved since.
        const auto path = scene.getProperty (SceneIDs::irPath, "").toString();
        const auto found = findImpulseResponse (scene);
        const auto now = found != juce::File() ? found.getFullPathName() : path;

        // Known to be missing without trying to read it: a path from another system names
        // nothing here, and a file of another size than the one wanted only has its name.
        // Neither that file nor the last one is to play under these settings' name.
        const auto missing = found == juce::File() && now.isNotEmpty()
                             && (scene.hasProperty (SceneIDs::irBytes) || ! juce::File::isAbsolutePath (now));
        bool loaded = false;

        {
            const std::lock_guard lock (recordedLock);
            loaded = ! missing && now == recordedPath && recorded != nullptr;
        }

        if (missing)
        {
            ui.setProperty (UiIDs::irPath, now, nullptr);
            ui.setProperty (UiIDs::irName, scene.getProperty (SceneIDs::irName, "").toString(), nullptr);
            bool known = false;

            {
                const std::lock_guard lock (recordedLock);
                known = recordedMissing && recordedPath == now;
                recorded.reset();
                recordedPath = now;
                recordedMissing = true;
            }

            // In the words of a file that couldn't be read, once: not at each Undo after it.
            if (! known)
            {
                ui.setProperty (UiIDs::irError, "Drenched can't find " + splitFiles::inWords (missingFileOf (scene)) + ".", nullptr);
                ui.setProperty (UiIDs::irEvent, static_cast<int> (ui.getProperty (UiIDs::irEvent, 0)) + 1, nullptr);
            }
        }

        // Kept with the path for as long as the file is missing, so Undo, a scene or the
        // session opened again doesn't take another file for it.
        if (missing && scene.hasProperty (SceneIDs::irBytes))
            ui.setProperty (UiIDs::irBytes, scene.getProperty (SceneIDs::irBytes), nullptr);
        else
            ui.removeProperty (UiIDs::irBytes, nullptr);

        if (! missing && ! loaded && juce::File::isAbsolutePath (now))
        {
            const juce::File file (now);
            ui.setProperty (UiIDs::irPath, now, nullptr);
            ui.setProperty (UiIDs::irName, scene.getProperty (SceneIDs::irName, "").toString(), nullptr);

            // A file played recently is still prepared, so the scene changes at once.
            if (loadNow || (movedFiles::mayOpen (now, settings::loadTrustedShares())
                            && RecordingCache::shared().find (RecordingCache::keyOf (file)) != nullptr))
            {
                juce::String error;
                auto response = readImpulseResponse (file, error);

                // As when it is read in the background (sceneImpulseResponseRead): a file that
                // can't be read is missing, so a bounce plays what playback did, rather than
                // the last file under the scene's name.
                if (response == nullptr)
                {
                    const std::lock_guard lock (recordedLock);
                    recorded.reset();
                    recordedPath = now;
                    recordedMissing = true;
                }

                applyLoadedImpulseResponse (file, std::move (response), error, false);
            }
            else
            {
                {
                    const std::lock_guard lock (recordedLock);
                    recordedWanted = now;
                }

                loadSceneImpulseResponseAsync (file);
            }
        }
    }

    if (spaceId == "described" && scene.hasProperty (UiIDs::roomSize))
        for (const auto* property : UiIDs::roomProperties)
            ui.setProperty (*property, scene.getProperty (*property), nullptr);

    if (spaceId.isNotEmpty())
        ui.setProperty (UiIDs::spaceId, spaceId, nullptr);

    // The mics the scene kept, and the spot they stood at. A scene stored before scenes
    // kept the rig leaves the mics as they are, as it always did.
    if (scene.getProperty (SceneIDs::keepsRig, false))
    {
        const auto oldRig = ui.getChildWithName (rig::tree);
        const auto rev = oldRig.isValid() ? static_cast<juce::int64> (oldRig.getProperty ("rev", 0)) : juce::int64 { 0 };

        if (oldRig.isValid())
            ui.removeChild (oldRig, nullptr);

        if (const auto kept = scene.getChildWithName (rig::tree); kept.isValid())
        {
            auto copy = kept.createCopy();
            copy.setProperty ("rev", rev + 1, nullptr); // newer than the page's, so it takes it
            ui.appendChild (copy, nullptr);
        }

        ui.setProperty (UiIDs::spots, scene.getProperty (SceneIDs::spots, "").toString(), nullptr);
        cacheRig();
    }

    // The space Morph moves to. A scene stored before morphing leaves it as it is (its
    // Morph, a parameter newer than the scene, is back at 0 % anyway).
    if (scene.hasProperty (SceneIDs::morphSpace))
        ui.setProperty (UiIDs::morphSpace, scene.getProperty (SceneIDs::morphSpace, "").toString(), nullptr);

    if (loadNow)
    {
        loadLibrarySpace (chosenSpaceId(), true, chosenSpot (getUiState(), chosenSpaceId()));
        loadMorphSpace (chosenMorphId(), true);
    }

    cacheUiState();

    // Bouncing, the block about to play builds the room itself. Otherwise it is built at
    // once: a scene changes rooms on the cut, so there is no value to wait to settle.
    if (const auto rate = preparedRate.load(); rate > 0.0 && ! loadNow)
    {
        updateLatency();

        if (auto request = currentRequest (rate))
            builder->request (*request, false);

        requestLanes (rate, false, false);
        requestAmbisonic (rate, false, false);
        requestMorph (rate, false, false);
    }
}

void DrenchedProcessor::followSceneOffline()
{
    const auto number = juce::roundToInt (params.scene.load());

    if (number == followedScene.load())
        return;

    // A recall changes the session, which belongs to the message thread. Some hosts bounce
    // on that thread, so it happens here; otherwise this waits for it, but not for ever,
    // as a host may hold the message thread until the bounce is done. The recall then
    // lands late, as it did before, rather than never.
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        const juce::ScopedValueSetter<bool> quiet (quietChanges, true);
        recallScene (number, true);
    }
    else
    {
        auto done = std::make_shared<juce::WaitableEvent>();
        std::weak_ptr<int> alive = lifetime;

        juce::MessageManager::callAsync ([this, alive, number, done]
        {
            if (! alive.expired() && juce::roundToInt (params.scene.load()) == number)
            {
                const juce::ScopedValueSetter<bool> quiet (quietChanges, true);
                recallScene (number, true);
            }

            done->signal();
        });

        done->wait (2000);
    }

    // Also for a number with no scene, so it isn't tried again every block.
    followedScene = number;
    offlineSinceBuild = std::numeric_limits<juce::int64>::max() / 2; // build before this block plays
}

void DrenchedProcessor::followSceneParameter()
{
    if (const auto number = juce::roundToInt (params.scene.load()); number != followedScene)
    {
        // Automation plays the scenes back; the host doesn't count that as a change.
        const juce::ScopedValueSetter<bool> quiet (quietChanges, true);
        followedScene = number;
        recallScene (number);
    }
}

juce::ValueTree DrenchedProcessor::getUiState()
{
    return state.state.getOrCreateChildWithName (UiIDs::tree, nullptr);
}

DrenchedProcessor::Peaks DrenchedProcessor::takePeaks() noexcept
{
    return { peaks[0].exchange (0.0f), peaks[1].exchange (0.0f),
             peaks[2].exchange (0.0f), peaks[3].exchange (0.0f) };
}

std::array<float, maxChannels> DrenchedProcessor::takeSpeakerPeaks() noexcept
{
    std::array<float, maxChannels> out {};

    for (size_t k = 0; k < maxChannels; ++k)
        out[k] = speakerPeaks[k].exchange (0.0f);

    return out;
}

juce::var DrenchedProcessor::outputSpeakerNames() const
{
    const auto set = getChannelLayoutOfBus (false, 0);
    juce::Array<juce::var> list;

    // An Ambisonic set's channels are in ACN order (JUCE's ACN types aren't numbered
    // in one run, so the channel's place says its ACN, not its type).
    const auto ambisonic = channelLayouts::isAmbisonic (set);

    for (int c = 0; c < set.size(); ++c)
    {
        const auto type = set.getTypeOfChannel (c);
        auto speaker = std::make_unique<juce::DynamicObject>();
        const auto name = set.size() == 1 ? juce::String ("M")
                        : ambisonic && c < 16 ? channelLayouts::ambisonicLetter (c)
                        : juce::AudioChannelSet::getAbbreviatedChannelTypeName (type);
        speaker->setProperty ("name", name);
        speaker->setProperty ("wet", type != juce::AudioChannelSet::LFE && type != juce::AudioChannelSet::LFE2);
        list.add (juce::var (speaker.release()));
    }

    return list;
}

bool DrenchedProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    // Any output from mono to 9.1.6 whose speakers have a place, or Ambisonics of
    // first to third order; the input mono, stereo or the same as the output.
    if (! channelLayouts::isSupported (out))
        return false;

    // The sidechain is off, mono, stereo or the same as the main input: only its level counts.
    if (sidechainBus < layouts.inputBuses.size())
        if (const auto& side = layouts.inputBuses.getReference (sidechainBus);
            ! side.isDisabled() && side != juce::AudioChannelSet::mono() && side != juce::AudioChannelSet::stereo() && side != in)
            return false;

    // A group output can be off, or any layout the main output could have: the group's
    // reverberation folds onto its speakers (channelLayouts::fold). Ambisonics doesn't fold
    // to speakers or back, so a group output is Ambisonic, of the same order, when the
    // main output is.
    for (int bus = firstGroupBus; bus < std::min (layouts.outputBuses.size(), ambisonicBus); ++bus)
        if (const auto& group = layouts.outputBuses.getReference (bus);
            ! group.isDisabled() && (! channelLayouts::isSupported (group) || group.getAmbisonicOrder() != out.getAmbisonicOrder()))
            return false;

    // The Ambisonic output is off, or Ambisonic of first to third order, whatever the main
    // output is. It hears the input as the main output would if it were that layout: mono,
    // stereo or the same as it.
    if (ambisonicBus < layouts.outputBuses.size())
        if (const auto& ambi = layouts.outputBuses.getReference (ambisonicBus);
            ! ambi.isDisabled()
            && (ambi.getAmbisonicOrder() < 1 || ! channelLayouts::isSupported (ambi)
                || (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo() && in != ambi)))
            return false;

    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo() || in == out;
}

void DrenchedProcessor::prepareToPlay (double hostRate, int)
{
    // A host can report a rate no audio runs at: 0 before its audio has started, or a
    // value it failed to read. Building a room for that could take forever, so the plugin
    // prepares at the nearest rate it can play; the host prepares it again before playing.
    const auto sampleRate = std::isfinite (hostRate) && hostRate > 0.0 ? std::clamp (hostRate, lowestRate, highestRate) : 48000.0;
    loadMeter.prepare (sampleRate);
    crashReports::step ("host prepared " + juce::String (hostRate, 0) + " Hz, buffer " + juce::String (getBlockSize()));

    // A capture can't carry on across new audio settings: the audio thread is stopped now,
    // so the take is dropped and the message thread says why.
    if (capture.state() == CaptureRecorder::State::running)
    {
        capture.reset();
        captureInterrupted.store (true);
    }

    auto inputs = channelLayouts::speakersOf (getChannelLayoutOfBus (true, 0));
    auto outputs = channelLayouts::speakersOf (getChannelLayoutOfBus (false, 0));

    if (inputs.empty())
        inputs = layouts::stereo();

    if (outputs.empty())
        outputs = layouts::stereo();

    {
        const std::lock_guard lock (layoutLock);
        outputSpeakers = outputs;
    }

    // Into both sides, or an Ambisonic input's W, which has no direction.
    soundCheck.prepare (sampleRate);
    through.prepare (sampleRate, ! inputs.empty() && inputs[0].isAmbisonic());
    soundCheckChannels = ! inputs.empty() && inputs[0].isAmbisonic() ? 1 : 2;

    reverbSpeakers = 0;

    for (size_t k = 0; k < std::min (outputs.size(), maxChannels); ++k)
        if (! outputs[k].lfe && ! outputs[k].isAmbisonic())
            reverbSpeakers |= 1u << k;

    reverb.prepare (sampleRate, inputs, outputs);

    for (auto& lane : laneReverbs)
        lane.prepare (sampleRate, inputs, outputs);

    morphReverb.prepare (sampleRate, inputs, outputs);
    morphGainNow = 0.0f;
    morphIdle = true;

    laneInput.setSize (static_cast<int> (std::max (inputs.size(), outputs.size())), laneChunk);
    laneWork.setSize (laneInput.getNumChannels(), laneChunk);
    laneGainNow.fill (0.0f);
    laneOwnGainNow.fill (0.0f);

    duckKey.assign (static_cast<size_t> (laneChunk), 0.0f);

    for (auto& side : duckSides)
        side.assign (static_cast<size_t> (laneChunk), 0.0f);
    sidechain = {};

    if (sidechainConnected())
        sidechain = { getChannelIndexInProcessBlockBuffer (true, sidechainBus, 0), getChannelCountOfBus (true, sidechainBus) };

    for (int slot = 0; slot < micGroupSlots; ++slot)
    {
        auto& out = groupOutputs[static_cast<size_t> (slot)];
        const auto bus = firstGroupBus + slot;
        out = {};

        if (bus < getBusCount (false) && getBus (false, bus)->isEnabled())
        {
            const auto set = getChannelLayoutOfBus (false, bus);
            out.channels = std::min (set.size(), static_cast<int> (maxChannels));
            out.first = out.channels > 0 ? getChannelIndexInProcessBlockBuffer (false, bus, 0) : -1;
            out.fold = channelLayouts::fold (getChannelLayoutOfBus (false, 0), set);
        }
    }

    // The Ambisonic output, when the host has it on: its own reverb, built for its layout.
    {
        auto order = 0;
        ambiFirst = -1;
        ambiChannels = 0;

        if (ambisonicBus < getBusCount (false) && getBus (false, ambisonicBus)->isEnabled())
        {
            const auto set = getChannelLayoutOfBus (false, ambisonicBus);
            const auto speakers = channelLayouts::speakersOf (set);

            if (set.getAmbisonicOrder() >= 1 && ! speakers.empty() && speakers.size() <= maxChannels)
            {
                order = set.getAmbisonicOrder();
                ambiChannels = static_cast<int> (speakers.size());
                ambiFirst = getChannelIndexInProcessBlockBuffer (false, ambisonicBus, 0);
                ambiInputs = static_cast<int> (inputs.size());
                ambiReverb.prepare (sampleRate, inputs, speakers);
                ambiMorphReverb.prepare (sampleRate, inputs, speakers);

                for (auto& lane : ambiLaneReverbs)
                    lane.prepare (sampleRate, inputs, speakers);
                ambiWork.setSize (std::max (ambiInputs, ambiChannels), laneChunk);

                const std::lock_guard lock (layoutLock);
                ambiSpeakers = speakers;
            }
        }

        ambiOrder.store (order);

        if (order == 0)
        {
            ambiMorphActive.store (false);

            for (auto& active : ambiLaneActive)
                active.store (false);
        }
    }

    preparedRate.store (sampleRate);
    updateLatency();

    // Some hosts prepare on their own thread while the interface may be changing its state,
    // and a tree read as it is written can corrupt the heap. There the space chosen when the
    // message thread last looked is used; the timer catches up with anything newer.
    if (const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
        messages == nullptr || messages->isThisTheMessageThread())
    {
        loadLibrarySpace (chosenSpaceId(), true, chosenSpot (getUiState(), chosenSpaceId()));
        loadMorphSpace (chosenMorphId(), true);
        cacheUiState();
    }
    else
    {
        juce::String id, spot, morphId;

        {
            const std::lock_guard lock (recordedLock);
            id = keptSpaceId;
            spot = keptSpot;
            morphId = keptMorphId;
        }

        loadLibrarySpace (id, true, spot);
        loadMorphSpace (morphId, true);
    }

    // Build the first response now, so playback (and offline bounces) start with the right sound.
    try
    {
        if (auto request = currentRequest (sampleRate))
            builder->buildNow (*request);
    }
    catch (const std::exception&)
    {
        // Out of memory: the builder thread retries on the next change.
    }

    requestLanes (sampleRate, false, true);
    requestAmbisonic (sampleRate, false, true);
    requestMorph (sampleRate, false, true);
    offlineSinceBuild = 0;

    for (auto& peak : peaks)
        peak.store (0.0f);
}

void DrenchedProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) DRENCHED_NONBLOCKING
{
    render (buffer, params.bypass.load() >= 0.5f);
}

void DrenchedProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) DRENCHED_NONBLOCKING
{
    render (buffer, true);
}

juce::AudioProcessorParameter* DrenchedProcessor::getBypassParameter() const
{
    return state.getParameter (ParamIDs::bypass);
}

std::uint32_t DrenchedProcessor::remoteControlsPageCount() noexcept
{
    return static_cast<std::uint32_t> (knobPages.size());
}

bool DrenchedProcessor::remoteControlsPageFill (std::uint32_t pageIndex, juce::String& sectionName, std::uint32_t& pageID, juce::String& pageName,
                                                std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT>& knobs) noexcept
{
    if (pageIndex >= knobPages.size())
        return false;

    const auto& page = knobPages[pageIndex];
    sectionName = page.section;
    pageID = pageIndex;
    pageName = page.name;

    // A page of fewer than eight leaves the rest of the knobs alone.
    std::transform (page.knobs.begin(), page.knobs.end(), knobs.begin(),
                    [this] (const char* id) { return id != nullptr ? state.getParameter (id) : nullptr; });
    return true;
}

void DrenchedProcessor::render (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    juce::ScopedNoDenormals noDenormals;

    // Every block is timed for the CPU readout, however it ends; an offline render isn't.
    struct Timed
    {
        Timed (LoadMeter& m, bool offline, int n) : meter (m), samples (n) { meter.setNonRealtime (offline); meter.beginBlock(); }
        ~Timed() { meter.endBlock (samples); }
        LoadMeter& meter;
        int samples;
    } timed (loadMeter, isNonRealtime(), buffer.getNumSamples());

    // A host can hand over fewer channels than the buses have (a bus switched off, a call
    // only to pass on automation): only the channels that are there are read or written.
    const auto numInputs = std::min (getMainBusNumInputChannels(), buffer.getNumChannels());
    const auto numOutputs = std::min (getMainBusNumOutputChannels(), buffer.getNumChannels());

    // The main reverb plays the main buses' channels; the group outputs, after them, hold
    // only what the lanes put there (silence by default: a host may hand them over holding
    // anything). They are cleared only once the input they may share has been read.
    const auto mainChannels = std::min (buffer.getNumChannels(), std::max (numInputs, numOutputs));
    const auto clearGroupOutputs = [this, &buffer] (int start, int n)
    {
        for (const auto& out : groupOutputs)
            for (int c = std::max (0, out.first); out.first >= 0 && c < std::min (out.first + out.channels, buffer.getNumChannels()); ++c)
                buffer.clear (c, start, n);

        for (int c = std::max (0, ambiFirst); ambiFirst >= 0 && c < std::min (ambiFirst + ambiChannels, buffer.getNumChannels()); ++c)
            buffer.clear (c, start, n);
    };
    const auto numSamples = buffer.getNumSamples();

    const auto notePeak = [this, &buffer, numSamples] (size_t slot, int numChannels)
    {
        for (int meter = 0; meter < 2; ++meter)
        {
            // A mono bus shows on both meters.
            const auto channel = std::min (meter, numChannels - 1);

            if (channel < 0)
                return;

            auto& peak = peaks[slot + static_cast<size_t> (meter)];
            const auto level = buffer.getMagnitude (channel, 0, numSamples);

            // Hold the highest value until the editor collects it.
            auto current = peak.load (std::memory_order_relaxed);

            while (level > current && ! peak.compare_exchange_weak (current, level, std::memory_order_relaxed))
            {}
        }
    };

    const auto transport = hostTransport();

    // While capturing a space, the outputs play only the sweep.
    if (capture.process (buffer.getArrayOfReadPointers(), numInputs, buffer.getArrayOfWritePointers(), numOutputs,
                         static_cast<size_t> (numSamples)))
    {
        soundCheck.process (nullptr, 0, numSamples, transport.runs);
        through.reset();
        clearGroupOutputs (0, numSamples);
        notePeak (2, numOutputs);
        return;
    }

    // The window's sound check comes in with the track, but not into a bounce.
    soundCheck.process (buffer.getArrayOfWritePointers(), isNonRealtime() ? 0 : std::min (numInputs, soundCheckChannels), numSamples, transport.runs);
    notePeak (0, numInputs);

    // Before the controls are read, so the block plays the session's settings. Bouncing,
    // the host waits for each block, so this may wait for the message thread and build a
    // room; it is the only part of the audio path that may (see Realtime.h).
    if (isNonRealtime())
    {
        const ScopedRealtimeCheckOff offline;
        applySessionOffline();
    }

    // What the sound is played through stands in the room where the sound does, so the dry
    // sound and every reverb below hear it from there.
    through.process (buffer.getArrayOfWritePointers(), static_cast<size_t> (std::max (0, numInputs)),
                     bypassed || ! licence->isAudioAllowed() ? PlayedThrough::Thing::nothing : playedThrough::thingAt (params.through.load()),
                     params.throughAmount.load() / 100.0f, static_cast<size_t> (numSamples));

    ReverbControls controls;
    controls.mix = params.mix.load() / 100.0f;
    controls.outputGain = decibelsToGain (params.output.load());
    controls.predelayMs = predelayMs (params.predelay.load(), transport.bpm);
    controls.brightnessDb = params.brightness.load();
    controls.lowCutHz = params.wetLowCut.load();
    controls.highCutHz = params.wetHighCut.load();
    controls.widthPercent = params.width.load();
    controls.cloudPercent = params.cloudSize.load();
    controls.ducking = params.ducking.load() / 100.0f;
    controls.duckingReturnMs = params.duckReturn.load();
    controls.duckingFocus = params.duckFocus.load() / 100.0f;
    controls.deEss = params.deEss.load() / 100.0f;
    controls.drive = params.drive.load() / 100.0f;
    controls.echo = params.echo.load() / 100.0f;
    controls.echoMs = tempoSync::echoMs (params.echoTime.load(), static_cast<int> (std::lround (params.echoNote.load())), hostTempoBpm());
    controls.duckingKey = params.duckSidechain.load() >= 0.5f ? duckKey.data() : nullptr; // filled a stretch at a time
    controls.duckingKeySides = { duckSides[0].data(), duckSides[1].data() };              // and so are these, heard only with it
    controls.monoBelowHz = params.monoBelow.load();
    controls.freeze = params.freeze.load() >= 0.5f;
    controls.crossoverHz = params.crossover.load();
    controls.movement = params.movement.load() / 100.0f;
    controls.movementRateHz = params.movementRate.load();
    controls.shimmer = params.shimmer.load() / 100.0f;
    controls.shimmerSemitones = shimmerIntervals::semitonesOf (params.shimmerInterval.load());

    for (size_t band = 0; band < WetEqualiser::numBands; ++band)
    {
        auto& eq = controls.eq[band];
        eq.frequencyHz = params.eqFrequency[band].load();
        eq.gainDb = params.eqOn[band].load() >= 0.5f ? params.eqGain[band].load() : 0.0f; // off: flat
        eq.q = params.eqQ[band].load();
        eq.shape = static_cast<WetEqualiser::Shape> (std::clamp (juce::roundToInt (params.eqShape[band].load()), 0, 2));
    }

    // Soloing a band, or speakers, is for listening at the window; a bounce plays everything.
    // A solo of speakers this output hasn't got is none, rather than silence.
    const auto soloed = isNonRealtime() ? 0u : soloedSpeakers() & reverbSpeakers;
    controls.soloBand = isNonRealtime() ? WetEqualiser::noSolo : eqSoloBand();
    controls.wetOnly = ! isNonRealtime() && (isWetOnly() || soloed != 0);

    const auto silent = soloed != 0 ? ~soloed : mutedSpeakers.load (std::memory_order_relaxed);

    for (size_t k = 0; k < maxChannels; ++k)
    {
        controls.speakerLevelDb[k] = (silent & (1u << k)) != 0 ? SpeakerTrim::minLevelDb : speakerLevelDb[k].load (std::memory_order_relaxed);
        controls.speakerDelayMs[k] = speakerDelayMs[k].load (std::memory_order_relaxed);
    }

    // After the trial, without a licence, only the dry signal plays.
    if (! licence->isAudioAllowed())
        controls.mix = 0.0f;

    // Bypassed, the dry signal plays as it came in (but still in time).
    if (bypassed)
    {
        controls.mix = 0.0f;
        controls.outputGain = 1.0f;
    }

    // A solo mutes the dry and plays the reverberation, so it would undo both of those:
    // bypassed or unlicensed, nothing is soloed.
    if (bypassed || ! licence->isAudioAllowed())
    {
        controls.soloBand = WetEqualiser::noSolo;
        controls.wetOnly = false;
    }

    if (isNonRealtime())
    {
        const ScopedRealtimeCheckOff offline;
        followSceneOffline();
        buildChangedRoom (numSamples);
    }

    // Morph: the chosen space's wet part fades out as the morph space's fades in, at equal
    // power (two rooms' reverberation hardly correlates). Only once the morph space has a
    // room to play; until then, and at 0 %, the chosen space plays alone, untouched.
    const auto morph = morphReady() ? std::clamp (params.morph.load() / 100.0f, 0.0f, 1.0f) : 0.0f;
    const auto angle = morph * std::numbers::pi_v<float> * 0.5f;
    const auto chosenShare = morph > 0.0f ? std::cos (angle) : 1.0f;

    // Of the tail alone, the chosen space keeps its early reflections and only its late part
    // fades out.
    (morphsTailOnly() ? controls.lateLevel : controls.wetLevel) = chosenShare;
    const auto morphTarget = morph > 0.0f ? std::sin (angle) : 0.0f;

    if (std::any_of (laneActive.begin(), laneActive.end(), [] (const auto& a) { return a.load (std::memory_order_relaxed); })
        || std::any_of (laneGainNow.begin(), laneGainNow.end(), [] (float g) { return g > 0.0f; })
        || std::any_of (laneOwnGainNow.begin(), laneOwnGainNow.end(), [] (float g) { return g > 0.0f; })
        || morphTarget > 0.0f || morphGainNow > 0.0f || ambiChannels > 0)
        renderWithLanes (buffer, numSamples, mainChannels, controls, morphTarget);
    else if (controls.duckingKey != nullptr)
    {
        // A stretch at a time, as the sidechain's channels may be ones the output is about
        // to be written to. The reverb plays the same whatever stretches it is given.
        const auto span = std::min (mainChannels, static_cast<int> (maxChannels));
        std::array<float*, maxChannels> at {};

        for (int start = 0; start < numSamples; start += laneChunk)
        {
            const auto n = std::min (laneChunk, numSamples - start);
            fillDuckKey (buffer, start, n);

            for (int c = 0; c < span; ++c)
                at[static_cast<size_t> (c)] = buffer.getWritePointer (c, start);

            reverb.process (at.data(), static_cast<size_t> (span), static_cast<size_t> (n), controls);
        }

        clearGroupOutputs (0, numSamples);
    }
    else
    {
        reverb.process (buffer.getArrayOfWritePointers(), static_cast<size_t> (std::min (mainChannels, static_cast<int> (maxChannels))),
                        static_cast<size_t> (numSamples), controls);
        clearGroupOutputs (0, numSamples);
    }

    notePeak (2, numOutputs);

    for (int channel = 0; channel < std::min (numOutputs, static_cast<int> (maxChannels)); ++channel)
    {
        auto& peak = speakerPeaks[static_cast<size_t> (channel)];
        const auto level = buffer.getMagnitude (channel, 0, numSamples);
        auto current = peak.load (std::memory_order_relaxed);

        while (level > current && ! peak.compare_exchange_weak (current, level, std::memory_order_relaxed))
        {}
    }
}

bool DrenchedProcessor::sidechainConnected() const
{
    return sidechainBus < getBusCount (true) && getBus (true, sidechainBus)->isEnabled();
}

juce::String DrenchedProcessor::sidechainState() const
{
    return sidechainBus >= getBusCount (true) ? "none" : sidechainConnected() ? "on" : "off";
}

void DrenchedProcessor::fillDuckKey (const juce::AudioBuffer<float>& buffer, int start, int n) noexcept
{
    // The loudest of the sidechain's channels at each sample, as ducking hears the input.
    const auto last = std::min (sidechain.first + sidechain.channels, buffer.getNumChannels());
    std::fill_n (duckKey.data(), n, 0.0f);

    for (auto& side : duckSides)
        std::fill_n (side.data(), n, 0.0f);

    for (int c = std::max (0, sidechain.first); sidechain.first >= 0 && c < last; ++c)
    {
        const auto* in = buffer.getReadPointer (c, start);
        auto& side = duckSides[static_cast<size_t> ((c - sidechain.first) % 2)];

        for (int i = 0; i < n; ++i)
        {
            duckKey[static_cast<size_t> (i)] = std::max (duckKey[static_cast<size_t> (i)], std::abs (in[i]));
            side[static_cast<size_t> (i)] += in[i];
        }
    }
}

void DrenchedProcessor::buildChangedRoom (int numSamples)
{
    // Offline, the host waits for every block, so the room can be rebuilt here. A change
    // then lands at the same place in every bounce, rather than wherever the builder
    // thread caught up with audio running faster than real time. Rebuilds are spaced
    // like the builder's settling time, in audio time, so a sweep stays quick to bounce.
    const auto rate = preparedRate.load();
    offlineSinceBuild += numSamples;

    if (rate <= 0.0 || offlineSinceBuild < static_cast<juce::int64> (0.08 * rate))
        return;

    // The morph space too, which can change while the chosen one doesn't.
    if (const auto morph = morphRequest (rate); morph && morph != morphBuilder->lastBuilt())
    {
        requestMorph (rate, false, true);
        offlineSinceBuild = 0;
    }
    else if (morphIndex.load() < 0)
    {
        morphActive.store (false);
    }

    const auto request = currentRequest (rate);

    if (! request || request == builder->lastBuilt())
        return;

    try
    {
        builder->buildNow (*request);
        requestLanes (rate, false, true);
        requestAmbisonic (rate, false, true);
        offlineSinceBuild = 0;
    }
    catch (const std::exception&)
    {
        // Out of memory: the current room plays on.
    }
}

void DrenchedProcessor::renderWithLanes (juce::AudioBuffer<float>& buffer, int numSamples, int mainChannels,
                                         const ReverbControls& controls, float morphTarget) noexcept
{
    // The lanes hear the block as it came in, so it is kept a stretch at a time while the
    // main reverb plays over it. The reverb plays the same whatever stretches it is
    // given, so a session sounds the same with lanes as without, apart from the lanes.
    const auto channels = std::min (mainChannels, laneInput.getNumChannels());
    const auto mainSpan = std::min (mainChannels, static_cast<int> (maxChannels));
    const auto mainOutputs = std::min (channels, getMainBusNumOutputChannels());
    std::array<float*, maxChannels> at {}, laneAt {}, ambiAt {};

    // The Ambisonic output fades its chosen space for the morph space as the main output
    // does, once its own morph room is there to fade to.
    const auto ambiMorph = ambiChannels > 0 && ambiMorphReady();
    const auto ambiFits = ambiChannels > 0 && ambiFirst >= mainOutputs && ambiFirst + ambiChannels <= buffer.getNumChannels();
    auto ambiControls = controls;

    if (! ambiMorph)
        ambiControls.wetLevel = ambiControls.lateLevel = 1.0f;

    auto laneControls = controls;
    laneControls.mix = 1.0f; // wet only: the main reverb plays the dry sound once
    const auto wet = equalPowerMix (controls.mix).wet;

    // The morph space, wet only, at its share of the wet level the mix sets (and that
    // listening to the reverb alone raises, as the main reverb does). The lanes fade with the chosen space,
    // through the wet level they share with it.
    auto morphControls = controls;
    morphControls.mix = 1.0f;
    morphControls.wetLevel = morphControls.lateLevel = 1.0f;
    morphControls.earlyLevel = morphsTailOnly() ? 0.0f : 1.0f;
    const auto morphWet = controls.soloBand != WetEqualiser::noSolo || controls.wetOnly ? std::max (wet, equalPowerMix (0.5f).wet) : wet;
    const auto morphGoal = morphWet * morphTarget;
    const auto morphCoef = static_cast<float> (1.0 - std::exp (-1.0 / (0.02 * std::max (1.0, preparedRate.load())))); // as the mix glides

    // Starting again, it starts from silence rather than from where it stopped, and the
    // sound already playing fades into it, so the room doesn't start with a jolt.
    const auto fadeLength = std::max (1, static_cast<int> (0.01 * preparedRate.load()));

    if (morphGoal > 0.0f && morphIdle)
    {
        morphReverb.reset();
        ambiMorphReverb.reset();
        morphGainNow = 0.0f;
        morphFadeIn = 0;
        morphIdle = false;
    }

    // Each lane's gain glides to where its group's controls are, about 10 ms to settle,
    // the same in any block size. A lane plays in the main mix or on its own output, and
    // moving between them crossfades the same way, so the sum of the outputs never jumps.
    const auto rate = std::max (1.0, preparedRate.load());
    const auto coef = static_cast<float> (1.0 - std::exp (-1.0 / (0.01 * rate)));
    std::array<float, micGroupSlots> target {}, ownTarget {};

    for (size_t slot = 0; slot < target.size(); ++slot)
    {
        const auto active = laneActive[slot].load (std::memory_order_relaxed);
        const auto gain = active ? wet * rig::laneGain (params.micGroupLevel[slot].load(), params.micGroupMute[slot].load() >= 0.5f,
                                                        params.closeFar.load(), laneSide[slot].load (std::memory_order_relaxed))
                                 : 0.0f;
        const auto& out = groupOutputs[slot];
        const auto own = laneOwn[slot].load (std::memory_order_relaxed) && out.first >= mainOutputs
                         && out.first + out.channels <= buffer.getNumChannels();

        target[slot] = own ? 0.0f : gain;
        ownTarget[slot] = own ? gain : 0.0f;

        if (laneRestart[slot].exchange (false, std::memory_order_relaxed))
        {
            laneReverbs[slot].reset();
            ambiLaneReverbs[slot].reset();
            laneGainNow[slot] = 0.0f;
            laneOwnGainNow[slot] = 0.0f;
        }
    }

    for (int start = 0; start < numSamples; start += laneChunk)
    {
        const auto n = std::min (laneChunk, numSamples - start);

        for (int c = 0; c < mainSpan; ++c)
            at[static_cast<size_t> (c)] = buffer.getWritePointer (c, start);

        for (int c = 0; c < channels; ++c)
            laneInput.copyFrom (c, 0, buffer, c, start, n);

        // Every reverb of the stretch ducks by the same key, read before any of them writes.
        if (controls.duckingKey != nullptr)
            fillDuckKey (buffer, start, n);

        reverb.process (at.data(), static_cast<size_t> (mainSpan), static_cast<size_t> (n), controls);

        // The input is read now, so the group outputs (which may share its channels) can be
        // cleared for the lanes.
        for (const auto& out : groupOutputs)
            for (int c = std::max (0, out.first); out.first >= 0 && c < std::min (out.first + out.channels, buffer.getNumChannels()); ++c)
                buffer.clear (c, start, n);

        // The Ambisonic output: the same input through the room built for it, with the same
        // controls.
        if (ambiChannels > 0)
        {
            const auto fits = ambiFits;

            for (int c = 0; c < ambiWork.getNumChannels(); ++c)
            {
                if (c < std::min (ambiInputs, channels))
                    ambiWork.copyFrom (c, 0, laneInput, c, 0, n);
                else
                    ambiWork.clear (c, 0, n);

                ambiAt[static_cast<size_t> (c)] = ambiWork.getWritePointer (c);
            }

            ambiReverb.process (ambiAt.data(), static_cast<size_t> (ambiWork.getNumChannels()), static_cast<size_t> (n), ambiControls);

            for (int c = 0; fits && c < ambiChannels; ++c)
                buffer.copyFrom (ambiFirst + c, start, ambiWork, c, 0, n);

            if (! fits)
                for (int c = std::max ({ 0, ambiFirst, mainOutputs }); ambiFirst >= 0 && c < std::min (ambiFirst + ambiChannels, buffer.getNumChannels()); ++c)
                    buffer.clear (c, start, n);
        }

        for (size_t slot = 0; slot < laneReverbs.size(); ++slot)
        {
            if (! laneActive[slot].load (std::memory_order_relaxed) && laneGainNow[slot] <= 0.0f && laneOwnGainNow[slot] <= 0.0f)
                continue;

            for (int c = 0; c < channels; ++c)
            {
                laneWork.copyFrom (c, 0, laneInput, c, 0, n);
                laneAt[static_cast<size_t> (c)] = laneWork.getWritePointer (c);
            }

            laneReverbs[slot].process (laneAt.data(), static_cast<size_t> (channels), static_cast<size_t> (n), laneControls);

            // A lane on its way out glides to silence, then stops (and starts afresh).
            auto gain = laneGainNow[slot];
            auto ownGain = laneOwnGainNow[slot];
            const auto& out = groupOutputs[slot];
            const auto ownChannels = out.first >= mainOutputs && out.first + out.channels <= buffer.getNumChannels() ? out.channels : 0;

            for (int i = 0; i < n; ++i)
            {
                gain += coef * (target[slot] - gain);
                ownGain += coef * (ownTarget[slot] - ownGain);

                for (int c = 0; c < mainOutputs; ++c)
                    at[static_cast<size_t> (c)][i] += gain * laneAt[static_cast<size_t> (c)][i];

                if (ownGain > 0.0f)
                    for (int t = 0; t < ownChannels; ++t)
                    {
                        const auto& row = out.fold[static_cast<size_t> (t)];
                        auto sum = 0.0f;

                        for (int c = 0; c < mainOutputs; ++c)
                            sum += row[static_cast<size_t> (c)] * laneAt[static_cast<size_t> (c)][i];

                        buffer.getWritePointer (out.first + t, start)[i] += ownGain * sum;
                    }
            }

            // On the Ambisonic output, the lane plays at its whole gain, on its own output or
            // not, gliding just as it does there.
            if (ambiFits && ambiLaneActive[slot].load (std::memory_order_relaxed) && ambiLaneReverbs[slot].hasRoom())
            {
                for (int c = 0; c < ambiWork.getNumChannels(); ++c)
                {
                    if (c < std::min (ambiInputs, channels))
                        ambiWork.copyFrom (c, 0, laneInput, c, 0, n);
                    else
                        ambiWork.clear (c, 0, n);

                    ambiAt[static_cast<size_t> (c)] = ambiWork.getWritePointer (c);
                }

                ambiLaneReverbs[slot].process (ambiAt.data(), static_cast<size_t> (ambiWork.getNumChannels()), static_cast<size_t> (n), laneControls);
                auto inMix = laneGainNow[slot];
                auto onOwn = laneOwnGainNow[slot];

                for (int i = 0; i < n; ++i)
                {
                    inMix += coef * (target[slot] - inMix);
                    onOwn += coef * (ownTarget[slot] - onOwn);

                    for (int c = 0; c < ambiChannels; ++c)
                        buffer.getWritePointer (ambiFirst + c, start)[i] += (inMix + onOwn) * ambiAt[static_cast<size_t> (c)][i];
                }
            }

            laneGainNow[slot] = gain < 1.0e-6f && target[slot] == 0.0f ? 0.0f : gain;
            laneOwnGainNow[slot] = ownGain < 1.0e-6f && ownTarget[slot] == 0.0f ? 0.0f : ownGain;
        }

        if (! morphIdle)
        {
            for (int c = 0; c < channels; ++c)
            {
                laneWork.copyFrom (c, 0, laneInput, c, 0, n);
                laneAt[static_cast<size_t> (c)] = laneWork.getWritePointer (c);
            }

            const auto fadeStart = morphFadeIn;
            const auto fadeIn = [fadeLength] (float* const* to, int count, int n, int from)
            {
                for (int i = 0; i < n && from + i < fadeLength; ++i)
                {
                    const auto w = 0.5f - 0.5f * std::cos (std::numbers::pi_v<float> * static_cast<float> (from + i) / static_cast<float> (fadeLength));

                    for (int c = 0; c < count; ++c)
                        to[c][i] *= w;
                }
            };

            fadeIn (laneAt.data(), channels, n, fadeStart);
            morphFadeIn = std::min (fadeLength, fadeStart + n);
            morphReverb.process (laneAt.data(), static_cast<size_t> (channels), static_cast<size_t> (n), morphControls);
            const auto gainStart = morphGainNow;
            auto gain = gainStart;

            for (int i = 0; i < n; ++i)
            {
                gain += morphCoef * (morphGoal - gain);

                for (int c = 0; c < mainOutputs; ++c)
                    at[static_cast<size_t> (c)][i] += gain * laneAt[static_cast<size_t> (c)][i];
            }

            // The Ambisonic output's morph space, faded in and gliding just as the main one.
            if (ambiMorph && ambiFits)
            {
                for (int c = 0; c < ambiWork.getNumChannels(); ++c)
                {
                    if (c < std::min (ambiInputs, channels))
                        ambiWork.copyFrom (c, 0, laneInput, c, 0, n);
                    else
                        ambiWork.clear (c, 0, n);

                    ambiAt[static_cast<size_t> (c)] = ambiWork.getWritePointer (c);
                }

                fadeIn (ambiAt.data(), std::min (ambiInputs, channels), n, fadeStart);
                ambiMorphReverb.process (ambiAt.data(), static_cast<size_t> (ambiWork.getNumChannels()), static_cast<size_t> (n), morphControls);
                auto ambiGain = gainStart;

                for (int i = 0; i < n; ++i)
                {
                    ambiGain += morphCoef * (morphGoal - ambiGain);

                    for (int c = 0; c < ambiChannels; ++c)
                        buffer.getWritePointer (ambiFirst + c, start)[i] += ambiGain * ambiAt[static_cast<size_t> (c)][i];
                }
            }

            // Faded right out, it stops.
            morphGainNow = gain < 1.0e-6f && morphGoal == 0.0f ? 0.0f : gain;
            morphIdle = morphGainNow == 0.0f && morphGoal == 0.0f;
        }
    }
}

bool DrenchedProcessor::laneOnOwnOutput (int slot) const noexcept
{
    if (! juce::isPositiveAndBelow (slot, micGroupSlots))
        return false;

    const auto& out = groupOutputs[static_cast<size_t> (slot)];
    return laneOwn[static_cast<size_t> (slot)].load() && out.first >= 0 && out.channels > 0;
}

juce::var DrenchedProcessor::groupOutputNames() const
{
    juce::Array<juce::var> names;

    // None at all in a format without group outputs (an Audio Unit, the standalone app).
    if (getBusCount (false) <= firstGroupBus)
        return names;

    for (int slot = 0; slot < micGroupSlots; ++slot)
    {
        const auto bus = firstGroupBus + slot;
        juce::String name;

        if (bus < getBusCount (false) && getBus (false, bus)->isEnabled())
        {
            const auto count = getChannelCountOfBus (false, bus);
            const auto first = getChannelIndexInProcessBlockBuffer (false, bus, 0) + 1;

            if (count == 1)
                name = juce::String (first);
            else if (count > 1)
                name = juce::String (first) + "-" + juce::String (first + count - 1);
        }

        names.add (name);
    }

    return names;
}

juce::AudioProcessorEditor* DrenchedProcessor::createEditor()
{
    return new DrenchedEditor (*this);
}

void DrenchedProcessor::keepSessionForSaving()
{
    if (! sessionChanged.load())
        return;

    // Copying flushes the parameters into the tree, which can mark it changed again;
    // the next tick then copies once more, which is harmless.
    auto copy = state.copyState();
    sessionChanged.store (false);

    const std::lock_guard lock (savedLock);
    savedSession = std::move (copy);
}

void DrenchedProcessor::noteChangeForHost() noexcept
{
    if (! quietChanges)
        hostShouldMarkChanged = true;
}

void DrenchedProcessor::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    sessionChanged.store (true);

    // Parameters reach the host by themselves (copyState writes them into the tree too, on
    // every save). The window's width, and how the last file load went, aren't choices.
    if (tree.hasType ("PARAM"))
        return;

    if (tree.hasType (UiIDs::tree) && (property == UiIDs::width || property == UiIDs::irEvent || property == UiIDs::irError))
        return;

    noteChangeForHost();
}

void DrenchedProcessor::valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child)
{
    sessionChanged.store (true);

    // An empty child is only room made for state (getUiState makes one), not a change.
    if (! child.hasType ("PARAM") && (child.getNumProperties() > 0 || child.getNumChildren() > 0))
        noteChangeForHost();
}

void DrenchedProcessor::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    valueTreeChildAdded (parent, child);
}

void DrenchedProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Hosts may save from a thread of their own (autosave, undo history). Only the message
    // thread may touch the state's value tree, so other threads save the copy the timer
    // keeps, at most a tick behind the interface, with the parameters as they are now.
    juce::ValueTree session;

    if (juce::MessageManager::existsAndIsLockedByCurrentThread())
    {
        applyPendingSession();
        session = state.copyState();
    }
    else
    {
        auto loaded = false;

        {
            const std::lock_guard lock (savedLock);

            // A session loaded a moment ago, which the timer hasn't applied yet, saves as
            // it was loaded.
            loaded = pendingSession.isValid();
            session = (loaded ? pendingSession : savedSession).createCopy();
        }

        if (! loaded)
        {
            for (auto* parameter : getParameters())
            {
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
                {
                    auto child = session.getChildWithProperty ("id", ranged->paramID);

                    if (! child.isValid())
                    {
                        child = juce::ValueTree ("PARAM");
                        child.setProperty ("id", ranged->paramID, nullptr);
                        session.appendChild (child, nullptr);
                    }

                    child.setProperty ("value", state.getRawParameterValue (ranged->paramID)->load(), nullptr);
                }
            }
        }
    }

    session.setProperty (stateVersionID, stateVersion, nullptr);

    // A session from a newer Drenched keeps the reader it asked for.
    const auto kept = newerSession.load() ? static_cast<int> (session.getProperty (minReaderID, 0)) : 0;

    if (const auto reader = std::max ({ kept, usesAlgorithm (session) ? algorithmReader : 0, usesRig (session) ? rigReader : 0 }); reader > 0)
        session.setProperty (minReaderID, reader, nullptr);
    else
        session.removeProperty (minReaderID, nullptr);

    if (auto xml = session.createXml())
        copyXmlToBinary (*xml, destData);
}

void DrenchedProcessor::migrateState (juce::ValueTree& session) const
{
    // Sessions without a version (the betas) mean the same as version 1. Parameters a
    // session doesn't mention, because they came later, are set to their defaults by
    // the value tree state, and every default is how the versions before it played
    // (tests/plugin/SessionTests.cpp checks both).
    const auto version = static_cast<int> (session.getProperty (stateVersionID, 1));
    newerSession.store (version > stateVersion || static_cast<int> (session.getProperty (minReaderID, 0)) > stateVersion);

    // Version 2 made the listener's place across the room a parameter, so it can be
    // automated; before, the interface kept it as a fraction of the width.
    if (auto ui = session.getChildWithName (UiIDs::tree); version < 2 && ui.hasProperty (UiIDs::listenerX))
    {
        if (! session.getChildWithProperty ("id", ParamIDs::listenerX).isValid())
        {
            juce::ValueTree param ("PARAM");
            param.setProperty ("id", ParamIDs::listenerX, nullptr);
            param.setProperty ("value", juce::jlimit (0.0, 100.0, static_cast<double> (ui.getProperty (UiIDs::listenerX)) * 100.0), nullptr);
            session.appendChild (param, nullptr);
        }

        ui.removeProperty (UiIDs::listenerX, nullptr);
    }

    // A damaged session can hold settings that aren't numbers. They take their
    // defaults; left in, they would make the reverb play nothing but NaN. Numbers outside
    // a setting's range are brought to its nearest end here, rather than left to each
    // parameter's conversion to make of them; one in range, as every
    // session Drenched saves holds, is left exactly as it is.
    for (int i = session.getNumChildren(); --i >= 0;)
    {
        auto child = session.getChild (i);

        if (! child.hasType ("PARAM"))
            continue;

        const auto value = static_cast<double> (child.getProperty ("value"));

        if (! std::isfinite (value))
        {
            session.removeChild (i, nullptr);
            continue;
        }

        if (const auto* parameter = state.getParameter (child.getProperty ("id").toString()))
        {
            const auto range = parameter->getNormalisableRange().getRange();

            if (value < range.getStart() || value > range.getEnd())
                child.setProperty ("value", juce::jlimit (static_cast<double> (range.getStart()), static_cast<double> (range.getEnd()), value), nullptr);
        }
    }

    session.setProperty (stateVersionID, stateVersion, nullptr);
}

void DrenchedProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    crashReports::step ("host loaded a session (" + juce::String (sizeInBytes) + " bytes)");
    juce::ValueTree session;

    if (auto xml = getXmlFromBinary (data, sizeInBytes); xml != nullptr && xml->hasTagName (stateType))
    {
        session = juce::ValueTree::fromXml (*xml);
        migrateState (session);
    }

    if (juce::MessageManager::existsAndIsLockedByCurrentThread())
    {
        {
            const std::lock_guard lock (savedLock);
            pendingSession = {}; // this load is newer
            sessionWaiting.store (false);
        }

        applySession (session);
        return;
    }

    // Hosts may load from a thread of their own too. Only the message thread may touch the
    // state's value tree, so the timer applies the session, at most a tick later. The
    // responses it names are read now, on this thread, which is what takes the time.
    if (! session.isValid())
        return;

    auto ui = session.getOrCreateChildWithName (UiIDs::tree, nullptr);
    restoreImpulseResponse (ui);
    loadLibrarySpace (chosenSpaceId (ui), true, chosenSpot (ui, chosenSpaceId (ui)));

    {
        const std::lock_guard lock (savedLock);
        pendingSession = session;
        sessionWaiting.store (true);
    }

    // The host lines its tracks up by the delay, which it may ask for as soon as this
    // returns. Told only at the tick, a bounce it had begun lost its start.
    updateLatency();
}

void DrenchedProcessor::applyPendingSession()
{
    juce::ValueTree waiting, session;

    {
        const std::lock_guard lock (savedLock);
        waiting = pendingSession;
        sessionWaiting.store (false);

        // A copy becomes the state, so the session waiting stays as it was loaded: until it
        // has been applied, a host saving from another thread saves it (getStateInformation),
        // not the session before it with the new parameters.
        if (waiting.isValid())
            session = waiting.createCopy();
    }

    if (! session.isValid())
        return;

    applySession (session);

    // Now savedSession holds it. A session loaded meanwhile waits on.
    const std::lock_guard lock (savedLock);

    if (pendingSession == waiting)
        pendingSession = {};
}

void DrenchedProcessor::applySessionOffline()
{
    // Once per session loaded: a wait that timed out isn't tried again every block.
    if (! sessionWaiting.exchange (false))
        return;

    // Applying a session changes the state, which belongs to the message thread. As for a
    // scene (see followSceneOffline): here if the host bounces on that thread, otherwise
    // waiting for it, but not for ever, as a host may hold it until the bounce is done.
    // The session then lands late, at the timer's next tick, as it did before.
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        applyPendingSession();
    }
    else
    {
        auto done = std::make_shared<juce::WaitableEvent>();
        std::weak_ptr<int> alive = lifetime;

        juce::MessageManager::callAsync ([this, alive, done]
        {
            if (! alive.expired())
                applyPendingSession();

            done->signal();
        });

        done->wait (2000);
    }

    offlineSinceBuild = std::numeric_limits<juce::int64>::max() / 2; // build before this block plays
}

void DrenchedProcessor::applySession (const juce::ValueTree& session)
{
    // The host loaded this session, so it knows what it holds; a change made before it
    // was replaced along with everything else.
    const juce::ScopedValueSetter<bool> quiet (quietChanges, true);
    hostShouldMarkChanged = false;

    if (session.isValid())
    {
        state.replaceState (session);
        sessionLoaded = true;
    }

    settingsHistory.clear(); // its steps belong to the session that was replaced

    restoreImpulseResponse (getUiState());
    loadLibrarySpace (chosenSpaceId(), true, chosenSpot (getUiState(), chosenSpaceId()));
    cacheUiState();
    keepSessionForSaving();

    // The session already holds the settings it was saved with, which may have been
    // changed since the scene it names was recalled; only a move of the parameter recalls.
    followedScene = juce::roundToInt (params.scene.load());

    if (const auto rate = preparedRate.load(); rate > 0.0)
    {
        updateLatency();

        if (auto request = currentRequest (rate))
            builder->request (*request);
    }
}

void AppControls::giveTo (juce::AudioProcessor& plugin)
{
    if (auto* drenched = dynamic_cast<DrenchedProcessor*> (&plugin))
        drenched->setApp (this);
}

} // namespace drenched

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    auto processor = std::make_unique<drenched::DrenchedProcessor>();

    // Only here, where a host makes an instance to use: not in the constructor, which also
    // makes the twin that saves the reverb as a file. A session the host has replaces it.
    try
    {
        processor->startWith (drenched::settings::loadStartingPreset().settings (drenched::settings::presetsFolder()));
    }
    catch (const std::exception&)
    {
        // It opens as Drenched comes, or as far as the preset got.
    }

    return processor.release();
}
