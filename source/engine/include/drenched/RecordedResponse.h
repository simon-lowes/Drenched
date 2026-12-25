#pragma once

#include "drenched/Ambisonics.h"
#include "drenched/ImpulseResponseSynth.h"
#include "drenched/RecordedEnd.h"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace drenched
{

/** What an impulse response tells us about the room it was recorded in. */
struct RoomAnalysis
{
    std::array<float, 8> decaySeconds {}; // measured RT60 per octave band, 63 Hz .. 8 kHz
    float mixingTimeSeconds = 0.05f;      // where reflections blur into a diffuse tail
    float width = 10.0f, depth = 15.0f, height = 5.0f; // a shoebox of the estimated volume, metres

    float volume() const noexcept { return width * depth * height; }
};

/** An impulse response from a file, cleaned up and analysed, at its own
    sample rate. Made once when the file loads, then shared read-only between
    threads. */
struct RecordedResponse
{
    std::string name;
    int channels = 0;           // as the file had them
    ImpulseResponseSet responses; // four true-stereo paths, native rate, trimmed and normalised
    RoomAnalysis room;

    // A surround recording keeps its own channels too, one per speaker, trimmed
    // and scaled like `responses` (which holds their fold-down to stereo). One of a
    // source on each side has them twice: the left source's, then the right's.
    SpeakerLayout layout;
    std::vector<std::vector<float>> speakers;

    // A B-format recording keeps its four channels in `speakers` as AmbiX
    // (W Y Z X), with no layout: they are decoded to whatever speakers it
    // plays on (see decodeAmbisonic()), and `responses` holds its stereo decode.
    bool ambisonic = false;

    // `responses` and `speakers` stop where the recording is 10 dB over its hiss, all bands
    // together. LoadedEnd::natural plays each band for as long as it is good and carries on as
    // `ending` says. When much of that comes after the stop, it plays these: the same
    // recording, at the same level, for that long. Otherwise they are empty.
    RecordedEnd ending;
    ImpulseResponseSet longResponses;
    std::vector<std::vector<float>> longSpeakers;

    /** `responses`, or what a request for this end plays instead. */
    const ImpulseResponseSet& responsesFor (LoadedEnd end) const noexcept
    {
        return end == LoadedEnd::natural && longResponses.length() > 0 ? longResponses : responses;
    }

    /** `speakers`, likewise. */
    const std::vector<std::vector<float>>& speakersFor (LoadedEnd end) const noexcept
    {
        return end == LoadedEnd::natural && ! longSpeakers.empty() ? longSpeakers : speakers;
    }

    bool isSurround() const noexcept { return ! speakers.empty(); }

    /** True surround: a source on each side, with channels of its own in `speakers`. */
    bool isTrueSurround() const noexcept { return isSurround() && speakers.size() == 2 * (ambisonic ? 4 : layout.size()); }
};

/** Turns decoded audio into a RecordedResponse.

    Channels map onto the four true-stereo paths the usual way:
      1: the same response on each side, no cross-feed;
      2: one source captured in stereo, so both inputs feed both outputs;
      4: true stereo, in the order left-to-left, left-to-right,
         right-to-left, right-to-right.
    Any other count (3, or 5 to 16), and 4 with a `layout`, is one source captured
    in surround, `layout` saying which speaker each channel is for. Its channels are kept
    for surround playback (see placeSpeakerResponses()), and folded down to
    stereo as a stereo capture for everything else: front channels panned
    between left and right, the rest 3 dB down on their side, the LFE left
    out. Twice as many channels as `layout` has speakers (up to 32) are true surround:
    a source on the left captured in all of them, then one on the right. Those fold
    down to true stereo.

    Silence before the direct sound is trimmed (keeping 1 ms), as is the
    noise floor the recording ends in, and the level is normalised like the
    bundled spaces. Then the decay per band, mixing time and room size are
    measured, and how it ends: `goodFor` is how many seconds after the direct sound it is
    known to be a real room for, if it is (see measureRecordedEnd()).

    Throws std::invalid_argument, with a message for the user, for audio
    that cannot be an impulse response. Allocates; never on the audio thread. */
std::shared_ptr<const RecordedResponse> prepareRecordedResponse (const std::vector<std::vector<float>>& channels,
                                                                 double sampleRate,
                                                                 std::string name,
                                                                 const SpeakerLayout& layout = {},
                                                                 std::optional<double> goodFor = std::nullopt);

/** The same for a B-format (first-order ambisonic) recording, in any of the
    usual channel orders (see AmbisonicFormat); higher-order AmbiX files are
    heard at first order. `responses` is a stereo pair of virtual microphones
    (see ambisonicStereoAzimuth); surround layouts decode the four channels
    to their own speakers. With two `sources`, `channels` has a recording of one
    on the left, then as many channels of one on the right, and `responses` is true
    stereo. Throws std::invalid_argument like prepareRecordedResponse(). */
std::shared_ptr<const RecordedResponse> prepareAmbisonicResponse (const std::vector<std::vector<float>>& channels,
                                                                  double sampleRate,
                                                                  std::string name,
                                                                  AmbisonicFormat format,
                                                                  int sources = 1,
                                                                  std::optional<double> goodFor = std::nullopt);

/** A recorded room's B-format capture for its spot mics (ImpulseResponseRequest::spatial):
    four AmbiX channels (W, Y, Z, X) for a room recorded with one source, or eight for a
    room recorded with a source on each side, the left source's four then the right's. The
    channels are kept in `speakers` with the same trim, fade and gain; `responses` is the
    usual pair of virtual microphones, from each source's capture to each side (true
    stereo, for eight). Throws std::invalid_argument like prepareRecordedResponse(). */
std::shared_ptr<const RecordedResponse> prepareSpotCapture (const std::vector<std::vector<float>>& ambiX,
                                                            double sampleRate,
                                                            std::string name,
                                                            std::optional<double> goodFor = std::nullopt);

/** How a surround channel at this speaker folds down to stereo: its gains
    into the left and right. */
std::array<float, 2> foldDownGains (const Speaker& speaker) noexcept;

/** A surround recording's channels folded down to stereo: into both inputs alike or, with
    twice as many channels as speakers, the left source's into the left input and the right
    source's into the right. */
ImpulseResponseSet foldDown (const std::vector<std::vector<float>>& channels, const SpeakerLayout& layout, double sampleRate);

/** Converts a recorded response's paths to another sample rate. */
ImpulseResponseSet resampleResponses (const ImpulseResponseSet& responses, double newRate);

/** Shapes a recorded response (already at the request's rate) by the
    request: Size plays it back slower or faster, so reflections arrive
    later or sooner as in a bigger or smaller room, with each band's level
    put back; each band's decay is then stretched or shortened to the
    requested RT60, and early reflections are balanced against the tail. With the measured decay and the default balance the response
    comes back unchanged, unless the request asks for a natural end (LoadedEnd) and the
    recording leaves a room that can still be heard. `sides` says where each path plays (see decayFor()),
    so the left and right outputs can decay differently. `atRate` is the recording the request
    plays (RecordedResponse::responsesFor()) or four of its channels, `part` which four.

    The result has `energy`, or, without it, shapedEnergy (recorded, atRate,
    request): right for the recording's own stereo paths. A surround
    recording's channels, shaped four at a time, all take the energy of its
    stereo paths. */
ImpulseResponseSet shapeRecordedResponse (ImpulseResponseSet atRate, const RecordedResponse& recorded,
                                          const ImpulseResponseRequest& request,
                                          const std::array<double, 4>& sides = stereoPathSides,
                                          std::optional<double> energy = std::nullopt, std::size_t part = 0);

/** The energy a recorded response is shaped to at the request's rate, given its
    stereo paths resampled to that rate (resampleResponses()). LoadedLevel::sessionRate
    gives 1. LoadedLevel::fileRate gives the resampled paths' energy times (file rate /
    session rate)^2, relative to the paths' energy at the file's rate (1, as loading
    leaves it). Resampling keeps the waveform, which at n times the rate has n times
    the samples, so n times the energy and n times the gain; this takes the gain back
    to what it was, so every band below both rates' Nyquist plays at the level it has
    at the file's rate: about fileRate / sessionRate going up a rate, while going down
    one what is above the new Nyquist is lost rather than made up for. At the file's
    own rate both give exactly 1. */
double shapedEnergy (const RecordedResponse& recorded, const ImpulseResponseSet& resampled, const ImpulseResponseRequest& request);

/** The mics of one lane at the spot a B-format response was captured: each picks
    up the recording as a first-order mic aimed and patterned as it asks (see
    virtualMicrophone()), delayed, inverted and panned equal power between the left
    and right outputs. Where they stand is the captured spot, whatever their places
    say: a recording holds the room heard from there alone. The recording is one
    source, so both inputs feed both outputs, as a stereo capture does.

    `ambiX` is the four channels W Y Z X at `sampleRate`, or eight for a room recorded
    with a source on each side (prepareSpotCapture()): then each mic hears the left
    input through the first four and the right input through the second, in true
    stereo. The mics with `slot` are
    returned, scaled so that all of `mics` together have the energy of `reference`
    (true-stereo paths at the same rate, as the main pair plays): `share` is the
    part of that energy this lane has, 0 when it has no mics. Allocates; never on
    the audio thread. */
struct SpotMics
{
    ImpulseResponseSet responses;
    double share = 0.0;
};

SpotMics spotMics (const std::vector<std::vector<float>>& ambiX, double sampleRate, const std::vector<VirtualMic>& mics,
                   int slot, const ImpulseResponseSet& reference);

/** A recording's channels (a B-format one's W Y Z X, say) at another sample rate. */
std::vector<std::vector<float>> resampleChannels (const std::vector<std::vector<float>>& channels, double fromRate, double toRate);

/** What a request's lane (micSlot) plays in a recorded room heard through mics at
    its captured spot: spotMics() on `ambiXAtRate` (request.spatial's channels at the
    request's rate), shaped as the room is (shapeRecordedResponse()), all the mics
    together at the level `stereoAtRate` (request.recorded's paths at that rate) is
    shaped to. Needs request.recorded and request.spatial. */
ImpulseResponseSet shapeSpotMics (const ImpulseResponseRequest& request, const ImpulseResponseSet& stereoAtRate,
                                  const std::vector<std::vector<float>>& ambiXAtRate);

/** The response a request asks for: the recorded one if it carries one,
    otherwise a synthesised bundled space. */
ImpulseResponseSet renderImpulseResponse (const ImpulseResponseRequest& request);

/** Measures RT60 per octave band from the Schroeder backward integral,
    fitted between -5 and -25 dB (T20, ISO 3382), after subtracting the noise
    floor. `paths` are summed by energy. */
std::array<float, 8> measureDecay (const std::array<std::vector<float>, 4>& paths, double sampleRate);

} // namespace drenched
