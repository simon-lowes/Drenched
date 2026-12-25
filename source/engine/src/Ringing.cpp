#include "drenched/Ringing.h"

#include "Denormals.h"

#include <pffft/pffft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <new>
#include <numbers>
#include <span>
#include <utility>

namespace drenched
{

namespace
{

constexpr double lowest = 45.0, highest = 9000.0; // Hz
constexpr double leastExcessDb = 7.0, deepestCutDb = 12.0;
constexpr double overNoise = 31.6; // 15 dB
constexpr double leastHeard = 1.0e-9; // of all the energy, in one bin: below it there is only a converter's rounding
constexpr double endFade = 0.05; // seconds at a recording's end that are faded (RecordedResponse.cpp)
constexpr std::size_t leastBeside = 8; // bins on one side that are enough to judge that side alone
constexpr std::size_t lobe = 2;        // bins either side of a tone that the window spreads it over

const double third = std::pow (2.0, 1.0 / 3.0), sixth = std::pow (2.0, 1.0 / 6.0);

/** How far over its surroundings, as a ratio, a frequency of a smooth tail may be by chance:
    this many standard deviations out, when it is the mean of so many independent measurements
    and they of so many (Paulson's estimate of the F distribution's far end). */
double chance (double deviations, double measurements, double surrounding) noexcept
{
    const auto a = 1.0 / (9.0 * std::max (1.0, measurements)), b = 1.0 / (9.0 * std::max (1.0, surrounding));
    const auto z = deviations * deviations;
    const auto scale = (1.0 - b) * (1.0 - b) - z * b;

    if (! (scale > 0.0))
        return 1.0e12;

    const auto middle = (1.0 - a) * (1.0 - b);
    return std::pow ((middle + std::sqrt (middle * middle - scale * ((1.0 - a) * (1.0 - a) - z * a))) / scale, 3.0);
}

/** The mean of such measurements over their median (the same estimate, at its middle). */
double meanOverMedian (double measurements) noexcept
{
    return std::pow (1.0 - 1.0 / (9.0 * std::max (1.0, measurements)), -3.0);
}

/** The part of a response that is judged. */
struct Tail
{
    double rate = 0.0;
    std::vector<const std::vector<float>*> paths;
    std::size_t from = 0, to = 0, end = 0;
};

/** The spectrum of one window's length of a path. */
class Transform
{
public:
    explicit Transform (std::size_t windowSize)
        : size (windowSize),
          setup (pffft_new_setup (static_cast<int> (size), PFFFT_REAL), pffft_destroy_setup),
          data (allocate()), work (allocate()), window (size)
    {
        if (setup == nullptr || data == nullptr || work == nullptr)
            throw std::bad_alloc();

        for (std::size_t n = 0; n < size; ++n)
            window[n] = static_cast<float> (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * static_cast<double> (n) / static_cast<double> (size)));
    }

    /** Works out the spectrum from there on; returns all its energy. */
    double run (const std::vector<float>& path, std::size_t start)
    {
        auto sum = 0.0;

        for (std::size_t n = 0; n < size; ++n)
        {
            data.get()[n] = start + n < path.size() ? path[start + n] * window[n] : 0.0f;
            sum += static_cast<double> (data.get()[n]) * data.get()[n];
        }

        pffft_transform_ordered (setup.get(), data.get(), data.get(), work.get(), PFFFT_FORWARD);
        return sum * static_cast<double> (size / 2);
    }

    std::complex<double> operator[] (std::size_t bin) const noexcept { return { data.get()[2 * bin], data.get()[2 * bin + 1] }; }

private:
    using Buffer = std::unique_ptr<float, void (*) (void*)>;
    Buffer allocate() const { return { static_cast<float*> (pffft_aligned_malloc (size * sizeof (float))), pffft_aligned_free }; }

    std::size_t size;
    std::unique_ptr<PFFFT_Setup, void (*) (PFFFT_Setup*)> setup;
    Buffer data, work;
    std::vector<float> window;
};

/** The bins a bin is compared with: a third of an octave either side, without those that a
    tone in it would spread into. */
struct Surroundings
{
    Surroundings (std::size_t bin, std::size_t bins)
        : low (std::max<std::size_t> (1, static_cast<std::size_t> (std::ceil (static_cast<double> (bin) / third)))), lowEnd (bin - lobe),
          high (bin + lobe + 1), highEnd (std::min (bins, static_cast<std::size_t> (static_cast<double> (bin) * third) + 1)) {}

    /** The level around it: the median, of the louder side if one is louder, since the edge of a
        slope or of a recording's range isn't ringing. */
    double level (const std::vector<double>& energy, std::vector<double>& scratch) const
    {
        const auto median = [&scratch]
        {
            const auto middle = scratch.begin() + static_cast<std::ptrdiff_t> (scratch.size() / 2);
            std::nth_element (scratch.begin(), middle, scratch.end());
            return *middle;
        };
        const auto at = [&energy] (std::size_t bin) { return energy.begin() + static_cast<std::ptrdiff_t> (bin); };

        scratch.assign (at (low), at (lowEnd));
        const auto below = lowEnd - low >= leastBeside ? median() : 0.0;
        scratch.insert (scratch.end(), at (high), at (highEnd));
        const auto both = median();
        scratch.assign (at (high), at (highEnd));
        const auto above = highEnd - high >= leastBeside ? median() : 0.0;
        return std::max ({ below, both, above });
    }

    std::size_t low, lowEnd, high, highEnd;
};

/** A stretch of frequencies, listened to through windows long enough to tell its neighbours apart. */
struct Look
{
    double binHertz = 0.0;
    std::size_t first = 0, last = 0;
    std::vector<double> over;  // how far each stands over its surroundings, or 0 if that may be chance
    std::vector<double> level; // its energy, each moment of the tail counting as much
};

Look listen (const Tail& tail, double seconds, double lowHertz, double highHertz, double deviations)
{
    std::size_t size = 32;

    while (static_cast<double> (size) < seconds * tail.rate)
        size *= 2;

    const auto hop = size / 2, paths = tail.paths.size();
    Look look;
    look.binHertz = tail.rate / static_cast<double> (size);
    look.first = static_cast<std::size_t> (std::ceil (lowHertz / look.binHertz));
    look.last = static_cast<std::size_t> (std::clamp (tail.rate * 0.5 / third - 2.0 * look.binHertz, 0.0, highHertz) / look.binHertz);
    const auto bins = static_cast<std::size_t> (static_cast<double> (look.last) * third) + 2; // as far as the surroundings go
    look.over.assign (bins, 0.0);
    look.level.assign (bins, 0.0);

    if (look.first >= look.last)
        return look;

    Transform transform (size);
    std::vector<std::vector<std::complex<double>>> spectra (paths, std::vector<std::complex<double>> (bins));
    std::vector<double> energy (bins), around (bins, 0.0), scratch;
    auto everything = 0.0; // the energy of all frequencies, looked at or not

    const auto measure = [&] (std::size_t start)
    {
        std::fill (energy.begin(), energy.end(), 0.0);
        everything = 0.0;
        auto sum = 0.0;

        for (std::size_t p = 0; p < paths; ++p)
        {
            everything += transform.run (*tail.paths[p], start);

            for (std::size_t k = 1; k < bins; ++k)
            {
                spectra[p][k] = transform[k];
                energy[k] += std::norm (spectra[p][k]);
            }
        }

        for (auto k = look.first; k <= look.last; ++k)
        {
            around[k] = Surroundings (k, bins).level (energy, scratch);
            sum += energy[k];
        }

        return sum;
    };

    // What is left at the very end: a recording's own noise, and the hum in it, which stay as
    // they are while the room dies away. Unless it was cut short, and ends in the room's sound.
    std::vector<double> noise (bins, 0.0), noiseAround (bins, 0.0), atFirst;

    if (tail.end >= tail.from + size + hop)
    {
        const auto start = measure (tail.from);

        if (measure (tail.end - size) < 0.01 * start)
        {
            noise = energy;
            noiseAround = around;
        }
    }

    std::vector<double> count (bins, 0.0);
    std::vector<std::vector<std::complex<double>>> products (paths * (paths + 1) / 2, std::vector<std::complex<double>> (bins));

    for (auto moment = tail.from; moment == tail.from || moment + hop < tail.to; moment += hop)
    {
        const auto sum = measure (moment);

        if (! (sum > 0.0))
            break;

        if (moment == tail.from)
            atFirst = around;

        for (std::size_t k = 1; k < bins; ++k)
        {
            if (! (energy[k] > 0.0))
                continue;

            look.level[k] += std::max (0.0, energy[k] - 4.0 * noise[k]) / sum;

            for (std::size_t p = 0, pair = 0; p < paths; ++p)
                for (std::size_t q = p; q < paths; ++q, ++pair)
                    products[pair][k] += spectra[p][k] * std::conj (spectra[q][k]) / energy[k];
        }

        for (auto k = look.first; k <= look.last; ++k)
            if (around[k] > leastHeard * everything && around[k] >= overNoise * noiseAround[k] && around[k] >= 1.0e-3 * atFirst[k])
            {
                look.over[k] += std::max (0.0, energy[k] - 4.0 * noise[k]) / around[k];
                count[k] += 1.0;
            }
    }

    for (auto& product : products)
        for (std::size_t k = 1; k < bins; ++k)
            product[k] += product[k - 1];

    for (auto k = look.first; k <= look.last; ++k)
    {
        if (! (count[k] > 0.0))
            continue;

        // How many of the paths say something of their own here: the sides of a room are one
        // sound twice over in the lows, and a mono file everywhere.
        const Surroundings surroundings (k, bins);
        auto all = 0.0, squares = 0.0;

        for (std::size_t p = 0, pair = 0; p < paths; ++p)
            for (std::size_t q = p; q < paths; ++q, ++pair)
            {
                const auto product = products[pair][surroundings.highEnd - 1] - products[pair][surroundings.low - 1];
                all += p == q ? product.real() : 0.0;
                squares += (p == q ? 1.0 : 2.0) * std::norm (product);
            }

        const auto independent = squares > 0.0 ? all * all / squares : 1.0;

        // Moments half over one another are worth about three quarters of one each.
        const auto measurements = independent * (1.0 + 0.75 * (count[k] - 1.0));
        look.over[k] /= count[k] * meanOverMedian (independent);

        const auto neighbours = static_cast<double> (surroundings.lowEnd - surroundings.low + surroundings.highEnd - surroundings.high);

        // A window spreads each over one and a half bins.
        if (look.over[k] < std::max (std::pow (10.0, leastExcessDb / 10.0), chance (deviations, measurements, measurements * neighbours / 1.5)))
            look.over[k] = 0.0;
    }

    return look;
}

} // namespace

std::vector<Ringing> findRinging (std::span<const ImpulseResponseSet> answers, std::size_t most)
{
    const ScopedFlushDenormals flush;
    std::vector<Ringing> found;
    std::size_t length = 0;
    Tail tail;

    for (const auto& responses : answers)
    {
        tail.rate = responses.sampleRate;
        length = std::max (length, responses.length());

        for (const auto& path : responses.paths)
            if (std::any_of (path.begin(), path.end(), [] (float v) { return v != 0.0f; }))
                tail.paths.push_back (&path);
    }

    if (length == 0 || ! (tail.rate > 0.0) || most == 0)
        return found;

    // From where the first sound and its reflections have passed, to before the tail is lost.
    std::vector<double> left (length + 1, 0.0);

    for (const auto* path : tail.paths)
        for (std::size_t n = 0; n < std::min (length, path->size()); ++n)
            left[n] += static_cast<double> ((*path)[n]) * (*path)[n];

    for (std::size_t n = length; n-- > 0;)
        left[n] += left[n + 1];

    const auto total = left[0];

    if (! (total > 0.0) || ! std::isfinite (total))
        return found;

    const auto fallsTo = [&] (double decibels)
    {
        const auto least = total * std::pow (10.0, decibels / 10.0);
        return static_cast<std::size_t> (std::partition_point (left.begin(), left.end(), [least] (double v) { return v > least; }) - left.begin());
    };

    tail.from = fallsTo (-5.0);
    tail.to = std::min (length, fallsTo (-35.0));
    tail.end = length - std::min (length, static_cast<std::size_t> (endFade * tail.rate));

    // The lower the note, the longer the window that can tell it from its neighbours.
    std::array looks { listen (tail, 0.16, 180.0, highest, 4.7), listen (tail, 0.32, 90.0, 180.0, 4.0), listen (tail, 0.64, lowest, 90.0, 4.0) };
    std::vector<std::pair<double, double>> taken;

    while (found.size() < most)
    {
        Look* best = nullptr;
        std::size_t peak = 0;

        for (auto& look : looks)
            for (auto k = look.first; k <= look.last; ++k)
                if (look.over[k] > (best != nullptr ? best->over[peak] : 0.0))
                {
                    best = &look;
                    peak = k;
                }

        if (best == nullptr)
            break;

        // What stands out most isn't quite where the ring is, since a ring raises its own
        // surroundings: that is where the most energy is, at the top of the slope it is on.
        const auto& level = best->level;
        const auto over = std::exchange (best->over[peak], 0.0);

        while (peak + 2 < level.size() && level[peak + 1] > level[peak])
            ++peak;

        while (peak > 2 && level[peak - 1] > level[peak])
            --peak;

        // Between the bins: the top of the curve through the three nearest.
        const auto a = std::log (std::max (level[peak - 1], 1.0e-30)), b = std::log (std::max (level[peak], 1.0e-30)), c = std::log (std::max (level[peak + 1], 1.0e-30));
        const auto bend = a - 2.0 * b + c;
        const auto offset = bend < 0.0 ? std::clamp (0.5 * (a - c) / bend, -0.5, 0.5) : 0.0;
        const auto hertz = (static_cast<double> (peak) + offset) * best->binHertz;

        if (std::any_of (taken.begin(), taken.end(), [hertz] (const auto& stretch) { return hertz > stretch.first && hertz < stretch.second; }))
            continue;

        // Its width where it has fallen by half, which the bell matches as nearly as it can.
        auto low = peak, high = peak;

        while (low > 1 && level[low - 1] > level[peak] * 0.5)
            --low;

        while (high + 1 < level.size() && level[high + 1] > level[peak] * 0.5)
            ++high;

        Ringing ringing;
        ringing.hertz = hertz;
        ringing.excessDb = 10.0 * std::log10 (over);
        ringing.cutDb = -std::min (deepestCutDb, ringing.excessDb - 2.0);
        ringing.q = std::clamp (hertz / (static_cast<double> (high - low + 1) * best->binHertz), 2.0, 10.0);
        found.push_back (ringing);

        // What its bell reaches is dealt with.
        const auto reach = std::max (sixth, 1.0 + 1.0 / ringing.q);
        taken.emplace_back (hertz / reach, hertz * reach);

        for (auto& look : looks)
            for (auto k = look.first; k <= look.last; ++k)
                if (const auto at = static_cast<double> (k) * look.binHertz; at > hertz / reach && at < hertz * reach)
                    look.over[k] = 0.0;
    }

    return found;
}

} // namespace drenched
