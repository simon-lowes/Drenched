#include "drenched/Ambisonics.h"

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace drenched
{

std::vector<std::vector<float>> toAmbiX (const std::vector<std::vector<float>>& channels, AmbisonicFormat format)
{
    if (channels.size() < 4)
        throw std::invalid_argument ("A B-format impulse response needs four channels: W, X, Y and Z.");

    std::vector<std::vector<float>> out (channels.begin(), channels.begin() + 4);

    if (format == AmbisonicFormat::fuMa)
    {
        // W X Y Z, W 3 dB down -> W Y Z X at full level.
        out = { channels[0], channels[2], channels[3], channels[1] };

        for (auto& w : out[0])
            w *= std::numbers::sqrt2_v<float>;
    }
    else if (format == AmbisonicFormat::ambiXN3D)
    {
        const auto toSn3d = 1.0f / std::sqrt (3.0f);

        for (std::size_t c = 1; c < 4; ++c)
            for (auto& v : out[c])
                v *= toSn3d;
    }

    return out;
}

std::array<float, 4> microphoneWeights (const Speaker& direction, float pattern) noexcept
{
    constexpr auto radians = static_cast<float> (std::numbers::pi / 180.0);

    // Ambisonic azimuth runs anticlockwise, so to the left is positive.
    const auto azimuth = -direction.azimuth * radians;
    const auto elevation = direction.elevation * radians;

    return { 1.0f - pattern,
             pattern * std::sin (azimuth) * std::cos (elevation),
             pattern * std::sin (elevation),
             pattern * std::cos (azimuth) * std::cos (elevation) };
}

std::array<float, 16> sphericalHarmonics (const Speaker& direction) noexcept
{
    constexpr auto radians = std::numbers::pi / 180.0;

    // The unit vector towards the sound: x ahead, y to the left, z up.
    const auto azimuth = -static_cast<double> (direction.azimuth) * radians, elevation = static_cast<double> (direction.elevation) * radians;
    return sphericalHarmonics (std::cos (azimuth) * std::cos (elevation), std::sin (azimuth) * std::cos (elevation), std::sin (elevation));
}

std::array<float, 16> sphericalHarmonics (double x, double y, double z) noexcept
{
    const auto r3 = std::sqrt (3.0), r15 = std::sqrt (15.0), r58 = std::sqrt (5.0 / 8.0), r38 = std::sqrt (3.0 / 8.0);

    const std::array<double, 16> g {
        1.0,
        y, z, x,
        r3 * x * y, r3 * y * z, 0.5 * (3.0 * z * z - 1.0), r3 * x * z, 0.5 * r3 * (x * x - y * y),
        r58 * y * (3.0 * x * x - y * y), r15 * x * y * z, r38 * y * (5.0 * z * z - 1.0), 0.5 * z * (5.0 * z * z - 3.0),
        r38 * x * (5.0 * z * z - 1.0), 0.5 * r15 * z * (x * x - y * y), r58 * x * (x * x - 3.0 * y * y)
    };

    std::array<float, 16> out {};

    for (std::size_t c = 0; c < g.size(); ++c)
        out[c] = static_cast<float> (g[c]);

    return out;
}

std::vector<float> virtualMicrophone (const std::vector<std::vector<float>>& ambiX, const Speaker& direction, float pattern)
{
    const auto [w, y, z, x] = microphoneWeights (direction, pattern);

    std::size_t length = ambiX[0].size();

    for (std::size_t c = 1; c < 4; ++c)
        length = std::min (length, ambiX[c].size());

    std::vector<float> out (length);

    for (std::size_t n = 0; n < length; ++n)
        out[n] = w * ambiX[0][n] + y * ambiX[1][n] + z * ambiX[2][n] + x * ambiX[3][n];

    return out;
}

std::vector<std::vector<float>> decodeAmbisonic (const std::vector<std::vector<float>>& ambiX, const SpeakerLayout& outputs)
{
    std::vector<std::vector<float>> out;
    out.reserve (outputs.size());

    for (const auto& speaker : outputs)
    {
        if (speaker.lfe)
            out.emplace_back (ambiX[0].size(), 0.0f);
        else
            out.push_back (virtualMicrophone (ambiX, speaker, ambisonicPattern));
    }

    return out;
}

} // namespace drenched
