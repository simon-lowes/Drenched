#include "PluginTestHelpers.h"

#include <OwnPicture.h>
#include <Photo.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <vector>

using namespace drenched;
using Catch::Matchers::ContainsSubstring;

namespace
{
    /** A photograph of any colours: colour (x, y) gives each of its pixels, from 0 to 1 across
        and down. */
    Photo photoOf (int width, int height, const std::function<juce::Colour (float, float)>& colour)
    {
        Photo photo { std::vector<std::uint8_t> (static_cast<size_t> (width * height * 3)), width, height };

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const auto c = colour ((static_cast<float> (x) + 0.5f) / static_cast<float> (width), (static_cast<float> (y) + 0.5f) / static_cast<float> (height));
                auto* p = photo.rgb.data() + static_cast<size_t> ((y * width + x) * 3);
                p[0] = c.getRed();
                p[1] = c.getGreen();
                p[2] = c.getBlue();
            }

        return photo;
    }

    double brightnessAt (const Photo& photo, int x, int y)
    {
        const auto* p = photo.rgb.data() + static_cast<size_t> ((y * photo.width + x) * 3);
        return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2];
    }

    /** The mean over a part of it, given from 0 to 1 across and down. */
    double meanOf (const Photo& photo, float left = 0.0f, float top = 0.0f, float right = 1.0f, float bottom = 1.0f)
    {
        auto sum = 0.0;
        auto count = 0;

        for (int y = static_cast<int> (top * photo.height); y < static_cast<int> (bottom * photo.height); ++y)
            for (int x = static_cast<int> (left * photo.width); x < static_cast<int> (right * photo.width); ++x, ++count)
                sum += brightnessAt (photo, x, y);

        return sum / count;
    }

    /** A picture file of one colour. */
    juce::MemoryBlock pngOf (int width, int height, juce::Colour colour)
    {
        juce::Image image (juce::Image::RGB, width, height, false, juce::SoftwareImageType());
        image.clear (image.getBounds(), colour);
        juce::MemoryOutputStream out;
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, out));
        return out.getMemoryBlock();
    }

    juce::MemoryBlock bytesOf (const juce::File& file)
    {
        juce::MemoryBlock bytes;
        file.loadFileAsData (bytes);
        return bytes;
    }

    struct Folder
    {
        Folder() { REQUIRE (root.createDirectory().wasOk()); }
        ~Folder() { root.deleteRecursively(); }

        juce::File add (const juce::String& name) const
        {
            const auto file = root.getChildFile (name);
            REQUIRE (file.getParentDirectory().createDirectory().wasOk());
            REQUIRE (file.replaceWithText (name));
            return file;
        }

        /** The name of what is found for an impulse response, with "own" when it is its own. */
        juce::String foundFor (const juce::String& name, const juce::Array<juce::File>& ofAllSorts = {}) const
        {
            const auto found = ownPicture::find (juce::File (juce::File::addTrailingSeparator (root.getFullPathName()) + name), ofAllSorts);
            return found.file == juce::File() ? juce::String ("none") : found.file.getFileName() + (found.own ? ", own" : "");
        }

        juce::File root = testing::ownTempFile ("drenched-own-picture");
    };
}

TEST_CASE ("A photograph is read upright and at a sensible size, or it is said why not", "[picture]")
{
    SECTION ("halved until it fits, and no further")
    {
        const auto photo = Photo::read (pngOf (700, 300, juce::Colours::orange), 200);
        CHECK (photo.width == 175);
        CHECK (photo.height == 75);
        REQUIRE (photo.rgb.size() == 175u * 75u * 3u);
        CHECK (photo.rgb[0] == juce::Colours::orange.getRed());
        CHECK (photo.rgb[1] == juce::Colours::orange.getGreen());
        CHECK (photo.rgb[2] == juce::Colours::orange.getBlue());
    }

    SECTION ("with a length for the shorter side, and a small one left as it is")
    {
        const auto wide = Photo::read (pngOf (900, 300, juce::Colours::teal), 4000, 100);
        CHECK (wide.width == 300);
        CHECK (wide.height == 100);
        const auto tall = Photo::read (pngOf (250, 500, juce::Colours::teal), 4000, 100);
        CHECK (tall.width == 100);
        CHECK (tall.height == 200);
        const auto small = Photo::read (pngOf (40, 30, juce::Colours::teal), 4000, 100);
        CHECK (small.width == 40);
        CHECK (small.height == 30);
        const auto line = Photo::read (pngOf (3000, 2, juce::Colours::teal), 1000, 100);
        CHECK (line.width == 750);
        CHECK (line.height == 1);
    }

    SECTION ("one a phone stored on its side, from the file as it is")
    {
        const auto scene = juce::File (DRENCHED_TEST_DATA_DIR).getChildFile ("scene");
        const auto photo = Photo::read (scene.getChildFile ("chapel-sideways.jpg"), 2048);
        const auto upright = bytesOf (scene.getChildFile ("chapel.rgb"));
        REQUIRE (photo.rgb.size() == upright.getSize());
        auto apart = 0.0;

        for (size_t i = 0; i < photo.rgb.size(); ++i)
            apart += std::abs (photo.rgb[i] - static_cast<int> (static_cast<std::uint8_t> (upright[i])));

        CHECK (apart / static_cast<double> (photo.rgb.size()) < 8.0);
    }

    SECTION ("what isn't a picture, or isn't there")
    {
        CHECK_THROWS_WITH (Photo::read (juce::MemoryBlock ("not a picture", 13), 2048), ContainsSubstring ("isn't one it can read"));
        CHECK_THROWS_WITH (Photo::read (juce::MemoryBlock(), 2048), ContainsSubstring ("isn't one it can read"));
        CHECK_THROWS_WITH (Photo::read (testing::ownTempFile ("drenched-no-picture", ".jpg"), 2048), ContainsSubstring ("isn't there"));

        // Cut short, the way a broken download is.
        auto png = pngOf (64, 64, juce::Colours::red);
        png.setSize (40);
        CHECK_THROWS (Photo::read (png, 2048));
    }

    SECTION ("a file larger than it may be")
    {
        const juce::TemporaryFile temp (".png");
        const auto png = pngOf (64, 64, juce::Colours::red);
        REQUIRE (temp.getFile().replaceWithData (png.getData(), png.getSize()));
        CHECK (Photo::read (temp.getFile(), 2048, 0, static_cast<juce::int64> (png.getSize())).width == 64);
        CHECK_THROWS (Photo::read (temp.getFile(), 2048, 0, static_cast<juce::int64> (png.getSize()) - 1));
    }
}

TEST_CASE ("A picture is made dark enough to write on, whatever it is of", "[picture]")
{
    using juce::Colour;
    const auto grey = [] (float level) { return Colour::greyLevel (std::clamp (level, 0.0f, 1.0f)); };

    SECTION ("a bright one, evenly")
    {
        const auto photo = photoOf (400, 300, [&] (float x, float y) { return grey (0.7f + 0.25f * std::sin (9.0f * x) * std::cos (7.0f * y)); }).dimmed();
        CHECK (photo.width == 400);
        CHECK (photo.height == 300);
        CHECK (meanOf (photo) > 35.0);
        CHECK (meanOf (photo) < 62.0);
        // What was lighter still is.
        CHECK (meanOf (photo, 0.12f, 0.0f, 0.22f, 0.1f) > meanOf (photo, 0.47f, 0.0f, 0.57f, 0.1f) + 5.0);
    }

    SECTION ("a dark one, hardly")
    {
        const auto dark = photoOf (320, 200, [&] (float x, float) { return grey (0.05f + 0.1f * x); });
        const auto photo = dark.dimmed();
        CHECK (meanOf (photo) > 0.5 * meanOf (dark));
        CHECK (meanOf (photo) < 2.0 * meanOf (dark));
    }

    SECTION ("a white window in a dark room is held down, and the room is still seen")
    {
        const auto room = photoOf (480, 320, [&] (float x, float y) { return grey (x > 0.55f && x < 0.85f && y > 0.2f && y < 0.7f ? 1.0f : 0.12f + 0.1f * y); });
        const auto photo = room.dimmed();
        CHECK (meanOf (photo, 0.6f, 0.3f, 0.8f, 0.6f) < 105.0);
        CHECK (meanOf (photo, 0.05f, 0.3f, 0.4f, 0.9f) > 8.0);
        CHECK (meanOf (photo, 0.6f, 0.3f, 0.8f, 0.6f) > 2.0 * meanOf (photo, 0.05f, 0.3f, 0.4f, 0.9f));
    }

    SECTION ("a bright sky over a dark front doesn't turn that black")
    {
        const auto photo = photoOf (480, 320, [&] (float, float y) { return grey (y < 0.6f ? 0.95f : 0.25f); }).dimmed();
        CHECK (meanOf (photo, 0.2f, 0.0f, 0.8f, 0.5f) < 105.0);
        CHECK (meanOf (photo, 0.2f, 0.7f, 0.8f, 0.95f) > 3.0);
    }

    SECTION ("colours stay what they are")
    {
        const auto photo = photoOf (200, 200, [] (float x, float) { return x < 0.5f ? Colour (200, 120, 60) : Colour (60, 120, 200); }).dimmed();
        const auto* warm = photo.rgb.data() + (100 * 200 + 50) * 3;
        const auto* cold = photo.rgb.data() + (100 * 200 + 150) * 3;
        CHECK (warm[0] > warm[1]);
        CHECK (warm[1] > warm[2]);
        CHECK (cold[2] > cold[1]);
        CHECK (cold[1] > cold[0]);
    }

    SECTION ("white, black, and next to nothing")
    {
        CHECK (meanOf (photoOf (300, 200, [&] (float, float) { return grey (1.0f); }).dimmed()) < 62.0);
        CHECK (meanOf (photoOf (300, 200, [&] (float, float) { return grey (0.0f); }).dimmed()) < 1.0);

        for (const auto [width, height] : { std::pair (1, 1), std::pair (1, 700), std::pair (900, 1), std::pair (3, 2), std::pair (97, 5) })
        {
            CAPTURE (width, height);
            const auto photo = photoOf (width, height, [&] (float x, float) { return grey (x); }).dimmed();
            CHECK (photo.width == width);
            CHECK (photo.height == height);
            CHECK (photo.rgb.size() == static_cast<size_t> (width * height * 3));
            CHECK (*std::max_element (photo.rgb.begin(), photo.rgb.end()) < 170);
        }

        CHECK (Photo().dimmed().rgb.empty());
    }
}

TEST_CASE ("A picture made a JPEG file is the same picture", "[picture]")
{
    const auto photo = photoOf (160, 90, [] (float x, float y) { return juce::Colour::fromFloatRGBA (x, y, 0.5f, 1.0f); });
    const auto jpeg = photo.toJpeg (0.9f);
    const auto back = Photo::read (jpeg, 4096);
    REQUIRE (back.width == photo.width);
    REQUIRE (back.height == photo.height);
    auto furthest = 0;

    for (size_t i = 0; i < photo.rgb.size(); ++i)
        furthest = std::max (furthest, std::abs (static_cast<int> (photo.rgb[i]) - static_cast<int> (back.rgb[i])));

    CHECK (furthest < 24);
}

TEST_CASE ("The picture beside an impulse response is found by its name, then by its folder", "[picture][ownfiles]")
{
    Folder f;

    SECTION ("its own name comes first, whatever its case and kind")
    {
        for (const auto* name : { "Hall far.wav", "Hall far.JPG", "Hall.jpg", "Hall far 2.jpg", "Room.jpg" })
            f.add (name);

        CHECK (f.foundFor ("Hall far.wav") == "Hall far.JPG, own");
        f.add ("Plate.wav");
        f.add ("plate.png");
        CHECK (f.foundFor ("Plate.wav") == "plate.png, own");
        f.add ("Plate.jpeg");
        CHECK (f.foundFor ("Plate.wav") == "Plate.jpeg, own");
    }

    SECTION ("then the longest name that its own begins with, as whole words")
    {
        for (const auto* name : { "Hall.jpg", "Hall far.jpg", "Hallway.jpg", "Hall 2.jpg", "far.jpg" })
            f.add (name);

        CHECK (f.foundFor ("Hall far left.wav") == "Hall far.jpg");
        CHECK (f.foundFor ("Hall_near.wav") == "Hall.jpg");
        CHECK (f.foundFor ("Hall2.wav") == "Hall.jpg");
        CHECK (f.foundFor ("Hall 2 far.wav") == "Hall 2.jpg");
        CHECK (f.foundFor ("Hall 21.wav") == "Hall.jpg");
        CHECK (f.foundFor ("Hallway far.wav") == "Hallway.jpg");
        CHECK (f.foundFor ("Halls.wav") == "none");
        CHECK (f.foundFor ("Church.wav") == "none");
    }

    SECTION ("then the only one in its folder, unless it is another's")
    {
        f.add ("sweep 1.wav");
        f.add ("sweep 2.wav");
        f.add ("the nave.jpg");
        f.add ("notes.txt");
        CHECK (f.foundFor ("sweep 1.wav") == "the nave.jpg");
        CHECK (f.foundFor ("sweep 1.wav", { f.root }) == "none"); // a folder of all sorts

        f.add ("The Nave far.flac");
        CHECK (f.foundFor ("sweep 1.wav") == "none");
        CHECK (f.foundFor ("The Nave far.flac") == "the nave.jpg");

        f.add ("another.jpg");
        CHECK (f.foundFor ("sweep 1.wav") == "none");
    }

    SECTION ("a set of files has one picture, by the name they share")
    {
        f.add ("Hall L.wav");
        f.add ("Hall R.wav");
        f.add ("Hall L.jpg");
        CHECK (f.foundFor ("Hall {L,R}.wav") == "Hall L.jpg"); // the only one there
        f.add ("Hall.png");
        CHECK (f.foundFor ("Hall {L,R}.wav") == "Hall.png, own");
    }

    SECTION ("nothing that isn't an ordinary picture file, nor one from anywhere else")
    {
        f.add ("Hall.wav");
        f.add ("._Hall.jpg");
        f.add (".Hall.jpg");
        f.add ("Hall.txt");
        f.add ("Inside/Hall.jpg");
        REQUIRE (f.root.getChildFile ("Hall.jpg").createDirectory().wasOk());
        CHECK (f.foundFor ("Hall.wav") == "none");
        CHECK (f.foundFor ("Nowhere/Hall.wav") == "none");
        CHECK (ownPicture::find ({}, {}).file == juce::File());
    }
}

TEST_CASE ("A picture given to an impulse response is kept beside it under its name", "[picture][ownfiles]")
{
    Folder f;
    const auto hall = f.add ("Hall far.wav");
    const auto jpeg = photoOf (32, 24, [] (float x, float) { return juce::Colour::greyLevel (x); }).toJpeg (0.9f);
    juce::String why;

    REQUIRE (ownPicture::keep (hall, jpeg, why));
    CHECK (why.isEmpty());
    CHECK (f.foundFor ("Hall far.wav") == "Hall far.jpg, own");
    CHECK ((bytesOf (f.root.getChildFile ("Hall far.jpg")) == jpeg));
    CHECK (f.root.getNumberOfChildFiles (juce::File::findFiles) == 2); // and nothing half written

    SECTION ("another takes its place, and that one is in the bin, or stays where there is no bin")
    {
        f.root.getChildFile ("Hall far.jpg").moveFileTo (f.root.getChildFile ("Hall far.png"));
        const auto other = photoOf (24, 32, [] (float, float y) { return juce::Colour::greyLevel (y); }).toJpeg (0.9f);

        if (ownPicture::keep (hall, other, why))
        {
            CHECK_FALSE (f.root.getChildFile ("Hall far.png").exists());
            CHECK ((bytesOf (f.root.getChildFile ("Hall far.jpg")) == other));
        }
        else
        {
            CHECK (why.contains ("Hall far.png couldn't be put in the bin"));
            CHECK (f.root.getChildFile ("Hall far.png").existsAsFile());
            CHECK_FALSE (f.root.getChildFile ("Hall far.jpg").exists());
        }

        CHECK (f.root.getNumberOfChildFiles (juce::File::findFiles) == 2);
    }

    SECTION ("taken away again, the one its folder gives it is back")
    {
        f.add ("Hall.jpg");

        if (ownPicture::remove (hall, why))
        {
            CHECK (f.foundFor ("Hall far.wav") == "Hall.jpg");
            CHECK (ownPicture::remove (hall, why)); // it has none of its own now, and Hall.jpg isn't touched
            CHECK (f.root.getChildFile ("Hall.jpg").existsAsFile());
        }
        else
        {
            CHECK (why.contains ("Hall far.jpg couldn't be put in the bin"));
            CHECK (f.foundFor ("Hall far.wav") == "Hall far.jpg, own");
        }
    }

    SECTION ("where nothing can be saved, that is said")
    {
        CHECK_FALSE (ownPicture::keep (f.root.getChildFile ("Gone").getChildFile ("Hall.wav"), jpeg, why));
        CHECK (why.contains ("couldn't be saved"));
        why = {};
        REQUIRE (f.root.getChildFile ("Room.jpg").createDirectory().wasOk()); // a folder has its name
        CHECK_FALSE (ownPicture::keep (f.add ("Room.wav"), jpeg, why));
        CHECK (why.contains ("couldn't be saved"));
        CHECK (f.root.getChildFile ("Room.jpg").isDirectory());
    }

   #if JUCE_LINUX
    SECTION ("on a full disk it keeps the picture it had")
    {
        const auto other = photoOf (24, 32, [] (float, float y) { return juce::Colour::greyLevel (y); }).toJpeg (0.9f);

        {
            const testing::FullDisk full (100);
            CHECK_FALSE (ownPicture::keep (hall, other, why));
        }

        CHECK (why.contains ("couldn't be saved"));
        CHECK ((bytesOf (f.root.getChildFile ("Hall far.jpg")) == jpeg));
        CHECK (f.root.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 2);
    }
   #endif

    SECTION ("a set, and a name that begins like a home folder")
    {
        f.add ("Church L.wav");
        f.add ("Church R.wav");
        REQUIRE (ownPicture::keep (f.root.getChildFile ("Church {L,R}.wav"), jpeg, why));
        CHECK (f.foundFor ("Church {L,R}.wav") == "Church.jpg, own");

        const juce::File odd (juce::File::addTrailingSeparator (f.root.getFullPathName()) + "~old.wav");
        REQUIRE (odd.replaceWithText ("x"));
        REQUIRE (ownPicture::keep (odd, jpeg, why));
        CHECK (f.foundFor ("~old.wav") == "~old.jpg, own");
    }
}
