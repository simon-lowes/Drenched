#include "drenched/PlayedRoom.h"

#include "Denormals.h"

#include <algorithm>

namespace drenched
{

namespace
{

bool plays (const PlayedRoom& room) noexcept { return room.convolved != nullptr && room.gain != 0.0f; }
bool tailPlays (const PlayedRoom& room) noexcept { return room.tail.valid && room.living > 0.0f; }

void add (ImpulseResponseSet& to, const ImpulseResponseSet& responses, float gain)
{
    for (std::size_t p = 0; p < to.paths.size(); ++p)
        for (std::size_t n = 0; n < std::min (to.length(), responses.paths[p].size()); ++n)
            to.paths[p][n] += gain * responses.paths[p][n];
}

/** What the room's kernel convolves, its two parts each at its level. */
void addConvolved (ImpulseResponseSet& to, const PlayedRoom& room)
{
    add (to, *room.convolved, room.gain * room.late);

    if (room.splitSeconds <= 0.0)
        return;

    const auto shares = lateShares (room.convolved->sampleRate, room.splitSeconds);
    const auto more = room.gain * (room.early - room.late);

    for (std::size_t p = 0; p < to.paths.size(); ++p)
        for (std::size_t n = 0; n < std::min ({ to.length(), room.convolved->paths[p].size(), shares.size() }); ++n)
            to.paths[p][n] += more * (1.0f - shares[n]) * room.convolved->paths[p][n];
}

} // namespace

std::vector<ImpulseResponseSet> playedTogether (const std::vector<PlayedRoom>& rooms, float movement, float movementRateHz)
{
    const ScopedFlushDenormals flush;
    ImpulseResponseSet sum;
    std::size_t length = 0;
    auto living = false;

    for (const auto& room : rooms)
    {
        if (! plays (room))
            continue;

        sum.sampleRate = room.convolved->sampleRate;
        length = std::max (length, room.convolved->length());

        if (tailPlays (room))
        {
            living = true;
            length = std::max (length, static_cast<std::size_t> (room.tail.ringSeconds() * room.tail.sampleRate));
        }
    }

    length = std::min (length, static_cast<std::size_t> (playedSeconds * sum.sampleRate));

    if (length == 0)
        return {};

    for (auto& path : sum.paths)
        path.assign (length, 0.0f);

    for (const auto& room : rooms)
        if (plays (room))
            addConvolved (sum, room);

    const auto moves = living && movement > 0.0f && movementRateHz > 0.0f;
    std::vector<ImpulseResponseSet> answers (moves ? 3 : 1, sum);

    for (std::size_t a = 0; a < answers.size(); ++a)
    {
        // A third of a turn apart, and once the movement has reached its depth.
        const auto moved = moves ? 0.1 + static_cast<double> (a) / (3.0 * static_cast<double> (movementRateHz)) : 0.0;

        for (const auto& room : rooms)
            if (plays (room) && tailPlays (room))
                add (answers[a], livingTailResponse (room.tail, length, moves ? movement : 0.0f, movementRateHz, moved), room.gain * room.living * room.late);
    }

    return answers;
}

} // namespace drenched
