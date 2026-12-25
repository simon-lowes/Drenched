#pragma once

#include "drenched/ImpulseResponseSynth.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace drenched
{

/** How a recording ends, in each octave band (63 Hz .. 8 kHz). Every recording has some hiss,
    and a room that dies away sinks into it, the high bands first and often long before the
    recording stops. This is where, and how the room was dying away there: what letDieAway()
    needs to carry on as the room did. Measured once, when the recording loads. */
struct RecordedEnd
{
    struct Band
    {
        float leavesAt = 0.0f;     // seconds after the direct sound: how long the recording is good
        float decaySeconds = 1.0f; // the RT60 it dies away with there
        float room = 1.0f;         // the part of its power there that is the room: the rest is hiss
    };

    std::array<Band, 8> bands {};

    /** False when the recording is too short, or too noisy, to tell. */
    bool known = false;

    /** Whether a room is heard to stop where its recording is cut at its hiss. Not a clean
        recording's, 60 dB down before anything spoils it, nor a gated one's, which is over. */
    bool audible = false;

    /** Whether the last of it is an echo that came after the rest had sunk or died away. It would
        be lost if the recording were left any sooner. */
    bool echo = false;

    /** For the noise letDieAway() makes, so each recording has its own. */
    std::uint64_t seed = 0;

    /** How long letDieAway() plays the recording, in seconds after the direct sound. */
    double playsUntil() const noexcept;

    /** Leaves the recording early enough to play it from a copy that ends `seconds` after the
        direct sound, the last `fadedOver` of them faded out. */
    void keepWithin (double seconds, double fadedOver) noexcept;
};

/** Measures how a recording ends. `recording` starts `lead` samples before the direct sound and
    runs to the end of the file, hiss and all; without this it would be cut after `used` samples.
    `decaySeconds` are its measured RT60s (measureDecay()).

    `goodFor`, when it is known, says for how many seconds after the direct sound the recording
    is a room's own (infinity: to its end). Without it, a recording that ends in silence or in a
    fade while the room is still loud is taken to end there on purpose, as a gated reverb
    does, since nothing in the sound tells that from a room faded out too soon. Allocates;
    never on the audio thread. */
RecordedEnd measureRecordedEnd (const ImpulseResponseSet& recording, std::size_t used, double lead,
                                const std::array<float, 8>& decaySeconds, std::optional<double> goodFor = std::nullopt);

/** What a recording is asked to become as it dies away. */
struct EndShape
{
    std::array<std::array<double, 8>, 4> tilt {};         // per path and band, log10 of the gain change per second
    std::array<std::array<double, 8>, 4> decaySeconds {}; // per path and band, the RT60 once the recording is left
    std::array<double, 8> offset {};                      // per band, log10 of a fixed gain
    double scale = 1.0;                                   // the recording plays this much slower (Size)
    double lead = 0.0;                                    // samples before the direct sound
    std::uint64_t part = 0;                               // which four of a recording's channels these are
};

/** Tilts a recording's decay and lets it die away to nothing. Each band plays the recording
    for as long as that is good (see RecordedEnd), then hands over within 50 ms to noise, which a
    room's late sound is: at the level the recording had there, bin by bin, as alike between its
    paths as they were in that band, and dying away at the RT60 asked for. So a noisy recording
    neither stops short nor hisses, and a longer decay lasts. Paths that are the same stay
    the same, and silent ones stay silent.

    It ends where what is left is 80 dB down, or after 30 seconds. The noise is seeded per
    path and moment, not per request, so a small edit changes the sound smoothly. Allocates;
    never on the audio thread. */
ImpulseResponseSet letDieAway (const ImpulseResponseSet& recording, const RecordedEnd& ending, const EndShape& shape);

} // namespace drenched
