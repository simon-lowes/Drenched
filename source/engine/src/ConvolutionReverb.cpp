#include "drenched/ConvolutionReverb.h"
#include "drenched/Ambisonics.h"
#include "drenched/Mix.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <list>
#include <numbers>

namespace drenched
{

namespace
{

// The two inputs' convolvers spread their large transforms over different parts of
// each block, so that no callback does a transform for both.
constexpr PartitionedConvolver::WorkWindow leftWork { 0.0f, 0.45f }, rightWork { 0.5f, 0.95f };

std::vector<std::span<const float>> pathsFrom (const ImpulseResponseSet& set, ImpulseResponseSet::Path a, ImpulseResponseSet::Path b)
{
    return { std::span<const float> (set.paths[a]), std::span<const float> (set.paths[b]) };
}

std::vector<std::span<const float>> pathsFrom (const std::vector<std::vector<float>>& paths)
{
    std::vector<std::span<const float>> spans;

    for (const auto& p : paths)
        spans.emplace_back (p);

    return spans;
}

float onePole (double sampleRate, double seconds) noexcept
{
    return static_cast<float> (std::exp (-1.0 / (sampleRate * seconds)));
}

std::size_t nextPowerOfTwo (std::size_t n) noexcept
{
    std::size_t p = 1;

    while (p < n)
        p <<= 1;

    return p;
}

bool differs (float a, float b) noexcept { return std::abs (a - b) > 1.0e-4f; }

/** Runs a filter in place as it fades in or out of use, heard going from
    `from` to `to` across the samples; fully, or not at all, when it isn't. */
void runFading (Svf& filter, float* x, std::size_t n, float from, float to) noexcept
{
    if (from >= 1.0f && to >= 1.0f)
    {
        filter.process (x, n);
        return;
    }

    if (from <= 0.0f && to <= 0.0f)
        return;

    const auto step = (to - from) / static_cast<float> (n);

    for (std::size_t i = 0; i < n; ++i)
    {
        const auto heard = from + step * static_cast<float> (i + 1);
        x[i] += heard * (filter.processSample (x[i]) - x[i]);
    }

    filter.flushDenormals();
}

} // namespace

//==============================================================================
struct ReverbKernel::Parts
{
    using Paths = std::vector<std::span<const float>>;

    Parts (Paths left, Paths right, double sampleRate, double splitSeconds) : late { std::move (left), std::move (right) }
    {
        if (splitSeconds <= 0.0)
            return;

        // The same crossing as the living blend's (applyLivingBlend()), so that a living
        // tail is all on the late side.
        const auto shares = lateShares (sampleRate, splitSeconds);

        for (std::size_t source = 0; source < late.size(); ++source)
        {
            for (auto& path : late[source])
            {
                const auto length = std::min (path.size(), shares.size());
                auto& before = kept.emplace_back (path.begin(), path.begin() + static_cast<std::ptrdiff_t> (length));
                auto& after = kept.emplace_back (path.begin(), path.end());

                for (std::size_t n = 0; n < length; ++n)
                {
                    after[n] *= shares[n];
                    before[n] -= after[n]; // the two make the whole again
                }

                early[source].emplace_back (before);
                path = after;
            }
        }
    }

    std::array<Paths, 2> late, early; // from the left input and from the right one
    std::list<std::vector<float>> kept;
};

ReverbKernel::ReverbKernel (const Parts& parts, double sampleRate, std::size_t length, const LivingTailDesign& tail, std::size_t latency)
    : rate (sampleRate),
      irLength (length),
      fromLeft (parts.late[0], latency, leftWork),
      fromRight (parts.late[1], latency, rightWork),
      earlyFromLeft (parts.early[0].empty() ? nullptr : std::make_unique<PartitionedConvolver> (parts.early[0], latency, leftWork)),
      earlyFromRight (parts.early[1].empty() ? nullptr : std::make_unique<PartitionedConvolver> (parts.early[1], latency, rightWork)),
      tailDesign (tail),
      livingRing (tail.ringSeconds())
{
}

ReverbKernel::ReverbKernel (const ImpulseResponseSet& responses, const LivingTailDesign& tail, std::size_t latency, double splitSeconds)
    : ReverbKernel (Parts (pathsFrom (responses, ImpulseResponseSet::leftToLeft, ImpulseResponseSet::leftToRight),
                           pathsFrom (responses, ImpulseResponseSet::rightToLeft, ImpulseResponseSet::rightToRight),
                           responses.sampleRate, splitSeconds),
                    responses.sampleRate, responses.length(), tail, latency)
{
}

ReverbKernel::ReverbKernel (const SpatialResponseSet& responses, const LivingTailDesign& tail, std::size_t latency, double splitSeconds)
    : ReverbKernel (Parts (pathsFrom (responses.paths[0]), pathsFrom (responses.paths[1]), responses.sampleRate, splitSeconds),
                    responses.sampleRate, responses.length(), tail, latency)
{
}

void ReverbKernel::reset() noexcept
{
    fromLeft.reset();
    fromRight.reset();

    if (earlyFromLeft != nullptr && earlyFromRight != nullptr)
    {
        earlyFromLeft->reset();
        earlyFromRight->reset();
    }
}

void ReverbKernel::process (const float* inL, const float* inR, float* const* outputs, float* const* scratch,
                            std::size_t numSamples, const float* earlyGains, const float* lateGains) noexcept
{
    fromLeft.process (inL, outputs, numSamples);
    fromRight.process (inR, scratch, numSamples);

    for (std::size_t k = 0; k < numOutputs(); ++k)
        for (std::size_t n = 0; n < numSamples; ++n)
            outputs[k][n] += scratch[k][n];

    if (lateGains != nullptr)
        for (std::size_t k = 0; k < numOutputs(); ++k)
            for (std::size_t n = 0; n < numSamples; ++n)
                outputs[k][n] *= lateGains[n];

    if (earlyFromLeft == nullptr || earlyFromRight == nullptr)
        return;

    for (auto* early : { earlyFromLeft.get(), earlyFromRight.get() })
    {
        early->process (early == earlyFromLeft.get() ? inL : inR, scratch, numSamples);

        for (std::size_t k = 0; k < numOutputs(); ++k)
            for (std::size_t n = 0; n < numSamples; ++n)
                outputs[k][n] += scratch[k][n] * (earlyGains != nullptr ? earlyGains[n] : 1.0f);
    }
}

//==============================================================================
std::size_t ConvolutionReverb::lowCpuLatency (double sampleRate) noexcept
{
    return sampleRate <= 50000.0 ? 1024 : sampleRate <= 100000.0 ? 2048 : 4096;
}

ConvolutionReverb::ConvolutionReverb()
{
    for (auto* buffer : { &wetInL, &wetInR, &tailInL, &tailInR, &handInL, &handInR, &zeros, &monoCopy, &earlyGains, &lateGains })
        buffer->assign (chunkSize, 0.0f);

    for (auto* buffer : { &dry, &wet, &tmp, &scratch, &tails })
        buffer->assign (chunkSize * maxChannels, 0.0f);

    for (std::size_t k = 0; k < maxChannels; ++k)
    {
        wetPtr[k] = wet.data() + k * chunkSize;
        tmpPtr[k] = tmp.data() + k * chunkSize;
        scratchPtr[k] = scratch.data() + k * chunkSize;
        tailPtr[k] = tails.data() + k * chunkSize;
    }

    prepare (sampleRate);
}

ConvolutionReverb::~ConvolutionReverb()
{
    delete current;
    delete ringing;
    delete fading;
    delete incoming.exchange (nullptr);

    for (auto* k : deferred)
        delete k;

    while (auto k = takeRetired())
        k.reset();
}

void ConvolutionReverb::prepare (double newSampleRate, const SpeakerLayout& inputs, const SpeakerLayout& outputs)
{
    sampleRate = newSampleRate;
    inputLayout.assign (inputs.begin(), inputs.begin() + static_cast<std::ptrdiff_t> (std::min (inputs.size(), maxChannels)));
    outputLayout.assign (outputs.begin(), outputs.begin() + static_cast<std::ptrdiff_t> (std::min (outputs.size(), maxChannels)));
    numIn = inputLayout.size();
    numOut = outputLayout.size();
    ambisonicOut = layouts::isAmbisonic (outputLayout);

    // Inputs to the two stage sources. A lone centred input (mono) feeds both
    // fully, as a mono source in the middle of the stage.
    const auto monoInput = layouts::countDirectional (inputLayout) == 1 && numIn == 1 && inputLayout[0].isCentred();
    toLeftSource.fill (0.0f);
    toRightSource.fill (0.0f);

    for (std::size_t i = 0; i < numIn; ++i)
    {
        const auto& in = inputLayout[i];

        if (in.lfe)
            continue;

        // An Ambisonic input reaches the stage through two virtual mics, as a
        // B-format response plays in stereo.
        if (in.isAmbisonic())
        {
            if (in.ambisonic < 4)
            {
                toLeftSource[i] = microphoneWeights ({ -ambisonicStereoAzimuth, 0.0f }, ambisonicPattern)[static_cast<std::size_t> (in.ambisonic)];
                toRightSource[i] = microphoneWeights ({ ambisonicStereoAzimuth, 0.0f }, ambisonicPattern)[static_cast<std::size_t> (in.ambisonic)];
            }

            continue;
        }

        const auto centred = monoInput ? 1.0f : std::numbers::sqrt2_v<float> / 2.0f;
        toLeftSource[i] = in.isLeft() ? 1.0f : in.isCentred() ? centred : 0.0f;
        toRightSource[i] = in.isRight() ? 1.0f : in.isCentred() ? centred : 0.0f;
    }

    // Dry routing: each input to the output of the same speaker. An input
    // with no such output goes to the nearest one (a mono input with no
    // centre to the front pair, as stereo plays it); an LFE input with no
    // LFE output is dropped.
    for (auto& row : dryRouting)
        row.fill (0.0f);

    for (std::size_t i = 0; i < numIn; ++i)
    {
        const auto& in = inputLayout[i];
        bool routed = false;

        // On an Ambisonic output each input is encoded from where it plays (a mono
        // input as loud as on a stereo pair); an Ambisonic input keeps its channels.
        // An Ambisonic input on speakers is heard through a virtual mic at each.
        if (ambisonicOut || in.isAmbisonic())
        {
            for (std::size_t o = 0; o < numOut; ++o)
            {
                const auto& out = outputLayout[o];

                if (in.isAmbisonic() && out.isAmbisonic())
                    dryRouting[o][i] = in.ambisonic == out.ambisonic ? 1.0f : 0.0f;
                else if (in.isAmbisonic() && ! out.lfe && in.ambisonic < 4)
                    dryRouting[o][i] = microphoneWeights (out, ambisonicPattern)[static_cast<std::size_t> (in.ambisonic)];
                else if (out.isAmbisonic() && ! in.lfe && out.ambisonic < 16)
                    dryRouting[o][i] = (out.ambisonic < 4 ? planeWaveGains (in)[static_cast<std::size_t> (out.ambisonic)]
                                                          : sphericalHarmonics (in)[static_cast<std::size_t> (out.ambisonic)])
                                       * (monoInput ? std::numbers::sqrt2_v<float> : 1.0f);
            }

            continue;
        }

        for (std::size_t o = 0; o < numOut; ++o)
        {
            const auto& out = outputLayout[o];

            if (out.lfe == in.lfe && (in.lfe || (std::abs (out.azimuth - in.azimuth) < 0.5f && std::abs (out.elevation - in.elevation) < 0.5f)))
            {
                dryRouting[o][i] = 1.0f;
                routed = true;
                break;
            }
        }

        if (routed || in.lfe)
            continue;

        if (monoInput)
        {
            for (std::size_t o = 0; o < numOut; ++o)
            {
                if (outputLayout[o].isFront() && std::abs (std::abs (outputLayout[o].azimuth) - 30.0f) < 0.5f)
                {
                    dryRouting[o][i] = 1.0f;
                    routed = true;
                }
            }

            if (routed)
                continue;
        }

        std::size_t nearest = numOut;
        float best = 1.0e9f;

        for (std::size_t o = 0; o < numOut; ++o)
        {
            const auto& out = outputLayout[o];

            if (out.lfe)
                continue;

            auto da = std::abs (out.azimuth - in.azimuth);
            da = std::min (da, 360.0f - da);
            const auto distance = da + std::abs (out.elevation - in.elevation);

            if (distance < best)
            {
                best = distance;
                nearest = o;
            }
        }

        if (nearest < numOut)
            dryRouting[nearest][i] = std::numbers::sqrt2_v<float> / 2.0f;
    }

    numWet = 0;

    for (std::size_t o = 0; o < maxChannels; ++o)
    {
        wetOutput[o] = o < numOut && ! outputLayout[o].lfe;
        numWet += wetOutput[o] ? 1 : 0;
    }

    // spreadResponses() keeps the stereo energy over all the speakers. Encoded to
    // Ambisonics (encodeStereoAmbisonic()), W holds all of it and each of Y, Z and X a third,
    // as a diffuse field gives them; each channel of order n, 1 / (2n + 1).
    tailScale = numWet > 0 ? std::sqrt (2.0f / static_cast<float> (numWet)) : 0.0f;
    tailGain.fill (1.0f);

    if (ambisonicOut)
    {
        tailScale = 1.0f;

        for (std::size_t o = 0; o < numOut; ++o)
            tailGain[o] = std::sqrt (2.0f / static_cast<float> (2 * layouts::ambisonicOrderOf (outputLayout[o].ambisonic) + 1));
    }

    // Audio is stopped, so kernels can be dropped here directly.
    for (auto** k : { &current, &ringing, &fading })
    {
        if (*k != nullptr && ((*k)->sampleRate() != sampleRate || (*k)->numOutputs() != numOut))
        {
            delete *k;
            *k = nullptr;
        }
    }

    ready.store (current != nullptr);
    tail.store (current != nullptr ? static_cast<double> (current->length()) / sampleRate : 0.0);

    const auto longest = maxPredelaySeconds + LivingTail::maxInputDelaySeconds;
    const auto capacity = nextPowerOfTwo (static_cast<std::size_t> (longest * sampleRate) + maxLatency + chunkSize + 4);
    delayL.assign (capacity, 0.0f);
    delayR.assign (capacity, 0.0f);
    delayMask = capacity - 1;

    const auto dryCapacity = nextPowerOfTwo (maxLatency + chunkSize + 1);
    dryLines.assign (dryCapacity * maxChannels, 0.0f);
    dryMask = dryCapacity - 1;
    dryFadeLength = static_cast<std::size_t> (0.02 * sampleRate);

    delayCoef = onePole (sampleRate, 0.05);
    delayJump = static_cast<float> (0.005 * sampleRate);
    delayFadeLength = static_cast<std::size_t> (0.04 * sampleRate);
    gainCoef = onePole (sampleRate, 0.02);
    attackCoef = onePole (sampleRate, 0.01);
    releaseMs = 0.0f; // the next block works its coefficient out
    fadeLength = static_cast<std::size_t> (0.04 * sampleRate);
    toneCoef = glide::coefficient (sampleRate, 0.02);
    toneFade = static_cast<float> (static_cast<double> (glide::block) / (0.01 * sampleRate));

    inputCoef = onePole (sampleRate, 0.01);
    freezeStep = static_cast<float> (1.0 / (0.15 * sampleRate));
    returnStep = static_cast<float> (1.0 / (0.05 * sampleRate));
    livingStep = static_cast<float> (1.0 / (0.05 * sampleRate));

    livingTail.prepare (sampleRate);
    speakerTrim.prepare (sampleRate, numOut);
    equaliser.prepare (sampleRate);
    focusedDucker.prepare (sampleRate);
    deEsser.prepare (sampleRate);
    inputDrive.prepare (sampleRate);
    inputEcho.prepare (sampleRate);
    cloud.prepare (sampleRate, inputLayout, outputLayout);

    if (current != nullptr)
        livingTail.setDesign (current->livingTail());

    tailDesignPending = false;
    reset();
}

void ConvolutionReverb::reset() noexcept DRENCHED_NONBLOCKING
{
    std::fill (delayL.begin(), delayL.end(), 0.0f);
    std::fill (delayR.begin(), delayR.end(), 0.0f);
    delayWrite = 0;
    delayFade = 0;
    tailFade = 0;
    duckEnvelope = 0.0f;
    duckGain = 1.0f; // nothing heard yet, so nothing ducked
    focusedDucker.reset();
    deEsser.reset();
    inputDrive.reset();
    inputEcho.reset();
    firstBlock = true;

    std::fill (dryLines.begin(), dryLines.end(), 0.0f);
    dryWrite = 0;
    dryTap = current != nullptr ? current->latency() : 0;
    dryFade = 0;

    restart();

    // A cleared room has nothing to hold; the next block re-freezes if asked.
    livingTail.setFrozen (false, crossover);
    frozen = false;
    convInputGain = tailInputGain = 1.0f;
    convPosition = 1.0f;
    tailPosition = 0.0f;
    livingGain = current != nullptr ? current->livingLevel() : 0.0f;
    tailDelaySamples = static_cast<float> (livingTail.inputDelaySeconds() * sampleRate + static_cast<double> (dryTap));

    if (tailDesignPending && current != nullptr)
        livingTail.setDesign (current->livingTail());

    tailDesignPending = false;
}

void ConvolutionReverb::restart() noexcept
{
    if (current != nullptr)
        current->reset();

    // Kernels on their way out have nothing left to ring, and one that made the trouble
    // would only make it again.
    retire (ringing);
    retire (fading);
    ringing = fading = nullptr;
    ringRemaining = fadeRemaining = 0;
    handRemaining = 0;
    toneSettled = false;

    livingTail.reset();
    speakerTrim.reset();
    equaliser.reset();
    cloud.reset();

    for (auto* bank : { &lowCut, &highCut, &lowShelf, &highShelf, &spreadHighPass })
        for (auto& f : *bank)
            f.reset();
}

void ConvolutionReverb::submit (std::unique_ptr<ReverbKernel> kernel)
{
    delete incoming.exchange (kernel.release(), std::memory_order_acq_rel);
}

std::unique_ptr<ReverbKernel> ConvolutionReverb::takeRetired() noexcept
{
    const auto read = retiredRead.load (std::memory_order_relaxed);

    if (read == retiredWrite.load (std::memory_order_acquire))
        return nullptr;

    auto* k = retired[read % retiredCapacity].exchange (nullptr, std::memory_order_relaxed);
    retiredRead.store (read + 1, std::memory_order_release);
    return std::unique_ptr<ReverbKernel> (k);
}

void ConvolutionReverb::flushDeferred() noexcept
{
    for (auto*& waiting : deferred)
    {
        if (waiting == nullptr)
            continue;

        const auto write = retiredWrite.load (std::memory_order_relaxed);

        if (write - retiredRead.load (std::memory_order_acquire) >= retiredCapacity)
            break;

        retired[write % retiredCapacity].store (waiting, std::memory_order_relaxed);
        retiredWrite.store (write + 1, std::memory_order_release);
        waiting = nullptr;
    }
}

void ConvolutionReverb::retire (ReverbKernel* kernel) noexcept
{
    if (kernel == nullptr)
        return;

    // Flush anything deferred first so the order is kept.
    flushDeferred();

    const auto write = retiredWrite.load (std::memory_order_relaxed);

    if (write - retiredRead.load (std::memory_order_acquire) < retiredCapacity)
    {
        retired[write % retiredCapacity].store (kernel, std::memory_order_relaxed);
        retiredWrite.store (write + 1, std::memory_order_release);
        return;
    }

    // Queue full (the builder has stalled): park it and try again next time.
    for (auto*& waiting : deferred)
    {
        if (waiting == nullptr)
        {
            waiting = kernel;
            return;
        }
    }

    // Nowhere to put it. installIncoming() holds new kernels back before this
    // can happen; should it ever, leaking is better than freeing on the audio thread.
}

void ConvolutionReverb::installIncoming() noexcept
{
    // Kernels parked while the queue was full go back as soon as there is room,
    // not only when the next one retires.
    flushDeferred();

    if (incoming.load (std::memory_order_relaxed) == nullptr)
        return;

    // A kernel arriving during a handover waits for it to end, 40 ms at most:
    // taking over then would cut off the input the outgoing kernel still hears
    // and drop the kernel fading out part way through its fade, both clicks.
    if (handRemaining > 0 || fading != nullptr)
        return;

    // It waits too while the retired queue and its overflow couldn't take every
    // kernel still to come back (the builder isn't freeing them), so none is lost.
    std::size_t owed = retiredWrite.load (std::memory_order_relaxed) - retiredRead.load (std::memory_order_acquire);

    for (const auto* waiting : deferred)
        owed += waiting != nullptr ? 1 : 0;

    owed += (ringing != nullptr ? 1 : 0) + 1; // the ringing kernel, and the current one or this

    if (owed > retiredCapacity + deferred.size())
        return;

    auto* fresh = incoming.exchange (nullptr, std::memory_order_acq_rel);

    if (fresh == nullptr)
        return;

    if (fresh->sampleRate() != sampleRate || fresh->numOutputs() != numOut)
    {
        retire (fresh);
        return;
    }

    if (firstBlock)
    {
        // Straight after prepare() or reset() nothing rings in the old kernel, so the new
        // one plays alone at once. A handover would pass the first 40 ms of input through
        // the old room, to ring for its whole length, so what a bounce starts with would
        // depend on the room played before it.
        retire (current);
    }
    else
    {
        // The kernel that was ringing out gives way with a short fade.
        if (ringing != nullptr)
        {
            retire (fading);
            fading = ringing;
            fadeRemaining = fadeLength;
        }

        // The new kernel takes the input over gradually (see runKernels()).
        ringing = current;
        handRemaining = ringing != nullptr ? fadeLength : 0;
        // Its output runs a latency behind its input, so it rings that much longer.
        ringRemaining = ringing != nullptr ? ringing->length() + ringing->latency() + handRemaining : 0;
    }

    current = fresh;

    // The living tail follows the new room at once, gliding to its new line
    // lengths. While it is holding a freeze it keeps the old room until the
    // freeze has faded.
    if (tailAudible())
        tailDesignPending = true;
    else
        livingTail.setDesign (current->livingTail());

    ready.store (true, std::memory_order_relaxed);
}

void ConvolutionReverb::settleTone (const ReverbControls& c) noexcept
{
    lowCutNow = c.lowCutHz;
    highCutNow = c.highCutHz;
    brightnessNow = c.brightnessDb;
    lowCutHeard = c.lowCutHz > 20.5f ? 1.0f : 0.0f;
    highCutHeard = c.highCutHz < 19999.0f ? 1.0f : 0.0f;
    monoHeard = c.monoBelowHz > 0.0f ? 1.0f : 0.0f;
    brightnessOn = std::abs (c.brightnessDb) > 0.01f;
    widthNow = std::clamp (c.widthPercent, 0.0f, 200.0f) / 100.0f;

    if (c.monoBelowHz > 0.0f)
        monoBelowNow = c.monoBelowHz;

    designTone (true, true, true, 0);
}

void ConvolutionReverb::glideTone (const ReverbControls& c) noexcept
{
    const auto lowCutOn = c.lowCutHz > 20.5f;
    const auto highCutOn = c.highCutHz < 19999.0f;
    const auto monoOn = c.monoBelowHz > 0.0f;
    const auto brightOn = std::abs (c.brightnessDb) > 0.01f;

    // A filter coming into use starts from silence, at its new setting, and
    // fades in. One going out of use fades out, then stops.
    const auto wake = [] (float heard, bool on, auto& bank)
    {
        if (on && heard <= 0.0f)
            for (auto& f : bank)
                f.reset();

        return on && heard <= 0.0f;
    };

    // A filter waking is silent, so it takes its new setting at once, designed
    // here: the glide below sees it already where it is going and leaves it be.
    const auto design = [] (auto& bank, const Svf::Coefficients& to)
    {
        for (auto& f : bank)
            f.glideTo (to, 0);
    };

    if (wake (lowCutHeard, lowCutOn, lowCut))
    {
        lowCutNow = c.lowCutHz;
        design (lowCut, Svf::highPass (sampleRate, lowCutNow));
    }

    if (wake (highCutHeard, highCutOn, highCut))
    {
        highCutNow = c.highCutHz;
        design (highCut, Svf::lowPass (sampleRate, highCutNow));
    }

    if (wake (monoHeard, monoOn, spreadHighPass))
    {
        monoBelowNow = c.monoBelowHz;
        design (spreadHighPass, Svf::highPass (sampleRate, monoBelowNow));
    }

    // The shelves are silent at 0 dB, so they need no fade: they glide from there.
    if (brightOn && ! brightnessOn)
    {
        for (auto* bank : { &lowShelf, &highShelf })
            for (auto& f : *bank)
                f.reset();
    }

    const auto fade = [this] (float heard, bool on)
    {
        return on ? std::min (1.0f, heard + toneFade) : std::max (0.0f, heard - toneFade);
    };

    lowCutHeard = fade (lowCutHeard, lowCutOn);
    highCutHeard = fade (highCutHeard, highCutOn);
    monoHeard = fade (monoHeard, monoOn);

    const auto cuts = lowCutNow != c.lowCutHz || highCutNow != c.highCutHz;
    const auto shelves = brightnessNow != c.brightnessDb;
    const auto mono = monoOn && monoBelowNow != c.monoBelowHz;

    lowCutNow = glide::towardsRatio (lowCutNow, std::max (c.lowCutHz, 1.0f), toneCoef);
    highCutNow = glide::towardsRatio (highCutNow, std::max (c.highCutHz, 1.0f), toneCoef);
    brightnessNow = glide::towards (brightnessNow, c.brightnessDb, toneCoef);

    if (monoOn)
        monoBelowNow = glide::towardsRatio (monoBelowNow, c.monoBelowHz, toneCoef);

    brightnessOn = brightOn || std::abs (brightnessNow) > 0.01f;
    designTone (cuts, shelves, mono, glide::block);
}

void ConvolutionReverb::designTone (bool cuts, bool shelves, bool mono, std::size_t ramp) noexcept
{
    if (cuts)
    {
        const auto lc = Svf::highPass (sampleRate, lowCutNow);
        const auto hc = Svf::lowPass (sampleRate, highCutNow);

        for (std::size_t ch = 0; ch < maxChannels; ++ch)
        {
            lowCut[ch].glideTo (lc, ramp);
            highCut[ch].glideTo (hc, ramp);
        }
    }

    if (shelves)
    {
        const auto ls = Svf::lowShelf (sampleRate, 250.0, -0.5 * brightnessNow);
        const auto hs = Svf::highShelf (sampleRate, 2500.0, 0.5 * brightnessNow);

        for (std::size_t ch = 0; ch < maxChannels; ++ch)
        {
            lowShelf[ch].glideTo (ls, ramp);
            highShelf[ch].glideTo (hs, ramp);
        }
    }

    if (mono)
    {
        const auto spread = Svf::highPass (sampleRate, monoBelowNow);

        for (auto& f : spreadHighPass)
            f.glideTo (spread, ramp);
    }
}

void ConvolutionReverb::updateFreeze (const ReverbControls& c) noexcept
{
    const auto xover = std::clamp (c.crossoverHz, 20.0f, 20000.0f);

    if (c.freeze != frozen)
    {
        frozen = c.freeze;
        crossover = xover;
        livingTail.setFrozen (frozen, crossover);
        releaseStep = static_cast<float> (1.0 / (static_cast<double> (livingTail.releaseSeconds()) * sampleRate));
    }
    else if (frozen && differs (xover, crossover))
    {
        crossover = xover;
        livingTail.setFrozen (true, crossover);
    }
    else
    {
        crossover = xover;
    }
}

void ConvolutionReverb::runKernels (std::size_t n, const float* early, const float* late) noexcept
{
    // A new kernel takes the input over during a short fade, the one it replaced
    // hearing less and less of it, so that a change of room never clicks however
    // different the two rooms are, and the old room still rings out.
    const auto* ringInL = zeros.data();
    const auto* ringInR = zeros.data();

    if (handRemaining > 0 && ringing != nullptr)
    {
        const auto step = 1.0f / static_cast<float> (std::max<std::size_t> (fadeLength, 1));

        for (std::size_t i = 0; i < n; ++i)
        {
            const auto g = static_cast<float> (handRemaining > i ? handRemaining - i : 0) * step;
            handInL[i] = wetInL[i] * g;
            handInR[i] = wetInR[i] * g;
            wetInL[i] -= handInL[i];
            wetInR[i] -= handInR[i];
        }

        ringInL = handInL.data();
        ringInR = handInR.data();
        handRemaining = handRemaining > n ? handRemaining - n : 0;
    }

    if (current != nullptr)
        current->process (wetInL.data(), wetInR.data(), wetPtr.data(), scratchPtr.data(), n, early, late);
    else
        for (std::size_t k = 0; k < numOut; ++k)
            std::fill_n (wetPtr[k], n, 0.0f);

    // The previous kernel keeps sounding its tail, taking no new input once the handover is over.
    if (ringing != nullptr)
    {
        ringing->process (ringInL, ringInR, tmpPtr.data(), scratchPtr.data(), n, early, late);

        for (std::size_t k = 0; k < numOut; ++k)
            for (std::size_t i = 0; i < n; ++i)
                wetPtr[k][i] += tmpPtr[k][i];

        ringRemaining = ringRemaining > n ? ringRemaining - n : 0;

        if (ringRemaining == 0)
        {
            retire (ringing);
            ringing = nullptr;
        }
    }

    if (fading != nullptr)
    {
        fading->process (zeros.data(), zeros.data(), tmpPtr.data(), scratchPtr.data(), n, early, late);

        const auto step = 1.0f / static_cast<float> (std::max<std::size_t> (fadeLength, 1));

        for (std::size_t k = 0; k < numOut; ++k)
        {
            for (std::size_t i = 0; i < n; ++i)
            {
                const auto g = static_cast<float> (fadeRemaining > i ? fadeRemaining - i : 0) * step;
                wetPtr[k][i] += tmpPtr[k][i] * g;
            }
        }

        fadeRemaining = fadeRemaining > n ? fadeRemaining - n : 0;

        if (fadeRemaining == 0)
        {
            retire (fading);
            fading = nullptr;
        }
    }
}

void ConvolutionReverb::duckFocused (const ReverbControls& asked, std::size_t offset, std::size_t n, float depthDb) noexcept
{
    const float* sideA = nullptr;
    const float* sideB = nullptr;

    if (asked.duckingKey != nullptr)
    {
        const auto both = asked.duckingKeySides[0] != nullptr && asked.duckingKeySides[1] != nullptr;
        sideA = (both ? asked.duckingKeySides[0] : asked.duckingKey) + offset;
        sideB = both ? asked.duckingKeySides[1] + offset : nullptr;
    }
    else if (depthDb > 0.0f)
    {
        // Every other input on each side, so that left and right are heard apart.
        for (std::size_t side = 0; side < 2; ++side)
        {
            auto* sum = tmpPtr[4 + side];
            std::fill_n (sum, n, 0.0f);

            for (std::size_t in = side; in < numIn; in += 2)
                for (std::size_t i = 0; i < n; ++i)
                    sum[i] += dry[in * chunkSize + i];
        }

        sideA = tmpPtr[4];
        sideB = numIn > 1 ? tmpPtr[5] : nullptr;
    }

    focusedDucker.process (tmpPtr[3], sideA, sideB, depthDb, wetPtr.data(), wetOutput, numOut, n);
}

void ConvolutionReverb::delayDry (std::size_t wanted, std::size_t n) noexcept
{
    // Every input is written to its line, so a new delay always has history.
    if (wanted != dryTap && dryFade == 0)
    {
        dryFrom = dryTap;
        dryTap = wanted;
        dryFade = dryFadeLength;
    }

    const auto lineLength = dryMask + 1;
    constexpr auto quarter = static_cast<float> (std::numbers::pi / 2.0);
    const auto step = 1.0f / static_cast<float> (std::max<std::size_t> (dryFadeLength, 1));

    for (std::size_t in = 0; in < numIn; ++in)
    {
        auto* line = dryLines.data() + in * lineLength;
        auto* x = dry.data() + in * chunkSize;
        auto w = dryWrite;
        auto fade = dryFade;

        for (std::size_t i = 0; i < n; ++i)
        {
            line[w] = x[i];
            const auto now = line[(w - dryTap) & dryMask];

            if (fade > 0)
            {
                const auto g = static_cast<float> (dryFadeLength - fade) * step;
                x[i] = line[(w - dryFrom) & dryMask] * std::cos (g * quarter) + now * std::sin (g * quarter);
                --fade;
            }
            else
            {
                x[i] = now;
            }

            w = (w + 1) & dryMask;
        }
    }

    dryWrite = (dryWrite + n) & dryMask;
    dryFade = dryFade > n ? dryFade - n : 0;
}

void ConvolutionReverb::process (float* left, float* right, std::size_t numSamples, const ReverbControls& c) noexcept DRENCHED_NONBLOCKING
{
    if (right != left)
    {
        float* channels[] { left, right };
        process (channels, 2, numSamples, c);
        return;
    }

    // Mono: the same signal on both inputs, and only the left output kept.
    for (std::size_t offset = 0; offset < numSamples; offset += chunkSize)
    {
        const auto n = std::min (chunkSize, numSamples - offset);
        std::copy_n (left + offset, n, monoCopy.data());
        float* channels[] { left + offset, monoCopy.data() };
        auto part = c;
        part.duckingKey = c.duckingKey != nullptr ? c.duckingKey + offset : nullptr;

        for (auto& side : part.duckingKeySides)
            side = side != nullptr ? side + offset : nullptr;

        process (channels, 2, n, part);
    }
}

const ReverbControls& ConvolutionReverb::finiteControls (const ReverbControls& asked) noexcept
{
    // A value that isn't a number (from a host, or worked out from one) would silence the
    // reverberation until it was started again; the last value that was a number plays on.
    auto& kept = lastFinite;
    const auto keep = [] (float wanted, float& last) noexcept
    {
        if (std::isfinite (wanted))
            last = wanted;
    };

    keep (asked.mix, kept.mix);
    keep (asked.wetLevel, kept.wetLevel);
    keep (asked.earlyLevel, kept.earlyLevel);
    keep (asked.lateLevel, kept.lateLevel);
    keep (asked.predelayMs, kept.predelayMs);
    keep (asked.brightnessDb, kept.brightnessDb);
    keep (asked.lowCutHz, kept.lowCutHz);
    keep (asked.highCutHz, kept.highCutHz);
    keep (asked.widthPercent, kept.widthPercent);
    keep (asked.cloudPercent, kept.cloudPercent);
    keep (asked.monoBelowHz, kept.monoBelowHz);
    keep (asked.ducking, kept.ducking);
    keep (asked.duckingReturnMs, kept.duckingReturnMs);
    keep (asked.duckingFocus, kept.duckingFocus);
    keep (asked.deEss, kept.deEss);
    keep (asked.drive, kept.drive);
    keep (asked.echo, kept.echo);
    keep (asked.echoMs, kept.echoMs);
    keep (asked.outputGain, kept.outputGain);
    kept.freeze = asked.freeze;
    keep (asked.crossoverHz, kept.crossoverHz);
    keep (asked.movement, kept.movement);
    keep (asked.movementRateHz, kept.movementRateHz);
    keep (asked.shimmer, kept.shimmer);
    keep (asked.shimmerSemitones, kept.shimmerSemitones);

    for (std::size_t band = 0; band < kept.eq.size(); ++band)
    {
        keep (asked.eq[band].frequencyHz, kept.eq[band].frequencyHz);
        keep (asked.eq[band].gainDb, kept.eq[band].gainDb);
        keep (asked.eq[band].q, kept.eq[band].q);
        kept.eq[band].shape = asked.eq[band].shape;
    }

    // Only a real band is a solo: anything else would mute the dry and solo nothing.
    kept.soloBand = asked.soloBand >= 0 && asked.soloBand < static_cast<int> (WetEqualiser::numBands)
                        ? asked.soloBand : WetEqualiser::noSolo;
    kept.wetOnly = asked.wetOnly;

    for (std::size_t k = 0; k < maxChannels; ++k)
    {
        keep (asked.speakerLevelDb[k], kept.speakerLevelDb[k]);
        keep (asked.speakerDelayMs[k], kept.speakerDelayMs[k]);
    }

    return kept;
}

void ConvolutionReverb::process (float* const* channels, std::size_t numChannels, std::size_t numSamples,
                                 const ReverbControls& controls) noexcept DRENCHED_NONBLOCKING
{
    if (numChannels < std::max (numIn, numOut))
        return;

    const auto& c = finiteControls (controls);

    installIncoming();
    equaliser.setBands (c.eq);
    equaliser.setSolo (c.soloBand);
    updateFreeze (c);

    auto mix = equalPowerMix (c.mix);

    // Soloing an EQ band, or the whole reverberation, listens to it without the dry
    // sound, and loud enough to hear however dry the mix was set.
    if (c.soloBand != WetEqualiser::noSolo || c.wetOnly)
    {
        mix.dry = 0.0f;
        mix.wet = std::max (mix.wet, equalPowerMix (0.5f).wet);
    }

    // A morph hands the room over to another reverb by fading this one's wet part, gliding
    // with the mix so it never clicks.
    mix.wet *= std::clamp (c.wetLevel, 0.0f, 1.0f);
    const auto earlyLevel = std::clamp (c.earlyLevel, 0.0f, 1.0f), lateLevel = std::clamp (c.lateLevel, 0.0f, 1.0f);
    const auto targetDelay = static_cast<float> (std::clamp (static_cast<double> (c.predelayMs) * 0.001, 0.0, maxPredelaySeconds) * sampleRate);
    const auto width = std::clamp (c.widthPercent, 0.0f, 200.0f) / 100.0f;
    // Some of the ducking may be only where the sound it follows is; the rest is of everything.
    const auto duckFocus = std::clamp (c.duckingFocus, 0.0f, 1.0f);
    const auto wholeDepthDb = 24.0f * std::clamp (c.ducking, 0.0f, 1.0f);
    const auto duckDepthDb = wholeDepthDb * (1.0f - duckFocus);

    if (const auto returnMs = std::clamp (c.duckingReturnMs, 50.0f, 2000.0f); returnMs < releaseMs || returnMs > releaseMs)
    {
        releaseMs = returnMs;
        releaseCoef = onePole (sampleRate, static_cast<double> (returnMs) * 0.001);
    }

    focusedDucker.setBallistics (attackCoef, releaseCoef);

    if (firstBlock)
    {
        dryGain = mix.dry;
        wetGain = mix.wet;
        earlyGain = earlyLevel;
        lateGain = lateLevel;
        outGain = c.outputGain;
        delaySamples = targetDelay;
        dryTap = current != nullptr ? current->latency() : 0;
        tailDelaySamples = static_cast<float> (livingTail.inputDelaySeconds() * sampleRate + static_cast<double> (dryTap));
        tailFade = 0;
        firstBlock = false;
    }

    // Straight to the wet tone asked for, at the start and after a restart().
    if (! toneSettled)
    {
        settleTone (c);
        toneSettled = true;
    }

    for (std::size_t offset = 0; offset < numSamples; offset += chunkSize)
    {
        const auto n = std::min (chunkSize, numSamples - offset);

        std::array<const float*, maxChannels> heard {};

        // Input that isn't a number (a broken plug-in earlier in the chain)
        // is heard as silence; one NaN would otherwise ring for ever.
        for (std::size_t i = 0; i < numIn; ++i)
        {
            const auto* in = channels[i] + offset;
            auto* d = dry.data() + i * chunkSize;

            for (std::size_t s = 0; s < n; ++s)
                d[s] = std::isfinite (in[s]) ? in[s] : 0.0f;

            heard[i] = d;
        }

        // Where the sound is panned, for Cloud size; a frozen room stays put.
        cloud.listen (heard.data(), numIn, n, frozen);

        // The stage sources, through the pre-delay, with the delay time
        // gliding so moving it never clicks. A big move crossfades to the new
        // time instead, as gliding that far would sweep the pitch. The living
        // tail reads the same lines a little further back, and later still by
        // the kernel's latency so it stays in time with the convolution.
        const auto kernelLatency = current != nullptr ? current->latency() : dryTap;
        const auto targetTailDelay = static_cast<float> (livingTail.inputDelaySeconds() * sampleRate + static_cast<double> (kernelLatency));

        if (delayFade == 0 && std::abs (targetDelay - delaySamples) > delayJump)
        {
            delayFrom = delaySamples;
            delaySamples = targetDelay;
            delayFade = delayFadeLength;
        }

        // A new room (or Low CPU) can move the tail's wait by a hundred milliseconds; gliding
        // that far would play its input backwards, so it crossfades too.
        if (tailFade == 0 && std::abs (targetTailDelay - tailDelaySamples) > delayJump)
        {
            tailFrom = delaySamples + tailDelaySamples;
            tailDelaySamples = targetTailDelay;
            tailFade = delayFadeLength;
        }

        const auto read = [this] (const std::vector<float>& line, float delay) noexcept
        {
            const auto whole = static_cast<std::size_t> (delay);
            const auto frac = delay - static_cast<float> (whole);
            const auto a = (delayWrite - whole) & delayMask;
            const auto b = (a - 1) & delayMask;
            return line[a] + frac * (line[b] - line[a]);
        };

        for (std::size_t s = 0; s < n; ++s)
        {
            float l = 0.0f, r = 0.0f;

            for (std::size_t i = 0; i < numIn; ++i)
            {
                const auto x = dry[i * chunkSize + s];
                l += toLeftSource[i] * x;
                r += toRightSource[i] * x;
            }

            wetInL[s] = l;
            wetInR[s] = r;
        }

        deEsser.process (wetInL.data(), wetInR.data(), c.deEss, n);
        inputDrive.process (wetInL.data(), wetInR.data(), c.drive, n);
        inputEcho.process (wetInL.data(), wetInR.data(), c.echo, c.echoMs, n);

        for (std::size_t s = 0; s < n; ++s)
        {
            delayL[delayWrite] = wetInL[s];
            delayR[delayWrite] = wetInR[s];

            delaySamples = targetDelay + delayCoef * (delaySamples - targetDelay);
            wetInL[s] = read (delayL, delaySamples);
            wetInR[s] = read (delayR, delaySamples);

            tailDelaySamples = targetTailDelay + delayCoef * (tailDelaySamples - targetTailDelay);
            const auto tailTotal = delaySamples + tailDelaySamples;
            tailInL[s] = read (delayL, tailTotal);
            tailInR[s] = read (delayR, tailTotal);

            if (delayFade > 0)
            {
                constexpr auto quarter = static_cast<float> (std::numbers::pi / 2.0);
                const auto g = static_cast<float> (delayFadeLength - delayFade) / static_cast<float> (delayFadeLength) * quarter;
                const auto from = std::cos (g), to = std::sin (g);
                wetInL[s] = read (delayL, delayFrom) * from + wetInL[s] * to;
                wetInR[s] = read (delayR, delayFrom) * from + wetInR[s] * to;
                tailInL[s] = read (delayL, delayFrom + tailDelaySamples) * from + tailInL[s] * to;
                tailInR[s] = read (delayR, delayFrom + tailDelaySamples) * from + tailInR[s] * to;
                --delayFade;
            }

            if (tailFade > 0)
            {
                constexpr auto quarter = static_cast<float> (std::numbers::pi / 2.0);
                const auto g = static_cast<float> (delayFadeLength - tailFade) / static_cast<float> (delayFadeLength) * quarter;
                const auto from = std::cos (g), to = std::sin (g);
                tailInL[s] = read (delayL, tailFrom) * from + tailInL[s] * to;
                tailInR[s] = read (delayR, tailFrom) * from + tailInR[s] * to;
                --tailFade;
            }

            delayWrite = (delayWrite + 1) & delayMask;
        }

        // While frozen, new sound reaches neither the convolution nor the
        // tail. Unless the tail is part of the sound, it starts following
        // the input again only once a released freeze has faded out.
        const auto livingTarget = current != nullptr ? current->livingLevel() : 0.0f;
        const auto convInputTarget = frozen ? 0.0f : 1.0f;
        const auto tailInputTarget = frozen || (tailPosition > 0.0f && livingTarget == 0.0f) ? 0.0f : 1.0f;

        for (std::size_t i = 0; i < n; ++i)
        {
            convInputGain = convInputTarget + inputCoef * (convInputGain - convInputTarget);
            tailInputGain = tailInputTarget + inputCoef * (tailInputGain - tailInputTarget);
            tailInL[i] *= tailInputGain;
            tailInR[i] *= tailInputGain;
            wetInL[i] *= convInputGain;
            wetInR[i] *= convInputGain;
        }

        // Both parts whole, as they are but for a morph of the tail alone, cost nothing.
        const auto parted = differs (earlyGain, 1.0f) || differs (lateGain, 1.0f) || differs (earlyLevel, 1.0f) || differs (lateLevel, 1.0f);

        for (std::size_t i = 0; parted && i < n; ++i)
        {
            earlyGains[i] = earlyGain = earlyLevel + gainCoef * (earlyGain - earlyLevel);
            lateGains[i] = lateGain = lateLevel + gainCoef * (lateGain - lateLevel);
        }

        if (! parted)
            earlyGain = lateGain = 1.0f;

        runKernels (n, parted ? earlyGains.data() : nullptr, parted ? lateGains.data() : nullptr);
        livingTail.setMovement (c.movement, c.movementRateHz);
        livingTail.setShimmer (c.shimmer, c.shimmerSemitones);
        livingTail.process (tailInL.data(), tailInR.data(), tailPtr.data(), numOut, tailScale, n);

        if (ambisonicOut)
            for (std::size_t k = 0; k < numOut; ++k)
                for (std::size_t i = 0; i < n; ++i)
                    tailPtr[k][i] *= tailGain[k];

        if (parted)
            for (std::size_t k = 0; k < numOut; ++k)
                for (std::size_t i = 0; i < n; ++i)
                    tailPtr[k][i] *= lateGains[i];

        // Crossfade between the convolution and the living tail. Out of a
        // freeze the tail still plays at the kernel's living level.
        if (frozen || tailPosition > 0.0f || convPosition < 1.0f || livingGain > 0.0f || livingTarget > 0.0f)
        {
            const auto convTarget = frozen ? 0.0f : 1.0f;
            const auto tailTarget = frozen ? 1.0f : 0.0f;
            const auto convStep = frozen ? freezeStep : returnStep;
            const auto tailStep = frozen ? freezeStep : releaseStep;
            constexpr auto quarter = static_cast<float> (std::numbers::pi / 2.0);
            const auto startConv = convPosition, startTail = tailPosition, startLiving = livingGain;

            for (std::size_t k = 0; k < numOut; ++k)
            {
                auto cp = startConv, tp = startTail, lg = startLiving;

                for (std::size_t i = 0; i < n; ++i)
                {
                    cp = cp < convTarget ? std::min (convTarget, cp + convStep) : std::max (convTarget, cp - convStep);
                    tp = tp < tailTarget ? std::min (tailTarget, tp + tailStep) : std::max (tailTarget, tp - tailStep);
                    lg = lg < livingTarget ? std::min (livingTarget, lg + livingStep) : std::max (livingTarget, lg - livingStep);
                    const auto held = std::sin (tp * quarter);
                    const auto tailWeight = lg > 0.0f ? 1.0f - (1.0f - held) * (1.0f - lg) : held;
                    wetPtr[k][i] = wetPtr[k][i] * std::sin (cp * quarter) + tailPtr[k][i] * tailWeight;
                }

                if (k + 1 == numOut)
                {
                    convPosition = cp;
                    tailPosition = tp;
                    livingGain = lg;
                }
            }

            if (! tailAudible() && tailDesignPending && current != nullptr)
            {
                livingTail.setDesign (current->livingTail());
                tailDesignPending = false;
            }
        }

        // Wet tone, width and mono bass, in short steps so that the settings
        // glide; the LFE channel carries no reverberation.
        for (std::size_t from = 0; from < n; from += glide::block)
        {
            const auto m = std::min (glide::block, n - from);
            const auto lowCutFrom = lowCutHeard, highCutFrom = highCutHeard, monoFrom = monoHeard;
            glideTone (c);
            equaliser.advance();

            for (std::size_t k = 0; k < numOut; ++k)
            {
                auto* w = wetPtr[k] + from;

                if (! wetOutput[k])
                {
                    std::fill_n (w, m, 0.0f);
                    continue;
                }

                runFading (lowCut[k], w, m, lowCutFrom, lowCutHeard);
                runFading (highCut[k], w, m, highCutFrom, highCutHeard);

                if (brightnessOn)
                {
                    lowShelf[k].process (w, m);
                    highShelf[k].process (w, m);
                }

                equaliser.process (k, w, m);
            }

            // On an Ambisonic output W is the middle and Y, Z and X its spread: they
            // are scaled (and high-passed) as each speaker's difference is below.
            if (ambisonicOut)
            {
                const auto monoStep = (monoHeard - monoFrom) / static_cast<float> (m);
                const auto monoRunning = monoFrom > 0.0f || monoHeard > 0.0f;
                const auto monoFull = monoFrom >= 1.0f && monoHeard >= 1.0f;

                for (std::size_t i = from; i < from + m; ++i)
                {
                    widthNow = width + gainCoef * (widthNow - width);

                    if (std::abs (widthNow - width) < 1.0e-6f)
                        widthNow = width;

                    const auto monoShare = monoFrom + monoStep * static_cast<float> (i - from + 1);

                    for (std::size_t k = 0; k < numOut; ++k)
                    {
                        if (! wetOutput[k] || outputLayout[k].ambisonic == 0)
                            continue;

                        auto spread = wetPtr[k][i];

                        if (monoFull)
                            spread = spreadHighPass[k].processSample (spread);
                        else if (monoRunning)
                            spread += monoShare * (spreadHighPass[k].processSample (spread) - spread);

                        wetPtr[k][i] = spread * widthNow;
                    }
                }
            }
            // Each speaker's difference from the mean of all of them is scaled
            // (and high-passed). In stereo this is mid/side.
            else if (numWet > 1)
            {
                const auto inverse = 1.0f / static_cast<float> (numWet);
                const auto monoStep = (monoHeard - monoFrom) / static_cast<float> (m);
                const auto monoRunning = monoFrom > 0.0f || monoHeard > 0.0f;
                const auto monoFull = monoFrom >= 1.0f && monoHeard >= 1.0f;

                for (std::size_t i = from; i < from + m; ++i)
                {
                    widthNow = width + gainCoef * (widthNow - width);

                    if (std::abs (widthNow - width) < 1.0e-6f)
                        widthNow = width;

                    float mean = 0.0f;

                    for (std::size_t k = 0; k < numOut; ++k)
                        mean += wetOutput[k] ? wetPtr[k][i] : 0.0f;

                    mean *= inverse;
                    const auto monoShare = monoFrom + monoStep * static_cast<float> (i - from + 1);

                    for (std::size_t k = 0; k < numOut; ++k)
                    {
                        if (! wetOutput[k])
                            continue;

                        auto spread = wetPtr[k][i] - mean;

                        if (monoFull)
                            spread = spreadHighPass[k].processSample (spread);
                        else if (monoRunning)
                            spread += monoShare * (spreadHighPass[k].processSample (spread) - spread);

                        wetPtr[k][i] = mean + spread * widthNow;
                    }
                }
            }
        }

        cloud.process (wetPtr.data(), numOut, n, c.cloudPercent);
        // Level and delay per speaker would bend an Ambisonic sound field, so they are
        // only for speakers.
        if (! ambisonicOut)
            speakerTrim.process (wetPtr.data(), numOut, n, c.speakerLevelDb.data(), c.speakerDelayMs.data());

        // A last safety net: should the reverberation ever stop making numbers,
        // this chunk's wet sound is dropped and the reverb starts again from
        // silence, so the dry sound carries on and the room comes back.
        {
            bool broken = false;

            for (std::size_t k = 0; k < numOut; ++k)
                for (std::size_t i = 0; i < n; ++i)
                    broken |= ! std::isfinite (wetPtr[k][i]);

            if (broken)
            {
                for (std::size_t k = 0; k < numOut; ++k)
                    std::fill_n (wetPtr[k], n, 0.0f);

                restart();
                recovered.fetch_add (1, std::memory_order_relaxed);
            }
        }

        {
            std::array<const float*, maxChannels> wetChannels {};
            std::size_t numWet = 0;

            for (std::size_t k = 0; k < numOut; ++k)
                if (wetOutput[k])
                    wetChannels[numWet++] = wetPtr[k];

            wetTap.push (wetChannels.data(), numWet, n);
        }

        // Ducking follows the dry level, or the key's; then the mix and output gain, with
        // the per-sample gains kept in tmp for every output to share.
        auto* dryGains = tmpPtr[0];
        auto* wetGains = tmpPtr[1];
        auto* outGains = tmpPtr[2];
        auto* levels = tmpPtr[3];

        for (std::size_t i = 0; i < n; ++i)
        {
            float level = 0.0f;

            if (controls.duckingKey != nullptr)
            {
                // Nothing that isn't a sensible level (or a number) may stay in the envelope.
                const auto key = std::abs (controls.duckingKey[offset + i]);
                level = key < 1.0e6f ? key : 0.0f;
            }
            else
            {
                for (std::size_t in = 0; in < numIn; ++in)
                    level = std::max (level, std::abs (dry[in * chunkSize + i]));
            }

            levels[i] = level;
            const auto coef = level > duckEnvelope ? attackCoef : releaseCoef;
            duckEnvelope = level + coef * (duckEnvelope - level);

            auto duckTarget = 1.0f;

            if (duckDepthDb > 0.0f)
            {
                const auto amount = FocusedDucker::amountFor (duckEnvelope);
                duckTarget = std::pow (10.0f, -duckDepthDb * amount / 20.0f);
            }

            dryGain = mix.dry + gainCoef * (dryGain - mix.dry);
            wetGain = mix.wet + gainCoef * (wetGain - mix.wet);
            outGain = c.outputGain + gainCoef * (outGain - c.outputGain);
            duckGain = duckTarget + gainCoef * (duckGain - duckTarget);

            dryGains[i] = dryGain * outGain;
            wetGains[i] = wetGain * duckGain * outGain;
            outGains[i] = outGain;
        }

        duckFocused (controls, offset, n, wholeDepthDb * duckFocus);
        delayDry (kernelLatency, n);

        for (std::size_t k = 0; k < numOut; ++k)
        {
            auto* out = channels[k] + offset;

            for (std::size_t i = 0; i < n; ++i)
            {
                float d = 0.0f;

                for (std::size_t in = 0; in < numIn; ++in)
                    d += dryRouting[k][in] * dry[in * chunkSize + i];

                out[i] = d * dryGains[i] + wetPtr[k][i] * wetGains[i];
            }
        }
    }

    if (std::abs (duckEnvelope) < 1.0e-20f)
        duckEnvelope = 0.0f;

    // After the input stops the output goes on for the pre-delay heard (the old one, while
    // fading from it), then the longer of the response with the kernel's latency and the
    // living tail (its wait for the input, then its ring), then the longest speaker delay.
    const auto heardDelay = std::max ({ delaySamples, targetDelay, delayFade > 0 ? delayFrom : 0.0f });
    const auto speakerDelay = std::clamp (*std::max_element (c.speakerDelayMs.begin(), c.speakerDelayMs.end()), 0.0f, SpeakerTrim::maxDelayMs);
    auto wetSeconds = 0.0;

    if (current != nullptr)
    {
        wetSeconds = static_cast<double> (current->length() + current->latency()) / sampleRate;

        if (current->livingLevel() > 0.0f || tailAudible())
        {
            const auto wait = std::max (tailDelaySamples, tailFade > 0 ? tailFrom - delaySamples : 0.0f);
            wetSeconds = std::max ({ wetSeconds, static_cast<double> (wait) / sampleRate + current->livingRingSeconds(),
                                     tailPosition > 0.0f ? static_cast<double> (livingTail.releaseSeconds()) : 0.0 });
        }
    }

    tail.store (frozen ? std::numeric_limits<double>::infinity()
                       : wetSeconds + inputEcho.ringSeconds() + static_cast<double> (heardDelay) / sampleRate + static_cast<double> (speakerDelay) / 1000.0,
                std::memory_order_relaxed);
}

} // namespace drenched
