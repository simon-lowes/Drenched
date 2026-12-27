#pragma once

#include <array>
#include <cstddef>

namespace drenched
{

/** Warmth and grit for what goes into the reverberation, as from a tape machine or a chamber's
    amplifier worked hard: its peaks are rounded off, which adds overtones and evens out how
    loud it is, so the room rings with a thicker sound.

    A sound of an ordinary level keeps its loudness however far this is turned up; quieter
    sounds come up and louder ones down. Overtones too high for the sample rate would fold
    back as false notes, so the curve is averaged between samples rather than read at them,
    and the top that averaging takes away is put back.

    Everything here is real-time safe, delays the sound by half a sample, and plays the same
    whatever lengths it is given. */
class InputDrive
{
public:
    void prepare (double newSampleRate) noexcept;

    /** Forgets the sound so far, and starts from off. */
    void reset() noexcept;

    /** Works on both sides in place, by `amount` (0 is off, and leaves them exactly as they are .. 1). */
    void process (float* left, float* right, float amount, std::size_t numSamples) noexcept;

private:
    /** How the curve is set: how far the sound is pushed into it, and how much of what comes out is heard. */
    struct Curve
    {
        double in = 1.0, share = 0.0;
    };

    static Curve curveFor (float amount) noexcept;
    void move (float amount) noexcept;

    struct Side
    {
        double sound = 0.0;                // the last sample
        double last = 0.0, lastArea = 0.0; // where that went into the curve, and the area under the curve there
        double top = 0.0;                  // the filter that puts the top back
    };

    std::array<Side, 2> sides {};
    float coef = 0.0f; // per move
    float now = 0.0f;  // the amount, gliding
    Curve curve, step; // where the curve is, and how far it goes in a sample
    std::size_t untilMove = 0;
    bool awake = false;
};

} // namespace drenched
