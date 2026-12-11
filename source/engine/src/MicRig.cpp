#include "drenched/MicRig.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drenched
{

std::array<double, 3> micAim (const VirtualMic& mic) noexcept
{
    const auto finite = [] (float v) { return std::isfinite (v) ? static_cast<double> (v) : 0.0; };
    const auto az = finite (mic.azimuthDegrees) * std::numbers::pi / 180.0;
    const auto el = std::clamp (finite (mic.elevationDegrees), -90.0, 90.0) * std::numbers::pi / 180.0;

    // The stage is towards y = 0; turning right is towards larger x.
    return { std::sin (az) * std::cos (el), -std::cos (az) * std::cos (el), std::sin (el) };
}

float micDirectivity (const VirtualMic& mic, const std::array<double, 3>& direction) noexcept
{
    const auto aim = micAim (mic);
    const auto p = std::isfinite (mic.pattern) ? std::clamp (static_cast<double> (mic.pattern), 0.0, 1.0) : 0.0;
    const auto cosine = aim[0] * direction[0] + aim[1] * direction[1] + aim[2] * direction[2];
    return static_cast<float> ((1.0 - p) + p * cosine);
}

std::vector<VirtualMic> turnedMics (const std::vector<VirtualMic>& mics, const std::array<MicMove, micGroupSlots>& moves)
{
    auto out = mics;

    for (auto& m : out)
    {
        if (m.slot < 0 || m.slot >= static_cast<int> (moves.size()))
            continue;

        const auto turn = moves[static_cast<std::size_t> (m.slot)].turnDegrees;

        if (std::isfinite (turn) && std::isfinite (m.azimuthDegrees) && turn != 0.0f)
            m.azimuthDegrees = std::remainder (m.azimuthDegrees + std::clamp (turn, -180.0f, 180.0f), 360.0f);
    }

    return out;
}

} // namespace drenched
