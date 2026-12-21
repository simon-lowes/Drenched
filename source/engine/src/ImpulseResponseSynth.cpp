#include "drenched/ImpulseResponseSynth.h"
#include "drenched/Ambisonics.h"
#include "drenched/RecordedResponse.h"
#include "drenched/Spaces.h"
#include "Bands.h"

#include <pffft/pffft.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <new>
#include <numbers>

namespace drenched
{

namespace
{

using bands::bandOf;
using bands::energyOf;
using bands::raisedCosine;

constexpr double speedOfSound = 343.0;   // m/s at 20 °C
constexpr double maxLengthSeconds = 25.0;
constexpr double leadInSeconds = 0.02;   // room for zero-phase filter pre-ringing, trimmed off
constexpr double directMarginSeconds = 0.001;
constexpr double tailRangeDb = 70.0;     // the tail runs until its slowest band is 70 dB down
constexpr double endFadeSeconds = 0.05;
constexpr double defaultEarlyLateAngle = 0.55 * std::numbers::pi / 2.0;

struct Vec3 { double x, y, z; };

double distance (const Vec3& a, const Vec3& b) noexcept
{
    return std::sqrt ((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

/** Small, fast, well-mixed generator (SplitMix64) so every platform gets the same tail. */
class Noise
{
public:
    explicit Noise (std::uint64_t seed) : state (seed) {}

    /** Uniform in [-1, 1). */
    float next() noexcept
    {
        state += 0x9E3779B97F4A7C15ull;
        auto z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        z ^= z >> 31;
        return static_cast<float> (static_cast<double> (z >> 11) * (2.0 / 9007199254740992.0) - 1.0);
    }

private:
    std::uint64_t state;
};

void addInterpolated (std::vector<float>& buffer, double position, double gain) noexcept
{
    if (position < 0.0)
        return;

    const auto index = static_cast<std::size_t> (position);

    if (index + 1 >= buffer.size())
        return;

    const auto frac = position - static_cast<double> (index);
    buffer[index] += static_cast<float> (gain * (1.0 - frac));
    buffer[index + 1] += static_cast<float> (gain * frac);
}


/** RT60 at any frequency: straight lines between the octave-band values on a
    log-frequency axis, held flat beyond the outer bands. */
double rtAt (const std::array<double, 8>& rt, double frequency) noexcept
{
    if (frequency <= decayBandCentres.front())
        return rt.front();

    if (frequency >= decayBandCentres.back())
        return rt.back();

    const auto position = std::log2 (frequency / decayBandCentres.front()); // octaves above 63 Hz
    const auto band = std::min (static_cast<std::size_t> (position), std::size_t (6));
    const auto frac = std::clamp (position - static_cast<double> (band), 0.0, 1.0);
    return rt[band] + frac * (rt[band + 1] - rt[band]);
}

/** Shapes a noise signal so every frequency decays to -60 dB at its own RT60,
    by short-time Fourier analysis and resynthesis (square-root Hann windows,
    75% overlap). Working bin by bin rather than band by band means the decay
    follows the curve exactly: a fast-decaying band is not masked by the
    slower skirts of its neighbours. Time zero of the decay is sample 'start'. */
std::vector<float> shapeDecay (const std::vector<float>& noise, std::size_t start, const std::array<double, 8>& rt, double sampleRate)
{
    std::size_t frame = 256;

    while (static_cast<double> (frame) < 0.021 * sampleRate)
        frame *= 2;

    const auto hop = frame / 4;
    const auto bins = frame / 2;

    std::unique_ptr<PFFFT_Setup, void (*) (PFFFT_Setup*)> setup (pffft_new_setup (static_cast<int> (frame), PFFFT_REAL), pffft_destroy_setup);
    std::unique_ptr<float, void (*) (void*)> buffer (static_cast<float*> (pffft_aligned_malloc (frame * sizeof (float))), pffft_aligned_free);
    std::unique_ptr<float, void (*) (void*)> spectrum (static_cast<float*> (pffft_aligned_malloc (frame * sizeof (float))), pffft_aligned_free);
    std::unique_ptr<float, void (*) (void*)> work (static_cast<float*> (pffft_aligned_malloc (frame * sizeof (float))), pffft_aligned_free);

    if (setup == nullptr || buffer == nullptr || spectrum == nullptr || work == nullptr)
        throw std::bad_alloc();

    std::vector<float> window (frame);

    for (std::size_t n = 0; n < frame; ++n)
        window[n] = static_cast<float> (std::sin (std::numbers::pi * (static_cast<double> (n) + 0.5) / static_cast<double> (frame)));

    // Per-bin decay rate in dB per second.
    std::vector<double> dbPerSecond (bins + 1);

    for (std::size_t k = 0; k <= bins; ++k)
        dbPerSecond[k] = 60.0 / rtAt (rt, static_cast<double> (k) * sampleRate / static_cast<double> (frame));

    std::vector<float> out (noise.size() + frame, 0.0f);
    const auto norm = 1.0f / (static_cast<float> (frame) * 2.0f); // inverse FFT scale and Hann overlap sum

    // Each bin's gain, 10^(-dB per second * seconds / 20). Once the frames are
    // past the start, seconds grows by one hop per frame, so the gain falls by a
    // fixed factor per frame: a multiply instead of a pow per bin.
    const auto hopSeconds = static_cast<double> (hop) / sampleRate;
    std::vector<double> gain (bins + 1), fall (bins + 1);

    for (std::size_t k = 0; k <= bins; ++k)
        fall[k] = std::pow (10.0, -dbPerSecond[k] * hopSeconds / 20.0);

    auto started = false;
    auto* buf = buffer.get();
    auto* spec = spectrum.get();
    auto* wrk = work.get();

    for (std::size_t pos = 0; pos < noise.size(); pos += hop)
    {
        for (std::size_t n = 0; n < frame; ++n)
            buf[n] = pos + n < noise.size() ? noise[pos + n] * window[n] : 0.0f;

        pffft_transform_ordered (setup.get(), buf, spec, wrk, PFFFT_FORWARD);

        const auto centre = static_cast<double> (pos + frame / 2) - static_cast<double> (start);
        const auto seconds = std::max (0.0, centre / sampleRate);

        if (! started || seconds <= 0.0)
        {
            for (std::size_t k = 0; k <= bins; ++k)
                gain[k] = std::pow (10.0, -dbPerSecond[k] * seconds / 20.0);

            started = seconds > 0.0;
        }
        else
        {
            for (std::size_t k = 0; k <= bins; ++k)
                gain[k] *= fall[k];
        }

        const auto gainAt = [&] (std::size_t k) { return static_cast<float> (gain[k]); };

        spec[0] *= gainAt (0);
        spec[1] *= gainAt (bins);

        for (std::size_t k = 1; k < bins; ++k)
        {
            const auto g = gainAt (k);
            spec[2 * k] *= g;
            spec[2 * k + 1] *= g;
        }

        pffft_transform_ordered (setup.get(), spec, buf, wrk, PFFFT_BACKWARD);

        for (std::size_t n = 0; n < frame; ++n)
            out[pos + n] += buf[n] * window[n] * norm;
    }

    out.resize (noise.size());
    return out;
}

} // namespace

double sizeScale (const ImpulseResponseRequest& request) noexcept
{
    return std::clamp (static_cast<double> (request.sizePercent), 50.0, 150.0) / 100.0;
}

std::array<double, 8> decayFor (const ImpulseResponseRequest& request, double right) noexcept
{
    const auto& r = request.rightDecaySeconds;
    const auto split = std::any_of (r.begin(), r.end(), [] (float seconds) { return seconds > 0.0f; });
    const auto w = split ? std::clamp (right, 0.0, 1.0) : 0.0;

    std::array<double, 8> rt {};

    for (std::size_t b = 0; b < 8; ++b)
    {
        const auto onLeft = std::clamp (static_cast<double> (request.decaySeconds[b]), 0.05, 20.0);
        const auto onRight = std::clamp (static_cast<double> (r[b]), 0.05, 20.0);

        // A decay's rate (dB per second) goes as 1 / RT60, so a centred output
        // hearing both sides decays at the mean of their rates.
        rt[b] = w <= 0.0 ? onLeft : w >= 1.0 ? onRight : 1.0 / ((1.0 - w) / onLeft + w / onRight);
    }

    return rt;
}

namespace
{
    float listenerDistanceFor (double depth, float distancePercent) noexcept
    {
        const auto nearest = std::min (1.5, depth * 0.15);
        return static_cast<float> (nearest + std::clamp (distancePercent, 0.0f, 100.0f) / 100.0 * (depth * 0.85 - nearest));
    }
}

float listenerDistanceMetres (int space, float sizePercent, float distancePercent) noexcept
{
    const auto& room = bundledSpaces[static_cast<std::size_t> (std::clamp (space, 0, static_cast<int> (bundledSpaces.size()) - 1))];
    return listenerDistanceFor (static_cast<double> (room.depth) * sizePercent / 100.0, distancePercent);
}

float listenerDistanceMetres (const ImpulseResponseRequest& request) noexcept
{
    return listenerDistanceFor (roomMetresOf (request).depth, request.distancePercent);
}

RoomMetres roomMetresOf (const ImpulseResponseRequest& request) noexcept
{
    const auto scale = sizeScale (request);
    const auto& described = request.roomMetres;

    // A described room: its own sides, kept sensible whatever a session says.
    if (described[0] > 0.0f && described[1] > 0.0f && described[2] > 0.0f
        && std::isfinite (described[0]) && std::isfinite (described[1]) && std::isfinite (described[2]))
    {
        return { std::clamp (static_cast<double> (described[0]), 0.6, 400.0) * scale,
                 std::clamp (static_cast<double> (described[1]), 0.6, 400.0) * scale,
                 std::clamp (static_cast<double> (described[2]), 0.6, 120.0) * scale };
    }

    const auto spaceIndex = std::clamp (request.space, 0, static_cast<int> (bundledSpaces.size()) - 1);
    const auto& room = bundledSpaces[static_cast<std::size_t> (spaceIndex)];
    return { room.width * scale, room.depth * scale, room.height * scale };
}

ListeningPositions listeningPositionsOf (const ImpulseResponseRequest& request) noexcept
{
    const auto [W, D, H] = roomMetresOf (request);

    // Within lo .. hi, or halfway between them in a room too small for both margins.
    const auto within = [] (double v, double lo, double hi) { return lo <= hi ? std::clamp (v, lo, hi) : 0.5 * (lo + hi); };

    // Two sources across the stage, either side of where the sound is placed
    // (kept clear of the side walls), two receivers 60 cm apart, the listener
    // at least 50 cm in front of the stage and 30 cm from the back wall. A room
    // too shallow for that puts the stage in its front part and the listener
    // halfway from there to the back wall.
    const auto roomy = D >= 1.3;
    const auto sourceY = roomy ? std::clamp (D * 0.12, 0.5, 4.0) : std::min (0.5, 0.4 * D);
    const auto sourceZ = std::min (1.6, H * 0.6);
    const auto sourceSpread = std::min (1.5, W * 0.15);
    const auto sourceX = within (static_cast<double> (request.sourceX) * W, sourceSpread + 0.3, W - sourceSpread - 0.3);
    const auto listenerY = roomy ? std::clamp (static_cast<double> (listenerDistanceMetres (request)), sourceY + 0.5, D - 0.3)
                                 : 0.5 * (sourceY + D);
    const auto listenerX = within (static_cast<double> (request.listenerX) * W, 0.6, W - 0.6);
    const auto listenerZ = std::min (1.4, H * 0.5);
    const auto ears = std::min (0.3, W * 0.25);

    return { { { { sourceX - sourceSpread, sourceY, sourceZ }, { sourceX + sourceSpread, sourceY, sourceZ } } },
             { { { listenerX - ears, listenerY, listenerZ }, { listenerX + ears, listenerY, listenerZ } } } };
}

bool playsMics (const ImpulseResponseRequest& request) noexcept
{
    return ! request.mics.empty() && ! request.algorithmic
        && (request.recorded == nullptr || request.spatial != nullptr);
}

namespace
{

/** The room as one side of it decays: per band RT60s, a wall bounce's pressure
    reflection, and the diffuse field's level relative to a direct sound at 1 m. */
struct RoomSide
{
    std::array<double, 8> rt {}, reflection {};
    double betaMid = 0.0, reverberantEnergy = 0.0;
};

RoomSide roomSide (const ImpulseResponseRequest& request, double side, double volume, double surface) noexcept
{
    RoomSide r;
    r.rt = decayFor (request, side);

    for (std::size_t b = 0; b < 8; ++b)
    {
        // Sabine: the mean absorption this band's RT60 implies, then the
        // pressure reflection coefficient of one wall bounce.
        const auto alpha = std::clamp (0.161 * volume / (surface * r.rt[b]), 0.02, 0.98);
        r.reflection[b] = std::sqrt (1.0 - alpha);
    }

    r.betaMid = 0.5 * (r.reflection[3] + r.reflection[4]);

    // Diffuse-field theory: reverberant energy relative to a direct sound at
    // 1 m is 1 / rc^2, with rc the critical distance.
    const auto rtMid = 0.5 * (r.rt[3] + r.rt[4]);
    const auto criticalDistance = 0.057 * std::sqrt (volume / rtMid);
    r.reverberantEnergy = 1.0 / (criticalDistance * criticalDistance);
    return r;
}

/** Calls visit (image, bounces) for every image of a source in a W x D x H shoebox
    within reach metres of anything. */
template <typename Visit>
void forEachImage (const Vec3& source, double W, double D, double H, double reach, Visit&& visit)
{
    const auto nx = static_cast<int> (std::ceil (reach / (2.0 * W))) + 1;
    const auto ny = static_cast<int> (std::ceil (reach / (2.0 * D))) + 1;
    const auto nz = static_cast<int> (std::ceil (reach / (2.0 * H))) + 1;

    for (int px = 0; px <= 1; ++px)
    for (int i = -nx; i <= nx; ++i)
    for (int py = 0; py <= 1; ++py)
    for (int j = -ny; j <= ny; ++j)
    for (int pz = 0; pz <= 1; ++pz)
    for (int k = -nz; k <= nz; ++k)
    {
        const Vec3 image { (1 - 2 * px) * source.x + 2.0 * i * W,
                           (1 - 2 * py) * source.y + 2.0 * j * D,
                           (1 - 2 * pz) * source.z + 2.0 * k * H };

        const auto bounces = std::abs (i - px) + std::abs (i) + std::abs (j - py) + std::abs (j) + std::abs (k - pz) + std::abs (k);
        visit (image, bounces);
    }
}

/** A mic's place in the room, in metres, inside it. */
Vec3 micPosition (const VirtualMic& mic, const ListeningPositions& positions, double W, double D, double H) noexcept
{
    if (mic.onMain)
    {
        // Between the main pair's two receivers, by where it is panned.
        const auto t = 0.5 * (std::clamp (std::isfinite (mic.pan) ? static_cast<double> (mic.pan) : 0.0, -1.0, 1.0) + 1.0);
        const auto& a = positions.receivers[0];
        const auto& b = positions.receivers[1];
        return { a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), a.z + t * (b.z - a.z) };
    }

    const auto inside = [] (float v, double size)
    {
        const auto margin = std::min (0.05, 0.5 * size);
        return std::clamp (std::isfinite (v) ? static_cast<double> (v) : 0.5 * size, margin, size - margin);
    };

    return { inside (mic.position[0], W), inside (mic.position[1], D), inside (mic.position[2], H) };
}

/** Moves each lane's mic places as its MicMove asks: turned about the middle of the lane's
    mics (in the floor's plane), then across and along, each kept just inside the room. */
void moveLanes (std::vector<Vec3>& places, const std::vector<VirtualMic>& mics, const std::array<MicMove, micGroupSlots>& moves,
                double W, double D, double H) noexcept
{
    const auto finite = [] (float v, float limit) { return std::isfinite (v) ? static_cast<double> (std::clamp (v, -limit, limit)) : 0.0; };
    const auto inside = [] (double v, double size)
    {
        const auto margin = std::min (0.05, 0.5 * size);
        return std::clamp (v, margin, size - margin);
    };

    for (std::size_t slot = 0; slot < moves.size(); ++slot)
    {
        const auto& move = moves[slot];

        if (move == MicMove {})
            continue;

        double cx = 0.0, cy = 0.0;
        int n = 0;

        for (std::size_t m = 0; m < places.size(); ++m)
            if (mics[m].slot == static_cast<int> (slot))
            {
                cx += places[m].x;
                cy += places[m].y;
                ++n;
            }

        if (n == 0)
            continue;

        cx /= n;
        cy /= n;

        // Turning right: what was ahead of the middle (towards the stage) swings towards
        // the right-hand wall, as the mics' aims do (see micAim()).
        const auto t = finite (move.turnDegrees, 180.0f) * std::numbers::pi / 180.0;
        const auto c = std::cos (t), s = std::sin (t);
        const auto across = finite (move.acrossMetres, 1000.0f), along = finite (move.alongMetres, 1000.0f);

        for (std::size_t m = 0; m < places.size(); ++m)
        {
            if (mics[m].slot != static_cast<int> (slot))
                continue;

            const auto dx = places[m].x - cx, dy = places[m].y - cy;
            places[m] = { inside (cx + dx * c - dy * s + across, W), inside (cy + dx * s + dy * c + along, D), inside (places[m].z, H) };
        }
    }
}

double micDelaySeconds (const VirtualMic& mic) noexcept
{
    return std::isfinite (mic.delayMs) ? std::clamp (static_cast<double> (mic.delayMs), 0.0, 50.0) / 1000.0 : 0.0;
}

double micPattern (const VirtualMic& mic) noexcept
{
    return std::isfinite (mic.pattern) ? std::clamp (static_cast<double> (mic.pattern), 0.0, 1.0) : 0.0;
}

double micSide (const VirtualMic& mic) noexcept
{
    return 0.5 * (std::clamp (std::isfinite (mic.pan) ? static_cast<double> (mic.pan) : 0.0, -1.0, 1.0) + 1.0);
}

/** Renders each of a request's mics in its lane (request.micSlot) from each source:
    take (mic index, source, signal) once for each, the signal `length` samples long
    from time zero. Returns the length and the level every signal is then brought to,
    the same for every lane of the rig.

    `harmonics` can make a mic an Ambisonic component of second or third order: an
    ACN index from 4 to 15 for mic m in harmonics[m] (anything else leaves the mic as
    it is). Such a mic picks up as that spherical harmonic, facing as a mic of its
    own aimed at the stage would, and hears that component of the diffuse field. */
struct MicRender
{
    std::size_t length = 0;
    float gain = 0.0f;
};

template <typename Take>
MicRender renderMics (const ImpulseResponseRequest& request, Take&& take, const std::vector<int>& harmonics = {})
{
    const auto sr = request.sampleRate;
    const auto [W, D, H] = roomMetresOf (request);
    const auto volume = W * D * H;
    const auto surface = 2.0 * (W * D + W * H + D * H);

    const auto positions = listeningPositionsOf (request);
    const auto toVec = [] (const ListeningPositions::Point& p) { return Vec3 { p.x, p.y, p.z }; };
    const std::array<Vec3, 2> sources { toVec (positions.sources[0]), toVec (positions.sources[1]) };
    const std::array<Vec3, 2> receivers { toVec (positions.receivers[0]), toVec (positions.receivers[1]) };

    const auto count = std::min (request.mics.size(), static_cast<std::size_t> (maxMics));
    const auto mics = turnedMics (request.mics, request.laneMoves);

    // Everything that sets the timing and the level is taken from the whole rig, not
    // just the mics this kernel plays, so every lane of it lines up and keeps its balance.
    std::vector<Vec3> places (count);
    Vec3 centre { 0.0, 0.0, 0.0 };

    for (std::size_t m = 0; m < count; ++m)
        places[m] = micPosition (mics[m], positions, W, D, H);

    moveLanes (places, mics, request.laneMoves, W, D, H);

    for (std::size_t m = 0; m < count; ++m)
    {
        centre = { centre.x + places[m].x / static_cast<double> (count), centre.y + places[m].y / static_cast<double> (count),
                   centre.z + places[m].z / static_cast<double> (count) };
    }

    // Time zero sits just before the earliest direct sound any mic hears.
    double earliest = 1.0e9;
    std::vector<double> arrival (count); // each mic's own direct sound, from time zero

    for (std::size_t m = 0; m < count; ++m)
    {
        arrival[m] = 1.0e9;

        for (const auto& s : sources)
            arrival[m] = std::min (arrival[m], distance (s, places[m]) / speedOfSound + micDelaySeconds (mics[m]));

        earliest = std::min (earliest, arrival[m]);
    }

    const auto offset = std::max (0.0, earliest - directMarginSeconds);

    for (auto& a : arrival)
        a -= offset;

    const auto mixingTime = std::clamp (std::sqrt (volume) / 1000.0, 0.01, 0.2);
    const auto earlyEnd = 2.0 * mixingTime;

    // The main pair's sides, for the level every mic is measured against.
    const std::array<RoomSide, 2> mainSides { roomSide (request, 0.0, volume, surface), roomSide (request, 1.0, volume, surface) };
    const auto slowest = std::max (*std::max_element (mainSides[0].rt.begin(), mainSides[0].rt.end()),
                                   *std::max_element (mainSides[1].rt.begin(), mainSides[1].rt.end()));
    const auto tailSeconds = std::min (maxLengthSeconds, std::max (earlyEnd + 0.05, slowest * tailRangeDb / 60.0));
    const auto latest = count > 0 ? *std::max_element (arrival.begin(), arrival.end()) : 0.0;

    const auto lead = static_cast<std::size_t> (std::ceil (leadInSeconds * sr));
    const auto length = static_cast<std::size_t> (std::ceil ((std::min (maxLengthSeconds, latest + tailSeconds)) * sr));
    const auto earlyLength = lead + static_cast<std::size_t> (std::ceil ((latest + earlyEnd + 0.01) * sr));

    const auto angle = std::clamp (static_cast<double> (request.earlyLatePercent), 0.0, 100.0) / 100.0 * std::numbers::pi / 2.0;
    const auto earlyGain = std::cos (angle) / std::cos (defaultEarlyLateAngle);
    const auto lateGain = std::sin (angle) / std::sin (defaultEarlyLateAngle);

    // The level: the energy the main pair would have in this room (as the main pair's
    // own response is brought to, see below), so a pair of omnis where the main pair
    // stands plays about as loud as the room without mics, and each mic added to the
    // rig adds to it, as on a desk.
    double reference = 0.0;
    {
        const auto mainOffset = [&]
        {
            double first = 1.0e9;

            for (const auto& s : sources)
                for (const auto& r : receivers)
                    first = std::min (first, distance (s, r) / speedOfSound);

            return std::max (0.0, first - directMarginSeconds);
        }();

        for (std::size_t path = 0; path < 4; ++path)
        {
            const auto& side = mainSides[path % 2];
            const auto& receiver = receivers[path % 2];
            double early = 0.0, images = 0.0;

            forEachImage (sources[path / 2], W, D, H, (mainOffset + earlyEnd) * speedOfSound, [&] (const Vec3& image, int bounces)
            {
                const auto r = std::max (0.1, distance (image, receiver));
                const auto t = r / speedOfSound - mainOffset;

                if (t > earlyEnd)
                    return;

                const auto g = std::pow (side.betaMid, bounces) / r * (1.0 - raisedCosine ((t - mixingTime) / (earlyEnd - mixingTime)));
                early += g * g;

                if (bounces > 0)
                    images += g * g;
            });

            const auto late = std::max (side.reverberantEnergy - images, 0.25 * side.reverberantEnergy);
            reference += earlyGain * earlyGain * early + lateGain * lateGain * late;
        }
    }

    // The diffuse field each source sets up, as first-order B-format (W and the three
    // figure-8s, each with a third of W's energy as in a diffuse field): coincident mics
    // hear it together, so their pickups correlate as real ones do. Each mic also hears
    // a share of its own, more of it the further it stands from the rig's centre. Mics
    // that are higher-order components (see harmonics) need the field to their order:
    // each further component its own noise, with 1 / (2n + 1) of W's energy.
    const auto isHigher = [] (int acn) { return acn >= 4 && acn < 16; };
    std::size_t fieldChannels = 4;

    for (std::size_t m = 0; m < std::min (harmonics.size(), count); ++m)
        if (isHigher (harmonics[m]))
            fieldChannels = std::max (fieldChannels, static_cast<std::size_t> (harmonics[m]) + 1);

    const auto noiseLength = lead + length;
    std::array<std::vector<std::vector<float>>, 2> field;

    for (std::size_t s = 0; s < 2; ++s)
    {
        field[s].resize (fieldChannels);

        for (std::size_t c = 0; c < fieldChannels; ++c)
        {
            auto& channel = field[s][c];
            channel.resize (noiseLength);
            const auto n = layouts::ambisonicOrderOf (static_cast<int> (c));
            Noise generator ((c < 4 ? 0x5A1D0B3Eu + 104729u * (4u * static_cast<unsigned> (s) + static_cast<unsigned> (c))
                                    : 0x3B9ACA07u + 104729u * (16u * static_cast<unsigned> (s) + static_cast<unsigned> (c)))
                             ^ request.noiseSeed);
            const auto scale = c == 0 ? 1.0f : static_cast<float> (std::sqrt (1.0 / (2.0 * n + 1.0)));

            for (auto& v : channel)
                v = generator.next() * scale;
        }
    }

    std::vector<float> noise (noiseLength), heard (length);

    for (std::size_t m = 0; m < count; ++m)
    {
        const auto& mic = mics[m];

        if (mic.slot != request.micSlot)
            continue;

        const auto& place = places[m];
        const auto side = roomSide (request, micSide (mic), volume, surface);
        const auto pattern = micPattern (mic);
        const auto aim = micAim (mic);
        const auto polarity = mic.invert ? -1.0 : 1.0;
        const auto delay = micDelaySeconds (mic);

        // How far from the rig's centre: within half a metre, mostly the shared field.
        const auto spread = distance (place, centre) / 0.5;
        const auto coherence = 1.0 / (1.0 + spread * spread);
        const auto shared = std::sqrt (coherence);
        const auto own = std::sqrt (1.0 - coherence);
        const auto acn = m < harmonics.size() && isHigher (harmonics[m]) ? harmonics[m] : -1;
        const auto efficiency = acn >= 0 ? 1.0 / (2.0 * layouts::ambisonicOrderOf (acn) + 1.0) // the component's share of a diffuse field
                                         : (1.0 - pattern) * (1.0 - pattern) + pattern * pattern / 3.0; // diffuse pickup, 1/3 for a cardioid

        // A higher-order component's axes: ahead (the stage), left and up, as figure-8s of
        // its own would face.
        std::array<std::array<double, 3>, 3> axes {};

        if (acn >= 0)
        {
            auto facing = mic;
            facing.azimuthDegrees = 0.0f;
            facing.elevationDegrees = 0.0f;
            axes[0] = micAim (facing);
            facing.azimuthDegrees = -90.0f;
            axes[1] = micAim (facing);
            facing.azimuthDegrees = 0.0f;
            facing.elevationDegrees = 90.0f;
            axes[2] = micAim (facing);
        }

        const auto along = [] (const std::array<double, 3>& a, const std::array<double, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };

        for (std::size_t s = 0; s < 2; ++s)
        {
            const auto direct = distance (sources[s], place) / speedOfSound + delay - offset;

            // ---- Early reflections, weighted by where each arrives from ----
            std::array<std::vector<float>, 8> early;

            for (auto& train : early)
                train.assign (earlyLength, 0.0f);

            double imageEnergyMid = 0.0;

            forEachImage (sources[s], W, D, H, (direct + offset + earlyEnd) * speedOfSound, [&] (const Vec3& image, int bounces)
            {
                const auto r = std::max (0.1, distance (image, place));
                const auto t = r / speedOfSound + delay - offset; // from time zero
                const auto since = t - direct;

                if (since > earlyEnd)
                    return;

                const auto taper = 1.0 - raisedCosine ((since - mixingTime) / (earlyEnd - mixingTime));
                const std::array<double, 3> from { (image.x - place.x) / r, (image.y - place.y) / r, (image.z - place.z) / r };
                const auto pickup = acn >= 0 ? static_cast<double> (sphericalHarmonics (along (from, axes[0]), along (from, axes[1]), along (from, axes[2]))[static_cast<std::size_t> (acn)])
                                             : (1.0 - pattern) + pattern * (aim[0] * from[0] + aim[1] * from[1] + aim[2] * from[2]);
                const auto position = static_cast<double> (lead) + t * sr;

                for (std::size_t b = 0; b < 8; ++b)
                    addInterpolated (early[b], position, polarity * pickup * std::pow (side.reflection[b], bounces) / r * taper);

                if (bounces > 0)
                {
                    const auto g = std::pow (side.betaMid, bounces) / r * taper;
                    imageEnergyMid += g * g;
                }
            });

            std::vector<float> earlyPart (earlyLength, 0.0f);

            for (std::size_t b = 0; b < 8; ++b)
            {
                const auto band = bandOf (std::move (early[b]), b, sr);

                for (std::size_t n = 0; n < earlyLength; ++n)
                    earlyPart[n] += band[n];
            }

            // ---- Late field: the diffuse field through the mic's pattern ----
            const auto start = lead + static_cast<std::size_t> (std::max (0.0, direct) * sr);
            Noise generator (mic.seed ^ (0x9E3779B97F4A7C15ull * (s + 1)) ^ request.noiseSeed);
            const auto ownScale = static_cast<float> (own * std::sqrt (efficiency));

            for (std::size_t n = 0; n < noiseLength; ++n)
            {
                const auto x = field[s][1][n] * aim[0] + field[s][2][n] * aim[1] + field[s][3][n] * aim[2];
                const auto heard = shared * (acn >= 0 ? static_cast<double> (field[s][static_cast<std::size_t> (acn)][n])
                                                      : (1.0 - pattern) * field[s][0][n] + pattern * x);
                const auto value = static_cast<float> (heard) + ownScale * generator.next();
                const auto t = n < start ? -1.0 : static_cast<double> (n - start) / sr;
                noise[n] = t < 0.0 ? 0.0f : value * static_cast<float> (raisedCosine (t / mixingTime));
            }

            const auto late = shapeDecay (noise, start, side.rt, sr);

            // The diffuse level not already carried by the early images, as an omni would
            // hear it; the pattern then takes its share.
            const auto lateTarget = std::max (side.reverberantEnergy - imageEnergyMid, 0.25 * side.reverberantEnergy) * efficiency;
            const auto lateEnergy = energyOf (late);
            const auto lateScale = lateEnergy > 0.0 ? polarity * std::sqrt (lateTarget / lateEnergy) : 0.0;

            for (std::size_t n = 0; n < length; ++n)
            {
                const auto src = n + lead;
                const auto e = src < earlyLength ? static_cast<double> (earlyPart[src]) : 0.0;
                heard[n] = static_cast<float> (earlyGain * e + lateGain * lateScale * late[src]);
            }

            take (m, s, heard);
        }
    }

    // One level for every lane, brought to where the main pair's response is (each
    // output about half the input energy).
    return { length, reference > 0.0 ? static_cast<float> (std::sqrt (1.0 / reference)) : 0.0f };
}

/** Brings rendered signals to their level and fades out their last moments. */
void finishMics (std::vector<float>& signal, const MicRender& render, double sampleRate)
{
    const auto fade = std::min (render.length, static_cast<std::size_t> (endFadeSeconds * sampleRate));

    for (auto& v : signal)
        v *= render.gain;

    for (std::size_t n = 0; n < fade; ++n)
        signal[render.length - 1 - n] *= static_cast<float> (raisedCosine (static_cast<double> (n) / static_cast<double> (fade)));
}

ImpulseResponseSet synthesiseMics (const ImpulseResponseRequest& request)
{
    ImpulseResponseSet result;
    result.sampleRate = request.sampleRate;

    const auto render = renderMics (request, [&] (std::size_t m, std::size_t s, const std::vector<float>& heard)
    {
        const auto panAngle = micSide (request.mics[m]) * std::numbers::pi / 2.0;
        const std::array<double, 2> pan { std::cos (panAngle), std::sin (panAngle) };

        for (std::size_t o = 0; o < 2; ++o)
        {
            auto& out = result.paths[2 * s + o];
            out.resize (heard.size(), 0.0f);

            for (std::size_t n = 0; n < heard.size(); ++n)
                out[n] += static_cast<float> (pan[o] * heard[n]);
        }
    });

    for (auto& p : result.paths)
    {
        p.resize (render.length, 0.0f);
        finishMics (p, render, request.sampleRate);
    }

    return result;
}

} // namespace

std::vector<std::vector<float>> synthesiseAmbisonic (const ImpulseResponseRequest& request, int order)
{
    // Four coincident mics where the main pair stands: an omni for W and figure-8s
    // facing left (Y), up (Z) and the stage (X). A figure-8 hears cos (angle), which is
    // just what SN3D asks of each first-order channel.
    auto wanted = request;
    wanted.mics.clear();
    wanted.micSlot = -1;

    const auto mic = [] (float azimuth, float elevation, float pattern)
    {
        VirtualMic m;
        m.onMain = true;
        m.azimuthDegrees = azimuth;
        m.elevationDegrees = elevation;
        m.pattern = pattern;
        return m;
    };

    wanted.mics = { mic (0.0f, 0.0f, 0.0f), mic (-90.0f, 0.0f, 1.0f), mic (0.0f, 90.0f, 1.0f), mic (0.0f, 0.0f, 1.0f) };

    // Past first order, a coincident mic for each further component, picking up as its
    // spherical harmonic (see renderMics()).
    const auto perSource = layouts::ambisonic (order).size();
    std::vector<int> harmonics (perSource, -1);

    for (std::size_t c = 4; c < perSource; ++c)
    {
        wanted.mics.push_back (mic (0.0f, 0.0f, 0.0f));
        harmonics[c] = static_cast<int> (c);
    }

    std::vector<std::vector<float>> channels (2 * perSource);
    const auto render = renderMics (wanted, [&] (std::size_t m, std::size_t s, const std::vector<float>& heard)
    {
        channels[perSource * s + m] = heard;
    }, harmonics);

    for (auto& c : channels)
    {
        c.resize (render.length, 0.0f);
        finishMics (c, render, request.sampleRate);
    }

    return channels;
}

std::optional<SpotTwin> modelSpotTwin (const ImpulseResponseRequest& request)
{
    if (! request.movesAtSpot || ! playsMics (request) || request.recorded == nullptr || request.spatial == nullptr
        || request.micSlot < 0 || request.micSlot >= micGroupSlots)
        return std::nullopt;

    const auto& move = request.laneMoves[static_cast<std::size_t> (request.micSlot)];
    const auto finite = [] (float v) { return std::isfinite (v) ? static_cast<double> (v) : 0.0; };
    auto across = finite (move.acrossMetres), along = finite (move.alongMetres);
    const auto reach = std::hypot (across, along);

    if (reach <= 0.0)
        return std::nullopt;

    if (reach > spotMoveMetres)
    {
        across *= spotMoveMetres / reach;
        along *= spotMoveMetres / reach;
    }

    // The twin: the recorded room's shoebox and measured decay, unstretched (Size
    // stretches the whole response afterwards, as it does the recording), the spot
    // where the main pair stands by default. Early sound only.
    const auto& analysed = request.recorded->room;
    auto twin = request;
    twin.recorded.reset();
    twin.spatial.reset();
    twin.algorithmic = false;
    twin.roomMetres = { analysed.width, analysed.depth, analysed.height };
    twin.decaySeconds = analysed.decaySeconds;
    twin.rightDecaySeconds = {};
    twin.sizePercent = 100.0f;
    twin.distancePercent = 40.0f;
    twin.listenerX = 0.5f;
    twin.sourceX = 0.5f;
    twin.earlyLatePercent = 0.0f;

    const auto positions = listeningPositionsOf (twin);
    const auto& a = positions.receivers[0];
    const auto& b = positions.receivers[1];
    const std::array<float, 3> spot { static_cast<float> (0.5 * (a.x + b.x)), static_cast<float> (0.5 * (a.y + b.y)),
                                      static_cast<float> (0.5 * (a.z + b.z)) };

    // Every mic stands at the spot, as at a captured one, and one more that no lane
    // plays and never moves keeps time zero at the spot's own direct sound.
    VirtualMic anchor;
    anchor.position = spot;
    anchor.slot = -2;
    twin.mics.assign (1, anchor);

    for (const auto& m : request.mics)
    {
        if (twin.mics.size() >= static_cast<std::size_t> (maxMics))
            break;

        auto placed = m;
        placed.onMain = false;
        placed.position = spot;
        twin.mics.push_back (placed);
    }

    auto still = request.laneMoves;

    for (auto& m : still)
    {
        m.acrossMetres = 0.0f;
        m.alongMetres = 0.0f;
    }

    auto moved = still;
    moved[static_cast<std::size_t> (request.micSlot)].acrossMetres = static_cast<float> (across);
    moved[static_cast<std::size_t> (request.micSlot)].alongMetres = static_cast<float> (along);

    SpotTwin out;
    twin.laneMoves = still;
    out.atSpot = synthesiseMics (twin);
    twin.laneMoves = moved;
    out.moved = synthesiseMics (twin);

    const auto [W, D, H] = roomMetresOf (twin);
    const auto mixingTime = std::clamp (std::sqrt (W * D * H) / 1000.0, 0.01, 0.2);
    out.crossoverStart = mixingTime;
    out.crossoverEnd = 2.0 * mixingTime;
    return out;
}

ImpulseResponseSet synthesiseImpulseResponse (const ImpulseResponseRequest& request)
{
    if (playsMics (request) && request.recorded == nullptr)
        return synthesiseMics (request);

    const auto sr = request.sampleRate;
    const auto [W, D, H] = roomMetresOf (request);
    const auto volume = W * D * H;
    const auto surface = 2.0 * (W * D + W * H + D * H);

    // Each receiver (the left and right outputs) hears its own side's decay.
    std::array<std::array<double, 8>, 2> rt {};
    std::array<std::array<double, 8>, 2> reflection {};
    std::array<double, 2> betaMid {}, reverberantEnergy {};

    for (std::size_t side = 0; side < 2; ++side)
    {
        rt[side] = decayFor (request, static_cast<double> (side));

        for (std::size_t b = 0; b < 8; ++b)
        {
            // Sabine: the mean absorption this band's RT60 implies, then the
            // pressure reflection coefficient of one wall bounce.
            const auto alpha = std::clamp (0.161 * volume / (surface * rt[side][b]), 0.02, 0.98);
            reflection[side][b] = std::sqrt (1.0 - alpha);
        }

        betaMid[side] = 0.5 * (reflection[side][3] + reflection[side][4]);

        // Diffuse-field theory: reverberant energy relative to a direct sound at
        // 1 m is 1 / rc^2, with rc the critical distance.
        const auto rtMid = 0.5 * (rt[side][3] + rt[side][4]);
        const auto criticalDistance = 0.057 * std::sqrt (volume / rtMid);
        reverberantEnergy[side] = 1.0 / (criticalDistance * criticalDistance);
    }

    const auto positions = listeningPositionsOf (request);
    const auto toVec = [] (const ListeningPositions::Point& p) { return Vec3 { p.x, p.y, p.z }; };
    const std::array<Vec3, 2> sources { toVec (positions.sources[0]), toVec (positions.sources[1]) };
    const std::array<Vec3, 2> receivers { toVec (positions.receivers[0]), toVec (positions.receivers[1]) };

    // Time zero of the response sits just before the earliest direct sound.
    double earliest = 1.0e9;

    for (const auto& s : sources)
        for (const auto& r : receivers)
            earliest = std::min (earliest, distance (s, r) / speedOfSound);

    const auto offset = std::max (0.0, earliest - directMarginSeconds);

    const auto mixingTime = std::clamp (std::sqrt (volume) / 1000.0, 0.01, 0.2);
    const auto earlyEnd = 2.0 * mixingTime;
    const auto slowest = std::max (*std::max_element (rt[0].begin(), rt[0].end()), *std::max_element (rt[1].begin(), rt[1].end()));
    const auto tailSeconds = std::min (maxLengthSeconds, std::max (earlyEnd + 0.05, slowest * tailRangeDb / 60.0));

    const auto lead = static_cast<std::size_t> (std::ceil (leadInSeconds * sr));
    const auto length = static_cast<std::size_t> (std::ceil (tailSeconds * sr));
    const auto earlyLength = lead + static_cast<std::size_t> (std::ceil ((earlyEnd + 0.01) * sr));

    const auto angle = std::clamp (static_cast<double> (request.earlyLatePercent), 0.0, 100.0) / 100.0 * std::numbers::pi / 2.0;
    const auto earlyGain = std::cos (angle) / std::cos (defaultEarlyLateAngle);
    const auto lateGain = std::sin (angle) / std::sin (defaultEarlyLateAngle);

    ImpulseResponseSet result;
    result.sampleRate = sr;

    for (std::size_t path = 0; path < 4; ++path)
    {
        const auto& source = sources[path / 2];
        const auto side = path % 2;
        const auto& receiver = receivers[side];

        // ---- Early reflections: image sources, one train per octave band ----
        std::array<std::vector<float>, 8> early;

        for (auto& train : early)
            train.assign (earlyLength, 0.0f);

        double imageEnergyMid = 0.0;

        const auto reach = (offset + earlyEnd) * speedOfSound;
        const auto nx = static_cast<int> (std::ceil (reach / (2.0 * W))) + 1;
        const auto ny = static_cast<int> (std::ceil (reach / (2.0 * D))) + 1;
        const auto nz = static_cast<int> (std::ceil (reach / (2.0 * H))) + 1;

        for (int px = 0; px <= 1; ++px)
        for (int i = -nx; i <= nx; ++i)
        for (int py = 0; py <= 1; ++py)
        for (int j = -ny; j <= ny; ++j)
        for (int pz = 0; pz <= 1; ++pz)
        for (int k = -nz; k <= nz; ++k)
        {
            const Vec3 image { (1 - 2 * px) * source.x + 2.0 * i * W,
                               (1 - 2 * py) * source.y + 2.0 * j * D,
                               (1 - 2 * pz) * source.z + 2.0 * k * H };

            const auto r = std::max (0.1, distance (image, receiver));
            const auto t = r / speedOfSound - offset;

            if (t > earlyEnd)
                continue;

            const auto bounces = std::abs (i - px) + std::abs (i) + std::abs (j - py) + std::abs (j) + std::abs (k - pz) + std::abs (k);
            const auto taper = 1.0 - raisedCosine ((t - mixingTime) / (earlyEnd - mixingTime));
            const auto position = static_cast<double> (lead) + t * sr;

            for (std::size_t b = 0; b < 8; ++b)
                addInterpolated (early[b], position, std::pow (reflection[side][b], bounces) / r * taper);

            if (bounces > 0)
            {
                const auto g = std::pow (betaMid[side], bounces) / r * taper;
                imageEnergyMid += g * g;
            }
        }

        std::vector<float> earlyPart (earlyLength, 0.0f);

        for (std::size_t b = 0; b < 8; ++b)
        {
            const auto band = bandOf (std::move (early[b]), b, sr);

            for (std::size_t n = 0; n < earlyLength; ++n)
                earlyPart[n] += band[n];
        }

        // ---- Late tail: decorrelated noise, each band decaying at its RT60 ----
        std::vector<float> noise (lead + length, 0.0f);
        Noise generator ((0xD5E7C1A0u + 7919u * path) ^ request.noiseSeed);

        for (std::size_t n = lead; n < noise.size(); ++n)
        {
            const auto t = static_cast<double> (n - lead) / sr;
            noise[n] = generator.next() * static_cast<float> (raisedCosine (t / mixingTime));
        }

        const auto late = shapeDecay (noise, lead, rt[side], sr);

        // Scale the tail to the diffuse-field level not already carried by the early images.
        const auto lateTarget = std::max (reverberantEnergy[side] - imageEnergyMid, 0.25 * reverberantEnergy[side]);
        const auto lateEnergy = energyOf (late);
        const auto lateScale = lateEnergy > 0.0 ? std::sqrt (lateTarget / lateEnergy) : 0.0;

        auto& out = result.paths[path];
        out.assign (length, 0.0f);

        for (std::size_t n = 0; n < length; ++n)
        {
            const auto src = n + lead;
            const auto e = src < earlyLength ? static_cast<double> (earlyPart[src]) : 0.0;
            out[n] = static_cast<float> (earlyGain * e + lateGain * lateScale * late[src]);
        }
    }

    // One gain for all four paths keeps the stereo image; each output then
    // carries about half the input energy (-3 dB) whatever the space.
    double total = 0.0;

    for (const auto& p : result.paths)
        total += energyOf (p);

    const auto gain = total > 0.0 ? static_cast<float> (std::sqrt (1.0 / total)) : 0.0f;
    const auto fade = std::min (length, static_cast<std::size_t> (endFadeSeconds * sr));

    for (auto& p : result.paths)
    {
        for (auto& v : p)
            v *= gain;

        for (std::size_t n = 0; n < fade; ++n)
            p[length - 1 - n] *= static_cast<float> (raisedCosine (static_cast<double> (n) / static_cast<double> (fade)));
    }

    return result;
}

} // namespace drenched
