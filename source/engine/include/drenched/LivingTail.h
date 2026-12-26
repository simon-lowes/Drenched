#pragma once

#include "drenched/Biquad.h"
#include "drenched/ImpulseResponseSynth.h"
#include "drenched/SpeakerLayout.h"

#include <array>
#include <cstddef>
#include <vector>

namespace drenched
{

/** Everything a LivingTail needs to sound like one room: its delay lengths,
    the loop filters that make each band decay at the room's RT60, and the
    output level that matches the room's late reverberation. Made off the
    audio thread by designLivingTail(), then copied in. */
struct LivingTailDesign
{
    static constexpr std::size_t numLines = 16;
    static constexpr std::size_t numShelves = 7;

    bool valid = false;
    double sampleRate = 0.0;
    std::array<std::size_t, numLines> delays {};

    // Loss per trip round the loop, per octave band, in dB (negative).
    std::array<std::array<float, 8>, numLines> bandLossDb {};

    // Normal (decaying) loop filter: a gain and shelves at the band edges.
    std::array<std::array<Biquad::Coefficients, numShelves>, numLines> shelves {};
    std::array<float, numLines> broadband {};

    float outputGain = 1.0f;

    // An algorithm's input diffuser: allpasses on each side that smear the
    // first echoes into a wash before they enter the loop. Off for every other
    // space, so the living tail plays exactly as it did before algorithms.
    bool diffused = false;
    float diffusion = 0.0f; // 0 .. 1, how strongly the allpasses smear

    float releaseSeconds = 1.0f; // how long a released freeze takes to fade

    // How much later than the convolution the tail should hear the input, so
    // its first echoes arrive at the mixing time, where the response's late
    // part begins, rather than on top of the early reflections.
    float inputDelaySeconds = 0.0f;

    /** How long the tail takes to fall 60 dB once its input stops: the
        slowest band's decay, 0 for an invalid design. */
    double ringSeconds() const noexcept;
};

/** The living tail: a 16-line feedback delay network (Jot's structure, with a
    Hadamard feedback matrix) whose loop filters are fitted to the room's
    decay in every octave band.

    It runs alongside the convolution, following the same input, so at any
    moment it holds a tail that sounds like the room. Freezing it sets the
    loop lossless above the crossover, so the room sustains for ever, while
    the bass below keeps its natural decay and never builds into mud.

    Movement lets each line's length drift slowly, at its own speed, so the
    tail breathes the way air moving in a real room does. A frozen tail
    holds still, so it stays exactly as loud for as long as it is held. A new design
    glides the line lengths to theirs instead of jumping, so the room can
    change while the tail is audible.

    prepare() allocates. Everything else is real-time safe. */
class LivingTail
{
public:
    static constexpr double maxDelaySeconds = 0.2;
    static constexpr double maxInputDelaySeconds = 0.2;
    static constexpr double maxMovementSeconds = 0.0015; // how far a line's length drifts at full movement
    static constexpr double glideSeconds = 0.25;         // how long a new design takes to glide in
    static constexpr double shimmerGrainSeconds = 0.05;  // how long each of a pitch shifter's grains is
    static constexpr float shimmerStrength = 0.5f;       // at full shimmer, how much each trip pitches, against what the room loses

    void prepare (double sampleRate);
    void reset() noexcept;

    /** Takes the room's delays and filters. The delays glide to their new
        lengths over glideSeconds, so this never clicks. */
    void setDesign (const LivingTailDesign& design) noexcept;

    /** Lossless above crossoverHz when frozen; the room's decay otherwise. */
    void setFrozen (bool frozen, float crossoverHz) noexcept;

    /** depth 0..1 of maxMovementSeconds; rateHz is the average speed of the
        drift (each line runs a little faster or slower than it). */
    void setMovement (float depth, float rateHz) noexcept;

    /** Shimmer: each time the sound goes round the loop, part of it comes
        back pitched by `semitones` (-24 .. 24), so the tail climbs (or falls)
        through the octaves as it rings. amount 0..1, 0 = off, which plays
        exactly as before shimmer. What it pitches it takes from the sound it
        pitched, so the tail never rings longer: at full shimmer the note
        itself fades half as fast again as the room would let it, handing that
        energy on to the new pitch, which fades in turn as it climbs. A frozen
        room holds still, shimmer and all. */
    void setShimmer (float amount, float semitones) noexcept;

    bool hasDesign() const noexcept { return current.valid; }
    float releaseSeconds() const noexcept { return current.releaseSeconds; }
    float inputDelaySeconds() const noexcept { return current.inputDelaySeconds; }

    /** Overwrites outL and outR. */
    void process (const float* inL, const float* inR, float* outL, float* outR, std::size_t numSamples) noexcept;

    /** Overwrites numOutputs outputs (up to maxChannels), each decorrelated
        from the others; the first two are the stereo pair. scale multiplies
        the room-matched level. */
    void process (const float* inL, const float* inR, float* const* outputs, std::size_t numOutputs, float scale,
                  std::size_t numSamples) noexcept;

private:
    static constexpr std::size_t N = LivingTailDesign::numLines;

    void applyLoopFilters (std::size_t glideSamples) noexcept; // 0 = at once
    void glideLoopFilters (std::size_t numSamples) noexcept;
    void readFixed (std::array<float, LivingTailDesign::numLines>& taps) noexcept;
    void readMoving (std::array<float, LivingTailDesign::numLines>& taps) noexcept;

    // Silence costs next to nothing: once only silence has gone round the loop for
    // longer than a line is long, the loop rests until sound comes in again.
    bool atRest() const noexcept;
    void rest (float* const* outputs, std::size_t numOutputs, std::size_t numSamples) noexcept;
    void keepPhasorsRound() noexcept;

    double rate = 48000.0;
    LivingTailDesign current;
    bool frozen = false;
    float crossover = 320.0f;

    std::vector<float> buffer; // N lines, each `capacity` long
    std::size_t capacity = 0, mask = 0, write = 0;
    std::size_t quietWrites = 0; // samples in a row that wrote only silence into every line

    // Loop filters, stored shelf by shelf across the lines so the inner loop
    // runs all sixteen lines at once in SIMD. A new design's filters and
    // output level glide in from the old ones block by block, so a new room
    // never clicks.
    using Lines = std::array<float, N>;

    struct LoopFilters
    {
        std::array<Lines, LivingTailDesign::numShelves> b0 {}, b1 {}, b2 {}, a1 {}, a2 {};
        Lines gain {};
        float output = 0.0f; // the room-matched output level
    };

    LoopFilters now, from, to;
    std::array<Lines, LivingTailDesign::numShelves> z1 {}, z2 {};
    std::size_t filterGlideLength = 0, filterGlideDone = 0;

    void setShelf (std::size_t shelf, std::size_t line, const Biquad::Coefficients& c) noexcept;

    // Line lengths in samples, fractional while gliding or moving.
    Lines delayNow {}, glideStep {}, allpass {};
    std::size_t glideRemaining = 0;

    // The input diffuser (see LivingTailDesign::diffused): four allpasses per side.
    static constexpr std::size_t diffuserStages = 4;
    static constexpr double maxDiffuserSeconds = 0.016;
    static constexpr float maxDiffuserGain = 0.72f;

    void diffuse (float& left, float& right) noexcept;
    bool diffuserActive() const noexcept;
    float diffuserGainFor (const LivingTailDesign& design) const noexcept;

    std::vector<float> diffuserBuffer; // 2 sides x diffuserStages, each diffuserCapacity long
    std::size_t diffuserCapacity = 0, diffuserMask = 0, diffuserWrite = 0;
    std::array<std::size_t, 2 * diffuserStages> diffuserDelays {};
    float diffuserGain = 0.0f, diffuserTarget = 0.0f, diffuserSmoothing = 0.0f;
    bool diffuserOn = false;
    std::size_t diffuserQuiet = 0; // samples in a row that wrote only silence into every allpass

    // Shimmer: a pitch shifter on every line, inside the loop. Each is a short
    // delay read by two taps that sweep through it, crossfading so neither
    // jump is heard; the lines' sweeps are spread apart so their crossfades
    // never line up. A band-pass in front keeps the bass (which would only
    // turn to rumble) and anything the shift would fold back over Nyquist
    // out of it.
    void shimmer (Lines& v) noexcept;
    void designShimmerFilters() noexcept;
    bool shimmerActive() const noexcept;

    std::vector<float> shiftBuffer; // N lines, each shiftCapacity long
    std::size_t shiftCapacity = 0, shiftMask = 0, shiftWrite = 0;
    std::size_t shiftQuiet = 0; // samples in a row that wrote only silence into every shifter
    std::size_t shiftFill = 0;  // turned up from off, the shifters fill for a grain before anything is heard of them
    Lines shiftPhase {};
    float shiftGrain = 0.0f, shiftIncrement = 0.0f; // the grain in samples; how far the taps sweep each sample
    bool shiftUp = true;
    float shimmerNow = 0.0f, shimmerTarget = 0.0f, shimmerStep = 0.0f, shimmerSemitones = 0.0f;
    float shimmerCompensation = 1.0f; // the decay a shifted sound would have had while it waited in the shifter
    Lines shimmerMidLoss {};          // each line's loss per trip in the middle of the range, dB
    Lines shimmerKeep {}, shimmerGive {};
    float shimmerMixFor = -1.0f;      // the amount shimmerKeep and shimmerGive were worked out for; -1 = work them out again
    std::array<Biquad::Coefficients, 2> shiftFilters {};
    std::array<Lines, 2> shiftZ1 {}, shiftZ2 {};

    // Movement: a sine per line, run as a rotating phasor.
    Lines lfoSin {}, lfoCos {}, rotSin {}, rotCos {};
    float depthNow = 0.0f, depthTarget = 0.0f, depthStep = 0.0f, maxExcursion = 0.0f, movementRate = -1.0f;
};

/** Fits a living tail to a room: delays from the room's mean free path,
    loop filters from its decay per band, and an output level matched to the
    late part of `responses`, the impulse response the convolution plays.
    Allocates; run it off the audio thread. */
LivingTailDesign designLivingTail (const ImpulseResponseRequest& request, const ImpulseResponseSet& responses);

/** What a design's tail plays for a click into each input, as the reverb feeds it: from
    left and right to left and right, `length` samples long. Shimmer off, and no movement
    unless asked for (see LivingTail::setMovement), when the click comes once the tail has
    moved for movedSeconds. Allocates; any thread but the audio thread. */
ImpulseResponseSet livingTailResponse (const LivingTailDesign& design, std::size_t length, float movement = 0.0f,
                                       float movementRateHz = 0.0f, double movedSeconds = 0.0);

/** Hands part of the late reverberation over to the living tail: the
    response's late part (from the mixing time, fully by twice it) is turned
    down by the cosine of the blend, and the returned level, its sine, is how
    loud the tail plays, so the late energy stays the same. The early
    reflections are untouched. Call after designLivingTail(), which matches
    the tail to the unblended response. */
float applyLivingBlend (ImpulseResponseSet& responses, float livingPercent, double mixingTimeSeconds);

/** How much of each sample of a response is late reverberation, up to where all of it is:
    0 to the mixing time, then rising to 1 by twice it, as applyLivingBlend() has it. */
std::vector<float> lateShares (double sampleRate, double mixingTimeSeconds);

} // namespace drenched
