#pragma once

#include <cstddef>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace drenched
{

/** A sweep to take to a room without Drenched: a sound file to play there from any speaker,
    while any recorder, with as many microphones as wanted, records it.

    For each speaker it holds a short falling chirp, a pause, the sweep, its ring-out, then
    the same chirp again. The chirps are what finds the sweep in the recording, however long
    that runs before and after. How far apart they are played says which sweep it is, and how
    far apart they were recorded says how much faster or slower the recorder's clock runs
    than the player's, which would smear the response if it were left. */
struct SweepFile
{
    static constexpr double sampleRate = 48000.0;

    double sweepSeconds = 10.0; // 5, 10 or 20
    double tailSeconds = 6.0;   // 3, 6 or 12: longer than the room's decay
    int speakers = 1;           // or 2: the left speaker, then the right
};

/** The sound to save, a channel for each speaker. Throws std::invalid_argument for lengths
    that aren't among those above, which extractSweep() couldn't recognise. */
std::vector<std::vector<float>> sweepFileSignal (const SweepFile& file);

/** Why a recording gave no response, in words for the person who made it. */
struct SweepProblem : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

/** A recording to look for the sweep in, read a stretch at a time as it may be long. */
struct SweepRecording
{
    double sampleRate = 0.0;
    std::size_t channels = 0, length = 0;

    /** Whether they are all one microphone's, as in B-format: then none is left out. */
    bool together = false;

    /** Fills each vector that isn't empty with that channel's samples from `start` on.
        False if they can't be read. Never asked for any past the end. */
    std::function<bool (std::size_t start, std::vector<std::vector<float>>& into)> read;
};

/** A room's response to a sweep played in it. */
struct SweepResponse
{
    /** At SweepFile::sampleRate, all the same length and scaled alike: one for each
        microphone with the left speaker playing and then, if it played, with the right. */
    std::vector<std::vector<float>> channels;
    int speakers = 0;

    /** Which of the recording's channels these are: those that heard the sweep. */
    std::vector<std::size_t> microphones;

    double clockPartsPerMillion = 0.0; // how much faster the recorder's clock ran than the player's
    double levelChangeDb = 0.0;        // the chirps' level over the sweep's: 0 unless something set its own level
    double rangeDb = 0.0;              // how far the response stands over what it ends in

    /** What there is to say about a response that could be better, for the person who
        recorded it. Empty when there is nothing. */
    std::string remark;
};

/** Finds the sweep in a recording and works out the room's response to it. Where it was
    played several times, the clearest that didn't clip is used. Throws SweepProblem if none
    can be. Allocates and reads the whole recording, so never on the audio thread. `goOn` is
    told now and then how far it has come, from 0 to 1, and answers whether to go on: if not,
    the response is empty. */
SweepResponse extractSweep (const SweepRecording& recording, const std::function<bool (double progress)>& goOn = {});

} // namespace drenched
