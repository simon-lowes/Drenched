#include "PluginTestHelpers.h"

#include <TypedValues.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>

using namespace drenched;

/*  Hosts show each control by its name and its value as text (automation lanes, generic
    editors, control surfaces) and let people type a value in. The names must tell controls
    apart even where a host has room for only a few characters, the text must read back as
    the value it shows, and a typed value must mean what it would in the plugin's own fields.
    Some hosts also show the controls in folders, and some hand a controller pages of them. */

namespace
{
    juce::RangedAudioParameter& find (DrenchedProcessor& p, const juce::String& id)
    {
        auto* found = dynamic_cast<juce::RangedAudioParameter*> (p.getState().getParameter (id));
        REQUIRE (found != nullptr);
        return *found;
    }
}

TEST_CASE ("Typed numbers read as the interface reads them", "[plugin][hosttext]")
{
    const auto numbers = [] (const juce::String& text, bool thousands)
    {
        std::vector<float> found;
        for (auto v : typed::numbers (text, thousands))
            found.push_back (v);
        return found;
    };

    CHECK (numbers ("1,5", false) == std::vector<float> { 1.5f });
    CHECK (numbers ("1,234,567", true) == std::vector<float> { 1234567.0f });
    CHECK (numbers ("12 000 Hz", true) == std::vector<float> { 12000.0f });
    CHECK (numbers ("12 000 Hz", false) == std::vector<float> { 12.0f, 0.0f });
    CHECK (numbers (juce::CharPointer_UTF8 ("\xe2\x88\x92" "3,5 dB"), false) == std::vector<float> { -3.5f });
    CHECK (numbers (juce::CharPointer_UTF8 ("\xe2\x80\x93" "2"), false) == std::vector<float> { -2.0f });
    CHECK (numbers ("-.5", false) == std::vector<float> { -0.5f });
    CHECK (numbers ("5.", false) == std::vector<float> { 5.0f });
    CHECK (numbers ("30 / 70", false) == std::vector<float> { 30.0f, 70.0f });
    CHECK (numbers ("1.5, 2", false) == std::vector<float> { 1.5f, 2.0f });
    CHECK (numbers ("-", false).empty());
    CHECK (numbers ("Off", false).empty());
    CHECK (numbers ("", true).empty());
}

TEST_CASE ("Every control's text in a host reads back as the value it shows", "[plugin][hosttext]")
{
    testing::Plugin p;

    for (auto* param : p->getParameters())
    {
        auto& ranged = *dynamic_cast<juce::RangedAudioParameter*> (param);
        const auto& range = ranged.getNormalisableRange();
        const auto across = ranged.getParameterID() == ParamIDs::listenerX || ranged.getParameterID() == ParamIDs::sourceX;

        // Shown to the nearest step, or the nearest percent off centre.
        const auto shownTo = std::max (range.interval, across ? 0.5f : 0.0f) + 1.0e-4f * (range.end - range.start);

        for (int i = 0; i <= 200; ++i)
        {
            const auto shown = ranged.convertFrom0to1 (static_cast<float> (i) / 200.0f);

            for (const auto& text : { param->getText (ranged.convertTo0to1 (shown), 0),
                                      param->getText (ranged.convertTo0to1 (shown), 0) + " " + param->getLabel(),
                                      param->getText (ranged.convertTo0to1 (shown), 0) + param->getLabel(),
                                      param->getText (ranged.convertTo0to1 (shown), 8) })
            {
                const auto read = ranged.convertFrom0to1 (param->getValueForText (text));
                INFO (param->getName (100) << ": " << shown << " shown as '" << text << "' read as " << read);
                CHECK (std::abs (read - shown) <= shownTo);
            }

            CHECK (param->getText (ranged.convertTo0to1 (shown), 8).length() <= 8);
        }
    }
}

TEST_CASE ("A value typed into a host means what it would in the plugin", "[plugin][hosttext]")
{
    testing::Plugin p;
    const auto minus = juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92"));

    struct Case { const char* id; juce::String typed; float wanted; };

    const Case cases[] {
        { ParamIDs::wetHighCut, "14 kHz", 14000.0f }, { ParamIDs::wetHighCut, "14k", 14000.0f },
        { ParamIDs::wetHighCut, "14", 14000.0f }, { ParamIDs::wetHighCut, "8,5 kHz", 8500.0f },
        { ParamIDs::wetHighCut, "12 000", 12000.0f }, { ParamIDs::wetHighCut, "12,000 Hz", 12000.0f },
        { ParamIDs::wetHighCut, "800 Hz", 1000.0f }, { ParamIDs::wetHighCut, "800", 1000.0f },
        { ParamIDs::crossover, "0,5 kHz", 500.0f }, { ParamIDs::crossover, "1k", 1000.0f },
        { ParamIDs::wetLowCut, "120", 120.0f }, { ParamIDs::eqFrequency[2], "2.5 kHz", 2500.0f },
        { ParamIDs::predelay, "0,1 s", 100.0f }, { ParamIDs::predelay, ".05 s", 50.0f },
        { ParamIDs::predelay, "12 ms", 12.0f }, { ParamIDs::predelay, "2 seconds", 250.0f },
        { ParamIDs::gate, "1,5 s", 1500.0f }, { ParamIDs::gate, "1,200 ms", 1200.0f }, { ParamIDs::gate, "1 200", 1200.0f },
        { ParamIDs::directDelay, "2,5", 2.5f },
        { ParamIDs::decay[4], "1,5", 1.5f }, { ParamIDs::decay[4], "800 ms", 0.8f }, { ParamIDs::decay[4], ".5", 0.5f },
        { ParamIDs::decayRight[0], "2.5 s", 2.5f }, { ParamIDs::movementRate, "0,7 Hz", 0.7f },
        { ParamIDs::brightness, minus + "3,5 dB", -3.5f }, { ParamIDs::brightness, juce::CharPointer_UTF8 ("\xe2\x80\x93" "2"), -2.0f },
        { ParamIDs::output, "-6", -6.0f }, { ParamIDs::earlyLate, "30 / 70", 70.0f },
        { ParamIDs::mix, "off", 0.0f }, { ParamIDs::gate, "Off", 0.0f }, { ParamIDs::directLevel, "off", -60.0f },
        { ParamIDs::output, "off", 0.0f }, { ParamIDs::mix, "lots", 30.0f }, { ParamIDs::decay[0], "", defaultDecay[0] },
        { ParamIDs::listenerX, "30% left", 35.0f }, { ParamIDs::listenerX, "30% L", 35.0f }, { ParamIDs::sourceX, "Centre", 50.0f },
        { ParamIDs::sourceX, "center", 50.0f }, { ParamIDs::sourceX, "100% right", 100.0f }, { ParamIDs::sourceX, "54 R", 77.0f },
        { ParamIDs::sourceX, "25", 25.0f },
        { ParamIDs::scene, "Scene 4", 4.0f }, { ParamIDs::scene, "4", 4.0f }, { ParamIDs::scene, "Off", 0.0f }, { ParamIDs::scene, "40", 32.0f },
        { ParamIDs::freeze, "on", 1.0f }, { ParamIDs::freeze, " On ", 1.0f }, { ParamIDs::freeze, "yes", 1.0f }, { ParamIDs::freeze, "1", 1.0f },
        { ParamIDs::freeze, "off", 0.0f }, { ParamIDs::freeze, "0", 0.0f }, { ParamIDs::freeze, "maybe", 0.0f },
        { ParamIDs::eqShape[0], "bell", 1.0f }, { ParamIDs::eqShape[0], "High shelf", 2.0f }, { ParamIDs::eqShape[0], "low shelf", 0.0f },
        { ParamIDs::eqShape[3], "shelf", 0.0f }, { ParamIDs::eqShape[3], "2", 2.0f }, { ParamIDs::eqShape[3], "9", 2.0f },
        { ParamIDs::eqShape[3], "", 1.0f }, { ParamIDs::eqShape[3], "wedge", 1.0f }, { ParamIDs::eqShape[5], "", 2.0f },
        { ParamIDs::eqOn[7], "on", 1.0f }, { ParamIDs::eqOn[7], "", 0.0f }, { ParamIDs::eqQ[0], "2,5", 2.5f },
        // A note by its name, the whole name first: "1/8" is the eighth, not "1/8T".
        { ParamIDs::predelayNote, "1/8", 9.0f }, { ParamIDs::predelayNote, "1/8 dotted", 11.0f }, { ParamIDs::predelayNote, "1/8.", 11.0f },
        { ParamIDs::predelayNote, "1/8D", 11.0f }, { ParamIDs::predelayNote, "1/4 T", 10.0f }, { ParamIDs::predelayNote, "1/16 triplet", 4.0f },
        { ParamIDs::predelayNote, "1/64", 1.0f }, { ParamIDs::predelayNote, "Nearest", 0.0f }, { ParamIDs::predelayNote, "~1/64", 0.0f },
        { ParamIDs::predelayNote, "1/2", 15.0f }, { ParamIDs::predelayNote, "", 0.0f },
    };

    for (const auto& c : cases)
    {
        auto& param = find (*p, c.id);
        const auto got = param.convertFrom0to1 (param.getValueForText (c.typed));
        INFO (c.id << " typed as '" << c.typed << "' gave " << got << ", not " << c.wanted);
        CHECK (std::abs (got - c.wanted) < 1.0e-3f);
    }
}

TEST_CASE ("Hosts with little room still tell every control apart", "[plugin][hosttext]")
{
    testing::Plugin p;

    // A VST3 host's short title holds 8 characters; Pro Tools and control surfaces ask for
    // as few as 4 or as many as 31.
    for (const auto length : { 8, 12, 16, 31 })
    {
        std::set<juce::String> names;

        for (auto* param : p->getParameters())
        {
            const auto name = param->getName (length);
            INFO (param->getName (100) << " at " << length << ": '" << name << "'");
            CHECK (name.length() <= length);
            CHECK (name.isNotEmpty());
            CHECK (names.insert (name).second);
        }
    }

    // With room, every name is whole.
    CHECK (find (*p, ParamIDs::decayRight[3]).getName (1024) == "Right decay 500 Hz");
    CHECK (find (*p, ParamIDs::eqGain[5]).getName (1024) == "EQ high gain");
    CHECK (find (*p, ParamIDs::eqShape[11]).getName (1024) == "EQ 12 shape");
    CHECK (find (*p, ParamIDs::eqShape[11]).getName (8) == "EQ 12 Sh");
    CHECK (find (*p, ParamIDs::eqShape[1]).getCurrentValueAsText() == "Bell");
    CHECK (find (*p, ParamIDs::eqOn[7]).getName (8) == "EQ 8 on");   // the whole name fits
    CHECK (find (*p, ParamIDs::eqOn[11]).getName (7) == "EQ 12 O");
    CHECK (find (*p, ParamIDs::mix).getName (8) == "Mix");
}

TEST_CASE ("Hosts get the controls in folders", "[plugin][hosttext]")
{
    testing::Plugin p;
    juce::StringArray beside;
    std::set<juce::String> names;
    std::set<int> units;
    std::size_t folder = 0;

    for (const auto* node : p->getParameterTree())
    {
        const auto* group = node->getGroup();

        if (group == nullptr)
        {
            beside.add (dynamic_cast<juce::RangedAudioParameter&> (*node->getParameter()).paramID);
            continue;
        }

        INFO (group->getName());
        REQUIRE (folder < parameterFolders.size());
        const auto& wanted = parameterFolders[folder++];
        CHECK (group->getName() == wanted.name);

        // An Audio Unit has no folders inside folders, and a CLAP host reads a slash as one.
        CHECK (group->getSubgroups (true).isEmpty());
        CHECK_FALSE (group->getName().containsChar ('/'));
        CHECK (names.insert (group->getName()).second);

        // A VST3 host knows a folder by this number, where 0 is the plugin itself.
        const auto unit = group->getID().hashCode() & 0x7fffffff;
        CHECK (unit != 0);
        CHECK (units.insert (unit).second);

        const auto inside = group->getParameters (false);
        REQUIRE (inside.size() >= 2);
        CHECK (dynamic_cast<juce::RangedAudioParameter&> (*inside.getFirst()).paramID == wanted.first);
        CHECK (dynamic_cast<juce::RangedAudioParameter&> (*inside.getLast()).paramID == wanted.last);
    }

    CHECK (folder == parameterFolders.size());

    // Few enough to find beside the folders. A new control belongs here only if it is one
    // people reach for first; otherwise in a folder, a new one if it can't join the last.
    CHECK (beside == juce::StringArray { ParamIDs::mix, ParamIDs::output, ParamIDs::predelay, ParamIDs::size, ParamIDs::brightness,
                                         ParamIDs::earlyLate, ParamIDs::distance, ParamIDs::freeze, ParamIDs::predelaySync,
                                         ParamIDs::scene, ParamIDs::bypass, ParamIDs::predelayNote, ParamIDs::gateNote, ParamIDs::morphTail });
}

TEST_CASE ("A controller gets the controls in pages of eight knobs", "[plugin][hosttext]")
{
    testing::Plugin p;
    REQUIRE (p->supportsRemoteControls());

    std::set<std::uint32_t> ids;
    std::set<juce::String> names;
    std::set<juce::AudioProcessorParameter*> onPages;
    juce::StringArray sections;
    std::uint32_t id = 0;
    juce::String section, name;
    std::array<juce::AudioProcessorParameter*, CLAP_REMOTE_CONTROLS_COUNT> knobs {};

    for (std::uint32_t page = 0; page < p->remoteControlsPageCount(); ++page)
    {
        REQUIRE (p->remoteControlsPageFill (page, section, id, name, knobs));
        INFO (section << ", " << name);
        CHECK (ids.insert (id).second);
        CHECK (names.insert (name).second);
        CHECK (name.isNotEmpty());

        // A section's pages follow one another: hosts step through them with one button.
        if (sections.isEmpty() || sections[sections.size() - 1] != section)
        {
            CHECK_FALSE (sections.contains (section));
            sections.add (section);
        }

        // Knobs without gaps, each a control of this plugin that can be automated, on one page only.
        auto count = std::size_t { 0 };

        while (count < knobs.size() && knobs[count] != nullptr)
        {
            INFO (knobs[count]->getName (100));
            CHECK (p->getParameters().contains (knobs[count]));
            CHECK (knobs[count]->isAutomatable());
            CHECK (onPages.insert (knobs[count]).second);
            ++count;
        }

        CHECK (count >= 5);
        CHECK (std::all_of (knobs.begin() + static_cast<std::ptrdiff_t> (count), knobs.end(), [] (const auto* knob) { return knob == nullptr; }));
    }

    CHECK_FALSE (p->remoteControlsPageFill (p->remoteControlsPageCount(), section, id, name, knobs));

    // The first page is the main controls, and the decay curve is a page, low to high.
    REQUIRE (p->remoteControlsPageFill (0, section, id, name, knobs));
    CHECK (knobs[0] == &find (*p, ParamIDs::mix));
    CHECK (knobs[7] == &find (*p, ParamIDs::output));
    REQUIRE (p->remoteControlsPageFill (1, section, id, name, knobs));
    CHECK (knobs[0] == &find (*p, ParamIDs::decay.front()));
    CHECK (knobs[7] == &find (*p, ParamIDs::decay.back()));
}
