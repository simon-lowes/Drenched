#include "drenched/TestSound.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace drenched
{

void TestSound::prepare (double sampleRate)
{
    const std::lock_guard lock (mutex);

    rate = std::isfinite (sampleRate) && sampleRate > 0.0 ? sampleRate : 48000.0;
    wanted.store (nullptr);
    playing = fading = nullptr;
    position = fadingPosition = fadeLeft = 0;
    fadeLength = std::max<std::size_t> (1, static_cast<std::size_t> (fadeSeconds * rate));
    adopted.store (asked);
    leaving.store (0);
    ended.store (asked);
    takes.clear();
}

void TestSound::start (Recording recording, double gapSeconds)
{
    if (recording != nullptr && recording->empty())
        recording.reset();

    ask (std::move (recording), gapSeconds);
}

void TestSound::stop()
{
    ask (nullptr, once);
}

void TestSound::ask (Recording recording, double gapSeconds)
{
    const std::lock_guard lock (mutex);

    if (recording == nullptr && takes.empty())
        return; // silent already

    // Those the audio thread has moved on from are let go. It says which one it is fading
    // out before it says which one it has moved on to, so read in the other order.
    const auto now = adopted.load (std::memory_order_acquire);
    const auto out = leaving.load (std::memory_order_acquire);
    std::erase_if (takes, [now, out] (const auto& take) { return take->number < now && take->number != out; });

    const auto repeats = std::isfinite (gapSeconds) && gapSeconds >= 0.0;
    auto take = std::make_unique<Take>();
    take->recording = std::move (recording);
    take->repeats = repeats;
    take->gap = repeats ? static_cast<std::size_t> (std::min (gapSeconds, 60.0) * rate) : 0;
    take->number = ++asked;
    takes.push_back (std::move (take));
    wanted.store (takes.back().get(), std::memory_order_release);
}

bool TestSound::isPlaying() const
{
    const std::lock_guard lock (mutex);
    return ! takes.empty() && takes.back()->recording != nullptr && ended.load (std::memory_order_acquire) != takes.back()->number;
}

bool TestSound::process (float* const* channels, std::size_t numChannels, std::size_t numSamples) noexcept DRENCHED_NONBLOCKING
{
    const auto add = [channels, numChannels] (std::size_t at, float sample) noexcept
    {
        for (std::size_t c = 0; c < numChannels; ++c)
            channels[c][at] += sample;
    };

    // What was asked for last, once nothing is fading out any more.
    if (const auto* next = wanted.load (std::memory_order_acquire); next != playing && fadeLeft == 0)
    {
        if (playing != nullptr && playing->recording != nullptr && position < playing->recording->size())
        {
            fading = playing;
            fadingPosition = position;
            fadeLeft = fadeLength;
            leaving.store (fading->number, std::memory_order_release);
        }

        playing = next;
        position = 0;
        adopted.store (playing->number, std::memory_order_release);
    }

    auto any = false;

    if (fadeLeft > 0)
    {
        const auto& from = *fading->recording;
        const auto n = std::min (fadeLeft, numSamples);

        for (std::size_t i = 0; i < n; ++i, --fadeLeft, ++fadingPosition)
            if (fadingPosition < from.size())
                add (i, from[fadingPosition] * static_cast<float> (fadeLeft) / static_cast<float> (fadeLength + 1));

        any = true;

        if (fadeLeft == 0)
        {
            fading = nullptr;
            leaving.store (0, std::memory_order_release);
        }
    }

    if (playing == nullptr || playing->recording == nullptr)
        return any;

    const auto& sound = *playing->recording;

    for (std::size_t done = 0; done < numSamples;)
    {
        if (position < sound.size())
        {
            const auto n = std::min (sound.size() - position, numSamples - done);

            for (std::size_t i = 0; i < n; ++i)
                add (done + i, sound[position + i]);

            position += n;
            done += n;
            any = true;
        }
        else if (playing->repeats)
        {
            const auto n = std::min (sound.size() + playing->gap - position, numSamples - done);
            position += n;
            done += n;

            if (position >= sound.size() + playing->gap)
                position = 0;
        }
        else
        {
            ended.store (playing->number, std::memory_order_release);
            break;
        }
    }

    return any;
}

} // namespace drenched
