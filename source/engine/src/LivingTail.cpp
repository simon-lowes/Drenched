#include "drenched/LivingTail.h"
#include "drenched/RecordedResponse.h"
#include "drenched/Spaces.h"

#include "Bands.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace drenched
{

namespace
{

constexpr std::size_t N = LivingTailDesign::numLines;
constexpr std::size_t S = LivingTailDesign::numShelves;
constexpr double speedOfSound = 343.0;
constexpr double maxStepDb = 6.0; // per pass, between neighbouring octave bands

// Fixed sign patterns for feeding the lines and tapping them. Different
// patterns per channel keep the two outputs decorrelated.
constexpr std::array<float, N> inLeft   {  1, -1,  1,  1, -1,  1, -1, -1,  1,  1, -1,  1, -1, -1,  1, -1 };
constexpr std::array<float, N> inRight  {  1,  1, -1,  1,  1, -1, -1,  1, -1,  1,  1, -1, -1,  1, -1, -1 };
constexpr std::array<float, N> outLeft  { -1,  1,  1, -1,  1,  1, -1,  1, -1, -1,  1,  1, -1,  1, -1,  1 };
constexpr std::array<float, N> outRight {  1,  1, -1, -1, -1,  1,  1,  1,  1, -1, -1,  1, -1, -1,  1,  1 };

// Taps for every output: left and right as above, then the left pattern
// modulated by each Walsh function, so surround outputs are decorrelated
// from each other and from the front pair.
constexpr std::array<std::array<float, N>, maxChannels> outputTaps = []
{
    std::array<std::array<float, N>, maxChannels> taps {};
    taps[0] = outLeft;
    taps[1] = outRight;

    for (std::size_t m = 2; m < maxChannels; ++m)
    {
        for (std::size_t i = 0; i < N; ++i)
        {
            std::size_t bits = m & i, parity = 0;

            while (bits != 0)
            {
                parity ^= bits & 1u;
                bits >>= 1;
            }

            taps[m][i] = parity != 0 ? -outLeft[i] : outLeft[i];
        }
    }

    return taps;
}();

std::size_t nextPowerOfTwo (std::size_t n) noexcept
{
    std::size_t p = 1;

    while (p < n)
        p <<= 1;

    return p;
}

bool isPrime (std::size_t n) noexcept
{
    if (n < 2)
        return false;

    for (std::size_t d = 2; d * d <= n; ++d)
        if (n % d == 0)
            return false;

    return true;
}

double shelfEdge (std::size_t k) noexcept
{
    return std::sqrt (static_cast<double> (decayBandCentres[k]) * decayBandCentres[k + 1]);
}

/** How fast each line drifts, relative to the movement rate, and where it
    starts: spread by the golden ratio so no two lines move together. */
double lineRate (std::size_t i) noexcept
{
    const auto f = static_cast<double> (i) * 0.6180339887498949;
    return 0.6 + 0.8 * (f - std::floor (f));
}

double linePhase (std::size_t i) noexcept
{
    const auto f = 0.1 + static_cast<double> (i) * 0.3819660112501051;
    return 2.0 * std::numbers::pi * (f - std::floor (f));
}

/** In place, unnormalised: the 16-point Walsh-Hadamard transform. */
void hadamard (std::array<float, N>& x) noexcept
{
    for (std::size_t h = 1; h < N; h <<= 1)
    {
        for (std::size_t i = 0; i < N; i += h << 1)
        {
            for (std::size_t j = i; j < i + h; ++j)
            {
                const auto a = x[j], b = x[j + h];
                x[j] = a + b;
                x[j + h] = a - b;
            }
        }
    }
}

/** Solves A x = b by Gaussian elimination with partial pivoting. */
template <std::size_t M>
std::array<double, M> solve (std::array<std::array<double, M>, M> A, std::array<double, M> b) noexcept
{
    for (std::size_t col = 0; col < M; ++col)
    {
        auto pivot = col;

        for (auto row = col + 1; row < M; ++row)
            if (std::abs (A[row][col]) > std::abs (A[pivot][col]))
                pivot = row;

        std::swap (A[col], A[pivot]);
        std::swap (b[col], b[pivot]);

        for (auto row = col + 1; row < M; ++row)
        {
            const auto f = A[row][col] / A[col][col];

            for (auto k = col; k < M; ++k)
                A[row][k] -= f * A[col][k];

            b[row] -= f * b[col];
        }
    }

    std::array<double, M> x {};

    for (auto row = M; row-- > 0;)
    {
        auto sum = b[row];

        for (auto k = row + 1; k < M; ++k)
            sum -= A[row][k] * x[k];

        x[row] = sum / A[row][row];
    }

    return x;
}

/** The loss of one line at a frequency, interpolated across the bands on a
    log-frequency scale. */
float lossAt (const std::array<float, 8>& bandLoss, double frequency) noexcept
{
    const auto position = std::log2 (std::max (frequency, 1.0) / decayBandCentres[0]);

    if (position <= 0.0)
        return bandLoss.front();

    if (position >= 7.0)
        return bandLoss.back();

    const auto i = static_cast<std::size_t> (position);
    const auto frac = static_cast<float> (position - static_cast<double> (i));
    return bandLoss[i] + frac * (bandLoss[i + 1] - bandLoss[i]);
}

} // namespace

//==============================================================================
namespace
{
    bool decayCentreBelowNyquist (std::size_t band, double sampleRate) noexcept
    {
        return static_cast<double> (decayBandCentres[band]) < 0.5 * sampleRate;
    }
}

void LivingTail::prepare (double sampleRate)
{
    rate = sampleRate;
    capacity = nextPowerOfTwo (static_cast<std::size_t> (std::ceil (maxDelaySeconds * sampleRate)) + 1);
    mask = capacity - 1;
    buffer.assign (capacity * N, 0.0f);
    maxExcursion = static_cast<float> (maxMovementSeconds * sampleRate);
    depthStep = maxExcursion / static_cast<float> (0.1 * sampleRate); // full depth in 100 ms
    depthNow = depthTarget = 0.0f;
    movementRate = -1.0f; // still, until setMovement() says otherwise
    rotSin.fill (0.0f);
    rotCos.fill (1.0f);

    for (std::size_t i = 0; i < N; ++i)
    {
        lfoSin[i] = static_cast<float> (std::sin (linePhase (i)));
        lfoCos[i] = static_cast<float> (std::cos (linePhase (i)));
    }

    // Prime lengths around 3.6 to 13 ms, a little different on each side so the
    // two smear apart.
    constexpr std::array<double, 2 * diffuserStages> diffuserMs { 4.77, 3.59, 12.73, 9.31, 4.91, 3.71, 13.07, 9.67 };
    diffuserCapacity = nextPowerOfTwo (static_cast<std::size_t> (std::ceil (maxDiffuserSeconds * sampleRate)) + 1);
    diffuserMask = diffuserCapacity - 1;
    diffuserBuffer.assign (diffuserCapacity * 2 * diffuserStages, 0.0f);

    for (std::size_t k = 0; k < diffuserMs.size(); ++k)
    {
        auto length = std::max<std::size_t> (2, static_cast<std::size_t> (std::lround (diffuserMs[k] * 0.001 * sampleRate)));

        while (! isPrime (length))
            ++length;

        diffuserDelays[k] = std::min (length, diffuserCapacity - 1);
    }

    diffuserSmoothing = static_cast<float> (1.0 - std::exp (-1.0 / (0.05 * sampleRate))); // about 50 ms

    shiftGrain = static_cast<float> (shimmerGrainSeconds * sampleRate);
    shiftCapacity = nextPowerOfTwo (static_cast<std::size_t> (std::ceil (shiftGrain)) + 4);
    shiftMask = shiftCapacity - 1;
    shiftBuffer.assign (shiftCapacity * N, 0.0f);
    shimmerStep = static_cast<float> (1.0 / (0.05 * sampleRate)); // full shimmer in 50 ms
    shimmerNow = shimmerTarget = 0.0f;
    shimmerSemitones = std::numeric_limits<float>::quiet_NaN(); // so the next call designs the shifters
    setShimmer (0.0f, 12.0f);

    for (std::size_t i = 0; i < N; ++i)
        shiftPhase[i] = static_cast<float> (i) / static_cast<float> (N);

    if (current.valid && current.sampleRate != sampleRate)
        current = LivingTailDesign {};

    applyLoopFilters (0);
    reset();
}

void LivingTail::reset() noexcept
{
    std::fill (buffer.begin(), buffer.end(), 0.0f);
    write = 0;

    for (auto* state : { &z1, &z2 })
        for (auto& shelf : *state)
            shelf.fill (0.0f);

    // Silent, so nothing is left to glide.
    for (std::size_t i = 0; i < N; ++i)
        delayNow[i] = static_cast<float> (current.delays[i]);

    glideRemaining = 0;
    allpass.fill (0.0f);
    quietWrites = capacity;

    std::fill (diffuserBuffer.begin(), diffuserBuffer.end(), 0.0f);
    diffuserWrite = 0;
    diffuserGain = diffuserTarget;
    diffuserQuiet = diffuserCapacity;

    // Starting again from silence, shimmer fades back in as it does when first turned up.
    std::fill (shiftBuffer.begin(), shiftBuffer.end(), 0.0f);
    shiftWrite = 0;
    shiftQuiet = shiftCapacity;
    shiftFill = 0;
    shimmerNow = 0.0f;

    for (auto* state : { &shiftZ1, &shiftZ2 })
        for (auto& filter : *state)
            filter.fill (0.0f);
}

void LivingTail::setShelf (std::size_t shelf, std::size_t line, const Biquad::Coefficients& c) noexcept
{
    to.b0[shelf][line] = c.b0;
    to.b1[shelf][line] = c.b1;
    to.b2[shelf][line] = c.b2;
    to.a1[shelf][line] = c.a1;
    to.a2[shelf][line] = c.a2;
}

void LivingTail::setDesign (const LivingTailDesign& design) noexcept
{
    if (! design.valid || design.sampleRate != rate)
        return;

    const auto wasValid = current.valid;
    current = design;

    // Turning the diffuser on starts it from silence; turning it off leaves
    // whatever it held unheard.
    if (current.diffused && ! diffuserOn)
    {
        std::fill (diffuserBuffer.begin(), diffuserBuffer.end(), 0.0f);
        diffuserQuiet = diffuserCapacity;
        diffuserGain = diffuserGainFor (current);
    }

    diffuserOn = current.diffused;
    diffuserTarget = diffuserOn ? diffuserGainFor (current) : 0.0f;

    if (! wasValid)
        diffuserGain = diffuserTarget;

    // Room for the interpolator and the drift either side of every line.
    const auto margin = static_cast<std::size_t> (std::ceil (maxExcursion)) + 3;

    for (auto& d : current.delays)
        d = std::clamp<std::size_t> (d, margin, capacity - margin);

    glideRemaining = wasValid ? static_cast<std::size_t> (glideSeconds * rate) : 0;
    bool same = true;

    for (std::size_t i = 0; i < N; ++i)
    {
        const auto target = static_cast<float> (current.delays[i]);
        same = same && delayNow[i] == target;

        if (glideRemaining == 0)
            delayNow[i] = target;
        else
            glideStep[i] = (target - delayNow[i]) / static_cast<float> (glideRemaining);
    }

    if (same)
        glideRemaining = 0;

    applyLoopFilters (wasValid ? static_cast<std::size_t> (glideSeconds * rate) : 0);

    // A sound waits up to a grain in the shifter before it goes round again, and
    // a wait is a longer trip: it loses what the room's slowest decay would have
    // taken in that time, so shimmer never makes the tail ring longer.
    const auto ring = current.ringSeconds();
    shimmerCompensation = ring > 0.0 ? static_cast<float> (std::pow (10.0, -3.0 * shimmerGrainSeconds / ring)) : 1.0f;

    // Shimmer pitches a share of each trip against what the room loses on it
    // in the middle of the range (500 Hz and 1 kHz), so it sounds alike in a
    // short room and a long one.
    for (std::size_t i = 0; i < N; ++i)
        shimmerMidLoss[i] = std::min (0.0f, 0.5f * (current.bandLossDb[i][3] + current.bandLossDb[i][4]));

    shimmerMixFor = -1.0f;
}

void LivingTail::setShimmer (float amount, float semitones) noexcept
{
    shimmerTarget = std::isfinite (amount) ? std::clamp (amount, 0.0f, 1.0f) : 0.0f;

    if (! std::isfinite (semitones))
        semitones = 12.0f;

    semitones = std::clamp (semitones, -24.0f, 24.0f);

    if (semitones == shimmerSemitones)
        return;

    shimmerSemitones = semitones;
    const auto ratio = std::exp2 (static_cast<double> (semitones) / 12.0);
    const auto up = ratio >= 1.0;

    // A tap's delay is a grain times (1 - phase) going up and times phase going
    // down, so turning round keeps every tap where it is.
    if (up != shiftUp)
        for (auto& phase : shiftPhase)
            phase = phase > 0.0f ? 1.0f - phase : 0.0f;

    shiftUp = up;
    shiftIncrement = static_cast<float> (std::abs (ratio - 1.0) / static_cast<double> (shiftGrain));
    designShimmerFilters();
}

void LivingTail::designShimmerFilters() noexcept
{
    const auto ratio = std::exp2 (static_cast<double> (shimmerSemitones) / 12.0);
    const auto top = std::min (12000.0, 0.42 * rate / std::max (ratio, 1.0));
    shiftFilters[0] = Biquad::highPass (rate, 120.0);
    shiftFilters[1] = Biquad::lowPass (rate, top);
}

bool LivingTail::shimmerActive() const noexcept
{
    return shimmerNow > 0.0f || shiftFill > 0 || (shimmerTarget > 0.0f && ! frozen);
}

void LivingTail::shimmer (Lines& v) noexcept
{
    const auto wanted = frozen ? 0.0f : shimmerTarget;

    // Turned up from off: whatever the shifters held is long stale, so they
    // start again from silence, and fill for a whole grain before shimmer
    // fades in. Heard sooner, a tap would step from that silence onto the
    // first sound written.
    if (shimmerNow == 0.0f && shiftFill == 0)
    {
        if (wanted == 0.0f)
            return;

        std::fill (shiftBuffer.begin(), shiftBuffer.end(), 0.0f);
        shiftQuiet = shiftCapacity;
        shiftFill = static_cast<std::size_t> (std::ceil (shiftGrain)) + 2;

        for (auto* state : { &shiftZ1, &shiftZ2 })
            for (auto& filter : *state)
                filter.fill (0.0f);
    }

    if (shiftFill > 0)
    {
        if (wanted == 0.0f)
        {
            shiftFill = 0; // turned back down before anything was heard
            return;
        }

        if (--shiftFill == 0)
            shimmerNow = std::min (wanted, shimmerStep);
    }
    else
    {
        shimmerNow = shimmerNow < wanted ? std::min (wanted, shimmerNow + shimmerStep) : std::max (wanted, shimmerNow - shimmerStep);

        if (shimmerNow == 0.0f)
            return;
    }

    // Energy kept: what the shifted part gains, the rest gives up. At full
    // shimmer the share a trip pitches costs the note half as much again as
    // the room took from it on the way round.
    if (shimmerMixFor != shimmerNow)
    {
        shimmerMixFor = shimmerNow;

        for (std::size_t i = 0; i < N; ++i)
        {
            const auto share = std::min (0.5f, 1.0f - std::pow (10.0f, shimmerStrength * shimmerNow * shimmerMidLoss[i] / 10.0f));
            shimmerKeep[i] = std::sqrt (1.0f - share);
            shimmerGive[i] = std::sqrt (share) * shimmerCompensation;
        }
    }

    const auto grain = shiftGrain;
    bool wroteSilence = true;

    for (std::size_t i = 0; i < N; ++i)
    {
        auto x = v[i];

        for (std::size_t f = 0; f < shiftFilters.size(); ++f)
        {
            const auto& c = shiftFilters[f];
            const auto y = c.b0 * x + shiftZ1[f][i];
            shiftZ1[f][i] = c.b1 * x - c.a1 * y + shiftZ2[f][i];
            shiftZ2[f][i] = c.b2 * x - c.a2 * y;
            x = y;
        }

        if (std::abs (x) < 1.0e-10f)
            x = 0.0f;

        float* line = shiftBuffer.data() + i * shiftCapacity;
        line[shiftWrite] = x;
        wroteSilence = wroteSilence && x == 0.0f;

        const auto read = [line, this] (float delay) noexcept
        {
            const auto whole = static_cast<std::size_t> (delay);
            const auto fraction = delay - static_cast<float> (whole);
            const auto a = line[(shiftWrite - whole) & shiftMask];
            const auto b = line[(shiftWrite - whole - 1) & shiftMask];
            return a + fraction * (b - a);
        };

        const auto phaseA = shiftPhase[i];
        const auto phaseB = phaseA < 0.5f ? phaseA + 0.5f : phaseA - 0.5f;
        const auto delayA = grain * (shiftUp ? 1.0f - phaseA : phaseA);
        const auto delayB = grain * (shiftUp ? 1.0f - phaseB : phaseB);

        // Each tap fades in and out over its sweep (a squared parabola, close to
        // a Hann window); the two always add up to one, so the shifter never
        // gains, whatever it is fed.
        const auto pa = phaseA * (1.0f - phaseA), pb = phaseB * (1.0f - phaseB);
        const auto weightA = pa * pa / (pa * pa + pb * pb);
        const auto shifted = weightA * read (delayA) + (1.0f - weightA) * read (delayB);

        v[i] = shimmerKeep[i] * v[i] + shimmerGive[i] * shifted;

        auto next = phaseA + shiftIncrement;
        shiftPhase[i] = next >= 1.0f ? next - 1.0f : next;
    }

    shiftQuiet = wroteSilence ? std::min (shiftQuiet + 1, shiftCapacity) : 0;
    shiftWrite = (shiftWrite + 1) & shiftMask;
}

void LivingTail::setMovement (float depth, float rateHz) noexcept
{
    depthTarget = std::clamp (depth, 0.0f, 1.0f) * maxExcursion;
    rateHz = std::clamp (rateHz, 0.01f, 20.0f);

    if (rateHz == movementRate)
        return;

    movementRate = rateHz;

    for (std::size_t i = 0; i < N; ++i)
    {
        const auto w = 2.0 * std::numbers::pi * static_cast<double> (rateHz) * lineRate (i) / rate;
        rotSin[i] = static_cast<float> (std::sin (w));
        rotCos[i] = static_cast<float> (std::cos (w));
    }
}

void LivingTail::setFrozen (bool shouldFreeze, float crossoverHz) noexcept
{
    frozen = shouldFreeze;
    crossover = crossoverHz;

    // The loop's filter states belong to the coefficients they ran with, so a
    // switch in one step leaves a transient in the loop, which a frozen
    // (lossless) loop would keep for ever. 20 ms of glide take it most of the
    // way back to what the note had there, and cost the held room under 1 dB
    // (it decays a little on the way); a new room still gliding in keeps
    // gliding for the rest of its time.
    const auto quick = std::max<std::size_t> (16, static_cast<std::size_t> (0.02 * rate));
    const auto left = filterGlideLength - filterGlideDone;
    applyLoopFilters (filterGlideLength > 0 ? std::max (quick, left) : quick);
}

void LivingTail::applyLoopFilters (std::size_t glideSamples) noexcept
{
    if (! current.valid)
    {
        now = to = LoopFilters {};
        filterGlideLength = 0;
        return;
    }

    to.output = current.outputGain;

    for (std::size_t i = 0; i < N; ++i)
    {
        if (frozen)
        {
            // Lossless above the crossover (a hair under unity, so rounding
            // can never make it grow); the room's bass decay below it.
            to.gain[i] = 0.999999f;
            const auto lowLoss = lossAt (current.bandLossDb[i], 0.5 * static_cast<double> (crossover));
            setShelf (0, i, Biquad::lowShelf (rate, crossover, lowLoss));

            for (std::size_t s = 1; s < S; ++s)
                setShelf (s, i, {});
        }
        else
        {
            to.gain[i] = current.broadband[i];

            for (std::size_t s = 0; s < S; ++s)
                setShelf (s, i, current.shelves[i][s]);
        }
    }

    if (glideSamples > 0)
    {
        // Stable second-order denominators form a convex set, so every step
        // between two of them is stable too.
        from = now;
        filterGlideLength = glideSamples;
        filterGlideDone = 0;
    }
    else
    {
        now = to;
        filterGlideLength = 0;
    }
}

void LivingTail::glideLoopFilters (std::size_t numSamples) noexcept
{
    filterGlideDone = std::min (filterGlideLength, filterGlideDone + numSamples);
    const auto t = static_cast<float> (filterGlideDone) / static_cast<float> (filterGlideLength);

    const auto mix = [t] (const Lines& a, const Lines& b, Lines& out)
    {
        for (std::size_t i = 0; i < N; ++i)
            out[i] = a[i] + t * (b[i] - a[i]);
    };

    for (std::size_t s = 0; s < S; ++s)
    {
        mix (from.b0[s], to.b0[s], now.b0[s]);
        mix (from.b1[s], to.b1[s], now.b1[s]);
        mix (from.b2[s], to.b2[s], now.b2[s]);
        mix (from.a1[s], to.a1[s], now.a1[s]);
        mix (from.a2[s], to.a2[s], now.a2[s]);
    }

    mix (from.gain, to.gain, now.gain);
    now.output = from.output + t * (to.output - from.output);

    if (filterGlideDone == filterGlideLength)
    {
        now = to;
        filterGlideLength = 0;
    }
}

void LivingTail::readFixed (Lines& taps) noexcept
{
    for (std::size_t i = 0; i < N; ++i)
        taps[i] = allpass[i] = buffer[i * capacity + ((write - current.delays[i]) & mask)];
}

void LivingTail::readMoving (Lines& taps) noexcept
{
    if (glideRemaining > 0)
    {
        if (--glideRemaining == 0)
            for (std::size_t i = 0; i < N; ++i)
                delayNow[i] = static_cast<float> (current.delays[i]);
        else
            for (std::size_t i = 0; i < N; ++i)
                delayNow[i] += glideStep[i];
    }

    // A frozen room holds still: a moving loop with no loss to spare would
    // slowly drift in level.
    const auto wanted = frozen ? 0.0f : depthTarget;
    depthNow = depthNow < wanted ? std::min (wanted, depthNow + depthStep) : std::max (wanted, depthNow - depthStep);

    for (std::size_t i = 0; i < N; ++i)
    {
        const auto s = lfoSin[i], c = lfoCos[i];
        lfoSin[i] = s * rotCos[i] + c * rotSin[i];
        lfoCos[i] = c * rotCos[i] - s * rotSin[i];

        // The fraction runs 0.5 .. 1.5 samples, through a first-order
        // allpass: its gain is exactly one at every frequency, so moving
        // costs the loop nothing and a frozen room keeps its top end.
        const auto d = delayNow[i] + depthNow * s;
        const auto whole = static_cast<std::size_t> (d - 0.5f);
        const auto fraction = d - static_cast<float> (whole);
        const auto coefficient = (1.0f - fraction) / (1.0f + fraction);
        const auto* line = buffer.data() + i * capacity;

        allpass[i] = coefficient * (line[(write - whole) & mask] - allpass[i]) + line[(write - whole - 1) & mask];
        taps[i] = allpass[i];
    }
}

float LivingTail::diffuserGainFor (const LivingTailDesign& design) const noexcept
{
    // The allpasses ring for a while themselves. However strong the diffusion, they
    // ring out in under a third of the room's quickest decay, so they never lengthen it.
    double quickest = 1000.0;

    for (std::size_t b = 0; b < 8; ++b)
        if (const auto loss = static_cast<double> (design.bandLossDb[0][b]); loss < 0.0 && decayCentreBelowNyquist (b, rate))
            quickest = std::min (quickest, -60.0 / loss * static_cast<double> (design.delays[0]) / rate);

    const auto longest = static_cast<double> (*std::max_element (diffuserDelays.begin(), diffuserDelays.end())) / rate;
    const auto limit = std::pow (10.0, -3.0 * longest / (0.3 * quickest));
    return static_cast<float> (std::min (static_cast<double> (maxDiffuserGain * std::clamp (design.diffusion, 0.0f, 1.0f)), limit));
}

bool LivingTail::diffuserActive() const noexcept
{
    return diffuserOn && (diffuserQuiet < diffuserCapacity || diffuserGain != diffuserTarget);
}

void LivingTail::diffuse (float& left, float& right) noexcept
{
    diffuserGain += (diffuserTarget - diffuserGain) * diffuserSmoothing;

    if (std::abs (diffuserTarget - diffuserGain) < 1.0e-6f)
        diffuserGain = diffuserTarget;

    const auto g = diffuserGain;
    bool wroteSilence = true;

    for (std::size_t side = 0; side < 2; ++side)
    {
        auto x = side == 0 ? left : right;

        for (std::size_t stage = 0; stage < diffuserStages; ++stage)
        {
            const auto k = side * diffuserStages + stage;
            float* line = diffuserBuffer.data() + k * diffuserCapacity;
            const auto delayed = line[(diffuserWrite - diffuserDelays[k]) & diffuserMask];
            auto w = x + g * delayed;

            if (std::abs (w) < 1.0e-10f)
                w = 0.0f;

            line[diffuserWrite] = w;
            wroteSilence = wroteSilence && w == 0.0f;
            x = delayed - g * w;
        }

        (side == 0 ? left : right) = x;
    }

    diffuserQuiet = wroteSilence ? std::min (diffuserQuiet + 1, diffuserCapacity) : 0;
    diffuserWrite = (diffuserWrite + 1) & diffuserMask;
}

bool LivingTail::atRest() const noexcept
{
    // Every line has held only silence for longer than any line is long, nothing is
    // gliding, and the filters and interpolators hold nothing.
    if (diffuserActive())
        return false;

    if (quietWrites < capacity || glideRemaining > 0 || filterGlideLength > 0 || depthNow != (frozen ? 0.0f : depthTarget))
        return false;

    if (shimmerNow != (frozen ? 0.0f : shimmerTarget) || (shimmerNow > 0.0f && shiftQuiet < shiftCapacity))
        return false;

    for (const auto* state : { &shiftZ1, &shiftZ2 })
        for (const auto& filter : *state)
            for (auto z : filter)
                if (z != 0.0f)
                    return false;

    for (const auto* state : { &z1, &z2 })
        for (const auto& shelf : *state)
            for (auto z : shelf)
                if (z != 0.0f)
                    return false;

    if (! std::all_of (allpass.begin(), allpass.end(), [] (float a) { return a == 0.0f; }))
        return false;

    // Zero times something that isn't a number isn't zero, so such a loop works it out.
    const auto finite = [] (const auto& lines) { return std::all_of (lines.begin(), lines.end(), [] (float x) { return std::isfinite (x); }); };

    for (const auto* bank : { &now.b0, &now.b1, &now.b2, &now.a1, &now.a2 })
        for (const auto& shelf : *bank)
            if (! finite (shelf))
                return false;

    return finite (now.gain) && std::isfinite (now.output);
}

void LivingTail::rest (float* const* outputs, std::size_t numOutputs, std::size_t numSamples) noexcept
{
    // The loop holds only silence, so working it out would write silence and play it.
    // Only the movement goes on as it would have, so it carries on where it would be.
    for (std::size_t k = 0; k < numOutputs; ++k)
        std::fill_n (outputs[k], numSamples, 0.0f);

    write = (write + numSamples) & mask;

    if (depthNow != 0.0f)
        for (std::size_t n = 0; n < numSamples; ++n)
            for (std::size_t i = 0; i < N; ++i)
            {
                const auto s = lfoSin[i], c = lfoCos[i];
                lfoSin[i] = s * rotCos[i] + c * rotSin[i];
                lfoCos[i] = c * rotCos[i] - s * rotSin[i];
            }

    // The shifters' sweeps too, step by step as playing would have moved them.
    if (shimmerNow > 0.0f)
    {
        for (std::size_t n = 0; n < numSamples; ++n)
            for (auto& phase : shiftPhase)
            {
                const auto next = phase + shiftIncrement;
                phase = next >= 1.0f ? next - 1.0f : next;
            }

        shiftWrite = (shiftWrite + numSamples) & shiftMask;
    }

    keepPhasorsRound();
}

void LivingTail::keepPhasorsRound() noexcept
{
    // Keep the movement phasors on the unit circle.
    for (std::size_t i = 0; i < N; ++i)
    {
        const auto r = 1.0f / std::sqrt (lfoSin[i] * lfoSin[i] + lfoCos[i] * lfoCos[i]);
        lfoSin[i] *= r;
        lfoCos[i] *= r;
    }
}

void LivingTail::process (const float* inL, const float* inR, float* outL, float* outR, std::size_t numSamples) noexcept
{
    float* const outputs[] { outL, outR };
    process (inL, inR, outputs, 2, 1.0f, numSamples);
}

void LivingTail::process (const float* inL, const float* inR, float* const* outputs, std::size_t numOutputs, float scale,
                          std::size_t numSamples) noexcept
{
    numOutputs = std::min (numOutputs, maxChannels);

    if (! current.valid)
    {
        for (std::size_t k = 0; k < numOutputs; ++k)
            std::fill_n (outputs[k], numSamples, 0.0f);

        return;
    }

    const auto silentIn = [numSamples] (const float* x) { return std::all_of (x, x + numSamples, [] (float s) { return s == 0.0f; }); };
    // Silence going into a diffuser still holding sound isn't silence going into the loop.
    const auto inputSilent = silentIn (inL) && silentIn (inR) && ! diffuserActive();

    if (inputSilent && std::isfinite (scale) && atRest())
    {
        rest (outputs, numOutputs, numSamples);
        return;
    }

    std::array<float, N> v {};

    for (std::size_t n = 0; n < numSamples; ++n)
    {
        // A gliding filter moves every 16 samples: small enough steps that
        // they never make a sound.
        if (filterGlideLength > 0 && (n & 15) == 0)
            glideLoopFilters (std::min<std::size_t> (16, numSamples - n));

        const auto gain = now.output * scale;
        // Tap before the loop filter, so switching between frozen and
        // decaying changes what recirculates, never what is heard now.
        std::array<float, N> taps;

        if (glideRemaining == 0 && depthNow == 0.0f && (frozen || depthTarget == 0.0f))
            readFixed (taps);
        else
            readMoving (taps);

        for (std::size_t i = 0; i < N; ++i)
            v[i] = taps[i] * now.gain[i];

        for (std::size_t k = 0; k < numOutputs; ++k)
        {
            float y = 0.0f;

            for (std::size_t i = 0; i < N; ++i)
                y += outputTaps[k][i] * taps[i];

            outputs[k][n] = y * gain;
        }

        for (std::size_t s = 0; s < S; ++s)
        {
            // Distinct arrays, so the compiler runs the sixteen lines in SIMD without
            // checking at run time whether they overlap.
            float* __restrict s1 = z1[s].data();
            float* __restrict s2 = z2[s].data();
            float* __restrict x0 = v.data();
            const float* __restrict b0 = now.b0[s].data();
            const float* __restrict b1 = now.b1[s].data();
            const float* __restrict b2 = now.b2[s].data();
            const float* __restrict a1 = now.a1[s].data();
            const float* __restrict a2 = now.a2[s].data();

            for (std::size_t i = 0; i < N; ++i)
            {
                const auto x = x0[i];
                const auto y = b0[i] * x + s1[i];
                s1[i] = b1[i] * x - a1[i] * y + s2[i];
                s2[i] = b2[i] * x - a2[i] * y;
                x0[i] = y;
            }
        }

        if (shimmerActive())
            shimmer (v);

        hadamard (v);

        auto a = inL[n], b = inR[n];

        if (diffuserOn)
            diffuse (a, b);

        for (std::size_t i = 0; i < N; ++i)
            buffer[i * capacity + write] = 0.25f * v[i] + inLeft[i] * a + inRight[i] * b;

        // While nothing comes in, the dying tail goes to silence once it is far too quiet
        // to matter (200 dB down, 56 dB under a 24-bit file's quietest step) rather than
        // after the half a minute or more it takes to fall out of float's range, and the
        // count runs of how long only silence has gone round the loop.
        if (inputSilent)
        {
            bool wroteSilence = true;

            for (std::size_t i = 0; i < N; ++i)
            {
                auto& w = buffer[i * capacity + write];

                if (std::abs (w) < 1.0e-10f)
                    w = 0.0f;

                wroteSilence = wroteSilence && w == 0.0f;
            }

            quietWrites = wroteSilence ? std::min (quietWrites + 1, capacity) : 0;
        }

        write = (write + 1) & mask;
    }

    if (! inputSilent)
        quietWrites = 0;

    keepPhasorsRound();

    // Flush state too small to matter, so a dying tail leaves no denormals.
    const auto flush = [] (auto& state) noexcept
    {
        for (auto& lines : state)
            for (auto& z : lines)
                if (std::abs (z) < 1.0e-20f)
                    z = 0.0f;
    };

    flush (z1);
    flush (z2);
    flush (shiftZ1);
    flush (shiftZ2);
}

//==============================================================================
LivingTailDesign designLivingTail (const ImpulseResponseRequest& request, const ImpulseResponseSet& responses)
{
    LivingTailDesign d;
    d.sampleRate = request.sampleRate;

    const auto sr = request.sampleRate;
    double W, D, H;

    if (request.recorded != nullptr)
    {
        // A loaded response: the shoebox its analysis estimated, resized.
        const auto& room = request.recorded->room;
        const auto scale = sizeScale (request);
        W = room.width * scale, D = room.depth * scale, H = room.height * scale;
    }
    else
    {
        const auto room = roomMetresOf (request);
        W = room.width, D = room.depth, H = room.height;
    }

    const auto volume = W * D * H;
    const auto surface = 2.0 * (W * D + W * H + D * H);

    // Delays spread around the room's mean free path, on distinct primes so
    // no two lines share a resonance.
    const auto meanFreePath = 4.0 * volume / surface / speedOfSound;
    auto shortest = std::clamp (0.45 * meanFreePath, 0.011, 0.05);
    auto longest = std::clamp (1.5 * meanFreePath, shortest * 2.2, 0.15);

    // An algorithm's density scales the lines: denser is shorter, so echoes
    // follow one another sooner; sparser is longer and grainier. Its diffuser
    // smears the first echoes.
    if (request.algorithmic)
    {
        const auto density = std::clamp (static_cast<double> (request.densityPercent), 0.0, 100.0) / 100.0;
        const auto scale = std::pow (2.0, 1.0 - 2.0 * density); // 2 .. 0.5
        shortest = std::clamp (shortest * scale, 0.004, 0.08);
        longest = std::clamp (longest * scale, shortest * 2.2, 0.18);
        d.diffused = true;
        d.diffusion = static_cast<float> (std::clamp (static_cast<double> (request.diffusionPercent), 0.0, 100.0) / 100.0);
    }
    std::size_t previous = 0;

    for (std::size_t i = 0; i < N; ++i)
    {
        const auto t = shortest * std::pow (longest / shortest, static_cast<double> (i) / static_cast<double> (N - 1));
        auto length = std::max (previous + 1, static_cast<std::size_t> (std::lround (t * sr)));

        while (! isPrime (length))
            ++length;

        d.delays[i] = previous = length;
    }

    // One network feeds both sides, so it decays at the mean of their rates.
    const auto rt = decayFor (request, 0.5);

    d.releaseSeconds = static_cast<float> (std::clamp (0.5 * (rt[3] + rt[4]), 0.3, 10.0));

    // How a 1 dB shelf at each band edge reads at every band centre. The
    // shelves overlap, so solving this system makes the cascade hit each
    // band's target exactly rather than approximately.
    std::array<std::array<double, 8>, 8> interaction {};

    for (std::size_t k = 0; k < S; ++k)
    {
        const auto shelf = Biquad::lowShelf (sr, shelfEdge (k), 1.0);

        for (std::size_t j = 0; j < 8; ++j)
            interaction[j][k] = Biquad::magnitudeDb (shelf, sr, decayBandCentres[j]);
    }

    for (std::size_t j = 0; j < 8; ++j)
        interaction[j][S] = 1.0; // broadband gain

    for (std::size_t i = 0; i < N; ++i)
    {
        std::array<double, 8> target {};

        for (std::size_t b = 0; b < 8; ++b)
        {
            target[b] = -60.0 * static_cast<double> (d.delays[i]) / (rt[b] * sr);
            d.bandLossDb[i][b] = static_cast<float> (target[b]);
        }

        // The shelves turn over gradually, so a band can be only so much
        // lossier than its neighbours: asked for a steeper step, the cascade
        // overshoots between the band centres. Steeper steps become less loss
        // in the lossier band.
        for (int pass = 0; pass < 2; ++pass)
        {
            for (std::size_t b = 1; b < 8; ++b)
                target[b] = std::max (target[b], target[b - 1] - maxStepDb);

            for (std::size_t b = 7; b-- > 0;)
                target[b] = std::max (target[b], target[b + 1] - maxStepDb);
        }

        // A band centred above Nyquist has no frequencies to fit, and its row
        // would alias onto a lower band's and leave the system singular. It
        // pins the shelf just below it to 0 dB instead, which the bands still
        // in range never hear.
        auto system = interaction;

        for (std::size_t b = 1; b < 8; ++b)
        {
            if (static_cast<double> (decayBandCentres[b]) > 0.5 * sr)
            {
                system[b].fill (0.0);
                system[b][b - 1] = 1.0;
                target[b] = 0.0;
            }
        }

        const auto x = solve (system, target);

        for (std::size_t k = 0; k < S; ++k)
            d.shelves[i][k] = Biquad::lowShelf (sr, shelfEdge (k), x[k]);

        // Between the centres, and beyond the outer ones where the cascade
        // keeps the curve's slope, the loop can still come out less lossy than
        // any band asked for, or gain outright and grow without end. Nowhere may
        // it ring for more than twice the longest decay asked for.
        auto broadbandDb = x[S];
        double loudest = -1000.0;

        for (double f = 10.0; f < 0.5 * sr; f *= 1.05)
        {
            auto db = broadbandDb;

            for (const auto& shelf : d.shelves[i])
                db += Biquad::magnitudeDb (shelf, sr, f);

            loudest = std::max (loudest, db);
        }

        const auto limit = 0.5 * *std::max_element (target.begin(), target.end());

        if (loudest > limit)
            broadbandDb -= loudest - limit;

        d.broadband[i] = static_cast<float> (std::pow (10.0, broadbandDb / 20.0));
    }

    // The first echo leaves after the shortest line; the input waits for the
    // rest of the mixing time.
    const auto mixingTime = std::clamp (std::sqrt (volume) / 1000.0, 0.01, 0.2);
    d.inputDelaySeconds = static_cast<float> (std::clamp (mixingTime - static_cast<double> (d.delays[0]) / sr, 0.0,
                                                          LivingTail::maxInputDelaySeconds));
    d.valid = true;

    // Match the late level: play an impulse into both inputs, a source in
    // the centre, and compare its energy with what the response gives the
    // same source over the same window, just after the early reflections
    // have died away. A centred source hears the two sides' paths summed,
    // so a recording whose sides are alike late on is matched as it sounds.
    // The window starts once the tail has been round its longest line three
    // times: before that its first echoes still stand out.
    const auto settled = d.inputDelaySeconds + 3.0 * static_cast<double> (d.delays[N - 1]) / sr;
    const auto from = static_cast<std::size_t> (std::max (2.0 * mixingTime, settled) * sr);
    const auto to = from + static_cast<std::size_t> (0.15 * sr);

    LivingTail probe;
    probe.prepare (sr);
    probe.setDesign (d);

    std::vector<float> impulse (to, 0.0f), l (to), r (to);
    impulse[static_cast<std::size_t> (std::lround (d.inputDelaySeconds * sr))] = 1.0f; // as the reverb feeds it
    probe.process (impulse.data(), impulse.data(), l.data(), r.data(), to);

    double tailEnergy = 0.0, roomEnergy = 0.0;

    for (auto n = from; n < to; ++n)
        tailEnergy += static_cast<double> (l[n]) * l[n] + static_cast<double> (r[n]) * r[n];

    const auto& p = responses.paths;

    for (auto n = from; n < std::min (to, responses.length()); ++n)
    {
        const auto left = static_cast<double> (p[ImpulseResponseSet::leftToLeft][n]) + p[ImpulseResponseSet::rightToLeft][n];
        const auto right = static_cast<double> (p[ImpulseResponseSet::leftToRight][n]) + p[ImpulseResponseSet::rightToRight][n];
        roomEnergy += left * left + right * right;
    }

    d.outputGain = tailEnergy > 0.0 && roomEnergy > 0.0 ? static_cast<float> (std::sqrt (roomEnergy / tailEnergy)) : 0.0f;
    return d;
}

double LivingTailDesign::ringSeconds() const noexcept
{
    if (! valid || sampleRate <= 0.0)
        return 0.0;

    auto longest = 0.0;

    for (std::size_t i = 0; i < numLines; ++i)
        for (const auto loss : bandLossDb[i])
            if (loss < 0.0f)
                longest = std::max (longest, -60.0 / static_cast<double> (loss) * static_cast<double> (delays[i]) / sampleRate);

    return std::min (longest, 600.0);
}

ImpulseResponseSet livingTailResponse (const LivingTailDesign& design, std::size_t length, float movement, float movementRateHz, double movedSeconds)
{
    ImpulseResponseSet set;
    set.sampleRate = design.sampleRate;

    const auto click = static_cast<std::size_t> (std::lround (design.inputDelaySeconds * design.sampleRate));
    const std::vector<float> silence (length, 0.0f);
    auto input = silence;

    if (click < length)
        input[click] = 1.0f;

    // Paths are left to left, left to right, right to left, right to right.
    for (std::size_t from = 0; from < 2; ++from)
    {
        auto& left = set.paths[2 * from];
        auto& right = set.paths[2 * from + 1];
        left.assign (length, 0.0f);
        right.assign (length, 0.0f);

        LivingTail tail;
        tail.prepare (design.sampleRate);
        tail.setDesign (design);

        if (movement > 0.0f)
        {
            tail.setMovement (movement, movementRateHz);

            for (auto before = static_cast<std::size_t> (movedSeconds * design.sampleRate); before > 0;)
            {
                const auto some = std::min (before, length);
                tail.process (silence.data(), silence.data(), left.data(), right.data(), some);
                before = some > 0 ? before - some : 0;
            }
        }

        tail.process (from == 0 ? input.data() : silence.data(), from == 0 ? silence.data() : input.data(),
                      left.data(), right.data(), length);
    }

    return set;
}

float applyLivingBlend (ImpulseResponseSet& responses, float livingPercent, double mixingTimeSeconds)
{
    const auto angle = std::clamp (static_cast<double> (livingPercent), 0.0, 100.0) / 100.0 * std::numbers::pi / 2.0;

    if (angle <= 0.0 || responses.sampleRate <= 0.0)
        return 0.0f;

    const auto lateGain = std::cos (angle);
    const auto tm = std::max (mixingTimeSeconds, 0.001);

    for (auto& path : responses.paths)
    {
        for (std::size_t n = 0; n < path.size(); ++n)
        {
            const auto w = bands::raisedCosine ((static_cast<double> (n) / responses.sampleRate - tm) / tm);
            path[n] *= static_cast<float> (1.0 - w + lateGain * w);
        }
    }

    return static_cast<float> (std::sin (angle));
}

std::vector<float> lateShares (double sampleRate, double mixingTimeSeconds)
{
    const auto tm = std::max (mixingTimeSeconds, 0.001);
    std::vector<float> shares (static_cast<std::size_t> (std::ceil (2.0 * tm * sampleRate)));

    for (std::size_t n = 0; n < shares.size(); ++n)
        shares[n] = static_cast<float> (bands::raisedCosine ((static_cast<double> (n) / sampleRate - tm) / tm));

    return shares;
}

} // namespace drenched
