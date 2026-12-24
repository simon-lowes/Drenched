#pragma once

#include "drenched/Svf.h"

#include <array>
#include <cstddef>

namespace drenched
{

/** Turns down the sharpest moments of what goes into the reverberation, the "s" and "t" of
    a voice or the edge of a cymbal, which would otherwise ring on as a hiss.

    It hears a moment as sharp when most of its sound is high up, however loud it is, so
    there is no level to set. A shelf then turns the top down for as long as that lasts;
    between those moments sound passes through exactly as it was. Both sides move
    together, so nothing shifts across the room.

    Everything here is real-time safe, adds no delay, and plays the same whatever lengths
    it is given. */
class DeEsser
{
public:
    /** How far the top is turned down at the most, in dB. */
    static constexpr float deepestDb = 20.0f;

    void prepare (double newSampleRate) noexcept;

    /** Forgets everything heard, with nothing turned down. */
    void reset() noexcept;

    /** Works on both sides in place, by `amount` (0 is off .. 1). */
    void process (float* left, float* right, float amount, std::size_t numSamples) noexcept;

    /** How far the top is turned down now, in dB (0 or less). */
    float gainDb() const noexcept { return gain; }

private:
    void listen (const float* left, const float* right, std::size_t numSamples) noexcept;
    void moveGain (float amount) noexcept;

    struct Side
    {
        std::array<Svf, 2> high; // what is heard as sharp
        Svf low;                 // what it is compared with
        Svf shelf;               // what is played
    };

    double sampleRate = 48000.0;
    float highAttack = 0.0f, highRelease = 0.0f, lowAttack = 0.0f, lowRelease = 0.0f; // per sample
    float down = 0.0f, up = 0.0f;                                                     // per move of the gain

    std::array<Side, 2> sides {};
    float highPower = 0.0f, lowPower = 0.0f;
    float gain = 0.0f;
    std::size_t untilMove = 0; // samples left before the gain moves again
    bool awake = false;
};

} // namespace drenched
