#include <drenched/LoadMeter.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <thread>

using namespace drenched;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 480; // 10 ms

    /** Counts seconds of blocks that each take `load` of their deadline. */
    void play (LoadMeter& meter, double seconds, double load, int size = block)
    {
        const auto blocks = static_cast<int> (seconds * rate / size);

        for (int i = 0; i < blocks; ++i)
            meter.count (size, load * size / rate);
    }
}

TEST_CASE ("The load meter shows nothing until it has half a second to go on", "[loadmeter]")
{
    LoadMeter meter;
    meter.prepare (rate);
    CHECK_FALSE (meter.read().valid);

    play (meter, 0.4, 0.2);
    CHECK_FALSE (meter.read().valid);

    play (meter, 0.2, 0.2);
    const auto s = meter.read();
    CHECK (s.valid);
    CHECK (std::abs (s.meanPercent - 20.0f) < 0.1f);
    CHECK (s.overruns == 0);
}

TEST_CASE ("The load meter's worst block is the worst one in a thousand, not the mean", "[loadmeter]")
{
    LoadMeter meter;
    meter.prepare (rate);

    // 5 s of blocks at 10%, with one block in two hundred at 70%: the worst block in
    // a thousand is one of those.
    for (int i = 0; i < 500; ++i)
        meter.count (block, (i % 200 == 7 ? 0.7 : 0.1) * block / rate);

    auto s = meter.read();
    CHECK (s.meanPercent < 11.0f);
    CHECK (s.worstPercent > 69.0f);
    CHECK (s.worstPercent < 72.0f);

    // A single slow block in more than a thousand is not the worst in a thousand.
    LoadMeter quiet;
    quiet.prepare (rate);
    play (quiet, 9.0, 0.1, 96);
    quiet.count (96, 0.9 * 96 / rate);
    play (quiet, 0.5, 0.1, 96);
    CHECK (quiet.read().worstPercent < 12.0f);
}

TEST_CASE ("The load meter counts every block past its deadline and forgets old load", "[loadmeter]")
{
    LoadMeter meter;
    meter.prepare (rate);
    play (meter, 1.0, 0.3);
    meter.count (block, 1.5 * block / rate);
    meter.count (block, 2.5 * block / rate);
    play (meter, 0.5, 0.3);

    auto s = meter.read();
    CHECK (s.overruns == 2);
    CHECK (s.worstPercent > 199.0f); // past the histogram's top, held at its top

    // Twelve seconds later the slow blocks have gone from the window, not from the count.
    play (meter, 12.0, 0.05);
    s = meter.read();
    CHECK (s.overruns == 2);
    CHECK (s.worstPercent < 7.0f);
    CHECK (std::abs (s.meanPercent - 5.0f) < 0.1f);

    meter.prepare (rate);
    CHECK (meter.read().overruns == 0);
}

TEST_CASE ("The load meter neither times nor counts while a host renders offline", "[loadmeter]")
{
    LoadMeter meter;
    meter.prepare (rate);
    play (meter, 1.0, 0.2);
    meter.setNonRealtime (true);
    play (meter, 5.0, 3.0);
    meter.beginBlock();
    std::this_thread::sleep_for (std::chrono::milliseconds (20));
    meter.endBlock (block);

    auto s = meter.read();
    CHECK (s.paused);
    CHECK (s.overruns == 0);
    CHECK (std::abs (s.meanPercent - 20.0f) < 0.1f);

    meter.setNonRealtime (false);
    CHECK_FALSE (meter.read().paused);
}

TEST_CASE ("The load meter times real blocks", "[loadmeter]")
{
    LoadMeter meter;
    meter.prepare (rate);

    // 1 ms blocks that take at least 2 ms, for over half a second of audio: overruns, every one.
    for (int i = 0; i < 600; ++i)
    {
        meter.beginBlock();
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
        meter.endBlock (48);
    }

    const auto s = meter.read();
    CHECK (s.valid);
    CHECK (s.overruns == 600);
    CHECK (s.meanPercent > 150.0f);
}

TEST_CASE ("The worst block in a thousand from a histogram", "[loadmeter]")
{
    std::array<std::uint64_t, LoadMeter::buckets> counts {};
    CHECK (LoadMeter::worstOf (counts) == 0.0f);

    counts[10] = 5;
    CHECK (LoadMeter::worstOf (counts) == 11.0f * 200.0f / LoadMeter::buckets);

    counts[10] = 3000;
    counts[100] = 3; // exactly one in a thousand: not more than that
    CHECK (LoadMeter::worstOf (counts) == 11.0f * 200.0f / LoadMeter::buckets);
    counts[100] = 4;
    CHECK (LoadMeter::worstOf (counts) == 101.0f * 200.0f / LoadMeter::buckets);
}
