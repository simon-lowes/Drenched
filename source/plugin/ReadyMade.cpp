#include "ReadyMade.h"

#include "Library.h"
#include "Parameters.h"

#include <drenched/Spaces.h>

#include <array>

namespace drenched::readyMade
{

namespace
{
    namespace id = ParamIDs;

    struct Voice
    {
        std::array<float, 8> decay {};
        float predelay = 0.0f, diffusion = 70.0f, density = 50.0f;
    };

    /** What choosing the space in the interface sets: its decay, pre-delay and character. */
    Voice voiceOf (const juce::String& spaceId)
    {
        for (const auto& space : bundledSpaces)
            if (spaceId == space.id)
                return { space.decaySeconds, space.predelayMs };

        for (const auto& algorithm : algorithmSpaces)
            if (spaceId == algorithm.id)
                return { algorithm.decaySeconds, algorithm.predelayMs, algorithm.diffusionPercent, algorithm.densityPercent };

        Voice voice;

        if (const auto* space = library::find (spaceId))
        {
            for (int band = 0; band < 8; ++band)
                voice.decay[static_cast<size_t> (band)] = static_cast<float> (space->info["bands"][band]);

            voice.predelay = static_cast<float> (space->info["pre"]);
        }

        return voice;
    }

    /** The place of a note in Pre-delay note, Gate note and Echo note, by its name. The milliseconds
        beside it, the same note at 120 BPM, play where the host gives no tempo. */
    float note (const char* name)
    {
        for (int place = 1; place < tempoSync::numNotes; ++place)
            if (juce::String (tempoSync::notes[static_cast<size_t> (place)].name) == name)
                return static_cast<float> (place);

        jassertfalse;
        return 0.0f;
    }

    using Thing = PlayedThrough::Thing;

    /** What the sound is played through, as the parameter holds it. */
    constexpr float out (Thing thing) { return static_cast<float> (thing); }
}

const std::vector<ReadyMade>& all()
{
    static const std::vector<ReadyMade> presets {
        { "Vocals", "Vocal plate", "algorithm-plate", 0.8f,
          { { id::mix, 20.0f }, { id::predelay, 30.0f }, { id::wetLowCut, 180.0f }, { id::wetHighCut, 9000.0f }, { id::deEss, 50.0f } } },
        { "Vocals", "Short vocal plate", "algorithm-plate", 0.45f,
          { { id::mix, 18.0f }, { id::predelay, 15.0f }, { id::wetLowCut, 200.0f }, { id::wetHighCut, 11000.0f }, { id::deEss, 50.0f } } },
        { "Vocals", "Lead vocal in a hall", "detmold-konzerthaus", 1.0f,
          { { id::mix, 16.0f }, { id::predelay, 45.0f }, { id::wetLowCut, 200.0f }, { id::ducking, 35.0f }, { id::duckReturn, 350.0f } } },
        { "Vocals", "Slow ballad", "algorithm-hall", 1.3f,
          { { id::mix, 22.0f }, { id::predelay, 60.0f }, { id::wetLowCut, 180.0f }, { id::wetHighCut, 8000.0f }, { id::ducking, 40.0f }, { id::duckReturn, 500.0f }, { id::deEss, 40.0f } } },
        { "Vocals", "Big hall that makes way", "algorithm-hall", 1.2f,
          { { id::mix, 28.0f }, { id::predelay, 40.0f }, { id::wetLowCut, 150.0f }, { id::ducking, 60.0f }, { id::duckReturn, 400.0f }, { id::duckFocus, 100.0f } } },
        { "Vocals", "Vocal hall in time", "algorithm-hall", 0.9f,
          { { id::mix, 20.0f }, { id::predelay, 62.0f }, { id::predelaySync, 1.0f }, { id::predelayNote, note ("1/32") }, { id::wetLowCut, 180.0f }, { id::wetHighCut, 9000.0f } } },
        { "Vocals", "Vocal echoes, a dotted eighth", "algorithm-plate", 0.8f,
          { { id::mix, 18.0f }, { id::wetLowCut, 200.0f }, { id::wetHighCut, 8000.0f }, { id::deEss, 50.0f },
            { id::echo, 45.0f }, { id::echoTime, 375.0f }, { id::echoNote, note ("1/8D") } } },
        { "Vocals", "Telephone verse", "algorithm-plate", 0.5f,
          { { id::through, out (Thing::telephone) }, { id::mix, 10.0f }, { id::predelay, 15.0f }, { id::wetLowCut, 200.0f } } },
        { "Vocals", "Close and intimate", "elveden-smoking-room", 0.8f,
          { { id::mix, 14.0f }, { id::predelay, 5.0f }, { id::wetLowCut, 150.0f } } },
        { "Vocals", "Backing vocals, set back", "algorithm-chamber", 1.0f,
          { { id::mix, 30.0f }, { id::wetLowCut, 200.0f }, { id::wetHighCut, 7500.0f }, { id::width, 130.0f }, { id::distance, 60.0f } } },

        { "Drums", "Tight drum room", "york-genesis-studio", 1.0f, { { id::mix, 25.0f } } },
        { "Drums", "Live drum room", "anu-studio-wood", 1.0f, { { id::mix, 28.0f }, { id::wetLowCut, 60.0f } } },
        { "Drums", "Snare plate", "algorithm-plate", 0.5f,
          { { id::mix, 20.0f }, { id::predelay, 8.0f }, { id::wetLowCut, 250.0f } } },
        { "Drums", "Gated drums", "anu-studio-wood", 2.0f, { { id::mix, 38.0f }, { id::gate, 280.0f } } },
        { "Drums", "Gated drums, an eighth note", "anu-studio-wood", 2.0f,
          { { id::mix, 38.0f }, { id::gate, 250.0f }, { id::gateNote, note ("1/8") } } },
        { "Drums", "Gated snare, a quarter note", "algorithm-plate", 1.5f,
          { { id::mix, 32.0f }, { id::wetLowCut, 200.0f }, { id::gate, 500.0f }, { id::gateNote, note ("1/4") } } },
        { "Drums", "Drums in a stairwell", "york-stairwell", 0.7f, { { id::mix, 22.0f }, { id::wetLowCut, 120.0f } } },
        { "Drums", "Crushed drum room", "anu-studio-wood", 0.8f,
          { { id::mix, 26.0f }, { id::wetLowCut, 90.0f }, { id::wetHighCut, 7000.0f }, { id::drive, 75.0f } } },
        { "Drums", "Air on the overheads", "algorithm-ambience", 1.0f, { { id::mix, 20.0f }, { id::wetLowCut, 150.0f } } },
        { "Drums", "Drums on a pocket radio", "york-genesis-studio", 1.0f, { { id::through, out (Thing::pocketRadio) }, { id::mix, 12.0f } } },

        { "Instruments", "Grand piano in a hall", "stpauls-ortf", 0.9f, { { id::mix, 18.0f }, { id::predelay, 20.0f } } },
        { "Instruments", "Acoustic guitar in a studio", "maida-vale-5", 1.2f, { { id::mix, 20.0f }, { id::wetLowCut, 100.0f } } },
        { "Instruments", "Electric guitar in a big room", "aachen-lecture", 1.0f,
          { { id::mix, 20.0f }, { id::wetLowCut, 120.0f }, { id::wetHighCut, 8000.0f } } },
        { "Instruments", "Guitar amplifier in a studio", "maida-vale-4", 1.0f, { { id::through, out (Thing::guitarAmplifier) }, { id::mix, 22.0f } } },
        { "Instruments", "Guitar echoes, a quarter note", "algorithm-hall", 0.8f,
          { { id::mix, 24.0f }, { id::wetLowCut, 180.0f }, { id::wetHighCut, 7000.0f },
            { id::echo, 55.0f }, { id::echoTime, 500.0f }, { id::echoNote, note ("1/4") } } },
        { "Instruments", "Electric piano in a warm chamber", "algorithm-chamber", 1.0f,
          { { id::mix, 22.0f }, { id::wetLowCut, 150.0f }, { id::wetHighCut, 7000.0f }, { id::drive, 35.0f } } },
        { "Instruments", "String section", "arvedi-auditorium", 1.0f, { { id::mix, 28.0f }, { id::predelay, 15.0f } } },
        { "Instruments", "Wide synth pad", "modelled-hall", 1.6f,
          { { id::mix, 40.0f }, { id::wetLowCut, 150.0f }, { id::width, 150.0f }, { id::living, 50.0f }, { id::movement, 40.0f } } },

        { "Orchestra and choir", "Orchestra, near the stage", "wdr-large-ortf", 1.0f, { { id::mix, 30.0f }, { id::predelay, 20.0f } } },
        { "Orchestra and choir", "Orchestra, back of the hall", "detmold-konzerthaus-mid", 1.1f,
          { { id::mix, 45.0f }, { id::earlyLate, 65.0f }, { id::distance, 75.0f } } },
        { "Orchestra and choir", "Chamber group", "york-jacklyons", 0.85f, { { id::mix, 25.0f } } },
        { "Orchestra and choir", "Choir in a chapel", "stalbans-lady", 1.0f, { { id::mix, 35.0f } } },
        { "Orchestra and choir", "Cathedral choir", "york-minster", 0.9f,
          { { id::mix, 38.0f }, { id::predelay, 35.0f }, { id::wetLowCut, 120.0f } } },

        { "Film and dialogue", "Office", "aachen-office", 1.0f, { { id::mix, 22.0f } } },
        { "Film and dialogue", "Furnished room", "motus-furnished", 1.0f, { { id::mix, 22.0f } } },
        { "Film and dialogue", "Church interior", "heslington-church", 1.0f, { { id::mix, 35.0f } } },
        { "Film and dialogue", "Church under dialogue", "heslington-church", 1.0f,
          { { id::mix, 38.0f }, { id::ducking, 55.0f }, { id::duckReturn, 600.0f }, { id::duckFocus, 100.0f } } },
        { "Film and dialogue", "Railway tunnel", "edinburgh-tunnel", 1.0f, { { id::mix, 45.0f } } },
        { "Film and dialogue", "Courtyard", "york-alcuin-courtyard", 1.0f, { { id::mix, 25.0f } } },
        { "Film and dialogue", "Sports hall", "york-sports-hall", 0.8f, { { id::mix, 40.0f }, { id::wetLowCut, 120.0f } } },

        // Through something, and into the room it stands in. A door, a wall or a parked car only filters,
        // so for those the room can as well be the one behind it: a hall from its foyer, a club from the street.
        { "Played through something", "Voice on the telephone", "aachen-office", 1.0f, { { id::through, out (Thing::telephone) }, { id::mix, 5.0f } } },
        { "Played through something", "Call on a mobile phone's loudspeaker", "motus-furnished", 1.0f,
          { { id::through, out (Thing::mobilePhone) }, { id::mix, 22.0f } } },
        { "Played through something", "Message on the answering machine", "motus-furnished", 1.0f,
          { { id::through, out (Thing::answeringMachine) }, { id::mix, 16.0f } } },
        { "Played through something", "Intercom at the gate", "york-alcuin-courtyard", 0.8f, { { id::through, out (Thing::intercom) }, { id::mix, 14.0f } } },
        { "Played through something", "Walkie-talkie in a tunnel", "edinburgh-tunnel", 1.0f, { { id::through, out (Thing::walkieTalkie) }, { id::mix, 35.0f } } },
        { "Played through something", "Radio in the kitchen", "motus-bare", 0.35f, { { id::through, out (Thing::pocketRadio) }, { id::mix, 30.0f } } },
        { "Played through something", "Valve radio in the front room", "motus-furnished", 1.0f, { { id::through, out (Thing::valveRadio) }, { id::mix, 24.0f } } },
        { "Played through something", "Gramophone in the smoking room", "elveden-smoking-room", 1.0f, { { id::through, out (Thing::gramophone) }, { id::mix, 28.0f } } },
        { "Played through something", "Jukebox across the bar", "anu-studio-wood", 0.7f, { { id::through, out (Thing::jukebox) }, { id::mix, 35.0f } } },
        { "Played through something", "Old film at the cinema", "detmold-sommertheater", 1.0f, { { id::through, out (Thing::oldCinema) }, { id::mix, 32.0f } } },
        { "Played through something", "Announcement in the station", "york-sports-hall", 0.6f, { { id::through, out (Thing::stationLoudspeaker) }, { id::mix, 55.0f } } },
        { "Played through something", "Announcement in the cabin", "algorithm-ambience", 1.0f, { { id::through, out (Thing::cabinLoudspeaker) }, { id::mix, 18.0f } } },
        { "Played through something", "Megaphone across the courtyard", "york-alcuin-courtyard", 1.0f, { { id::through, out (Thing::megaphone) }, { id::mix, 40.0f } } },
        { "Played through something", "Behind a closed door", "aachen-office", 1.0f, { { id::through, out (Thing::door) }, { id::mix, 30.0f } } },
        { "Played through something", "Orchestra, from the foyer", "detmold-konzerthaus-mid", 1.0f, { { id::through, out (Thing::door) }, { id::mix, 70.0f } } },
        { "Played through something", "Club, from the street", "spokane-club", 0.6f, { { id::through, out (Thing::wall) }, { id::mix, 60.0f } } },
        { "Played through something", "Party in the flat upstairs", "motus-furnished", 1.0f, { { id::through, out (Thing::ceiling) }, { id::mix, 40.0f } } },
        { "Played through something", "Music from a parked car", "york-alcuin-courtyard", 0.8f, { { id::through, out (Thing::parkedCar) }, { id::mix, 25.0f } } },
        { "Played through something", "Under water", "modelled-chapel", 0.6f,
          { { id::through, out (Thing::water) }, { id::mix, 50.0f }, { id::living, 60.0f }, { id::movement, 70.0f } } },

        { "Effects", "Reverse swell", "modelled-hall", 1.0f, { { id::mix, 60.0f }, { id::predelay, 0.0f }, { id::reverse, 1.0f } } },
        { "Effects", "Reverse swell, a quarter note", "modelled-hall", 1.0f,
          { { id::mix, 60.0f }, { id::predelay, 0.0f }, { id::reverse, 1.0f }, { id::gate, 500.0f }, { id::gateNote, note ("1/4") } } },
        { "Effects", "Reverse swell, a half note", "modelled-hall", 1.4f,
          { { id::mix, 60.0f }, { id::predelay, 0.0f }, { id::reverse, 1.0f }, { id::gate, 1000.0f }, { id::gateNote, note ("1/2") } } },
        { "Effects", "Slow bloom", "stpauls-hall", 1.8f, { { id::mix, 50.0f }, { id::attack, 350.0f } } },
        { "Effects", "Shimmer", "modelled-chapel", 1.5f,
          { { id::mix, 45.0f }, { id::wetLowCut, 200.0f }, { id::living, 80.0f }, { id::shimmer, 45.0f } } },
        { "Effects", "Reactor hall", "r1-reactor", 1.0f, { { id::mix, 50.0f }, { id::wetLowCut, 100.0f } } },
        { "Effects", "Endless stone", "hamilton-mausoleum", 1.0f, { { id::mix, 55.0f }, { id::wetLowCut, 150.0f } } },
    };

    return presets;
}

const ReadyMade* find (const juce::String& name)
{
    for (const auto& preset : all())
        if (name == preset.name)
            return &preset;

    return nullptr;
}

juce::ValueTree settings (const ReadyMade& preset)
{
    juce::ValueTree tree (SceneIDs::scene);
    const auto voice = voiceOf (preset.spaceId);

    for (size_t band = 0; band < voice.decay.size(); ++band)
    {
        const auto seconds = juce::jlimit (0.1f, 20.0f, voice.decay[band] * preset.decay);
        tree.setProperty (id::decay[band], seconds, nullptr);
        tree.setProperty (id::decayRight[band], seconds, nullptr);
    }

    tree.setProperty (id::predelay, voice.predelay, nullptr);
    tree.setProperty (id::diffusion, voice.diffusion, nullptr);
    tree.setProperty (id::density, voice.density, nullptr);

    for (const auto& [parameter, value] : preset.values)
        tree.setProperty (parameter, value, nullptr);

    tree.setProperty (SceneIDs::spaceId, preset.spaceId, nullptr);
    tree.setProperty (SceneIDs::morphSpace, "", nullptr);
    tree.setProperty (SceneIDs::spots, "", nullptr);
    tree.setProperty (SceneIDs::keepsRig, true, nullptr); // and none, so it plays without mics
    return tree;
}

} // namespace drenched::readyMade
