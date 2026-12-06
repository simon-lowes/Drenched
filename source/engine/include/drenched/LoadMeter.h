#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace drenched
{

/** How much of each block's time the audio thread spends in Drenched, for the
    interface's CPU readout. The audio thread times each block and counts it into
    a histogram of the deadline (0 .. 200%); every half second of audio it
    publishes the mean and the worst block in a thousand over about the last ten
    seconds, and every block that ran past its deadline counts as an overrun.

    The audio thread calls beginBlock() and endBlock() and nothing else; any
    other thread reads with read(). No allocation, no locks: the histogram is the
    audio thread's alone and the published figures are atomics. */
class LoadMeter
{
public:
    /** Before playback, off the audio thread. */
    void prepare (double sampleRate) noexcept;

    /** While a host renders offline the meter neither times nor counts, and says so. */
    void setNonRealtime (bool offline) noexcept { paused.store (offline, std::memory_order_relaxed); }

    void beginBlock() noexcept;
    void endBlock (int numSamples) noexcept;

    /** Counts a block that took busySeconds, as endBlock() does with its own timing. */
    void count (int numSamples, double busySeconds) noexcept;

    struct Snapshot
    {
        float meanPercent = 0.0f;   // of the deadline, over about the last ten seconds
        float worstPercent = 0.0f;  // the worst block in a thousand over the same time
        std::uint32_t overruns = 0; // blocks past their deadline since prepare(), never falls
        bool paused = false;        // a host is rendering offline
        bool valid = false;         // there is something to show yet
    };

    Snapshot read() const noexcept;

    static constexpr int buckets = 128;               // 0 .. 200% of the deadline
    static constexpr double windowSeconds = 5.0;      // two windows: about the last ten seconds
    static constexpr double publishSeconds = 0.5;

    /** The worst block in a thousand from a histogram, as the upper edge of its bucket. */
    static float worstOf (const std::array<std::uint64_t, buckets>& counts) noexcept;

private:
    void publish() noexcept;

    double rate = 48000.0;
    std::chrono::steady_clock::time_point started {};
    bool timing = false;

    // The audio thread's own.
    std::array<std::array<std::uint64_t, buckets>, 2> windows {};
    std::array<double, 2> busySeconds {}, audioSeconds {};
    int current = 0;
    double sincePublish = 0.0;

    std::atomic<float> mean { 0.0f }, worst { 0.0f };
    std::atomic<std::uint32_t> overruns { 0 };
    std::atomic<bool> paused { false }, published { false };
};

} // namespace drenched
