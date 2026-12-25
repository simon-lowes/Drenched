#include "drenched/RecordedResponse.h"
#include "drenched/Spaces.h"
#include "Bands.h"
#include "Denormals.h"
#include "Noise.h"

#include <CDSPResampler.h>
#include <pffft/pffft.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>
#include <new>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace drenched
{

namespace
{

constexpr double leadSeconds = 0.001;       // kept before the direct sound
constexpr double maxSeconds = 30.0;         // longer recordings are cut here
constexpr double endFadeSeconds = 0.05;
constexpr double windowSeconds = 0.01;      // envelope resolution for finding the noise floor
constexpr double minimumRangeDb = 25.0;     // less decay than this is not an impulse response
constexpr double maxBoostDb = 30.0;         // how far stretching a decay may lift the tail
constexpr double defaultEarlyLateAngle = 0.55 * std::numbers::pi / 2.0;
constexpr double maxColourDb = 12.0;        // how far Size may correct a band's level

std::size_t samplesOf (double seconds, double sampleRate) noexcept
{
    return static_cast<std::size_t> (std::lround (seconds * sampleRate));
}

double totalEnergy (const ImpulseResponseSet& set) noexcept
{
    double sum = 0.0;

    for (const auto& p : set.paths)
        sum += bands::energyOf (p);

    return sum;
}

/** Scales the set to the given energy (unit by default), and returns the gain it used. */
float normalise (ImpulseResponseSet& set, double energy = 1.0) noexcept
{
    const auto total = totalEnergy (set);

    if (total <= 0.0)
        return 1.0f;

    const auto gain = static_cast<float> (std::sqrt (energy / total));

    for (auto& p : set.paths)
        for (auto& v : p)
            v *= gain;

    return gain;
}

void resize (ImpulseResponseSet& set, std::size_t length)
{
    for (auto& p : set.paths)
        p.resize (length, 0.0f);
}

void fadeOut (ImpulseResponseSet& set, std::size_t fade) noexcept
{
    const auto length = set.length();
    fade = std::min (fade, length);

    for (auto& p : set.paths)
        for (std::size_t n = 0; n < fade; ++n)
            p[length - 1 - n] *= static_cast<float> (bands::raisedCosine (static_cast<double> (n) / static_cast<double> (fade)));
}

/** Energy of all four paths together, in windows of `window` samples. */
std::vector<double> envelope (const ImpulseResponseSet& set, std::size_t window)
{
    const auto length = set.length();
    std::vector<double> env ((length + window - 1) / window, 0.0);

    for (const auto& p : set.paths)
        for (std::size_t n = 0; n < length; ++n)
            env[n / window] += static_cast<double> (p[n]) * p[n];

    return env;
}

/** Where the recording sinks into its noise floor, or where it falls
    silent. Throws if it never decays enough to be an impulse response. */
std::size_t usefulLength (const ImpulseResponseSet& set)
{
    const auto window = std::max<std::size_t> (1, samplesOf (windowSeconds, set.sampleRate));
    const auto env = envelope (set, window);
    const auto peak = *std::max_element (env.begin(), env.end());

    // The noise floor: the mean level of the last tenth.
    const auto tailWindows = std::max<std::size_t> (1, env.size() / 10);
    const auto noise = std::accumulate (env.end() - static_cast<std::ptrdiff_t> (tailWindows), env.end(), 0.0)
                     / static_cast<double> (tailWindows);

    const auto rangeDb = 10.0 * std::log10 (peak / std::max (noise, peak * 1.0e-30));

    if (rangeDb < minimumRangeDb)
        throw std::invalid_argument ("This doesn't sound like an impulse response: its level never falls far "
                                     "enough. Load a recording of a room's response to a click or sweep.");

    // A clean, digital tail: cut only the silence at the very end.
    // Otherwise stop where the room falls to 10 dB above the noise.
    const auto threshold = rangeDb > 100.0 ? peak * 1.0e-14 : noise * 10.0;

    auto last = env.size();

    while (last > 0 && env[last - 1] <= threshold)
        --last;

    return std::min (set.length(), std::max<std::size_t> (1, last) * window);
}

/** Abel and Huang's normalised echo density: the fraction of samples in a
    sliding window that stand out from the window's standard deviation,
    relative to Gaussian noise. It reaches 1 once the reflections are dense
    enough to be heard as a diffuse tail: the mixing time. */
double mixingTime (const ImpulseResponseSet& set)
{
    const auto sr = set.sampleRate;
    const auto length = set.length();
    const auto window = samplesOf (0.02, sr);
    const auto hop = std::max<std::size_t> (1, samplesOf (0.001, sr));
    const auto gaussianShare = std::erfc (1.0 / std::numbers::sqrt2);
    const auto searchEnd = std::min (length, samplesOf (0.25, sr) + window);

    std::vector<float> mono (searchEnd);

    for (std::size_t n = 0; n < searchEnd; ++n)
        mono[n] = set.paths[0][n] + set.paths[3][n];

    for (std::size_t start = samplesOf (0.005, sr); start + window <= searchEnd; start += hop)
    {
        double sumSquares = 0.0;

        for (std::size_t n = start; n < start + window; ++n)
            sumSquares += static_cast<double> (mono[n]) * mono[n];

        const auto deviation = std::sqrt (sumSquares / static_cast<double> (window));
        std::size_t outliers = 0;

        for (std::size_t n = start; n < start + window; ++n)
            if (std::abs (mono[n]) > deviation)
                ++outliers;

        const auto density = static_cast<double> (outliers) / static_cast<double> (window) / gaussianShare;

        if (density >= 1.0)
            return std::clamp ((static_cast<double> (start) + 0.5 * static_cast<double> (window)) / sr, 0.01, 0.2);
    }

    return 0.2;
}

/** A shoebox of the volume the mixing time implies (mixing time in seconds
    is about the square root of the volume in cubic metres, over 1000). */
void estimateRoom (RoomAnalysis& room)
{
    const auto volume = std::clamp (std::pow (static_cast<double> (room.mixingTimeSeconds) * 1000.0, 2.0), 30.0, 60000.0);
    constexpr double w = 1.0, d = 1.4, h = 0.55;
    const auto k = std::cbrt (volume / (w * d * h));
    room.width = static_cast<float> (w * k);
    room.depth = static_cast<float> (d * k);
    room.height = static_cast<float> (h * k);
}

double fitT20 (const std::vector<double>& energy, double sampleRate)
{
    std::vector<double> schroeder (energy.size());
    double sum = 0.0;

    for (std::size_t n = energy.size(); n-- > 0;)
    {
        sum += energy[n];
        schroeder[n] = sum;
    }

    if (sum <= 0.0)
        return std::nan ("");

    // Fit between -5 and -25 dB; fall back to -5 to -15 dB (T10) for a
    // band with little range.
    for (const auto bottom : { -25.0, -15.0 })
    {
        double st = 0.0, sd = 0.0, stt = 0.0, std2 = 0.0;
        double count = 0.0;

        for (std::size_t n = 0; n < energy.size(); ++n)
        {
            const auto level = 10.0 * std::log10 (std::max (schroeder[n], 1.0e-300) / sum);

            if (level < bottom)
                break;

            if (level <= -5.0)
            {
                const auto t = static_cast<double> (n) / sampleRate;
                st += t;
                sd += level;
                stt += t * t;
                std2 += t * level;
                count += 1.0;
            }
        }

        const auto denominator = count * stt - st * st;

        if (count > 8.0 && denominator > 0.0)
        {
            const auto slope = (count * std2 - st * sd) / denominator; // dB per second

            if (slope < 0.0)
                return -60.0 / slope;
        }
    }

    return std::nan ("");
}

/** Tilts the decay of every frequency by short-time Fourier analysis and
    resynthesis (square-root Hann windows, 75% overlap), the inverse of how
    the bundled spaces are synthesised. `tilt` is the change in log10 gain
    per second at each band centre, interpolated between them on a log
    frequency axis; `offset` is a fixed change in log10 gain, in the same
    way. Working bin by bin keeps a band's new decay from being
    masked by its neighbours, which a filter bank cannot. With no tilt the
    signal comes back unchanged (to rounding). */
std::vector<float> tiltDecay (const std::vector<float>& x, const std::array<double, 8>& tilt, const std::array<double, 8>& offset,
                              double lead, double sampleRate)
{
    std::size_t frame = 256;

    while (static_cast<double> (frame) < 0.021 * sampleRate)
        frame *= 2;

    const auto hop = frame / 4;
    const auto bins = frame / 2;
    const auto ceiling = maxBoostDb / 20.0;

    std::unique_ptr<PFFFT_Setup, void (*) (PFFFT_Setup*)> setup (pffft_new_setup (static_cast<int> (frame), PFFFT_REAL), pffft_destroy_setup);
    std::unique_ptr<float, void (*) (void*)> buffer (static_cast<float*> (pffft_aligned_malloc (frame * sizeof (float))), pffft_aligned_free);
    std::unique_ptr<float, void (*) (void*)> spectrum (static_cast<float*> (pffft_aligned_malloc (frame * sizeof (float))), pffft_aligned_free);
    std::unique_ptr<float, void (*) (void*)> work (static_cast<float*> (pffft_aligned_malloc (frame * sizeof (float))), pffft_aligned_free);

    if (setup == nullptr || buffer == nullptr || spectrum == nullptr || work == nullptr)
        throw std::bad_alloc();

    std::vector<float> window (frame);

    for (std::size_t n = 0; n < frame; ++n)
        window[n] = static_cast<float> (std::sin (std::numbers::pi * (static_cast<double> (n) + 0.5) / static_cast<double> (frame)));

    std::vector<double> perBin (bins + 1), offsetPerBin (bins + 1);

    for (std::size_t k = 0; k <= bins; ++k)
    {
        const auto f = static_cast<double> (k) * sampleRate / static_cast<double> (frame);
        perBin[k] = bands::atFrequency (tilt, f);
        offsetPerBin[k] = bands::atFrequency (offset, f);
    }

    // Pad by a frame each side so every sample is covered by full overlap.
    const auto length = x.size();
    std::vector<float> padded (length + 2 * frame, 0.0f), out (length + 2 * frame, 0.0f);
    std::copy (x.begin(), x.end(), padded.begin() + static_cast<std::ptrdiff_t> (frame));

    const auto norm = 1.0f / (static_cast<float> (frame) * 2.0f); // inverse FFT scale and Hann overlap sum

    // Each bin's gain, 10^(offset + tilt * seconds) up to the ceiling. Once the
    // frames are past the lead, seconds grows by one hop per frame, so the gain
    // grows by a fixed factor per frame: a multiply instead of a pow per bin.
    const auto hopSeconds = static_cast<double> (hop) / sampleRate;
    const auto most = std::pow (10.0, ceiling);
    std::vector<double> gain (bins + 1), growth (bins + 1);

    for (std::size_t k = 0; k <= bins; ++k)
        growth[k] = std::pow (10.0, perBin[k] * hopSeconds);

    auto started = false;

    for (std::size_t pos = 0; pos + frame <= padded.size(); pos += hop)
    {
        for (std::size_t n = 0; n < frame; ++n)
            buffer.get()[n] = padded[pos + n] * window[n];

        pffft_transform_ordered (setup.get(), buffer.get(), spectrum.get(), work.get(), PFFFT_FORWARD);

        const auto centre = static_cast<double> (pos + frame / 2) - static_cast<double> (frame) - lead;
        const auto seconds = std::max (0.0, centre / sampleRate);

        if (! started || seconds <= 0.0)
        {
            for (std::size_t k = 0; k <= bins; ++k)
                gain[k] = std::pow (10.0, offsetPerBin[k] + perBin[k] * seconds);

            started = seconds > 0.0;
        }
        else
        {
            for (std::size_t k = 0; k <= bins; ++k)
                gain[k] *= growth[k];
        }

        const auto gainAt = [&] (std::size_t k) { return static_cast<float> (std::min (most, gain[k])); };

        auto* sp = spectrum.get();
        sp[0] *= gainAt (0);
        sp[1] *= gainAt (bins);

        for (std::size_t k = 1; k < bins; ++k)
        {
            const auto g = gainAt (k);
            sp[2 * k] *= g;
            sp[2 * k + 1] *= g;
        }

        pffft_transform_ordered (setup.get(), spectrum.get(), buffer.get(), work.get(), PFFFT_BACKWARD);

        for (std::size_t n = 0; n < frame; ++n)
            out[pos + n] += buffer.get()[n] * window[n] * norm;
    }

    return { out.begin() + static_cast<std::ptrdiff_t> (frame), out.begin() + static_cast<std::ptrdiff_t> (frame + length) };
}


/** Plays the response back `scale` times slower: every reflection arrives
    that much later and echoes thin out as they would in a room that much
    bigger. Pitch drops with it, which the caller corrects. The direct sound
    stays where it was. */
ImpulseResponseSet stretchTime (const ImpulseResponseSet& set, double scale)
{
    const auto sr = set.sampleRate;
    const auto length = set.length();
    const auto stretched = static_cast<std::size_t> (std::ceil (static_cast<double> (length) * scale));
    const auto lead = static_cast<double> (samplesOf (leadSeconds, sr));
    const auto moved = static_cast<std::ptrdiff_t> (std::lround (lead * scale - lead));

    ImpulseResponseSet out;
    out.sampleRate = sr;

    for (std::size_t p = 0; p < 4; ++p)
    {
        auto& path = out.paths[p];
        path.assign (stretched, 0.0f);

        if (bands::energyOf (set.paths[p]) > 0.0)
        {
            r8b::CDSPResampler24 resampler (sr, sr * scale, 8192);
            resampler.oneshot (set.paths[p].data(), static_cast<int> (length), path.data(), static_cast<int> (stretched));
        }

        if (moved > 0)
            path.erase (path.begin(), path.begin() + moved);
        else if (moved < 0)
            path.insert (path.begin(), static_cast<std::size_t> (-moved), 0.0f);
    }

    const auto shortest = std::min_element (out.paths.begin(), out.paths.end(), [] (const auto& a, const auto& b) { return a.size() < b.size(); })->size();
    resize (out, shortest);
    return out;
}

/** Each octave band's power over the response's first `seconds`. */
std::array<double, 8> startColour (const ImpulseResponseSet& set, double seconds)
{
    const auto sr = set.sampleRate;
    const auto end = std::min (set.length(), samplesOf (leadSeconds + seconds, sr));
    const auto margin = std::min (set.length(), end + samplesOf (0.02, sr)); // room for the filters to settle
    std::array<double, 8> power {};

    for (const auto& path : set.paths)
    {
        if (bands::energyOf (path) <= 0.0)
            continue;

        const auto split = bands::split ({ path.begin(), path.begin() + static_cast<std::ptrdiff_t> (margin) }, sr);

        for (std::size_t b = 0; b < 8; ++b)
            for (std::size_t n = 0; n < end; ++n)
                power[b] += static_cast<double> (split[b][n]) * split[b][n];
    }

    for (auto& p : power)
        p /= seconds;

    return power;
}
} // namespace

std::array<float, 8> measureDecay (const std::array<std::vector<float>, 4>& paths, double sampleRate)
{
    const auto length = paths[0].size();
    const auto window = std::max<std::size_t> (1, samplesOf (windowSeconds, sampleRate));

    // One band at a time, as bands::split() does it but across the paths at
    // once, so only one band's energy is held: all eight came to 96 bytes a
    // sample, over a gigabyte for 30 seconds at 384 kHz. A path that repeats
    // an earlier one (stereo files fill four paths from two channels) shares
    // its bands.
    std::array<std::size_t, 4> sameAs {};

    for (std::size_t p = 0; p < 4; ++p)
    {
        sameAs[p] = p;

        for (std::size_t q = 0; q < p; ++q)
            if (sameAs[q] == q && paths[q] == paths[p])
            {
                sameAs[p] = q;
                break;
            }
    }

    std::array<bool, 4> heard {};

    for (std::size_t p = 0; p < 4; ++p)
        heard[p] = bands::energyOf (paths[p]) > 0.0;

    // What is left of each path above the bands taken so far, and its next band.
    std::array<std::vector<float>, 4> rest, low;

    for (std::size_t p = 0; p < 4; ++p)
        if (heard[p] && sameAs[p] == p)
            rest[p] = paths[p];

    std::array<double, 8> rt {};
    std::vector<double> e;

    for (std::size_t b = 0; b < 8; ++b)
    {
        e.assign (length, 0.0);

        for (std::size_t p = 0; p < 4; ++p)
        {
            if (heard[p] && sameAs[p] == p && b < bands::crossovers.size())
            {
                bands::zeroPhaseLowPass (rest[p], low[p], bands::crossovers[b], sampleRate);

                for (std::size_t n = 0; n < length; ++n)
                    rest[p][n] -= low[p][n];
            }
        }

        for (std::size_t p = 0; p < 4; ++p)
        {
            if (! heard[p])
                continue;

            const auto& split = b < bands::crossovers.size() ? low[sameAs[p]] : rest[sameAs[p]];

            for (std::size_t n = 0; n < length; ++n)
                e[n] += static_cast<double> (split[n]) * split[n];
        }

        // Lundeby, simplified: if the recording ends in a steady noise floor
        // (its last two twentieths are within 3 dB of each other), estimate
        // the floor there, stop integrating where the decay meets it, and
        // subtract it. A response that is still decaying at its end has no
        // floor to remove.
        const auto twentieth = std::max<std::size_t> (1, length / 20);
        const auto meanOf = [&e, twentieth] (std::size_t from)
        {
            return std::accumulate (e.begin() + static_cast<std::ptrdiff_t> (from),
                                    e.begin() + static_cast<std::ptrdiff_t> (from + twentieth), 0.0) / static_cast<double> (twentieth);
        };

        const auto last = meanOf (length - twentieth);
        const auto before = length >= 2 * twentieth ? meanOf (length - 2 * twentieth) : last;
        const auto noise = before > 0.0 && last >= 0.5 * before && last <= 2.0 * before ? 0.5 * (last + before) : 0.0;

        auto end = length;

        if (noise > 0.0)
        {
            while (end > window)
            {
                const auto mean = std::accumulate (e.begin() + static_cast<std::ptrdiff_t> (end - window),
                                                   e.begin() + static_cast<std::ptrdiff_t> (end), 0.0) / static_cast<double> (window);

                if (mean > 2.0 * noise)
                    break;

                end -= window;
            }
        }

        e.resize (end);

        for (auto& v : e)
            v = std::max (0.0, v - noise);

        rt[b] = fitT20 (e, sampleRate);
    }

    // A band that could not be measured takes its neighbour's value.
    for (std::size_t pass = 0; pass < 8; ++pass)
        for (std::size_t b = 0; b < 8; ++b)
            if (std::isnan (rt[b]))
                rt[b] = b > 0 && ! std::isnan (rt[b - 1]) ? rt[b - 1] : (b < 7 ? rt[b + 1] : std::nan (""));

    std::array<float, 8> out {};

    for (std::size_t b = 0; b < 8; ++b)
        out[b] = std::isnan (rt[b]) ? 1.0f : static_cast<float> (std::clamp (rt[b], 0.1, 20.0));

    return out;
}

std::array<float, 2> foldDownGains (const Speaker& speaker) noexcept
{
    if (speaker.lfe)
        return { 0.0f, 0.0f };

    // Constant-power pan by how far to the side the speaker is: the stereo
    // pair's own positions go fully to their side, the centre to both.
    constexpr auto radians = static_cast<float> (std::numbers::pi / 180.0);
    const auto side = std::clamp (std::sin (speaker.azimuth * radians) / 0.5f, -1.0f, 1.0f);
    const auto angle = (side + 1.0f) * static_cast<float> (std::numbers::pi / 4.0);
    const auto level = speaker.isFront() ? 1.0f : std::numbers::sqrt2_v<float> / 2.0f;
    return { level * std::cos (angle), level * std::sin (angle) };
}

ImpulseResponseSet foldDown (const std::vector<std::vector<float>>& channels, const SpeakerLayout& layout, double sampleRate)
{
    using P = ImpulseResponseSet::Path;
    ImpulseResponseSet stereo;
    stereo.sampleRate = sampleRate;

    if (layout.empty() || channels.size() < layout.size())
        return stereo;

    auto length = channels[0].size();

    for (const auto& c : channels)
        length = std::min (length, c.size());

    for (std::size_t source = 0; source < std::min<std::size_t> (2, channels.size() / layout.size()); ++source)
    {
        std::vector<float> left (length, 0.0f), right (length, 0.0f);

        for (std::size_t k = 0; k < layout.size(); ++k)
        {
            const auto [toLeft, toRight] = foldDownGains (layout[k]);
            const auto& c = channels[source * layout.size() + k];

            for (std::size_t n = 0; n < length; ++n)
            {
                left[n] += toLeft * c[n];
                right[n] += toRight * c[n];
            }
        }

        // The left source's, and the right input's too until a source of its own takes its place.
        if (source == 0)
        {
            stereo.paths[P::leftToLeft] = left;
            stereo.paths[P::leftToRight] = right;
        }

        stereo.paths[P::rightToLeft] = std::move (left);
        stereo.paths[P::rightToRight] = std::move (right);
    }

    return stereo;
}

namespace
{

/** A seed for the noise a recording's end is made with, from what is in the file: nothing
    worked out from it, which could differ in its last digit from one computer to another. */
std::uint64_t seedOf (const std::vector<std::vector<float>>& channels) noexcept
{
    auto seed = static_cast<std::uint64_t> (channels.size());

    for (const auto& channel : channels)
        for (std::size_t n = 0; n < channel.size(); n += 1 + channel.size() / 64)
            seed = Noise::mixed (seed ^ std::bit_cast<std::uint32_t> (channel[n])) + n;

    return seed;
}

/** prepareRecordedResponse(), or with `ambisonic` the same for four AmbiX channels, or
    eight for a source on each side. */
std::shared_ptr<RecordedResponse> prepare (const std::vector<std::vector<float>>& channels, double sampleRate, std::string name,
                                           const SpeakerLayout& layout, bool ambisonic, std::optional<double> goodFor)
{
    const ScopedFlushDenormals flush;

    const auto count = channels.size();
    const auto surround = ! ambisonic && count != 1 && count != 2 && (count != 4 || ! layout.empty());
    const auto trueSurround = surround && count == 2 * layout.size();

    if (count == 0 || count > (trueSurround ? 2 : 1) * maxChannels || (surround && ! trueSurround && layout.size() != count))
        throw std::invalid_argument ("Drenched loads mono, stereo, four-channel (true stereo) and surround impulse responses "
                                     "up to 9.1.6. It can't tell which speaker each of this file's "
                                     + std::to_string (count) + " channels is for.");

    if (surround && layouts::countDirectional (layout) == 0)
        throw std::invalid_argument ("The file has only an LFE channel.");

    if (! (sampleRate >= 8000.0 && sampleRate <= 384000.0))
        throw std::invalid_argument ("The file's sample rate isn't one Drenched can use.");

    auto length = channels[0].size();

    for (const auto& c : channels)
        length = std::min (length, c.size());

    if (length < samplesOf (0.01, sampleRate))
        throw std::invalid_argument ("The file is too short to be an impulse response.");

    float peak = 0.0f;

    for (const auto& c : channels)
    {
        for (std::size_t n = 0; n < length; ++n)
        {
            if (! std::isfinite (c[n]))
                throw std::invalid_argument ("The file is damaged: it contains invalid samples.");

            peak = std::max (peak, std::abs (c[n]));
        }
    }

    if (peak < 1.0e-6f)
        throw std::invalid_argument ("The file is silent.");

    auto recorded = std::make_shared<RecordedResponse>();
    recorded->name = std::move (name);
    recorded->channels = static_cast<int> (count);

    auto& set = recorded->responses;
    set.sampleRate = sampleRate;

    using P = ImpulseResponseSet::Path;
    const auto source = [&] (std::size_t c) { return std::vector<float> (channels[c].begin(), channels[c].begin() + static_cast<std::ptrdiff_t> (length)); };

    if (ambisonic)
    {
        // Eight channels: a capture of a source on each side (prepareSpotCapture), heard
        // in true stereo, each source's capture to both sides.
        const auto sources = count >= 8 ? std::size_t { 2 } : std::size_t { 1 };

        for (std::size_t s = 0; s < sources; ++s)
        {
            const std::vector<std::vector<float>> capture (channels.begin() + static_cast<std::ptrdiff_t> (4 * s),
                                                           channels.begin() + static_cast<std::ptrdiff_t> (4 * s + 4));
            auto left = virtualMicrophone (capture, Speaker { -ambisonicStereoAzimuth, 0.0f }, ambisonicPattern);
            auto right = virtualMicrophone (capture, Speaker { ambisonicStereoAzimuth, 0.0f }, ambisonicPattern);
            left.resize (length);
            right.resize (length);

            if (sources == 1)
            {
                set.paths[P::rightToLeft] = left;
                set.paths[P::rightToRight] = right;
            }

            set.paths[s == 0 ? P::leftToLeft : P::rightToLeft] = std::move (left);
            set.paths[s == 0 ? P::leftToRight : P::rightToRight] = std::move (right);
        }

        for (std::size_t c = 0; c < 4 * sources; ++c)
            recorded->speakers.push_back (source (c));

        recorded->ambisonic = true;
    }
    else if (surround)
    {
        set = foldDown (channels, layout, sampleRate);

        for (std::size_t c = 0; c < count; ++c)
            recorded->speakers.push_back (source (c));

        recorded->layout = layout;
    }
    else if (count == 1)
    {
        set.paths[P::leftToLeft] = source (0);
        set.paths[P::rightToRight] = source (0);
        set.paths[P::leftToRight].assign (length, 0.0f);
        set.paths[P::rightToLeft].assign (length, 0.0f);
    }
    else if (count == 2)
    {
        set.paths[P::leftToLeft] = source (0);
        set.paths[P::rightToLeft] = source (0);
        set.paths[P::leftToRight] = source (1);
        set.paths[P::rightToRight] = source (1);
    }
    else
    {
        for (std::size_t c = 0; c < 4; ++c)
            set.paths[c] = source (c);
    }

    // Trim the silence before the direct sound (the first sound within 20 dB
    // of the peak, on any path), keeping the paths' relative timing.
    auto onset = length;

    const auto findOnset = [&] (const std::vector<float>& p)
    {
        for (std::size_t n = 0; n < std::min (onset, length); ++n)
            if (std::abs (p[n]) >= 0.1f * peak)
            {
                onset = std::min (onset, n);
                break;
            }
    };

    for (const auto& p : set.paths)
        findOnset (p);

    for (const auto& p : recorded->speakers)
        findOnset (p);

    const auto start = onset > samplesOf (leadSeconds, sampleRate) ? onset - samplesOf (leadSeconds, sampleRate) : 0;

    for (auto& p : set.paths)
        p.erase (p.begin(), p.begin() + static_cast<std::ptrdiff_t> (start));

    for (auto& p : recorded->speakers)
        p.erase (p.begin(), p.begin() + static_cast<std::ptrdiff_t> (start));

    // Measure the decay while the noise floor is still there to be estimated.
    recorded->room.decaySeconds = measureDecay (set.paths, sampleRate);

    // And how it ends, while there is all of it. What is good well after the cut is kept for
    // that end.
    const auto used = std::min (usefulLength (set), samplesOf (maxSeconds, sampleRate));
    const auto lead = std::min (samplesOf (leadSeconds, sampleRate), onset);
    auto& ending = recorded->ending;
    ending = measureRecordedEnd (set, used, static_cast<double> (lead), recorded->room.decaySeconds, goodFor);
    ending.seed = seedOf (channels);
    const auto good = std::min (lead + samplesOf (ending.playsUntil(), sampleRate), samplesOf (maxSeconds, sampleRate));
    const auto keepsMore = ending.audible && good + samplesOf (endFadeSeconds, sampleRate) > used;

    if (keepsMore)
    {
        recorded->longResponses = set;
        recorded->longSpeakers = recorded->speakers;
        resize (recorded->longResponses, good);
    }

    ending.keepWithin (static_cast<double> ((keepsMore ? good : used) - std::min (used, lead)) / sampleRate, keepsMore ? 0.0 : endFadeSeconds);

    resize (set, used);
    fadeOut (set, std::min (samplesOf (endFadeSeconds, sampleRate), set.length() / 4));
    const auto gain = normalise (set);

    for (auto& p : recorded->longResponses.paths)
        for (auto& v : p)
            v *= gain;

    // The surround channels get the same cut, fade and gain as their fold-down.
    for (auto& p : recorded->speakers)
    {
        p.resize (set.length(), 0.0f);
        const auto fade = std::min (samplesOf (endFadeSeconds, sampleRate), set.length() / 4);

        for (std::size_t n = 0; n < p.size(); ++n)
            p[n] *= gain;

        for (std::size_t n = 0; n < fade; ++n)
            p[p.size() - 1 - n] *= static_cast<float> (bands::raisedCosine (static_cast<double> (n) / static_cast<double> (fade)));
    }

    for (auto& p : recorded->longSpeakers)
    {
        p.resize (recorded->longResponses.length(), 0.0f);

        for (auto& v : p)
            v *= gain;
    }

    recorded->room.mixingTimeSeconds = static_cast<float> (mixingTime (set));
    estimateRoom (recorded->room);

    return recorded;
}

} // namespace

std::shared_ptr<const RecordedResponse> prepareRecordedResponse (const std::vector<std::vector<float>>& channels,
                                                                 double sampleRate,
                                                                 std::string name,
                                                                 const SpeakerLayout& layout,
                                                                 std::optional<double> goodFor)
{
    return prepare (channels, sampleRate, std::move (name), layout, false, goodFor);
}

std::shared_ptr<const RecordedResponse> prepareAmbisonicResponse (const std::vector<std::vector<float>>& channels,
                                                                  double sampleRate,
                                                                  std::string name,
                                                                  AmbisonicFormat format,
                                                                  int sources,
                                                                  std::optional<double> goodFor)
{
    using Channels = std::vector<std::vector<float>>;
    const auto middle = channels.begin() + static_cast<std::ptrdiff_t> (channels.size() / 2);

    if (channels.size() > (sources == 2 ? 2 : 1) * maxChannels)
        throw std::invalid_argument ("Drenched loads B-format impulse responses with up to 16 channels.");

    if (sources == 2 && channels.size() % 2 != 0)
        throw std::invalid_argument ("A B-format recording of two speakers needs as many channels for one as for the other.");

    auto ambiX = sources == 2 ? toAmbiX (Channels (channels.begin(), middle), format) : toAmbiX (channels, format);

    if (sources == 2)
        for (auto& channel : toAmbiX (Channels (middle, channels.end()), format))
            ambiX.push_back (std::move (channel));

    auto recorded = prepare (ambiX, sampleRate, std::move (name), {}, true, goodFor);
    recorded->channels = static_cast<int> (channels.size());
    return recorded;
}

std::shared_ptr<const RecordedResponse> prepareSpotCapture (const std::vector<std::vector<float>>& ambiX,
                                                            double sampleRate,
                                                            std::string name,
                                                            std::optional<double> goodFor)
{
    if (ambiX.size() != 4 && ambiX.size() != 8)
        throw std::invalid_argument ("A spot capture has four B-format channels, or eight for a source on each side.");

    return prepare (ambiX, sampleRate, std::move (name), {}, true, goodFor);
}

ImpulseResponseSet resampleResponses (const ImpulseResponseSet& responses, double newRate)
{
    if (responses.sampleRate == newRate)
        return responses;

    const auto length = responses.length();
    const auto newLength = static_cast<std::size_t> (std::ceil (static_cast<double> (length) * newRate / responses.sampleRate));
    constexpr int block = 8192;

    ImpulseResponseSet out;
    out.sampleRate = newRate;

    for (std::size_t p = 0; p < 4; ++p)
    {
        out.paths[p].assign (newLength, 0.0f);

        if (bands::energyOf (responses.paths[p]) <= 0.0)
            continue;

        r8b::CDSPResampler24 resampler (responses.sampleRate, newRate, block);
        resampler.oneshot (responses.paths[p].data(), static_cast<int> (length), out.paths[p].data(), static_cast<int> (newLength));
    }

    return out;
}

double shapedEnergy (const RecordedResponse& recorded, const ImpulseResponseSet& resampled, const ImpulseResponseRequest& request)
{
    const auto& played = recorded.responsesFor (request.loadedEnd);
    const auto fileRate = played.sampleRate;
    const auto atFile = totalEnergy (played);

    if (request.loadedLevel == LoadedLevel::sessionRate || atFile <= 0.0 || resampled.sampleRate <= 0.0)
        return 1.0;

    const auto ratio = fileRate / resampled.sampleRate;
    return ratio * ratio * totalEnergy (resampled) / atFile;
}

ImpulseResponseSet shapeRecordedResponse (ImpulseResponseSet set, const RecordedResponse& recorded,
                                          const ImpulseResponseRequest& request, const std::array<double, 4>& sides,
                                          std::optional<double> energy, std::size_t part)
{
    if (! energy.has_value())
        energy = shapedEnergy (recorded, set, request);

    const auto sr = set.sampleRate;
    const auto lead = static_cast<double> (samplesOf (leadSeconds, sr));
    const auto seconds = [&] (std::size_t n) { return std::max (0.0, (static_cast<double> (n) - lead) / sr); };
    const auto scale = sizeScale (request);
    const auto tm = static_cast<double> (recorded.room.mixingTimeSeconds) * scale;

    // ---- Size: the room played back slower or faster, then its colour put back ----
    std::array<double, 8> offset {}; // log10 of a fixed gain change
    const auto resized = std::abs (scale - 1.0) > 1.0e-4;

    if (resized)
    {
        const auto window = std::max (0.08, 2.0 * static_cast<double> (recorded.room.mixingTimeSeconds));
        const auto before = startColour (set, window);
        set = stretchTime (set, scale);
        const auto after = startColour (set, window * scale);

        for (std::size_t b = 0; b < 8; ++b)
            if (before[b] > 0.0 && after[b] > 0.0)
                offset[b] = std::clamp (0.5 * std::log10 (before[b] / after[b]), -maxColourDb / 20.0, maxColourDb / 20.0);
    }

    const auto length = set.length();
    std::array<double, 8> latestDecay {};

    for (std::size_t b = 0; b < 8; ++b)
        latestDecay[b] = static_cast<double> (recorded.ending.bands[b].decaySeconds);

    // ---- Decay: each band's envelope tilted from the measured RT60 to the requested one ----
    EndShape shape;
    auto& tilt = shape.tilt; // per path, log10 of the gain change per second
    bool reshape = resized, longer = false;

    for (std::size_t p = 0; p < 4; ++p)
    {
        const auto wanted = decayFor (request, sides[p]);

        for (std::size_t b = 0; b < 8; ++b)
        {
            // Stretching made each band's decay `scale` times longer, and moved
            // down to it what was `scale` times higher.
            const auto from = scale * bands::atFrequency (recorded.room.decaySeconds, decayBandCentres[b] * scale);
            const auto to = wanted[b];
            tilt[p][b] = 3.0 * (1.0 / from - 1.0 / to);
            reshape = reshape || std::abs (to - from) > 1.0e-4 * from;
            longer = longer || to - from > 1.0e-4 * from;

            // Where the recording is left, its last part died away in `late`, which changes as
            // the whole decay does. A room that slows down as it dies away is held to the
            // decay asked for, or its own.
            const auto late = scale * bands::atFrequency (latestDecay, decayBandCentres[b] * scale);
            shape.decaySeconds[p][b] = 1.0 / std::max (1.0 / late - 1.0 / from + 1.0 / to, 1.0 / std::max (static_cast<double> (to), late));
        }
    }

    // A recording that leaves the room while it can be heard dies away on its own from there;
    // so does one with a longer decay than it has, which would lift its end until it could be.
    if (request.loadedEnd == LoadedEnd::natural && recorded.ending.known && (recorded.ending.audible || longer))
    {
        shape.offset = offset;
        shape.scale = scale;
        shape.lead = lead;
        shape.part = part;
        set = letDieAway (set, recorded.ending, shape);
    }
    else if (reshape)
    {
        for (std::size_t p = 0; p < 4; ++p)
            if (bands::energyOf (set.paths[p]) > 0.0)
                set.paths[p] = tiltDecay (set.paths[p], tilt[p], offset, lead, sr);

        // A shortened decay leaves a long, near-silent end: drop it.
        const auto window = std::max<std::size_t> (1, samplesOf (windowSeconds, sr));
        const auto env = envelope (set, window);
        const auto peak = *std::max_element (env.begin(), env.end());
        auto last = env.size();

        while (last > 1 && env[last - 1] < peak * 1.0e-12) // 120 dB down
            --last;

        resize (set, std::min (length, last * window));
        fadeOut (set, std::min (samplesOf (0.02, sr), set.length() / 4));
    }

    // ---- Early reflections against the tail, crossing over at the mixing time ----
    const auto angle = std::clamp (static_cast<double> (request.earlyLatePercent), 0.0, 100.0) / 100.0 * std::numbers::pi / 2.0;

    if (std::abs (angle - defaultEarlyLateAngle) > 1.0e-6)
    {
        const auto earlyGain = std::cos (angle) / std::cos (defaultEarlyLateAngle);
        const auto lateGain = std::sin (angle) / std::sin (defaultEarlyLateAngle);

        for (auto& path : set.paths)
        {
            for (std::size_t n = 0; n < set.length(); ++n)
            {
                const auto w = bands::raisedCosine ((seconds (n) - tm) / tm);
                path[n] *= static_cast<float> (earlyGain * (1.0 - w) + lateGain * w);
            }
        }
    }

    normalise (set, *energy);
    return set;
}

SpotMics spotMics (const std::vector<std::vector<float>>& ambiX, double sampleRate, const std::vector<VirtualMic>& mics,
                   int slot, const ImpulseResponseSet& reference)
{
    using P = ImpulseResponseSet::Path;

    SpotMics out;
    out.responses.sampleRate = sampleRate;

    if (ambiX.size() < 4)
        return out;

    // Eight channels are a capture of each of two sources, left then right: each mic hears
    // the left input through the first and the right input through the second.
    const auto sources = ambiX.size() >= 8 ? std::size_t { 2 } : std::size_t { 1 };
    auto length = ambiX[0].size();

    for (std::size_t c = 1; c < 4 * sources; ++c)
        length = std::min (length, ambiX[c].size());

    std::array<std::vector<std::vector<float>>, 2> captures;

    for (std::size_t s = 0; s < sources; ++s)
        captures[s].assign (ambiX.begin() + static_cast<std::ptrdiff_t> (4 * s), ambiX.begin() + static_cast<std::ptrdiff_t> (4 * s + 4));

    const auto count = std::min (mics.size(), static_cast<std::size_t> (maxMics));
    const auto longest = static_cast<std::size_t> (std::lround (0.05 * sampleRate)); // delays reach 50 ms

    // [source][output]
    std::array<std::array<std::vector<float>, 2>, 2> all;

    for (std::size_t s = 0; s < sources; ++s)
        for (auto& o : all[s])
            o.assign (length + longest, 0.0f);

    auto lane = all;

    // Each mic's own energy, heard alone: what the rig would have if no two of its mics
    // cancelled each other (see the gain below).
    auto apart = 0.0;

    for (std::size_t i = 0; i < count; ++i)
    {
        for (std::size_t s = 0; s < sources; ++s)
        {
            const auto& mic = mics[i];
            const auto pattern = std::clamp (std::isfinite (mic.pattern) ? mic.pattern : 0.0f, 0.0f, 1.0f);
            const auto heard = virtualMicrophone (captures[s], Speaker { std::isfinite (mic.azimuthDegrees) ? mic.azimuthDegrees : 0.0f,
                                                                         std::clamp (std::isfinite (mic.elevationDegrees) ? mic.elevationDegrees : 0.0f, -90.0f, 90.0f) },
                                                  pattern);
            const auto delayMs = std::clamp (std::isfinite (mic.delayMs) ? static_cast<double> (mic.delayMs) : 0.0, 0.0, 50.0);
            const auto delay = std::min (longest, static_cast<std::size_t> (std::lround (delayMs * 0.001 * sampleRate)));
            const auto pan = std::clamp (std::isfinite (mic.pan) ? static_cast<double> (mic.pan) : 0.0, -1.0, 1.0);
            const auto angle = (pan + 1.0) * std::numbers::pi / 4.0;
            const auto sign = mic.invert ? -1.0 : 1.0;
            const std::array<float, 2> gains { static_cast<float> (sign * std::cos (angle)), static_cast<float> (sign * std::sin (angle)) };
            const auto mine = mic.slot == slot;
            apart += (sources == 1 ? 2.0 : 1.0) * bands::energyOf (heard);

            for (std::size_t o = 0; o < 2; ++o)
            {
                for (std::size_t n = 0; n < length && n < heard.size(); ++n)
                {
                    const auto v = gains[o] * heard[n];
                    all[s][o][n + delay] += v;

                    if (mine)
                        lane[s][o][n + delay] += v;
                }
            }
        }
    }

    // With one source both inputs feed both outputs, so each output's energy counts
    // twice in the paths, as it does in the main pair's.
    const auto energyOf = [sources] (const auto& paths)
    {
        auto e = 0.0;

        for (std::size_t s = 0; s < sources; ++s)
            e += bands::energyOf (paths[s][0]) + bands::energyOf (paths[s][1]);

        return sources == 1 ? 2.0 * e : e;
    };

    const auto allEnergy = energyOf (all);
    const auto laneEnergy = energyOf (lane);
    auto target = 0.0;

    for (const auto& p : reference.paths)
        target += bands::energyOf (p);

    // The rig together plays at the main pair's level. Mics that nearly cancel each other
    // (a twin with its polarity turned over, say) would bring the rest up without end, so
    // the rig counts as no quieter than a sixteenth (12 dB under) of its mics heard apart.
    // A rig that doesn't cancel that much, as every ordinary one, is left as it was.
    const auto level = std::max (allEnergy, apart / 16.0);
    const auto gain = level > 0.0 ? static_cast<float> (std::sqrt (target / level)) : 0.0f;

    for (auto& source : lane)
        for (auto& o : source)
            for (auto& v : o)
                v *= gain;

    out.share = level > 0.0 ? laneEnergy / level : 0.0;
    const auto& fromRight = lane[sources - 1];
    out.responses.paths[P::rightToLeft] = fromRight[0];
    out.responses.paths[P::rightToRight] = fromRight[1];
    out.responses.paths[P::leftToLeft] = std::move (lane[0][0]);
    out.responses.paths[P::leftToRight] = std::move (lane[0][1]);
    return out;
}

std::vector<std::vector<float>> resampleChannels (const std::vector<std::vector<float>>& channels, double fromRate, double toRate)
{
    std::vector<std::vector<float>> out;
    const auto length = channels.empty() ? 0 : channels[0].size();

    for (std::size_t c = 0; c < channels.size(); c += 4)
    {
        ImpulseResponseSet set;
        set.sampleRate = fromRate;

        for (std::size_t p = 0; p < 4; ++p)
            set.paths[p] = c + p < channels.size() ? channels[c + p] : std::vector<float> (length, 0.0f);

        auto resampled = resampleResponses (set, toRate);

        for (std::size_t p = 0; p < 4 && c + p < channels.size(); ++p)
            out.push_back (std::move (resampled.paths[p]));
    }

    return out;
}

ImpulseResponseSet shapeSpotMics (const ImpulseResponseRequest& request, const ImpulseResponseSet& stereoAtRate,
                                  const std::vector<std::vector<float>>& ambiXAtRate)
{
    auto spot = spotMics (ambiXAtRate, request.sampleRate, turnedMics (request.mics, request.laneMoves), request.micSlot, stereoAtRate);

    if (spot.share <= 0.0)
    {
        // A lane with nothing to play stays silent, as long as the room is.
        for (auto& p : spot.responses.paths)
            p.assign (std::max<std::size_t> (1, stereoAtRate.length()), 0.0f);

        return spot.responses;
    }

    auto energy = shapedEnergy (*request.recorded, stereoAtRate, request) * spot.share;

    if (const auto twin = modelSpotTwin (request))
    {
        // Moved a little way from the spot: the early sound becomes the room's modelled
        // twin's, heard from the new place, and the recording plays on from the mixing
        // time. The recording lends the twin only its early energy at the spot, so the
        // lane keeps its level there and grows or fades as the move takes it nearer to
        // or further from the stage. The handover is in time only: before the mixing
        // time the lane is all twin, however short the move, so no part of the
        // recording's early sound is re-gained for the new place.
        auto& lane = spot.responses.paths;
        const auto sr = request.sampleRate;
        const auto t0 = twin->crossoverStart, t1 = twin->crossoverEnd;
        const auto recordingFrom = [&] (std::size_t n)
        {
            const auto t = static_cast<double> (n) / sr;
            return t <= t0 ? 0.0 : t >= t1 ? 1.0 : bands::raisedCosine ((t - t0) / (t1 - t0));
        };

        const auto end = std::min (spot.responses.length(), static_cast<std::size_t> (std::ceil (t1 * sr)) + 1);
        double recordedEarly = 0.0, twinEarly = 0.0, before = 0.0;

        for (std::size_t p = 0; p < 4; ++p)
        {
            before += bands::energyOf (lane[p]);
            twinEarly += bands::energyOf (twin->atSpot.paths[p]);

            for (std::size_t n = 0; n < end; ++n)
            {
                const auto v = static_cast<double> (lane[p][n]) * (1.0 - recordingFrom (n));
                recordedEarly += v * v;
            }
        }

        const auto level = twinEarly > 0.0 ? std::sqrt (recordedEarly / twinEarly) : 0.0;
        double after = 0.0;

        for (std::size_t p = 0; p < 4; ++p)
        {
            const auto& heard = twin->moved.paths[p];

            for (std::size_t n = 0; n < lane[p].size(); ++n)
            {
                const auto w = n < end ? recordingFrom (n) : 1.0;
                const auto twinPart = n < heard.size() ? level * heard[n] : 0.0;
                lane[p][n] = static_cast<float> (static_cast<double> (lane[p][n]) * w + twinPart);
            }

            after += bands::energyOf (lane[p]);
        }

        if (before > 0.0)
            energy *= after / before;
    }

    return shapeRecordedResponse (std::move (spot.responses), *request.spatial, request, stereoPathSides, energy);
}

ImpulseResponseSet renderImpulseResponse (const ImpulseResponseRequest& request)
{
    const ScopedFlushDenormals flush;

    if (request.recorded == nullptr)
        return synthesiseImpulseResponse (request);

    auto stereo = resampleResponses (request.recorded->responsesFor (request.loadedEnd), request.sampleRate);

    if (playsMics (request))
        return shapeSpotMics (request, stereo,
                              resampleChannels (request.spatial->speakersFor (request.loadedEnd), request.spatial->responses.sampleRate, request.sampleRate));

    return shapeRecordedResponse (std::move (stereo), *request.recorded, request);
}

} // namespace drenched
