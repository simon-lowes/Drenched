#pragma once

#include "drenched/Glide.h"
#include "drenched/SpeakerLayout.h"
#include "drenched/Svf.h"

#include <array>
#include <cstddef>

namespace drenched
{

/** Ducking that turns the reverberation down only where the sound it follows is,
    so a voice is left clear while the rest of the tail plays on.

    What it follows is heard in seven bands. The band it is loudest in is turned down as
    far as ordinary ducking would turn everything down; a quieter band less, and one far
    below the loudest not at all. The turning down is done by filters whose gains move,
    so at 0 dB the reverberation passes through exactly as it was.

    Everything here is real-time safe, and plays the same whatever lengths it is given. */
class FocusedDucker
{
public:
    static constexpr std::size_t numBands = 7; // a low shelf, five bells and a high shelf

    void prepare (double newSampleRate) noexcept;

    /** Forgets everything heard, with nothing turned down. */
    void reset() noexcept;

    /** How slowly the reverberation comes back, as one-pole coefficients per sample. */
    void setBallistics (float attack, float release) noexcept { attackCoef = attack; releaseCoef = release; }

    /** Turns `wet` down in place, by up to `depthDb` (0 or more; 0 is off).

        `levels` is how loud the sound being followed is at each sample, and `keyA` and
        `keyB` are the sound itself, on two channels so that sides out of phase can't hide
        each other (`keyB` may be null). */
    void process (const float* levels, const float* keyA, const float* keyB, float depthDb,
                  float* const* wet, const std::array<bool, maxChannels>& isWet, std::size_t numChannels, std::size_t numSamples) noexcept;

    /** How far a band is turned down now, in dB (0 or less). */
    float gainDb (std::size_t band) const noexcept { return gains[band]; }

    /** How much of ordinary ducking's depth a sound as loud as `envelope` asks for, 0 to 1. */
    static float amountFor (float envelope) noexcept;

private:
    static constexpr std::size_t numKeys = 2;

    void listen (const float* levels, const float* const* keys, std::size_t from, std::size_t n) noexcept;
    void moveGains (float depthDb) noexcept;

    double sampleRate = 48000.0;
    float attackCoef = 0.0f, releaseCoef = 0.0f, glideCoef = 0.0f;

    using Stages = std::array<Svf, 2>;
    std::array<std::array<Stages, numBands>, numKeys> ears {};
    std::array<float, numBands> envelopes {};
    float envelope = 0.0f;

    std::array<float, numBands> gains {}; // in dB, as heard
    std::array<std::array<Svf, numBands>, maxChannels> filters {};
    std::size_t untilMove = 0; // samples left before the gains move again
    bool awake = false;
};

} // namespace drenched
