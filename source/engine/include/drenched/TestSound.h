#pragma once

#include "drenched/Realtime.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace drenched
{

/** Plays a short dry recording into the reverb's input, so a space can be heard while
    nothing else plays.

    The audio thread calls process() and nothing else; it never allocates, frees or waits.
    Everything else is for other threads: a recording is handed over by pointer and kept
    until the audio thread has let go of it. */
class TestSound
{
public:
    /** Mono samples at the rate prepare() was given. */
    using Recording = std::shared_ptr<const std::vector<float>>;

    /** As a gap: play the recording once. */
    static constexpr double once = -1.0;

    /** How long a sound that is stopped, or gives way to another, takes to fade out. */
    static constexpr double fadeSeconds = 0.01;

    /** Before playback; forgets what was playing. Must not overlap process(). */
    void prepare (double sampleRate);

    /** Plays the recording from its start, fading out one that is playing. With a gap (0
        seconds or more) it plays again and again, that long after each end. An empty
        recording is a stop(). */
    void start (Recording recording, double gapSeconds = once);

    /** Fades out what is playing. */
    void stop();

    /** From start() until the recording has played to its end, or stop(). */
    bool isPlaying() const;

    /** Adds the sound to every one of the channels; whether there was any to add. */
    bool process (float* const* channels, std::size_t numChannels, std::size_t numSamples) noexcept DRENCHED_NONBLOCKING;

private:
    struct Take
    {
        Recording recording; // null: silence
        std::size_t gap = 0; // samples
        bool repeats = false;
        std::uint32_t number = 0; // counts every start() and stop()
    };

    void ask (Recording recording, double gapSeconds);

    // Guarded by the mutex, which the audio thread never takes.
    mutable std::mutex mutex;
    std::vector<std::unique_ptr<const Take>> takes; // those the audio thread may still read, the newest last
    std::uint32_t asked = 0;
    double rate = 48000.0;

    // Between the threads.
    std::atomic<const Take*> wanted { nullptr };
    std::atomic<std::uint32_t> adopted { 0 }; // the take the audio thread has moved on to
    std::atomic<std::uint32_t> leaving { 0 }; // the one it is fading out, if any
    std::atomic<std::uint32_t> ended { 0 };   // the last one that played to its end

    // The audio thread's own.
    const Take* playing = nullptr;
    const Take* fading = nullptr;
    std::size_t position = 0, fadingPosition = 0, fadeLeft = 0, fadeLength = 480;
};

} // namespace drenched
