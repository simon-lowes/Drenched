#pragma once

#include "DrySounds.h"

#include <drenched/Realtime.h>
#include <drenched/TestSound.h>

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>

namespace drenched
{

/** Plays a dry sound (DrySounds.h) into the reverb as if it had come in with the track, so
    a space can be heard while the host is stopped. It is a listening aid for the window, as
    a solo is: it is never saved, and a bounce doesn't have it.

    A sound asked for starts once the space the settings ask for is the one that plays. It
    ends when it is stopped, when the host starts to play, or, unless it was asked to go on,
    when it has been heard once. New audio settings cut it short, and one that goes on starts
    afresh: whoever tries one output after another wants to hear each. Some hosts run no audio
    through their plugins while they are stopped; nothing can be heard then, and state() says
    so. */
class SoundCheck
{
public:
    enum class State
    {
        off,
        waiting,    // for the space to play
        playing,
        hostStopped // it was given up: the host runs no audio
    };

    /** What it needs to know of the reverb before it starts. */
    struct Reverb
    {
        enum class Room
        {
            loading,  // its recording is still being read
            building, // or it is still being built
            ready     // it plays, or is about to fade in
        };

        Room room = Room::loading;
        double tailSeconds = 0.0; // how long it rings, which sets the pause between repeats
    };

    /** Before playback, at the rate it runs at. One that plays is cut short; poll() starts it
        afresh if it goes on. Must not overlap process(). */
    void prepare (double sampleRate);

    /** Plays a sound once or, with `again`, over and over. One that plays gives way to it.
        An id that is none of drySounds::ids is a stop(). `now` is a time in ms, as poll's
        is. Message thread, as is all that follows but process(). */
    void play (const juce::String& sound, bool again, double now);
    void stop();

    State state() const noexcept { return current; }

    /** Whether the sound last asked for goes on until it is stopped. */
    bool playsAgain() const noexcept { return repeats; }

    /** Does what has become due. The processor calls this from its timer; `reverb` is asked
        only while a sound waits to start. */
    void poll (double now, const std::function<Reverb()>& reverb);

    /** Adds the sound to a block's channels: to none of them when nobody listens to the block
        (a bounce), which it passes by silently. hostPlays: whether the host's transport runs.
        Audio thread. */
    void process (float* const* channels, int numChannels, int numSamples, bool hostPlays) noexcept DRENCHED_NONBLOCKING;

    /** How long the host may run no audio before it counts as stopped, in ms: several of the
        longest blocks a host plays. */
    static constexpr double hostStoppedAfter = 700.0;

    /** But new audio settings are given this long, in ms: a device takes its time to start,
        and wireless headphones a second or two. */
    static constexpr double audioStartsWithin = 4000.0;

    /** A room that keeps changing (a control being modulated) is played through anyway after
        this long, in ms. */
    static constexpr double longestWait = 3000.0;

    /** The audio a room that has just been built is given to fade in before the sound
        starts, in seconds. */
    static constexpr double fadeInSeconds = 0.06;

private:
    TestSound player;
    std::atomic<double> rate { 0.0 };
    std::atomic<std::uint32_t> passed { 0 }; // samples the host has run, past counting round
    std::atomic<std::uint32_t> prepared { 0 }; // how often it has set the audio up
    std::atomic<bool> transport { false };   // the host's, at the last block

    // The message thread's own.
    State current = State::off;
    juce::String wanted;
    bool repeats = false;
    bool rolled = false;            // the transport, when poll() last looked
    bool looked = false;            // poll() has looked since the sound was asked for
    double asked = 0.0, moved = 0.0; // when it was, and when the host was last seen running
    std::uint32_t seen = 0;         // `passed` then
    double setUp = 0.0;             // when poll() first saw the newest audio settings
    std::uint32_t setUps = 0;       // `prepared` then
    std::optional<std::uint32_t> readySince; // and when the room was first seen ready
};

} // namespace drenched
