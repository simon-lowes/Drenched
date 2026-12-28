#pragma once

#include "TempoSync.h"
#include "TypedValues.h"

#include <drenched/PlayedThrough.h>
#include <drenched/WetEqualiser.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace drenched
{

/** Parameter ids. The interface (source/ui/js/app.js) uses the same strings, so a change here
    is a change there too. The eight band decays are the decay-by-frequency graph (the left side's
    while the sides are unlinked, with decayRight the right's); the rest are the macros and the
    deep parameters behind "All parameters". */
namespace ParamIDs
{
    inline constexpr auto mix = "mix";
    inline constexpr auto output = "output";
    inline constexpr auto predelay = "predelay";
    inline constexpr auto size = "size";
    inline constexpr auto brightness = "brightness";
    inline constexpr auto earlyLate = "earlyLate";
    inline constexpr auto distance = "distance";
    inline constexpr auto freeze = "freeze";
    inline constexpr auto predelaySync = "predelaySync";
    // The note value pre-delay sync plays (tempoSync::notes in TempoSync.h).
    inline constexpr auto predelayNote = "predelayNote";
    inline constexpr auto crossover = "crossover";
    inline constexpr auto wetLowCut = "wetLowCut";
    inline constexpr auto wetHighCut = "wetHighCut";
    inline constexpr auto width = "width";
    inline constexpr auto ducking = "ducking";
    inline constexpr auto monoBelow = "monoBelow";
    inline constexpr auto living = "living";
    inline constexpr auto movement = "movement";
    inline constexpr auto movementRate = "movementRate";
    inline constexpr auto reverse = "reverse";
    inline constexpr auto gate = "gate";
    inline constexpr auto attack = "attack";
    inline constexpr auto directLevel = "directLevel";
    inline constexpr auto directDelay = "directDelay";
    inline constexpr auto directColour = "directColour";
    inline constexpr auto crossFeed = "crossFeed";
    inline constexpr auto lowCpu = "lowCpu";
    inline constexpr auto cloudSize = "cloudSize";
    inline constexpr auto listenerX = "listenerX";
    inline constexpr auto sourceX = "sourceX";
    inline constexpr auto scene = "scene";
    // An algorithm's character (see algorithmSpaces); no other space hears them.
    inline constexpr auto diffusion = "diffusion";
    inline constexpr auto density = "density";
    // Shimmer: how much of the living tail comes back pitched each time round, and by
    // which interval (one of shimmerIntervals). 0 % is off.
    inline constexpr auto shimmer = "shimmer";
    inline constexpr auto shimmerInterval = "shimmerInterval";

    // Ducking follows the sidechain input instead of the reverb's own; with nothing
    // coming in there, nothing ducks.
    inline constexpr auto duckSidechain = "duckSidechain";

    // How slowly the reverb comes back after ducking.
    inline constexpr auto duckReturn = "duckReturn";

    // How far ducking keeps to the frequencies of the sound it follows: 0 % turns the whole
    // reverb down, as it always did, and 100 % only where that sound is (FocusedDucker.h).
    inline constexpr auto duckFocus = "duckFocus";

    // The note value Gate lasts at the host's tempo (tempoSync::notes in TempoSync.h); the
    // first choice is the milliseconds set, which is all Gate used to do.
    inline constexpr auto gateNote = "gateNote";

    // How far sharp sounds (an "s", a cymbal's edge) are softened on their way into the
    // reverb; the dry sound is left alone (DeEsser.h). 0 % is off, as it always played.
    inline constexpr auto deEss = "deEss";

    // How hard the sound is driven into a soft curve on its way into the reverb; the dry sound
    // is left alone (InputDrive.h). 0 % is off, as it always played.
    inline constexpr auto drive = "drive";

    // Repeats of the sound on its way into the reverb (InputEcho.h). 0 % is none, as it always
    // played. The time is a note at the host's tempo; the note's first choice, or a host with
    // no tempo, plays the milliseconds set.
    inline constexpr auto echo = "echo";
    inline constexpr auto echoTime = "echoTime";
    inline constexpr auto echoNote = "echoNote";

    // What the sound is played through before the room, and the dry sound with it, hears it: a
    // telephone, a radio, a closed door (playedThrough::names; PlayedThrough.h). The first
    // choice is nothing, as it always played. The amount closes it in on the sound.
    inline constexpr auto through = "through";
    inline constexpr auto throughAmount = "throughAmount";

    /** Every space plays music equally loud (drenched/LevelMatch.h). Belongs to the project:
        a preset leaves it as it is. */
    inline constexpr auto levelMatch = "levelMatch";
    // Morph: how far the reverberation has moved from the chosen space to the morph space
    // (UiIDs::morphSpace). 0 % plays the chosen space alone, as every earlier session did.
    inline constexpr auto morph = "morph";
    // On, Morph moves the late reverberation alone and the chosen space keeps its early
    // reflections. Off, it moves the whole room, as it always did.
    inline constexpr auto morphTail = "morphTail";

    // The mic rig's live controls (see MicRig.h): Close/Far leans the balance between the
    // groups marked close and those marked far, and each of the four group lanes has a level
    // (-60 dB is off) and a mute. With no rig, or no group in a lane, they change nothing.
    inline constexpr auto closeFar = "closeFar";
    inline constexpr std::array<const char*, 4> micGroupLevel { "micGroup1Level", "micGroup2Level", "micGroup3Level", "micGroup4Level" };
    inline constexpr std::array<const char*, 4> micGroupMute { "micGroup1Mute", "micGroup2Mute", "micGroup3Mute", "micGroup4Mute" };
    inline constexpr std::array<const char*, 4> micGroupLevelNames { "Mic group 1 level", "Mic group 2 level", "Mic group 3 level",
                                                                     "Mic group 4 level" };
    inline constexpr std::array<const char*, 4> micGroupMuteNames { "Mic group 1 mute", "Mic group 2 mute", "Mic group 3 mute",
                                                                    "Mic group 4 mute" };
    inline constexpr std::array<const char*, 4> micGroupLevelShortNames { "G1 level", "G2 level", "G3 level", "G4 level" };
    inline constexpr std::array<const char*, 4> micGroupMuteShortNames { "G1 mute", "G2 mute", "G3 mute", "G4 mute" };

    // Each group lane's mics moved together, for automation (see MicMove): across the room,
    // along it and turned about their middle. 0 leaves them where the Mics window put them.
    inline constexpr std::array<const char*, 4> micGroupAcross { "micGroup1Across", "micGroup2Across", "micGroup3Across", "micGroup4Across" };
    inline constexpr std::array<const char*, 4> micGroupAlong { "micGroup1Along", "micGroup2Along", "micGroup3Along", "micGroup4Along" };
    inline constexpr std::array<const char*, 4> micGroupTurn { "micGroup1Turn", "micGroup2Turn", "micGroup3Turn", "micGroup4Turn" };
    inline constexpr std::array<const char*, 4> micGroupAcrossNames { "Mic group 1 across", "Mic group 2 across", "Mic group 3 across",
                                                                      "Mic group 4 across" };
    inline constexpr std::array<const char*, 4> micGroupAlongNames { "Mic group 1 along", "Mic group 2 along", "Mic group 3 along",
                                                                     "Mic group 4 along" };
    inline constexpr std::array<const char*, 4> micGroupTurnNames { "Mic group 1 turn", "Mic group 2 turn", "Mic group 3 turn",
                                                                    "Mic group 4 turn" };
    inline constexpr std::array<const char*, 4> micGroupAcrossShortNames { "G1 acrs", "G2 acrs", "G3 acrs", "G4 acrs" };
    inline constexpr std::array<const char*, 4> micGroupAlongShortNames { "G1 along", "G2 along", "G3 along", "G4 along" };
    inline constexpr std::array<const char*, 4> micGroupTurnShortNames { "G1 turn", "G2 turn", "G3 turn", "G4 turn" };
    inline constexpr float micMoveAcrossMetres = 25.0f, micMoveAlongMetres = 50.0f;

    inline constexpr std::array<const char*, 8> decay { "decay63",  "decay125", "decay250", "decay500",
                                                        "decay1k",  "decay2k",  "decay4k",  "decay8k" };
    inline constexpr std::array<const char*, 8> decayNames { "Decay 63 Hz",  "Decay 125 Hz", "Decay 250 Hz", "Decay 500 Hz",
                                                             "Decay 1 kHz",  "Decay 2 kHz",  "Decay 4 kHz",  "Decay 8 kHz" };
    inline constexpr std::array<const char*, 8> decayShortNames { "Dcy 63", "Dcy 125", "Dcy 250", "Dcy 500",
                                                                  "Dcy 1k", "Dcy 2k",  "Dcy 4k",  "Dcy 8k" };

    // The right-hand side's own decay curve, played while the two sides are unlinked.
    inline constexpr auto decayLink = "decayLink";
    // The plugin's own bypass, which hosts show as their bypass switch (getBypassParameter).
    inline constexpr auto bypass = "bypass";
    inline constexpr std::array<const char*, 8> decayRight { "decayR63", "decayR125", "decayR250", "decayR500",
                                                             "decayR1k", "decayR2k",  "decayR4k",  "decayR8k" };
    inline constexpr std::array<const char*, 8> decayRightNames { "Right decay 63 Hz", "Right decay 125 Hz", "Right decay 250 Hz",
                                                                  "Right decay 500 Hz", "Right decay 1 kHz", "Right decay 2 kHz",
                                                                  "Right decay 4 kHz", "Right decay 8 kHz" };
    inline constexpr std::array<const char*, 8> decayRightShortNames { "RDcy 63", "RDcy 125", "RDcy 250", "RDcy 500",
                                                                       "RDcy 1k", "RDcy 2k",  "RDcy 4k",  "RDcy 8k" };

    // The wet EQ: twelve bands, each a low shelf, a bell or a high shelf, with a frequency,
    // gain and Q. The first six started as a low shelf, four bells and a high shelf (the
    // shelves got a Q, and every band a shape and an on switch, when the display became
    // editable); the other six are off until the person adds them on the graph.
    inline constexpr std::array<const char*, 12> eqFrequency { "eq1Freq", "eq2Freq", "eq3Freq", "eq4Freq", "eq5Freq", "eq6Freq",
                                                               "eq7Freq", "eq8Freq", "eq9Freq", "eq10Freq", "eq11Freq", "eq12Freq" };
    inline constexpr std::array<const char*, 12> eqGain { "eq1Gain", "eq2Gain", "eq3Gain", "eq4Gain", "eq5Gain", "eq6Gain",
                                                          "eq7Gain", "eq8Gain", "eq9Gain", "eq10Gain", "eq11Gain", "eq12Gain" };
    inline constexpr std::array<const char*, 12> eqQ { "eq1Q", "eq2Q", "eq3Q", "eq4Q", "eq5Q", "eq6Q",
                                                       "eq7Q", "eq8Q", "eq9Q", "eq10Q", "eq11Q", "eq12Q" };
    inline constexpr std::array<const char*, 12> eqShape { "eq1Shape", "eq2Shape", "eq3Shape", "eq4Shape", "eq5Shape", "eq6Shape",
                                                           "eq7Shape", "eq8Shape", "eq9Shape", "eq10Shape", "eq11Shape", "eq12Shape" };
    inline constexpr std::array<const char*, 12> eqOn { "eq1On", "eq2On", "eq3On", "eq4On", "eq5On", "eq6On",
                                                        "eq7On", "eq8On", "eq9On", "eq10On", "eq11On", "eq12On" };
    inline constexpr std::array<const char*, 12> eqNames { "EQ low", "EQ 2", "EQ 3", "EQ 4", "EQ 5", "EQ high",
                                                           "EQ 7", "EQ 8", "EQ 9", "EQ 10", "EQ 11", "EQ 12" };
    inline constexpr std::array<const char*, 12> eqShortNames { "EQ L", "EQ 2", "EQ 3", "EQ 4", "EQ 5", "EQ H",
                                                                "EQ 7", "EQ 8", "EQ 9", "EQ 10", "EQ 11", "EQ 12" };
    inline constexpr std::array<const char*, 3> eqShapeNames { "Low shelf", "Bell", "High shelf" };

    /** The bands that start out in use: the first six. */
    inline constexpr bool eqOnByDefault (std::size_t band) noexcept { return band < 6; }

    /** Every id, in a fixed order, for code that keeps per-parameter state. */
    inline constexpr std::array<const char*, 148> ordered { mix, output, predelay, size, brightness, earlyLate, distance, freeze,
                                                           predelaySync, crossover, wetLowCut, wetHighCut, width, ducking, monoBelow,
                                                           decay[0], decay[1], decay[2], decay[3], decay[4], decay[5], decay[6], decay[7],
                                                           living, movement, movementRate, reverse, gate, attack, directLevel, directDelay,
                                                           directColour, crossFeed, lowCpu, cloudSize, listenerX, sourceX, scene,
                                                           eqFrequency[0], eqGain[0],
                                                           eqFrequency[1], eqGain[1], eqQ[1], eqFrequency[2], eqGain[2], eqQ[2],
                                                           eqFrequency[3], eqGain[3], eqQ[3], eqFrequency[4], eqGain[4], eqQ[4],
                                                           eqFrequency[5], eqGain[5], decayLink,
                                                           decayRight[0], decayRight[1], decayRight[2], decayRight[3],
                                                           decayRight[4], decayRight[5], decayRight[6], decayRight[7],
                                                           eqQ[0], eqQ[5],
                                                           eqFrequency[6], eqGain[6], eqQ[6], eqFrequency[7], eqGain[7], eqQ[7],
                                                           eqFrequency[8], eqGain[8], eqQ[8], eqFrequency[9], eqGain[9], eqQ[9],
                                                           eqFrequency[10], eqGain[10], eqQ[10], eqFrequency[11], eqGain[11], eqQ[11],
                                                           eqShape[0], eqShape[1], eqShape[2], eqShape[3], eqShape[4], eqShape[5],
                                                           eqShape[6], eqShape[7], eqShape[8], eqShape[9], eqShape[10], eqShape[11],
                                                           eqOn[0], eqOn[1], eqOn[2], eqOn[3], eqOn[4], eqOn[5],
                                                           eqOn[6], eqOn[7], eqOn[8], eqOn[9], eqOn[10], eqOn[11],
                                                           bypass, predelayNote, diffusion, density, closeFar,
                                                           micGroupLevel[0], micGroupMute[0], micGroupLevel[1], micGroupMute[1],
                                                           micGroupLevel[2], micGroupMute[2], micGroupLevel[3], micGroupMute[3],
                                                           shimmer, shimmerInterval, morph,
                                                           micGroupAcross[0], micGroupAlong[0], micGroupTurn[0],
                                                           micGroupAcross[1], micGroupAlong[1], micGroupTurn[1],
                                                           micGroupAcross[2], micGroupAlong[2], micGroupTurn[2],
                                                           micGroupAcross[3], micGroupAlong[3], micGroupTurn[3],
                                                           duckSidechain, duckReturn, levelMatch, duckFocus, gateNote, deEss,
                                                           echo, echoTime, echoNote, drive, morphTail, through, throughAmount };

    /** The same, as strings. */
    inline const juce::StringArray& all()
    {
        static const juce::StringArray ids (ordered.data(), static_cast<int> (ordered.size()));
        return ids;
    }
}

/** Interface state that is not a parameter but still belongs to the session: the chosen
    space (or a loaded impulse response), the listener position, the locks, the view and the skin. It lives in a child of the
    plugin's state tree so presets and sessions carry it. */
namespace UiIDs
{
    inline const juce::Identifier tree { "ui" };
    inline const juce::Identifier space { "space" };     // sessions before space ids: an index
    inline const juce::Identifier spaceId { "spaceId" }; // a library id, a modelled id, or "user"
    inline const juce::Identifier spots { "spots" };     // the extra spot chosen in each room: "room/spot;..."
    inline const juce::Identifier morphSpace { "morphSpace" }; // the space Morph moves to: a library, modelled or algorithm id, or "" for none
    inline const juce::Identifier listenerX { "lx" };    // sessions before version 2: now the listenerX parameter
    inline const juce::Identifier locks { "locks" };
    inline const juce::Identifier mode { "mode" };
    inline const juce::Identifier view { "view" };
    inline const juce::Identifier graph { "graph" };   // what the main display draws: "decay" or "eq"
    inline const juce::Identifier skin { "skin" };
    inline const juce::Identifier width { "width" };
    inline const juce::Identifier tempo { "tempo" };   // the standalone app's own, in BPM; a host gives a plugin its tempo

    // Each output speaker's reverb level (dB) and delay (ms), in the output
    // bus's channel order: "level delay" pairs separated by ";".
    inline const juce::Identifier speakers { "speakers" };

    // A loaded impulse response: the file it came from, its name, and the
    // outcome of the last load (an error to show, and a counter that changes
    // on every attempt so the page can tell a new outcome from an old one).
    inline const juce::Identifier irPath { "irPath" };
    inline const juce::Identifier irName { "irName" };
    inline const juce::Identifier irError { "irError" };
    inline const juce::Identifier irEvent { "irEvent" };

    // The size in bytes of the file irPath names, as a preset gave it, while that file is
    // missing: it tells the file from another of the same name, whenever it is looked for.
    inline const juce::Identifier irBytes { "irBytes" };

    // A described room (Describe a room: words, or a photograph), the space "described":
    // the words it was made from, its name, where they came from ("words" or "photo"),
    // the interface's kind, its size in metres ("width depth height"), the decay those
    // gave (eight seconds, 63 Hz to 8 kHz, separated by spaces), its pre-delay, and the
    // lines about it. The size and decay are kept, not worked out again, so the room
    // plays the same whatever a later version makes of the words.
    inline const juce::Identifier roomWords { "roomWords" };
    inline const juce::Identifier roomName { "roomName" };
    inline const juce::Identifier roomFrom { "roomFrom" };
    inline const juce::Identifier roomKind { "roomKind" };
    inline const juce::Identifier roomSize { "roomSize" };
    inline const juce::Identifier roomDecay { "roomDecay" };
    inline const juce::Identifier roomPredelay { "roomPredelay" };
    inline const juce::Identifier roomPlace { "roomPlace" };
    inline const juce::Identifier roomMaterials { "roomMaterials" };

    /** Every property of a described room, for a scene to keep and give back. */
    inline const std::array<const juce::Identifier*, 9> roomProperties { &roomWords, &roomName, &roomFrom, &roomKind, &roomSize,
                                                                         &roomDecay, &roomPredelay, &roomPlace, &roomMaterials };
}

/** Scenes: named sets of every setting and the space, recalled from the interface or by
    automating the scene parameter (see DrenchedProcessor::recallScene). They live in a
    child of the plugin's state tree, one child per scene, each holding its parameter
    values as properties named by parameter id. */
namespace SceneIDs
{
    inline constexpr int maxScenes = 32;

    inline const juce::Identifier tree { "scenes" };
    inline const juce::Identifier scene { "scene" };
    inline const juce::Identifier number { "number" };     // 1 to maxScenes, the scene parameter's value
    inline const juce::Identifier name { "name" };
    inline const juce::Identifier spaceId { "spaceId" };
    inline const juce::Identifier irPath { "irPath" };     // when spaceId is "user"
    inline const juce::Identifier irName { "irName" };
    inline const juce::Identifier irBytes { "irBytes" };   // the file's size, in a preset or while it is missing (UiIDs::irBytes)
    inline const juce::Identifier irCopy { "irCopy" };     // in a preset: the name of its copy of that file (Presets.h)
    inline const juce::Identifier speakers { "speakers" };
    inline const juce::Identifier spots { "spots" };       // the extra spot chosen in each room, as UiIDs::spots
    // The space Morph moves to, as UiIDs::morphSpace. A scene stored before morphing leaves
    // it as it is.
    inline const juce::Identifier morphSpace { "morphSpace" };
    // Written by every scene stored since the mic rig was kept in scenes, with the rig (or
    // none) as a child. A scene without it is older and leaves the mics as they are.
    inline const juce::Identifier keepsRig { "keepsRig" };

    /** Parameters a scene leaves alone: the scene itself, Freeze and Bypass (performance
        controls, like the A/B compare leaves them), Low CPU (a setting for the computer, not
        the room) and Level match (how loud spaces play beside each other is the project's). */
    inline bool isStored (const juce::String& id)
    {
        return id != ParamIDs::scene && id != ParamIDs::freeze && id != ParamIDs::bypass && id != ParamIDs::lowCpu
               && id != ParamIDs::levelMatch;
    }
}

/** A parameter as hosts show it. Hosts and control surfaces with room for only a few
    characters get a short name (a VST3 host's short title holds 8), so no two read the same,
    and a value typed into the host reads as the interface reads it (see TypedValues.h):
    "14 kHz" in the high cut, "1.5 s" in the pre-delay, "1,5" for 1.5, "off" for the lowest
    of a control that turns off there. Text with no number in it gives the default. */
template <typename Base>
class Hosted final : public Base
{
public:
    template <typename... Args>
    explicit Hosted (juce::String shortNameToUse, Args&&... args)
        : Base (std::forward<Args> (args)...), shortName (std::move (shortNameToUse))
    {
    }

    juce::String getName (int maximumStringLength) const override
    {
        return this->name.length() <= maximumStringLength ? this->name : shortName.substring (0, maximumStringLength);
    }

    float getValueForText (const juce::String& text) const override
    {
        if constexpr (std::is_same_v<Base, juce::AudioParameterBool>)
        {
            return typed::isOn (text) ? 1.0f : 0.0f;
        }
        else if constexpr (std::is_same_v<Base, juce::AudioParameterChoice>)
        {
            // A choice by name ("bell", "high shelf", "1/8 dotted"), or a part of one, or by its
            // number. The whole name comes first, so "1/8" is the eighth and not "1/8T".
            const auto typedText = text.trim();
            const auto key = typed::choiceKey (typedText);

            for (int i = 0; i < this->choices.size(); ++i)
                if (key.isNotEmpty() && key == typed::choiceKey (this->choices[i]))
                    return this->convertTo0to1 (static_cast<float> (i));

            for (int i = 0; i < this->choices.size(); ++i)
                if (typedText.isNotEmpty() && (typedText.containsIgnoreCase (this->choices[i]) || this->choices[i].containsIgnoreCase (typedText)))
                    return this->convertTo0to1 (static_cast<float> (i));

            const auto values = typed::numbers (text, false);
            return values.isEmpty() ? static_cast<const juce::AudioProcessorParameter*> (this)->getDefaultValue()
                                    : this->convertTo0to1 (std::round (values.getLast()));
        }
        else
        {
            const auto& bounds = this->getNormalisableRange();
            const auto values = typed::numbers (text, bounds.end >= 1000.0f);
            const auto id = this->getParameterID();
            const auto across = id == ParamIDs::listenerX || id == ParamIDs::sourceX;

            if (across && text.containsIgnoreCase ("cent"))
                return this->convertTo0to1 (50.0f);

            if (values.isEmpty())
            {
                const auto turnsOff = std::abs (bounds.start) < 1.0e-6f || id == ParamIDs::directLevel
                                      || juce::String (id).startsWith ("micGroup");
                return text.containsIgnoreCase ("off") && turnsOff ? 0.0f : static_cast<const juce::AudioProcessorParameter*> (this)->getDefaultValue();
            }

            auto typedValue = values.getLast();

            if (across && typed::side (text) != 0)
                typedValue = 50.0f + static_cast<float> (typed::side (text)) * typedValue / 2.0f;
            else
                typedValue *= typed::scaleFor (this->getLabel(), text, typedValue, bounds.start, bounds.end);

            return this->convertTo0to1 (typedValue);
        }
    }

    const juce::String shortName;
};

/** The default decay-by-frequency curve of the first bundled space (Grand Hall), in seconds. */
/** The intervals shimmer pitches by, low to high: the choices of ParamIDs::shimmerInterval,
    in order. Append only, so saved choices keep their meaning. */
namespace shimmerIntervals
{
    struct Interval
    {
        float semitones;
        const char* name;
    };

    inline constexpr std::array<Interval, 6> all { { { -12.0f, "Octave down" },
                                                     { 5.0f, "Fourth up" },
                                                     { 7.0f, "Fifth up" },
                                                     { 12.0f, "Octave up" },
                                                     { 19.0f, "Octave and fifth up" },
                                                     { 24.0f, "Two octaves up" } } };
    inline constexpr int octaveUp = 3;

    /** The interval a choice index (as the parameter stores it) stands for. */
    inline float semitonesOf (float index) noexcept
    {
        const auto i = std::clamp (static_cast<int> (std::lround (index)), 0, static_cast<int> (all.size()) - 1);
        return all[static_cast<std::size_t> (i)].semitones;
    }
}

/** The things a sound can be played through, by PlayedThrough::Thing. A host's automation and
    a session know one by its place, so the list is as long as it will ever be and stays in
    this order. Its names may change. */
namespace playedThrough
{
    inline constexpr std::array<const char*, PlayedThrough::numThings> names {
        "Off", "Telephone", "Mobile phone", "Intercom", "Walkie-talkie", "Pocket radio", "Valve radio",
        "Old television", "Laptop", "Headphones", "Answering machine", "Gramophone", "Car radio",
        "Jukebox", "Guitar amplifier", "Megaphone", "Station loudspeaker", "Cabin loudspeaker", "Old cinema",
        "Closed door", "Window", "Wall", "Floor above", "Parked car", "Under water" };

    /** The thing a choice index (as the parameter stores it) stands for. */
    inline PlayedThrough::Thing thingAt (float index) noexcept
    {
        return static_cast<PlayedThrough::Thing> (std::clamp (static_cast<int> (std::lround (index)), 0, static_cast<int> (names.size()) - 1));
    }
}

inline constexpr std::array<float, 8> defaultDecay { 2.9f, 2.8f, 2.6f, 2.4f, 2.3f, 2.0f, 1.6f, 1.1f };

/** A folder in the list of parameters a host shows: a VST3 unit, an Audio Unit's clump or a
    CLAP module. A parameter in none stands beside them. */
struct ParameterFolder
{
    const char* id;
    const char* name;
    const char* first;
    const char* last;
};

/** Every folder, in the order of the parameters. Some hosts keep automation by a parameter's place
    in that order, so it never changes for the sake of a folder: each is a run of neighbours, and
    what came in several goes (the EQ, the mic groups, ducking) takes several. No session or host
    keeps a folder's id or name. */
inline constexpr std::array<ParameterFolder, 19> parameterFolders { {
    { "toneAndWidth", "Tone, width and ducking", ParamIDs::crossover, ParamIDs::monoBelow },
    { "decay", "Decay", ParamIDs::decay.front(), ParamIDs::decay.back() },
    { "livingTail", "Living tail", ParamIDs::living, ParamIDs::movementRate },
    { "envelope", "Envelope", ParamIDs::reverse, ParamIDs::attack },
    { "directSound", "Direct sound", ParamIDs::directLevel, ParamIDs::directColour },
    { "stereo", "Stereo and position", ParamIDs::crossFeed, ParamIDs::cloudSize },
    { "eq1to6", "EQ bands 1 to 6", ParamIDs::eqFrequency[0], ParamIDs::eqGain[5] },
    { "rightDecay", "Right decay", ParamIDs::decayLink, ParamIDs::decayRight.back() },
    { "eqEndsQ", "EQ low and high Q", ParamIDs::eqQ[0], ParamIDs::eqQ[5] },
    { "eq7to12", "EQ bands 7 to 12", ParamIDs::eqFrequency[6], ParamIDs::eqQ[11] },
    { "eqShapes", "EQ shapes", ParamIDs::eqShape.front(), ParamIDs::eqShape.back() },
    { "eqSwitches", "EQ switches", ParamIDs::eqOn.front(), ParamIDs::eqOn.back() },
    { "algorithm", "Algorithm", ParamIDs::diffusion, ParamIDs::density },
    { "micGroups", "Mic groups", ParamIDs::closeFar, ParamIDs::micGroupMute.back() },
    { "shimmerAndMorph", "Shimmer and morph", ParamIDs::shimmer, ParamIDs::morph },
    { "micGroupMoves", "Mic group positions", ParamIDs::micGroupAcross.front(), ParamIDs::micGroupTurn.back() },
    { "duckingMore", "Ducking and level match", ParamIDs::duckSidechain, ParamIDs::duckFocus },
    { "intoReverb", "Into the reverb", ParamIDs::deEss, ParamIDs::drive },
    { "playedThrough", "Played through", ParamIDs::through, ParamIDs::throughAmount } } };

/** The parameters in the order given, which is the one hosts keep, each folder's inside it. */
inline juce::AudioProcessorValueTreeState::ParameterLayout inFolders (std::vector<std::unique_ptr<juce::RangedAudioParameter>> parameters)
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    std::unique_ptr<juce::AudioProcessorParameterGroup> open;
    auto folder = parameterFolders.begin();

    for (auto& parameter : parameters)
    {
        const auto id = parameter->getParameterID();

        if (open == nullptr && folder != parameterFolders.end() && id == folder->first)
            open = std::make_unique<juce::AudioProcessorParameterGroup> (folder->id, folder->name, ": ");

        if (open == nullptr)
        {
            layout.add (std::move (parameter));
            continue;
        }

        open->addChild (std::move (parameter));

        if (id == folder->last)
        {
            layout.add (std::move (open));
            ++folder;
        }
    }

    // Every folder was found, and in the order of the table.
    jassert (open == nullptr && folder == parameterFolders.end());
    return layout;
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    using Float = Hosted<AudioParameterFloat>;
    using Bool = Hosted<AudioParameterBool>;
    using Int = Hosted<AudioParameterInt>;
    using Choice = Hosted<AudioParameterChoice>;

    const auto percent = AudioParameterFloatAttributes().withLabel ("%");
    const auto decibels = AudioParameterFloatAttributes().withLabel ("dB");
    const auto millis = AudioParameterFloatAttributes().withLabel ("ms");
    const auto hertz = AudioParameterFloatAttributes().withLabel ("Hz");
    const auto seconds = AudioParameterFloatAttributes().withLabel ("s");

    // Across the room, 0 at the left wall and 100 at the right, shown from the centre.
    const auto across = AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int length)
        {
            const auto off = juce::roundToInt ((v - 50.0f) * 2.0f);
            const auto text = off == 0 ? String ("Centre") : String (std::abs (off)) + "% " + (off < 0 ? "left" : "right");

            if (length <= 0 || text.length() <= length)
                return text;

            return (off == 0 ? String ("C") : String (std::abs (off)) + "% " + (off < 0 ? "L" : "R")).substring (0, length);
        });

    const auto logRange = [] (float lo, float hi, float step)
    {
        NormalisableRange<float> range (lo, hi,
            [lo, hi] (float, float, float v) { return lo * std::pow (hi / lo, v); },
            [lo, hi] (float, float, float v) { return std::log (v / lo) / std::log (hi / lo); });
        range.interval = step;
        return range;
    };

    // In the order hosts see them: a new parameter goes last, and its version hint (the number
    // beside its id) is one more than the last one's. Logic and GarageBand keep automation by a
    // parameter's place in the Audio Unit's list, which JUCE sorts by hint, then by the id's hash:
    // one that shared an older one's hint would land among those and move their automation about.
    // Those with 1 are what build 467 had, a beta people have made songs with.
    struct
    {
        void add (std::unique_ptr<RangedAudioParameter> parameter) { all.push_back (std::move (parameter)); }
        std::vector<std::unique_ptr<RangedAudioParameter>> all;
    } layout;

    layout.add (std::make_unique<Float> ("Mix", ParameterID { ParamIDs::mix, 1 }, "Mix",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 30.0f, percent));
    layout.add (std::make_unique<Float> ("Output", ParameterID { ParamIDs::output, 1 }, "Output",
                                         NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f, decibels));
    layout.add (std::make_unique<Float> ("Predelay", ParameterID { ParamIDs::predelay, 1 }, "Pre-delay",
                                         NormalisableRange<float> (0.0f, 250.0f, 1.0f), 18.0f, millis));
    layout.add (std::make_unique<Float> ("Size", ParameterID { ParamIDs::size, 1 }, "Size",
                                         NormalisableRange<float> (50.0f, 150.0f, 1.0f), 100.0f, percent));
    layout.add (std::make_unique<Float> ("Bright", ParameterID { ParamIDs::brightness, 1 }, "Brightness",
                                         NormalisableRange<float> (-12.0f, 12.0f, 0.5f), 0.0f, decibels));
    layout.add (std::make_unique<Float> ("Erly/Lte", ParameterID { ParamIDs::earlyLate, 1 }, "Early/Late",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 55.0f, percent));
    layout.add (std::make_unique<Float> ("Distance", ParameterID { ParamIDs::distance, 1 }, "Distance",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 40.0f, percent));
    layout.add (std::make_unique<Bool> ("Freeze", ParameterID { ParamIDs::freeze, 1 }, "Freeze", false));
    layout.add (std::make_unique<Bool> ("PD sync", ParameterID { ParamIDs::predelaySync, 1 }, "Pre-delay sync", false));
    layout.add (std::make_unique<Float> ("X-over", ParameterID { ParamIDs::crossover, 1 }, "Crossover",
                                         logRange (100.0f, 1000.0f, 1.0f), 320.0f, hertz));
    layout.add (std::make_unique<Float> ("Low cut", ParameterID { ParamIDs::wetLowCut, 1 }, "Wet low cut",
                                         logRange (20.0f, 1000.0f, 1.0f), 80.0f, hertz));
    layout.add (std::make_unique<Float> ("High cut", ParameterID { ParamIDs::wetHighCut, 1 }, "Wet high cut",
                                         logRange (1000.0f, 20000.0f, 10.0f), 14000.0f, hertz));
    layout.add (std::make_unique<Float> ("Width", ParameterID { ParamIDs::width, 1 }, "Width",
                                         NormalisableRange<float> (0.0f, 200.0f, 1.0f), 100.0f, percent));
    layout.add (std::make_unique<Float> ("Ducking", ParameterID { ParamIDs::ducking, 1 }, "Ducking",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f, percent));
    layout.add (std::make_unique<Float> ("Mono lo", ParameterID { ParamIDs::monoBelow, 1 }, "Mono below",
                                         NormalisableRange<float> (0.0f, 500.0f, 1.0f), 0.0f, hertz));

    for (size_t band = 0; band < ParamIDs::decay.size(); ++band)
        layout.add (std::make_unique<Float> (ParamIDs::decayShortNames[band], ParameterID { ParamIDs::decay[band], 1 }, ParamIDs::decayNames[band],
                                             logRange (0.1f, 20.0f, 0.01f), defaultDecay[band], seconds));

    // Added after the decays so earlier sessions and automation keep their order.
    layout.add (std::make_unique<Float> ("Living", ParameterID { ParamIDs::living, 1 }, "Living tail",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f, percent));
    layout.add (std::make_unique<Float> ("Movement", ParameterID { ParamIDs::movement, 1 }, "Movement",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 20.0f, percent));
    layout.add (std::make_unique<Float> ("Mvt rate", ParameterID { ParamIDs::movementRate, 1 }, "Movement rate",
                                         logRange (0.05f, 5.0f, 0.01f), 0.7f, hertz));

    // How the response plays: backwards, cut short, or fading in. 0 ms is off.
    const auto skewed = [] (float hi, float centre)
    {
        NormalisableRange<float> range (0.0f, hi, 1.0f);
        range.setSkewForCentre (centre);
        return range;
    };

    layout.add (std::make_unique<Bool> ("Reverse", ParameterID { ParamIDs::reverse, 1 }, "Reverse", false));
    layout.add (std::make_unique<Float> ("Gate", ParameterID { ParamIDs::gate, 1 }, "Gate",
                                         skewed (2000.0f, 250.0f), 0.0f, millis));
    layout.add (std::make_unique<Float> ("Attack", ParameterID { ParamIDs::attack, 1 }, "Attack",
                                         skewed (500.0f, 60.0f), 0.0f, millis));

    // The direct sound in the room: its own level (-60 dB removes it), delay and colour.
    layout.add (std::make_unique<Float> ("Dir lvl", ParameterID { ParamIDs::directLevel, 1 }, "Direct level",
                                         NormalisableRange<float> (-60.0f, 6.0f, 0.1f), 0.0f, decibels));
    layout.add (std::make_unique<Float> ("Dir dly", ParameterID { ParamIDs::directDelay, 1 }, "Direct delay",
                                         NormalisableRange<float> (0.0f, 50.0f, 0.1f), 0.0f, millis));
    layout.add (std::make_unique<Float> ("Dir col", ParameterID { ParamIDs::directColour, 1 }, "Direct colour",
                                         NormalisableRange<float> (-12.0f, 12.0f, 0.5f), 0.0f, decibels));

    // How much each input feeds the opposite side: 0 makes two separate reverbs.
    layout.add (std::make_unique<Float> ("X-feed", ParameterID { ParamIDs::crossFeed, 1 }, "Cross-feed",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, percent));

    // Where the listener sits and the sound plays from, across the room (the map
    // drags them). Both default to the centre, where earlier versions put them.
    layout.add (std::make_unique<Float> ("Listener", ParameterID { ParamIDs::listenerX, 1 }, "Listener position",
                                         NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, across));
    layout.add (std::make_unique<Float> ("Source", ParameterID { ParamIDs::sourceX, 1 }, "Source position",
                                         NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, across));

    // Low-CPU mode trades about 21 ms of latency, which the host makes up, for a
    // third of the convolution's cost. Changing latency mid-song is no use to
    // automate, so hosts don't offer it.
    layout.add (std::make_unique<Bool> ("Low CPU", ParameterID { ParamIDs::lowCpu, 1 }, "Low CPU", false,
                                        AudioParameterBoolAttributes().withAutomatable (false)));

    // How far the reverb spreads from where the sound is panned: 100 fills the
    // room as captured (how every earlier version played).
    layout.add (std::make_unique<Float> ("Cloud", ParameterID { ParamIDs::cloudSize, 1 }, "Cloud size",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, percent));

    // The scene to recall: automating it changes every setting and the space at once.
    // Off (0, how every earlier version played) leaves the settings alone.
    layout.add (std::make_unique<Int> ("Scene", ParameterID { ParamIDs::scene, 1 }, "Scene", 0, SceneIDs::maxScenes, 0,
        AudioParameterIntAttributes()
            .withStringFromValueFunction ([] (int v, int) { return v == 0 ? String ("Off") : "Scene " + String (v); })));

    // The wet EQ, flat by default (how every earlier version played). The first six bands'
    // frequency, gain and (bells') Q came first; the rest were added later, so they follow
    // every earlier parameter.
    for (size_t band = 0; band < 6; ++band)
    {
        const auto& flat = WetEqualiser::flat[band];
        const String name (ParamIDs::eqNames[band]), shortName (ParamIDs::eqShortNames[band]);

        layout.add (std::make_unique<Float> (shortName + " Hz", ParameterID { ParamIDs::eqFrequency[band], 1 }, name + " frequency",
                                             logRange (20.0f, 20000.0f, 1.0f), flat.frequencyHz, hertz));
        layout.add (std::make_unique<Float> (shortName + " dB", ParameterID { ParamIDs::eqGain[band], 1 }, name + " gain",
                                             NormalisableRange<float> (WetEqualiser::minGainDb, WetEqualiser::maxGainDb, 0.1f),
                                             flat.gainDb, decibels));

        if (WetEqualiser::shapeOf (band) == WetEqualiser::Shape::bell)
            layout.add (std::make_unique<Float> (shortName + " Q", ParameterID { ParamIDs::eqQ[band], 1 }, name + " Q",
                                                 logRange (WetEqualiser::minQ, WetEqualiser::maxQ, 0.01f), flat.q));
    }

    // One decay curve for both sides unless unlinked (linked is how every earlier
    // version played); unlinked, the decays above are the left side's and these the right's.
    layout.add (std::make_unique<Bool> ("Dcy link", ParameterID { ParamIDs::decayLink, 1 }, "Decay linked", true));

    for (size_t band = 0; band < ParamIDs::decayRight.size(); ++band)
        layout.add (std::make_unique<Float> (ParamIDs::decayRightShortNames[band], ParameterID { ParamIDs::decayRight[band], 1 }, ParamIDs::decayRightNames[band],
                                             logRange (0.1f, 20.0f, 0.01f), defaultDecay[band], seconds));

    // The rest of the EQ: the shelves' Q (heard once a shelf is made a bell), six more bands,
    // and every band's shape and on switch. A band off is flat, like a band at 0 dB, so the
    // defaults (the first six on, the rest off, every shape as it was) play as before.
    const auto eqQParameter = [&] (size_t band)
    {
        const String name (ParamIDs::eqNames[band]), shortName (ParamIDs::eqShortNames[band]);
        return std::make_unique<Float> (shortName + " Q", ParameterID { ParamIDs::eqQ[band], 1 }, name + " Q",
                                        logRange (WetEqualiser::minQ, WetEqualiser::maxQ, 0.01f), WetEqualiser::flat[band].q);
    };

    layout.add (eqQParameter (0));
    layout.add (eqQParameter (5));

    for (size_t band = 6; band < WetEqualiser::numBands; ++band)
    {
        const auto& flat = WetEqualiser::flat[band];
        const String name (ParamIDs::eqNames[band]), shortName (ParamIDs::eqShortNames[band]);

        layout.add (std::make_unique<Float> (shortName + " Hz", ParameterID { ParamIDs::eqFrequency[band], 1 }, name + " frequency",
                                             logRange (20.0f, 20000.0f, 1.0f), flat.frequencyHz, hertz));
        layout.add (std::make_unique<Float> (shortName + " dB", ParameterID { ParamIDs::eqGain[band], 1 }, name + " gain",
                                             NormalisableRange<float> (WetEqualiser::minGainDb, WetEqualiser::maxGainDb, 0.1f),
                                             flat.gainDb, decibels));
        layout.add (eqQParameter (band));
    }

    // A choice's name is cut to the room the host has ("High she"), which getValueForText reads back.
    const auto cutToFit = [] (const StringArray& names)
    {
        return AudioParameterChoiceAttributes().withStringFromValueFunction ([names] (int index, int maximumStringLength)
        {
            const auto& name = names[jlimit (0, names.size() - 1, index)];
            return maximumStringLength > 0 ? name.substring (0, maximumStringLength) : name;
        });
    };

    const StringArray shapeNames (ParamIDs::eqShapeNames.data(), static_cast<int> (ParamIDs::eqShapeNames.size()));

    for (size_t band = 0; band < WetEqualiser::numBands; ++band)
    {
        const String name (ParamIDs::eqNames[band]), shortName (ParamIDs::eqShortNames[band]);
        layout.add (std::make_unique<Choice> (shortName + " Sh", ParameterID { ParamIDs::eqShape[band], 1 }, name + " shape",
                                              shapeNames, static_cast<int> (WetEqualiser::shapeOf (band)), cutToFit (shapeNames)));
    }

    for (size_t band = 0; band < WetEqualiser::numBands; ++band)
    {
        const String name (ParamIDs::eqNames[band]), shortName (ParamIDs::eqShortNames[band]);
        layout.add (std::make_unique<Bool> (shortName + " On", ParameterID { ParamIDs::eqOn[band], 1 }, name + " on",
                                            ParamIDs::eqOnByDefault (band)));
    }

    // Bypass: only the dry sound, in time. It is the host's bypass switch too, so the
    // interface's button and the host's are one. Off is how every earlier version played.
    layout.add (std::make_unique<Bool> ("Bypass", ParameterID { ParamIDs::bypass, 1 }, "Bypass", false));

    // The note pre-delay sync plays. Its default, "Nearest 1/64", is how sync played before
    // note values: the pre-delay in ms rounded to the nearest 64th note.
    StringArray noteNames;

    for (const auto& note : tempoSync::notes)
        noteNames.add (note.name);

    const auto noteText = AudioParameterChoiceAttributes().withStringFromValueFunction ([noteNames] (int index, int maximumStringLength)
    {
        const auto i = jlimit (0, noteNames.size() - 1, index);
        const auto text = i == tempoSync::nearest64th && maximumStringLength > 0 && maximumStringLength < noteNames[i].length()
                              ? String ("~1/64")
                              : noteNames[i];
        return maximumStringLength > 0 ? text.substring (0, maximumStringLength) : text;
    });

    layout.add (std::make_unique<Choice> ("PD note", ParameterID { ParamIDs::predelayNote, 1 }, "Pre-delay note",
                                          noteNames, tempoSync::nearest64th, noteText));

    // An algorithm's character: how quickly its first echoes smear into a wash, and how
    // closely its echoes follow one another. Only algorithms hear them, and no session
    // saved before them chose one, so they change nothing that played before.
    layout.add (std::make_unique<Float> ("Diffuse", ParameterID { ParamIDs::diffusion, 1 }, "Diffusion",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 70.0f, percent));
    layout.add (std::make_unique<Float> ("Density", ParameterID { ParamIDs::density, 1 }, "Density",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f, percent));

    // The mic rig's live controls. Without a rig they do nothing, so no earlier session
    // changes; 0 (Close/Far) and 0 dB unmuted leave a rig as it was built.
    layout.add (std::make_unique<Float> ("Cls/Far", ParameterID { ParamIDs::closeFar, 1 }, "Close/Far",
                                         NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f, percent));

    for (size_t g = 0; g < ParamIDs::micGroupLevel.size(); ++g)
    {
        layout.add (std::make_unique<Float> (ParamIDs::micGroupLevelShortNames[g], ParameterID { ParamIDs::micGroupLevel[g], 1 },
                                             ParamIDs::micGroupLevelNames[g], NormalisableRange<float> (-60.0f, 12.0f, 0.1f), 0.0f, decibels));
        layout.add (std::make_unique<Bool> (ParamIDs::micGroupMuteShortNames[g], ParameterID { ParamIDs::micGroupMute[g], 1 },
                                            ParamIDs::micGroupMuteNames[g], false));
    }

    // Shimmer: pitched feedback inside the living tail. 0 % is off, which is how every
    // earlier session played; an octave up is the interval shimmer is known for.
    layout.add (std::make_unique<Float> ("Shimmer", ParameterID { ParamIDs::shimmer, 1 }, "Shimmer",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f, percent));

    StringArray intervalNames;

    for (const auto& interval : shimmerIntervals::all)
        intervalNames.add (interval.name);

    layout.add (std::make_unique<Choice> ("Shim int", ParameterID { ParamIDs::shimmerInterval, 1 }, "Shimmer interval",
                                          intervalNames, shimmerIntervals::octaveUp, cutToFit (intervalNames)));

    // Morph: from the chosen space to the morph space. 0 % is the chosen space alone, as
    // every earlier session played.
    layout.add (std::make_unique<Float> ("Morph", ParameterID { ParamIDs::morph, 1 }, "Morph",
                                         NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, percent));

    // Mic group moves, for automation. 0 is where the Mics window put the group, which is
    // how every earlier session played.
    // Plain signed numbers, so a value a host shows reads back as itself.
    const auto metres = AudioParameterFloatAttributes().withLabel ("m");
    const auto degrees = AudioParameterFloatAttributes().withLabel (String (CharPointer_UTF8 ("\xc2\xb0")));

    for (size_t g = 0; g < ParamIDs::micGroupAcross.size(); ++g)
    {
        layout.add (std::make_unique<Float> (ParamIDs::micGroupAcrossShortNames[g], ParameterID { ParamIDs::micGroupAcross[g], 1 },
                                             ParamIDs::micGroupAcrossNames[g],
                                             NormalisableRange<float> (-ParamIDs::micMoveAcrossMetres, ParamIDs::micMoveAcrossMetres, 0.01f),
                                             0.0f, metres));
        layout.add (std::make_unique<Float> (ParamIDs::micGroupAlongShortNames[g], ParameterID { ParamIDs::micGroupAlong[g], 1 },
                                             ParamIDs::micGroupAlongNames[g],
                                             NormalisableRange<float> (-ParamIDs::micMoveAlongMetres, ParamIDs::micMoveAlongMetres, 0.01f),
                                             0.0f, metres));
        layout.add (std::make_unique<Float> (ParamIDs::micGroupTurnShortNames[g], ParameterID { ParamIDs::micGroupTurn[g], 1 },
                                             ParamIDs::micGroupTurnNames[g], NormalisableRange<float> (-180.0f, 180.0f, 0.1f), 0.0f, degrees));
    }

    // Ducking follows the input until told to follow the sidechain, as it always did.
    layout.add (std::make_unique<Bool> ("Duck SC", ParameterID { ParamIDs::duckSidechain, 2 }, "Ducking from sidechain", false));

    // 250 ms is how it always came back.
    layout.add (std::make_unique<Float> ("Duck ret", ParameterID { ParamIDs::duckReturn, 3 }, "Ducking return",
                                         logRange (50.0f, 2000.0f, 1.0f), 250.0f, millis));

    // Off is how spaces always played: brought to one energy, not one loudness.
    layout.add (std::make_unique<Bool> ("LvlMatch", ParameterID { ParamIDs::levelMatch, 4 }, "Level match", false));

    // 0 % turns the whole reverb down, which is all ducking used to do.
    layout.add (std::make_unique<Float> ("Duck foc", ParameterID { ParamIDs::duckFocus, 5 }, "Ducking focus",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f, percent));

    // The same notes as the pre-delay's, but the first is Gate's own milliseconds.
    auto gateNames = noteNames;
    gateNames.set (0, "In ms");
    layout.add (std::make_unique<Choice> ("GateNote", ParameterID { ParamIDs::gateNote, 6 }, "Gate note", gateNames, 0));

    layout.add (std::make_unique<Float> ("De-ess", ParameterID { ParamIDs::deEss, 7 }, "De-ess",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f, percent));

    layout.add (std::make_unique<Float> ("Echo", ParameterID { ParamIDs::echo, 8 }, "Echo",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f, percent));
    layout.add (std::make_unique<Float> ("EchoTime", ParameterID { ParamIDs::echoTime, 9 }, "Echo time",
                                         logRange (30.0f, 2000.0f, 1.0f), 375.0f, millis));

    // Silent until Echo is turned up, so it can start on the note echoes are most used at.
    layout.add (std::make_unique<Choice> ("EchoNote", ParameterID { ParamIDs::echoNote, 10 }, "Echo note", gateNames,
                                          gateNames.indexOf ("1/8D")));

    layout.add (std::make_unique<Float> ("Drive", ParameterID { ParamIDs::drive, 11 }, "Drive",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f, percent));

    // Off, Morph moves the whole room, which is all it used to do.
    layout.add (std::make_unique<Bool> ("MrphTail", ParameterID { ParamIDs::morphTail, 12 }, "Morph the tail only", false));

    // Off, the sound goes in as it is, which is how it always did.
    const StringArray thingNames (playedThrough::names.data(), static_cast<int> (playedThrough::names.size()));
    layout.add (std::make_unique<Choice> ("Through", ParameterID { ParamIDs::through, 13 }, "Through", thingNames, 0, cutToFit (thingNames)));
    layout.add (std::make_unique<Float> ("Thr amt", ParameterID { ParamIDs::throughAmount, 14 }, "Through amount",
                                         NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, percent));

    return inFolders (std::move (layout.all));
}

} // namespace drenched
