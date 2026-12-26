#pragma once

#include "drenched/ImpulseResponseSynth.h"
#include "drenched/LivingTail.h"

#include <memory>
#include <vector>

namespace drenched
{

/** What one kernel plays: the response it convolves (for surround outputs, the stereo
    response its speakers are spread from) and the living tail beside it. */
struct PlayedRoom
{
    std::shared_ptr<const ImpulseResponseSet> convolved;
    LivingTailDesign tail;
    float living = 0.0f; // the living tail's level
    float gain = 1.0f;   // the room's level among those it plays with

    // Where a kernel in two parts splits (see ReverbKernel), 0 for one whole, and the level
    // of each part, as ReverbControls::earlyLevel and lateLevel.
    double splitSeconds = 0.0;
    float early = 1.0f, late = 1.0f;
};

/** How rooms that play together answer a click: the sum of all they play, up to
    playedSeconds of it. A living tail that moves never answers twice alike, so with one
    there are a few answers, spread over a turn of its movement (movement 0 .. 1, see
    LivingTail::setMovement); otherwise there is one, and none without a response to play.
    Allocates and runs the living tails for as long as they ring: any thread but the audio
    thread. */
std::vector<ImpulseResponseSet> playedTogether (const std::vector<PlayedRoom>& rooms, float movement = 0.0f, float movementRateHz = 0.7f);

inline constexpr double playedSeconds = 10.0;

} // namespace drenched
