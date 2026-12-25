#pragma once

// The noise the engine makes tails from. Internal to the engine.

#include <cstdint>

namespace drenched
{

/** Small, fast, well-mixed generator (SplitMix64) so every platform gets the same tail. */
class Noise
{
public:
    explicit Noise (std::uint64_t seed) : state (seed) {}

    /** Uniform in [-1, 1). */
    float next() noexcept
    {
        state += 0x9E3779B97F4A7C15ull;
        return static_cast<float> (static_cast<double> (mixed (state) >> 11) * (2.0 / 9007199254740992.0) - 1.0);
    }

    /** Well-mixed bits from a number. Generators seeded with these from neighbouring numbers
        have nothing in common; seeded with the numbers themselves, one could follow on from
        another. */
    static std::uint64_t mixed (std::uint64_t z) noexcept
    {
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

private:
    std::uint64_t state;
};

} // namespace drenched
