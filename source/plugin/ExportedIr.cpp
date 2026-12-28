#include "ExportedIr.h"

#include "Library.h"
#include "Parameters.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>

namespace drenched
{

juce::Optional<juce::AudioPlayHead::PositionInfo> ExportedIr::Tempo::getPosition() const
{
    PositionInfo info;

    if (bpm > 0.0)
        info.setBpm (bpm);

    return info;
}

ExportedIr::ExportedIr (DrenchedProcessor& source, Kind kindIn)
    : twin (std::make_unique<DrenchedProcessor>()), kind (kindIn)
{
    if (source.getSampleRate() > 0.0)
        rate = std::clamp (source.getSampleRate(), DrenchedProcessor::lowestRate, DrenchedProcessor::highestRate);

    tempo.bpm = source.hostTempoBpm();

    juce::MemoryBlock session;
    source.getStateInformation (session);
    twin->setStateInformation (session.getData(), static_cast<int> (session.getSize()));

    const auto set = [this] (const char* id, float value)
    {
        if (auto* p = twin->getState().getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    set (ParamIDs::mix, 100.0f);
    set (ParamIDs::output, 0.0f);
    set (ParamIDs::freeze, 0.0f);
    set (ParamIDs::ducking, 0.0f);
    set (ParamIDs::deEss, 0.0f); // it answers the sound going in, and an impulse is as sharp as they come
    set (ParamIDs::drive, 0.0f); // it bends loud sounds more than quiet ones, which no impulse response can hold

    // Nor can it hold a loudspeaker's curve. A door or a wall only filters, and stays.
    if (PlayedThrough::recipeFor (playedThrough::thingAt (twin->getState().getRawParameterValue (ParamIDs::through)->load())).grit > 0.0f)
        set (ParamIDs::through, 0.0f);

    set (ParamIDs::bypass, 0.0f);
    set (ParamIDs::lowCpu, 0.0f); // the same sound, later

    twin->setPlayHead (&tempo);
    twin->setNonRealtime (true);
}

ExportedIr::~ExportedIr() = default;

std::vector<std::vector<float>> ExportedIr::render (const std::atomic<bool>& stop)
{
    constexpr int block = 512;
    twin->setRateAndBufferSizeDetails (rate, block);
    twin->prepareToPlay (rate, block);

    const auto channels = std::max (twin->getTotalNumInputChannels(), twin->getTotalNumOutputChannels());
    juce::AudioBuffer<float> buffer (channels, block);
    juce::MidiBuffer midi;

    const auto play = [&]
    {
        twin->processBlock (buffer, midi);
    };

    // Whatever glides to its setting gets there before the impulse.
    for (int n = 0; n < static_cast<int> (rate * 0.5); n += block)
    {
        if (stop.load())
            return {};

        buffer.clear();
        play();
    }

    const auto latency = std::max (0, twin->getLatencySamples());
    const auto tail = twin->getTailLengthSeconds();
    const auto seconds = std::isfinite (tail) ? std::min (tail + 0.5, longestSeconds) : longestSeconds;
    const auto length = static_cast<size_t> (seconds * rate);
    std::vector<std::vector<float>> out;

    for (int input = 0; input < (kind == Kind::trueStereo ? 2 : 1); ++input)
    {
        const auto first = out.size();
        out.resize (first + 2);

        for (auto side = first; side < out.size(); ++side)
            out[side].reserve (length + static_cast<size_t> (latency + block));

        for (size_t done = 0; done < length + static_cast<size_t> (latency); done += block)
        {
            if (stop.load())
                return {};

            buffer.clear();

            if (done == 0)
                for (int ch = 0; ch < 2; ++ch)
                    if (kind == Kind::stereo || ch == input)
                        buffer.setSample (ch, 0, 1.0f);

            play();

            for (int ch = 0; ch < 2; ++ch)
                out[first + static_cast<size_t> (ch)].insert (out[first + static_cast<size_t> (ch)].end(),
                                                              buffer.getReadPointer (ch), buffer.getReadPointer (ch) + block);
        }
    }

    float peak = 0.0f;

    for (auto& side : out)
    {
        side.erase (side.begin(), side.begin() + latency);
        side.resize (length);

        for (const auto x : side)
            peak = std::max (peak, std::abs (x));
    }

    if (! (peak > 1.0e-7f))
        return {};

    // Ends 100 dB below the loudest sample, all sides together, with a short fade.
    size_t end = 0;

    for (const auto& side : out)
        for (auto n = side.size(); n > end; --n)
            if (std::abs (side[n - 1]) > peak * 1.0e-5f)
            {
                end = n;
                break;
            }

    const auto fade = static_cast<size_t> (rate * 0.01);
    end = std::min (end + fade, length);

    for (auto& side : out)
    {
        side.resize (end);

        for (size_t n = 0; n < std::min (fade, end); ++n)
            side[end - 1 - n] *= static_cast<float> (n) / static_cast<float> (fade);
    }

    return out;
}

juce::String creditFor (DrenchedProcessor& source)
{
    juce::StringArray credits;

    const auto add = [&credits] (const juce::String& id)
    {
        const auto* space = library::find (id);

        if (space == nullptr || space->info["credit"].toString().isEmpty())
            return;

        credits.addIfNotAlreadyThere (space->info["name"].toString() + ": " + space->info["credit"].toString() + ", "
                                      + space->info["licence"].toString() + ", " + space->info["licenceUrl"].toString()
                                      + ". Changed with Drenched.");
    };

    add (source.chosenSpaceId());

    if (const auto* morph = source.getState().getRawParameterValue (ParamIDs::morph); morph != nullptr && morph->load() > 0.0f)
        add (source.getUiState().getProperty (UiIDs::morphSpace).toString());

    return credits.joinIntoString (" ");
}

} // namespace drenched
