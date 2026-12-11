#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace drenched
{

/** One virtual microphone in a modelled room, as the kernel builder plays it.

    Places are in metres from the room's front left corner at floor level, as
    listeningPositionsOf() gives them: x across (left to right as the listener
    faces the stage), y down the room away from the stage, z up. A mic outside
    the room (after Size shrinks it, say) is moved just inside.

    The pattern is first order: (1 - pattern) + pattern * cos(angle off the aim),
    0 omni, 0.5 cardioid, 1 figure-8, whose rear lobe is opposite in polarity, as a
    real one is. */
struct VirtualMic
{
    std::array<float, 3> position {}; // metres; ignored when onMain
    bool onMain = false;              // stands where the main pair is (Distance and Listener X move it)
    float azimuthDegrees = 0.0f;      // 0 faces the stage, 90 faces the right-hand wall, -180 .. 180
    float elevationDegrees = 0.0f;    // -90 (floor) .. 90 (ceiling)
    float pattern = 0.0f;             // 0 omni .. 1 figure-8
    float pan = 0.0f;                 // -1 left output .. 1 right output, equal power
    float delayMs = 0.0f;             // 0 .. 50, later than where it stands
    bool invert = false;              // polarity
    int slot = -1;                    // which kernel plays it: -1 the main one, 0 .. 3 a mic group's lane
    std::uint64_t seed = 0;           // its own share of the diffuse field (see micSeed())

    bool operator== (const VirtualMic&) const = default;
};

/** The most mics one request plays. */
inline constexpr int maxMics = 256;

/** How many mic group lanes there are (each an automatable level and mute). */
inline constexpr int micGroupSlots = 4;

/** How a mic group lane's mics are moved by automation, all together: across the room
    (metres, + towards the right-hand wall as the listener faces the stage), along it
    (metres, + away from the stage) and turned (degrees, + to the right) about the middle
    of the lane's mics, aims and places alike. All 0 leaves them where the rig puts them.
    A mic moved past a wall stops just inside it. At a captured spot (a recorded room's
    B-format capture) the mics can't move, so only the turn is heard. */
struct MicMove
{
    float acrossMetres = 0.0f;
    float alongMetres = 0.0f;
    float turnDegrees = 0.0f;

    bool operator== (const MicMove&) const = default;
};

/** The mics with each lane's turn added to their aims (slot -1, the main mix, never
    moves). Places are left to the room model, which knows where onMain mics stand. */
std::vector<VirtualMic> turnedMics (const std::vector<VirtualMic>& mics, const std::array<MicMove, micGroupSlots>& moves);

/** A mic's noise seed from its id (FNV-1a, 64-bit), the same in every build, so a mic
    keeps its sound when the rig around it changes or the session is reopened. */
constexpr std::uint64_t micSeed (std::string_view id) noexcept
{
    std::uint64_t hash = 0xcbf29ce484222325ull;

    for (const auto c : id)
    {
        hash ^= static_cast<unsigned char> (c);
        hash *= 0x100000001b3ull;
    }

    return hash;
}

/** A mic's sensitivity towards a direction (unit vector, room axes), first order.
    Negative behind a figure-8. */
float micDirectivity (const VirtualMic& mic, const std::array<double, 3>& direction) noexcept;

/** The unit vector a mic is aimed along, in room axes. */
std::array<double, 3> micAim (const VirtualMic& mic) noexcept;

} // namespace drenched
