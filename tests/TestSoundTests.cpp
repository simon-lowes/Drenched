#include "TestHelpers.h"

#include <drenched/TestSound.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

using namespace drenched;

namespace
{
    using Signal = std::vector<float>;
    constexpr double rate = 48000.0;

    TestSound::Recording recording (Signal samples) { return std::make_shared<const Signal> (std::move (samples)); }

    /** What the sound adds to a silent mono channel over `length` samples, in blocks of `block`. */
    Signal play (TestSound& sound, std::size_t length, std::size_t block = 256)
    {
        Signal out (length, 0.0f);

        for (std::size_t at = 0; at < length; at += block)
        {
            auto* channel = out.data() + at;
            sound.process (&channel, 1, std::min (block, length - at));
        }

        return out;
    }

    Signal ramp (std::size_t length)
    {
        Signal x (length);

        for (std::size_t i = 0; i < length; ++i)
            x[i] = 0.25f + 0.5f * static_cast<float> (i) / static_cast<float> (length);

        return x;
    }

    float largestStep (const Signal& x, std::size_t from, std::size_t to)
    {
        auto step = 0.0f;

        for (auto i = std::max<std::size_t> (1, from); i < to; ++i)
            step = std::max (step, std::abs (x[i] - x[i - 1]));

        return step;
    }
}

TEST_CASE ("A test sound plays once, sample for sample, whatever the block size", "[testsound]")
{
    const auto block = GENERATE (std::size_t { 1 }, std::size_t { 7 }, std::size_t { 256 }, std::size_t { 1000 }, std::size_t { 8192 });
    const auto dry = testing::noise (1000, 3);

    TestSound sound;
    sound.prepare (rate);
    CHECK_FALSE (sound.isPlaying());
    sound.start (recording (dry));
    CHECK (sound.isPlaying());

    const auto out = play (sound, 9000, block);
    CHECK (std::equal (dry.begin(), dry.end(), out.begin()));
    CHECK (std::all_of (out.begin() + 1000, out.end(), [] (float s) { return s == 0.0f; }));
    CHECK_FALSE (sound.isPlaying());
}

TEST_CASE ("A test sound is added to what is there, on every channel it is given", "[testsound]")
{
    const auto dry = testing::noise (300, 1);
    const auto left = testing::noise (512, 2), right = testing::noise (512, 3);

    TestSound sound;
    sound.prepare (rate);

    auto a = left, b = right;
    std::array<float*, 2> channels { a.data(), b.data() };
    CHECK_FALSE (sound.process (channels.data(), channels.size(), a.size())); // nothing asked for yet
    CHECK (a == left);
    CHECK (b == right);

    sound.start (recording (dry));
    CHECK (sound.process (channels.data(), channels.size(), a.size()));

    for (std::size_t i = 0; i < a.size(); ++i)
    {
        CHECK (a[i] == left[i] + (i < dry.size() ? dry[i] : 0.0f));
        CHECK (b[i] == right[i] + (i < dry.size() ? dry[i] : 0.0f));
    }

    CHECK_FALSE (sound.process (channels.data(), channels.size(), a.size())); // it has ended
}

TEST_CASE ("A test sound with a gap plays again and again until it is stopped", "[testsound]")
{
    const auto block = GENERATE (std::size_t { 64 }, std::size_t { 480 }, std::size_t { 5000 });
    const auto dry = testing::noise (700, 4);

    TestSound sound;
    sound.prepare (rate);
    sound.start (recording (dry), 0.01); // 480 samples of gap

    const auto out = play (sound, 3 * 1180, block);

    for (std::size_t round = 0; round < 3; ++round)
    {
        const auto from = out.begin() + static_cast<std::ptrdiff_t> (round * 1180);
        CHECK (std::equal (dry.begin(), dry.end(), from));
        CHECK (std::all_of (from + 700, from + 1180, [] (float s) { return s == 0.0f; }));
    }

    CHECK (sound.isPlaying());
    sound.stop();
    CHECK_FALSE (sound.isPlaying());
}

TEST_CASE ("With no gap at all a test sound joins end to start", "[testsound]")
{
    const auto dry = testing::noise (100, 5);
    TestSound sound;
    sound.prepare (rate);
    sound.start (recording (dry), 0.0);
    const auto out = play (sound, 1000, 333);

    for (std::size_t i = 0; i < out.size(); ++i)
        REQUIRE (out[i] == dry[i % dry.size()]);
}

TEST_CASE ("A test sound that is stopped fades out rather than clicking", "[testsound]")
{
    const auto block = GENERATE (std::size_t { 32 }, std::size_t { 256 }, std::size_t { 4096 });
    TestSound sound;
    sound.prepare (rate);
    sound.start (recording (Signal (48000, 0.5f)));
    CHECK (play (sound, 4096, block) == Signal (4096, 0.5f));

    sound.stop();
    const auto out = play (sound, 4096, block);
    CHECK (out[0] == Catch::Approx (0.5f).margin (0.002));
    CHECK (std::is_sorted (out.rbegin(), out.rend()));
    CHECK (largestStep (out, 0, out.size()) < 0.0021f); // half scale over 480 samples
    CHECK (out[479] > 0.0f);
    CHECK (out[480] == 0.0f);
}

TEST_CASE ("Starting another test sound fades out the one playing", "[testsound]")
{
    TestSound sound;
    sound.prepare (rate);
    sound.start (recording (Signal (48000, 0.5f)));
    play (sound, 1024);

    const auto next = ramp (2000);
    sound.start (recording (next));
    const auto out = play (sound, 3000);

    for (std::size_t i = 0; i < 480; ++i)
        REQUIRE (out[i] == Catch::Approx (next[i] + 0.5f * static_cast<float> (480 - i) / 481.0f).margin (1.0e-6));

    CHECK (std::equal (next.begin() + 480, next.end(), out.begin() + 480));
    CHECK (std::all_of (out.begin() + 2000, out.end(), [] (float s) { return s == 0.0f; }));
}

TEST_CASE ("Test sounds asked for one straight after another never jump, and the last one plays", "[testsound]")
{
    // Each while the one before is still fading in a small block.
    TestSound sound;
    sound.prepare (rate);
    Signal out;

    for (int i = 0; i < 12; ++i)
    {
        // Quiet at the start, as the recordings are: only a cut would be a step.
        Signal x (48000);

        for (std::size_t n = 0; n < x.size(); ++n)
            x[n] = 0.3f * std::min (1.0f, static_cast<float> (n) / 200.0f);

        sound.start (recording (x));
        const auto part = play (sound, 96, 32);
        out.insert (out.end(), part.begin(), part.end());
    }

    CHECK (largestStep (out, 0, out.size()) < 0.004f);

    const auto last = testing::noise (500, 9);
    sound.start (recording (last));
    const auto end = play (sound, 2000, 100);
    CHECK (std::search (end.begin(), end.end(), last.begin() + 480, last.end()) != end.end());
    CHECK_FALSE (sound.isPlaying());
}

TEST_CASE ("A test sound stopped in its gap is over at once", "[testsound]")
{
    TestSound sound;
    sound.prepare (rate);
    sound.start (recording (Signal (100, 0.5f)), 1.0);
    play (sound, 2000);
    sound.stop();
    CHECK (play (sound, 60000) == Signal (60000, 0.0f));
}

TEST_CASE ("A recording is let go once the audio thread has finished with it", "[testsound]")
{
    TestSound sound;
    sound.prepare (rate);

    auto first = recording (Signal (48000, 0.5f));
    const std::weak_ptr<const Signal> watch = first;
    sound.start (std::move (first));
    play (sound, 512);

    // Another is asked for: the first is still being read until it has faded out.
    sound.start (recording (Signal (48000, 0.25f)));
    CHECK_FALSE (watch.expired());
    play (sound, 128);
    sound.start (recording (Signal (48000, 0.125f)));
    CHECK_FALSE (watch.expired()); // 128 samples into its fade
    play (sound, 4096);
    sound.stop();
    CHECK (watch.expired());
}

TEST_CASE ("Preparing a test sound again forgets what was playing", "[testsound]")
{
    TestSound sound;
    sound.prepare (rate);
    auto one = recording (Signal (48000, 0.5f));
    const std::weak_ptr<const Signal> watch = one;
    sound.start (std::move (one), 0.5);
    play (sound, 512);

    sound.prepare (96000.0);
    CHECK_FALSE (sound.isPlaying());
    CHECK (watch.expired());
    CHECK (play (sound, 512) == Signal (512, 0.0f));

    // And its times follow the new rate: a 5 ms gap is 480 samples there.
    sound.start (recording (Signal (100, 0.5f)), 0.005);
    const auto out = play (sound, 1000);
    CHECK (out[99] == 0.5f);
    CHECK (out[100] == 0.0f);
    CHECK (out[579] == 0.0f);
    CHECK (out[580] == 0.5f);
}

TEST_CASE ("A test sound of nothing, or at no rate, plays nothing", "[testsound]")
{
    const auto bad = GENERATE (0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity());
    TestSound sound;
    sound.prepare (bad);
    sound.stop();
    CHECK (play (sound, 100) == Signal (100, 0.0f));
    sound.start (nullptr, 0.0);
    CHECK_FALSE (sound.isPlaying());
    CHECK (play (sound, 100) == Signal (100, 0.0f));
    sound.start (recording ({}), 0.0);
    CHECK_FALSE (sound.isPlaying());
    CHECK (play (sound, 100) == Signal (100, 0.0f));
    sound.start (recording (Signal (10, 1.0f)), bad); // a gap that is no time at all
    CHECK (play (sound, 5).front() == 1.0f);
}

TEST_CASE ("Playing a test sound takes and frees no memory on the audio thread", "[testsound]")
{
    TestSound sound;
    sound.prepare (rate);
    Signal block (256);
    auto* channel = block.data();
    std::size_t allocations = 0, frees = 0;

    for (int i = 0; i < 400; ++i)
    {
        if (i % 40 == 0)
            sound.start (recording (testing::noise (3000, static_cast<unsigned> (i))), i % 80 == 0 ? 0.02 : TestSound::once);
        else if (i % 40 == 33)
            sound.stop();

        testing::AllocationCounter counter;
        sound.process (&channel, 1, block.size());
        allocations += counter.count();
        frees += counter.freed();
    }

    CHECK (allocations == 0);
    CHECK (frees == 0);
}

TEST_CASE ("Test sounds can be started and stopped while the audio thread plays them", "[testsound]")
{
    TestSound sound;
    sound.prepare (rate);
    std::atomic<bool> done { false };
    auto loudest = 0.0f;

    std::thread audio ([&]
    {
        std::array<float, 64> block {};
        auto* channel = block.data();

        while (! done.load())
        {
            block.fill (0.0f);
            sound.process (&channel, 1, block.size());

            for (const auto s : block)
                loudest = std::max (loudest, std::abs (s));
        }
    });

    // Recordings of different sizes, each freed at some point while the other thread runs:
    // reading one after that is what a sanitizer would see.
    for (int i = 0; i < 3000; ++i)
    {
        if (i % 5 == 4)
            sound.stop();
        else
            sound.start (recording (Signal (static_cast<std::size_t> (20 + 37 * (i % 11)), 0.5f)), i % 3 == 0 ? 0.0 : TestSound::once);

        (void) sound.isPlaying();
    }

    done = true;
    audio.join();
    CHECK (loudest <= 1.0f); // never more than one sound and the one fading out
}
