#pragma once

#include "drenched/ImpulseResponseSynth.h"

#include <span>
#include <vector>

namespace drenched
{

/** A frequency at which a reverb's tail rings on over its neighbours, and the bell that
    brings it back among them. */
struct Ringing
{
    double hertz = 0.0;
    double excessDb = 0.0; // how far it stands over the tail around it
    double cutDb = 0.0;    // the bell's gain, below 0
    double q = 0.0;
};

/** The frequencies that ring most in a reverb's tail, strongest first and at most `most`,
    none within reach of another's bell. It is given one answer of the reverb to a click, or
    several where no two are alike (see playedTogether), which are judged as one tail.

    Any tail's spectrum is uneven by chance, the more so the shorter it is, so a frequency is
    only named if it stands further over those around it (a third of an octave either side)
    than chance makes likely; a smooth reverb gives none. Neither does a steady noise or hum
    that a recording ends in, as long as the recording goes on for 20 dB before it is
    reached. Allocates and runs over the whole response: call it away from the audio thread. */
std::vector<Ringing> findRinging (std::span<const ImpulseResponseSet> answers, std::size_t most = 4);

inline std::vector<Ringing> findRinging (const ImpulseResponseSet& responses, std::size_t most = 4)
{
    return findRinging (std::span (&responses, 1), most);
}

} // namespace drenched
