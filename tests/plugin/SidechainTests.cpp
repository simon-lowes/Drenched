#include "PluginTestHelpers.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

using namespace drenched;

namespace
{
    using Set = juce::AudioChannelSet;
    using Channels = std::vector<std::vector<float>>;

    constexpr int length = 48000;

    juce::AudioProcessor::BusesLayout layoutWith (const DrenchedProcessor& p, Set in, Set side, Set out, Set ambisonic = Set::disabled())
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (in);
        layout.inputBuses.add (side);
        layout.outputBuses.add (out);

        while (layout.outputBuses.size() < p.getBusCount (false))
            layout.outputBuses.add (layout.outputBuses.size() == DrenchedProcessor::ambisonicBus ? ambisonic : Set::disabled());

        return layout;
    }

    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    struct Setup
    {
        Set in, side, out;
        Set ambisonic = Set::disabled();
        int block = 512;
    };

    /** A second of noise through a modelled hall, all wet, with the sidechain silent for the
        first half and at the level given for the second: every channel put out. */
    Channels play (const Setup& setup, float ducking, bool fromSidechain, float sideLevel, float focus = 0.0f)
    {
        testing::Plugin p;
        REQUIRE (testing::onMessageThread ([&] { return p->setBusesLayout (layoutWith (*p, setup.in, setup.side, setup.out, setup.ambisonic)); }));

        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, "modelled-hall", nullptr);
            set (*p, ParamIDs::mix, 100.0f);
            set (*p, ParamIDs::ducking, ducking);
            set (*p, ParamIDs::duckFocus, focus);
            set (*p, ParamIDs::duckSidechain, fromSidechain ? 1.0f : 0.0f);
            p->prepareToPlay (48000.0, setup.block);
        });

        REQUIRE (testing::builderIdle (*p));

        const auto inputs = p->getTotalNumInputChannels(), outputs = p->getTotalNumOutputChannels();
        const auto mainInputs = p->getMainBusNumInputChannels();
        Channels played (static_cast<std::size_t> (outputs));
        juce::MidiBuffer midi;
        juce::Random noise (5);

        for (int start = 0; start < length; start += setup.block)
        {
            const auto n = std::min (setup.block, length - start);
            juce::AudioBuffer<float> buffer (std::max (inputs, outputs), n);
            buffer.clear();

            for (int i = 0; i < n; ++i)
            {
                for (int c = 0; c < mainInputs; ++c)
                    buffer.setSample (c, i, 0.5f * (noise.nextFloat() - 0.5f));

                for (int c = mainInputs; c < inputs; ++c)
                    buffer.setSample (c, i, start + i >= length / 2 ? sideLevel : 0.0f);
            }

            p->processBlock (buffer, midi);

            for (int c = 0; c < outputs; ++c)
                played[static_cast<std::size_t> (c)].insert (played[static_cast<std::size_t> (c)].end(), buffer.getReadPointer (c), buffer.getReadPointer (c) + n);
        }

        return played;
    }

    double energy (const std::vector<float>& signal, int from, int to)
    {
        double sum = 0.0;

        for (int i = from; i < to; ++i)
            sum += static_cast<double> (signal[static_cast<std::size_t> (i)]) * signal[static_cast<std::size_t> (i)];

        return sum;
    }
}

TEST_CASE ("The sidechain is off until the host turns it on, and takes any level it is given", "[sidechain]")
{
    testing::Plugin p;
    REQUIRE (p->getBusCount (true) == 2);
    REQUIRE_FALSE (p->getBus (true, DrenchedProcessor::sidechainBus)->isEnabled());
    CHECK (p->sidechainState() == "off");

    const auto supported = [&p] (Set in, Set side, Set out)
    {
        return testing::onMessageThread ([&] { return p->checkBusesLayoutSupported (layoutWith (*p, in, side, out)); });
    };

    for (const auto& out : { Set::mono(), Set::stereo(), Set::create5point1(), Set::create7point1point4(), Set::ambisonic (1) })
        for (const auto& side : { Set::disabled(), Set::mono(), Set::stereo() })
        {
            CHECK (supported (Set::mono(), side, out));
            CHECK (supported (Set::stereo(), side, out));
        }

    CHECK (supported (Set::create5point1(), Set::create5point1(), Set::create5point1()));
    CHECK_FALSE (supported (Set::stereo(), Set::create5point1(), Set::stereo()));
}

TEST_CASE ("Ducking follows the sidechain, which is never heard", "[sidechain]")
{
    // In some of these the sidechain comes in on a channel the output goes out on, and the
    // last block is longer than the stretches the plugin works in.
    const std::vector<Setup> setups {
        { Set::stereo(), Set::stereo(), Set::stereo() },
        { Set::mono(), Set::mono(), Set::stereo() },
        { Set::stereo(), Set::stereo(), Set::create5point1() },
        { Set::stereo(), Set::mono(), Set::stereo(), Set::ambisonic (1) },
        { Set::mono(), Set::stereo(), Set::stereo(), Set::disabled(), 5000 },
        { Set::mono(), Set::stereo(), Set::stereo(), Set::ambisonic (1), 5000 },
    };

    for (const auto& setup : setups)
    {
        INFO (setup.in.getDescription() << " in, " << setup.side.getDescription() << " sidechain, " << setup.out.getDescription()
              << " out, Ambisonic " << setup.ambisonic.getDescription() << ", blocks of " << setup.block);

        const auto open = play (setup, 0.0f, false, 0.0f);
        const auto ducked = play (setup, 100.0f, true, 0.7f);

        // Loud on the sidechain but not ducking, or ducking but silent there: as if neither were.
        CHECK (play (setup, 0.0f, true, 0.7f) == open);
        CHECK (play (setup, 100.0f, true, 0.0f) == open);

        for (std::size_t c = 0; c < open.size(); ++c)
        {
            INFO ("output " << c);
            CHECK (std::equal (ducked[c].begin(), ducked[c].begin() + length / 2, open[c].begin()));

            if (const auto before = energy (open[c], length * 3 / 4, length); before > 1.0e-6)
                CHECK (energy (ducked[c], length * 3 / 4, length) < 0.1 * before);
        }
    }
}

TEST_CASE ("Ducking from a sidechain that isn't connected ducks nothing, and without the setting it follows the input", "[sidechain]")
{
    const Setup off { Set::stereo(), Set::disabled(), Set::stereo() }, on { Set::stereo(), Set::stereo(), Set::stereo() };
    const auto open = play (off, 0.0f, false, 0.0f);

    CHECK (play (off, 100.0f, true, 0.0f) == open);

    const auto byInput = play (off, 100.0f, false, 0.0f);
    CHECK (energy (byInput[0], length / 2, length) < 0.5 * energy (open[0], length / 2, length));

    // A sidechain the host turned on but the setting doesn't ask for changes nothing.
    CHECK (play (on, 100.0f, false, 0.7f) == byInput);
}

TEST_CASE ("Ducking focus keeps to where the sidechain's sound is", "[sidechain]")
{
    // The steady level on the sidechain is all at the very bottom, so only the lows are turned down.
    for (const auto& setup : { Setup { Set::stereo(), Set::stereo(), Set::stereo() }, Setup { Set::mono(), Set::mono(), Set::stereo(), Set::ambisonic (1), 5000 } })
    {
        const auto open = play (setup, 0.0f, false, 0.0f);
        const auto whole = play (setup, 100.0f, true, 0.7f), focused = play (setup, 100.0f, true, 0.7f, 100.0f);

        CHECK (play (setup, 100.0f, true, 0.0f, 100.0f) == open);
        CHECK (play (setup, 0.0f, true, 0.7f, 100.0f) == open);

        for (std::size_t c = 0; c < open.size(); ++c)
        {
            const auto before = energy (open[c], length * 3 / 4, length);

            if (before <= 1.0e-6)
                continue;

            INFO ("output " << c);
            CHECK (energy (focused[c], length * 3 / 4, length) > 2.0 * energy (whole[c], length * 3 / 4, length));
            CHECK (energy (focused[c], length * 3 / 4, length) < before);
        }
    }
}
