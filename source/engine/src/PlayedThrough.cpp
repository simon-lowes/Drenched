#include "drenched/PlayedThrough.h"

#include "drenched/Glide.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drenched
{

namespace
{

using Recipe = PlayedThrough::Recipe;
using Shape = PlayedThrough::Shape;
using Part = PlayedThrough::Part;

constexpr float flatQ = 0.7071f;            // no bump at the edge
constexpr float steepA = 0.54f, steepB = 1.31f; // the two halves of a steep edge with no bump

constexpr Part bell (float hz, float db, float q) { return { Shape::bell, hz, db, q }; }
constexpr Part above (float hz, float db) { return { Shape::highShelf, hz, db, flatQ }; }
constexpr Part below (float hz, float db) { return { Shape::lowShelf, hz, db, flatQ }; }

/** By PlayedThrough::Thing. Small loudspeakers lose the bottom steeply below the note they
    ring at, and break up into peaks and dips above; old lines and wireless sets lose the top;
    what is in the way lets the bottom through and holds back more and more above it. */
constexpr std::array<Recipe, PlayedThrough::numThings> recipes { {
    // nothing
    {},
    // telephone: a line that carries 300 Hz to 3.4 kHz, a carbon microphone, a receiver at the ear
    { { 300.0f, steepA, steepB }, { 3400.0f, steepA, steepB },
      { bell (420.0f, -3.0f, 1.0f), bell (1100.0f, 3.0f, 1.6f), bell (1700.0f, -2.5f, 2.5f), bell (2600.0f, 6.0f, 1.3f) },
      0.9f, 0.3f, 0.35f, 0.0f, -0.5f },
    // mobile phone, on its loudspeaker
    { { 580.0f, 0.6f, 1.6f }, { 9500.0f, flatQ, 0.0f },
      { bell (880.0f, 4.0f, 2.0f), bell (1550.0f, -3.5f, 1.6f), bell (3400.0f, 6.0f, 1.6f), bell (5800.0f, -5.0f, 2.2f), bell (8000.0f, 3.0f, 3.0f) },
      0.6f, 0.0f, 0.4f, 0.0f, -0.5f },
    // intercom at a door
    { { 420.0f, steepA, steepB }, { 3800.0f, steepA, steepB },
      { bell (690.0f, 5.0f, 2.5f), bell (1250.0f, 7.0f, 3.0f), bell (2050.0f, -6.0f, 2.2f), bell (3000.0f, 5.0f, 3.0f) },
      1.1f, 0.1f, 0.35f, 0.0f, -1.5f },
    // walkie-talkie
    { { 450.0f, steepA, steepB }, { 2800.0f, steepA, steepB },
      { bell (850.0f, 4.0f, 1.6f), bell (1750.0f, 6.0f, 1.6f), bell (2500.0f, 3.0f, 3.0f) },
      2.6f, 0.0f, 0.7f, 0.0f, -6.5f },
    // pocket radio: a loudspeaker the size of a coin in a plastic case, on medium wave
    { { 330.0f, 0.6f, 1.4f }, { 4500.0f, steepA, steepB },
      { bell (520.0f, 4.0f, 1.6f), bell (1150.0f, -4.0f, 1.3f), bell (2300.0f, 5.0f, 1.6f), bell (3600.0f, 3.0f, 3.0f) },
      0.8f, 0.0f, 0.4f, 0.0f, -2.0f },
    // valve radio: a wooden cabinet that hums along
    { { 95.0f, 1.1f, 0.0f }, { 3900.0f, steepA, 1.0f },
      { bell (175.0f, 5.0f, 1.7f), bell (420.0f, -3.5f, 1.0f), bell (1300.0f, 2.0f, 1.0f), bell (2700.0f, 3.5f, 2.0f) },
      0.7f, 0.35f, 0.3f, 0.0f, -1.5f },
    // old television
    { { 170.0f, 0.6f, 1.2f }, { 7000.0f, steepA, steepB },
      { bell (270.0f, 4.0f, 1.7f), bell (620.0f, -3.0f, 1.2f), bell (1300.0f, 3.0f, 1.5f), bell (3200.0f, 4.5f, 1.6f), bell (5400.0f, -3.0f, 2.2f) },
      0.45f, 0.0f, 0.25f, 0.0f, -1.5f },
    // laptop
    { { 390.0f, 0.6f, 1.4f }, { 14000.0f, flatQ, 0.0f },
      { bell (640.0f, 4.0f, 1.7f), bell (1400.0f, -4.5f, 1.5f), bell (2800.0f, 4.5f, 1.6f), bell (5200.0f, -3.5f, 2.6f), bell (9000.0f, 4.0f, 2.0f) },
      0.3f, 0.0f, 0.25f, 0.3f, 0.0f },
    // headphones, somebody else's: what leaks out of them
    { { 1500.0f, 0.6f, 0.9f }, { 11000.0f, flatQ, 0.0f },
      { bell (3300.0f, 6.0f, 1.8f), bell (5200.0f, -4.0f, 2.2f), bell (8200.0f, 5.0f, 2.2f), below (400.0f, -8.0f) },
      0.0f, 0.0f, 0.0f, 0.25f, -1.0f },
    // answering machine: a small tape and a smaller loudspeaker
    { { 380.0f, steepA, steepB }, { 3000.0f, steepA, steepB },
      { bell (640.0f, 5.0f, 1.5f), bell (1500.0f, -2.5f, 1.2f), bell (2400.0f, 5.0f, 1.7f) },
      1.4f, 0.2f, 0.6f, 0.0f, -3.0f },
    // gramophone: a needle and a horn
    { { 250.0f, steepA, steepB }, { 3500.0f, steepA, steepB },
      { bell (380.0f, 5.0f, 3.0f), bell (610.0f, -4.0f, 2.5f), bell (950.0f, 7.0f, 3.0f), bell (1500.0f, -4.0f, 3.0f), bell (2200.0f, 6.0f, 3.5f), bell (3000.0f, -3.0f, 4.0f) },
      0.9f, 0.3f, 0.2f, 0.0f, 0.0f },
    // car radio: door loudspeakers in a tin box
    { { 85.0f, 1.2f, 0.0f }, { 9500.0f, flatQ, 0.0f },
      { bell (125.0f, 5.0f, 1.7f), bell (310.0f, -4.5f, 1.1f), bell (900.0f, -2.0f, 1.0f), bell (2500.0f, 3.5f, 1.4f), bell (4800.0f, -3.0f, 2.2f), bell (7500.0f, 3.0f, 2.2f) },
      0.3f, 0.0f, 0.2f, 0.35f, 0.0f },
    // jukebox
    { { 55.0f, 1.1f, 0.0f }, { 6500.0f, flatQ, 0.0f },
      { bell (98.0f, 7.0f, 1.4f), bell (360.0f, -4.5f, 0.9f), bell (1200.0f, 1.0f, 1.0f), bell (2600.0f, 4.5f, 1.5f), bell (4800.0f, -3.0f, 2.0f) },
      0.6f, 0.25f, 0.15f, 0.0f, -0.5f },
    // guitar amplifier: one 12-inch loudspeaker, no tweeter
    { { 80.0f, 1.0f, 0.0f }, { 4900.0f, 0.6f, 1.2f },
      { bell (115.0f, 3.0f, 1.4f), bell (420.0f, -4.5f, 0.9f), bell (1800.0f, 2.0f, 1.5f), bell (2700.0f, 6.5f, 1.6f), bell (3900.0f, 3.5f, 3.0f) },
      1.3f, 0.2f, 0.1f, 0.0f, -2.0f },
    // megaphone
    { { 500.0f, 0.6f, 1.4f }, { 4200.0f, steepA, steepB },
      { bell (760.0f, 5.0f, 3.0f), bell (1150.0f, -5.0f, 3.0f), bell (1650.0f, 6.0f, 2.5f), bell (2300.0f, -4.0f, 4.0f), bell (3000.0f, 6.0f, 3.0f) },
      3.0f, 0.15f, 0.5f, 0.0f, -4.5f },
    // station loudspeaker: a horn on a pole
    { { 350.0f, steepA, steepB }, { 5200.0f, flatQ, flatQ },
      { bell (520.0f, 4.0f, 2.0f), bell (900.0f, -3.5f, 2.0f), bell (1500.0f, 5.0f, 1.8f), bell (2700.0f, 3.0f, 3.0f), bell (3900.0f, 4.0f, 2.5f) },
      1.2f, 0.0f, 0.5f, 0.0f, -2.5f },
    // cabin loudspeaker: over the seats of a plane, a train or a bus
    { { 300.0f, steepA, steepB }, { 5600.0f, steepA, steepB },
      { bell (450.0f, 3.0f, 1.6f), bell (1000.0f, 2.0f, 1.5f), bell (1900.0f, 5.0f, 1.4f), bell (3300.0f, -4.5f, 2.5f), bell (4500.0f, 4.0f, 3.0f) },
      0.9f, 0.0f, 0.6f, 0.0f, -3.5f },
    // old cinema: level to 1.6 kHz and then steadily down, as cinemas were set from 1938 to the 1970s
    { { 48.0f, 0.6f, 0.0f }, { 3400.0f, 0.5f, 0.0f },
      { bell (450.0f, 2.0f, 1.0f), bell (1700.0f, 2.0f, 1.2f) },
      0.35f, 0.15f, 0.15f, 0.0f, 0.0f },
    // closed door
    { { 45.0f, flatQ, 0.0f }, { 14000.0f, 0.6f, 0.0f },
      { bell (120.0f, 2.0f, 1.2f), above (700.0f, -16.0f), above (3800.0f, -9.0f) },
      0.0f, 0.0f, 0.0f, 0.25f, 0.0f },
    // closed window: the glass gives way again near 3 kHz
    { { 60.0f, flatQ, 0.0f }, { 9000.0f, 0.6f, 0.0f },
      { bell (190.0f, 3.0f, 1.6f), above (650.0f, -14.0f), bell (3000.0f, 5.0f, 2.0f), above (4500.0f, -6.0f) },
      0.0f, 0.0f, 0.0f, 0.4f, -1.0f },
    // wall: the party next door
    { { 38.0f, flatQ, 0.0f }, { 230.0f, 0.62f, 0.0f },
      { bell (85.0f, 4.0f, 1.5f), above (1500.0f, -6.0f), bell (2600.0f, 4.0f, 2.0f) },
      0.0f, 0.0f, 0.0f, 0.5f, 3.0f },
    // floor above
    { { 35.0f, flatQ, 0.0f }, { 380.0f, 0.55f, 0.0f },
      { bell (75.0f, 3.0f, 1.3f), bell (210.0f, 2.5f, 1.8f), above (2500.0f, -6.0f) },
      0.0f, 0.0f, 0.0f, 0.5f, 1.0f },
    // parked car: the music inside it
    { { 32.0f, flatQ, 0.0f }, { 14000.0f, 0.6f, 0.0f },
      { bell (54.0f, 7.0f, 2.2f), bell (98.0f, 3.0f, 2.0f), bell (215.0f, 3.0f, 3.0f), above (260.0f, -20.0f), above (2800.0f, -9.0f) },
      0.0f, 0.0f, 0.0f, 0.15f, 3.0f },
    // under water
    { { 60.0f, flatQ, 0.0f }, { 520.0f, steepA, steepB },
      { bell (170.0f, 3.0f, 1.0f), bell (430.0f, 4.0f, 2.5f) },
      0.0f, 0.0f, 0.0f, 0.3f, -0.5f },
} };

// Where the edges stand with the amount at nothing: at the ends of what is heard.
constexpr double openLow = 20.0, openHigh = 22000.0;

// No less of a thing than this plays: the curve needs something to work with. At nothing the
// sound is left alone, and what little lies between is crossfaded.
constexpr float least = 0.005f;

// The follower's peaks count as at least this loud (-54 dB), so that a hiss between words
// isn't bent as hard as the words, and nothing quiet is brought up by more than 6 dB.
constexpr float quietest = 0.002f, mostUp = 2.0f;

// Where loud and quiet are brought together: the peaks of an ordinary track (-12 dB).
constexpr float evenPeak = 0.25f;

// The pole that puts back the top (see InputDrive).
constexpr double topPole = 0.7;

double areaUnderCurve (double x) noexcept
{
    const auto size = std::abs (x);
    return size + std::log1p (std::exp (-2.0 * size)) - std::numbers::ln2;
}

/** How steep the curve is where a quiet sound goes through it. */
double steepness (double grit, double lean) noexcept
{
    const auto rest = std::tanh (lean);
    return grit * (1.0 - rest * rest);
}

/** The gain that gives the sound's peaks back their height, after a curve that leaves a
    quiet sound as loud as it is: (tanh (grit x + lean) - tanh (lean)) / steepness. */
double gainAfter (double grit, double lean) noexcept
{
    return 2.0 * steepness (grit, lean) / (std::tanh (grit + lean) + std::tanh (grit - lean));
}

float perSample (double sampleRate, double seconds) noexcept
{
    return static_cast<float> (std::exp (-1.0 / (seconds * sampleRate)));
}

constexpr float across (float from, float to, float share) noexcept
{
    return from + share * (to - from);
}

} // namespace

const PlayedThrough::Recipe& PlayedThrough::recipeFor (Thing thing) noexcept
{
    const auto index = static_cast<std::size_t> (thing);
    return recipes[index < recipes.size() ? index : 0];
}

void PlayedThrough::prepare (double newSampleRate, bool isField) noexcept
{
    sampleRate = newSampleRate;
    chains[0].field = chains[1].field = isField;
    coef = glide::coefficient (sampleRate, 0.03);
    fadeLength = step * std::max<std::size_t> (1, static_cast<std::size_t> (0.04 * sampleRate) / step);
    restAfter = static_cast<std::size_t> (sampleRate);
    reset();
}

void PlayedThrough::reset() noexcept DRENCHED_NONBLOCKING
{
    chains[0].thing = chains[1].thing = Thing::nothing;
    playing = faded = at = silentFor = 0;
    fading = false;
    fresh = stepSilent = true;
}

void PlayedThrough::Chain::start (Thing newThing, float newAmount, double rate) noexcept
{
    thing = newThing;
    recipe = &recipeFor (newThing);
    sampleRate = rate;
    amount = newAmount;
    attack = perSample (rate, 0.0005);
    release = perSample (rate, 0.1);
    from = to = settingsFor (amount);

    // The edges first and second, then the parts: those of the edges' halves before the
    // curve, and all else after it.
    used = {};
    used[0] = recipe->low.hz > 0.0f;
    used[1] = recipe->high.hz > 0.0f;

    for (std::size_t p = 0; p < maxParts; ++p)
        used[2 + p] = std::abs (recipe->parts[p].db) > 0.0f;

    used[2 + maxParts] = used[0] && recipe->low.secondQ > 0.0f;
    used[3 + maxParts] = used[1] && recipe->high.secondQ > 0.0f;

    clear();
    design (0);
}

void PlayedThrough::Chain::clear() noexcept
{
    for (auto& channel : filters)
        for (auto& f : channel)
            f.reset();

    // Silence lies where the lean puts it on the curve: the first sample is no step from there.
    const auto rest = static_cast<double> (to.lean);
    bends.fill ({ 0.0, rest, areaUnderCurve (rest), 0.0 });
    level = 0.0f;
    evenFrom = evenTo = 1.0f;
}

PlayedThrough::Settings PlayedThrough::Chain::settingsFor (float a) const noexcept
{
    a = std::max (a, least);
    Settings s;
    s.grit = recipe->grit * a;
    s.lean = recipe->lean * a;
    s.even = recipe->even * a;
    s.width = across (1.0f, recipe->width, a);
    s.gain = std::pow (10.0f, recipe->gainDb * a / 20.0f);
    return s;
}

void PlayedThrough::Chain::design (std::size_t ramp) noexcept
{
    const auto a = static_cast<double> (std::max (amount, least));

    const auto set = [&] (std::size_t which, const Svf::Coefficients& c) noexcept
    {
        for (auto& channel : filters)
            channel[which].glideTo (c, ramp);
    };

    // Bumps at an edge flatten out as the edge goes.
    const auto qAt = [a] (float q) noexcept { return static_cast<double> (flatQ) + a * static_cast<double> (q - flatQ); };

    if (used[0])
    {
        const auto hz = openLow * std::pow (static_cast<double> (recipe->low.hz) / openLow, a);
        set (0, Svf::highPass (sampleRate, hz, qAt (recipe->low.q)));

        if (used[2 + maxParts])
            set (2 + maxParts, Svf::highPass (sampleRate, hz, qAt (recipe->low.secondQ)));
    }

    if (used[1])
    {
        const auto hz = openHigh * std::pow (static_cast<double> (recipe->high.hz) / openHigh, a);
        set (1, Svf::lowPass (sampleRate, hz, qAt (recipe->high.q)));

        if (used[3 + maxParts])
            set (3 + maxParts, Svf::lowPass (sampleRate, hz, qAt (recipe->high.secondQ)));
    }

    for (std::size_t p = 0; p < maxParts; ++p)
    {
        if (! used[2 + p])
            continue;

        const auto& part = recipe->parts[p];
        const auto hz = static_cast<double> (part.hz), db = a * static_cast<double> (part.db);
        set (2 + p, part.shape == Shape::bell ? Svf::peak (sampleRate, hz, db, static_cast<double> (part.q))
                    : part.shape == Shape::lowShelf ? Svf::lowShelf (sampleRate, hz, db)
                                                    : Svf::highShelf (sampleRate, hz, db));
    }
}

void PlayedThrough::Chain::move (float wanted, float coef) noexcept
{
    if (thing == Thing::nothing)
        return;

    from = to;
    evenFrom = evenTo;
    const auto next = glide::towards (amount, wanted, coef);

    if (next < amount || next > amount)
    {
        amount = next;
        to = settingsFor (amount);
        design (step);
    }

    if (to.even > 0.0f)
        evenTo = std::min (mostUp, std::pow (evenPeak / std::max (level, quietest), to.even));
}

void PlayedThrough::Chain::follow (const Buffer& x, std::size_t numChannels, std::size_t n) noexcept
{
    for (std::size_t i = 0; i < n; ++i)
    {
        auto now = 0.0f;

        for (std::size_t c = 0; c < numChannels; ++c)
            now = std::max (now, std::abs (x[c][i]));

        level = now + (now > level ? attack : release) * (level - now);
        peaks[i] = std::max (level, quietest);
    }

    if (level < 1.0e-12f)
        level = 0.0f;
}

void PlayedThrough::Chain::bend (Buffer& x, std::size_t numChannels, std::size_t start, std::size_t n) noexcept
{
    const auto moving = to.grit < from.grit || to.grit > from.grit;

    for (std::size_t c = 0; c < numChannels; ++c)
    {
        auto& side = bends[c];
        auto grit = static_cast<double> (to.grit), lean = static_cast<double> (to.lean);
        auto rest = std::tanh (lean), steep = steepness (grit, lean), gain = gainAfter (grit, lean);

        for (std::size_t i = 0; i < n; ++i)
        {
            // While the curve moves, all of it is worked out afresh for every sample, and the
            // last sample goes through it as it is now: the two are averaged, so both must
            // have come through the same one.
            if (moving)
            {
                const auto along = static_cast<float> (start + i + 1) / static_cast<float> (step);
                grit = static_cast<double> (across (from.grit, to.grit, along));
                lean = static_cast<double> (across (from.lean, to.lean, along));
                rest = std::tanh (lean);
                steep = steepness (grit, lean);
                gain = gainAfter (grit, lean);
                side.last = grit * side.sound + lean;
                side.lastArea = areaUnderCurve (side.last);
            }

            // Read at the average between this sample and the last, as InputDrive does, so
            // that overtones too high for the sample rate hardly fold back.
            const auto peak = static_cast<double> (peaks[i]);
            side.sound = static_cast<double> (x[c][i]) / peak;
            const auto next = grit * side.sound + lean;
            const auto area = areaUnderCurve (next);
            const auto apart = next - side.last;
            const auto bent = std::abs (apart) > 1.0e-3 ? (area - side.lastArea) / apart : std::tanh (0.5 * (next + side.last));
            side.last = next;
            side.lastArea = area;
            side.top = (1.0 + topPole) * peak * (bent - rest) / steep - topPole * side.top;

            // Far too quiet to hear: ends here, so that a silent room can rest.
            if (std::abs (side.top) < 1.0e-12)
                side.top = 0.0;

            x[c][i] = static_cast<float> (gain * side.top);
        }
    }
}

void PlayedThrough::Chain::bendField (Buffer& x, std::size_t numChannels, std::size_t start, std::size_t n) noexcept
{
    // One curve for all of it, worked out on the sound from all round and played as a gain:
    // bent each on its own, the channels would no longer say where a loud sound comes from.
    // The edges before and after the curve leave little that could fold back.
    for (std::size_t i = 0; i < n; ++i)
    {
        const auto along = static_cast<float> (start + i + 1) / static_cast<float> (step);
        const auto grit = static_cast<double> (across (from.grit, to.grit, along));
        const auto lean = static_cast<double> (across (from.lean, to.lean, along));
        const auto into = grit * static_cast<double> (x[0][i]) / static_cast<double> (peaks[i]);
        const auto slope = std::abs (into) > 1.0e-4 ? (std::tanh (into + lean) - std::tanh (lean)) / into : steepness (1.0, lean);
        const auto gain = static_cast<float> (slope / steepness (1.0, lean) * gainAfter (grit, lean));

        for (std::size_t c = 0; c < numChannels; ++c)
            x[c][i] *= gain;
    }
}

void PlayedThrough::Chain::run (Buffer& x, std::size_t numChannels, std::size_t start, std::size_t n) noexcept
{
    if (thing == Thing::nothing)
        return;

    const auto alongAt = [start] (std::size_t i) noexcept { return static_cast<float> (start + i + 1) / static_cast<float> (step); };

    // Two channels are one sound in front: a small loudspeaker plays the middle of it.
    if (numChannels == 2 && (from.width < 1.0f || to.width < 1.0f))
    {
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto middle = 0.5f * (x[0][i] + x[1][i]);
            const auto side = 0.5f * (x[0][i] - x[1][i]) * across (from.width, to.width, alongAt (i));
            x[0][i] = middle + side;
            x[1][i] = middle - side;
        }
    }

    const auto filter = [&] (std::size_t first, std::size_t last) noexcept
    {
        for (std::size_t c = 0; c < numChannels; ++c)
            for (auto f = first; f < last; ++f)
                if (used[f])
                    filters[c][f].process (x[c].data(), n);
    };

    filter (0, 2);

    if (recipe->grit > 0.0f)
    {
        follow (x, numChannels, n);

        if (field)
            bendField (x, numChannels, start, n);
        else
            bend (x, numChannels, start, n);
    }

    filter (2, maxFilters);

    for (std::size_t c = 0; c < numChannels; ++c)
    {
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto along = alongAt (i);
            x[c][i] *= across (from.gain, to.gain, along) * across (evenFrom, evenTo, along);
        }
    }
}

void PlayedThrough::move (Thing thing, float amount) noexcept
{
    if (fresh)
    {
        chains[playing].start (thing, amount, sampleRate);
        fading = fresh = false;
        faded = 0;
    }
    else if (! fading && chains[playing].thing != thing)
    {
        chains[1 - playing].start (thing, amount, sampleRate);
        fading = true;
        faded = 0;
    }

    chains[playing].move (amount, coef);

    if (fading)
        chains[1 - playing].move (amount, coef);
}

void PlayedThrough::process (float* const* channels, std::size_t numChannels, Thing thing, float amount,
                             std::size_t numSamples) noexcept DRENCHED_NONBLOCKING
{
    numChannels = std::min (numChannels, maxChannels);
    amount = std::isfinite (amount) ? std::clamp (amount, 0.0f, 1.0f) : 0.0f;

    // Turned all the way down there is no thing: it goes and comes back as things change, by a
    // crossfade, since filters that start on a full sound would click.
    if (static_cast<std::size_t> (thing) >= numThings || ! (amount > 0.0f))
        thing = Thing::nothing;

    for (std::size_t offset = 0; offset < numSamples;)
    {
        if (at == 0)
        {
            // With nothing in the way the sound is left exactly as it is.
            if (! fading && thing == Thing::nothing && (fresh || chains[playing].thing == Thing::nothing))
            {
                chains[playing].thing = Thing::nothing;
                fresh = false;
                return;
            }

            // A silent sound costs nothing until it is heard again, and then starts afresh.
            if (silentFor >= restAfter)
            {
                offset = soundsAgain (channels, numChannels, offset, numSamples);

                if (offset == numSamples)
                    return;

                silentFor = 0;
                fresh = true;
            }

            move (thing, amount);
        }

        const auto n = std::min (step - at, numSamples - offset);

        for (std::size_t c = 0; c < numChannels; ++c)
        {
            for (std::size_t i = 0; i < n; ++i)
            {
                // Nothing that isn't a sensible level (or a number) may stay in the filters.
                const auto x = channels[c][offset + i];
                first[c][i] = std::abs (x) < 1.0e6f ? x : 0.0f;
                stepSilent = stepSilent && ! (std::abs (first[c][i]) > 0.0f);
            }
        }

        if (fading)
            second = first;

        chains[playing].run (first, numChannels, at, n);

        if (fading)
        {
            chains[1 - playing].run (second, numChannels, at, n);

            for (std::size_t i = 0; i < n; ++i)
            {
                const auto g = static_cast<float> (faded + i + 1) / static_cast<float> (fadeLength);
                const auto share = g * g * (3.0f - 2.0f * g);

                for (std::size_t c = 0; c < numChannels; ++c)
                    first[c][i] = across (first[c][i], second[c][i], share);
            }

            faded += n;
        }

        for (std::size_t c = 0; c < numChannels; ++c)
            std::copy_n (first[c].begin(), n, channels[c] + offset);

        offset += n;
        at += n;

        if (at < step)
            continue;

        at = 0;

        if (fading && faded >= fadeLength)
        {
            playing = 1 - playing;
            fading = false;
        }

        // After a second of silence all of it has rung out.
        silentFor = stepSilent ? silentFor + step : 0;
        stepSilent = true;
    }
}

std::size_t PlayedThrough::soundsAgain (const float* const* channels, std::size_t numChannels, std::size_t from, std::size_t to) noexcept
{
    for (auto i = from; i < to; ++i)
        for (std::size_t c = 0; c < numChannels; ++c)
            if (std::abs (channels[c][i]) > 0.0f)
                return i;

    return to;
}

} // namespace drenched
