#pragma once

#include <drenched/Ambisonics.h>
#include <drenched/SpeakerLayout.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cmath>
#include <optional>

namespace drenched
{

/** Where each JUCE speaker sits, for the engine (ITU-R BS.775 and the Dolby
    Atmos bed and height positions). */
namespace channelLayouts
{
    inline std::optional<Speaker> speakerFor (juce::AudioChannelSet::ChannelType type)
    {
        using T = juce::AudioChannelSet;

        struct Entry { T::ChannelType type; Speaker speaker; };

        static const Entry table[] {
            { T::left,              { -30.0f, 0.0f } },   { T::right,             { 30.0f, 0.0f } },
            { T::centre,            { 0.0f, 0.0f } },     { T::LFE,               { 0.0f, 0.0f, true } },
            { T::LFE2,              { 0.0f, 0.0f, true } },
            { T::leftSurround,      { -110.0f, 0.0f } },  { T::rightSurround,     { 110.0f, 0.0f } },
            { T::leftCentre,        { -15.0f, 0.0f } },   { T::rightCentre,       { 15.0f, 0.0f } },
            { T::centreSurround,    { 180.0f, 0.0f } },
            { T::leftSurroundSide,  { -90.0f, 0.0f } },   { T::rightSurroundSide, { 90.0f, 0.0f } },
            { T::leftSurroundRear,  { -150.0f, 0.0f } },  { T::rightSurroundRear, { 150.0f, 0.0f } },
            { T::wideLeft,          { -60.0f, 0.0f } },   { T::wideRight,         { 60.0f, 0.0f } },
            { T::topMiddle,         { 0.0f, 90.0f } },
            { T::topFrontLeft,      { -45.0f, 45.0f } },  { T::topFrontCentre,    { 0.0f, 45.0f } },
            { T::topFrontRight,     { 45.0f, 45.0f } },
            { T::topRearLeft,       { -135.0f, 45.0f } }, { T::topRearCentre,     { 180.0f, 45.0f } },
            { T::topRearRight,      { 135.0f, 45.0f } },
            { T::topSideLeft,       { -90.0f, 45.0f } },  { T::topSideRight,      { 90.0f, 45.0f } },
        };

        for (const auto& entry : table)
            if (entry.type == type)
                return entry.speaker;

        return std::nullopt;
    }

    /** The engine's layout for a channel set, in channel order; empty if any
        channel has no place (discrete channels, Ambisonics above third order)
        or it is too big. Ambisonics of first to third order (AmbiX: ACN
        order, SN3D) is the engine's Ambisonic layout of that order. */
    inline SpeakerLayout speakersOf (const juce::AudioChannelSet& set)
    {
        if (set.size() == 1)
            return layouts::mono();

        if (const auto order = set.getAmbisonicOrder(); order >= 1)
            return order <= layouts::maxAmbisonicOrder && set.size() == (order + 1) * (order + 1)
                       ? layouts::ambisonic (order)
                       : SpeakerLayout {};

        SpeakerLayout speakers;

        if (set.isDisabled() || set.isDiscreteLayout() || static_cast<std::size_t> (set.size()) > maxChannels)
            return speakers;

        for (const auto type : set.getChannelTypes())
        {
            const auto speaker = speakerFor (type);

            if (! speaker.has_value())
                return {};

            speakers.push_back (*speaker);
        }

        return speakers;
    }

    /** Which speaker each channel of an impulse response file is for: the
        file's own channel layout when it has one (a WAV channel mask), or else
        the WAV order for its channel count (L R C LFE, back left and right,
        side left and right, then the heights). Empty when there is no telling.
        Not for a file of 1, 2 or 4 channels by itself, which is mono, stereo or
        true stereo. */
    inline SpeakerLayout fileLayout (const juce::AudioChannelSet& fromFile, int numChannels)
    {
        using T = juce::AudioChannelSet;

        const auto with = [] (std::initializer_list<T::ChannelType> types)
        {
            T set;

            for (auto t : types)
                set.addChannel (t);

            return set;
        };

        // JUCE reads a maskless 7 or 8 channel WAV as SDDS, which reverb files never are.
        const auto sdds = fromFile == T::create7point0SDDS() || fromFile == T::create7point1SDDS();
        auto set = fromFile;

        if (set.size() != numChannels || sdds || set.isDiscreteLayout())
        {
            const auto back = { T::left, T::right, T::centre, T::LFE, T::leftSurround, T::rightSurround,
                                T::leftSurroundSide, T::rightSurroundSide, T::topFrontLeft, T::topFrontRight,
                                T::topRearLeft, T::topRearRight };

            switch (numChannels)
            {
                case 3:  set = T::createLCR(); break;
                case 4:  set = T::quadraphonic(); break;
                case 5:  set = T::create5point0(); break;
                case 6:  set = T::create5point1(); break;
                case 7:  set = with ({ T::left, T::right, T::centre, T::leftSurround, T::rightSurround, T::leftSurroundSide, T::rightSurroundSide }); break;
                case 8:  set = with ({ T::left, T::right, T::centre, T::LFE, T::leftSurround, T::rightSurround, T::leftSurroundSide, T::rightSurroundSide }); break;
                case 10: set = with ({ T::left, T::right, T::centre, T::LFE, T::leftSurround, T::rightSurround, T::leftSurroundSide, T::rightSurroundSide,
                                       T::topFrontLeft, T::topFrontRight }); break;
                case 12: set = with (back); break;
                default: return {};
            }
        }

        auto speakers = speakersOf (set);

        // In WAV terms "surround" is the back pair once there are side speakers too.
        if (! speakers.empty() && set.getChannelIndexForType (T::leftSurroundSide) >= 0)
        {
            for (const auto [type, azimuth] : { std::pair { T::leftSurround, -150.0f }, std::pair { T::rightSurround, 150.0f } })
                if (const auto index = set.getChannelIndexForType (type); index >= 0)
                    speakers[static_cast<size_t> (index)].azimuth = azimuth;
        }

        return speakers;
    }

    /** A layout's usual name: 5.1, 7.1.4, 5.0 and so on (ear-level speakers,
        LFE, heights). */
    inline juce::String nameOf (const SpeakerLayout& layout)
    {
        if (layouts::isAmbisonic (layout))
        {
            const auto order = layouts::ambisonicOrder (layout);
            return order == 1 ? juce::String ("Ambisonics (AmbiX)")
                              : "Ambisonics (AmbiX), " + juce::String (order == 2 ? "2nd" : "3rd") + " order";
        }

        int ear = 0, lfe = 0, height = 0;

        for (const auto& s : layout)
            (s.lfe ? lfe : s.elevation >= 10.0f ? height : ear) += 1;

        return juce::String (ear) + "." + juce::String (lfe) + (height > 0 ? "." + juce::String (height) : juce::String());
    }

    inline bool isSupported (const juce::AudioChannelSet& set)
    {
        return ! speakersOf (set).empty();
    }

    inline bool isAmbisonic (const juce::AudioChannelSet& set)
    {
        return set.getAmbisonicOrder() >= 1;
    }

    /** An Ambisonic channel's usual letter, in ACN order: W, then Y Z X for first
        order, V T R S U for second and Q O M K L N P for third. Empty past third
        order. */
    inline juce::String ambisonicLetter (int acn)
    {
        return acn >= 0 && acn < 16 ? juce::String::charToString (juce::String ("WYZXVTRSUQOMKLNP")[acn]) : juce::String();
    }

    /** How a mic group's reverberation, made for the main output's speakers, plays on a
        group output with other speakers: gains [to channel][from channel]. The same layout
        plays channel for channel. Otherwise a speaker the group output also has plays there
        whole; any other goes to its nearest speaker on the group output at -3 dB (split
        between the nearest when two are as near, as a centre between left and right), and
        a mono group output takes everything at a level that keeps its power. An LFE plays
        only on an LFE. */
    using Fold = std::array<std::array<float, maxChannels>, maxChannels>;

    inline Fold fold (const juce::AudioChannelSet& from, const juce::AudioChannelSet& to)
    {
        Fold gains {};
        const auto fromTypes = from.getChannelTypes();
        const auto toTypes = to.getChannelTypes();
        const auto numFrom = std::min (fromTypes.size(), static_cast<int> (maxChannels));
        const auto numTo = std::min (toTypes.size(), static_cast<int> (maxChannels));
        const auto isLfe = [] (juce::AudioChannelSet::ChannelType t)
        {
            return t == juce::AudioChannelSet::LFE || t == juce::AudioChannelSet::LFE2;
        };

        if (numTo == 0)
            return gains;

        if (from == to)
        {
            for (int c = 0; c < numFrom; ++c)
                gains[static_cast<std::size_t> (c)][static_cast<std::size_t> (c)] = 1.0f;

            return gains;
        }

        if (numTo == 1)
        {
            int heard = 0;

            for (int f = 0; f < numFrom; ++f)
                heard += isLfe (fromTypes[f]) ? 0 : 1;

            for (int f = 0; f < numFrom; ++f)
                if (! isLfe (fromTypes[f]) || numFrom == 1)
                    gains[0][static_cast<std::size_t> (f)] = 1.0f / std::sqrt (static_cast<float> (std::max (1, heard)));

            return gains;
        }

        for (int f = 0; f < numFrom; ++f)
        {
            const auto type = fromTypes[f];

            if (const auto same = toTypes.indexOf (type); same >= 0 && same < numTo)
            {
                gains[static_cast<std::size_t> (same)][static_cast<std::size_t> (f)] = 1.0f;
                continue;
            }

            const auto where = speakerFor (type);

            if (isLfe (type) || ! where.has_value())
                continue;

            // How far apart two speakers are, in degrees round and up.
            const auto apart = [&where] (juce::AudioChannelSet::ChannelType other)
            {
                const auto s = speakerFor (other);

                if (! s.has_value() || s->lfe)
                    return 1.0e9f;

                auto round = std::abs (s->azimuth - where->azimuth);
                round = std::min (round, 360.0f - round);
                return round + std::abs (s->elevation - where->elevation);
            };

            auto nearest = 1.0e9f;

            for (int t = 0; t < numTo; ++t)
                nearest = std::min (nearest, apart (toTypes[t]));

            if (nearest >= 1.0e9f)
                continue;

            int ties = 0;

            for (int t = 0; t < numTo; ++t)
                ties += apart (toTypes[t]) <= nearest + 1.0f ? 1 : 0;

            for (int t = 0; t < numTo; ++t)
                if (apart (toTypes[t]) <= nearest + 1.0f)
                    gains[static_cast<std::size_t> (t)][static_cast<std::size_t> (f)] = ties > 1 ? 1.0f / std::sqrt (static_cast<float> (ties))
                                                                                                 : std::sqrt (0.5f);
        }

        return gains;
    }

    /** Whether an extensible WAV file says it holds B-format (the type .amb
        files use, always in FuMa order). */
    inline bool hasBFormatType (const juce::File& file)
    {
        juce::FileInputStream in (file);

        if (! in.openedOk() || in.readInt() != (int) juce::ByteOrder::littleEndianInt ("RIFF"))
            return false;

        in.readInt();

        if (in.readInt() != (int) juce::ByteOrder::littleEndianInt ("WAVE"))
            return false;

        // Chunks until "fmt ", which comes early.
        for (int chunk = 0; chunk < 16 && ! in.isExhausted(); ++chunk)
        {
            const auto id = in.readInt();
            const auto size = static_cast<juce::uint32> (in.readInt());
            const auto next = in.getPosition() + static_cast<juce::int64> (size + (size & 1));

            if (id == (int) juce::ByteOrder::littleEndianInt ("fmt "))
            {
                if (size < 40 || static_cast<juce::uint16> (in.readShort()) != 0xfffe)
                    return false;

                in.skipNextBytes (22);
                const auto data1 = static_cast<juce::uint32> (in.readInt());
                const auto data2 = static_cast<juce::uint16> (in.readShort());
                const auto data3 = static_cast<juce::uint16> (in.readShort());
                return data1 == 0x00000001 && data2 == 0x0721 && data3 == 0x11d3;
            }

            if (! in.setPosition (next))
                return false;
        }

        return false;
    }

    /** Which B-format convention a file's name says it is in, if any (see bFormatOf()). */
    inline std::optional<AmbisonicFormat> bFormatNamed (const juce::String& fileName)
    {
        if (fileName.endsWithIgnoreCase (".amb"))
            return AmbisonicFormat::fuMa;

        const auto name = fileName.upToLastOccurrenceOf (".", false, false).toLowerCase();

        if (name.contains ("ambix"))
            return AmbisonicFormat::ambiX;

        for (const auto* hint : { "fuma", "b-format", "bformat", "b_format", "b format" })
            if (name.contains (hint))
                return AmbisonicFormat::fuMa;

        return {};
    }

    /** Whether a file is a B-format (ambisonic) recording, and in which
        convention: from its ASWG ambisonic metadata, then the B-format type of
        an extensible WAV or an .amb extension (both FuMa), then its name
        ("AmbiX", or "B-format" and "FuMa" for FuMa, the order most libraries
        publish). Only files with a whole ambisonic order of channels (4, 9 or
        16) can be; a four-channel file is otherwise true stereo. */
    inline std::optional<AmbisonicFormat> bFormatOf (const juce::File& file, const juce::StringPairArray& metadata, int numChannels)
    {
        if (numChannels != 4 && numChannels != 9 && numChannels != 16)
            return {};

        const auto format = metadata.getValue ("ambisonicFormat", {}) + " " + metadata.getValue ("ambisonicChnOrder", {});
        const auto norm = metadata.getValue ("ambisonicNorm", {});

        if (format.trim().isNotEmpty() || norm.isNotEmpty())
        {
            if (format.containsIgnoreCase ("fuma") || norm.containsIgnoreCase ("fuma"))
                return AmbisonicFormat::fuMa;

            return norm.containsIgnoreCase ("n3d") && ! norm.containsIgnoreCase ("sn3d") ? AmbisonicFormat::ambiXN3D : AmbisonicFormat::ambiX;
        }

        return hasBFormatType (file) ? AmbisonicFormat::fuMa : bFormatNamed (file.getFileName());
    }
}

} // namespace drenched
