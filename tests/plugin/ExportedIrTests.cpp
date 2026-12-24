#include "PluginTestHelpers.h"

#include <ExportedIr.h>
#include <Library.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

using namespace drenched;

/*  A reverb saved as an impulse response file: convolving with the file has to sound as
    the plugin does. */

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 512;

    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        REQUIRE (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    std::unique_ptr<DrenchedProcessor> shaped()
    {
        auto p = std::make_unique<DrenchedProcessor>();
        p->setNonRealtime (true);
        set (*p, ParamIDs::mix, 100.0f);
        set (*p, ParamIDs::predelay, 40.0f);
        set (*p, ParamIDs::width, 140.0f);
        set (*p, ParamIDs::brightness, 4.0f);
        set (*p, ParamIDs::wetHighCut, 9000.0f);
        set (*p, "decay1k", 1.1f);
        p->setRateAndBufferSizeDetails (rate, block);
        p->prepareToPlay (rate, block);
        return p;
    }

    const std::atomic<bool> goOn { false };
}

TEST_CASE ("A reverb saved as an impulse response sounds as the plugin does", "[plugin][export]")
{
    auto plugin = shaped();

    // Noise on the left and other noise on the right, through the plugin, once it has settled.
    constexpr size_t fed = 3000, heard = 24000;
    std::mt19937 random (7);
    std::uniform_real_distribution<float> noise (-0.5f, 0.5f);
    std::vector<std::vector<float>> in (2, std::vector<float> (fed));

    for (auto& side : in)
        for (auto& x : side)
            x = noise (random);

    const auto latency = static_cast<size_t> (plugin->getLatencySamples());
    juce::AudioBuffer<float> buffer (std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
    juce::MidiBuffer midi;
    constexpr size_t settle = 48 * block;
    std::vector<std::vector<float>> played (2);

    for (size_t n = 0; n < settle + latency + heard + block; n += block)
    {
        buffer.clear();

        for (int ch = 0; ch < 2; ++ch)
            for (size_t i = 0; i < static_cast<size_t> (block); ++i)
                if (n + i >= settle && n + i - settle < fed)
                    buffer.setSample (ch, static_cast<int> (i), in[static_cast<size_t> (ch)][n + i - settle]);

        plugin->processBlock (buffer, midi);

        for (int ch = 0; ch < 2; ++ch)
            played[static_cast<size_t> (ch)].insert (played[static_cast<size_t> (ch)].end(), buffer.getReadPointer (ch), buffer.getReadPointer (ch) + block);
    }

    // What an impulse response can't hold, or that belongs to the mix, is left out of it.
    set (*plugin, ParamIDs::mix, 25.0f);
    set (*plugin, ParamIDs::output, -9.0f);
    set (*plugin, ParamIDs::freeze, 1.0f);
    set (*plugin, ParamIDs::ducking, 80.0f);
    set (*plugin, ParamIDs::bypass, 1.0f);

    const auto trueStereo = ExportedIr (*plugin, ExportedIr::Kind::trueStereo).render (goOn);
    REQUIRE (trueStereo.size() == 4);
    REQUIRE (trueStereo[0].size() > static_cast<size_t> (rate * 0.5));

    double wrong = 0.0, right = 0.0;

    for (size_t side = 0; side < 2; ++side)
    {
        for (size_t n = 0; n < heard; n += 7)
        {
            double sum = 0.0;

            for (size_t from = 0; from < 2; ++from)
            {
                const auto& path = trueStereo[from * 2 + side];

                for (size_t i = 0; i < fed && i <= n; ++i)
                    if (n - i < path.size())
                        sum += static_cast<double> (in[from][i]) * static_cast<double> (path[n - i]);
            }

            const auto x = static_cast<double> (played[side][settle + latency + n]);
            wrong += (x - sum) * (x - sum);
            right += x * x;
        }
    }

    REQUIRE (right > 0.0);
    CAPTURE (10.0 * std::log10 (wrong / right));
    CHECK (wrong < right * 1.0e-6); // 60 dB down

    // Stereo is what a sound in the middle hears.
    const auto stereo = ExportedIr (*plugin, ExportedIr::Kind::stereo).render (goOn);
    REQUIRE (stereo.size() == 2);
    auto furthest = 0.0f, loudest = 0.0f;

    for (size_t side = 0; side < 2; ++side)
        for (size_t n = 0; n < static_cast<size_t> (rate * 0.4); ++n)
        {
            furthest = std::max (furthest, std::abs (stereo[side][n] - trueStereo[side][n] - trueStereo[2 + side][n]));
            loudest = std::max (loudest, std::abs (stereo[side][n]));
        }

    CHECK (furthest < loudest * 1.0e-3f);
}

TEST_CASE ("Saving a reverb leaves the plugin's own settings alone and stops when told", "[plugin][export]")
{
    auto plugin = shaped();
    set (*plugin, ParamIDs::mix, 31.0f);
    juce::MemoryBlock before, after;
    plugin->getStateInformation (before);

    const std::atomic<bool> stop { true };
    CHECK (ExportedIr (*plugin, ExportedIr::Kind::stereo).render (stop).empty());

    plugin->getStateInformation (after);
    CHECK (before == after);
}

TEST_CASE ("A saved reverb carries the credit its recording asks for", "[plugin][export]")
{
    auto plugin = shaped();
    const auto id = plugin->chosenSpaceId();
    REQUIRE (library::find (id) != nullptr);
    const auto credit = creditFor (*plugin);
    CHECK (credit.contains (library::find (id)->info["credit"].toString()));
    CHECK (credit.contains ("https://"));

    plugin->getUiState().setProperty (UiIDs::spaceId, "modelled-hall", nullptr);
    CHECK (creditFor (*plugin).isEmpty());

    const auto folder = juce::File::createTempFile ("exports");
    const auto file = DrenchedProcessor::writeCapture ({ { 0.5f, 0.25f }, { 0.5f, 0.25f } }, rate, folder, "Hall: A/B", credit);
    REQUIRE (file.existsAsFile());
    CHECK (file.getFileName().startsWith ("Hall AB "));

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));
    REQUIRE (reader != nullptr);
    CHECK (reader->metadataValues[juce::WavAudioFormat::riffInfoCopyright] == credit);
    reader.reset();
    folder.deleteRecursively();
}
