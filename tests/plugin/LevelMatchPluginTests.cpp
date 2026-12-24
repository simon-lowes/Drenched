#include "PluginTestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

using namespace drenched;

namespace
{
    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        REQUIRE (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    /** How much louder the reverb is than the music-like noise fed to it, in dB. */
    double level (const char* space, bool matched)
    {
        DrenchedProcessor p;
        p.setNonRealtime (true);
        p.getUiState().setProperty (UiIDs::spaceId, space, nullptr);
        set (p, ParamIDs::levelMatch, matched ? 1.0f : 0.0f);
        set (p, ParamIDs::mix, 100.0f);
        juce::MemoryBlock session;
        p.getStateInformation (session);
        p.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
        p.setRateAndBufferSizeDetails (48000.0, 512);
        p.prepareToPlay (48000.0, 512);

        std::mt19937 random (3);
        std::normal_distribution<float> noise (0.0f, 0.02f);
        juce::AudioBuffer<float> buffer (std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), 512);
        juce::MidiBuffer midi;
        double in = 0.0, out = 0.0;
        float low = 0.0f;

        for (int block = 0; block < 600; ++block)
        {
            buffer.clear();

            for (int n = 0; n < 512; ++n)
            {
                low = 0.97f * low + noise (random);

                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample (ch, n, low + 0.2f * noise (random));
            }

            const auto sum = [&]
            {
                double total = 0.0;

                for (int ch = 0; ch < 2; ++ch)
                    for (int n = 0; n < 512; ++n)
                        total += static_cast<double> (buffer.getSample (ch, n)) * buffer.getSample (ch, n);

                return total;
            };

            if (block >= 300)
                in += sum();

            p.processBlock (buffer, midi);

            if (block >= 300)
                out += sum();
        }

        return 10.0 * std::log10 (out / in);
    }
}

TEST_CASE ("Level match plays the loudest and quietest spaces about as loud as each other", "[plugin][levelmatch]")
{
    // Off, the way spaces have always played.
    CHECK (level ("hoffmann-kiln", false) - level ("arvedi-auditorium", false) > 10.0);

    for (const auto* space : { "hoffmann-kiln", "arvedi-auditorium", "stpauls-ortf", "modelled-hall" })
    {
        const auto matched = level (space, true);
        CAPTURE (space, matched);
        CHECK (std::abs (matched) < 2.0);
    }

    // Algorithms play their late field with the living tail, which is matched as it plays.
    for (const auto* space : { "algorithm-plate", "algorithm-room", "algorithm-chamber", "algorithm-ambience", "algorithm-hall" })
    {
        const auto matched = level (space, true);
        CAPTURE (space, matched);
        CHECK (std::abs (matched) < 2.0);
    }
}

TEST_CASE ("A preset leaves Level match as the project has it", "[plugin][levelmatch][presets]")
{
    DrenchedProcessor p;
    const auto off = p.currentSettings().createCopy();
    set (p, ParamIDs::levelMatch, 1.0f);
    p.playPreset (off);
    CHECK (p.getState().getRawParameterValue (ParamIDs::levelMatch)->load() == 1.0f);
}
