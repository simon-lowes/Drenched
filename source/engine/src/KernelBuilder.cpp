#include "drenched/KernelBuilder.h"
#include "drenched/LevelMatch.h"
#include "drenched/LivingTail.h"
#include "drenched/ConvolutionReverb.h"
#include "drenched/DirectSound.h"
#include "drenched/RecordedResponse.h"
#include "drenched/ResponseEnvelope.h"
#include "Denormals.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <optional>
#include <numbers>
#include <utility>

namespace drenched
{

namespace
{
    /** Cuts every path to length, fading out over its last quarter so the
        tail ends smoothly rather than stopping dead. */
    void shorten (ImpulseResponseSet& responses, std::size_t length)
    {
        const auto fade = std::max<std::size_t> (1, length / 4);

        for (auto& path : responses.paths)
        {
            path.resize (length);

            for (std::size_t i = 0; i < fade; ++i)
            {
                const auto x = static_cast<double> (i + 1) / static_cast<double> (fade);
                path[length - 1 - i] *= static_cast<float> (0.5 - 0.5 * std::cos (std::numbers::pi * x));
            }
        }
    }

    /** Drops the silence an algorithm's response ends with once its late part has
        gone to the living tail, so its kernel holds only the early reflections. */
    void trimSilentEnd (ImpulseResponseSet& responses)
    {
        std::size_t last = 0;

        for (const auto& path : responses.paths)
            for (std::size_t n = path.size(); n-- > last;)
                if (std::abs (path[n]) > 1.0e-6f)
                {
                    last = n + 1;
                    break;
                }

        // A few milliseconds past the last sound, and never empty.
        const auto keep = std::max<std::size_t> (last + static_cast<std::size_t> (0.002 * responses.sampleRate), 64);

        if (keep < responses.length())
            for (auto& path : responses.paths)
                path.resize (keep);
    }

    /** A surround recording's channels, four to a set, so the shaping steps
        (which treat every path alike) run on them as on a stereo response. */
    std::vector<ImpulseResponseSet> inSets (const std::vector<std::vector<float>>& channels, double sampleRate)
    {
        std::vector<ImpulseResponseSet> sets;
        const auto length = channels.empty() ? 0 : channels[0].size();

        for (std::size_t c = 0; c < channels.size(); c += 4)
        {
            auto& set = sets.emplace_back();
            set.sampleRate = sampleRate;

            for (std::size_t p = 0; p < 4; ++p)
                set.paths[p] = c + p < channels.size() ? channels[c + p] : std::vector<float> (length, 0.0f);
        }

        return sets;
    }

    std::vector<std::vector<float>> outOfSets (std::vector<ImpulseResponseSet>&& sets, std::size_t count)
    {
        std::vector<std::vector<float>> channels;

        for (auto& set : sets)
            for (auto& path : set.paths)
                if (channels.size() < count)
                    channels.push_back (std::move (path));

        return channels;
    }
}

KernelBuilder::KernelBuilder (ConvolutionReverb& target, std::chrono::milliseconds debounce, std::size_t sampleBudget)
    : reverb (target), debounceTime (debounce), budget (sampleBudget), worker ([this] { run(); })
{
}

KernelBuilder::~KernelBuilder()
{
    {
        const std::lock_guard lock (mutex);
        quit = true;
    }

    wake.notify_all();
    worker.join();
    freeRetired();
}

void KernelBuilder::request (const ImpulseResponseRequest& wanted, bool settle)
{
    {
        const std::lock_guard lock (mutex);
        const auto now = std::chrono::steady_clock::now();

        if (pending == wanted)
        {
            if (settle)
                return;

            pendingSince = now - debounceTime; // already settled
            pendingAsked = ++asked;
        }
        else
        {
            if (! pending.has_value() && built == wanted)
                return;

            pending = wanted;
            pendingSince = settle ? now : now - debounceTime;
            pendingAsked = ++asked;
        }
    }

    wake.notify_all();
}

void KernelBuilder::buildNow (const ImpulseResponseRequest& wanted)
{
    std::uint64_t serial = 0;

    {
        const std::lock_guard lock (mutex);
        ++building;
        serial = ++asked;
    }

    try
    {
        build (wanted, serial);
    }
    catch (...)
    {
        finishBuilding (nullptr, serial);
        throw;
    }

    finishBuilding (&wanted, serial);
}

void KernelBuilder::finishBuilding (const ImpulseResponseRequest* builtNow, std::uint64_t serial)
{
    {
        const std::lock_guard lock (mutex);
        --building;

        // What was just built is newer than any request still waiting from before it.
        if (builtNow != nullptr && pending.has_value() && (pending == *builtNow || pendingAsked < serial))
            pending.reset();
    }

    idle.notify_all();
}

bool KernelBuilder::waitUntilIdle (std::chrono::milliseconds timeout) const
{
    std::unique_lock lock (mutex);
    return idle.wait_for (lock, timeout, [this] { return ! pending.has_value() && building == 0; });
}

std::optional<ImpulseResponseRequest> KernelBuilder::lastBuilt() const
{
    const std::lock_guard lock (mutex);
    return built;
}

std::shared_ptr<const ImpulseResponseSet> KernelBuilder::lastResponses() const
{
    const std::lock_guard lock (mutex);
    return builtResponses;
}

PlayedRoom KernelBuilder::lastPlayed() const
{
    const std::lock_guard lock (mutex);
    return builtRoom;
}

void KernelBuilder::build (const ImpulseResponseRequest& wanted, std::uint64_t serial)
{
    const ScopedFlushDenormals flush;

    const std::lock_guard buildLock (buildMutex);

    // A request the worker took up while buildNow() built a newer one waits for it here,
    // and then has nothing to add.
    if (serial < newestBuild)
        return;

    newestBuild = serial;

    ImpulseResponseSet responses;

    if (wanted.recorded != nullptr)
    {
        // Resampling a long file is the slow part, and it only depends on
        // the file, how it ends and the rate, so it is kept between edits.
        if (std::exchange (resampledEnd, wanted.loadedEnd) != wanted.loadedEnd)
        {
            resampledFrom.reset();
            spatialFrom.reset();
        }

        if (resampledFrom != wanted.recorded || resampled.sampleRate != wanted.sampleRate)
        {
            resampled = resampleResponses (wanted.recorded->responsesFor (wanted.loadedEnd), wanted.sampleRate);
            resampledSpeakers.clear();

            for (const auto& set : inSets (wanted.recorded->speakersFor (wanted.loadedEnd), wanted.recorded->responses.sampleRate))
                resampledSpeakers.push_back (resampleResponses (set, wanted.sampleRate));

            resampledFrom = wanted.recorded;
        }

        if (playsMics (wanted) || (layouts::isAmbisonic (wanted.outputs) && wanted.spatial != nullptr))
        {
            if (spatialFrom != wanted.spatial || spatialRate != wanted.sampleRate)
            {
                resampledSpatial = resampleChannels (wanted.spatial->speakersFor (wanted.loadedEnd), wanted.spatial->responses.sampleRate, wanted.sampleRate);
                spatialFrom = wanted.spatial;
                spatialRate = wanted.sampleRate;
            }
        }

        if (playsMics (wanted))
            responses = shapeSpotMics (wanted, resampled, resampledSpatial);
        else
            responses = shapeRecordedResponse (resampled, *wanted.recorded, wanted);
    }
    else
    {
        responses = synthesiseImpulseResponse (wanted);
        resampledFrom.reset(); // let go of the file's audio
        resampled = {};
        resampledSpeakers.clear();
        spatialFrom.reset();
        resampledSpatial.clear();
    }

    // Every output layout takes its level from this response, so this matches them all. A
    // room heard through mics is matched as it plays without them: each group lane is a
    // build of its own, and they keep their balance by all having the same gain.
    if (wanted.matchLevel)
    {
        auto gain = 1.0f;

        if (playsMics (wanted))
        {
            auto plain = wanted;
            plain.mics.clear();
            gain = levelMatchGain (wanted.recorded != nullptr ? shapeRecordedResponse (resampled, *wanted.recorded, plain)
                                                              : synthesiseImpulseResponse (plain));
        }
        else
        {
            gain = levelMatchGain (responses);
        }

        for (auto& path : responses.paths)
            for (auto& x : path)
                x *= gain;
    }

    // The tail is fitted to the whole response, so Freeze still holds the
    // room when the response is gated or reversed.
    auto tail = designLivingTail (wanted, responses);

    // An algorithm hands its whole late field to the living tail, and the kernel keeps
    // only the early reflections, so it costs little to play. Before the direct sound
    // goes in, so a late direct sound (directDelay) is kept. Reversed or gated, the
    // response plays whole, as a modelled room's does.
    const auto algorithm = wanted.algorithmic && ! cutsTail (wanted);

    // The displays show the whole room the algorithm plays, tail and all.
    std::optional<ImpulseResponseSet> shown;

    if (algorithm)
    {
        shown = responses;
        applyLivingBlend (responses, 100.0f, mixingTimeSeconds (wanted));

        // The tail has the late field's level but not its exact colour, so what an
        // algorithm plays is matched, not the response it was designed from.
        if (wanted.matchLevel && tail.valid)
        {
            auto played = livingTailResponse (tail, std::min (shown->length(), static_cast<std::size_t> (4.0 * wanted.sampleRate)));

            for (std::size_t p = 0; p < played.paths.size(); ++p)
                for (std::size_t n = 0; n < std::min (played.length(), responses.length()); ++n)
                    played.paths[p][n] += responses.paths[p][n];

            const auto gain = levelMatchGain (played);
            tail.outputGain *= gain;

            for (auto* set : { &responses, &*shown })
                for (auto& path : set->paths)
                    for (auto& x : path)
                        x *= gain;
        }
    }

    applyDirect (responses, wanted);
    applyCrossFeed (responses, wanted.crossFeedPercent);
    applyEnvelope (responses, wanted);

    const auto living = cutsTail (wanted) ? 0.0f
                        : algorithm      ? 1.0f
                                         : applyLivingBlend (responses, wanted.livingPercent, mixingTimeSeconds (wanted));

    if (algorithm)
        trimSilentEnd (responses);

    const auto stereo = wanted.outputs == layouts::stereo();
    const auto paths = stereo ? responses.paths.size() : 2 * wanted.outputs.size();
    auto shortenedSeconds = 0.0;

    // An Ambisonic output plays a room's B-format capture as it was recorded, shaped
    // like its stereo recording (each channel decays as both sides do).
    const auto ambisonic = layouts::isAmbisonic (wanted.outputs);
    const auto captured = ambisonic && wanted.recorded != nullptr && wanted.spatial != nullptr && ! playsMics (wanted)
                          && resampledSpatial.size() >= 4;

    // A modelled room or an algorithm is rendered in B-format from the same model as its
    // stereo response and shaped the same way, so its reflections come from where its
    // walls send them.
    const auto modelledField = ambisonic && wanted.recorded == nullptr && ! playsMics (wanted);
    std::vector<ImpulseResponseSet> capturedSets;

    if (captured)
    {
        const auto energy = shapedEnergy (*wanted.recorded, resampled, wanted);

        for (auto& set : inSets (resampledSpatial, wanted.sampleRate))
        {
            auto& shaped = capturedSets.emplace_back (shapeRecordedResponse (std::move (set), *wanted.spatial, wanted,
                                                                             { 0.5, 0.5, 0.5, 0.5 }, energy, capturedSets.size()));
            applyDirect (shaped, wanted);
            applyEnvelope (shaped, wanted);

            if (! cutsTail (wanted))
                applyLivingBlend (shaped, wanted.livingPercent, mixingTimeSeconds (wanted));
        }
    }
    else if (modelledField)
    {
        for (auto& set : inSets (synthesiseAmbisonic (wanted, layouts::ambisonicOrder (wanted.outputs)), wanted.sampleRate))
        {
            auto& shaped = capturedSets.emplace_back (std::move (set));

            if (algorithm)
                applyLivingBlend (shaped, 100.0f, mixingTimeSeconds (wanted));

            applyDirect (shaped, wanted);
            applyEnvelope (shaped, wanted);

            if (! cutsTail (wanted) && ! algorithm)
                applyLivingBlend (shaped, wanted.livingPercent, mixingTimeSeconds (wanted));

            if (algorithm)
                trimSilentEnd (shaped);
        }
    }

    // A surround recording on surround speakers plays its own channels, shaped
    // the same way as its stereo fold-down (all but the cross-feed, which
    // placeSpeakerResponses() applies by side).
    const auto native = ! stereo && ! ambisonic && wanted.recorded != nullptr && wanted.recorded->isSurround() && ! playsMics (wanted);
    std::vector<ImpulseResponseSet> speakerSets;

    if (native)
    {
        // Each set of four channels takes the stereo paths' energy, the level the
        // speakers are brought to in the end (see placeSpeakerResponses()).
        const auto energy = shapedEnergy (*wanted.recorded, resampled, wanted);

        for (std::size_t s = 0; s < resampledSpeakers.size(); ++s)
        {
            // Each channel decays as its side asks; B-format channels have no
            // side, so they take the mean of both.
            auto sides = std::array<double, 4> { 0.5, 0.5, 0.5, 0.5 };

            for (std::size_t p = 0; p < 4; ++p)
            {
                if (const auto c = 4 * s + p; ! wanted.recorded->ambisonic && c < wanted.recorded->speakers.size())
                {
                    const auto& speaker = wanted.recorded->layout[c % wanted.recorded->layout.size()];
                    sides[p] = speaker.isLeft() ? 0.0 : speaker.isRight() ? 1.0 : 0.5;
                }
            }

            auto& shaped = speakerSets.emplace_back (shapeRecordedResponse (resampledSpeakers[s], *wanted.recorded, wanted, sides, energy, s));
            applyDirect (shaped, wanted);
            applyEnvelope (shaped, wanted);

            if (! cutsTail (wanted))
                applyLivingBlend (shaped, wanted.livingPercent, mixingTimeSeconds (wanted));
        }
    }

    if (budget > 0 && responses.length() * paths > budget)
    {
        shorten (responses, budget / paths);

        for (auto& set : speakerSets)
            if (set.length() > budget / paths)
                shorten (set, budget / paths);

        for (auto& set : capturedSets)
            if (set.length() > budget / paths)
                shorten (set, budget / paths);

        shortenedSeconds = static_cast<double> (responses.length()) / responses.sampleRate;
    }

    // A delayed direct sound stays with the early reflections.
    const auto split = wanted.splitsTail ? std::max (mixingTimeSeconds (wanted), 0.001 * static_cast<double> (wanted.directDelayMs) + 0.002) : 0.0;
    std::unique_ptr<ReverbKernel> kernel;

    if (stereo)
        kernel = std::make_unique<ReverbKernel> (responses, tail, wanted.latencySamples, split);
    else if (captured || modelledField)
    {
        // A capture is first order; a modelled field is rendered at the output's order.
        const auto order = layouts::ambisonicOrder (wanted.outputs);
        const auto perSource = captured ? std::size_t { 4 } : layouts::ambisonic (order).size();
        kernel = std::make_unique<ReverbKernel> (placeAmbisonicResponses (outOfSets (std::move (capturedSets), captured ? resampledSpatial.size() : 2 * perSource),
                                                                          responses, order, perSource),
                                                 tail, wanted.latencySamples, split);
    }
    else if (ambisonic)
    {
        // Anything else (a recording with no B-format capture, or mics) is encoded from
        // its stereo response.
        kernel = std::make_unique<ReverbKernel> (encodeStereoAmbisonic (responses, mixingTimeSeconds (wanted), layouts::ambisonicOrder (wanted.outputs)),
                                                 tail, wanted.latencySamples, split);
    }
    else if (native)
    {
        auto channels = outOfSets (std::move (speakerSets), wanted.recorded->speakers.size());
        const auto& from = wanted.recorded->ambisonic ? wanted.outputs : wanted.recorded->layout;

        // A B-format recording is decoded to the speakers it plays on, so each
        // has its own channel to play: from the left source's four, then the right's.
        if (wanted.recorded->ambisonic)
        {
            using Channels = std::vector<std::vector<float>>;
            Channels decoded;

            for (auto first = channels.begin(); first != channels.end(); first += 4)
                for (auto& channel : decodeAmbisonic (Channels (first, first + 4), wanted.outputs))
                    decoded.push_back (std::move (channel));

            channels = std::move (decoded);
        }

        kernel = std::make_unique<ReverbKernel> (placeSpeakerResponses (channels, from, responses, wanted.outputs,
                                                                        mixingTimeSeconds (wanted), wanted.crossFeedPercent),
                                                 tail, wanted.latencySamples, split);
    }
    else
        kernel = std::make_unique<ReverbKernel> (spreadResponses (responses, wanted.outputs, mixingTimeSeconds (wanted)), tail,
                                                 wanted.latencySamples, split);
    kernel->setLivingLevel (living);
    reverb.submit (std::move (kernel));
    shortened.store (shortenedSeconds, std::memory_order_relaxed);

    auto convolved = std::make_shared<const ImpulseResponseSet> (std::move (responses));
    auto whole = shown.has_value() ? std::make_shared<const ImpulseResponseSet> (std::move (*shown)) : convolved;

    const std::lock_guard lock (mutex);
    built = wanted;
    builtResponses = std::move (whole);
    builtRoom = { std::move (convolved), tail, living, 1.0f, split };
    builds.fetch_add (1, std::memory_order_release);
}

void KernelBuilder::freeRetired()
{
    while (auto kernel = reverb.takeRetired())
        kernel.reset();
}

void KernelBuilder::run()
{
    std::unique_lock lock (mutex);

    while (! quit)
    {
        wake.wait_for (lock, std::chrono::milliseconds (25));

        if (quit)
            break;

        lock.unlock();
        freeRetired();
        lock.lock();

        if (! pending.has_value())
            continue;

        if (pending == built)
        {
            pending.reset();
            idle.notify_all();
            continue;
        }

        // Build straight away the first time; afterwards wait for the value to settle.
        const auto settled = std::chrono::steady_clock::now() - pendingSince >= debounceTime;

        if (built.has_value() && ! settled)
            continue;

        const auto wanted = *pending;
        const auto serial = pendingAsked;
        pending.reset();
        ++building; // with pending, under the lock, so waitUntilIdle() never sees neither

        lock.unlock();

        try
        {
            build (wanted, serial);
        }
        catch (const std::exception&)
        {
            // Out of memory for a very long response: keep the current kernel.
        }

        lock.lock();
        --building;
        idle.notify_all();
    }
}

} // namespace drenched
