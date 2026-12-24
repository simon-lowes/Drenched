#include "drenched/LevelMatch.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drenched
{

namespace
{
    constexpr double matchedDb = 0.0; // see levelMatchGain()
    constexpr double alike = 0.75;     // how much of the left input is in the right: most of a mix is in the middle

    /** One-pole filters: two high-passes at 40 Hz and a low-pass at 200 Hz. */
    class Weighting
    {
    public:
        explicit Weighting (double sampleRate)
            : low (1.0 - std::exp (-2.0 * std::numbers::pi * 200.0 / sampleRate)),
              rumble (1.0 - std::exp (-2.0 * std::numbers::pi * 40.0 / sampleRate))
        {
        }

        double operator() (double x) noexcept
        {
            first += rumble * (x - first);
            x -= first;
            second += rumble * (x - second);
            x -= second;
            music += low * (x - music);
            return music;
        }

    private:
        double low, rumble, first = 0.0, second = 0.0, music = 0.0;
    };
}

double musicLevelDb (const ImpulseResponseSet& responses)
{
    if (! (responses.sampleRate > 0.0))
        return 0.0;

    double energy = 0.0, flat = 0.0;

    // Paths are left to left, left to right, right to left, right to right: each output
    // hears two of them, one from each input, and what the inputs share adds up.
    for (std::size_t side = 0; side < 2; ++side)
    {
        const auto& fromLeft = responses.paths[side];
        const auto& fromRight = responses.paths[side + 2];
        Weighting left (responses.sampleRate), right (responses.sampleRate);

        for (std::size_t n = 0; n < std::max (fromLeft.size(), fromRight.size()); ++n)
        {
            const auto l = left (n < fromLeft.size() ? static_cast<double> (fromLeft[n]) : 0.0);
            const auto r = right (n < fromRight.size() ? static_cast<double> (fromRight[n]) : 0.0);
            energy += l * l + r * r + 2.0 * alike * l * r;
        }
    }

    // What a single click, equally strong at every frequency, would measure.
    Weighting weighting (responses.sampleRate);

    for (std::size_t n = 0; n < static_cast<std::size_t> (responses.sampleRate * 0.1); ++n)
    {
        const auto y = weighting (n == 0 ? 1.0 : 0.0);
        flat += y * y;
    }

    // Two inputs, so two such clicks are a response of level 0 dB.
    const auto level = 10.0 * std::log10 (energy / (2.0 * flat));
    return std::isfinite (level) ? level : 0.0;
}

float levelMatchGain (const ImpulseResponseSet& responses)
{
    const auto silent = std::all_of (responses.paths.begin(), responses.paths.end(), [] (const auto& path)
    {
        return std::all_of (path.begin(), path.end(), [] (float x) { return x == 0.0f; });
    });

    if (silent)
        return 1.0f;

    return static_cast<float> (std::pow (10.0, std::clamp (matchedDb - musicLevelDb (responses), -18.0, 18.0) / 20.0));
}

} // namespace drenched
