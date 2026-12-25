#include "drenched/RecordedEnd.h"

#include "Bands.h"
#include "Noise.h"

#include <pffft/pffft.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <new>
#include <numbers>

namespace drenched
{

namespace
{

constexpr double frameSeconds = 0.021;    // a frame of letDieAway()'s is at least this long
constexpr double handoverSeconds = 0.05;  // from the recording to the noise, equal power
constexpr double fadeSeconds = 0.05;      // what a recording's end may have been faded out over
constexpr double startsAt = 0.03;         // seconds: before this it is the direct sound and first reflections
constexpr double shortestSeconds = 0.2;   // a shorter recording holds no room to carry on
constexpr double hissMargin = 10.0;       // power: a band is good while it stands this far over its hiss
constexpr double echoMargin = 4.0;        // the same for an echo that several bands have at once
constexpr double echoShows = 2.5;         // and for the other bands while it lasts
constexpr double quiet = 1.0e-7;          // power against the band's start: no need to follow it further down
constexpr double heard = 1.0e-6;          // power against the band's start: a room left below this isn't missed
constexpr double gone = 0.1;              // with no more of the room than this left, a band is over
constexpr double endRange = 1.0e-8;       // energy against the whole: what is left after the end
constexpr double longestSeconds = 30.0;
constexpr double longestDecay = 25.0;
constexpr float unmeasured = 19.99f;      // measureDecay() says 20 seconds when there is only hiss to measure
constexpr std::size_t momentLater = 6;    // frames: how soon after its end a gated band is seen to be over

/** A real FFT of one frame at a time. The spectrum has the DC and Nyquist bins first,
    then each bin's real and imaginary part. */
class FrameTransform
{
public:
    explicit FrameTransform (std::size_t frame)
        : setup (pffft_new_setup (static_cast<int> (frame), PFFFT_REAL), pffft_destroy_setup),
          time (allocate (frame)), frequency (allocate (frame)), work (allocate (frame))
    {
        if (setup == nullptr || time == nullptr || frequency == nullptr || work == nullptr)
            throw std::bad_alloc();
    }

    float* samples() noexcept { return time.get(); }
    float* spectrum() noexcept { return frequency.get(); }
    void forward() noexcept { pffft_transform_ordered (setup.get(), time.get(), frequency.get(), work.get(), PFFFT_FORWARD); }
    void backward() noexcept { pffft_transform_ordered (setup.get(), frequency.get(), time.get(), work.get(), PFFFT_BACKWARD); }

private:
    using Buffer = std::unique_ptr<float, void (*) (void*)>;

    static Buffer allocate (std::size_t frame)
    {
        return { static_cast<float*> (pffft_aligned_malloc (frame * sizeof (float))), pffft_aligned_free };
    }

    std::unique_ptr<PFFFT_Setup, void (*) (PFFFT_Setup*)> setup;
    Buffer time, frequency, work;
};

/** The shortest frame an FFT can take of at least `seconds`. */
std::size_t frameFor (double seconds, double sampleRate) noexcept
{
    std::size_t frame = 256;

    while (static_cast<double> (frame) < seconds * sampleRate)
        frame *= 2;

    return frame;
}

std::size_t bandAt (double frequency) noexcept
{
    std::size_t band = 0;

    while (band < bands::crossovers.size() && frequency >= bands::crossovers[band])
        ++band;

    return band;
}

double decibels (double power) noexcept
{
    return 10.0 * std::log10 (std::max (power, 1.0e-300));
}

/** Each band's power over time in the recording's first `sounding` samples (after them there is
    silence): one value for each of `count` frames, `hop` apart, all the paths together. A path
    that repeats another one adds nothing new. The lowest band leaves out rumble and the highest
    what nobody hears, which is mostly the recorder's own. */
std::array<std::vector<double>, 8> bandPowers (const ImpulseResponseSet& recording, std::size_t sounding,
                                               std::size_t frame, std::size_t hop, std::size_t count)
{
    std::array<std::vector<double>, 8> power;

    for (auto& p : power)
        p.assign (count, 0.0);

    std::vector<std::size_t> band (frame / 2, 8);

    for (std::size_t k = 1; k < band.size(); ++k)
        if (const auto f = static_cast<double> (k) * recording.sampleRate / static_cast<double> (frame); f >= 30.0 && f <= 16000.0)
            band[k] = bandAt (f);

    std::vector<float> window (frame);

    for (std::size_t n = 0; n < frame; ++n)
        window[n] = static_cast<float> (0.5 - 0.5 * std::cos (2.0 * std::numbers::pi * (static_cast<double> (n) + 0.5) / static_cast<double> (frame)));

    FrameTransform transform (frame);

    for (std::size_t p = 0; p < 4; ++p)
    {
        const auto& path = recording.paths[p];

        if (bands::energyOf (path) <= 0.0
            || std::any_of (recording.paths.begin(), recording.paths.begin() + static_cast<std::ptrdiff_t> (p), [&path] (const auto& earlier) { return earlier == path; }))
            continue;

        for (std::size_t j = 0; j < count; ++j)
        {
            for (std::size_t n = 0; n < frame; ++n)
                transform.samples()[n] = j * hop + n < sounding ? path[j * hop + n] * window[n] : 0.0f;

            transform.forward();
            const auto* bins = transform.spectrum();

            for (std::size_t k = 1; k < band.size(); ++k)
                if (band[k] < 8)
                    power[band[k]][j] += static_cast<double> (bins[2 * k]) * bins[2 * k] + static_cast<double> (bins[2 * k + 1]) * bins[2 * k + 1];
        }
    }

    return power;
}

/** How much of the recording comes before the digital silence it may end in. */
std::size_t soundingLength (const ImpulseResponseSet& recording) noexcept
{
    auto peak = 0.0f;

    for (const auto& path : recording.paths)
        for (const auto v : path)
            peak = std::max (peak, std::abs (v));

    const auto silence = 1.0e-7f * peak;
    auto length = recording.length();

    while (length > 0 && std::all_of (recording.paths.begin(), recording.paths.end(), [&] (const auto& path) { return std::abs (path[length - 1]) <= silence; }))
        --length;

    return length;
}

/** Whether a recording is faded out where it ends: its last 3 ms are 12 dB or more under the
    40 ms that end 20 ms before. Told from the change from sample to sample, or a low hum could
    pass for a fade where it crosses zero. */
bool fadesOut (const ImpulseResponseSet& recording, std::size_t length) noexcept
{
    const auto samples = [&] (double seconds) { return static_cast<std::size_t> (std::lround (seconds * recording.sampleRate)); };

    if (length <= samples (0.06) + 1)
        return false;

    const auto powerOf = [&] (std::size_t from, std::size_t to)
    {
        auto sum = 0.0;

        for (const auto& path : recording.paths)
            for (auto n = from; n < to; ++n)
                sum += (static_cast<double> (path[n]) - path[n - 1]) * (static_cast<double> (path[n]) - path[n - 1]);

        return sum / static_cast<double> (to - from);
    };

    return 16.0 * powerOf (length - std::max<std::size_t> (1, samples (0.003)), length) < powerOf (length - samples (0.06), length - samples (0.02));
}

/** Means of any run of a band's frames. */
class Means
{
public:
    explicit Means (const std::vector<double>& x) : sums (x.size() + 1, 0.0)
    {
        for (std::size_t n = 0; n < x.size(); ++n)
            sums[n + 1] = sums[n] + x[n];
    }

    double operator() (std::size_t from, std::size_t to) const noexcept
    {
        to = std::min (to, sums.size() - 1);
        return to > from ? (sums[to] - sums[from]) / static_cast<double> (to - from) : 0.0;
    }

private:
    std::vector<double> sums;
};

/** A straight line through levels over time: its slope in dB a second, and how far the
    levels stray from it. */
struct Line
{
    double slope = 0.0, stray = 0.0;
};

template <typename LevelAt>
Line fitLine (std::size_t from, std::size_t to, double step, LevelAt&& levelAt)
{
    const auto count = static_cast<double> (to - from);
    double st = 0.0, sl = 0.0;

    for (auto j = from; j < to; ++j)
    {
        st += static_cast<double> (j - from) * step;
        sl += levelAt (j);
    }

    const auto meanT = st / count, meanL = sl / count;
    double tt = 0.0, tl = 0.0, ll = 0.0;

    for (auto j = from; j < to; ++j)
    {
        const auto t = static_cast<double> (j - from) * step - meanT, l = levelAt (j) - meanL;
        tt += t * t;
        tl += t * l;
        ll += l * l;
    }

    const auto slope = tt > 0.0 ? tl / tt : 0.0;
    return { slope, std::sqrt (std::max (0.0, ll - slope * tl) / count) };
}

/** The frames of a recording that measureRecordedEnd() looks at. */
struct Frames
{
    double step = 0.0;     // seconds from one to the next
    std::size_t first = 0; // the first after the direct sound and the first reflections
    std::size_t live = 0;  // how many hold nothing but the recording
    std::size_t whole = 0; // and nothing it was faded out with at its end
    std::size_t last = 0;  // the last one that can be handed over from
    std::size_t cut = 0;   // where it would be cut at its hiss, all its bands together

    std::size_t in (double seconds) const noexcept { return static_cast<std::size_t> (std::ceil (seconds / step)); }
};

/** What is known of how a recording ends before looking at it. */
enum class Known
{
    good,    // it is the room's own to its end
    nothing, // it may be cut off before
    ends     // it falls silent, on purpose for all we know
};

/** One band of a recording as it ends. */
struct BandEnd
{
    bool heard = false;
    bool clear = false;              // whether it falls far enough to tell
    std::size_t leaves = 0;          // the last frame that is good
    std::size_t sunk = 0;            // from here on it has been in its hiss for long enough to be sure
    bool echo = false;               // whether the last of it is an echo that came after the rest
    double start = 0.0;              // its power after the direct sound
    double hiss = 0.0;               // of which this is hiss
    double there = 0.0;              // its power as it is left
    double stays = 1.0;              // how much of the room is still there a moment later
    double decay = 0.0, sure = 0.0;  // the logarithm of its RT60 there, and one over the square of that one's standard error

    /** What it has to be louder than to be good. */
    double lowest (double margin = hissMargin) const noexcept { return std::max (margin * hiss, quiet * start); }
    double room() const noexcept { return 1.0 - hiss / std::max (there, 1.0e-300); }
};

/** A band's power around a frame. */
double levelAt (const Means& mean, std::size_t frame) noexcept
{
    return mean (frame < 2 ? 0 : frame - 2, frame + 3);
}

/** How far apart the loudest and the quietest 50 ms of steady hiss can be, as power. In the lowest
    band fewer of its ups and downs even out in that time. */
constexpr double wobble (std::size_t band) noexcept { return band == 0 ? 30.0 : 10.0; }

/** Finds where a band sinks into its hiss. `told` when someone said how long the recording is
    good; `rt60` is what the whole decay measured. */
BandEnd sinkingOf (std::size_t which, const Means& mean, const Frames& frames, Known known, bool told, float rt60)
{
    BandEnd band;
    const auto first = frames.first, live = frames.live, whole = frames.whole;
    const auto level = [&] (std::size_t j) { return levelAt (mean, j); };
    const auto start = mean (first, first + frames.in (0.05));

    if (start <= 0.0)
        return band;

    band.heard = true;
    band.start = start;

    // The hiss: the first level that the band, at least 20 dB down, settles at. Some recordings go
    // quiet after it, where their makers gated them. It has to hold for as long as the room takes
    // to fall by 20 dB, and past that: a slow second decay isn't hiss, nor the start of an echo.
    auto fallen = first;

    while (fallen < live && level (fallen) > 0.01 * start)
        ++fallen;

    // A band that has no time to settle has some if it falls less between the last two tenths of
    // the recording than the room would: all of what it ends with, if how the room falls isn't
    // known. None if it is said to be good until then, or may end there on purpose: a band can
    // fall that little by chance, and it would play on past its gate.
    const auto measured = rt60 < unmeasured;
    const auto tenth = std::max<std::size_t> (1, whole / 10);
    const auto ends = mean (whole - tenth, whole), before = mean (whole - 2 * tenth, whole - tenth);
    const auto fall = std::pow (10.0, 6.0 * static_cast<double> (tenth) * frames.step / static_cast<double> (std::max (rt60, 0.05f)));

    if (! told && known != Known::ends)
        band.hiss = measured ? std::clamp (before - (before - ends) * fall / (fall - 1.0), 0.0, ends) : ends;

    const auto half = std::max (frames.in (0.15), (fallen - first + 1) / 2);

    for (auto j = fallen; j + 2 * half <= live; ++j)
    {
        const auto now = mean (j, j + half), next = mean (j + half, j + 2 * half);

        if (next <= 0.0)
            break;

        if (now > 1.6 * next || next > 1.6 * now)
            continue;

        if (j + 3 * half <= live)
            if (const auto after = mean (j + 2 * half, j + 3 * half); (now > 2.0 * after && after > 0.1 * next) || after > 2.0 * now)
                continue;

        // Where an echo starts halfway, one side of it can be as loud as the other.
        auto least = level (j), most = least;

        for (auto n = j + 1; n < j + 2 * half; ++n)
        {
            least = std::min (least, level (n));
            most = std::max (most, level (n));
        }

        if (most > wobble (which) * least)
            continue;

        band.hiss = next;
        break;
    }

    // How long the band can be followed.
    band.leaves = first;

    for (auto j = first; j <= std::min (frames.last, band.leaves + half); ++j)
        if (level (j) > band.lowest())
            band.leaves = j;

    band.sunk = band.leaves + half;
    return band;
}

/** Follows bands that have sunk into their hiss to the last echo that comes after it, off a far
    wall say. An echo is in several bands at once, the two lowest not counted: what is there or
    in one band alone is a rumble, or something at the recorder. That can be louder than any
    echo, later on: past `frames.cut` nothing counts. */
void followEchoes (std::array<BandEnd, 8>& ends, const std::array<Means, 8>& means, const Frames& frames)
{
    const auto latest = std::min (frames.last, frames.cut);
    std::vector<int> having (latest + 1, 0); // how many bands have an echo in each frame

    for (std::size_t b = 2; b < 8; ++b)
    {
        // A band has one once it is out of its hiss again, or louder again than it was before:
        // where the echo came in time, the band hadn't sunk yet.
        auto least = std::numeric_limits<double>::max();

        for (auto j = frames.first; j <= latest && ends[b].heard; ++j)
        {
            const auto now = levelAt (means[b], j);
            least = std::min (least, now);

            if (now > ends[b].lowest (echoMargin) && (j > ends[b].sunk || now > wobble (b) * least))
                ++having[j];
        }
    }

    for (std::size_t b = 0; b < 8; ++b)
    {
        auto& band = ends[b];
        const auto level = [&] (std::size_t j) { return levelAt (means[b], j); };
        auto end = latest;

        while (end > band.sunk && ! (level (end) > band.lowest (echoShows) && having[end] >= 3))
            --end;

        if (! band.heard || end <= band.sunk)
            continue;

        while (end < frames.last && level (end + 1) > band.lowest())
            ++end;

        band.leaves = end;
    }
}

/** Works out how one band was dying away where it is left. */
void measureEnd (std::size_t which, BandEnd& band, const std::vector<double>& power, const Means& mean, const Frames& frames, Known known, float rt60)
{
    const auto first = frames.first, end = band.leaves;
    const auto hiss = band.hiss, start = band.start;
    const auto measured = rt60 < unmeasured;
    const auto above = [&] (std::size_t j) { return std::max (levelAt (mean, j) - hiss, 0.03 * levelAt (mean, j)); };

    // Whether that is the last of an echo: before it came, the band was further down than steady
    // sound goes by itself.
    auto loudest = end;

    for (auto j = end; j-- > first && ! band.echo;)
    {
        if (above (j) >= above (loudest))
            loudest = j;

        band.echo = wobble (which) * above (j) < above (loudest);
    }

    // A line through the last 20 dB, the hiss taken off, or through what it has fallen by since
    // the echo came.
    const auto furthest = band.echo ? loudest : first;
    auto from = end;

    while (from > furthest && above (from - 1) < 100.0 * above (end))
        --from;

    const auto length = static_cast<double> (end + 1 - from);
    const auto range = decibels (start) - decibels (std::max (hiss, 1.0e-10 * start));
    band.clear = range >= 15.0;
    auto late = 0.0;

    if (length >= 10.0 && band.clear && above (from) > 6.0 * above (end))
    {
        const auto line = fitLine (from, end + 1, frames.step, [&] (std::size_t j) { return decibels (std::max (power[j] - hiss, 0.03 * power[j])); });

        if (line.slope < 0.0)
        {
            late = std::clamp (-60.0 / line.slope, 0.05, longestDecay);

            // The slope's standard error, about three frames to each independent one.
            const auto error = std::max (line.stray, 0.5) * std::sqrt (36.0 / length) / (length * frames.step * -line.slope);
            const auto weight = 1.0 / (error * error + 0.0025);
            band.decay += weight * std::log (late);
            band.sure += weight;
        }
    }

    // An echo may be over before a line can be drawn through it.
    if (band.echo && late <= 0.0)
    {
        const auto fell = decibels (above (from)) - decibels (above (end));
        late = std::clamp (60.0 * length * frames.step / std::max (3.0, fell), 0.05, longestDecay);
        band.sure = 16.0;
        band.decay = band.sure * std::log (late);
    }

    // What the whole decay measured says something too, unless hiss was all there was to measure,
    // or it is an echo that dies away.
    if (measured && ! band.echo)
    {
        const auto error = 0.2 + 0.06 * std::max (0.0, 45.0 - range);
        const auto weight = 1.0 / (error * error);
        band.decay += weight * std::log (static_cast<double> (std::max (rt60, 0.05f)));
        band.sure += weight;
    }

    if (band.sure > 0.0)
        band.decay /= band.sure;

    // Its power as it is left, and a moment later: a room that dies away is still there then, a
    // little quieter, and one that was gated isn't.
    const auto rate = 6.0 / (late > 0.0 ? late : static_cast<double> (std::max (rt60, 0.05f)));
    const auto broughtUp = [&] (std::size_t j0, std::size_t j1, double without)
    {
        auto sum = 0.0;

        for (auto j = j0; j < j1; ++j)
            sum += (power[j] - without) * std::pow (10.0, rate * frames.step * (static_cast<double> (j) - static_cast<double> (end)));

        return j1 > j0 ? std::max (0.0, sum) / static_cast<double> (j1 - j0) : 0.0;
    };

    const auto look = frames.in (std::clamp (1.5 / rate, 0.04, 0.2));
    band.there = broughtUp (end > first + look ? end - look : first, end + 1, 0.0);

    if (known != Known::good && end + momentLater < power.size())
        band.stays = broughtUp (end + 1, end + 1 + momentLater, hiss) / std::max (band.there, 1.0e-300);
}

/** What rooms' RT60s have in common, as the logarithm of each band's against the lowest's: the air
    and most surfaces take the high bands down sooner. From the spaces Drenched comes with. */
constexpr std::array<double, 8> usualDecay { 0.0, -0.10, -0.15, -0.21, -0.28, -0.39, -0.57, -0.89 };
constexpr double unusual = 0.25; // how far two neighbours stray from that

/** Values known more or less surely, each pulled towards its neighbours: `sure` is one over the
    square of a value's standard error, `alike` the same for two neighbours' difference. */
std::array<double, 8> smoothed (const std::array<double, 8>& value, const std::array<double, 8>& sure, double alike)
{
    // A tridiagonal system, solved downwards and back up.
    std::array<double, 8> above {}, right {};

    for (std::size_t b = 0; b < 8; ++b)
    {
        auto diagonal = sure[b] + (b > 0 ? alike : 0.0) + (b < 7 ? alike : 0.0);
        auto wanted = sure[b] * value[b];

        if (b > 0)
        {
            diagonal -= alike * above[b - 1];
            wanted += alike * right[b - 1];
        }

        above[b] = alike / diagonal;
        right[b] = wanted / diagonal;
    }

    for (std::size_t b = 7; b-- > 0;)
        right[b] += above[b] * right[b + 1];

    return right;
}

} // namespace

double RecordedEnd::playsUntil() const noexcept
{
    auto latest = 0.0;

    for (const auto& band : bands)
        latest = std::max (latest, static_cast<double> (band.leavesAt));

    return latest + handoverSeconds + frameSeconds;
}

void RecordedEnd::keepWithin (double seconds, double fadedOver) noexcept
{
    const auto latest = static_cast<float> (std::max (0.0, seconds - fadedOver - handoverSeconds - frameSeconds));

    // One that is over by then has nothing to hand over: it plays to its end.
    for (auto& band : bands)
        if (band.room > static_cast<float> (gone))
            band.leavesAt = std::min (band.leavesAt, latest);
}

RecordedEnd measureRecordedEnd (const ImpulseResponseSet& recording, std::size_t used, double lead,
                                const std::array<float, 8>& decaySeconds, std::optional<double> goodFor)
{
    RecordedEnd ending;

    for (std::size_t b = 0; b < 8; ++b)
        ending.bands[b].decaySeconds = decaySeconds[b];

    const auto sr = recording.sampleRate;

    if (! (sr > 0.0))
        return ending;

    // Twice the frames letDieAway() works in, to tell the low bands apart.
    const auto frame = 2 * frameFor (frameSeconds, sr);
    const auto hop = frame / 4;
    Frames frames;
    frames.step = static_cast<double> (hop) / sr;
    const auto timeOf = [&] (std::size_t j) { return (static_cast<double> (j * hop + frame / 2) - lead) / sr; };
    const auto frameAfter = [&] (double seconds) // the first at or after this time
    {
        return static_cast<std::size_t> (std::max (0.0, std::ceil ((seconds * sr + lead - static_cast<double> (frame / 2)) / static_cast<double> (hop))));
    };

    auto sounding = soundingLength (recording);
    const auto silentAfter = static_cast<double> (recording.length() - sounding) >= 0.001 * sr;
    const auto told = goodFor.has_value() && std::isfinite (*goodFor);
    auto known = goodFor.has_value() ? Known::good : silentAfter || fadesOut (recording, sounding) ? Known::ends : Known::nothing;

    if (told)
        sounding = std::min (sounding, static_cast<std::size_t> (std::max (0.0, lead + *goodFor * sr)));

    frames.first = frameAfter (startsAt);

    if (static_cast<double> (sounding) < lead + shortestSeconds * sr || sounding < frame + (frames.first + 8) * hop)
        return ending;

    frames.cut = frameAfter ((static_cast<double> (used) - lead) / sr);
    const auto fadedOver = told || known == Known::nothing ? 0.0 : fadeSeconds; // one that just stops wasn't faded out
    frames.live = (sounding - frame) / hop + 1;
    frames.whole = frames.live > frames.first + 8 + frames.in (fadedOver) ? frames.live - frames.in (fadedOver) : frames.live;

    // Some of the silence after its end too, when that may be on purpose.
    const auto powers = bandPowers (recording, sounding, frame, hop, known == Known::ends ? sounding / hop + momentLater + 3 : frames.live);
    const std::array<Means, 8> means { Means (powers[0]), Means (powers[1]), Means (powers[2]), Means (powers[3]),
                                       Means (powers[4]), Means (powers[5]), Means (powers[6]), Means (powers[7]) };
    std::array<BandEnd, 8> ends;

    const auto look = [&]
    {
        // Handed over before anything the recording was faded out with, or at its very end if that is meant.
        const auto good = (static_cast<double> (sounding) - lead) / sr - fadedOver - handoverSeconds - frameSeconds;
        frames.last = known == Known::ends ? powers[0].size() - 1 - momentLater : std::clamp (frameAfter (good), frames.first + 1, frames.live) - 1;

        for (std::size_t b = 0; b < 8; ++b)
            ends[b] = sinkingOf (b, means[b], frames, known, told, decaySeconds[b]);

        followEchoes (ends, means, frames);

        for (std::size_t b = 0; b < 8; ++b)
            if (ends[b].heard)
                measureEnd (b, ends[b], powers[b], means[b], frames, known, decaySeconds[b]);

        // One band says little about a moment, so it is taken with its neighbours: a gate shuts them all.
        std::array<double, 8> stays {};

        for (std::size_t b = 0; b < 8; ++b)
        {
            const auto middle = std::clamp<std::size_t> (b, 1, 6);
            const auto x = ends[middle - 1].stays, y = ends[middle].stays, z = ends[middle + 1].stays;
            stays[b] = std::max (std::min (x, y), std::min (std::max (x, y), z));
        }

        auto sunk = 0;

        for (std::size_t b = 0; b < 8; ++b)
        {
            ends[b].stays = std::min (1.0, 2.0 * stays[b]);
            sunk += ends[b].heard && ends[b].hiss > 0.0 && ends[b].leaves + momentLater < frames.last && ends[b].stays > 0.5 ? 1 : 0;
        }

        return sunk;
    };

    // A recording that some bands of sink into its hiss is a room's, whatever was done to its end.
    if (look() >= 3 && known == Known::ends)
    {
        known = Known::good;
        look();
    }

    std::array<double, 8> decay {}, sure {};
    auto clear = 0, heardAtAll = 0;

    for (std::size_t b = 0; b < 8; ++b)
    {
        const auto& end = ends[b];

        if (! end.heard)
            continue;

        ++heardAtAll;
        clear += end.clear ? 1 : 0;
        decay[b] = end.decay - usualDecay[b];
        sure[b] = end.sure;

        auto& band = ending.bands[b];
        const auto room = std::min (std::max (0.05, end.room()), end.stays);
        band.leavesAt = static_cast<float> (timeOf (end.leaves));
        ending.echo = ending.echo || end.echo;
        band.room = static_cast<float> (room);

        // Heard to stop there, or before that, where it would be cut.
        ending.audible = ending.audible || end.echo || room * end.there > heard * end.start
                         || (end.leaves > frames.cut + momentLater && levelAt (means[b], frames.cut) - end.hiss > heard * end.start);
    }

    // Too noisy to say anything, or flat to its end.
    if (clear < std::min (3, heardAtAll) || heardAtAll == 0)
        return {};

    // A band the file's sample rate leaves out goes the way of the one below it, and one that
    // couldn't be heard at all the way of the one above.
    for (std::size_t b = 1; b < 8; ++b)
        if (! ends[b].heard && ends[b - 1].heard)
        {
            ending.bands[b] = ending.bands[b - 1];
            ends[b].heard = true;
        }

    for (std::size_t b = 7; b-- > 0;)
        if (! ends[b].heard)
            ending.bands[b] = ending.bands[b + 1];

    if (std::any_of (sure.begin(), sure.end(), [] (double s) { return s > 0.0; }))
    {
        decay = smoothed (decay, sure, 1.0 / (unusual * unusual));

        for (std::size_t b = 0; b < 8; ++b)
            ending.bands[b].decaySeconds = static_cast<float> (std::clamp (std::exp (decay[b] + usualDecay[b]), 0.05, longestDecay));
    }

    ending.known = true;
    return ending;
}

ImpulseResponseSet letDieAway (const ImpulseResponseSet& recording, const RecordedEnd& ending, const EndShape& shape)
{
    const auto sr = recording.sampleRate;
    const auto length = recording.length();
    const auto frame = frameFor (frameSeconds, sr);
    const auto hop = frame / 4;
    const auto bins = frame / 2;
    const auto hopSeconds = static_cast<double> (hop) / sr;

    ImpulseResponseSet result;
    result.sampleRate = sr;

    // Paths that are the same, and to be shaped the same, are worked out once.
    std::array<std::size_t, 4> source {}; // which of `own` each path plays, or none
    std::vector<std::size_t> own;
    constexpr auto none = std::numeric_limits<std::size_t>::max();

    for (std::size_t p = 0; p < 4; ++p)
    {
        source[p] = none;

        if (bands::energyOf (recording.paths[p]) <= 0.0)
            continue;

        for (std::size_t i = 0; i < own.size() && source[p] == none; ++i)
            if (recording.paths[own[i]] == recording.paths[p] && shape.tilt[own[i]] == shape.tilt[p] && shape.decaySeconds[own[i]] == shape.decaySeconds[p])
                source[p] = i;

        if (source[p] == none)
        {
            source[p] = own.size();
            own.push_back (p);
        }
    }

    if (own.empty())
        return recording;

    const auto paths = own.size();

    // ---- Each bin's part of the recording ----
    struct Bin
    {
        std::size_t band = 0;
        double leaves = 0.0, looks = 0.0; // seconds after the direct sound
        double fall = 0.0;                // log10 of its power a second as it is left
        double room = 1.0, offset = 0.0;
    };

    std::array<double, 8> decay {}, room {};

    for (std::size_t b = 0; b < 8; ++b)
    {
        decay[b] = static_cast<double> (ending.bands[b].decaySeconds);
        room[b] = static_cast<double> (ending.bands[b].room);
    }

    std::vector<Bin> bin (bins + 1);
    auto earliest = std::numeric_limits<double>::max(), soonest = earliest, latest = 0.0;

    const auto frequencyOf = [&] (std::size_t k) { return static_cast<double> (k) * sr / static_cast<double> (frame); };

    for (std::size_t k = 0; k <= bins; ++k)
    {
        // Played slower, the recording has at each frequency what it had higher up.
        const auto recorded = frequencyOf (k) * shape.scale;
        const auto rt = shape.scale * bands::atFrequency (decay, recorded);
        auto& x = bin[k];
        x.band = bandAt (frequencyOf (k));
        x.leaves = shape.scale * static_cast<double> (ending.bands[bandAt (recorded)].leavesAt);
        x.looks = std::max (0.0, x.leaves - std::clamp (0.25 * rt, 0.04, 0.2));
        x.fall = 6.0 / rt;
        x.room = bands::atFrequency (room, recorded);
        x.offset = bands::atFrequency (shape.offset, frequencyOf (k));
        earliest = std::min (earliest, x.looks);
        soonest = std::min (soonest, x.leaves);
        latest = std::max (latest, x.leaves);
    }

    std::vector<std::vector<double>> tilt (paths, std::vector<double> (bins + 1)), after = tilt;

    for (std::size_t i = 0; i < paths; ++i)
        for (std::size_t k = 0; k <= bins; ++k)
        {
            tilt[i][k] = bands::atFrequency (shape.tilt[own[i]], frequencyOf (k));
            after[i][k] = bands::atFrequency (shape.decaySeconds[own[i]], frequencyOf (k));
        }

    std::vector<float> window (frame);

    for (std::size_t n = 0; n < frame; ++n)
        window[n] = static_cast<float> (std::sin (std::numbers::pi * (static_cast<double> (n) + 0.5) / static_cast<double> (frame)));

    FrameTransform transform (frame);

    // Frame j starts j hops after a point one frame before the recording, so every sample is
    // covered by full overlap.
    const auto centreOf = [&] (std::size_t j) { return (static_cast<double> (j * hop) - static_cast<double> (frame / 2) - shape.lead) / sr; };
    const auto analyse = [&] (std::size_t path, std::size_t j)
    {
        const auto& x = recording.paths[path];

        for (std::size_t n = 0; n < frame; ++n)
        {
            const auto at = j * hop + n;
            transform.samples()[n] = at >= frame && at - frame < length ? x[at - frame] * window[n] : 0.0f;
        }

        transform.forward();
    };

    // ---- What each path has in each bin as the recording is left, and how alike the paths are ----
    std::vector<std::vector<double>> power (paths, std::vector<double> (bins + 1, 0.0));
    std::vector<double> looked (bins + 1, 0.0);
    std::array<std::array<std::array<double, 4>, 4>, 8> alike {};
    std::vector<std::vector<float>> spectra (paths, std::vector<float> (frame));

    for (std::size_t j = 0; centreOf (j) <= latest + 0.5 * hopSeconds; ++j)
    {
        const auto t = centreOf (j);

        if (t <= earliest - 0.5 * hopSeconds)
            continue;

        for (std::size_t i = 0; i < paths; ++i)
        {
            analyse (own[i], j);
            std::copy (transform.spectrum(), transform.spectrum() + frame, spectra[i].begin());
        }

        for (std::size_t k = 1; k < bins; ++k)
        {
            const auto& x = bin[k];

            if (t <= x.looks - 0.5 * hopSeconds || t > x.leaves + 0.5 * hopSeconds)
                continue;

            // Brought down to the level it has when the recording is left.
            const auto fallen = std::pow (10.0, x.fall * (t - x.leaves));
            looked[k] += 1.0;

            for (std::size_t i = 0; i < paths; ++i)
            {
                const auto re = static_cast<double> (spectra[i][2 * k]), im = static_cast<double> (spectra[i][2 * k + 1]);
                power[i][k] += fallen * (re * re + im * im);

                for (std::size_t q = 0; q <= i; ++q)
                    alike[x.band][i][q] += fallen * (re * static_cast<double> (spectra[q][2 * k]) + im * static_cast<double> (spectra[q][2 * k + 1]));
            }
        }
    }

    // The noise's level. A few frames leave a bin's power ragged, so its neighbours smooth it. Twice
    // the amplitude, since the four frames that overlap have nothing in common.
    std::vector<std::vector<double>> level (paths, std::vector<double> (bins + 1, 0.0));

    for (std::size_t i = 0; i < paths; ++i)
    {
        for (std::size_t k = 1; k < bins; ++k)
            power[i][k] /= std::max (1.0, looked[k]);

        for (std::size_t k = 1; k < bins; ++k)
        {
            const auto reach = std::max<std::size_t> (1, k / 16);
            auto sum = 0.0, weights = 0.0;

            for (auto n = k > reach ? k - reach : 1; n <= std::min (bins - 1, k + reach); ++n)
            {
                // Only among bins left at the same time: another band's may still be far louder.
                if (bin[n].leaves != bin[k].leaves)
                    continue;

                const auto weight = 1.0 - std::abs (static_cast<double> (n) - static_cast<double> (k)) / static_cast<double> (reach + 1);
                sum += weight * power[i][n];
                weights += weight;
            }

            const auto& x = bin[k];
            level[i][k] = 2.0 * std::sqrt (x.room * sum / weights) * std::pow (10.0, x.offset + tilt[i][k] * x.leaves);
        }
    }

    // The likeness as a recipe: each path's noise from its own and the earlier paths' (Cholesky).
    std::array<std::array<std::array<double, 4>, 4>, 8> recipes {};

    for (std::size_t b = 0; b < 8; ++b)
    {
        auto& recipe = recipes[b];

        for (std::size_t i = 0; i < paths; ++i)
        {
            auto left = 1.0;

            for (std::size_t q = 0; q < i; ++q)
            {
                const auto both = std::sqrt (alike[b][i][i] * alike[b][q][q]);
                auto shared = both > 0.0 ? alike[b][i][q] / both : 0.0;

                for (std::size_t r = 0; r < q; ++r)
                    shared -= recipe[i][r] * recipe[q][r];

                const auto most = std::sqrt (std::max (0.0, left));
                recipe[i][q] = recipe[q][q] > 1.0e-3 ? std::clamp (shared / recipe[q][q], -most, most) : 0.0;
                left -= recipe[i][q] * recipe[i][q];
            }

            recipe[i][i] = std::sqrt (std::max (0.0, left));
        }
    }

    // ---- The recording, handed over bin by bin to the noise ----
    std::vector<std::vector<float>> out (paths);
    std::vector<std::vector<double>> gain (paths, std::vector<double> (bins + 1)), growth = gain, ring = gain, fade = gain;

    for (std::size_t i = 0; i < paths; ++i)
        for (std::size_t k = 0; k <= bins; ++k)
        {
            gain[i][k] = std::pow (10.0, bin[k].offset);
            growth[i][k] = std::pow (10.0, tilt[i][k] * hopSeconds);
            fade[i][k] = std::pow (10.0, -3.0 * hopSeconds / after[i][k]);
        }

    std::vector<std::vector<float>> noises (paths, std::vector<float> (frame));
    const auto norm = 1.0f / (static_cast<float> (frame) * 2.0f); // inverse FFT scale and Hann overlap sum
    const auto unit = std::sqrt (1.5);                            // makes the noises' mean power one
    auto started = false;
    auto played = 0.0;

    for (std::size_t j = 0; centreOf (j) <= longestSeconds; ++j)
    {
        const auto t = centreOf (j);
        const auto playing = t < latest + handoverSeconds && j * hop < length + frame;

        if (t > soonest)
            for (std::size_t i = 0; i < paths; ++i)
            {
                Noise noise (Noise::mixed (Noise::mixed (ending.seed + 4 * shape.part + i + 1) + j));

                for (std::size_t n = 2; n < frame; ++n)
                    noises[i][n] = noise.next();
            }

        auto ringing = 0.0;

        for (std::size_t i = 0; i < paths; ++i)
        {
            if (playing)
                analyse (own[i], j);
            else
                std::fill (transform.spectrum(), transform.spectrum() + frame, 0.0f);

            auto* sp = transform.spectrum();

            for (std::size_t k = 0; k <= bins; ++k)
            {
                const auto& x = bin[k];
                const auto handed = std::clamp ((t - x.leaves) / handoverSeconds, 0.0, 1.0);

                // Past the direct sound a bin's gain grows by a fixed factor each frame.
                if (t > 0.0 && handed < 1.0)
                    gain[i][k] = started ? gain[i][k] * growth[i][k] : std::pow (10.0, x.offset + tilt[i][k] * t);

                const auto keep = handed < 1.0 ? gain[i][k] * std::cos (0.5 * std::numbers::pi * handed) : 0.0;

                if (k == 0 || k == bins)
                {
                    sp[k == 0 ? 0 : 1] *= static_cast<float> (keep);
                    continue;
                }

                auto re = keep * static_cast<double> (sp[2 * k]), im = keep * static_cast<double> (sp[2 * k + 1]);
                played += re * re + im * im;

                if (handed > 0.0)
                {
                    auto& loud = ring[i][k];
                    loud = loud > 0.0 ? loud * fade[i][k] : level[i][k] * std::pow (10.0, -3.0 * (t - x.leaves) / after[i][k]);
                    auto nr = 0.0, ni = 0.0;

                    for (std::size_t q = 0; q <= i; ++q)
                    {
                        nr += recipes[x.band][i][q] * static_cast<double> (noises[q][2 * k]);
                        ni += recipes[x.band][i][q] * static_cast<double> (noises[q][2 * k + 1]);
                    }

                    const auto now = loud * unit * std::sin (0.5 * std::numbers::pi * handed);
                    re += now * nr;
                    im += now * ni;
                    played += 0.25 * loud * loud * handed;
                    ringing += 0.25 * loud * loud * after[i][k];
                }

                sp[2 * k] = static_cast<float> (re);
                sp[2 * k + 1] = static_cast<float> (im);
            }

            transform.backward();
            out[i].resize (j * hop + frame, 0.0f);

            for (std::size_t n = 0; n < frame; ++n)
                out[i][j * hop + n] += transform.samples()[n] * window[n] * norm;
        }

        started = started || t > 0.0;

        // The energy still to come, counted in frames as `played` is.
        if (t >= latest + handoverSeconds && ringing / (6.0 * std::numbers::ln10 * hopSeconds) < 0.1 * endRange * played)
            break;
    }

    // The frame before the recording's start holds nothing.
    for (auto& path : out)
        path.erase (path.begin(), path.begin() + static_cast<std::ptrdiff_t> (std::min (frame, path.size())));

    for (std::size_t p = 0; p < 4; ++p)
        result.paths[p] = source[p] == none ? std::vector<float> (out[0].size(), 0.0f) : out[source[p]];

    // End where what is left no longer counts.
    auto total = 0.0;

    for (const auto& path : result.paths)
        total += bands::energyOf (path);

    auto end = result.length();

    for (auto left = 0.0; end > 1; --end)
    {
        for (const auto& path : result.paths)
            left += static_cast<double> (path[end - 1]) * path[end - 1];

        if (left > endRange * total)
            break;
    }

    const auto fadeSamples = std::min (static_cast<std::size_t> (fadeSeconds * sr), end / 4);

    for (auto& path : result.paths)
    {
        path.resize (end);

        for (std::size_t n = 0; n < fadeSamples; ++n)
            path[end - 1 - n] *= static_cast<float> (bands::raisedCosine (static_cast<double> (n) / static_cast<double> (fadeSamples)));
    }

    return result;
}

} // namespace drenched
