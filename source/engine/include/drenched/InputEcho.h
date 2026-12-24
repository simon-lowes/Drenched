#pragma once

#include <cstddef>
#include <vector>

namespace drenched
{

/** Repeats what goes into the reverberation, as a delay in front of a reverb does: each
    repeat comes a set time after the last, quieter and a little darker, and the room rings
    with all of them.

    The sound itself always passes straight through. With no echo asked for (and none still
    fading out) it is left exactly as it was; the line goes on listening, so an echo turned
    up repeats what has just been played. The time glides through small moves and crossfades
    through big ones, so it never clicks.

    process() and reset() are real-time safe. prepare() allocates. */
class InputEcho
{
public:
    static constexpr double shortestSeconds = 0.005, longestSeconds = 2.0;

    /** How much of each repeat the next one keeps with the amount all the way up. Below
        one, and the filters only take away, so the repeats always die out. */
    static constexpr float mostKept = 0.8f;

    void prepare (double newSampleRate);

    /** Forgets everything heard. The next process() starts at the time and amount given. */
    void reset() noexcept;

    /** Adds the repeats to both sides in place. `amount` runs from 0 (off) to 1. */
    void process (float* left, float* right, float amount, float timeMs, std::size_t numSamples) noexcept;

    /** How long the repeats go on after the sound that made them, until they are 80 dB
        down: 0 with no echo. */
    double ringSeconds() const noexcept;

private:
    struct Side
    {
        std::vector<float> line;
        float dark = 0.0f, bass = 0.0f; // the loop's filters
    };

    float read (const std::vector<float>& line, float delay) const noexcept;
    float repeat (Side& side) noexcept;

    double sampleRate = 48000.0;
    Side sides[2];
    std::size_t mask = 0, write = 0;

    float kept = 0.0f, keptTarget = 0.0f, keptCoef = 0.0f;
    float delay = 0.0f, delayCoef = 0.0f, jump = 0.0f; // samples; a bigger move than `jump` crossfades
    float fadeFrom = 0.0f;
    std::size_t fade = 0, fadeLength = 1;
    float darkCoef = 0.0f, bassCoef = 0.0f;
    bool first = true;
};

} // namespace drenched
