#pragma once

#include <drenched/MicRig.h>

#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <vector>

namespace drenched
{

/** The mic rig: the groups and virtual mics a session places in a modelled room, kept in
    the session as a child of the interface state (`ui/rig`, version 1), and changed by the
    page's `rig` messages (see docs in research/redesign/bridge-api-design.md, section 4).

    A session without a rig child plays the main pair, as every earlier version did. The
    rig is plain session state: the kernel builders read it as VirtualMic lists (micsOf()),
    and the audio thread sees only the kernels and the group lane parameters.

    Everything here is for the message thread, apart from the pure functions, which are
    safe anywhere but the audio thread. */
namespace rig
{
    inline const juce::Identifier tree { "rig" };
    inline const juce::Identifier group { "group" };
    inline const juce::Identifier mic { "mic" };

    inline constexpr int version = 1;
    inline constexpr int maxGroups = 16;
    inline constexpr int maxOps = 64;
    inline constexpr int maxMessageBytes = 65536;

    /** What a rig message came to, for the page (state.ui.rigAck). */
    struct Ack
    {
        int seq = 0;
        bool ok = false;
        juce::String code, message, fix; // a Problem when not ok
        int at = -1;                     // the first op that failed
        juce::StringArray clamped;       // ids whose values were brought into range
        juce::int64 rev = 0;             // the rig's revision after it

        juce::var toVar() const;
    };

    /** Applies one rig message ({ seq, base, ops: [...] }) to the interface state, all or
        nothing: on any problem the rig is left exactly as it was. The first op that adds
        anything makes the rig child; removing the last group leaves an empty rig, which
        still plays (silence from every mic) until the session says otherwise. */
    Ack apply (juce::ValueTree& ui, const juce::var& message);

    /** The rig as the page sees it (state.ui.rig), or a void var when there is none. */
    juce::var snapshot (const juce::ValueTree& ui);

    /** Whether the session has a rig (a rig child, whatever is in it). */
    bool exists (const juce::ValueTree& ui);

    /** Whether the rig is one this build can read (version 1 or older). */
    bool readable (const juce::ValueTree& ui);

    /** The rig's mics as the kernel builders play them: each mic's lane is its group's slot
        (-1 for a group without one); with any mic soloed, only the soloed ones. A rig this
        build can't read plays nothing new: an empty list (the main pair). */
    std::vector<VirtualMic> micsOf (const juce::ValueTree& ui);

    /** Which side of Close/Far each group lane is on: -1 close, 1 far, 0 neither, whether
        any group uses it, and whether its group asks to play on the lane's own output (the
        plugin's output "Mic group N") rather than in the main mix. */
    struct Lane
    {
        bool used = false;
        int side = 0;
        bool ownOutput = false;
    };

    std::array<Lane, micGroupSlots> lanesOf (const juce::ValueTree& ui);

    /** The gain a lane plays at, from its level (dB, -60 = off), mute and the Close/Far
        setting (-100 all close .. 100 all far). */
    float laneGain (float levelDb, bool muted, float closeFar, int side) noexcept;

    /** The codes a rig message can fail with, for the bridge record. */
    juce::StringArray errorCodes();

    /** The ops this build understands, for the bridge record. */
    juce::StringArray opNames();
}

} // namespace drenched
