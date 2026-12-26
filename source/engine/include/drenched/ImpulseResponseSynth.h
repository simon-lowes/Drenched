#pragma once

#include "drenched/MicRig.h"
#include "drenched/SpeakerLayout.h"

#include <array>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace drenched
{

struct RecordedResponse;

/** How loud a loaded response plays at the session's rate (see shapedEnergy()). */
enum class LoadedLevel
{
    /** Unit energy at the session's rate. A file has nothing above its own Nyquist,
        so above its rate the bands it has are raised to make up the energy: a 44.1 kHz
        file plays 3.4 dB louder at 96 kHz than at 44.1 kHz. The other way, a file with
        little above the session's Nyquist (most rooms) plays quieter: at its own rate
        its unit energy is shared with a band it barely fills, so a 96 kHz file plays
        about 3 dB quieter at 48 kHz. Sessions saved before
        fileRate existed play this way, as they always have. */
    sessionRate,

    /** The level the response has at its own rate, in every band it has, whatever
        rate the session runs at. */
    fileRate
};

/** How a loaded response ends. */
enum class LoadedEnd
{
    /** Where it falls to 10 dB over its own hiss, however loud it still is there; a longer
        decay lifts what was recorded, by up to 30 dB, and stops there too. Sessions saved
        before natural existed play this way, as they always have. */
    cut,

    /** Each band plays for as long as the recording is good, then dies away as the room did,
        or as the decay asks (see letDieAway()). */
    natural
};

/** Everything that shapes a synthesised impulse response. Two equal requests
    always produce identical responses (the noise is seeded per path, not per
    request), so a small edit changes the sound smoothly instead of
    re-rolling the tail. */
struct ImpulseResponseRequest
{
    double sampleRate = 48000.0;
    int space = 0;                         // index into bundledSpaces
    std::array<float, 3> roomMetres {};    // a described room's width, depth and height, played instead of the
                                           // bundled space's shoebox; all 0 (how every earlier version played) = the space's
    std::array<float, 8> decaySeconds {};  // RT60 per octave band, 63 Hz .. 8 kHz
    std::array<float, 8> rightDecaySeconds {}; // the right-hand side's own curve; all 0 = decaySeconds on both (see decayFor())
    float sizePercent = 100.0f;            // 50 .. 150, scales the room
    float distancePercent = 40.0f;         // 0 .. 100, listener from near to far
    float listenerX = 0.5f;                // 0 .. 1, across the room
    float sourceX = 0.5f;                  // 0 .. 1, the sound's place across the stage
    float earlyLatePercent = 55.0f;        // 0 = all early, 100 = all late
    float livingPercent = 0.0f;            // 0 = the recorded tail, 100 = the living tail
    // An algorithm (see algorithmSpaces): roomMetres hold its shoebox, the early
    // reflections are convolved and the whole late field is the living tail,
    // whatever livingPercent says. Diffusion and density shape that tail; they
    // mean nothing for any other space, and requests for one leave them as they are.
    bool algorithmic = false;
    float diffusionPercent = 70.0f;        // 0 .. 100, how quickly the first echoes smear into a wash
    float densityPercent = 50.0f;          // 0 .. 100, how closely the echoes follow one another

    // How the response is played (see applyEnvelope()). These shape any
    // response, bundled or loaded.
    bool reverse = false;                  // play the response backwards
    float gateMs = 0.0f;                   // cut the response after this long, 0 = off
    float attackMs = 0.0f;                 // fade the response in over this long

    // The direct sound, the first arrival from each source (see applyDirect()).
    float directLevelDb = 0.0f;            // -60 = removed
    float directDelayMs = 0.0f;            // later than the room, 0 .. 50
    float directColourDb = 0.0f;           // tilt, darker below 0, brighter above

    // How much each input feeds the opposite output (see applyCrossFeed()).
    float crossFeedPercent = 100.0f;       // 0 = two separate reverbs, 100 = as captured
    std::size_t latencySamples = 0;        // the kernel's convolution latency (low-CPU mode), 0 = none

    // A loaded impulse response to play instead of the bundled space. Size
    // stretches it in time; distance and the listener and source positions only shape
    // synthesised spaces.
    std::shared_ptr<const RecordedResponse> recorded {};

    // The same room as `recorded`, captured in B-format at the same spot (an AmbiX
    // RecordedResponse, see prepareAmbisonicResponse()). With mics, they all stand at
    // that spot, each turned and patterned as it asks (see spotMics()); `recorded`
    // still plays without them, so the room sounds as it always has.
    std::shared_ptr<const RecordedResponse> spatial {};
    LoadedLevel loadedLevel = LoadedLevel::sessionRate; // how loud it plays, by the session it is in
    LoadedEnd loadedEnd = LoadedEnd::cut;               // how it ends, by the session it is in
    bool matchLevel = false; // plays music as loud as every other space (see LevelMatch.h)

    // Virtual microphones (see VirtualMic). With any, a modelled room is heard
    // through them instead of the main pair, and so is a recorded room that has
    // `spatial`; any other loaded response, or an algorithm, ignores them. Empty, the
    // main pair plays, as in every earlier version.
    std::vector<VirtualMic> mics {};
    int micSlot = -1; // the mics this kernel plays, those with this slot; every slot shares one level
    std::array<MicMove, micGroupSlots> laneMoves {}; // each lane's automated move (see MicMove); all 0 = as placed
    // Whether a mic group lane at a captured spot (a recorded room with `spatial`) moves
    // with its Across and Along, a little way from the spot (see modelSpotTwin()). False,
    // as every earlier version played and every build without DRENCHED_LISTENER_MOVE
    // plays, keeps every mic at the spot, turned only.
    bool movesAtSpot = false;

    // The speakers the kernel feeds. The response itself is always true
    // stereo; the builder spreads it over these (see spreadResponses()).
    SpeakerLayout outputs = layouts::stereo();

    // Mixed into a modelled room's noise seeds: another value gives the same room with a
    // diffuse field of its own, which a second modelled room playing beside this one (a
    // morph) needs, or the two would share their noise and sum louder than they should.
    // 0 is every earlier version's noise.
    std::uint64_t noiseSeed = 0;

    // Convolve the early reflections and the late reverberation apart, each at a level of
    // its own (see ReverbKernel), for a morph that moves the tail alone. This is when the
    // one gives way to the other, by which a delayed direct sound is over; 0 convolves the
    // whole at once. It costs a second, short convolution and changes nothing in the response.
    double splitSeconds = 0.0;

    bool operator== (const ImpulseResponseRequest&) const = default;
};

/** A true-stereo impulse response: four paths, each from one input channel to
    one output channel. All paths have the same length. */
struct ImpulseResponseSet
{
    enum Path { leftToLeft, leftToRight, rightToLeft, rightToRight };

    double sampleRate = 0.0;
    std::array<std::vector<float>, 4> paths;

    std::size_t length() const noexcept { return paths[0].size(); }
};

/** Builds a true-stereo impulse response for a bundled space.

    The early part is an image-source model of the room as a shoebox: two
    sources on the stage, two receivers at the listener position, with
    reflections up to the mixing time, each wall bounce attenuated per octave
    band by the absorption the band's RT60 implies (Sabine). The late part is
    decorrelated noise per path, split into octave bands with zero-phase,
    perfectly reconstructing crossovers, and each band decays to -60 dB at
    exactly its RT60. The late level follows diffuse-field theory (the
    critical distance), so moving the listener away makes the sound more
    reverberant, as in a real room.

    This stands in for captured responses until the space library is
    recorded. It allocates and takes tens to hundreds of milliseconds, so run
    it away from the audio thread. */
ImpulseResponseSet synthesiseImpulseResponse (const ImpulseResponseRequest& request);

/** A modelled room or algorithm as B-format of `order` 1 to 3 (AmbiX: ACN, SN3D),
    heard where the main pair stands: (order + 1) squared channels for the left
    source, then as many for the right. Early reflections arrive from where the
    room's walls send them; the diffuse field comes from all round, each channel of
    order n with 1 / (2n + 1) of W's energy. The first four channels are the same at
    every order. The level is the mics' (see VirtualMic), so the caller brings W to
    the stereo response's level. The request's own mics are not heard. Allocates;
    run it away from the audio thread. */
std::vector<std::vector<float>> synthesiseAmbisonic (const ImpulseResponseRequest& request, int order = 1);

/** The furthest a mic group lane moves from a captured spot (see modelSpotTwin()), in
    metres; a longer move goes this far in the same direction. */
inline constexpr double spotMoveMetres = 1.5;

/** A mic group lane moved a little way from a captured spot, as its room's modelled
    twin hears it: a shoebox of the recorded room's size and measured decay, with the
    spot where the main pair stands and every mic of the rig standing there, before
    and after the lane's move (the move capped at spotMoveMetres). Only the early
    sound is modelled; the recording keeps the rest (see shapeSpotMics()). Nothing is
    taken from the recording but its size, its decay and, later, its level.

    Both sets hold the lane's direct sound and early reflections, true stereo at the
    request's rate, from time zero where the spot hears the direct sound (a lane moved
    nearer the stage than that starts there too). However short the move, the twin
    takes the whole early sound: the recording's own early sound is never re-gained for
    the new place. The recording takes over, in time only, between crossoverStart and
    crossoverEnd (seconds).

    Empty unless the request asks for it (movesAtSpot), plays mics at a captured spot
    in a mic group lane, and that lane has moved across or along. Allocates and takes
    tens of milliseconds; run it away from the audio thread. */
struct SpotTwin
{
    ImpulseResponseSet atSpot, moved;
    double crossoverStart = 0.0, crossoverEnd = 0.0;
};

std::optional<SpotTwin> modelSpotTwin (const ImpulseResponseRequest& request);

/** Whether a request is heard through its virtual mics rather than the main pair: a
    modelled room, or a recorded one with its B-format capture (spatial), with mics. */
bool playsMics (const ImpulseResponseRequest& request) noexcept;

/** The listener's distance from the front wall in metres, as the interface
    shows it: from near the source to most of the way down the room. */
float listenerDistanceMetres (int space, float sizePercent, float distancePercent) noexcept;

/** The request's Size as a factor on the room's dimensions, 0.5 .. 1.5. */
double sizeScale (const ImpulseResponseRequest& request) noexcept;

/** The shoebox a synthesised room is modelled as, in metres, with Size applied:
    the described room's when the request has one, else the bundled space's. */
struct RoomMetres
{
    double width, depth, height;
};

RoomMetres roomMetresOf (const ImpulseResponseRequest& request) noexcept;

/** The listener's distance for a request, from its own room (see above). */
float listenerDistanceMetres (const ImpulseResponseRequest& request) noexcept;

/** Where a synthesised room's two sources and two receivers stand, in metres
    from the room's front left corner at floor level (x across, y down the
    room, z up). They keep clear of the walls where the room has space, and
    stay inside it however small it is. */
struct ListeningPositions
{
    struct Point
    {
        double x, y, z;
    };

    std::array<Point, 2> sources, receivers;
};

ListeningPositions listeningPositionsOf (const ImpulseResponseRequest& request) noexcept;

/** The RT60 per octave band an output decays at, 0.05 .. 20 s. `right` says
    where the output is: 0 on the left, 1 on the right, 0.5 in the centre,
    which decays at the mean of the two sides' rates. Without a right-hand
    curve, every output plays decaySeconds. */
std::array<double, 8> decayFor (const ImpulseResponseRequest& request, double right) noexcept;

/** Which side each path of a true-stereo response plays on, for decayFor():
    the left output's two paths and the right output's two. */
inline constexpr std::array<double, 4> stereoPathSides { 0.0, 1.0, 0.0, 1.0 };

} // namespace drenched
