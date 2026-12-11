#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

namespace drenched
{

/** One loudspeaker of a channel layout, by direction from the listener:
    azimuth in degrees (negative to the left, 0 straight ahead, 180 behind)
    and elevation in degrees (0 at ear height, 90 overhead). The low-frequency
    effects channel has no direction.

    A channel of an Ambisonic (B-format) bus is no speaker: it carries one
    spherical harmonic of the whole sound field, `ambisonic` giving which (its
    ACN number: 0 W, 1 Y, 2 Z, 3 X, SN3D scaled as AmbiX has them). Such a
    channel is neither left, right, centred nor front, and has no direction. */
struct Speaker
{
    float azimuth = 0.0f;
    float elevation = 0.0f;
    bool lfe = false;
    int ambisonic = -1; // ACN component, or -1 for a loudspeaker

    bool operator== (const Speaker&) const = default;

    bool isAmbisonic() const noexcept { return ambisonic >= 0; }
    bool isLeft() const noexcept { return ! lfe && ! isAmbisonic() && azimuth < -0.5f && azimuth > -179.5f; }
    bool isRight() const noexcept { return ! lfe && ! isAmbisonic() && azimuth > 0.5f && azimuth < 179.5f; }
    bool isCentred() const noexcept { return ! lfe && ! isAmbisonic() && ! isLeft() && ! isRight(); }

    /** Within the front stage at ear height, where the stereo image lives. */
    bool isFront() const noexcept { return ! lfe && ! isAmbisonic() && std::abs (azimuth) <= 45.0f && std::abs (elevation) < 10.0f; }
};

/** The speakers of a channel layout, in channel order. */
using SpeakerLayout = std::vector<Speaker>;

/** Up to 9.1.6. */
inline constexpr std::size_t maxChannels = 16;

namespace layouts
{
    inline SpeakerLayout mono() { return { Speaker { 0.0f, 0.0f } }; }
    inline SpeakerLayout stereo() { return { Speaker { -30.0f, 0.0f }, Speaker { 30.0f, 0.0f } }; }

    /** 5.1 in the usual film order: L R C LFE Ls Rs. */
    inline SpeakerLayout fivePointOne()
    {
        return { { -30.0f, 0.0f }, { 30.0f, 0.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f, true }, { -110.0f, 0.0f }, { 110.0f, 0.0f } };
    }

    /** 7.1.4: L R C LFE Lss Rss Lsr Rsr Ltf Rtf Ltr Rtr. */
    inline SpeakerLayout sevenPointOnePointFour()
    {
        return { { -30.0f, 0.0f }, { 30.0f, 0.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f, true },
                 { -90.0f, 0.0f }, { 90.0f, 0.0f }, { -150.0f, 0.0f }, { 150.0f, 0.0f },
                 { -45.0f, 45.0f }, { 45.0f, 45.0f }, { -135.0f, 45.0f }, { 135.0f, 45.0f } };
    }

    /** The highest Ambisonic order the engine plays: third, sixteen channels. */
    inline constexpr int maxAmbisonicOrder = 3;

    /** Ambisonics of `order` (1 to 3) as AmbiX carries it: (order + 1) squared
        channels in ACN order, SN3D. */
    inline SpeakerLayout ambisonic (int order)
    {
        const auto n = order < 1 ? 1 : order > maxAmbisonicOrder ? maxAmbisonicOrder : order;
        SpeakerLayout layout (static_cast<std::size_t> ((n + 1) * (n + 1)));

        for (std::size_t c = 0; c < layout.size(); ++c)
            layout[c].ambisonic = static_cast<int> (c);

        return layout;
    }

    /** First-order Ambisonics as AmbiX carries it: W Y Z X (ACN order), SN3D. */
    inline SpeakerLayout firstOrderAmbisonic() { return ambisonic (1); }

    /** Whether a layout is an Ambisonic bus rather than speakers. */
    inline bool isAmbisonic (const SpeakerLayout& layout) noexcept
    {
        return ! layout.empty() && layout.front().isAmbisonic();
    }

    /** The order of the Ambisonic component in ACN channel `acn`: 0 for W, 1 for
        Y Z X, 2 for the next five and 3 for the seven after. */
    inline int ambisonicOrderOf (int acn) noexcept
    {
        int n = 0;

        while ((n + 1) * (n + 1) <= acn)
            ++n;

        return n;
    }

    /** The order an Ambisonic layout carries (its highest component's), or 0 for
        speakers. */
    inline int ambisonicOrder (const SpeakerLayout& layout) noexcept
    {
        int order = 0;

        for (const auto& s : layout)
            if (s.isAmbisonic())
                order = order > ambisonicOrderOf (s.ambisonic) ? order : ambisonicOrderOf (s.ambisonic);

        return order;
    }

    inline std::size_t countDirectional (const SpeakerLayout& layout) noexcept
    {
        std::size_t n = 0;

        for (const auto& s : layout)
            n += s.lfe ? 0 : 1;

        return n;
    }
}

} // namespace drenched
