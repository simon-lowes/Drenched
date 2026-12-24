#pragma once

#include "drenched/ImpulseResponseSynth.h"

namespace drenched
{

/** How loud a response plays music next to the music itself, in dB. Every space has the
    same energy, so noise as strong at every frequency plays equally loud through each.
    Music is strongest low down and falls away above, so a room that keeps its bass plays
    it much louder than a bright one does. The response is weighted like a mix as it is
    heard: falling above 200 Hz, without what lies under hearing, and mostly in the middle,
    so a room that sends both inputs the same way adds them up.
    Any thread but the audio thread. */
double musicLevelDb (const ImpulseResponseSet& responses);

/** The gain that brings a response to the level every space is matched to, 0 dB: music
    comes back from the room about as loud as it went in, so Mix changes how wet a sound is
    more than how loud. 1 for a silent response, and never more than 18 dB either way. */
float levelMatchGain (const ImpulseResponseSet& responses);

} // namespace drenched
