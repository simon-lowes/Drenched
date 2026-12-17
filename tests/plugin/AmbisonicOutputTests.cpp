#include "PluginTestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using namespace drenched;

namespace
{
    using Set = juce::AudioChannelSet;

    /** Main input and output, the group outputs off, and the Ambisonic output as given. */
    juce::AudioProcessor::BusesLayout layoutWith (const DrenchedProcessor& p, Set main, Set ambisonic)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (Set::stereo());
        layout.outputBuses.add (main);

        while (layout.outputBuses.size() < p.getBusCount (false))
            layout.outputBuses.add (layout.outputBuses.size() == DrenchedProcessor::ambisonicBus ? ambisonic : Set::disabled());

        return layout;
    }

    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    /** A stereo impulse through a plugin with the layout given, in the space given at 50 %
        mix: every output channel of the block, main output first. */
    std::vector<std::vector<float>> play (Set main, Set ambisonic, const char* space, bool bypassed = false,
                                          const char* morphSpace = "", float morph = 0.0f)
    {
        testing::Plugin p;
        REQUIRE (testing::onMessageThread ([&] { return p->setBusesLayout (layoutWith (*p, main, ambisonic)); }));

        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, space, nullptr);
            p->getUiState().setProperty (UiIDs::morphSpace, morphSpace, nullptr);
            set (*p, ParamIDs::mix, 50.0f);
            set (*p, ParamIDs::morph, morph);
            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));

        const auto channels = std::max (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels());
        std::vector<std::vector<float>> out (static_cast<std::size_t> (p->getTotalNumOutputChannels()));
        juce::AudioBuffer<float> buffer (channels, 512);
        juce::MidiBuffer midi;
        juce::Random noise (3);

        for (int start = 0; start < 48000; start += 512)
        {
            buffer.clear();

            // A host may hand over the outputs past the main one holding anything.
            for (int c = 2; c < channels; ++c)
                for (int n = 0; n < 512; ++n)
                    buffer.setSample (c, n, noise.nextFloat() - 0.5f);

            if (start == 0)
            {
                buffer.setSample (0, 0, 1.0f);
                buffer.setSample (1, 0, 1.0f);
            }

            if (bypassed)
                p->processBlockBypassed (buffer, midi);
            else
                p->processBlock (buffer, midi);

            for (std::size_t c = 0; c < out.size(); ++c)
                for (int n = 0; n < 512; ++n)
                    out[c].push_back (buffer.getSample (static_cast<int> (c), n));
        }

        return out;
    }

    double worstDifference (const std::vector<float>& a, const std::vector<float>& b)
    {
        REQUIRE (a.size() == b.size());
        double worst = 0.0;

        for (std::size_t n = 0; n < a.size(); ++n)
            worst = std::max (worst, static_cast<double> (std::abs (a[n] - b[n])));

        return worst;
    }

    double energyOf (const std::vector<float>& channel)
    {
        double e = 0.0;

        for (auto s : channel)
            e += static_cast<double> (s) * s;

        return e;
    }
}

TEST_CASE ("The Ambisonic output is off until the host turns it on, then Ambisonic of first to third order beside any main output", "[plugin][host][layouts][ambisonic]")
{
    testing::Plugin p;

    // In the formats with outputs that can be off (not an Audio Unit or the standalone app),
    // it comes last, after the mic group outputs, so a host's routing to those holds.
    REQUIRE (p->getBusCount (false) == DrenchedProcessor::ambisonicBus + 1);
    CHECK (p->getBus (false, DrenchedProcessor::ambisonicBus)->getName() == "Ambisonic");
    CHECK_FALSE (p->getBus (false, DrenchedProcessor::ambisonicBus)->isEnabled());

    testing::onMessageThread ([&] { p->prepareToPlay (48000.0, 512); });
    CHECK (p->ambisonicOutputOrder() == 0);

    const auto supported = [&p] (Set main, Set ambisonic)
    {
        return testing::onMessageThread ([&] { return p->checkBusesLayoutSupported (layoutWith (*p, main, ambisonic)); });
    };

    for (const auto& main : { Set::mono(), Set::stereo(), Set::create5point1(), Set::create7point1point4(), Set::ambisonic (1), Set::ambisonic (3) })
    {
        INFO (main.getDescription());
        CHECK (supported (main, Set::disabled()));
        CHECK (supported (main, Set::ambisonic (1)));
        CHECK (supported (main, Set::ambisonic (2)));
        CHECK (supported (main, Set::ambisonic (3)));

        // Only Ambisonics, and only as far as the engine goes.
        CHECK_FALSE (supported (main, Set::stereo()));
        CHECK_FALSE (supported (main, Set::discreteChannels (4)));
        CHECK_FALSE (supported (main, Set::ambisonic (4)));
    }

    // It hears the input as the main output would if it were that layout: mono, stereo or
    // the same layout.
    const auto withInput = [&p] (Set in, Set main, Set ambisonic)
    {
        auto layout = layoutWith (*p, main, ambisonic);
        layout.inputBuses.getReference (0) = in;
        return testing::onMessageThread ([&] { return p->checkBusesLayoutSupported (layout); });
    };

    CHECK (withInput (Set::mono(), Set::create5point1(), Set::ambisonic (1)));
    CHECK (withInput (Set::ambisonic (1), Set::ambisonic (1), Set::ambisonic (1)));
    CHECK_FALSE (withInput (Set::create5point1(), Set::create5point1(), Set::ambisonic (1)));
    CHECK_FALSE (withInput (Set::ambisonic (3), Set::ambisonic (3), Set::ambisonic (1)));

    REQUIRE (testing::onMessageThread ([&] { return p->setBusesLayout (layoutWith (*p, Set::stereo(), Set::ambisonic (2))); }));
    testing::onMessageThread ([&] { p->prepareToPlay (48000.0, 512); });
    CHECK (p->ambisonicOutputOrder() == 2);
    CHECK (p->getTotalNumOutputChannels() == 2 + 9);
}

TEST_CASE ("The Ambisonic output plays what the main output would if set to Ambisonics, and the main output plays on unchanged", "[plugin][audio][ambisonic]")
{
    for (const auto* space : { "modelled-room", "algorithm-plate" })
        for (const auto order : { 1, 3 })
        {
            INFO (space << ", order " << order);
            const auto both = play (Set::stereo(), Set::ambisonic (order), space);
            const auto stereoOnly = play (Set::stereo(), Set::disabled(), space);
            const auto ambisonicMain = play (Set::ambisonic (order), Set::disabled(), space);
            const auto components = static_cast<std::size_t> ((order + 1) * (order + 1));

            REQUIRE (both.size() == 2 + components);
            REQUIRE (stereoOnly.size() == 2);
            REQUIRE (ambisonicMain.size() == components);

            // Turning the Ambisonic output on changes nothing on the main output.
            for (std::size_t c = 0; c < 2; ++c)
                CHECK (worstDifference (both[c], stereoOnly[c]) < 1.0e-6);

            // And the Ambisonic output is the room as the main output plays it in Ambisonics,
            // dry sound and all, with nothing left of what the host handed over.
            for (std::size_t c = 0; c < components; ++c)
            {
                INFO ("component " << c);
                CHECK (energyOf (both[2 + c]) > 0.0);
                CHECK (worstDifference (both[2 + c], ambisonicMain[c]) < 1.0e-5);
            }
        }
}

TEST_CASE ("Bypassed, the Ambisonic output plays the dry sound, encoded as the main output would", "[plugin][audio][ambisonic]")
{
    const auto both = play (Set::stereo(), Set::ambisonic (1), "modelled-room", true);
    const auto ambisonicMain = play (Set::ambisonic (1), Set::disabled(), "modelled-room", true);
    REQUIRE (both.size() == 6);

    for (std::size_t c = 0; c < 4; ++c)
        CHECK (worstDifference (both[2 + c], ambisonicMain[c]) < 1.0e-6);

    // The dry impulse is there, at time zero (no Low CPU latency), on W at least.
    CHECK (std::abs (both[2][0]) > 0.1f);
}

TEST_CASE ("With Morph up, the Ambisonic output fades to the morph space as the main output would in Ambisonics", "[plugin][audio][ambisonic][morph]")
{
    for (const auto morph : { 0.0f, 60.0f, 100.0f })
    {
        INFO ("morph " << morph);
        const auto both = play (Set::stereo(), Set::ambisonic (1), "modelled-room", false, "modelled-hall", morph);
        const auto stereoOnly = play (Set::stereo(), Set::disabled(), "modelled-room", false, "modelled-hall", morph);
        const auto ambisonicMain = play (Set::ambisonic (1), Set::disabled(), "modelled-room", false, "modelled-hall", morph);
        REQUIRE (both.size() == 6);

        for (std::size_t c = 0; c < 2; ++c)
            CHECK (worstDifference (both[c], stereoOnly[c]) < 1.0e-6);

        for (std::size_t c = 0; c < 4; ++c)
        {
            INFO ("component " << c);
            CHECK (worstDifference (both[2 + c], ambisonicMain[c]) < 1.0e-5);
        }
    }

    // And the morph space is really heard there: fully morphed, it isn't the chosen room.
    const auto chosen = play (Set::stereo(), Set::ambisonic (1), "modelled-room", false, "modelled-hall", 0.0f);
    const auto morphed = play (Set::stereo(), Set::ambisonic (1), "modelled-room", false, "modelled-hall", 100.0f);
    CHECK (worstDifference (chosen[2], morphed[2]) > 1.0e-3);
}
