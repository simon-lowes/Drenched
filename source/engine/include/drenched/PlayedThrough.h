#pragma once

#include "drenched/Realtime.h"
#include "drenched/Svf.h"

#include <array>
#include <cstddef>

namespace drenched
{

/** Plays a sound through something small, old or in the way before the room hears it: down
    a telephone, out of a kitchen radio, from behind a closed door.

    Each thing is a set of filters, and for a loudspeaker worked hard a soft curve between
    them, which follows the sound's own level so that a quiet track is bent as much as a loud
    one. They are worked out from what such things do (how big a loudspeaker is, how a wall
    gives), not recorded from one.

    `amount` runs from the sound as it was to the thing as it is: the edges of what gets
    through close in, so a radio on a table can open out into the whole score, and a door
    can swing shut. Changing the thing crossfades from one to the other, and so does turning
    it to nothing and up again.

    A stereo sound comes out of one small loudspeaker in the middle, as far as the thing is
    one. In surround each channel keeps its own, and in an Ambisonic field every sound stays
    where it was.

    Everything here is real-time safe, and plays the same whatever lengths it is given. The
    curve delays the sound by half a sample (a field not at all); nothing else is delayed. */
class PlayedThrough
{
public:
    /** What the sound comes through. Sessions and a host's automation know a thing by its
        place here: never move one, and never add one (it would move all the others in a
        host's automation, which counts from 0 to the last). */
    enum class Thing
    {
        nothing,
        telephone, mobilePhone, intercom, walkieTalkie, pocketRadio, valveRadio,
        television, laptop, headphones, answeringMachine, gramophone, carRadio,
        jukebox, guitarAmplifier, megaphone, stationLoudspeaker, cabinLoudspeaker, oldCinema,
        door, window, wall, ceiling, parkedCar, water
    };

    static constexpr std::size_t numThings = 25; // with nothing

    /** Where the sound stops getting through: 12 dB an octave, or 24 with a second Q. */
    struct Edge
    {
        float hz = 0.0f; // 0: it doesn't
        float q = 0.0f, secondQ = 0.0f;
    };

    enum class Shape { bell, lowShelf, highShelf };

    /** Something that rings, or doesn't let through as much as the rest. */
    struct Part
    {
        Shape shape = Shape::bell;
        float hz = 1000.0f, db = 0.0f, q = 1.0f;
    };

    static constexpr std::size_t maxParts = 7;

    struct Recipe
    {
        Edge low, high;
        std::array<Part, maxParts> parts {};
        float grit = 0.0f;   // how far the sound's peaks are pushed into the curve; 0 is none
        float lean = 0.0f;   // how much more one side of the wave is bent than the other
        float even = 0.0f;   // 0 .. 1: how far loud and quiet are brought together
        float width = 1.0f;  // how much is left of how wide a stereo sound is
        float gainDb = 0.0f; // after all of it, to come out about as loud as it went in
    };

    static const Recipe& recipeFor (Thing thing) noexcept;

    static constexpr std::size_t maxChannels = 16;

    /** `isField`: the channels are an Ambisonic field, the sound from all round first. */
    void prepare (double newSampleRate, bool isField = false) noexcept;

    /** Forgets the sound so far. The next one starts through the thing asked for, at once. */
    void reset() noexcept DRENCHED_NONBLOCKING;

    /** Works on the channels in place, by `amount` (0 leaves them exactly as they are .. 1). */
    void process (float* const* channels, std::size_t numChannels, Thing thing, float amount,
                  std::size_t numSamples) noexcept DRENCHED_NONBLOCKING;

private:
    static constexpr std::size_t step = 32; // samples from one move of the settings to the next (glide::block)
    static constexpr std::size_t maxFilters = maxParts + 4;

    using Buffer = std::array<std::array<float, step>, maxChannels>;

    /** What changes with the amount besides the filters. */
    struct Settings
    {
        float grit = 0.0f, lean = 0.0f, even = 0.0f;
        float width = 1.0f, gain = 1.0f;
    };

    /** One thing, playing. Two run side by side while one gives way to the other. */
    struct Chain
    {
        struct Bend
        {
            double sound = 0.0;                // the last sample, against how loud the sound was around it
            double last = 0.0, lastArea = 0.0; // where that went into the curve, and the area under the curve there
            double top = 0.0;                  // the filter that puts back the top the curve's averaging takes away
        };

        void start (Thing newThing, float newAmount, double rate) noexcept;
        void clear() noexcept;
        void move (float wanted, float coef) noexcept;
        void design (std::size_t ramp) noexcept;
        void run (Buffer& x, std::size_t numChannels, std::size_t at, std::size_t n) noexcept;
        void bend (Buffer& x, std::size_t numChannels, std::size_t at, std::size_t n) noexcept;
        void bendField (Buffer& x, std::size_t numChannels, std::size_t at, std::size_t n) noexcept;
        void follow (const Buffer& x, std::size_t numChannels, std::size_t n) noexcept;
        Settings settingsFor (float a) const noexcept;

        Thing thing = Thing::nothing;
        const Recipe* recipe = nullptr;
        double sampleRate = 48000.0;
        bool field = false;
        float amount = 0.0f; // gliding
        Settings from, to;   // over the step being played
        float evenFrom = 1.0f, evenTo = 1.0f;
        float attack = 0.0f, release = 0.0f, level = 0.0f; // follows the peaks of what goes into the curve
        std::array<float, step> peaks {};                  // how loud the sound is around each sample
        std::array<std::array<Svf, maxFilters>, maxChannels> filters {};
        std::array<bool, maxFilters> used {};
        std::array<Bend, maxChannels> bends {};
    };

    void move (Thing thing, float amount) noexcept;

    /** The first sample from `from` on that isn't silent, or `to`. */
    static std::size_t soundsAgain (const float* const* channels, std::size_t numChannels, std::size_t from, std::size_t to) noexcept;

    double sampleRate = 48000.0;
    float coef = 0.0f;
    std::array<Chain, 2> chains {};
    std::size_t playing = 0;            // which of them
    std::size_t fadeLength = 1920, faded = 0;
    std::size_t at = 0;                 // how far into the step being played
    std::size_t silentFor = 0, restAfter = 48000;
    bool fading = false;                // from chains[playing] to the other
    bool fresh = true;                  // nothing heard yet: no need to fade
    bool stepSilent = true;             // the step being played, so far
    Buffer first {}, second {};
};

} // namespace drenched
