#include "SoundCheck.h"

#include <algorithm>
#include <utility>

namespace drenched
{

void SoundCheck::prepare (double sampleRate)
{
    player.prepare (sampleRate);
    rate.store (sampleRate);
    prepared.fetch_add (1);
}

void SoundCheck::play (const juce::String& sound, bool again, double now)
{
    stop();

    if (! drySounds::exists (sound))
        return;

    wanted = sound;
    repeats = again;
    looked = false;
    asked = moved = now;
    seen = passed.load();
    readySince.reset();
    current = State::waiting;
}

void SoundCheck::stop()
{
    if (current == State::playing)
        player.stop();

    current = State::off;
}

void SoundCheck::poll (double now, const std::function<Reverb()>& reverb)
{
    const auto rolls = transport.load();
    const auto started = rolls && ! rolled;
    rolled = rolls;

    if (const auto count = prepared.load(); count != setUps)
    {
        setUps = count;
        setUp = now;
    }

    if (current != State::waiting && current != State::playing)
        return;

    if (started)
    {
        stop();
        return;
    }

    if (const auto count = passed.load(); count != seen)
    {
        seen = count;
        moved = now;
    }
    else if (now - moved >= hostStoppedAfter && now - setUp >= audioStartsWithin)
    {
        stop();
        current = State::hostStopped;
        return;
    }

    if (current == State::playing)
    {
        // One that goes on has no end of its own, so prepare() cut it short.
        if (! player.isPlaying())
        {
            if (repeats)
                play (juce::String (wanted), true, now);
            else
                current = State::off;
        }

        return;
    }

    const auto sampleRate = rate.load();

    if (sampleRate <= 0.0)
        return;

    const auto [room, tailSeconds] = reverb();
    const auto playsAlready = room == Reverb::Room::ready && ! looked;
    looked = true;

    if (room != Reverb::Room::ready)
        readySince.reset();
    else if (! readySince.has_value())
        readySince = seen;

    const auto hasFadedIn = readySince.has_value() && static_cast<double> (seen - *readySince) >= fadeInSeconds * sampleRate;
    const auto neverSettles = room == Reverb::Room::building && now - asked >= longestWait;

    if (! playsAlready && ! hasFadedIn && ! neverSettles)
        return;

    auto recording = drySounds::at (wanted, sampleRate);

    if (rate.load() != sampleRate)
        return; // prepared at another rate meanwhile, so read it again

    player.start (std::move (recording), repeats ? std::clamp (tailSeconds, 1.0, 4.0) : TestSound::once);
    current = State::playing;
}

void SoundCheck::process (float* const* channels, int numChannels, int numSamples, bool hostPlays) noexcept DRENCHED_NONBLOCKING
{
    player.process (channels, static_cast<std::size_t> (std::max (0, numChannels)), static_cast<std::size_t> (std::max (0, numSamples)));
    passed.fetch_add (static_cast<std::uint32_t> (std::max (0, numSamples)));
    transport.store (hostPlays);
}

} // namespace drenched
