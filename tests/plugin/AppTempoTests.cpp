#include "PluginTestHelpers.h"

#include <ExportedIr.h>
#include <TempoSync.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <atomic>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

using namespace drenched;

/*  The standalone app's own tempo. No host gives the app one, so each of its sessions has
    one (UiIDs::tempo), and the notes for Pre-delay, Gate and Echo last as long as they do
    at it. In a host there is none, whatever the session says. */

namespace
{
    constexpr auto standalone = juce::AudioProcessor::wrapperType_Standalone;
    constexpr double rate = 48000.0;
    constexpr int block = 512;

    using Settings = std::vector<std::pair<const char*, float>>;

    /** What the app's own player says of where it is: the time, and no tempo. */
    struct NoTempo final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setTimeInSamples (0);
            info.setTimeInSeconds (0.0);
            return info;
        }
    };

    juce::MemoryBlock sessionOf (DrenchedProcessor& p)
    {
        juce::MemoryBlock session;
        p.getStateInformation (session);
        return session;
    }

    void open (DrenchedProcessor& p, const juce::MemoryBlock& session) { p.setStateInformation (session.getData(), static_cast<int> (session.getSize())); }

    /** A session as this version saves it, with something else for its tempo; void for none at all. */
    juce::MemoryBlock sessionWith (const juce::var& tempo)
    {
        testing::Plugin p (standalone);

        if (tempo.isVoid())
            p->getUiState().removeProperty (UiIDs::tempo, nullptr);
        else
            p->getUiState().setProperty (UiIDs::tempo, tempo, nullptr);

        return sessionOf (*p);
    }

    void set (DrenchedProcessor& p, const Settings& settings)
    {
        for (const auto& [id, value] : settings)
        {
            auto* parameter = p.getState().getParameter (id);
            REQUIRE (parameter != nullptr);
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        }

        ((juce::Timer&) p).timerCallback();
    }

    /** What becomes of a click, played long enough after the start for the pre-delay to have
        arrived where it is set. */
    std::vector<float> heard (DrenchedProcessor& p, const Settings& settings)
    {
        set (p, { { ParamIDs::mix, 100.0f } });
        set (p, settings);
        NoTempo head;
        p.setPlayHead (&head);
        p.setNonRealtime (true);
        p.setRateAndBufferSizeDetails (rate, block);
        p.prepareToPlay (rate, block);

        std::vector<float> out;
        juce::MidiBuffer midi;

        for (int n = 0; n < 140; ++n)
        {
            juce::AudioBuffer<float> buffer (2, block);
            buffer.clear();

            if (n == 40)
                for (int c = 0; c < 2; ++c)
                    buffer.setSample (c, 0, 1.0f);

            p.processBlock (buffer, midi);
            out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + block);
        }

        p.setPlayHead (nullptr);
        return out;
    }

    /** The same sound, but for rounding. */
    bool same (const std::vector<float>& a, const std::vector<float>& b)
    {
        double apart = 0.0, level = 0.0;

        for (size_t i = 0; i < a.size(); ++i)
        {
            const auto x = static_cast<double> (a[i]), y = static_cast<double> (b[i]);
            apart += (x - y) * (x - y);
            level += y * y;
        }

        REQUIRE (level > 1.0e-6);
        return apart < 1.0e-8 * level;
    }

    /** Each control that takes a note: the note, the same as milliseconds at 150 BPM, and
        other milliseconds, which it is set to while it takes the note. */
    struct Noted
    {
        const char* name;
        Settings note, sameMs, otherMs;
    };

    const std::vector<Noted>& controls()
    {
        static const std::vector<Noted> all {
            { "pre-delay",
              { { ParamIDs::predelaySync, 1.0f }, { ParamIDs::predelayNote, 6.0f }, { ParamIDs::predelay, 30.0f } }, // 1/16
              { { ParamIDs::predelay, 100.0f } },
              { { ParamIDs::predelay, 30.0f } } },
            { "gate",
              { { ParamIDs::gateNote, 9.0f }, { ParamIDs::gate, 700.0f } }, // 1/8
              { { ParamIDs::gate, 200.0f } },
              { { ParamIDs::gate, 700.0f } } },
            { "echo",
              { { ParamIDs::echo, 100.0f }, { ParamIDs::echoNote, 12.0f }, { ParamIDs::echoTime, 250.0f } }, // 1/4
              { { ParamIDs::echo, 100.0f }, { ParamIDs::echoTime, 400.0f } },
              { { ParamIDs::echo, 100.0f }, { ParamIDs::echoTime, 250.0f } } }
        };

        return all;
    }
}

TEST_CASE ("A session of the standalone app has a tempo of its own, saved with it", "[plugin][apptempo]")
{
    testing::Plugin app (standalone);
    CHECK (app->ownTempo() == tempoSync::usualOwn);
    CHECK (app->hostTempoBpm() == tempoSync::usualOwn); // which the window shows, before anything plays

    app->setOwnTempo (96.5);
    set (*app, {});
    CHECK (app->ownTempo() == 96.5);
    CHECK (app->hostTempoBpm() == 96.5);

    testing::Plugin other (standalone);
    open (*other, sessionOf (*app));
    set (*other, {});
    CHECK (other->ownTempo() == 96.5);
    CHECK (other->hostTempoBpm() == 96.5);

    SECTION ("no faster and no slower than it takes, and nothing that is no tempo")
    {
        for (const auto& [asked, given] : std::vector<std::pair<double, double>> { { 5.0, tempoSync::slowestOwn }, { 1200.0, tempoSync::fastestOwn } })
        {
            app->setOwnTempo (asked);
            CHECK (app->ownTempo() == given);
        }

        app->setOwnTempo (96.5);

        for (const auto asked : { 0.0, -90.0, 1.0e9, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() })
        {
            INFO (asked);
            app->setOwnTempo (asked);
            CHECK (app->ownTempo() == 96.5);
        }
    }

    SECTION ("a session from before the app had one has none, and neither has one with a damaged tempo")
    {
        for (const auto& tempo : { juce::var(), juce::var ("allegro"), juce::var (-3.0), juce::var (1.0e300), juce::var (std::numeric_limits<double>::quiet_NaN()) })
        {
            INFO (tempo.toString());
            open (*app, sessionWith (tempo));
            set (*app, {});
            CHECK (app->ownTempo() == 0.0);
            CHECK (app->hostTempoBpm() == 0.0);
        }

        open (*app, sessionWith (3000.0));
        CHECK (app->ownTempo() == tempoSync::fastestOwn);
    }

    SECTION ("in a host there is none")
    {
        testing::Plugin plugin;
        CHECK_FALSE (plugin->getUiState().hasProperty (UiIDs::tempo));
        plugin->setOwnTempo (96.5);
        CHECK_FALSE (plugin->getUiState().hasProperty (UiIDs::tempo));

        open (*plugin, sessionOf (*app)); // not even the one the app gave this session
        set (*plugin, {});
        CHECK_FALSE (plugin->ownTempo().has_value());
        CHECK (plugin->hostTempoBpm() == 0.0);
    }
}

TEST_CASE ("Notes in the standalone app last as long as they do at the session's tempo", "[plugin][apptempo]")
{
    const auto control = GENERATE (from_range (controls()));
    INFO (control.name);

    const auto played = [] (const juce::MemoryBlock& session, const Settings& settings, juce::AudioProcessor::WrapperType loadedAs = standalone)
    {
        testing::Plugin p (loadedAs);
        open (*p, session);
        return heard (*p, settings);
    };

    const auto at150 = sessionWith (150.0), before = sessionWith ({});
    const auto note = played (at150, control.note), otherMs = played (before, control.otherMs);
    CHECK (same (note, played (before, control.sameMs)));
    CHECK_FALSE (same (note, otherMs));

    // Another tempo, another length. Without one, as in a session from before the app had it
    // or in a host that gives none, the milliseconds count.
    CHECK_FALSE (same (note, played (sessionWith (100.0), control.note)));
    CHECK (same (played (before, control.note), otherMs));
    CHECK (same (played (at150, control.note, juce::AudioProcessor::wrapperType_VST3), otherMs));
}

TEST_CASE ("The standalone app's tempo can change while it plays", "[plugin][apptempo]")
{
    testing::Plugin p (standalone);
    set (*p, { { ParamIDs::echo, 100.0f }, { ParamIDs::echoNote, 12.0f } });
    p->setRateAndBufferSizeDetails (rate, block);
    p->prepareToPlay (rate, block);
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;

    for (const auto bpm : { 60.0, 187.25, 20.0 })
    {
        p->setOwnTempo (bpm);
        set (*p, {});
        buffer.clear();
        p->processBlock (buffer, midi);
        CHECK (p->hostTempoBpm() == bpm); // what the echoes go by from this block on
    }
}

TEST_CASE ("An impulse response saved from the standalone app has its notes at the session's tempo", "[plugin][apptempo][export]")
{
    const std::atomic<bool> goOn { false };

    const auto saved = [&] (const Settings& settings)
    {
        testing::Plugin p (standalone);
        p->setOwnTempo (150.0);
        set (*p, settings);
        p->setRateAndBufferSizeDetails (rate, block);
        p->prepareToPlay (rate, block);
        return ExportedIr (*p, ExportedIr::Kind::stereo).render (goOn);
    };

    const auto& gate = controls()[1];
    const auto note = saved (gate.note), sameMs = saved (gate.sameMs), otherMs = saved (gate.otherMs);
    REQUIRE (note.size() == 2);
    REQUIRE (note[0].size() == sameMs[0].size());
    CHECK (same (note[0], sameMs[0]));
    CHECK (note[0].size() < otherMs[0].size());
}
