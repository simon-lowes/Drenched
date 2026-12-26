#pragma once

#include "drenched/DeEsser.h"
#include "drenched/FocusedDucker.h"
#include "drenched/Glide.h"
#include "drenched/ImpulseResponseSynth.h"
#include "drenched/InputDrive.h"
#include "drenched/InputEcho.h"
#include "drenched/LivingTail.h"
#include "drenched/PartitionedConvolver.h"
#include "drenched/Realtime.h"
#include "drenched/ReverbCloud.h"
#include "drenched/SpeakerLayout.h"
#include "drenched/SpeakerTrim.h"
#include "drenched/SpectrumTap.h"
#include "drenched/SurroundResponse.h"
#include "drenched/Svf.h"
#include "drenched/WetEqualiser.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <vector>

namespace drenched
{

/** A convolution kernel built from one impulse response set: each of the
    two stage sources (left and right input) to every output speaker, plus
    the living tail fitted to the same room. With a stereo layout this is
    true stereo. Building it allocates and transforms the responses, so it is
    made on a background thread and handed to the audio thread ready to run. */
class ReverbKernel
{
public:
    /** True stereo, for a stereo output. A latency (see PartitionedConvolver)
        makes the convolution cheaper and that many samples late; the reverb
        then delays its dry sound and living tail to match.

        With splitSeconds (a room's mixing time), the early reflections and the late
        reverberation are convolved apart, crossing over from there to twice as long,
        so that each has a level of its own (ReverbControls::earlyLevel and lateLevel).
        Together they are the whole response. */
    explicit ReverbKernel (const ImpulseResponseSet& responses, const LivingTailDesign& tail = {},
                           std::size_t latency = 0, double splitSeconds = 0.0);

    /** Any output layout (see spreadResponses()). */
    explicit ReverbKernel (const SpatialResponseSet& responses, const LivingTailDesign& tail = {},
                           std::size_t latency = 0, double splitSeconds = 0.0);

    double sampleRate() const noexcept { return rate; }
    std::size_t length() const noexcept { return irLength; }
    std::size_t numOutputs() const noexcept { return fromLeft.numOutputs(); }
    std::size_t latency() const noexcept { return fromLeft.latency(); }
    const LivingTailDesign& livingTail() const noexcept { return tailDesign; }

    /** How long the living tail rings once its input stops (see LivingTailDesign::ringSeconds()). */
    double livingRingSeconds() const noexcept { return livingRing; }

    /** How loud the living tail plays alongside this kernel, 0..1: the builder
        took the same share of the late part out of the response, so the
        late reverberation keeps its level (see applyLivingBlend()). */
    float livingLevel() const noexcept { return living; }
    void setLivingLevel (float level) noexcept { living = level; }

    void reset() noexcept;

    /** Overwrites numOutputs() outputs. scratch holds as many buffers of the
        same size as workspace. earlyGains and lateGains are each sample's level of the
        two parts, or null for both whole; a kernel that isn't split plays all of itself
        at lateGains. Real-time safe. */
    void process (const float* inL, const float* inR, float* const* outputs, float* const* scratch,
                  std::size_t numSamples, const float* earlyGains = nullptr, const float* lateGains = nullptr) noexcept;

private:
    // What each input's convolvers play: spans of the response, or of the parts it was split into.
    struct Parts;
    ReverbKernel (const Parts& parts, double sampleRate, std::size_t length, const LivingTailDesign& tail, std::size_t latency);

    double rate;
    std::size_t irLength;
    PartitionedConvolver fromLeft, fromRight;                       // the whole response, or its late part
    std::unique_ptr<PartitionedConvolver> earlyFromLeft, earlyFromRight; // its early part, when split
    LivingTailDesign tailDesign;
    double livingRing = 0.0;
    float living = 0.0f;
};

/** Block-rate controls for the wet path and the mix. */
struct ReverbControls
{
    float mix = 0.3f;            // 0 dry .. 1 wet, equal power
    float wetLevel = 1.0f;       // 0 .. 1, scales the wet part of the mix (a morph fading this reverb out for another)
    // The levels of the early reflections and of the late reverberation (the living tail
    // with it), 0 .. 1, where the kernel is split (see ReverbKernel); one that isn't plays
    // all of itself at lateLevel. A morph of the tail alone uses them.
    float earlyLevel = 1.0f, lateLevel = 1.0f;
    float predelayMs = 0.0f;
    float brightnessDb = 0.0f;   // tilt: half up above 2.5 kHz, half down below 250 Hz
    float lowCutHz = 20.0f;
    float highCutHz = 20000.0f;
    float widthPercent = 100.0f; // 0 mono .. 200 extra wide, across all the speakers
    float cloudPercent = 100.0f; // how far the reverb spreads from where the sound is panned (see ReverbCloud)
    float monoBelowHz = 0.0f;    // 0 = off
    float ducking = 0.0f;        // 0 .. 1
    float duckingReturnMs = 250.0f; // 50 .. 2000: how slowly the reverberation comes back after ducking
    const float* duckingKey = nullptr; // what ducking follows: numSamples of one signal (a sidechain), or null for the input
    std::array<const float*, 2> duckingKeySides {}; // the same sound's two sides, for duckingFocus; without them it hears duckingKey
    float duckingFocus = 0.0f;         // 0 the whole reverberation ducks .. 1 only where the sound it follows is (see FocusedDucker)
    float deEss = 0.0f;                // 0 .. 1: how far sharp sounds are softened on their way into the reverberation (see DeEsser)
    float drive = 0.0f;                // 0 .. 1: how hard the sound is driven on its way into the reverberation (see InputDrive)
    float echo = 0.0f;                 // 0 .. 1: how much the sound repeats on its way into the reverberation (see InputEcho)
    float echoMs = 375.0f;             // 5 .. 2000: the time from one repeat to the next
    float outputGain = 1.0f;     // linear
    bool freeze = false;         // the room sustains for ever; new sound stays dry
    float crossoverHz = 320.0f;  // below this a frozen tail keeps decaying
    float movement = 0.0f;       // 0 .. 1, how far the living tail drifts
    float movementRateHz = 0.7f; // how fast it drifts
    float shimmer = 0.0f;           // 0 .. 1, how much of the living tail comes back pitched (see LivingTail::setShimmer)
    float shimmerSemitones = 12.0f; // by how far
    WetEqualiser::Bands eq = WetEqualiser::flat; // after the cuts and brightness
    int soloBand = WetEqualiser::noSolo;         // hear one EQ band's part of the reverberation alone, dry muted
    bool wetOnly = false;                        // hear the reverberation alone, all of it, dry muted

    // Each output speaker's reverb level and delay (see SpeakerTrim), in
    // the output layout's order.
    std::array<float, maxChannels> speakerLevelDb {};
    std::array<float, maxChannels> speakerDelayMs {};
};

/** The complete reverb: pre-delay, convolution from the two stage sources to
    every output speaker, the living tail, wet tone, width, ducking and the
    dry/wet mix. Mono, stereo and surround up to 9.1.6.

    Zero latency, unless the running kernel was built with one (low-CPU
    mode): then the dry sound and the living tail are delayed by the same
    amount so everything stays in time, and the host is told the latency
    (see lowCpuLatency()). Changing it crossfades the dry sound to its new
    delay over a few milliseconds.

    The input channels feed two stage sources: left-hand speakers the left
    one, right-hand speakers the right, centred ones both. The LFE input
    stays dry. Each output plays its dry input (the input of the same
    speaker, or for a mono input the centre, else the front pair) mixed with
    its own wet signal; the LFE output gets no reverberation.

    New kernels arrive from a background thread through submit(). The audio
    thread swaps them in without a gap: over 40 ms the input moves from the
    outgoing kernel to the new one, and the outgoing kernel rings out its own
    tail, so changing the decay or the space while sound is playing never
    clicks or cuts off what is already reverberating. A kernel that arrives
    during a handover waits for it to finish; the reverb keeps two outgoing
    kernels, so a third arrival within one tail fades the oldest out over
    40 ms.
    Kernels the audio thread is finished with go back through takeRetired()
    to be freed off the audio thread. Should nothing take them for a long
    while, new kernels wait (and submit() replaces the waiting one) rather
    than any being lost.

    The living tail runs alongside, following the same input, and plays at
    the level the kernel asks for (none unless the living blend is up).
    Freezing crossfades from the convolution to the tail, which then holds
    the room for ever while new input stays out of the wet path. Releasing
    lets the tail die away at the room's own decay while the convolution
    takes new input again.

    process() and reset() are real-time safe. prepare() allocates. */
class ConvolutionReverb
{
public:
    static constexpr std::size_t chunkSize = 256;
    static constexpr double maxPredelaySeconds = 2.0;
    static constexpr std::size_t maxLatency = 8192;

    /** The latency low-CPU mode uses at a sample rate: about 21 ms, as a
        power of two (1024 samples at 44.1 and 48 kHz). */
    static std::size_t lowCpuLatency (double sampleRate) noexcept;

    /** The latency the dry sound is delayed by now: the running kernel's.
        Audio thread only. */
    std::size_t latency() const noexcept { return dryTap; }

    ConvolutionReverb();
    ~ConvolutionReverb();

    ConvolutionReverb (const ConvolutionReverb&) = delete;
    ConvolutionReverb& operator= (const ConvolutionReverb&) = delete;

    /** Call while audio is stopped. Kernels built for another sample rate or
        output layout are dropped. Up to maxChannels each way. */
    void prepare (double newSampleRate, const SpeakerLayout& inputs, const SpeakerLayout& outputs);

    /** Stereo in and out. */
    void prepare (double newSampleRate) { prepare (newSampleRate, layouts::stereo(), layouts::stereo()); }

    // Checked for allocation, locks and blocking calls under RealtimeSanitizer (Realtime.h).
    void reset() noexcept DRENCHED_NONBLOCKING;

    /** In place: channels holds max(inputs, outputs) buffers; the first
        inputs.size() carry the input and all outputs.size() are written. A control
        that isn't a number (or is infinite) keeps the last value that was. */
    void process (float* const* channels, std::size_t numChannels, std::size_t numSamples,
                  const ReverbControls& controls) noexcept DRENCHED_NONBLOCKING;

    /** Stereo layouts, in place, any length. right may equal left for a mono
        input, and then only left is written. */
    void process (float* left, float* right, std::size_t numSamples, const ReverbControls& controls) noexcept DRENCHED_NONBLOCKING;

    /** From any thread except the audio thread. A kernel that was submitted
        but not yet picked up is replaced (and freed here). */
    void submit (std::unique_ptr<ReverbKernel> kernel);

    /** From the thread that frees kernels: returns one the audio thread no
        longer needs, or null. */
    std::unique_ptr<ReverbKernel> takeRetired() noexcept;

    /** The current tail in seconds (impulse response plus pre-delay), for
        the host; infinite while frozen. */
    double tailSeconds() const noexcept { return tail.load (std::memory_order_relaxed); }

    /** How many times the reverberation stopped making numbers and was started
        again from silence, since the plugin opened. Should stay 0. */
    int recoveries() const noexcept { return recovered.load (std::memory_order_relaxed); }

    /** The reverberation alone, as it leaves the wet path (before the mix), for
        a live spectrum. Read it from one thread other than the audio thread. */
    SpectrumTap& wetSpectrum() noexcept { return wetTap; }

    /** True once a kernel for the current sample rate is running. */
    bool isReady() const noexcept { return ready.load (std::memory_order_relaxed); }

    /** True once a kernel is running, or submitted and starting with the next block: a
        reverb that is only run while wanted (a morph's) knows it will have a room to play. */
    bool hasRoom() const noexcept { return isReady() || incoming.load (std::memory_order_relaxed) != nullptr; }

    std::size_t numOutputs() const noexcept { return outputLayout.size(); }

private:
    const ReverbControls& finiteControls (const ReverbControls& asked) noexcept;
    void installIncoming() noexcept;
    void retire (ReverbKernel* kernel) noexcept;
    void flushDeferred() noexcept;
    void settleTone (const ReverbControls& controls) noexcept;
    void glideTone (const ReverbControls& controls) noexcept;
    void designTone (bool cuts, bool shelves, bool mono, std::size_t rampSamples) noexcept; // 0: at once
    void runKernels (std::size_t numSamples, const float* earlyGains, const float* lateGains) noexcept;
    void restart() noexcept; // clears the wet path alone; the dry sound plays on
    void delayDry (std::size_t wanted, std::size_t numSamples) noexcept;

    /** Ducks one chunk's reverberation only where the sound it follows is, `tmpPtr[3]` holding that sound's level. */
    void duckFocused (const ReverbControls& asked, std::size_t offset, std::size_t numSamples, float depthDb) noexcept;
    void updateFreeze (const ReverbControls& controls) noexcept;
    bool tailAudible() const noexcept { return frozen || tailPosition > 0.0f; }

    double sampleRate = 48000.0;

    // Routing, set in prepare().
    SpeakerLayout inputLayout, outputLayout;
    std::array<float, maxChannels> toLeftSource {}, toRightSource {}; // per input
    std::array<std::array<float, maxChannels>, maxChannels> dryRouting {}; // [output][input]
    std::array<bool, maxChannels> wetOutput {}; // false for LFE
    float tailScale = 1.0f; // the living tail's level per speaker, matched to spreadResponses()
    std::array<float, maxChannels> tailGain {}; // and per Ambisonic channel, after it (encodeStereoAmbisonic())
    bool ambisonicOut = false; // the outputs are an Ambisonic bus, not speakers
    std::size_t numIn = 2, numOut = 2, numWet = 2;

    // Kernels owned by the audio thread.
    ReverbKernel* current = nullptr;
    ReverbKernel* ringing = nullptr;
    ReverbKernel* fading = nullptr;
    std::size_t ringRemaining = 0, fadeRemaining = 0, fadeLength = 2048;
    std::size_t handRemaining = 0; // the ringing kernel still hearing some input
    std::atomic<ReverbKernel*> incoming { nullptr };

    // Single-producer (audio), single-consumer (builder) queue of retired kernels.
    static constexpr std::size_t retiredCapacity = 32;
    std::array<std::atomic<ReverbKernel*>, retiredCapacity> retired {};
    std::atomic<std::size_t> retiredWrite { 0 }, retiredRead { 0 };
    std::array<ReverbKernel*, 4> deferred {};

    std::atomic<double> tail { 0.0 };
    std::atomic<int> recovered { 0 };
    std::atomic<bool> ready { false };

    // Pre-delay lines, one per stage source.
    std::vector<float> delayL, delayR;
    std::size_t delayMask = 0, delayWrite = 0;
    float delaySamples = 0.0f, delayCoef = 0.0f;
    float delayFrom = 0.0f, delayJump = 240.0f; // a bigger move crossfades from the old time
    std::size_t delayFade = 0, delayFadeLength = 1920;
    float tailDelaySamples = 0.0f; // the living tail's extra wait, read from the same lines
    float tailFrom = 0.0f;         // a big move of it crossfades from the old total wait, like the pre-delay
    std::size_t tailFade = 0;

    // Smoothed gains.
    float dryGain = 1.0f, wetGain = 0.0f, outGain = 1.0f, duckGain = 1.0f, gainCoef = 0.0f;
    float earlyGain = 1.0f, lateGain = 1.0f; // the two parts of a split kernel
    float duckEnvelope = 0.0f, attackCoef = 0.0f, releaseCoef = 0.0f, releaseMs = 0.0f;
    bool firstBlock = true;
    ReverbControls lastFinite; // the controls as last played, every value a number

    // Wet tone, per output.
    std::array<Svf, maxChannels> lowCut, highCut, lowShelf, highShelf, spreadHighPass;
    // The wet tone and width as heard, gliding to the controls (glideTone());
    // the cuts and mono bass also fade in and out of use, heard from 0 to 1.
    float lowCutNow = 20.0f, highCutNow = 20000.0f, brightnessNow = 0.0f, monoBelowNow = 100.0f, widthNow = 1.0f;
    float lowCutHeard = 0.0f, highCutHeard = 0.0f, monoHeard = 0.0f;
    float toneCoef = 0.0f, toneFade = 1.0f;
    bool brightnessOn = false, toneSettled = false;

    // Each speaker's reverb level and delay.
    SpeakerTrim speakerTrim;
    WetEqualiser equaliser;
    FocusedDucker focusedDucker;
    DeEsser deEsser;
    InputDrive inputDrive;
    InputEcho inputEcho;
    SpectrumTap wetTap;
    ReverbCloud cloud;

    // The dry sound's delay, matching the running kernel's latency: a line
    // per input, and a crossfade from the old tap when it changes.
    std::vector<float> dryLines;
    std::size_t dryMask = 0, dryWrite = 0, dryTap = 0, dryFrom = 0, dryFade = 0, dryFadeLength = 960;

    // Living tail and freeze. Positions run 0..1 and become equal-power gains.
    LivingTail livingTail;
    bool frozen = false, tailDesignPending = false;
    float crossover = 320.0f;
    float convInputGain = 1.0f, tailInputGain = 1.0f, inputCoef = 0.0f;
    float convPosition = 1.0f, tailPosition = 0.0f;
    float freezeStep = 0.0f, returnStep = 0.0f, releaseStep = 0.0f;
    float livingGain = 0.0f, livingStep = 0.0f; // the kernel's living level, gliding

    // Workspace: chunkSize each, or maxChannels blocks of chunkSize.
    std::vector<float> wetInL, wetInR, tailInL, tailInR, handInL, handInR, zeros, monoCopy, earlyGains, lateGains;
    std::vector<float> dry, wet, tmp, scratch, tails;
    std::array<float*, maxChannels> wetPtr {}, tmpPtr {}, scratchPtr {}, tailPtr {};
};

} // namespace drenched
