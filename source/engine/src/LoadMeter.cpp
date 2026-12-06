#include <drenched/LoadMeter.h>

#include <algorithm>
#include <cmath>

namespace drenched
{

void LoadMeter::prepare (double sampleRate) noexcept
{
    rate = sampleRate > 0.0 && std::isfinite (sampleRate) ? sampleRate : 48000.0;

    for (auto& w : windows)
        w.fill (0);

    busySeconds = {};
    audioSeconds = {};
    current = 0;
    sincePublish = 0.0;
    timing = false;
    mean.store (0.0f, std::memory_order_relaxed);
    worst.store (0.0f, std::memory_order_relaxed);
    overruns.store (0, std::memory_order_relaxed);
    published.store (false, std::memory_order_relaxed);
}

void LoadMeter::beginBlock() noexcept
{
    timing = ! paused.load (std::memory_order_relaxed);

    if (timing)
        started = std::chrono::steady_clock::now();
}

void LoadMeter::endBlock (int numSamples) noexcept
{
    if (! timing || numSamples <= 0)
        return;

    timing = false;
    count (numSamples, std::chrono::duration<double> (std::chrono::steady_clock::now() - started).count());
}

void LoadMeter::count (int numSamples, double busy) noexcept
{
    if (numSamples <= 0 || ! std::isfinite (busy) || paused.load (std::memory_order_relaxed))
        return;

    const auto deadline = static_cast<double> (numSamples) / rate;
    const auto load = busy / deadline;

    if (load > 1.0)
        overruns.fetch_add (1, std::memory_order_relaxed);

    const auto bucket = std::clamp (static_cast<int> (load * 0.5 * buckets), 0, buckets - 1);
    ++windows[static_cast<std::size_t> (current)][static_cast<std::size_t> (bucket)];
    busySeconds[static_cast<std::size_t> (current)] += busy;
    audioSeconds[static_cast<std::size_t> (current)] += deadline;
    sincePublish += deadline;

    if (sincePublish >= publishSeconds)
    {
        sincePublish = 0.0;
        publish();
    }

    // A full window: the older one makes way for a new one.
    if (audioSeconds[static_cast<std::size_t> (current)] >= windowSeconds)
    {
        current = 1 - current;
        windows[static_cast<std::size_t> (current)].fill (0);
        busySeconds[static_cast<std::size_t> (current)] = 0.0;
        audioSeconds[static_cast<std::size_t> (current)] = 0.0;
    }
}

float LoadMeter::worstOf (const std::array<std::uint64_t, buckets>& counts) noexcept
{
    std::uint64_t total = 0;

    for (const auto c : counts)
        total += c;

    if (total == 0)
        return 0.0f;

    // The highest bucket that still holds more than one block in a thousand counting
    // from the top: fewer than 1000 blocks, the worst block of all.
    const auto allowed = total / 1000;
    std::uint64_t above = 0;

    for (int b = buckets - 1; b >= 0; --b)
    {
        above += counts[static_cast<std::size_t> (b)];

        if (above > allowed)
            return static_cast<float> (b + 1) * 200.0f / static_cast<float> (buckets);
    }

    return 0.0f;
}

void LoadMeter::publish() noexcept
{
    std::array<std::uint64_t, buckets> both {};

    for (std::size_t b = 0; b < both.size(); ++b)
        both[b] = windows[0][b] + windows[1][b];

    const auto audio = audioSeconds[0] + audioSeconds[1];
    mean.store (audio > 0.0 ? static_cast<float> (100.0 * (busySeconds[0] + busySeconds[1]) / audio) : 0.0f, std::memory_order_relaxed);
    worst.store (worstOf (both), std::memory_order_relaxed);
    published.store (true, std::memory_order_release);
}

LoadMeter::Snapshot LoadMeter::read() const noexcept
{
    Snapshot s;
    s.valid = published.load (std::memory_order_acquire);
    s.meanPercent = mean.load (std::memory_order_relaxed);
    s.worstPercent = worst.load (std::memory_order_relaxed);
    s.overruns = overruns.load (std::memory_order_relaxed);
    s.paused = paused.load (std::memory_order_relaxed);
    return s;
}

} // namespace drenched
