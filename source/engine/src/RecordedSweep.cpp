#include "drenched/RecordedSweep.h"
#include "drenched/Biquad.h"
#include "drenched/SweepCapture.h"
#include "Bands.h"
#include "Denormals.h"
#include "Fft.h"

#include <CDSPResampler.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <span>
#include <tuple>
#include <utility>

namespace drenched
{

namespace
{

constexpr double fileRate = SweepFile::sampleRate;
constexpr float levelDb = -6.0f;

// What is played for one speaker, in seconds from the start of its first chirp.
constexpr double chirpSeconds = 0.2, chirpFadeSeconds = 0.03, chirpFromHz = 6000.0, chirpToHz = 600.0;
constexpr double sweepAt = 0.5;
constexpr double guardSeconds = 0.1;  // from the end of the ring-out to the last chirp
constexpr double rightSeconds = 0.25; // the right speaker's last chirp comes this much later, which tells the two apart

// And in the file around them.
constexpr double silenceBefore = 1.0; // the first chirp
constexpr double silenceAfter = 1.5;  // the last one's start: long enough to hear it die away
constexpr double speakersApart = 1.5; // from the left speaker's last chirp to the right's first

constexpr std::array sweepLengths { 5.0, 10.0, 20.0 }, tailLengths { 3.0, 6.0, 12.0 };

constexpr double lowestRate = 16000.0;    // that holds the chirp
constexpr double highestRate = 768000.0;
constexpr double fullRate = 40000.0;      // that holds all anyone hears
constexpr double furthestClock = 1.0e-3;  // how much faster or slower a recorder may run: ten times what one should
constexpr double slackSeconds = 0.005;    // between two chirps' echoes, when a different one was the loudest
constexpr double leastAlike = 0.12;       // what sounds like a chirp: noise does by chance once an hour
constexpr double surelyAlike = 0.25;      // and what noise never does
constexpr double leastRepeated = 0.05;    // how alike the two chirps must be recorded
constexpr double leastCertain = 0.3;      // how like the recorded chirps the response must make them
constexpr double earlySeconds = 0.1;      // kept before the moment a chirp was heard at, which may be an echo's
constexpr double echoSeconds = 0.3;       // within which a chirp heard again is the room's doing
constexpr double listenSeconds = 0.4;     // how much of the room's answer to a chirp is compared
constexpr std::size_t mostChirps = 400, mostPlayings = 24; // looked at closely, the likeliest first

constexpr double windowSeconds = 0.01;    // to see a response fade by
constexpr double leastRangeDb = 26.0;     // under this prepareRecordedResponse() may turn it down
constexpr double goodRangeDb = 35.0;      // over noise
constexpr double wholeRangeDb = 45.0;     // over a room cut short
constexpr double fallingDb = 3.0;         // over a fifth of the ring-out: the room, not the noise under it
constexpr double leastHeardDb = 15.0;     // a microphone that heard the sweep at all has this much range
constexpr double faintest = 1.0e-4;       // and this much of the loudest one's power
constexpr double unevenDb = 1.5;          // a level that changed this much was changed by something
constexpr float fullScale = 0.9999f;
constexpr std::size_t clippedSamples = 20;

constexpr double lastChirpAt (double sweepSeconds, double tailSeconds, int speaker) noexcept
{
    return sweepAt + sweepSeconds + tailSeconds + guardSeconds + (speaker == 1 ? rightSeconds : 0.0);
}

std::size_t samplesOf (double seconds, double sampleRate) noexcept
{
    return static_cast<std::size_t> (std::llround (seconds * sampleRate));
}

SweepSettings settingsFor (double sweepSeconds, double tailSeconds)
{
    SweepSettings settings;
    settings.sampleRate = fileRate;
    settings.sweepSeconds = sweepSeconds;
    settings.tailSeconds = tailSeconds;
    settings.levelDb = levelDb;
    return settings;
}

/** The chirp as it sounds at this sample rate. It falls, which nothing in a rising sweep does,
    nor in what a speaker's distortion adds to one. */
std::vector<float> chirpAt (double sampleRate)
{
    std::vector<float> chirp (samplesOf (chirpSeconds, sampleRate));
    const auto level = std::pow (10.0, levelDb / 20.0);

    for (std::size_t n = 0; n < chirp.size(); ++n)
    {
        const auto t = static_cast<double> (n) / sampleRate;
        const auto turns = chirpFromHz * t + 0.5 * (chirpToHz - chirpFromHz) * t * t / chirpSeconds;
        const auto fade = bands::raisedCosine (t / chirpFadeSeconds) * bands::raisedCosine ((chirpSeconds - t) / chirpFadeSeconds);
        chirp[n] = static_cast<float> (level * fade * std::sin (2.0 * std::numbers::pi * turns));
    }

    return chirp;
}

/** Keeps the chirp's band, so that rumble, wind, hum and hiss stay out of what is compared. */
class ChirpBand
{
public:
    explicit ChirpBand (double sampleRate)
    {
        highPass.setCoefficients (Biquad::highPass (sampleRate, 500.0));
        lowPass.setCoefficients (Biquad::lowPass (sampleRate, 7000.0));
    }

    void process (float* data, std::size_t count)
    {
        highPass.process (data, count);
        lowPass.process (data, count);
    }

private:
    Biquad highPass, lowPass;
};

/** Thrown to give up when asked to. */
struct Stopped {};

/** The recording, and whoever waits for it. */
class Source
{
public:
    Source (const SweepRecording& r, const std::function<bool (double)>& g) : recording (r), goOn (g) {}

    double rate() const noexcept { return recording.sampleRate; }
    std::size_t channels() const noexcept { return recording.channels; }
    std::size_t length() const noexcept { return recording.length; }
    bool together() const noexcept { return recording.together; }

    void reached (double progress) const
    {
        if (goOn != nullptr && ! goOn (progress))
            throw Stopped();
    }

    /** Fills the vectors that aren't empty, which are all as long, from `start` on: with
        silence before the recording begins and after it ends. */
    void read (std::ptrdiff_t start, std::vector<std::vector<float>>& into) const
    {
        std::size_t wanted = 0;

        for (const auto& channel : into)
            wanted = std::max (wanted, channel.size());

        const auto before = std::min (wanted, static_cast<std::size_t> (std::max<std::ptrdiff_t> (0, -start)));
        const auto from = static_cast<std::size_t> (std::max<std::ptrdiff_t> (0, start));
        const auto count = from < length() ? std::min (wanted - before, length() - from) : 0;
        auto part = into;

        for (auto& channel : part)
            channel.resize (channel.empty() ? 0 : count);

        if (count > 0 && ! recording.read (from, part))
            throw SweepProblem ("This recording can't be read to its end. Copy it from the recorder again.");

        for (std::size_t c = 0; c < into.size(); ++c)
        {
            std::fill (into[c].begin(), into[c].end(), 0.0f);

            // A damaged sample would stay in every filter after it.
            for (std::size_t n = 0; n < part[c].size(); ++n)
                into[c][before + n] = std::isfinite (part[c][n]) ? part[c][n] : 0.0f;
        }
    }

    std::vector<float> read (std::size_t channel, std::ptrdiff_t start, std::size_t count) const
    {
        std::vector<std::vector<float>> all (channels());
        all[channel].resize (count);
        read (start, all);
        return std::move (all[channel]);
    }

private:
    const SweepRecording& recording;
    const std::function<bool (double)>& goOn;
};

//==============================================================================
/** A place in the recording that sounds like a chirp. */
struct Sighting
{
    std::size_t at = 0;
    double alike = 0.0; // 1 where there is nothing but the chirp
};

/** Looks for chirps all through one channel. */
std::vector<Sighting> findChirps (const Source& source, std::size_t channel, double progressFrom, double progressTo)
{
    const auto rate = source.rate();
    auto chirp = chirpAt (rate);
    chirp.resize (chirp.size() + samplesOf (0.01, rate), 0.0f); // for the filters to settle
    ChirpBand (rate).process (chirp.data(), chirp.size());

    const auto span = chirp.size();
    const auto chirpEnergy = bands::energyOf (chirp);
    const auto apart = samplesOf (earlySeconds, rate);

    Fft fft (fftSizeFor (8 * span));
    const auto step = fft.size - span;

    auto pattern = fft.buffer(), heard = fft.buffer(), found = fft.buffer();
    std::copy (chirp.begin(), chirp.end(), pattern.get());
    fft.forward (pattern.get());

    ChirpBand band (rate);
    std::vector<double> energy (fft.size + 1, 0.0); // before each sample
    std::vector<Sighting> chirps;
    std::size_t kept = 0;                           // of the stretch before, at the start of this one

    for (std::size_t start = 0; start < source.length(); start += step)
    {
        source.reached (progressFrom + (progressTo - progressFrom) * static_cast<double> (start) / static_cast<double> (source.length()));

        auto fresh = source.read (channel, static_cast<std::ptrdiff_t> (start + kept), fft.size - kept);
        band.process (fresh.data(), fresh.size());
        std::copy (fresh.begin(), fresh.end(), heard.get() + kept);

        for (std::size_t n = 0; n < fft.size; ++n)
            energy[n + 1] = energy[n] + static_cast<double> (heard.get()[n]) * heard.get()[n];

        std::copy_n (heard.get(), fft.size, found.get());
        fft.forward (found.get());
        fft.multiply (found.get(), pattern.get(), true);
        fft.backward (found.get());

        // Too quiet beside the rest of the stretch to be told from the transform's rounding.
        const auto quietest = std::max (1.0e-12, 1.0e-9 * energy.back());

        for (std::size_t n = 0; n < step; ++n)
        {
            const auto window = energy[n + span] - energy[n];
            const auto match = static_cast<double> (found.get()[n]) / static_cast<double> (fft.size);

            if (window < quietest || match * match < leastAlike * leastAlike * window * chirpEnergy)
                continue;

            const Sighting here { start + n, std::abs (match) / std::sqrt (window * chirpEnergy) };

            if (chirps.empty() || here.at - chirps.back().at > apart)
                chirps.push_back (here);
            else if (here.alike > chirps.back().alike)
                chirps.back() = here;
        }

        std::copy (heard.get() + step, heard.get() + fft.size, heard.get());
        kept = span;
    }

    if (chirps.size() > mostChirps)
    {
        std::nth_element (chirps.begin(), chirps.begin() + mostChirps, chirps.end(), [] (auto& a, auto& b) { return a.alike > b.alike; });
        chirps.resize (mostChirps);
        std::sort (chirps.begin(), chirps.end(), [] (auto& a, auto& b) { return a.at < b.at; });
    }

    return chirps;
}

//==============================================================================
/** What one speaker played, somewhere in the recording. */
struct Playing
{
    double sweepSeconds = 0.0, tailSeconds = 0.0;
    int speaker = 0;

    std::ptrdiff_t at = 0;    // where its first chirp was heard
    std::ptrdiff_t apart = 0; // how much later the last one was
    double alike = 0.0;       // the less certain of the two

    double clock = 1.0;       // the recorder's, over the player's
    double levelChangeDb = 0.0, rangeDb = 0.0;

    double lastChirp() const noexcept { return lastChirpAt (sweepSeconds, tailSeconds, speaker); }

    /** From earlySeconds before the first chirp is heard until the last has died away. */
    double length() const noexcept { return earlySeconds + lastChirp() + chirpSeconds + listenSeconds; }

    /** When the right speaker's first chirp comes after the left's, which this is. */
    double toRight() const noexcept { return lastChirp() + speakersApart; }

    bool sameKind (const Playing& other) const noexcept
    {
        return sweepSeconds == other.sweepSeconds && tailSeconds == other.tailSeconds && speaker == other.speaker;
    }
};

/** Every two chirps as far apart as a sweep's are, the likeliest first. */
std::vector<Playing> pairUp (const std::vector<Sighting>& chirps, double rate)
{
    std::vector<Playing> pairs;

    for (auto first = chirps.begin(); first != chirps.end(); ++first)
        for (auto last = first + 1; last < chirps.end(); ++last)
            for (const auto sweepSeconds : sweepLengths)
                for (const auto tailSeconds : tailLengths)
                    for (const auto speaker : { 0, 1 })
                    {
                        const auto apart = static_cast<double> (last->at - first->at) / rate;
                        const auto played = lastChirpAt (sweepSeconds, tailSeconds, speaker);

                        if (std::abs (apart - played) <= played * furthestClock + slackSeconds)
                        {
                            Playing p;
                            p.sweepSeconds = sweepSeconds;
                            p.tailSeconds = tailSeconds;
                            p.speaker = speaker;
                            p.at = static_cast<std::ptrdiff_t> (first->at);
                            p.apart = static_cast<std::ptrdiff_t> (last->at - first->at);
                            p.alike = std::min (first->alike, last->alike);
                            pairs.push_back (p);
                        }
                    }

    std::stable_sort (pairs.begin(), pairs.end(), [] (const auto& a, const auto& b) { return a.alike > b.alike; });
    return pairs;
}

/** Works out the recorder's clock from how far apart it recorded the two chirps. The room
    answers both alike, so all that was recorded of one is laid over the other. False if they
    don't fit, or the clock can't be a recorder's. */
bool timeClock (const Source& source, std::size_t channel, Playing& p)
{
    const auto rate = source.rate();
    const auto before = static_cast<std::ptrdiff_t> (samplesOf (earlySeconds, rate));
    const auto span = samplesOf (earlySeconds + chirpSeconds + listenSeconds, rate);
    const auto furthest = static_cast<std::ptrdiff_t> (samplesOf (p.lastChirp() * furthestClock + slackSeconds, rate));

    Fft fft (fftSizeFor (2 * span));
    auto first = fft.buffer(), last = fft.buffer();
    auto energy = 1.0;

    for (auto [buffer, at] : { std::pair (first.get(), p.at), std::pair (last.get(), p.at + p.apart) })
    {
        auto heard = source.read (channel, at - before, span);
        ChirpBand (rate).process (heard.data(), heard.size());
        energy *= bands::energyOf (heard);
        std::copy (heard.begin(), heard.end(), buffer);
        fft.forward (buffer);
    }

    fft.multiply (last.get(), first.get(), true);
    fft.backward (last.get());

    const auto match = [&] (std::ptrdiff_t lag)
    {
        const auto size = static_cast<std::ptrdiff_t> (fft.size);
        return static_cast<double> (last.get()[(lag + size) % size]) / static_cast<double> (size);
    };

    auto best = -furthest;

    for (auto lag = -furthest; lag <= furthest; ++lag)
        if (match (lag) > match (best))
            best = lag;

    // Between the samples, by a parabola through the three around the top.
    const auto top = match (best), left = match (best - 1), right = match (best + 1);
    const auto curve = left - 2.0 * top + right;
    const auto between = curve < 0.0 ? std::clamp (0.5 * (left - right) / curve, -0.5, 0.5) : 0.0;

    p.clock = (static_cast<double> (p.apart + best) + between) / (p.lastChirp() * rate);
    return top > leastRepeated * std::sqrt (energy) && std::abs (p.clock - 1.0) <= furthestClock;
}

/** What one microphone recorded from earlySeconds before a playing's first chirp was heard,
    by the player's clock and at the file's rate: so that everything is as far in as it is in
    the file, to the sample. */
std::vector<float> stretchFrom (const Source& source, std::size_t channel, const Playing& p, double seconds)
{
    constexpr int block = 8192;
    const auto rate = source.rate() * p.clock;
    const auto start = p.at - static_cast<std::ptrdiff_t> (samplesOf (earlySeconds, rate));
    const auto recorded = source.read (channel, start, samplesOf (seconds, rate) + 1024);

    std::vector<float> out (samplesOf (seconds, fileRate));
    r8b::CDSPResampler24 resampler (rate, fileRate, block);
    resampler.oneshot (recorded.data(), static_cast<int> (recorded.size()), out.data(), static_cast<int> (out.size()));
    return out;
}

/** The room's response to the sweep whose first chirp is this far into such a stretch, and
    earlySeconds more. The direct sound is earlySeconds after the sweep's leadLength(), or a
    little before if it was an echo that was heard. */
std::vector<float> responseIn (const std::vector<float>& stretch, double seconds, const SineSweep& sweep)
{
    return sweep.deconvolve (std::span (stretch).subspan (samplesOf (seconds + sweepAt, fileRate), sweep.segmentLength()));
}

/** The sweep a playing holds, and time to listen for the room's response from
    earlySeconds before it should come. */
SineSweep sweepOf (const Playing& p)
{
    return SineSweep (settingsFor (p.sweepSeconds, p.tailSeconds + earlySeconds));
}

/** Whether a response makes of the chirps what was recorded of them. If not, something is
    missing between them, or they weren't a sweep's. Also how much their level differs from
    the sweep's, which it wouldn't in a recorder that left its level alone. */
bool explainsChirps (const std::vector<float>& stretch, const std::vector<float>& response, std::size_t lead, Playing& p)
{
    const auto span = samplesOf (earlySeconds + chirpSeconds + listenSeconds, fileRate);
    const auto chirp = chirpAt (fileRate);

    Fft fft (fftSizeFor (2 * span));
    auto expected = fft.buffer(), played = fft.buffer();
    std::copy_n (response.begin() + static_cast<std::ptrdiff_t> (lead), span, expected.get());
    std::copy (chirp.begin(), chirp.end(), played.get());
    fft.forward (expected.get());
    fft.forward (played.get());
    fft.multiply (expected.get(), played.get());
    fft.backward (expected.get());
    ChirpBand (fileRate).process (expected.get(), span);

    p.levelChangeDb = 0.0;

    for (const auto at : { 0.0, p.lastChirp() })
    {
        const auto start = stretch.begin() + static_cast<std::ptrdiff_t> (samplesOf (at, fileRate));
        std::vector<float> heard (start, start + static_cast<std::ptrdiff_t> (span));
        ChirpBand (fileRate).process (heard.data(), heard.size());

        double both = 0.0, own = 0.0;

        for (std::size_t n = 0; n < span; ++n)
        {
            const auto e = static_cast<double> (expected.get()[n]) / static_cast<double> (fft.size);
            both += e * heard[n];
            own += e * e;
        }

        if (! (both > leastCertain * std::sqrt (own * bands::energyOf (heard))))
            return false;

        const auto changeDb = 20.0 * std::log10 (both / own);

        if (std::abs (changeDb) > std::abs (p.levelChangeDb))
            p.levelChangeDb = changeDb;
    }

    return true;
}

//==============================================================================
/** How responses fade, all together: their energy a hundredth of a second at a time. */
class Fading
{
public:
    void add (const std::vector<float>& response)
    {
        const auto window = samplesOf (windowSeconds, fileRate);
        energy.resize (response.size() / window, 0.0);

        for (std::size_t w = 0; w < energy.size(); ++w)
            for (auto n = w * window; n < (w + 1) * window; ++n)
                energy[w] += static_cast<double> (response[n]) * response[n];
    }

    double loudest() const { return energy.empty() ? 0.0 : *std::max_element (energy.begin(), energy.end()); }

    /** How far they stand over what they end in. */
    double rangeDb() const { return inDb (loudest(), tenth (9)); }

    /** Whether they were still fading there, not yet sunk in noise. */
    bool stillFalling() const { return inDb (tenth (7), tenth (9)) >= fallingDb; }

private:
    double tenth (std::size_t which) const
    {
        const auto size = energy.size() / 10;
        const auto from = energy.end() - static_cast<std::ptrdiff_t> ((10 - which) * size);
        return size == 0 ? 0.0 : std::accumulate (from, from + static_cast<std::ptrdiff_t> (size), 0.0) / static_cast<double> (size);
    }

    static double inDb (double power, double over) { return 10.0 * std::log10 (std::max (power, 1.0e-30) / std::max (over, 1.0e-30)); }

    std::vector<double> energy;
};

//==============================================================================
/** How near a recording came to giving a response. */
enum class Reached { nothing, oneChirp, bothChirps, tooFaint, tooShort };

const char* wordsFor (Reached reached)
{
    switch (reached)
    {
        case Reached::nothing:
            break;

        case Reached::oneChirp:
            return "Only the start or the end of the sweep is in this recording. Record from before the sweep starts until it "
                   "has ended.";

        case Reached::bothChirps:
            return "The sweep is in this recording, but part of it is missing or drowned out. Record it again.";

        case Reached::tooFaint:
            return "The sweep is in this recording, but the room is lost in the noise. Record it again with the sweep louder.";

        case Reached::tooShort:
            return "The room was still ringing when the next sound came. Save a sweep with a longer ring-out and record that.";
    }

    return "There is no Drenched sweep in this recording. It has to be the file that Drenched saves, played aloud in the "
           "room and recorded there.";
}

/** The file played once: by its one speaker, or by the left and then the right. */
struct Take
{
    std::vector<Playing> playings;
    bool lostSpeaker = false; // the other one played too, but gave no response
    bool clipped = false;

    double rangeDb() const
    {
        return std::min_element (playings.begin(), playings.end(), [] (auto& a, auto& b) { return a.rangeDb < b.rangeDb; })->rangeDb;
    }

    bool betterThan (const Take& other) const
    {
        return std::tuple (! clipped, playings.size(), rangeDb()) > std::tuple (! other.clipped, other.playings.size(), other.rangeDb());
    }
};

/** Which channels clipped between a playing's chirps. */
std::vector<bool> clippedIn (const Source& source, const Playing& p)
{
    constexpr std::ptrdiff_t block = 65536;
    std::vector<std::size_t> full (source.channels());
    std::vector<float> peak (source.channels());

    for (std::ptrdiff_t at = 0; at < p.apart; at += block)
    {
        std::vector<std::vector<float>> heard (source.channels(), std::vector<float> (static_cast<std::size_t> (std::min (block, p.apart - at))));
        source.read (p.at + at, heard);

        for (std::size_t c = 0; c < heard.size(); ++c)
            for (const auto v : heard[c])
            {
                full[c] += std::abs (v) >= fullScale ? 1 : 0;
                peak[c] = std::max (peak[c], std::abs (v));
            }
    }

    std::vector<bool> clipped;

    // Past full scale nothing was cut off: the file holds floating-point numbers.
    for (std::size_t c = 0; c < full.size(); ++c)
        clipped.push_back (full[c] >= clippedSamples && peak[c] <= 2.0f - fullScale);

    return clipped;
}

/** Every time the file was played and this channel recorded the room's response to it. */
std::vector<Take> takesIn (const Source& source, std::size_t channel, double progressFrom, double progressTo, Reached& reached)
{
    const auto rate = source.rate();
    const auto searched = progressFrom + 0.8 * (progressTo - progressFrom);
    const auto chirps = findChirps (source, channel, progressFrom, searched);
    const auto pairs = pairUp (chirps, rate);
    const auto within = [&] (std::ptrdiff_t a, std::ptrdiff_t b, double seconds) { return std::abs (a - b) <= static_cast<std::ptrdiff_t> (samplesOf (seconds, rate)); };

    std::ptrdiff_t sure = -1;

    for (const auto& chirp : chirps)
        if (chirp.alike >= surelyAlike)
        {
            const auto at = static_cast<std::ptrdiff_t> (chirp.at);
            reached = std::max (reached, sure < 0 || within (at, sure, echoSeconds) ? Reached::oneChirp : Reached::bothChirps);
            sure = sure < 0 ? at : sure;
        }

    std::vector<Playing> looked, playings;

    for (const auto& pair : pairs)
    {
        if (looked.size() == mostPlayings)
            break;

        if (std::any_of (looked.begin(), looked.end(), [&] (auto& other) { return other.sameKind (pair) && within (other.at, pair.at, echoSeconds); }))
            continue;

        source.reached (searched + (progressTo - searched) * static_cast<double> (looked.size()) / static_cast<double> (std::min (mostPlayings, pairs.size())));
        looked.push_back (pair);

        // An echo can be louder than the direct sound it follows.
        auto p = pair;

        for (const auto& other : pairs)
            if (other.sameKind (p) && other.at < p.at && within (other.at, pair.at, echoSeconds) && within (other.apart, pair.apart, 0.001))
                p = other;

        if (! timeClock (source, channel, p))
            continue;

        const auto sweep = sweepOf (p);
        const auto stretch = stretchFrom (source, channel, p, p.length());
        const auto response = responseIn (stretch, 0.0, sweep);
        reached = std::max (reached, Reached::bothChirps);

        if (! explainsChirps (stretch, response, sweep.leadLength(), p))
            continue;

        Fading fading;
        fading.add (response);
        p.rangeDb = fading.rangeDb();

        if (p.rangeDb >= leastRangeDb)
            playings.push_back (p);
        else
            reached = std::max (reached, fading.stillFalling() ? Reached::tooShort : Reached::tooFaint);
    }

    std::vector<Take> takes;

    for (const auto& p : playings)
        if (p.speaker == 0)
            takes.push_back ({ { p }, false, false });

    // The right speaker's part of the file belongs with the left's that came just before it.
    const auto follows = [&] (std::ptrdiff_t at, const Take& take)
    {
        const auto& left = take.playings.front();
        return left.speaker == 0 && within (at, left.at + std::llround (left.toRight() * rate * left.clock), earlySeconds / 2.0);
    };

    for (const auto& p : playings)
        if (p.speaker == 1)
        {
            const auto take = std::find_if (takes.begin(), takes.end(), [&] (auto& t) { return follows (p.at, t); });

            if (take == takes.end())
                takes.push_back ({ { p }, true, false });
            else
                take->playings.push_back (p);
        }

    for (auto& take : takes)
        if (take.playings.size() == 1 && std::any_of (chirps.begin(), chirps.end(), [&] (auto& c) { return follows (static_cast<std::ptrdiff_t> (c.at), take); }))
            take.lostSpeaker = true;

    return takes;
}

/** Every microphone's response to a take. */
SweepResponse responsesTo (const Source& source, const Take& take, double progressFrom)
{
    struct Microphone
    {
        std::size_t channel = 0;
        std::vector<std::vector<float>> responses; // to each speaker
        Fading fading;
    };

    const auto& first = take.playings.front();
    const auto sweep = sweepOf (first);
    const auto toLast = take.playings.size() > 1 ? first.toRight() : 0.0;
    std::vector<Microphone> microphones;
    double loudest = 0.0;

    for (std::size_t c = 0; c < source.channels(); ++c)
    {
        source.reached (progressFrom + (1.0 - progressFrom) * static_cast<double> (c) / static_cast<double> (source.channels()));

        // How much nearer one speaker is than the other stays in the responses, as the
        // right one's part is found from the left's, not from where it was heard.
        Microphone m;
        m.channel = c;
        const auto stretch = stretchFrom (source, c, first, toLast + take.playings.back().length());

        for (std::size_t s = 0; s < take.playings.size(); ++s)
        {
            m.responses.push_back (responseIn (stretch, s == 0 ? 0.0 : toLast, sweep));
            m.fading.add (m.responses.back());
        }

        loudest = std::max (loudest, m.fading.loudest());
        microphones.push_back (std::move (m));
    }

    if (! source.together())
        std::erase_if (microphones, [&] (auto& m) { return m.fading.rangeDb() < leastHeardDb || m.fading.loudest() < faintest * loudest; });

    // Which leaves the one that the take was found with, at least.
    SweepResponse result;
    result.speakers = static_cast<int> (take.playings.size());
    Fading fading;

    for (std::size_t s = 0; s < take.playings.size(); ++s)
        for (auto& m : microphones)
        {
            fading.add (m.responses[s]);
            result.channels.push_back (std::move (m.responses[s]));
        }

    std::string leftOut;
    std::size_t numLeftOut = 0;

    for (std::size_t c = 0; c < source.channels(); ++c)
        if (std::any_of (microphones.begin(), microphones.end(), [&] (auto& m) { return m.channel == c; }))
            result.microphones.push_back (c);
        else
            leftOut += (numLeftOut++ == 0 ? "" : ", ") + std::to_string (c + 1);

    result.rangeDb = fading.rangeDb();

    if (result.rangeDb < leastRangeDb)
        throw SweepProblem (wordsFor (fading.stillFalling() ? Reached::tooShort : Reached::tooFaint));

    for (const auto& p : take.playings)
        if (std::abs (p.levelChangeDb) > std::abs (result.levelChangeDb))
            result.levelChangeDb = p.levelChangeDb;

    result.clockPartsPerMillion = (first.clock - 1.0) * 1.0e6;

    // Cut to just before the first sound at any microphone, and brought to full level, all
    // alike: how far apart they are and how much louder one is belongs to the space.
    std::vector<float> peaks;

    for (const auto& channel : result.channels)
        peaks.push_back (std::accumulate (channel.begin(), channel.end(), 0.0f, [] (float loudestYet, float v) { return std::max (loudestYet, std::abs (v)); }));

    const auto peak = *std::max_element (peaks.begin(), peaks.end());
    auto start = result.channels.front().size();

    for (std::size_t c = 0; c < peaks.size(); ++c)
    {
        // One microphone's channels hear it at the same moment, if some of them hardly at all.
        const auto& channel = result.channels[c];
        const auto onset = std::find_if (channel.begin(), channel.end(), [&] (float v) { return std::abs (v) >= 0.1f * (source.together() ? peak : peaks[c]); });
        start = std::min (start, static_cast<std::size_t> (onset - channel.begin()));
    }

    start -= std::min (start, samplesOf (0.005, fileRate));

    for (auto& channel : result.channels)
    {
        channel.erase (channel.begin(), channel.begin() + static_cast<std::ptrdiff_t> (start));

        for (auto& v : channel)
            v *= 0.9f / peak;
    }

    const auto say = [&] (const std::string& words) { result.remark += (result.remark.empty() ? "" : " ") + words; };

    if (take.lostSpeaker)
        say (std::string ("Only the ") + (first.speaker == 0 ? "left" : "right") + " speaker's part of the recording could be used.");

    if (numLeftOut > 0)
        say ((numLeftOut == 1 ? "Track " : "Tracks ") + leftOut + " heard too little of the sweep to be used.");

    if (std::any_of (take.playings.begin(), take.playings.end(), [&] (auto& p)
                     {
                         const auto clipped = clippedIn (source, p);
                         return std::any_of (result.microphones.begin(), result.microphones.end(), [&] (auto c) { return clipped[c]; });
                     }))
        say ("The recording clipped, which makes the space rough: turn the recorder's level down if you can record it again.");
    else if (std::abs (result.levelChangeDb) >= unevenDb)
        say ("The recorder changed its level as it recorded, which changes how the space fades: turn off its automatic level if you can record it again.");

    if (fading.stillFalling() && result.rangeDb < wholeRangeDb && first.tailSeconds < tailLengths.back())
        say ("The room was still ringing when the next sound came: a sweep with a longer ring-out would catch the rest.");
    else if (result.rangeDb < goodRangeDb)
        say ("The recording is noisy: a louder sweep would catch more of the room's decay.");

    if (source.rate() < fullRate)
        say ("The recording has nothing above " + std::to_string (std::lround (source.rate() / 2000.0)) + " kHz: record at 48 kHz for a brighter space.");

    return result;
}

} // namespace

//==============================================================================
std::vector<std::vector<float>> sweepFileSignal (const SweepFile& file)
{
    const auto among = [] (const auto& lengths, double seconds) { return std::find (lengths.begin(), lengths.end(), seconds) != lengths.end(); };

    if (! among (sweepLengths, file.sweepSeconds) || ! among (tailLengths, file.tailSeconds) || file.speakers < 1 || file.speakers > 2)
        throw std::invalid_argument ("A sweep to record elsewhere lasts 5, 10 or 20 seconds, rings out for 3, 6 or 12, and plays from one or two speakers.");

    const auto chirp = chirpAt (fileRate);
    const SineSweep sweep (settingsFor (file.sweepSeconds, file.tailSeconds));
    const auto right = silenceBefore + lastChirpAt (file.sweepSeconds, file.tailSeconds, 0) + speakersApart;
    const auto lastStart = (file.speakers == 1 ? silenceBefore : right) + lastChirpAt (file.sweepSeconds, file.tailSeconds, file.speakers - 1);

    std::vector<std::vector<float>> signal (static_cast<std::size_t> (file.speakers), std::vector<float> (samplesOf (lastStart + silenceAfter, fileRate)));

    for (int speaker = 0; speaker < file.speakers; ++speaker)
    {
        const auto start = speaker == 0 ? silenceBefore : right;
        auto& out = signal[static_cast<std::size_t> (speaker)];
        const auto put = [&] (const std::vector<float>& sound, double at) { std::copy (sound.begin(), sound.end(), out.begin() + static_cast<std::ptrdiff_t> (samplesOf (start + at, fileRate))); };

        put (chirp, 0.0);
        put (sweep.signal(), sweepAt);
        put (chirp, lastChirpAt (file.sweepSeconds, file.tailSeconds, speaker));
    }

    return signal;
}

SweepResponse extractSweep (const SweepRecording& recording, const std::function<bool (double progress)>& goOn)
{
    if (recording.read == nullptr || recording.channels == 0 || recording.length == 0)
        throw SweepProblem ("This recording is empty.");

    if (! (recording.sampleRate >= lowestRate && recording.sampleRate <= highestRate))
        throw SweepProblem ("Drenched can't find a sweep at this recording's sample rate. Record at 48 kHz.");

    const ScopedFlushDenormals flush;
    const Source source (recording, goOn);
    auto reached = Reached::nothing;

    try
    {
        // Any microphone will do to find the sweep with, as long as it heard it well.
        for (std::size_t c = 0; c < source.channels(); ++c)
        {
            constexpr auto searching = 0.7;
            const auto progress = [&] (std::size_t done) { return searching * static_cast<double> (done) / static_cast<double> (source.channels()); };
            auto takes = takesIn (source, c, progress (c), progress (c + 1), reached);

            if (takes.empty())
                continue;

            if (takes.size() > 1)
                for (auto& take : takes)
                    for (const auto& p : take.playings)
                    {
                        const auto clipped = clippedIn (source, p);
                        take.clipped = take.clipped || std::find (clipped.begin(), clipped.end(), true) != clipped.end();
                    }

            auto best = takes.begin();

            for (auto take = takes.begin(); take != takes.end(); ++take)
                if (take->betterThan (*best))
                    best = take;

            return responsesTo (source, *best, searching);
        }
    }
    catch (const Stopped&)
    {
        return {};
    }

    throw SweepProblem (wordsFor (reached));
}

} // namespace drenched
