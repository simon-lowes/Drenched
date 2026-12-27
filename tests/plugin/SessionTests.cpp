#include "PluginTestHelpers.h"

#include <Library.h>

#include <drenched/Biquad.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <tuple>
#include <vector>

using namespace drenched;

/*  Every file in tests/sessions is a session saved by a released version of Drenched
    (see tests/sessions/README.md). Each must load in this version with the same settings
    and play the same sound. Its .expected file holds what it sounded like: the space it
    picks, the latency, and the energy of its response in octave bands over time.

    To accept a deliberate change of sound, run the tests with DRENCHED_UPDATE_SESSIONS=1
    and commit the rewritten .expected files with the change that explains them. */

namespace
{
    constexpr double rate = 48000.0;
    constexpr int blockSize = 512;

    // The first fingerprint: an impulse into both inputs at once, four octaves, 1.5 s. Kept
    // as it was, so every session still sounds the same by it as it always has.
    constexpr std::array<double, 4> bands { 125.0, 500.0, 2000.0, 8000.0 };
    constexpr std::array<double, 6> windows { 0.0, 0.05, 0.2, 0.5, 1.0, 1.5 }; // seconds

    // With both inputs at once, each output is the sum of two paths, so two paths swapped,
    // or one turned upside down, could sound the same by it. So each input is also played
    // on its own and each of the four paths (left input to left output, left to right,
    // right to left, right to right) checked by itself, from the lowest octave to the
    // highest and on well past the longest decay a saved session has (2.9 s at 63 Hz).
    constexpr std::array<double, 6> pathBands { 63.0, 125.0, 500.0, 2000.0, 8000.0, 16000.0 };
    constexpr std::array<double, 10> pathWindows { 0.0, 0.05, 0.2, 0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0 };

    // And the waveform of each path's first half second, sign and all, which energy can't
    // show, in three stretches: the first 50 ms, and after it, since where the pre-delay
    // is long the first 50 ms is only the dry sound or nothing.
    constexpr std::array<double, 4> waveStretches { 0.0, 0.05, 0.2, 0.5 }; // seconds after the latency
    constexpr int waveSums = 16;

    /*  How close is the same: within half a decibel in every band and window. Rounding
        differs between platforms and processors, and it matters most where the sound is
        quietest: a window silent on one machine can hold a little noise on another. So
        rather than skip quiet windows, both energies (now and as expected) have -110 dB of
        noise added, as powers, before they are compared. A loud window compares as before,
        two far below -110 dB compare as equal, and a window that should be silent but now
        sounds at -100 dB, or should sound at -100 dB but has gone silent, still fails. */
    constexpr double toleranceDb = 0.5;
    constexpr double noiseFloorDb = -110.0;

    double asHeard (double db)
    {
        return 10.0 * std::log10 (std::pow (10.0, db / 10.0) + std::pow (10.0, noiseFloorDb / 10.0));
    }

    const char* sideName (int side) { return side == 0 ? "left" : "right"; }

    juce::File sessionsDir() { return juce::File (DRENCHED_SESSIONS_DIR); }

    juce::Array<juce::File> savedSessions()
    {
        auto files = sessionsDir().findChildFiles (juce::File::findFiles, false, "*.session");
        files.sort();
        return files;
    }

    /** The session as a host hands it back, from this computer. A session that plays a
        file of the person's own names it by the path it had on the computer that saved it;
        that file is kept next to the session here (v0.2-everything.wav), so the path is
        pointed at it, as a person who copied the file over would find it. */
    juce::MemoryBlock bytesOf (const juce::File& file)
    {
        juce::MemoryBlock block;
        file.loadFileAsData (block);

        auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), static_cast<int> (block.getSize()));

        if (xml == nullptr)
            return block;

        auto moved = false;
        const auto place = [&moved] (juce::XmlElement& element)
        {
            const auto saved = element.getStringAttribute ("irPath");
            const auto name = saved.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);

            if (name.isNotEmpty() && sessionsDir().getChildFile (name).existsAsFile())
            {
                element.setAttribute ("irPath", sessionsDir().getChildFile (name).getFullPathName());
                moved = true;
            }
        };

        if (auto* ui = xml->getChildByName ("ui"))
            place (*ui);

        if (auto* scenes = xml->getChildByName ("scenes"))
            for (auto* scene : scenes->getChildIterator())
                place (*scene);

        if (! moved)
            return block;

        juce::MemoryBlock placed;
        juce::AudioProcessor::copyXmlToBinary (*xml, placed);
        return placed;
    }

    /** The PARAM values written in a session, plus settings older versions kept
        elsewhere that are parameters now (see DrenchedProcessor::migrateState()). */
    std::map<juce::String, float> savedValues (const juce::MemoryBlock& session)
    {
        std::map<juce::String, float> values;

        if (auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize())))
        {
            for (auto* param : xml->getChildWithTagNameIterator ("PARAM"))
                values[param->getStringAttribute ("id")] = static_cast<float> (param->getDoubleAttribute ("value"));

            // Before version 2 the listener's place across the room was interface state.
            if (auto* ui = xml->getChildByName ("ui"); ui != nullptr && ui->hasAttribute ("lx") && values.count ("listenerX") == 0)
                values["listenerX"] = static_cast<float> (ui->getDoubleAttribute ("lx") * 100.0);
        }

        return values;
    }

    /** Every parameter's value, by id. */
    std::map<juce::String, float> valuesOf (DrenchedProcessor& p)
    {
        std::map<juce::String, float> values;

        for (auto* param : p.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
                values[ranged->paramID] = ranged->convertFrom0to1 (ranged->getValue());

        return values;
    }

    void load (DrenchedProcessor& p, const juce::MemoryBlock& session)
    {
        testing::onMessageThread ([&] { p.setStateInformation (session.getData(), static_cast<int> (session.getSize())); });
    }

    using Sound = std::array<std::vector<float>, 2>;

    /** Prepares the plugin (which builds the response for the loaded session there and
        then) and plays a unit impulse into the inputs asked for, for `seconds`, at sampleRate.
        A second space that Morph moves to fades in as playback starts, so it only hears the
        impulse after some silence. */
    Sound render (DrenchedProcessor& p, bool intoLeft, bool intoRight, double seconds, double sampleRate = rate, int silentBlocks = 0)
    {
        testing::onMessageThread ([&] { p.prepareToPlay (sampleRate, blockSize); });

        const auto length = static_cast<int> (seconds * sampleRate);
        Sound out;
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;

        for (int block = 0; block < silentBlocks; ++block)
        {
            buffer.clear();
            p.processBlock (buffer, midi);
        }

        for (int pos = 0; pos < length; pos += blockSize)
        {
            buffer.clear();

            if (pos == 0)
            {
                buffer.setSample (0, 0, intoLeft ? 1.0f : 0.0f);
                buffer.setSample (1, 0, intoRight ? 1.0f : 0.0f);
            }

            p.processBlock (buffer, midi);

            for (int ch = 0; ch < 2; ++ch)
                out[static_cast<size_t> (ch)].insert (out[static_cast<size_t> (ch)].end(), buffer.getReadPointer (ch),
                                                      buffer.getReadPointer (ch) + blockSize);
        }

        return out;
    }

    /** The first fingerprint: energy in dB per channel, octave band and time window. */
    std::vector<double> fingerprint (const Sound& sound)
    {
        std::vector<double> print;

        for (const auto& channel : sound)
        {
            for (const auto centre : bands)
            {
                auto band = channel;

                for (int pass = 0; pass < 2; ++pass)
                {
                    Biquad hp, lp;
                    hp.setCoefficients (Biquad::highPass (rate, centre / std::sqrt (2.0)));
                    lp.setCoefficients (Biquad::lowPass (rate, std::min (centre * std::sqrt (2.0), 0.45 * rate)));
                    hp.process (band.data(), band.size());
                    lp.process (band.data(), band.size());
                }

                for (size_t w = 0; w + 1 < windows.size(); ++w)
                {
                    double energy = 0.0;

                    for (auto n = static_cast<size_t> (windows[w] * rate); n < static_cast<size_t> (windows[w + 1] * rate) && n < band.size(); ++n)
                        energy += static_cast<double> (band[n]) * band[n];

                    print.push_back (std::max (-150.0, 10.0 * std::log10 (energy + 1.0e-30)));
                }
            }
        }

        return print;
    }

    /** Biquad's Butterworth high- or low-pass, worked in double precision, so that the
        test's own rounding (at 63 Hz a float filter's is far from small) is the same on
        every platform. */
    void filter (std::vector<double>& x, double frequency, bool highPass)
    {
        const auto w = 2.0 * std::numbers::pi * frequency / rate;
        const auto cosw = std::cos (w), alpha = std::sin (w) / std::numbers::sqrt2;
        const auto a0 = 1.0 + alpha;
        const auto b1 = (highPass ? -(1.0 + cosw) : 1.0 - cosw) / a0, b0 = b1 * (highPass ? -0.5 : 0.5), b2 = b0;
        const auto a1 = -2.0 * cosw / a0, a2 = (1.0 - alpha) / a0;
        double z1 = 0.0, z2 = 0.0;

        for (auto& sample : x)
        {
            const auto in = sample;
            sample = b0 * in + z1;
            z1 = b1 * in - a1 * sample + z2;
            z2 = b2 * in - a2 * sample;
        }
    }

    /** Energy in dB of one path in each time window, in the octave band around `centre`. */
    std::vector<double> bandEnergies (const std::vector<float>& path, double centre)
    {
        std::vector<double> band (path.begin(), path.end());

        for (int pass = 0; pass < 2; ++pass)
        {
            filter (band, centre / std::numbers::sqrt2, true);
            filter (band, std::min (centre * std::numbers::sqrt2, 0.45 * rate), false);
        }

        std::vector<double> energies;

        for (size_t w = 0; w + 1 < pathWindows.size(); ++w)
        {
            double energy = 0.0;

            for (auto n = static_cast<size_t> (pathWindows[w] * rate); n < static_cast<size_t> (pathWindows[w + 1] * rate) && n < band.size(); ++n)
                energy += band[n] * band[n];

            energies.push_back (std::max (-150.0, 10.0 * std::log10 (energy + 1.0e-30)));
        }

        return energies;
    }

    /** A sketch of the waveform of one stretch of a path as the host hears it (counted from
        the latency on): sixteen sums of its samples, each sum with them signed by a fixed
        random pattern of its own. Turn the path upside down and every sum turns too; put
        another path in its place and the sums are different ones. */
    std::vector<double> waveSketch (const std::vector<float>& path, int latency, size_t stretch)
    {
        const auto from = static_cast<size_t> (latency) + static_cast<size_t> (waveStretches[stretch] * rate);
        const auto to = static_cast<size_t> (latency) + static_cast<size_t> (waveStretches[stretch + 1] * rate);
        juce::Random signs (20261101);
        std::vector<double> sums;

        for (int k = 0; k < waveSums; ++k)
        {
            double sum = 0.0;

            for (auto i = from; i < to; ++i)
            {
                const auto x = i < path.size() ? static_cast<double> (path[i]) : 0.0;
                sum += signs.nextBool() ? x : -x;
            }

            sums.push_back (sum);
        }

        return sums;
    }

    /** How far a sketch is from the one expected, in dB of the expected (with the same
        noise floor as the energies, so two silent paths match). A path turned upside down
        is +6 dB off, another path in its place about +3 dB. */
    double sketchErrorDb (const std::vector<double>& now, const std::vector<double>& expected)
    {
        double error = 0.0, level = 0.0;

        for (size_t k = 0; k < now.size(); ++k)
        {
            error += (now[k] - expected[k]) * (now[k] - expected[k]);
            level += expected[k] * expected[k];
        }

        // Each sum's square is about the energy of the stretch, so all of them waveSums times it.
        const auto floor = static_cast<double> (waveSums) * std::pow (10.0, noiseFloorDb / 10.0);
        return 10.0 * std::log10 ((error + 1.0e-30) / (level + floor));
    }

    /** One line of an .expected file after the first fingerprint: its key ("path left right
        63" for the 63 Hz band from the left input to the right output, "wave left right 50"
        for the sketch of that path from 50 ms on) and its values. */
    struct Line
    {
        juce::String key;
        std::vector<double> values;
    };

    struct Expected
    {
        juce::String space;
        int latency = 0;
        double tail = 0.0;
        std::vector<double> print;
        std::vector<Line> lines;

        const Line* find (const juce::String& key) const
        {
            for (const auto& line : lines)
                if (line.key == key)
                    return &line;

            return nullptr;
        }
    };

    juce::File expectedFile (const juce::File& session) { return session.withFileExtension ("expected"); }

    std::optional<Expected> readExpected (const juce::File& session)
    {
        const auto file = expectedFile (session);

        if (! file.existsAsFile())
            return std::nullopt;

        Expected e;

        for (const auto& line : juce::StringArray::fromLines (file.loadFileAsString()))
        {
            const auto tokens = juce::StringArray::fromTokens (line, " ", "");

            if (tokens.isEmpty())
                continue;

            const auto& key = tokens[0];
            const auto rest = line.fromFirstOccurrenceOf (" ", false, false).trim();

            if (key == "space")
            {
                e.space = rest;
            }
            else if (key == "latency")
            {
                e.latency = rest.getIntValue();
            }
            else if (key == "tail")
            {
                e.tail = rest.getDoubleValue();
            }
            else if (key == "energy")
            {
                for (int i = 1; i < tokens.size(); ++i)
                    e.print.push_back (tokens[i].getDoubleValue());
            }
            else if (key == "path" || key == "wave")
            {
                Line read;

                for (int i = 0; i < tokens.size(); ++i)
                {
                    if (i < 4)
                        read.key << (i > 0 ? " " : "") << tokens[i];
                    else
                        read.values.push_back (tokens[i].getDoubleValue());
                }

                e.lines.push_back (read);
            }
        }

        return e;
    }

    void writeExpected (const juce::File& session, const Expected& e)
    {
        juce::String text;
        text << "space " << e.space << "\n" << "latency " << e.latency << "\n" << "tail " << juce::String (e.tail, 4) << "\n";

        // The first fingerprint: one line per channel and band, one value per time window.
        const auto perLine = windows.size() - 1;

        for (size_t i = 0; i < e.print.size(); i += perLine)
        {
            text << "energy";

            for (size_t k = i; k < i + perLine; ++k)
                text << " " << juce::String (e.print[k], 2);

            text << "\n";
        }

        // Then for each path a line per band, one value per time window, and its sketch.
        for (const auto& line : e.lines)
        {
            text << line.key;

            for (const auto value : line.values)
                text << " " << (line.key.startsWith ("wave") ? juce::String::formatted ("%.6g", value) : juce::String (value, 2));

            text << "\n";
        }

        expectedFile (session).replaceWithText (text);
    }

    bool updating() { return std::getenv ("DRENCHED_UPDATE_SESSIONS") != nullptr; }
}

TEST_CASE ("There are saved sessions to check", "[sessions]")
{
    REQUIRE (savedSessions().size() >= 2);
}

TEST_CASE ("Sessions from every released version load with the same settings", "[sessions]")
{
    for (const auto& file : savedSessions())
    {
        INFO (file.getFileName());
        const auto session = bytesOf (file);
        const auto saved = savedValues (session);
        REQUIRE (! saved.empty());

        testing::Plugin plugin;
        load (*plugin, session);

        // What the session says, and the default (how that version played) for what
        // it doesn't mention because it came later.
        for (const auto& [id, value] : valuesOf (*plugin))
        {
            auto* param = dynamic_cast<juce::RangedAudioParameter*> (plugin->getState().getParameter (id));
            const auto wanted = saved.count (id) > 0 ? param->convertFrom0to1 (param->convertTo0to1 (saved.at (id)))
                                                     : param->convertFrom0to1 (param->getDefaultValue());
            INFO (id << (saved.count (id) > 0 ? " (saved)" : " (added later)") << ": " << value << ", wanted " << wanted);
            CHECK (std::abs (value - wanted) <= 1.0e-3f * std::max (1.0f, std::abs (wanted)));
        }
    }
}

TEST_CASE ("A session loads the same into an instance whose settings were changed", "[sessions]")
{
    for (const auto& file : savedSessions())
    {
        INFO (file.getFileName());
        const auto session = bytesOf (file);

        testing::Plugin fresh, used;
        load (*fresh, session);

        // Every parameter away from its default, and another space chosen.
        testing::onMessageThread ([&]
        {
            for (auto* param : used->getParameters())
                param->setValueNotifyingHost (param->getDefaultValue() > 0.5f ? 0.1f : 0.9f);

            used->getUiState().setProperty ("spaceId", "user", nullptr);
        });

        load (*used, session);

        const auto a = valuesOf (*fresh), b = valuesOf (*used);

        for (const auto& [id, value] : a)
        {
            INFO (id);
            CHECK (std::abs (b.at (id) - value) <= 1.0e-4f * std::max (1.0f, std::abs (value)));
        }

        CHECK (testing::onMessageThread ([&] { return fresh->chosenSpaceId() == used->chosenSpaceId(); }));
    }
}

TEST_CASE ("A session loads the same into an instance made with a starting preset", "[sessions][start]")
{
    // The preset: the mics of the session that has some, with every parameter moved.
    juce::ValueTree start;

    {
        testing::Plugin source;
        load (*source, bytesOf (sessionsDir().getChildFile ("v0.4-rig.session")));
        start = testing::onMessageThread ([&]
        {
            for (auto* param : source->getParameters())
                param->setValueNotifyingHost (param->getDefaultValue() > 0.5f ? 0.1f : 0.9f);

            return source->currentSettings();
        });
    }

    for (const auto& file : savedSessions())
    {
        INFO (file.getFileName());
        const auto session = bytesOf (file);
        testing::Plugin plain, started;
        testing::onMessageThread ([&] { started->startWith (start); return 0; });
        load (*plain, session);
        load (*started, session);

        const auto a = valuesOf (*plain), b = valuesOf (*started);

        for (const auto& [id, value] : a)
        {
            INFO (id);
            CHECK (std::abs (b.at (id) - value) <= 1.0e-4f * std::max (1.0f, std::abs (value)));
        }

        // The space, the mics and everything else kept outside the parameters.
        CHECK (testing::onMessageThread ([&] { return plain->getUiState().isEquivalentTo (started->getUiState()); }));
    }
}

TEST_CASE ("Sessions from every released version play the same sound", "[sessions][sound]")
{
    for (const auto& file : savedSessions())
    {
        INFO (file.getFileName());
        const auto session = bytesOf (file);
        Expected now;

        {
            testing::Plugin plugin;
            load (*plugin, session);
            now.print = fingerprint (render (*plugin, true, true, windows.back()));
            now.space = testing::onMessageThread ([&] { return plugin->chosenSpaceId(); });
            now.latency = plugin->getLatencySamples();
            now.tail = plugin->getTailLengthSeconds();
        }

        // Each input on its own, in an instance of its own so that nothing else is ringing.
        for (int input = 0; input < 2; ++input)
        {
            testing::Plugin plugin;
            load (*plugin, session);
            const auto sound = render (*plugin, input == 0, input == 1, pathWindows.back());

            for (int output = 0; output < 2; ++output)
            {
                const auto& path = sound[static_cast<size_t> (output)];
                const auto name = juce::String (sideName (input)) + " " + sideName (output);

                for (const auto centre : pathBands)
                    now.lines.push_back ({ "path " + name + " " + juce::String (juce::roundToInt (centre)), bandEnergies (path, centre) });

                for (size_t s = 0; s + 1 < waveStretches.size(); ++s)
                    now.lines.push_back ({ "wave " + name + " " + juce::String (juce::roundToInt (waveStretches[s] * 1000.0)),
                                           waveSketch (path, now.latency, s) });
            }
        }

        if (updating())
        {
            writeExpected (file, now);
            continue;
        }

        const auto expected = readExpected (file);
        REQUIRE (expected.has_value());
        CHECK (now.space == expected->space);
        CHECK (now.latency == expected->latency);

        // How long a host lets it ring on after the input stops.
        {
            INFO ("tail " << now.tail << " s, expected " << expected->tail << " s");
            CHECK (std::abs (now.tail - expected->tail) < 0.01);
        }

        // Within half a decibel in every band and stretch of time, quiet ones included.
        REQUIRE (now.print.size() == expected->print.size());

        for (size_t i = 0; i < now.print.size(); ++i)
        {
            const auto perChannel = bands.size() * (windows.size() - 1);
            const auto band = (i % perChannel) / (windows.size() - 1);
            const auto window = i % (windows.size() - 1);
            INFO ("both inputs, " << (i < perChannel ? "left" : "right") << " output, " << bands[band] << " Hz, "
                                  << windows[window] << " to " << windows[window + 1] << " s: " << now.print[i]
                                  << " dB, expected " << expected->print[i] << " dB");
            CHECK (std::abs (asHeard (now.print[i]) - asHeard (expected->print[i])) < toleranceDb);
        }

        {
            INFO ("A path or band not in " << expectedFile (file).getFileName() << " is added with DRENCHED_UPDATE_SESSIONS=1, "
                  "from a build that plays the session as it was released");
            REQUIRE (now.lines.size() == expected->lines.size());
        }

        for (const auto& line : now.lines)
        {
            const auto words = juce::StringArray::fromTokens (line.key, " ", "");
            const auto* wanted = expected->find (line.key);
            INFO (words[1] << " input to " << words[2] << " output");
            REQUIRE (wanted != nullptr);
            REQUIRE (wanted->values.size() == line.values.size());

            if (words[0] == "wave")
            {
                // The waveform itself: its polarity, and which path it is.
                const auto off = sketchErrorDb (line.values, wanted->values);
                INFO ("waveform from " << words[3] << " ms after the latency: " << off
                                       << " dB off what it was (upside down is +6 dB, another path about +3 dB)");
                CHECK (off < -20.0);
                continue;
            }

            INFO (words[3] << " Hz");

            for (size_t w = 0; w < line.values.size(); ++w)
            {
                INFO (pathWindows[w] << " to " << pathWindows[w + 1] << " s: " << line.values[w] << " dB, expected "
                                     << wanted->values[w] << " dB");
                CHECK (std::abs (asHeard (line.values[w]) - asHeard (wanted->values[w])) < toleranceDb);
            }
        }
    }
}

TEST_CASE ("A session saved now loads back exactly", "[sessions]")
{
    // Every parameter gets a value of its own, and every switch the opposite of its
    // default, so a value saved under another parameter's id, or dropped, shows. The
    // interface state and two scenes (one of them a loaded file) come back too.
    testing::Plugin first, second;
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Drenched round trip.wav");
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (file.createOutputStream().release(), 48000.0, 2, 24, {}, 0));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> ir (2, 4800);
        juce::Random random (5);

        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < ir.getNumSamples(); ++n)
                ir.setSample (ch, n, (random.nextFloat() - 0.5f) * std::exp (-0.001f * static_cast<float> (n)));

        writer->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples());
    }

    juce::MemoryBlock saved;
    testing::onMessageThread ([&]
    {
        const auto params = first->getParameters();

        for (int i = 0; i < params.size(); ++i)
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (params[i]);
            REQUIRE (ranged != nullptr);
            const auto distinct = static_cast<float> (i + 1) / static_cast<float> (params.size() + 2);
            const auto isSwitch = ranged->getNumSteps() == 2;
            ranged->setValueNotifyingHost (isSwitch ? 1.0f - std::round (ranged->getDefaultValue()) : distinct);
        }

        auto ui = first->getUiState();
        ui.setProperty (UiIDs::locks, "decay predelay", nullptr);
        ui.setProperty (UiIDs::mode, "stage", nullptr);
        ui.setProperty (UiIDs::view, "waterfall", nullptr);
        ui.setProperty (UiIDs::skin, "rotunda", nullptr);
        ui.setProperty (UiIDs::width, 1111, nullptr);
        ui.setProperty (UiIDs::speakers, "-3 0;2.5 12", nullptr);

        // Scene 1 a library space, scene 2 a file of the person's own, which stays chosen.
        ui.setProperty (UiIDs::spaceId, "stpauls-hall", nullptr);
        REQUIRE (first->storeScene (0, "Hall") == 1);
        ui.setProperty (UiIDs::irPath, file.getFullPathName(), nullptr);
        ui.setProperty (UiIDs::irName, "Round trip", nullptr);
        ui.setProperty (UiIDs::spaceId, "user", nullptr);
        REQUIRE (first->storeScene (0, "My file") == 2);

        // And a room described in words, the space when the session was saved.
        REQUIRE (first->describeRoom ("wooden chapel", "Chapel of words", true)["kind"].toString() == "chapel");
        first->getStateInformation (saved);
    });

    load (*second, saved);

    const auto a = valuesOf (*first), b = valuesOf (*second);

    for (const auto& [id, value] : a)
    {
        INFO (id);
        CHECK (std::abs (b.at (id) - value) <= 1.0e-4f * std::max (1.0f, std::abs (value)));
    }

    testing::onMessageThread ([&]
    {
        for (const auto& id : { UiIDs::spaceId, UiIDs::locks, UiIDs::mode, UiIDs::view, UiIDs::skin, UiIDs::width,
                                UiIDs::speakers, UiIDs::irPath, UiIDs::irName, UiIDs::roomWords, UiIDs::roomName,
                                UiIDs::roomFrom, UiIDs::roomKind, UiIDs::roomSize, UiIDs::roomDecay, UiIDs::roomPredelay,
                                UiIDs::roomPlace, UiIDs::roomMaterials })
        {
            INFO (id.toString());
            CHECK (second->getUiState().getProperty (id).toString() == first->getUiState().getProperty (id).toString());
        }

        CHECK (juce::JSON::toString (second->sceneList()) == juce::JSON::toString (first->sceneList()));
        CHECK (second->chosenSpaceId() == "described");
        CHECK (juce::JSON::toString (second->describedRoomInfo()) == juce::JSON::toString (first->describedRoomInfo()));

        // Saving what was loaded gives the same session, byte for byte.
        juce::MemoryBlock again;
        second->getStateInformation (again);
        CHECK (again == saved);
    });

    // And it says which version wrote it.
    auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (xml != nullptr);
    CHECK (xml->getIntAttribute ("version") == DrenchedProcessor::stateVersion);
    file.deleteFile();
}

TEST_CASE ("A session that plays an algorithm tells older versions it needs a newer one", "[sessions][algorithm]")
{
    // A version without algorithms would play the first modelled space instead, so the
    // session says which version it needs (minReader) and that version can say so.
    testing::Plugin first;
    juce::MemoryBlock withAlgorithm, without;

    const auto readerOf = [] (const juce::MemoryBlock& block)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), static_cast<int> (block.getSize()));
        REQUIRE (xml != nullptr);
        return xml->getIntAttribute ("minReader", 0);
    };

    testing::onMessageThread ([&]
    {
        first->getUiState().setProperty (UiIDs::spaceId, "algorithm-plate", nullptr);
        first->getStateInformation (withAlgorithm);
        CHECK_FALSE (first->savedByNewer());

        first->getUiState().setProperty (UiIDs::spaceId, "modelled-hall", nullptr);
        first->getStateInformation (without);
    });

    CHECK (readerOf (withAlgorithm) == 3); // algorithms came in version 3
    CHECK (readerOf (without) == 0);

    // An algorithm kept only in a scene counts too.
    {
        testing::Plugin p;
        juce::MemoryBlock saved;
        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, "algorithm-hall", nullptr);
            REQUIRE (p->storeScene (0, "Hall") == 1);
            p->getUiState().setProperty (UiIDs::spaceId, "modelled-room", nullptr);
            p->getStateInformation (saved);
        });
        CHECK (readerOf (saved) == 3);
    }

    // This version plays it, and says nothing.
    {
        testing::Plugin p;
        load (*p, withAlgorithm);
        testing::onMessageThread ([&]
        {
            CHECK (p->chosenSpaceId() == "algorithm-plate");
            CHECK_FALSE (p->savedByNewer());
        });
    }

    // A session from a newer version (a later reader, or a space this one has never heard
    // of) is flagged, and saving it again keeps what the newer version asked for.
    const auto edited = [&] (std::function<void (juce::XmlElement&)> change)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (without.getData(), static_cast<int> (without.getSize()));
        REQUIRE (xml != nullptr);
        change (*xml);
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*xml, block);
        return block;
    };

    for (const auto& session : { edited ([] (juce::XmlElement& x) { x.setAttribute ("minReader", 9); }),
                                 edited ([] (juce::XmlElement& x) { x.setAttribute ("version", 9); }) })
    {
        testing::Plugin p;
        load (*p, session);
        juce::MemoryBlock again;
        testing::onMessageThread ([&]
        {
            CHECK (p->savedByNewer());
            p->getStateInformation (again);
        });
        CHECK (readerOf (again) == readerOf (session));
    }

    {
        auto session = edited ([] (juce::XmlElement& x)
        {
            if (auto* ui = x.getChildByName (UiIDs::tree))
                ui->setAttribute (UiIDs::spaceId, "algorithm-from-the-future");
        });
        testing::Plugin p;
        load (*p, session);
        testing::onMessageThread ([&] { CHECK (p->savedByNewer()); });
    }
}

namespace
{
    /** The 1 kHz octave of what both outputs played, in dB per second: an impulse of one
        sample holds less of each band the higher the rate. */
    double kilohertzDb (const std::array<std::vector<float>, 2>& sound, double sampleRate)
    {
        double energy = 0.0;

        for (auto band : sound)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                Biquad hp, lp;
                hp.setCoefficients (Biquad::highPass (sampleRate, 1000.0 / std::sqrt (2.0)));
                lp.setCoefficients (Biquad::lowPass (sampleRate, 1000.0 * std::sqrt (2.0)));
                hp.process (band.data(), band.size());
                lp.process (band.data(), band.size());
            }

            for (const auto v : band)
                energy += static_cast<double> (v) * v;
        }

        return 10.0 * std::log10 (energy * sampleRate + 1.0e-30);
    }

    // What a session says of how its loaded responses play: how loud, and how they end. Sessions
    // saved before that was written don't.
    constexpr const char* loadedLevel = "loadedLevel";
    constexpr const char* loadedEnd = "loadedEnd";

    bool says (const juce::MemoryBlock& session, const char* what)
    {
        const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
        return xml != nullptr && xml->hasAttribute (what);
    }

    /** The session as a version before that would have saved it. */
    juce::MemoryBlock without (const char* what, const juce::MemoryBlock& session)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
        REQUIRE (xml != nullptr);
        xml->removeAttribute (what);

        juce::MemoryBlock older;
        juce::AudioProcessor::copyXmlToBinary (*xml, older);
        return older;
    }
}

TEST_CASE ("A new session plays a loaded file at its own level at any rate, an older one as it always did", "[sessions][level]")
{
    // A 96 kHz file of the person's own, fully wet.
    const auto file = sessionsDir().getChildFile ("v0.2-file-level.wav");
    REQUIRE (file.existsAsFile());

    juce::MemoryBlock fresh;
    {
        testing::Plugin first;
        testing::onMessageThread ([&]
        {
            auto* mix = first->getState().getParameter (ParamIDs::mix);
            mix->setValueNotifyingHost (mix->convertTo0to1 (100.0f));

            auto ui = first->getUiState();
            ui.setProperty (UiIDs::irPath, file.getFullPathName(), nullptr);
            ui.setProperty (UiIDs::irName, "Level", nullptr);
            ui.setProperty (UiIDs::spaceId, "user", nullptr);
            first->getStateInformation (fresh);
        });
    }

    // A new instance says so in what it saves. An older session doesn't, and saved again
    // still doesn't.
    REQUIRE (says (fresh, loadedLevel));
    const auto older = without (loadedLevel, fresh);
    REQUIRE_FALSE (says (older, loadedLevel));

    for (const auto& session : { fresh, older })
    {
        testing::Plugin plugin;
        load (*plugin, session);
        juce::MemoryBlock again;
        testing::onMessageThread ([&] { plugin->getStateInformation (again); });
        CHECK (says (again, loadedLevel) == says (session, loadedLevel));
        CHECK (again == session);
    }

    const auto played = [] (const juce::MemoryBlock& session, double sampleRate)
    {
        testing::Plugin plugin;
        load (*plugin, session);
        return kilohertzDb (render (*plugin, true, true, windows.back(), sampleRate), sampleRate);
    };

    // At the file's own rate both play the same.
    const auto newAtFileRate = played (fresh, 96000.0), oldAtFileRate = played (older, 96000.0);
    CHECK (std::abs (newAtFileRate - oldAtFileRate) < 0.01);

    for (const auto sessionRate : { 48000.0, 192000.0 })
    {
        // A new session keeps the file's level. An older one is quieter at 48 kHz (what the
        // file has above 24 kHz, next to nothing, made up across the whole band) and louder
        // at 192 kHz (the band above 48 kHz the file doesn't have, made up), as it was.
        const auto kept = played (fresh, sessionRate) - newAtFileRate;
        const auto asBefore = played (older, sessionRate) - oldAtFileRate;
        INFO (sessionRate << " Hz: " << kept << " dB in a new session, " << asBefore << " dB in an older one");
        CHECK (std::abs (kept) < 0.2);
        CHECK (std::abs (asBefore - 10.0 * std::log10 (sessionRate / 96000.0)) < 0.3);
    }

    // A scene recalled in an older session plays at that session's level too.
    testing::Plugin plugin;
    load (*plugin, older);
    testing::onMessageThread ([&]
    {
        REQUIRE (plugin->storeScene (0, "File") == 1);
        plugin->getUiState().setProperty (UiIDs::spaceId, bundledSpaces[0].id, nullptr);
        plugin->recallScene (1, true);
        CHECK (plugin->chosenSpaceId() == "user");
    });

    CHECK (std::abs (kilohertzDb (render (*plugin, true, true, windows.back(), 192000.0), 192000.0) - played (older, 192000.0)) < 0.01);
}

TEST_CASE ("The session saved with loaded files at their own level would sound different by the old rule", "[sessions][level]")
{
    // tests/sessions/v0.2-file-level.session plays a 96 kHz file at 48 kHz: by the rule
    // of the sessions before it, 3 dB quieter. So its .expected sound holds the new rule.
    const auto session = bytesOf (sessionsDir().getChildFile ("v0.2-file-level.session"));
    REQUIRE (says (session, loadedLevel));

    // The reverb alone, without the dry sound the session mixes in.
    const auto played = [] (const juce::MemoryBlock& s)
    {
        testing::Plugin plugin;
        load (*plugin, s);
        testing::onMessageThread ([&]
        {
            auto* mix = plugin->getState().getParameter (ParamIDs::mix);
            mix->setValueNotifyingHost (mix->convertTo0to1 (100.0f));
        });
        return kilohertzDb (render (*plugin, true, true, windows.back()), rate);
    };

    const auto change = played (without (loadedLevel, session)) - played (session);
    INFO ("by the old rule: " << change << " dB");
    CHECK ((change < -2.5 && change > -3.5));

    // Every session saved before it plays by the old rule; those saved since say so too.
    for (const auto& file : savedSessions())
    {
        INFO (file.getFileName());
        const auto since = file.getFileName() == "v0.2-file-level.session" || file.getFileName() == "v0.2-described.session"
                        || file.getFileName() == "v0.3-algorithm.session" || file.getFileName() == "v0.4-rig.session"
                        || file.getFileName() == "v0.4-natural-end.session";
        CHECK (says (bytesOf (file), loadedLevel) == since);
    }
}

namespace
{
    /** How loud what both outputs played is in a stretch of time, in dB. */
    double levelBetween (const Sound& sound, double from, double to)
    {
        double energy = 0.0;

        for (const auto& channel : sound)
            for (auto n = static_cast<size_t> (from * rate); n < static_cast<size_t> (to * rate) && n < channel.size(); ++n)
                energy += static_cast<double> (channel[n]) * channel[n];

        return 10.0 * std::log10 (energy / (to - from) + 1.0e-30);
    }

    /** What a session plays, the reverb alone. */
    Sound wetSound (const juce::MemoryBlock& session, double seconds)
    {
        testing::Plugin plugin;
        load (*plugin, session);
        testing::onMessageThread ([&]
        {
            auto* mix = plugin->getState().getParameter (ParamIDs::mix);
            mix->setValueNotifyingHost (mix->convertTo0to1 (100.0f));
        });
        return render (*plugin, true, true, seconds, rate, 50);
    }

    /** A recording of the person's own: a room that dies away by 60 dB in 1.6 seconds, in a stereo
        file of 2.5 seconds. `recorded` makes each sample of it from the time, the room, and the
        recorder's hiss, which is as loud as the room at its start until it is turned down. */
    juce::File ownRoom (const std::function<float (double seconds, float room, float hiss)>& recorded)
    {
        const auto file = testing::ownTempFile ("Drenched own room", ".wav");
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (file.createOutputStream().release(), rate, 2, 24, {}, 0));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> room (2, static_cast<int> (2.5 * rate));
        juce::Random random (20261225);

        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < room.getNumSamples(); ++n)
            {
                const auto seconds = static_cast<double> (n) / rate;
                const auto dying = 0.3f * (2.0f * random.nextFloat() - 1.0f) * static_cast<float> (std::pow (10.0, -3.0 * seconds / 1.6));
                const auto hiss = 0.3f * (2.0f * random.nextFloat() - 1.0f);
                room.setSample (ch, n, n == 0 ? 0.9f : recorded (seconds, dying, hiss));
            }

        REQUIRE (writer->writeFromAudioSampleBuffer (room, 0, room.getNumSamples()));
        return file;
    }

    /** A new instance's session that plays that file, at the room's own decay as the interface
        would set it. */
    juce::MemoryBlock playing (const juce::File& file)
    {
        testing::Plugin plugin;
        juce::MemoryBlock session;
        testing::onMessageThread ([&]
        {
            auto ui = plugin->getUiState();
            ui.setProperty (UiIDs::irPath, file.getFullPathName(), nullptr);
            ui.setProperty (UiIDs::irName, "Own room", nullptr);
            ui.setProperty (UiIDs::spaceId, "user", nullptr);

            for (const auto& id : ParamIDs::decay)
            {
                auto* param = plugin->getState().getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (1.6f));
            }

            plugin->getStateInformation (session);
        });
        return session;
    }

    /** The same session, morphed all the way to another space. */
    juce::MemoryBlock morphedTo (const juce::String& space, const juce::MemoryBlock& session)
    {
        testing::Plugin plugin;
        load (*plugin, session);
        juce::MemoryBlock morphed;
        testing::onMessageThread ([&]
        {
            plugin->getUiState().setProperty (UiIDs::morphSpace, space, nullptr);
            auto* morph = plugin->getState().getParameter (ParamIDs::morph);
            morph->setValueNotifyingHost (morph->convertTo0to1 (100.0f));
            plugin->getStateInformation (morphed);
        });
        return morphed;
    }
}

TEST_CASE ("A recording dies away in a new session and stops at its hiss in an older one, as it did", "[sessions][ending]")
{
    // Hiss 40 dB under the room at its start: the room meets it after 1.1 seconds, and the
    // recording used to be cut 10 dB before that.
    const auto file = ownRoom ([] (double, float room, float hiss) { return room + 0.01f * hiss; });
    const auto fresh = playing (file);

    // A new instance says so in what it saves. An older session doesn't, and saved again still doesn't.
    REQUIRE (says (fresh, loadedEnd));
    const auto older = without (loadedEnd, fresh);
    REQUIRE_FALSE (says (older, loadedEnd));

    for (const auto& session : { fresh, older })
    {
        testing::Plugin plugin;
        load (*plugin, session);
        juce::MemoryBlock again;
        testing::onMessageThread ([&] { plugin->getStateInformation (again); });
        CHECK (again == session);
    }

    // Loading one over the other changes it both ways.
    {
        testing::Plugin plugin;
        load (*plugin, older);
        load (*plugin, fresh);
        juce::MemoryBlock again;
        testing::onMessageThread ([&] { plugin->getStateInformation (again); });
        CHECK (says (again, loadedEnd));
        load (*plugin, older);
        testing::onMessageThread ([&] { plugin->getStateInformation (again); });
        CHECK_FALSE (says (again, loadedEnd));
    }

    const auto now = wetSound (fresh, 2.5), before = wetSound (older, 2.5);
    CHECK (std::abs (levelBetween (now, 0.1, 0.5) - levelBetween (before, 0.1, 0.5)) < 0.1);

    // 60 dB in 1.6 seconds, until 60 dB down.
    for (const auto at : { 0.9, 1.1, 1.3, 1.5 })
    {
        const auto fallen = levelBetween (now, at, at + 0.2) - levelBetween (now, 0.2, 0.4);
        INFO (at << " s: " << fallen << " dB");
        CHECK (std::abs (fallen + 60.0 * (at - 0.2) / 1.6) < 2.5);
    }

    CHECK (levelBetween (before, 1.1, 2.5) < levelBetween (before, 0.2, 0.4) - 90.0);

    // So does a second space morphed to: a bare room that used to be cut after 1.5 seconds, 31 dB down.
    const auto rings = wetSound (morphedTo ("motus-bare", fresh), 2.5), stops = wetSound (morphedTo ("motus-bare", older), 2.5);
    CHECK (levelBetween (rings, 1.8, 2.2) > levelBetween (rings, 0.2, 0.4) - 60.0);
    CHECK (levelBetween (stops, 1.8, 2.2) < levelBetween (stops, 0.2, 0.4) - 90.0);

    // And a scene recalled in an older session ends as that session's do.
    testing::Plugin plugin;
    load (*plugin, older);
    testing::onMessageThread ([&]
    {
        auto* mix = plugin->getState().getParameter (ParamIDs::mix);
        mix->setValueNotifyingHost (mix->convertTo0to1 (100.0f));
        REQUIRE (plugin->storeScene (0, "File") == 1);
        plugin->getUiState().setProperty (UiIDs::spaceId, bundledSpaces[0].id, nullptr);
        plugin->recallScene (1, true);
        CHECK (plugin->chosenSpaceId() == "user");
    });

    CHECK (levelBetween (render (*plugin, true, true, 2.5), 1.1, 2.5) < levelBetween (before, 0.2, 0.4) - 90.0);
    file.deleteFile();
}

TEST_CASE ("A gated recording of the person's own stays gated", "[sessions][ending]")
{
    // Shut after a second, when the room is 38 dB down.
    const auto file = ownRoom ([] (double seconds, float room, float) { return seconds < 1.0 ? room : 0.0f; });
    const auto sound = wetSound (playing (file), 2.5);
    CHECK (levelBetween (sound, 0.8, 1.0) > levelBetween (sound, 0.2, 0.4) - 25.0);
    CHECK (levelBetween (sound, 1.1, 2.5) < levelBetween (sound, 0.2, 0.4) - 90.0);
    file.deleteFile();
}

TEST_CASE ("The session saved with recordings that die away would be cut short by the old rule", "[sessions][ending]")
{
    // tests/sessions/v0.4-natural-end.session: St Paul's Hall, the space Drenched opens on, its
    // decay made longer, morphed halfway into Aula Carolina, whose makers faded it out while
    // it could still be heard. Its .expected sound holds how the hall dies away (its impulses
    // come before Morph has faded in); here, both together, and that they wouldn't by the
    // rule of the sessions before it. DRENCHED_UPDATE_SESSIONS=1 writes the session when it is
    // missing: the fixture is made by the build that first saved this.
    const auto file = sessionsDir().getChildFile ("v0.4-natural-end.session");

    if (updating() && ! file.existsAsFile())
    {
        testing::Plugin plugin;
        testing::onMessageThread ([&]
        {
            plugin->getUiState().setProperty (UiIDs::spaceId, "stpauls-ortf", nullptr);
            plugin->getUiState().setProperty (UiIDs::morphSpace, "aachen-aula", nullptr);
            const auto own = library::find ("stpauls-ortf")->info["bands"];
            const auto set = [&] (const juce::String& id, float value)
            {
                auto* param = plugin->getState().getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (value));
            };

            for (int b = 0; b < own.size(); ++b)
                set (ParamIDs::decay[static_cast<size_t> (b)], 1.4f * static_cast<float> (own[b]));

            set (ParamIDs::morph, 50.0f);
            set (ParamIDs::mix, 80.0f);

            juce::MemoryBlock saved;
            plugin->getStateInformation (saved);
            REQUIRE (file.replaceWithData (saved.getData(), saved.getSize()));
        });
    }

    REQUIRE (file.existsAsFile());
    const auto session = bytesOf (file);
    REQUIRE (says (session, loadedEnd));
    const auto now = wetSound (session, 5.0), before = wetSound (without (loadedEnd, session), 5.0);
    CHECK (std::abs (levelBetween (now, 0.1, 0.5) - levelBetween (before, 0.1, 0.5)) < 0.5);
    INFO ("from 3 to 4 s: " << levelBetween (now, 3.0, 4.0) << " dB, by the old rule " << levelBetween (before, 3.0, 4.0) << " dB");
    CHECK (levelBetween (now, 3.0, 4.0) > levelBetween (before, 3.0, 4.0) + 10.0);

    // Every session saved before it plays by the old rule.
    for (const auto& saved : savedSessions())
    {
        INFO (saved.getFileName());
        CHECK (says (bytesOf (saved), loadedEnd) == (saved == file));
    }
}

TEST_CASE ("A library recording its makers faded out rings on in a new session", "[sessions][ending][library]")
{
    // Aula Carolina: the manifest says it is good for its first 1.9 seconds (soundsUntil).
    const auto* space = library::find ("aachen-aula");
    REQUIRE (space != nullptr);
    REQUIRE (std::abs (static_cast<double> (space->info["soundsUntil"]) - 1.9) < 1.0e-9);

    testing::Plugin plugin;
    juce::MemoryBlock session;
    testing::onMessageThread ([&]
    {
        plugin->getUiState().setProperty (UiIDs::spaceId, "aachen-aula", nullptr);

        for (int b = 0; b < space->info["bands"].size(); ++b)
        {
            auto* param = plugin->getState().getParameter (ParamIDs::decay[static_cast<size_t> (b)]);
            param->setValueNotifyingHost (param->convertTo0to1 (static_cast<float> (space->info["bands"][b])));
        }

        plugin->getStateInformation (session);
    });

    const auto now = wetSound (session, 5.0), before = wetSound (without (loadedEnd, session), 5.0);
    const auto fall = [] (const Sound& sound, double at) { return levelBetween (sound, at, at + 0.3) - levelBetween (sound, at - 0.6, at - 0.3); };

    // It went by 60 dB in about 4 seconds until then, so by about 9 dB from one of these to the next.
    for (const auto at : { 2.4, 3.0, 3.6 })
    {
        INFO (at << " s: " << fall (now, at) << " dB, by the old rule " << fall (before, at) << " dB");
        CHECK (fall (now, at) > -13.0);
        CHECK (fall (now, at) < -5.0);
    }

    CHECK (levelBetween (now, 3.0, 3.3) > levelBetween (before, 3.0, 3.3) + 10.0);
}

TEST_CASE ("The session saved with an algorithm brings it back, with its diffusion and density", "[sessions][algorithm]")
{
    // tests/sessions/v0.3-algorithm.session: the Hall algorithm playing with diffusion and
    // density moved, scene 1 the Plate algorithm, scene 2 a modelled space. Its .expected
    // sound checks the algorithm is built the same; here, that it comes back and tells
    // older versions it needs this one. DRENCHED_UPDATE_SESSIONS=1 writes the session when
    // it is missing: the fixture is made by the build that first saved algorithms.
    const auto file = sessionsDir().getChildFile ("v0.3-algorithm.session");

    if (updating() && ! file.existsAsFile())
    {
        testing::Plugin plugin;
        testing::onMessageThread ([&]
        {
            auto ui = plugin->getUiState();
            ui.setProperty (UiIDs::spaceId, "algorithm-plate", nullptr);
            REQUIRE (plugin->storeScene (0, "Plate") == 1);
            ui.setProperty (UiIDs::spaceId, bundledSpaces[1].id, nullptr);
            REQUIRE (plugin->storeScene (0, "Chapel") == 2);
            ui.setProperty (UiIDs::spaceId, "algorithm-hall", nullptr);

            for (const auto& [id, value] : { std::pair { ParamIDs::diffusion, 40.0f }, { ParamIDs::density, 75.0f }, { ParamIDs::mix, 60.0f } })
            {
                auto* param = plugin->getState().getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (value));
            }

            juce::MemoryBlock saved;
            plugin->getStateInformation (saved);
            REQUIRE (file.replaceWithData (saved.getData(), saved.getSize()));
        });
    }

    REQUIRE (file.existsAsFile());
    const auto session = bytesOf (file);
    auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
    REQUIRE (xml != nullptr);
    CHECK (xml->getIntAttribute ("minReader") == 3);

    testing::Plugin plugin;
    load (*plugin, session);

    testing::onMessageThread ([&]
    {
        CHECK (plugin->chosenSpaceId() == "algorithm-hall");
        CHECK_FALSE (plugin->savedByNewer());
        CHECK (std::abs (plugin->getState().getRawParameterValue (ParamIDs::diffusion)->load() - 40.0f) < 1.0e-3f);
        CHECK (std::abs (plugin->getState().getRawParameterValue (ParamIDs::density)->load() - 75.0f) < 1.0e-3f);

        plugin->recallScene (1, true);
        CHECK (plugin->chosenSpaceId() == "algorithm-plate");
        plugin->recallScene (2, true);
        CHECK (plugin->chosenSpaceId() == juce::String (bundledSpaces[1].id));
    });
}

TEST_CASE ("The session saved with a mic rig brings its mics and group lanes back", "[sessions][rig]")
{
    // tests/sessions/v0.4-rig.session: a modelled hall heard through a mic rig: a pair of
    // omnis where the main pair stands in a group with no lane (the main kernel), and a
    // spot cardioid and a pair of far omnis in group lanes 1 and 2, with lane 1 at -3 dB
    // and Close/Far leaning far. Its .expected sound checks the mics are built the same;
    // here, that the rig comes back and tells older versions it needs this one.
    // DRENCHED_UPDATE_SESSIONS=1 writes the session when it is missing: the fixture is
    // made by the build that first saved rigs.
    const auto file = sessionsDir().getChildFile ("v0.4-rig.session");

    if (updating() && ! file.existsAsFile())
    {
        testing::Plugin plugin;
        testing::onMessageThread ([&]
        {
            plugin->getUiState().setProperty (UiIDs::spaceId, "modelled-hall", nullptr);
            const auto ack = plugin->applyRigMessage (juce::JSON::parse (R"({"seq":1,"base":0,"ops":[
                {"op":"add","group":{"id":"main","name":"Main pair","role":"tree"}},
                {"op":"add","group":{"id":"spot","name":"Spot","role":"close","closeFar":"close","slot":1}},
                {"op":"add","group":{"id":"far","name":"Far pair","role":"room","closeFar":"far","slot":2}},
                {"op":"add","mic":{"id":"main-l","group":"main","anchor":{"main":true},"pattern":0,"pan":-1}},
                {"op":"add","mic":{"id":"main-r","group":"main","anchor":{"main":true},"pattern":0,"pan":1}},
                {"op":"add","mic":{"id":"spot-1","group":"spot","anchor":{"free":{"x":9,"y":4,"z":2}},"aim":{"az":-20,"el":-10},"pattern":0.5,"pan":-0.3,"delayMs":4}},
                {"op":"add","mic":{"id":"far-l","group":"far","anchor":{"free":{"x":7,"y":24,"z":5}},"aim":{"az":180,"el":0},"pattern":0.25,"pan":-1}},
                {"op":"add","mic":{"id":"far-r","group":"far","anchor":{"free":{"x":11,"y":24,"z":5}},"aim":{"az":180,"el":0},"pattern":0.25,"pan":1,"polarity":true}}]})"));
            REQUIRE (ack.ok);

            for (const auto& [id, value] : { std::pair { ParamIDs::micGroupLevel[0], -3.0f }, { ParamIDs::closeFar, 30.0f }, { ParamIDs::mix, 50.0f } })
            {
                auto* param = plugin->getState().getParameter (id);
                param->setValueNotifyingHost (param->convertTo0to1 (value));
            }

            juce::MemoryBlock saved;
            plugin->getStateInformation (saved);
            REQUIRE (file.replaceWithData (saved.getData(), saved.getSize()));
        });
    }

    REQUIRE (file.existsAsFile());
    const auto session = bytesOf (file);
    auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
    REQUIRE (xml != nullptr);
    CHECK (xml->getIntAttribute ("minReader") == 4);

    testing::Plugin plugin;
    load (*plugin, session);

    testing::onMessageThread ([&]
    {
        CHECK (plugin->chosenSpaceId() == "modelled-hall");
        CHECK_FALSE (plugin->savedByNewer());
        const auto mics = plugin->playingMics();
        REQUIRE (mics.size() == 5);
        CHECK (mics[2].slot == 0);
        CHECK (mics[4].invert);
        CHECK (std::abs (plugin->getState().getRawParameterValue (ParamIDs::closeFar)->load() - 30.0f) < 1.0e-3f);
    });
}

TEST_CASE ("The session saved with a described room brings the room back as described", "[sessions][describe]")
{
    // tests/sessions/v0.2-described.session: a room described in words playing (a stone
    // chapel with a reshaped decay), and scenes of a described bathroom and a modelled
    // space. Its .expected sound checks the room is built the same; here, that it comes
    // back as the same description. DRENCHED_UPDATE_SESSIONS=1 writes the session when it
    // is missing: the fixture is made by the build that first saved described rooms.
    const auto file = sessionsDir().getChildFile ("v0.2-described.session");

    if (updating() && ! file.existsAsFile())
    {
        testing::Plugin plugin;
        testing::onMessageThread ([&]
        {
            REQUIRE (plugin->describeRoom ("small tiled bathroom", "", true)["place"].toString().contains ("bathroom"));
            REQUIRE (plugin->storeScene (0, "Bathroom") == 1);
            plugin->getUiState().setProperty (UiIDs::spaceId, bundledSpaces[0].id, nullptr);
            REQUIRE (plugin->storeScene (0, "Hall") == 2);
            REQUIRE (plugin->describeRoom ("stone chapel with wooden pews, 12 m long", "Village chapel", true)["place"].toString().contains ("chapel"));

            auto* mix = plugin->getState().getParameter (ParamIDs::mix);
            mix->setValueNotifyingHost (mix->convertTo0to1 (70.0f));
            auto* top = plugin->getState().getParameter (ParamIDs::decay[7]);
            top->setValueNotifyingHost (top->convertTo0to1 (0.6f));

            juce::MemoryBlock saved;
            plugin->getStateInformation (saved);
            REQUIRE (file.replaceWithData (saved.getData(), saved.getSize()));
        });
    }

    REQUIRE (file.existsAsFile());
    testing::Plugin plugin;
    load (*plugin, bytesOf (file));

    testing::onMessageThread ([&]
    {
        CHECK (plugin->chosenSpaceId() == "described");
        const auto room = plugin->describedRoomInfo();
        CHECK (room["name"].toString() == "Village chapel");
        CHECK (room["kind"].toString() == "chapel");
        CHECK (room["from"].toString() == "words");
        CHECK (room["words"].toString() == "stone chapel with wooden pews, 12 m long");
        CHECK (std::abs (static_cast<double> (room["D"]) - 12.0) < 0.01);
        CHECK (room["bands"].size() == 8);

        // The room as the words gave it then, not as the describer would give it now:
        // a session keeps playing the same however the describer is improved later.
        const auto saved = room["bands"];
        const auto fresh = plugin->describeRoom (room["words"].toString(), "", false)["bands"];
        INFO ("saved " << juce::JSON::toString (saved) << ", described now " << juce::JSON::toString (fresh));
        CHECK (saved.size() == fresh.size());

        plugin->recallScene (1, true);
        CHECK (plugin->chosenSpaceId() == "described");
        CHECK (plugin->describedRoomInfo()["place"].toString().contains ("bathroom"));
        plugin->recallScene (2, true);
        CHECK (plugin->chosenSpaceId() == juce::String (bundledSpaces[0].id));
    });
}

TEST_CASE ("Scenes in saved sessions bring back what they stored", "[sessions][scenes]")
{
    // A scene names its parameters by id, as the session does, and its space; recalled
    // in this version it plays what it stored, with a parameter newer than the scene at
    // its default.
    auto scenesSeen = 0;

    for (const auto& file : savedSessions())
    {
        INFO (file.getFileName());
        const auto session = bytesOf (file);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (session.getData(), static_cast<int> (session.getSize()));
        REQUIRE (xml != nullptr);
        const auto* stored = xml->getChildByName ("scenes");

        if (stored == nullptr)
            continue;

        testing::Plugin plugin;
        load (*plugin, session);

        for (const auto* scene : stored->getChildIterator())
        {
            const auto number = scene->getIntAttribute ("number");
            INFO ("scene " << number << " (" << scene->getStringAttribute ("name") << ")");
            ++scenesSeen;

            testing::onMessageThread ([&] { plugin->recallScene (number, true); });

            for (const auto& [id, value] : valuesOf (*plugin))
            {
                if (! SceneIDs::isStored (id))
                    continue;

                auto* param = dynamic_cast<juce::RangedAudioParameter*> (plugin->getState().getParameter (id));
                const auto wanted = scene->hasAttribute (id) ? param->convertFrom0to1 (param->convertTo0to1 (static_cast<float> (scene->getDoubleAttribute (id))))
                                                             : param->convertFrom0to1 (param->getDefaultValue());
                INFO (id << ": " << value << ", wanted " << wanted);
                CHECK (std::abs (value - wanted) <= 1.0e-3f * std::max (1.0f, std::abs (wanted)));
            }

            testing::onMessageThread ([&]
            {
                CHECK (plugin->chosenSpaceId() == scene->getStringAttribute ("spaceId"));
                CHECK (plugin->getUiState().getProperty (UiIDs::speakers).toString() == scene->getStringAttribute ("speakers"));

                if (scene->getStringAttribute ("spaceId") == "user")
                {
                    const auto info = plugin->impulseResponseInfo();
                    CHECK_FALSE (static_cast<bool> (info["missing"]));
                    CHECK (plugin->getUiState().getProperty (UiIDs::irName).toString() == scene->getStringAttribute ("irName"));
                }
            });
        }
    }

    CHECK (scenesSeen >= 3);
}

TEST_CASE ("Every parameter that has shipped is still there, the same", "[sessions]")
{
    // Sessions, scenes and host automation name a parameter by id, and a session that
    // doesn't mention one plays it at its default, as the version before it did. So no
    // parameter that has shipped may go or be renamed, nor its default or range change,
    // unnoticed, and a new one's default is signed off when it is added:
    // tests/sessions/parameters.txt lists them all, in the order hosts see them.
    const auto listFile = sessionsDir().getChildFile ("parameters.txt");
    constexpr std::array<float, 3> marks { 0.25f, 0.5f, 0.75f };

    const auto number = [] (float v) { return juce::String::formatted ("%.6g", static_cast<double> (v)); };
    const auto describe = [&] (const juce::RangedAudioParameter& param)
    {
        juce::StringArray fields { param.paramID, number (param.convertFrom0to1 (param.getDefaultValue())),
                                   number (param.getNormalisableRange().start), number (param.getNormalisableRange().end) };

        for (const auto mark : marks)
            fields.add (number (param.convertFrom0to1 (mark)));

        return fields;
    };

    testing::Plugin plugin;
    juce::StringArray shipped, rewritten;
    std::map<juce::String, juce::StringArray> now;

    for (auto* parameter : plugin->getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
        REQUIRE (ranged != nullptr);
        const auto fields = describe (*ranged);
        shipped.add (ranged->paramID);
        now[ranged->paramID] = fields;
        rewritten.add (fields.joinIntoString (" "));
    }

    juce::StringArray listed, lines;
    lines.addLines (listFile.loadFileAsString());

    if (updating())
    {
        // A deliberate change, or a new parameter whose default is how the plugin played
        // before it existed: DRENCHED_UPDATE_SESSIONS=1, saying why.
        juce::StringArray kept;

        for (const auto& line : lines)
            if (line.trim().startsWith ("#"))
                kept.add (line);

        kept.addArray (rewritten);
        listFile.replaceWithText (kept.joinIntoString ("\n") + "\n");
        return;
    }

    REQUIRE (listFile.existsAsFile());

    for (const auto& line : lines)
    {
        const auto fields = juce::StringArray::fromTokens (line.upToFirstOccurrenceOf ("#", false, false), " ", "");

        if (fields.isEmpty())
            continue;

        const auto& id = fields[0];
        INFO (id);
        listed.add (id);

        // Gone or renamed: every session that set it would play it at its default.
        CHECK (now.count (id) > 0);

        if (now.count (id) == 0)
            continue;

        const auto& current = now.at (id);
        REQUIRE (fields.size() == current.size());

        for (int i = 1; i < fields.size(); ++i)
        {
            const auto wanted = fields[i].getDoubleValue(), value = current[i].getDoubleValue();
            INFO ((i == 1 ? "default" : i == 2 ? "lowest" : i == 3 ? "highest" : "value at a mark of the host's range")
                  << ": " << current[i] << ", listed " << fields[i]);
            CHECK (std::abs (value - wanted) <= 1.0e-4 * std::max (1.0, std::abs (wanted)));
        }
    }

    juce::StringArray unlisted;

    for (const auto& id : shipped)
        if (! listed.contains (id))
            unlisted.add (id);

    INFO ("Not in tests/sessions/parameters.txt (once its default is how the plugin played before it, run with "
          "DRENCHED_UPDATE_SESSIONS=1 to add): " << unlisted.joinIntoString (", "));
    CHECK (unlisted.isEmpty());

    // In the same order, which some hosts follow.
    if (unlisted.isEmpty() && listed.size() == shipped.size())
        CHECK (listed == shipped);
}

TEST_CASE ("New parameters leave the ones before them where an Audio Unit listed them", "[sessions]")
{
    // Logic and GarageBand keep automation by a parameter's place in the Audio Unit's list, not by
    // its id. JUCE sorts that list by version hint, then by the id's hash (GetParameterList in
    // juce_audio_plugin_client_AU_1.mm), so a new parameter that shared the hint of older ones would
    // land among them, and a song's automation of one control would play another. Each new one takes
    // the next hint instead, which puts it last. (Build 467, the testers' beta of 17 December 2026,
    // had the first 135, all with hint 1: that list is as it is.)
    constexpr std::size_t inBuild467 = 135;
    testing::Plugin plugin;
    std::vector<const juce::RangedAudioParameter*> parameters;

    for (const auto* parameter : plugin->getParameters())
        parameters.push_back (dynamic_cast<const juce::RangedAudioParameter*> (parameter));

    // The list of a version with only the first so many of them.
    const auto listOf = [&] (std::size_t count)
    {
        std::vector<std::tuple<int, int, juce::String>> list;

        for (std::size_t i = 0; i < count; ++i)
            list.emplace_back (parameters[i]->getVersionHint(), parameters[i]->paramID.hashCode() & 0x7fffffff, parameters[i]->paramID);

        std::sort (list.begin(), list.end());
        return list;
    };

    REQUIRE (parameters.size() >= inBuild467);

    for (std::size_t i = 0; i < inBuild467; ++i)
        CHECK (parameters[i]->getVersionHint() == 1);

    for (auto count = inBuild467; count < parameters.size(); ++count)
    {
        INFO (parameters[count]->paramID << " needs version hint " << parameters[count - 1]->getVersionHint() + 1);
        const auto before = listOf (count), after = listOf (count + 1);
        CHECK (std::equal (before.begin(), before.end(), after.begin()));
    }

    // Two ids with one hash would be one parameter to every host.
    std::set<int> hashes;

    for (const auto* parameter : parameters)
        CHECK (hashes.insert (parameter->paramID.hashCode() & 0x7fffffff).second);
}

TEST_CASE ("Every parameter is in the list the interface follows", "[session]")
{
    // The editor keeps a flag per entry of ParamIDs::ordered and the page is sent only
    // those parameters, so a parameter left out of it would never reach the page.
    testing::Plugin plugin;
    const auto& parameters = plugin->getParameters();
    REQUIRE (parameters.size() == static_cast<int> (ParamIDs::ordered.size()));

    for (auto* parameter : parameters)
    {
        const auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter);
        REQUIRE (withId != nullptr);
        INFO (withId->paramID);
        CHECK (ParamIDs::all().indexOf (withId->paramID) >= 0);
    }
}

TEST_CASE ("Every space a session or scene can name is still there, the same", "[sessions]")
{
    // Sessions and scenes name their space by id (beta 1's modelled spaces by place in the
    // list), and a name not found plays the first modelled space instead. So no space that
    // has shipped may go, move or be renamed, nor its recording change unnoticed:
    // tests/sessions/spaces.txt lists them all, with a fingerprint of each recording.
    const auto listFile = sessionsDir().getChildFile ("spaces.txt");
    const auto fingerprint = [] (const LibrarySpace& space)
    {
        auto hash = 14695981039346656037ull; // 64-bit FNV-1a

        for (int i = 0; i < space.size; ++i)
            hash = (hash ^ static_cast<unsigned char> (space.data[i])) * 1099511628211ull;

        return juce::String::toHexString (static_cast<juce::int64> (hash)).paddedLeft ('0', 16);
    };

    juce::StringArray listed, lines;
    lines.addLines (listFile.loadFileAsString());
    int modelled = 0, algorithms = 0;

    for (const auto& line : lines)
    {
        const auto fields = juce::StringArray::fromTokens (line.upToFirstOccurrenceOf ("#", false, false), " ", "");

        if (fields.isEmpty())
            continue;

        const auto& id = fields[0];
        INFO (id);
        listed.add (id);

        if (id.startsWith ("algorithm-"))
        {
            // In their original order too, kept with the modelled spaces.
            REQUIRE (algorithms < static_cast<int> (algorithmSpaces.size()));
            CHECK (id == algorithmSpaces[static_cast<size_t> (algorithms++)].id);
            continue;
        }

        if (id.startsWith ("modelled-"))
        {
            // In their original order, for beta 1's sessions.
            REQUIRE (modelled < static_cast<int> (bundledSpaces.size()));
            CHECK (id == bundledSpaces[static_cast<size_t> (modelled++)].id);
            continue;
        }

        const auto* space = library::find (id);
        REQUIRE (space != nullptr);

        // A deliberate change of recording: DRENCHED_UPDATE_SESSIONS=1, saying why.
        if (! updating())
            CHECK (fields[1] == fingerprint (*space));
    }

    CHECK (modelled == static_cast<int> (bundledSpaces.size()));

    if (! updating())
    {
        INFO ("An algorithm is missing from tests/sessions/spaces.txt (run with DRENCHED_UPDATE_SESSIONS=1 to add)");
        CHECK (algorithms == static_cast<int> (algorithmSpaces.size()));
    }

    // A space added since is listed too, so it is kept from now on.
    juce::StringArray unlisted, rewritten;

    for (const auto& space : library::spaces())
    {
        if (! listed.contains (space.id))
            unlisted.add (space.id);

        rewritten.add (space.id + " " + fingerprint (space));
    }

    if (updating())
    {
        juce::StringArray kept;

        for (const auto& line : lines)
            if (line.trim().startsWith ("#") || line.startsWith ("modelled-"))
                kept.add (line);

        for (const auto& algorithm : algorithmSpaces)
            kept.add (algorithm.id);

        kept.addArray (rewritten);
        listFile.replaceWithText (kept.joinIntoString ("\n") + "\n");
    }
    else
    {
        INFO ("Not in tests/sessions/spaces.txt (run with DRENCHED_UPDATE_SESSIONS=1 to add): " << unlisted.joinIntoString (", "));
        CHECK (unlisted.isEmpty());
    }
}

