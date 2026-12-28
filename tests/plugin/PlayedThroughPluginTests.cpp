#include "PluginTestHelpers.h"

#include <ExportedIr.h>
#include <Parameters.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cmath>
#include <set>
#include <vector>

using namespace drenched;

/*  What a sound is played through (drenched/PlayedThrough.h) stands in the room where the
    sound does, so the dry sound and the reverb both hear it from there. */

namespace
{
    using Set = juce::AudioChannelSet;
    using Thing = PlayedThrough::Thing;

    constexpr double rate = 48000.0;
    constexpr int block = 512;

    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        REQUIRE (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    /** A plugin that plays through the thing given, into a small modelled room. */
    struct Playing : testing::Plugin
    {
        Playing (Thing thing, float mix, const Set& channels = Set::stereo())
        {
            testing::onMessageThread ([&]
            {
                auto layout = processor->getBusesLayout();
                layout.inputBuses.getReference (0) = channels;
                layout.outputBuses.getReference (0) = channels;
                REQUIRE (processor->setBusesLayout (layout));
                processor->getUiState().setProperty (UiIDs::spaceId, "modelled-room", nullptr);
                set (*processor, ParamIDs::through, static_cast<float> (thing));
                set (*processor, ParamIDs::mix, mix);
                processor->prepareToPlay (rate, block);
            });

            REQUIRE (testing::builderIdle (*processor));
        }

        /** What comes out for the channels given, all of one length. */
        std::vector<std::vector<float>> play (const std::vector<std::vector<float>>& in, bool bypassedByHost = false)
        {
            juce::AudioBuffer<float> buffer (std::max (processor->getTotalNumInputChannels(), processor->getTotalNumOutputChannels()), block);
            juce::MidiBuffer midi;
            auto out = in;

            for (size_t from = 0; from + block <= in[0].size(); from += block)
            {
                buffer.clear();

                for (size_t ch = 0; ch < in.size(); ++ch)
                    buffer.copyFrom (static_cast<int> (ch), 0, in[ch].data() + from, block);

                if (bypassedByHost)
                    processor->processBlockBypassed (buffer, midi);
                else
                    processor->processBlock (buffer, midi);

                for (size_t ch = 0; ch < in.size(); ++ch)
                    std::copy_n (buffer.getReadPointer (static_cast<int> (ch)), block, out[ch].begin() + static_cast<std::ptrdiff_t> (from));
            }

            return out;
        }
    };

    /** Two seconds of noise on the left, and other noise on the right. */
    std::vector<std::vector<float>> twoNoises()
    {
        std::vector<std::vector<float>> sides { testing::noise (188 * block, 3), testing::noise (188 * block, 4) };

        for (auto& side : sides)
            for (auto& s : side)
                s *= 0.2f;

        return sides;
    }

    /** How loud the octave around a frequency is, once it has settled, in dB. */
    double octaveDb (const std::vector<float>& x, double centre)
    {
        const auto band = testing::octaveBand ({ x.begin() + static_cast<std::ptrdiff_t> (x.size() / 2), x.end() }, rate, centre);
        double power = 1.0e-20;

        for (const auto s : band)
            power += static_cast<double> (s) * s;

        return 10.0 * std::log10 (power);
    }

    float furthestApart (const std::vector<float>& a, const std::vector<float>& b, size_t from = 0, float scale = 1.0f)
    {
        auto most = 0.0f;

        for (auto n = from; n < a.size(); ++n)
            most = std::max (most, std::abs (a[n] - scale * b[n]));

        return most;
    }
}

TEST_CASE ("The dry sound and the reverb both hear what a sound is played through", "[plugin][through]")
{
    const auto mix = GENERATE (0.0f, 100.0f);
    const auto in = twoNoises();
    const auto off = Playing (Thing::nothing, mix).play (in);
    const auto telephone = Playing (Thing::telephone, mix).play (in);
    const auto change = [&] (double hz) { return octaveDb (telephone[0], hz) - octaveDb (off[0], hz); };
    INFO ("mix " << mix << ": 63 Hz " << change (63.0) << " dB, 1 kHz " << change (1000.0) << " dB, 12 kHz " << change (12000.0) << " dB");
    CHECK (std::abs (change (1000.0)) < 6.0);
    CHECK (change (63.0) < -20.0);
    CHECK (change (12000.0) < -20.0);

    // Off, it is out of the way altogether. One small loudspeaker plays the same into both ears.
    if (mix <= 0.0f)
    {
        CHECK (furthestApart (off[0], in[0], in[0].size() / 2) < 1.0e-6f);
        CHECK (furthestApart (telephone[0], telephone[1], in[0].size() / 2) < 1.0e-6f);
    }
}

TEST_CASE ("Bypassed, a sound comes through nothing", "[plugin][through]")
{
    const auto byHost = GENERATE (false, true);
    const auto in = twoNoises();
    Playing p (Thing::megaphone, 30.0f);

    if (! byHost)
        testing::onMessageThread ([&] { set (*p, ParamIDs::bypass, 1.0f); });

    const auto out = p.play (in, byHost);

    for (size_t side = 0; side < 2; ++side)
        CHECK (furthestApart (out[side], in[side], in[side].size() / 2) < 1.0e-6f);
}

TEST_CASE ("On an Ambisonic track a sound played through something stays where it was", "[plugin][through][ambisonic]")
{
    // 10 degrees to the left: all round, left, up and ahead.
    auto in = std::vector<std::vector<float>> (4, twoNoises()[0]);
    juce::FloatVectorOperations::multiply (in[1].data(), 0.17364818f, static_cast<int> (in[1].size()));
    juce::FloatVectorOperations::clear (in[2].data(), static_cast<int> (in[2].size()));
    juce::FloatVectorOperations::multiply (in[3].data(), 0.98480775f, static_cast<int> (in[3].size()));

    const auto out = Playing (Thing::megaphone, 0.0f, Set::ambisonic (1)).play (in);
    CHECK (furthestApart (out[0], in[0]) > 0.05f); // it does play through it
    CHECK (furthestApart (out[1], out[0], 0, 0.17364818f) < 1.0e-5f);
    CHECK (furthestApart (out[3], out[0], 0, 0.98480775f) < 1.0e-5f);
}

TEST_CASE ("A saved impulse response keeps a wall, which only filters, and leaves out a loudspeaker", "[plugin][through][export]")
{
    const std::atomic<bool> goOn { false };
    const auto saved = [&] (Thing thing) { Playing p (thing, 100.0f); return ExportedIr (*p, ExportedIr::Kind::stereo).render (goOn); };
    const auto off = saved (Thing::nothing), radio = saved (Thing::pocketRadio), wall = saved (Thing::wall);
    REQUIRE (off.size() == 2);
    REQUIRE (wall.size() == 2);
    CHECK (radio == off); // its curve bends loud sounds more than quiet ones, which no impulse response can hold

    const auto top = [] (const std::vector<float>& ir)
    {
        double power = 1.0e-20;

        for (const auto s : testing::octaveBand (ir, rate, 4000.0))
            power += static_cast<double> (s) * s;

        return 10.0 * std::log10 (power);
    };

    CHECK (top (wall[0]) < top (off[0]) - 20.0);
}

TEST_CASE ("Everything a sound can be played through has a name of its own", "[plugin][through]")
{
    testing::Plugin p;
    const auto* through = dynamic_cast<juce::AudioParameterChoice*> (p->getState().getParameter (ParamIDs::through));
    REQUIRE (through != nullptr);
    CHECK (through->choices.size() == static_cast<int> (PlayedThrough::numThings));
    CHECK (through->getIndex() == 0); // nothing, as every older session played

    std::set<juce::String> names;

    for (const auto& name : through->choices)
    {
        CHECK (name.isNotEmpty());
        CHECK (names.insert (name.toLowerCase()).second);
    }

    // In the engine's order, for a host's automation holds only the place.
    const auto nameOf = [&] (Thing thing) { return through->choices[static_cast<int> (thing)]; };
    CHECK (nameOf (Thing::telephone) == "Telephone");
    CHECK (nameOf (Thing::television) == "Old television");
    CHECK (nameOf (Thing::carRadio) == "Car radio");
    CHECK (nameOf (Thing::oldCinema) == "Old cinema");
    CHECK (nameOf (Thing::door) == "Closed door");
    CHECK (nameOf (Thing::water) == "Under water");
    CHECK (playedThrough::thingAt (24.0f) == Thing::water);
    CHECK (playedThrough::thingAt (300.0f) == Thing::water);
    CHECK (playedThrough::thingAt (-3.0f) == Thing::nothing);
}
