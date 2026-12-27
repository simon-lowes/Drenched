#pragma once

#include "Parameters.h"

#include <array>
#include <cstddef>

namespace drenched
{

/** A page of up to eight parameters for a controller's eight knobs. CLAP hosts that take them
    (its "remote controls") lay them out as they are, so a controller plays Drenched without
    being mapped by hand. */
struct KnobPage
{
    const char* section;
    const char* name;
    std::array<const char*, 8> knobs {};
};

/** Two bands of the wet EQ. */
constexpr KnobPage eqKnobs (const char* name, std::size_t first)
{
    using namespace ParamIDs;
    const auto second = first + 1;
    return { "EQ", name, { eqFrequency[first], eqGain[first], eqQ[first], eqOn[first],
                           eqFrequency[second], eqGain[second], eqQ[second], eqOn[second] } };
}

/** Every page, the most used first. A host's project remembers which one was open by its place
    here, so a new page goes last. */
inline constexpr std::array<KnobPage, 17> knobPages { {
    { "Main", "Main", { ParamIDs::mix, ParamIDs::predelay, ParamIDs::size, ParamIDs::brightness,
                        ParamIDs::earlyLate, ParamIDs::distance, ParamIDs::freeze, ParamIDs::output } },
    { "Decay", "Decay", ParamIDs::decay },
    { "Decay", "Right decay", ParamIDs::decayRight },
    { "Tail", "Tail", { ParamIDs::living, ParamIDs::movement, ParamIDs::movementRate, ParamIDs::shimmer,
                        ParamIDs::morph, ParamIDs::diffusion, ParamIDs::density, ParamIDs::crossover } },
    { "Tail", "Envelope and direct", { ParamIDs::reverse, ParamIDs::gate, ParamIDs::attack,
                                       ParamIDs::directLevel, ParamIDs::directDelay, ParamIDs::directColour } },
    { "Output", "Stereo", { ParamIDs::width, ParamIDs::crossFeed, ParamIDs::cloudSize, ParamIDs::monoBelow,
                            ParamIDs::listenerX, ParamIDs::sourceX, ParamIDs::decayLink } },
    { "Output", "Tone and ducking", { ParamIDs::wetLowCut, ParamIDs::wetHighCut, ParamIDs::ducking,
                                      ParamIDs::duckReturn, ParamIDs::duckFocus, ParamIDs::duckSidechain } },
    { "Output", "Into the reverb", { ParamIDs::deEss, ParamIDs::drive, ParamIDs::echo, ParamIDs::echoTime, ParamIDs::echoNote,
                                     ParamIDs::through, ParamIDs::throughAmount } },
    eqKnobs ("EQ bands 1 and 2", 0),
    eqKnobs ("EQ bands 3 and 4", 2),
    eqKnobs ("EQ bands 5 and 6", 4),
    eqKnobs ("EQ bands 7 and 8", 6),
    eqKnobs ("EQ bands 9 and 10", 8),
    eqKnobs ("EQ bands 11 and 12", 10),
    { "Mics", "Mic groups", { ParamIDs::micGroupLevel[0], ParamIDs::micGroupLevel[1], ParamIDs::micGroupLevel[2], ParamIDs::micGroupLevel[3],
                              ParamIDs::micGroupMute[0], ParamIDs::micGroupMute[1], ParamIDs::micGroupMute[2], ParamIDs::micGroupMute[3] } },
    { "Mics", "Mic groups 1 and 2", { ParamIDs::micGroupAcross[0], ParamIDs::micGroupAlong[0], ParamIDs::micGroupTurn[0],
                                      ParamIDs::micGroupAcross[1], ParamIDs::micGroupAlong[1], ParamIDs::micGroupTurn[1], ParamIDs::closeFar } },
    { "Mics", "Mic groups 3 and 4", { ParamIDs::micGroupAcross[2], ParamIDs::micGroupAlong[2], ParamIDs::micGroupTurn[2],
                                      ParamIDs::micGroupAcross[3], ParamIDs::micGroupAlong[3], ParamIDs::micGroupTurn[3] } } } };

} // namespace drenched
