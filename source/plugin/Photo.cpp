#include "Photo.h"

#include <drenched/SceneNet.h>

#include <juce_graphics/juce_graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <new>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace drenched
{

namespace
{
    constexpr auto cantRead = "Drenched reads JPEG, PNG and GIF pictures, and this isn't one it can read";

    /** A small map over a picture, one value for each part of it. */
    struct Map
    {
        int width, height;
        std::vector<float> values;

        float& at (int x, int y) { return values[static_cast<std::size_t> (y * width + x)]; }
        float at (int x, int y) const { return values[static_cast<std::size_t> (y * width + x)]; }

        float mean() const { return std::accumulate (values.begin(), values.end(), 0.0f) / static_cast<float> (values.size()); }

        /** Each value the mean of those up to radius away along both sides, three times over,
            which is close to a bell curve. */
        void blur (int radius)
        {
            const auto pass = [this, radius] (int count, int length, int step, int next)
            {
                std::vector<float> line (static_cast<std::size_t> (length));

                for (int i = 0; i < count; ++i)
                {
                    auto* first = values.data() + i * next;

                    for (int j = 0; j < length; ++j)
                    {
                        auto sum = 0.0f;

                        for (int k = -radius; k <= radius; ++k)
                            sum += first[std::clamp (j + k, 0, length - 1) * step];

                        line[static_cast<std::size_t> (j)] = sum / static_cast<float> (2 * radius + 1);
                    }

                    for (int j = 0; j < length; ++j)
                        first[j * step] = line[static_cast<std::size_t> (j)];
                }
            };

            for (int i = 0; i < 3; ++i)
            {
                pass (height, width, 1, width);
                pass (width, height, width, 1);
            }
        }
    };

    /** The brightness of a pixel, in steps of a quarter from 0 to 1020. */
    int brightness (const std::uint8_t* p) noexcept
    {
        return (299 * p[0] + 587 * p[1] + 114 * p[2]) / 250;
    }

    constexpr int brightest = 1020;
}

Photo Photo::read (const juce::MemoryBlock& file, int longest, int shorter)
{
    // The header first: a decoder holds every pixel at once and may not say when it can't get
    // the memory (JUCE's PNG reader then writes through a null pointer), so a picture that says
    // it is enormous, even in a file of a few bytes, is not decoded.
    const auto header = readPictureHeader (static_cast<const std::uint8_t*> (file.getData()), file.getSize());

    if (! pictureCanBeRead (header))
        throw std::runtime_error (cantRead);

    // Nor is one there isn't the memory for, which a 32-bit host may not have: the pixels
    // twice, four bytes each, is the most a decoder holds.
    if (std::unique_ptr<std::uint8_t[]> (new (std::nothrow) std::uint8_t[static_cast<std::size_t> (header.width) * header.height * 8]) == nullptr)
        throw std::runtime_error ("there isn't enough memory to read it");

    auto image = juce::ImageFileFormat::loadFrom (file.getData(), file.getSize());

    if (! image.isValid())
        throw std::runtime_error (cantRead);

    const auto shortSide = [&image] { return std::min (image.getWidth(), image.getHeight()); };

    // Halved, each new pixel the mean of four, until it is a sensible size.
    while (image.getWidth() > longest || image.getHeight() > longest || (shorter > 0 && shortSide() >= 2 * shorter))
        image = image.rescaled (std::max (1, image.getWidth() / 2), std::max (1, image.getHeight() / 2), juce::Graphics::highResamplingQuality);

    if (shorter > 0 && shortSide() > shorter)
    {
        const auto scale = static_cast<double> (shorter) / shortSide();
        image = image.rescaled (std::max (1, juce::roundToInt (image.getWidth() * scale)),
                                std::max (1, juce::roundToInt (image.getHeight() * scale)), juce::Graphics::highResamplingQuality);
    }

    const juce::Image::BitmapData bitmap (image, juce::Image::BitmapData::readOnly);
    Photo photo;
    photo.width = bitmap.width;
    photo.height = bitmap.height;
    photo.rgb.resize (static_cast<std::size_t> (bitmap.width) * static_cast<std::size_t> (bitmap.height) * 3);

    for (int y = 0; y < bitmap.height; ++y)
    {
        auto* out = photo.rgb.data() + static_cast<std::size_t> (y) * static_cast<std::size_t> (bitmap.width) * 3;

        for (int x = 0; x < bitmap.width; ++x)
        {
            const auto colour = bitmap.getPixelColour (x, y);
            out[3 * x] = colour.getRed();
            out[3 * x + 1] = colour.getGreen();
            out[3 * x + 2] = colour.getBlue();
        }
    }

    // Decoders give the rows as stored, and a phone stores a portrait photograph on its side
    // with an EXIF orientation saying so.
    if (header.orientation != 1)
        photo.rgb = orientPicture (photo.rgb.data(), photo.width, photo.height, header.orientation);

    return photo;
}

Photo Photo::read (const juce::File& file, int longest, int shorter, juce::int64 largestFile)
{
    if (! file.existsAsFile())
        throw std::runtime_error ("the file isn't there");

    juce::MemoryBlock bytes;

    if (file.getSize() > largestFile || ! file.loadFileAsData (bytes))
        throw std::runtime_error (cantRead);

    return read (bytes, longest, shorter);
}

Photo Photo::dimmed() const
{
    // Of 0 to 1, as every brightness below. Measured over every look: lighter than this, and
    // the smallest texts the page writes on a picture no longer read.
    constexpr auto mean = 0.2f, lightest = 0.65f, lightestPlace = 0.34f, cornerFall = 0.22f, colour = 0.9f;

    if (width <= 0 || height <= 0)
        return *this;

    // How bright each part of it is.
    const auto across = std::min (width, width >= height ? 96 : std::max (8, juce::roundToInt (96.0 * width / height)));
    const auto down = std::min (height, std::max (8, juce::roundToInt (static_cast<double> (across) * height / width)));
    const auto cells = static_cast<std::size_t> (across) * static_cast<std::size_t> (down);
    Map parts { across, down, std::vector<float> (cells, 0.0f) };
    std::vector<int> counts (cells, 0);

    for (int y = 0; y < height; ++y)
    {
        const auto* p = rgb.data() + static_cast<std::size_t> (y) * static_cast<std::size_t> (width) * 3;
        const auto row = static_cast<std::size_t> (static_cast<juce::int64> (y) * down / height) * static_cast<std::size_t> (across);

        for (int x = 0; x < width; ++x, p += 3)
        {
            const auto cell = row + static_cast<std::size_t> (static_cast<juce::int64> (x) * across / width);
            parts.values[cell] += static_cast<float> (brightness (p)) / static_cast<float> (brightest);
            ++counts[cell];
        }
    }

    for (std::size_t i = 0; i < cells; ++i)
        parts.values[i] = std::max (parts.values[i] / static_cast<float> (std::max (1, counts[i])), 1.0e-4f);

    // Darker towards the corners.
    Map gains { across, down, std::vector<float> (cells) };

    for (int y = 0; y < down; ++y)
        for (int x = 0; x < across; ++x)
        {
            const auto dx = ((static_cast<float> (x) + 0.5f) / static_cast<float> (across) - 0.5f) / 0.75f;
            const auto dy = ((static_cast<float> (y) + 0.5f) / static_cast<float> (down) - 0.5f) / 0.75f;
            gains.at (x, y) = 1.0f - cornerFall * std::pow (std::min (std::hypot (dx, dy), 1.0f), 2.2f);
        }

    // The curve that gives the mean. No steeper than this, or everything in the shadow of a
    // bright sky is black; what is still too light after it is scaled.
    const auto toned = [&parts, &gains] (float power)
    {
        auto map = parts;

        for (std::size_t i = 0; i < map.values.size(); ++i)
            map.values[i] = lightest * std::pow (parts.values[i], power) * gains.values[i];

        return map;
    };

    auto gentle = 0.7f, steep = 2.4f;

    for (int i = 0; i < 20; ++i)
    {
        const auto power = 0.5f * (gentle + steep);
        (toned (power).mean() < mean ? steep : gentle) = power;
    }

    const auto power = 0.5f * (gentle + steep);

    // Bright places held down, with soft edges.
    const auto light = toned (power);
    auto around = light;
    around.blur (std::max (1, juce::roundToInt (across * 0.05)));
    Map held { across, down, std::vector<float> (cells) };

    for (std::size_t i = 0; i < cells; ++i)
        held.values[i] = std::min (1.0f, lightestPlace / std::max (around.values[i], 1.0e-4f));

    held.blur (std::max (1, juce::roundToInt (across * 0.03)));
    auto sum = 0.0f;

    for (std::size_t i = 0; i < cells; ++i)
        sum += light.values[i] * held.values[i];

    const auto scale = std::min (1.0f, mean * 1.15f * static_cast<float> (cells) / std::max (sum, 1.0e-4f));

    for (std::size_t i = 0; i < cells; ++i)
        gains.values[i] *= held.values[i] * scale;

    // The curve and the map, which has no edges to show, over every pixel.
    std::array<float, brightest + 1> curve;

    for (int i = 0; i <= brightest; ++i)
        curve[static_cast<std::size_t> (i)] = 255.0f * lightest * std::pow (std::max (static_cast<float> (i) / brightest, 1.0e-4f), power);

    Photo out { std::vector<std::uint8_t> (rgb.size()), width, height };
    std::vector<float> gain (static_cast<std::size_t> (width));

    for (int y = 0; y < height; ++y)
    {
        // Between the middles of the map's parts.
        const auto place = [] (int i, int size, int count)
        {
            const auto at = std::clamp ((static_cast<float> (i) + 0.5f) * static_cast<float> (count) / static_cast<float> (size) - 0.5f, 0.0f, static_cast<float> (count - 1));
            const auto first = std::min (static_cast<int> (at), std::max (0, count - 2));
            return std::pair (first, at - static_cast<float> (first));
        };

        const auto [top, below] = place (y, height, down);
        const auto bottom = std::min (top + 1, down - 1);

        for (int x = 0; x < width; ++x)
        {
            const auto [left, beyond] = place (x, width, across);
            const auto right = std::min (left + 1, across - 1);
            const auto upper = gains.at (left, top) + beyond * (gains.at (right, top) - gains.at (left, top));
            const auto lower = gains.at (left, bottom) + beyond * (gains.at (right, bottom) - gains.at (left, bottom));
            gain[static_cast<std::size_t> (x)] = upper + below * (lower - upper);
        }

        const auto start = static_cast<std::size_t> (y) * static_cast<std::size_t> (width) * 3;
        const auto* p = rgb.data() + start;
        auto* o = out.rgb.data() + start;

        for (int x = 0; x < width; ++x, p += 3, o += 3)
        {
            const auto bright = brightness (p);
            const auto now = curve[static_cast<std::size_t> (bright)] * gain[static_cast<std::size_t> (x)];
            const auto ratio = now * 4.0f / static_cast<float> (std::max (bright, 1));

            for (int c = 0; c < 3; ++c)
                o[c] = static_cast<std::uint8_t> (std::clamp (now + (static_cast<float> (p[c]) * ratio - now) * colour + 0.5f, 0.0f, 255.0f));
        }
    }

    return out;
}

juce::MemoryBlock Photo::toJpeg (float quality) const
{
    juce::Image image (juce::Image::RGB, std::max (1, width), std::max (1, height), true, juce::SoftwareImageType());

    {
        const juce::Image::BitmapData bitmap (image, juce::Image::BitmapData::writeOnly);
        const auto* p = rgb.data();

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x, p += 3)
                bitmap.setPixelColour (x, y, juce::Colour (p[0], p[1], p[2]));
    }

    juce::MemoryOutputStream out;
    juce::JPEGImageFormat format;
    format.setQuality (quality);

    if (! format.writeImageToStream (image, out))
        return {};

    return out.getMemoryBlock();
}

} // namespace drenched
