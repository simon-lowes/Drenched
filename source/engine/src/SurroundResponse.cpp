#include "drenched/SurroundResponse.h"
#include "drenched/Ambisonics.h"
#include "drenched/PartitionedConvolver.h"
#include "drenched/RecordedResponse.h"
#include "drenched/Spaces.h"

#include <pffft/pffft.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <random>
#include <stdexcept>

namespace drenched
{

namespace
{
    constexpr double decorrelatorSeconds = 0.02;
    constexpr float sideEarlyGain = 0.5f;    // -6 dB
    constexpr float heightEarlyGain = 0.35f; // -9 dB

    bool atStereoPosition (const Speaker& s, float azimuth) noexcept
    {
        return ! s.lfe && std::abs (s.azimuth - azimuth) < 0.5f && std::abs (s.elevation) < 0.5f;
    }

    /** An all-pass FIR with random phase: flat in magnitude, so it keeps the
        reverberation's colour, but uncorrelated with any other seed. */
    std::vector<float> decorrelator (double sampleRate, unsigned seed)
    {
        std::size_t n = 64;

        while (static_cast<double> (n) < decorrelatorSeconds * sampleRate)
            n *= 2;

        std::unique_ptr<PFFFT_Setup, void (*) (PFFFT_Setup*)> setup (pffft_new_setup (static_cast<int> (n), PFFFT_REAL), pffft_destroy_setup);
        std::unique_ptr<float, void (*) (void*)> spectrum (static_cast<float*> (pffft_aligned_malloc (n * sizeof (float))), pffft_aligned_free);
        std::unique_ptr<float, void (*) (void*)> work (static_cast<float*> (pffft_aligned_malloc (n * sizeof (float))), pffft_aligned_free);

        if (setup == nullptr || spectrum == nullptr || work == nullptr)
            throw std::bad_alloc();

        std::mt19937 rng (seed);
        std::uniform_real_distribution<float> phase (0.0f, 2.0f * std::numbers::pi_v<float>);
        auto* x = spectrum.get();

        x[0] = 1.0f;                                  // DC
        x[1] = (rng() & 1u) != 0 ? 1.0f : -1.0f;      // Nyquist

        for (std::size_t k = 1; k < n / 2; ++k)
        {
            const auto p = phase (rng);
            x[2 * k] = std::cos (p);
            x[2 * k + 1] = std::sin (p);
        }

        pffft_transform_ordered (setup.get(), x, x, work.get(), PFFFT_BACKWARD);

        std::vector<float> h (x, x + n);

        for (auto& v : h)
            v /= static_cast<float> (n);

        return h;
    }

    std::vector<float> convolve (const std::vector<float>& x, const std::vector<float>& h, std::size_t outLength)
    {
        // Offline there is no need for zero latency. With one, the convolver
        // leaves out the time-domain head and the small stages, which cost
        // the most per sample, and the result is read that much later.
        constexpr std::size_t latency = 2048;
        PartitionedConvolver convolver ({ std::span<const float> (h) }, latency);
        std::vector<float> in (x);
        in.resize (outLength + latency, 0.0f);
        std::vector<float> out (outLength + latency);
        float* outputs[] = { out.data() };
        convolver.process (in.data(), outputs, out.size());
        out.erase (out.begin(), out.begin() + static_cast<std::ptrdiff_t> (latency));
        return out;
    }

    double energyOf (const std::vector<float>& x) noexcept
    {
        double e = 0.0;

        for (auto v : x)
            e += static_cast<double> (v) * v;

        return e;
    }
}

//==============================================================================
SpatialResponseSet spreadResponses (const ImpulseResponseSet& stereo, const SpeakerLayout& outputs, double mixingTime)
{
    SpatialResponseSet out;
    out.sampleRate = stereo.sampleRate;

    const auto length = stereo.length();
    const auto sr = stereo.sampleRate;

    const std::array<const std::vector<float>*, 2> toLeft { &stereo.paths[ImpulseResponseSet::leftToLeft], &stereo.paths[ImpulseResponseSet::rightToLeft] };
    const std::array<const std::vector<float>*, 2> toRight { &stereo.paths[ImpulseResponseSet::leftToRight], &stereo.paths[ImpulseResponseSet::rightToRight] };

    // Early reflections end and the diffuse tail takes over across one
    // mixing time, with a raised-cosine crossfade.
    const auto tm = std::clamp (mixingTime, 0.005, 0.25) * sr;
    std::vector<float> early (length);

    for (std::size_t n = 0; n < length; ++n)
    {
        const auto t = (static_cast<double> (n) - tm) / tm;
        early[n] = static_cast<float> (t <= 0.0 ? 1.0 : t >= 1.0 ? 0.0 : 0.5 + 0.5 * std::cos (std::numbers::pi * t));
    }

    bool decorrelated = false;
    const auto padded = length + static_cast<std::size_t> (std::ceil (decorrelatorSeconds * sr * 2.0));

    for (std::size_t k = 0; k < outputs.size(); ++k)
    {
        const auto& speaker = outputs[k];

        for (std::size_t s = 0; s < 2; ++s)
        {
            if (speaker.lfe)
            {
                out.paths[s].emplace_back (length, 0.0f);
                continue;
            }

            if (atStereoPosition (speaker, -30.0f) || atStereoPosition (speaker, 30.0f))
            {
                out.paths[s].push_back (speaker.azimuth < 0.0f ? *toLeft[s] : *toRight[s]);
                continue;
            }

            // The stereo pair blended towards the speaker's direction.
            float gl, gr;

            if (speaker.isFront())
            {
                const auto p = std::clamp (speaker.azimuth / 30.0f, -1.0f, 1.0f);
                const auto angle = (p + 1.0f) * std::numbers::pi_v<float> / 4.0f;
                gl = std::cos (angle);
                gr = std::sin (angle);
            }
            else
            {
                gl = speaker.isLeft() ? 1.0f : speaker.isRight() ? 0.0f : std::numbers::sqrt2_v<float> / 2.0f;
                gr = speaker.isRight() ? 1.0f : speaker.isLeft() ? 0.0f : std::numbers::sqrt2_v<float> / 2.0f;
            }

            std::vector<float> blend (length);

            for (std::size_t n = 0; n < length; ++n)
                blend[n] = gl * (*toLeft[s])[n] + gr * (*toRight[s])[n];

            // One decorrelator per speaker, shared by both sources, so the
            // two inputs keep their relationship at every speaker.
            const auto h = decorrelator (sr, 7919u * static_cast<unsigned> (k + 1));
            std::vector<float> path;

            if (speaker.isFront())
            {
                std::vector<float> late (length);

                for (std::size_t n = 0; n < length; ++n)
                    late[n] = blend[n] * (1.0f - early[n]);

                path = convolve (late, h, padded);

                for (std::size_t n = 0; n < length; ++n)
                    path[n] += blend[n] * early[n];
            }
            else
            {
                const auto earlyGain = speaker.elevation >= 10.0f ? heightEarlyGain : sideEarlyGain;

                for (std::size_t n = 0; n < length; ++n)
                    blend[n] *= 1.0f - (1.0f - earlyGain) * early[n];

                path = convolve (blend, h, padded);
            }

            decorrelated = true;
            out.paths[s].push_back (std::move (path));
        }
    }

    const auto finalLength = decorrelated ? padded : length;
    double total = 0.0;

    for (auto& source : out.paths)
    {
        for (auto& p : source)
        {
            p.resize (finalLength, 0.0f);
            total += energyOf (p);
        }
    }

    // Same overall level as the stereo response.
    double reference = 0.0;

    for (const auto& p : stereo.paths)
        reference += energyOf (p);

    if (total > 0.0 && reference > 0.0 && std::abs (total / reference - 1.0) > 1.0e-9)
    {
        const auto g = static_cast<float> (std::sqrt (reference / total));

        for (auto& source : out.paths)
            for (auto& p : source)
                for (auto& v : p)
                    v *= g;
    }

    return out;
}

SpatialResponseSet placeSpeakerResponses (const std::vector<std::vector<float>>& channels, const SpeakerLayout& recorded,
                                          const ImpulseResponseSet& stereo, const SpeakerLayout& outputs,
                                          double mixingTime, float crossFeedPercent)
{
    constexpr double nearDegrees = 20.0;
    const auto count = std::min (channels.size(), recorded.size());

    // One source, or one on each side whose channels follow each other.
    const auto sources = count > 0 && channels.size() >= 2 * count ? std::size_t { 2 } : std::size_t { 1 };

    const auto directionOf = [] (const Speaker& s)
    {
        constexpr auto radians = std::numbers::pi / 180.0;
        const auto az = s.azimuth * radians, el = s.elevation * radians;
        return std::array<double, 3> { std::sin (az) * std::cos (el), std::cos (az) * std::cos (el), std::sin (el) };
    };

    const auto degreesBetween = [&] (const Speaker& a, const Speaker& b)
    {
        const auto u = directionOf (a), v = directionOf (b);
        const auto dot = std::clamp (u[0] * v[0] + u[1] * v[1] + u[2] * v[2], -1.0, 1.0);
        return std::acos (dot) * 180.0 / std::numbers::pi;
    };

    // Which captured channels each output speaker plays.
    std::vector<std::vector<std::size_t>> plays (outputs.size());
    std::vector<bool> used (count, false);

    for (std::size_t k = 0; k < outputs.size(); ++k)
    {
        if (outputs[k].lfe)
            continue;

        auto best = count;

        for (std::size_t c = 0; c < count; ++c)
            if (! recorded[c].lfe && degreesBetween (outputs[k], recorded[c]) <= nearDegrees
                && (best == count || degreesBetween (outputs[k], recorded[c]) < degreesBetween (outputs[k], recorded[best])))
                best = c;

        if (best < count)
        {
            plays[k].push_back (best);
            used[best] = true;
        }
    }

    for (std::size_t c = 0; c < count; ++c)
    {
        if (used[c] || recorded[c].lfe)
            continue;

        auto nearest = outputs.size();

        for (std::size_t k = 0; k < outputs.size(); ++k)
            if (! outputs[k].lfe && (nearest == outputs.size() || degreesBetween (outputs[k], recorded[c]) < degreesBetween (outputs[nearest], recorded[c])))
                nearest = k;

        if (nearest < outputs.size())
            plays[nearest].push_back (c);
    }

    bool missing = false;

    for (std::size_t k = 0; k < outputs.size(); ++k)
        missing = missing || (! outputs[k].lfe && plays[k].empty());

    SpatialResponseSet spread;

    // `stereo` can have the cross-feed in it already, which is only applied below. One
    // source's inputs add up to what it was without; a source on each side is folded down
    // again instead.
    if (missing)
        spread = spreadResponses (sources == 2 ? foldDown (channels, recorded, stereo.sampleRate) : stereo, outputs, mixingTime);

    SpatialResponseSet out;
    out.sampleRate = stereo.sampleRate;
    auto length = stereo.length();

    for (const auto& c : channels)
        length = std::max (length, c.size());

    if (missing)
        length = std::max (length, spread.length());

    for (std::size_t s = 0; s < sources; ++s)
    {
        for (std::size_t k = 0; k < outputs.size(); ++k)
        {
            std::vector<float> path (length, 0.0f);

            if (! outputs[k].lfe && plays[k].empty())
            {
                // The speaker's fill-in: one source's is the same for both inputs.
                const auto& a = spread.paths[sources == 2 ? s : 0][k];
                const auto& b = spread.paths[sources == 2 ? s : 1][k];

                for (std::size_t n = 0; n < std::min (a.size(), b.size()); ++n)
                    path[n] = std::numbers::sqrt2_v<float> / 2.0f * (a[n] + b[n]);
            }

            for (const auto c : plays[k])
                for (std::size_t n = 0; n < channels[s * count + c].size(); ++n)
                    path[n] += channels[s * count + c][n];

            out.paths[s].push_back (std::move (path));
        }
    }

    if (sources == 1)
        out.paths[1] = out.paths[0];

    // Cross-feed: each input quieter on the other side, louder on its own, so
    // its total stays the same.
    const auto feed = std::clamp (crossFeedPercent, 0.0f, 100.0f) / 100.0f;

    if (feed < 1.0f)
    {
        for (std::size_t s = 0; s < 2; ++s)
        {
            double before = 0.0, after = 0.0;

            for (std::size_t k = 0; k < outputs.size(); ++k)
            {
                const auto e = energyOf (out.paths[s][k]);
                const auto across = s == 0 ? outputs[k].isRight() : outputs[k].isLeft();
                before += e;
                after += across ? e * feed * feed : e;
            }

            const auto makeUp = after > 0.0 ? static_cast<float> (std::sqrt (before / after)) : 1.0f;

            for (std::size_t k = 0; k < outputs.size(); ++k)
            {
                const auto across = s == 0 ? outputs[k].isRight() : outputs[k].isLeft();
                const auto g = makeUp * (across ? feed : 1.0f);

                for (auto& v : out.paths[s][k])
                    v *= g;
            }
        }
    }

    // Same overall level as the stereo response.
    double total = 0.0, reference = 0.0;

    for (const auto& source : out.paths)
        for (const auto& p : source)
            total += energyOf (p);

    for (const auto& p : stereo.paths)
        reference += energyOf (p);

    if (total > 0.0 && reference > 0.0)
    {
        const auto g = static_cast<float> (std::sqrt (reference / total));

        for (auto& source : out.paths)
            for (auto& p : source)
                for (auto& v : p)
                    v *= g;
    }

    return out;
}

SpatialResponseSet encodeStereoAmbisonic (const ImpulseResponseSet& stereo, double mixingTime, int order)
{
    SpatialResponseSet out;
    out.sampleRate = stereo.sampleRate;

    const auto length = stereo.length();
    const auto sr = stereo.sampleRate;
    const auto padded = length + static_cast<std::size_t> (std::ceil (decorrelatorSeconds * sr * 2.0));
    const auto third = 1.0f / std::sqrt (3.0f);
    const auto front = std::cos (std::numbers::pi_v<float> / 6.0f);

    const std::array<const std::vector<float>*, 2> toLeft { &stereo.paths[ImpulseResponseSet::leftToLeft], &stereo.paths[ImpulseResponseSet::rightToLeft] };
    const std::array<const std::vector<float>*, 2> toRight { &stereo.paths[ImpulseResponseSet::leftToRight], &stereo.paths[ImpulseResponseSet::rightToRight] };

    // The same raised-cosine handover from early to late as spreadResponses().
    const auto tm = std::clamp (mixingTime, 0.005, 0.25) * sr;

    // One decorrelator for X and one for Z, shared by both sources so the two
    // inputs keep their relationship.
    const auto forX = decorrelator (sr, 104729u), forZ = decorrelator (sr, 130363u);

    for (std::size_t s = 0; s < 2; ++s)
    {
        const auto& l = *toLeft[s];
        const auto& r = *toRight[s];
        std::vector<float> w (padded, 0.0f), y (padded, 0.0f), z, x (padded, 0.0f), lateSum (length);

        for (std::size_t n = 0; n < length; ++n)
        {
            const auto t = (static_cast<double> (n) - tm) / tm;
            const auto early = static_cast<float> (t <= 0.0 ? 1.0 : t >= 1.0 ? 0.0 : 0.5 + 0.5 * std::cos (std::numbers::pi * t));
            const auto sum = l[n] + r[n], difference = l[n] - r[n];

            w[n] = sum;
            y[n] = early * 0.5f * difference + (1.0f - early) * third * difference;
            x[n] = early * front * sum;
            lateSum[n] = (1.0f - early) * third * sum;
        }

        const auto lateX = convolve (lateSum, forX, padded);
        z = convolve (lateSum, forZ, padded);

        for (std::size_t n = 0; n < padded; ++n)
            x[n] += lateX[n];

        out.paths[s] = { std::move (w), std::move (y), std::move (z), std::move (x) };
    }

    // Higher orders: the pair from where its speakers stand, then a diffuse field.
    const auto channels = layouts::ambisonic (order).size();

    if (channels > 4)
    {
        const auto atLeft = sphericalHarmonics ({ -30.0f, 0.0f }), atRight = sphericalHarmonics ({ 30.0f, 0.0f });

        for (std::size_t c = 4; c < channels; ++c)
        {
            const auto n = layouts::ambisonicOrderOf (static_cast<int> (c));
            const auto diffuse = 1.0f / std::sqrt (static_cast<float> (2 * n + 1));
            const auto sides = static_cast<int> (c) < n * n + n; // m < 0: changes sign between left and right
            const auto spread = decorrelator (sr, 104729u + 7919u * static_cast<unsigned> (c));

            for (std::size_t s = 0; s < 2; ++s)
            {
                const auto& l = *toLeft[s];
                const auto& r = *toRight[s];
                std::vector<float> early (padded, 0.0f), late (length);

                for (std::size_t n2 = 0; n2 < length; ++n2)
                {
                    const auto t = (static_cast<double> (n2) - tm) / tm;
                    const auto e = static_cast<float> (t <= 0.0 ? 1.0 : t >= 1.0 ? 0.0 : 0.5 + 0.5 * std::cos (std::numbers::pi * t));
                    early[n2] = e * (atLeft[c] * l[n2] + atRight[c] * r[n2]);
                    late[n2] = (1.0f - e) * diffuse * (sides ? l[n2] - r[n2] : l[n2] + r[n2]);
                }

                auto path = convolve (late, spread, padded);

                for (std::size_t n2 = 0; n2 < padded; ++n2)
                    path[n2] += early[n2];

                out.paths[s].push_back (std::move (path));
            }
        }
    }

    return out;
}

SpatialResponseSet placeAmbisonicResponses (const std::vector<std::vector<float>>& ambiX, const ImpulseResponseSet& stereo, int order,
                                            std::size_t perSource)
{
    SpatialResponseSet out;
    out.sampleRate = stereo.sampleRate;
    perSource = std::max<std::size_t> (perSource, 4);

    if (ambiX.size() < perSource)
        throw std::invalid_argument ("An Ambisonic response needs four channels: W, Y, Z and X.");

    std::size_t length = 0;

    for (const auto& c : ambiX)
        length = std::max (length, c.size());

    // The left source's capture, then the right's (the same capture when there is one).
    const auto second = ambiX.size() >= 2 * perSource ? perSource : std::size_t { 0 };
    const auto channels = layouts::ambisonic (order).size();

    for (std::size_t s = 0; s < 2; ++s)
    {
        for (std::size_t c = 0; c < std::min (perSource, channels); ++c)
        {
            auto path = ambiX[(s == 0 ? 0 : second) + c];
            path.resize (length, 0.0f);
            out.paths[s].push_back (std::move (path));
        }

        // A lower-order capture says nothing of the higher orders.
        out.paths[s].resize (channels, std::vector<float> (length, 0.0f));
    }

    double w = 0.0, reference = 0.0;

    for (const auto& source : out.paths)
        w += energyOf (source[0]);

    for (const auto& p : stereo.paths)
        reference += energyOf (p);

    if (w > 0.0 && reference > 0.0)
    {
        const auto g = static_cast<float> (std::sqrt (reference / w));

        for (auto& source : out.paths)
            for (auto& p : source)
                for (auto& v : p)
                    v *= g;
    }

    return out;
}

double mixingTimeSeconds (const ImpulseResponseRequest& request) noexcept
{
    if (request.recorded != nullptr)
        return request.recorded->room.mixingTimeSeconds * sizeScale (request);

    const auto room = roomMetresOf (request);
    const auto volume = room.width * room.depth * room.height;

    // About the square root of the volume in milliseconds (Polack).
    return std::clamp (std::sqrt (volume) / 1000.0, 0.01, 0.2);
}

} // namespace drenched
