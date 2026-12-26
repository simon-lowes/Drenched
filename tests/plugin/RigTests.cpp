#include "PluginTestHelpers.h"

#include <Library.h>
#include <RigState.h>
#include <Spots.h>
#include <WholeFile.h>

#include <juce_cryptography/juce_cryptography.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numeric>
#include <vector>

using namespace drenched;

namespace
{
    juce::var parse (const juce::String& json)
    {
        auto v = juce::JSON::parse (json);
        REQUIRE (! v.isVoid());
        return v;
    }

    juce::var message (int seq, const juce::String& opsJson)
    {
        return parse ("{\"seq\":" + juce::String (seq) + ",\"base\":0,\"ops\":" + opsJson + "}");
    }

    const juce::String roomGroup = R"({"op":"add","group":{"id":"room","name":"Room","role":"room","closeFar":"far"}})";
    const juce::String closeGroup = R"({"op":"add","group":{"id":"spots","name":"Spots","role":"close","closeFar":"close"}})";

    juce::String micOp (const juce::String& id, const juce::String& group, const juce::String& extra = {})
    {
        return R"({"op":"add","mic":{"id":")" + id + R"(","group":")" + group
               + R"(","anchor":{"free":{"x":4,"y":9,"z":3}},"aim":{"az":0,"el":0},"pattern":0)" + extra + "}}";
    }

    void set (DrenchedProcessor& p, const char* id, float value)
    {
        auto* parameter = p.getState().getParameter (id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    /** Plays an impulse and then silence through the plugin, in blocks of the given size;
        both outputs, end to end. */
    std::vector<float> playImpulse (DrenchedProcessor& p, int blockSize, int totalSamples)
    {
        std::vector<float> out;
        juce::AudioBuffer<float> buffer (2, blockSize);
        juce::MidiBuffer midi;

        for (int start = 0; start < totalSamples; start += blockSize)
        {
            buffer.clear();

            if (start == 0)
            {
                buffer.setSample (0, 0, 1.0f);
                buffer.setSample (1, 0, 1.0f);
            }

            p.processBlock (buffer, midi);

            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < blockSize; ++n)
                    out.push_back (buffer.getSample (c, n));
        }

        return out;
    }

    juce::String chosenSpotOf (DrenchedProcessor& p)
    {
        return DrenchedProcessor::chosenSpot (p.getUiState(), "york-dixon");
    }

    /** Energy of both outputs after the first 100 ms (the dry impulse long gone). */
    double tailEnergy (const std::vector<float>& interleavedBlocks, int blockSize)
    {
        double e = 0.0;
        const auto skip = static_cast<std::size_t> (4800);

        for (std::size_t i = 0; i < interleavedBlocks.size(); ++i)
        {
            const auto block = i / static_cast<std::size_t> (2 * blockSize);
            const auto n = block * static_cast<std::size_t> (blockSize) + i % static_cast<std::size_t> (blockSize);

            if (n >= skip)
                e += static_cast<double> (interleavedBlocks[i]) * interleavedBlocks[i];
        }

        return e;
    }
}

TEST_CASE ("A rig message adds groups and mics, and the session keeps them", "[rig]")
{
    juce::ValueTree ui ("ui");
    const auto ack = rig::apply (ui, message (7, "[" + roomGroup + "," + micOp ("room-l", "room", R"(,"pan":-1)") + "]"));

    REQUIRE (ack.ok);
    CHECK (ack.seq == 7);
    CHECK (ack.rev == 1);
    CHECK (ack.clamped.isEmpty());
    REQUIRE (rig::exists (ui));

    const auto snap = rig::snapshot (ui);
    CHECK (static_cast<int> (snap["version"]) == 1);
    CHECK (static_cast<int> (snap["rev"]) == 1);
    REQUIRE (snap["groups"].size() == 1);
    REQUIRE (snap["mics"].size() == 1);
    CHECK (snap["groups"][0]["slot"].isVoid());
    CHECK (snap["mics"][0]["anchor"]["free"]["y"] == juce::var (9.0));
    CHECK (static_cast<double> (snap["mics"][0]["pan"]) == -1.0);

    auto mics = rig::micsOf (ui);
    REQUIRE (mics.size() == 1);
    CHECK_FALSE (mics[0].onMain);
    CHECK (mics[0].position[1] == 9.0f);
    CHECK (mics[0].slot == -1);
    CHECK (mics[0].seed == micSeed ("room-l"));

    // Into a lane: its mics play there.
    REQUIRE (rig::apply (ui, message (8, R"([{"op":"assignGroup","group":"room","slot":2}])")).ok);
    CHECK (rig::micsOf (ui)[0].slot == 1);
    CHECK (static_cast<int> (rig::snapshot (ui)["groups"][0]["slot"]) == 2);
    CHECK (rig::lanesOf (ui)[1].used);
    CHECK (rig::lanesOf (ui)[1].side == 1);
    CHECK_FALSE (rig::lanesOf (ui)[0].used);
}

TEST_CASE ("A rig message is all or nothing, and says what failed", "[rig]")
{
    juce::ValueTree ui ("ui");
    REQUIRE (rig::apply (ui, message (1, "[" + roomGroup + "]")).ok);
    const auto before = ui.createCopy();

    const auto check = [&] (const juce::String& ops, const char* code, int at)
    {
        const auto ack = rig::apply (ui, message (2, ops));
        INFO (ops);
        CHECK_FALSE (ack.ok);
        CHECK (ack.code == code);
        CHECK (ack.at == at);
        CHECK (ack.rev == 1);
        CHECK (ui.isEquivalentTo (before));
        CHECK (ack.toVar()["problem"]["message"].toString().isNotEmpty());
    };

    check ("[" + micOp ("a", "room") + "," + micOp ("a", "room") + "]", "ID_TAKEN", 1);
    check ("[" + micOp ("a", "nowhere") + "]", "UNKNOWN_ID", 0);
    check (R"([{"op":"move","id":"ghost","aim":{"az":10}}])", "UNKNOWN_ID", 0);
    check ("[" + micOp ("Bad Id", "room") + "]", "BAD_PAYLOAD", 0);
    check ("[" + micOp ("a", "room", R"(,"pattern":"wide")") + "]", "BAD_PAYLOAD", 0);
    check (R"([{"op":"add","array":{"id":"ab","preset":"ab","members":[]}}])", "BAD_PAYLOAD", 0);
    check (R"([{"op":"teleport"}])", "BAD_PAYLOAD", 0);
    check (R"([{"op":"assignGroup","group":"room","slot":5}])", "BAD_PAYLOAD", 0);

    juce::StringArray many;

    for (int i = 0; i < rig::maxOps + 1; ++i)
        many.add (R"({"op":"dragEnd"})");

    check ("[" + many.joinIntoString (",") + "]", "TOO_LARGE", -1);

    CHECK (rig::apply (ui, parse ("[1,2]")).code == "BAD_PAYLOAD");
    CHECK (rig::apply (ui, parse (R"({"seq":3,"ops":[]})")).code == "BAD_PAYLOAD");
}

TEST_CASE ("A rig holds up to 256 mics and 16 groups", "[rig]")
{
    juce::ValueTree ui ("ui");
    REQUIRE (rig::apply (ui, message (1, "[" + roomGroup + "]")).ok);

    for (int batch = 0; batch < maxMics / 64; ++batch)
    {
        juce::StringArray ops;

        for (int i = 0; i < 64; ++i)
            ops.add (micOp ("m" + juce::String (batch * 64 + i), "room"));

        REQUIRE (rig::apply (ui, message (2 + batch, "[" + ops.joinIntoString (",") + "]")).ok);
    }

    CHECK (rig::micsOf (ui).size() == static_cast<size_t> (maxMics));
    CHECK (rig::apply (ui, message (99, "[" + micOp ("one-more", "room") + "]")).code == "LIMIT");

    juce::ValueTree groups ("ui");

    for (int g = 0; g < rig::maxGroups; ++g)
        REQUIRE (rig::apply (groups, message (g + 1, R"([{"op":"add","group":{"id":"g)" + juce::String (g) + R"("}}])")).ok);

    CHECK (rig::apply (groups, message (50, R"([{"op":"add","group":{"id":"extra"}}])")).code == "LIMIT");
}

TEST_CASE ("Values out of range are brought into it and named, never refused", "[rig]")
{
    juce::ValueTree ui ("ui");
    const auto ack = rig::apply (ui, message (1, "[" + roomGroup + R"(,{"op":"add","mic":{"id":"wild","group":"room",
        "anchor":{"free":{"x":-3,"y":9000,"z":2}},"aim":{"az":270,"el":120},"pattern":3,"pan":-9,"delayMs":400,
        "name":"Over\nthere, a very long name indeed that goes on and on"}}])"));

    REQUIRE (ack.ok);
    CHECK (ack.clamped == juce::StringArray { "wild" });

    const auto m = rig::snapshot (ui)["mics"][0];
    CHECK (static_cast<double> (m["anchor"]["free"]["x"]) == 0.0);
    CHECK (static_cast<double> (m["anchor"]["free"]["y"]) == 400.0);
    CHECK (static_cast<double> (m["aim"]["az"]) == Catch::Approx (-90.0));
    CHECK (static_cast<double> (m["aim"]["el"]) == 90.0);
    CHECK (static_cast<double> (m["pattern"]) == 1.0);
    CHECK (static_cast<double> (m["pan"]) == -1.0);
    CHECK (static_cast<double> (m["delayMs"]) == 50.0);
    CHECK (m["name"].toString() == juce::String ("Overthere, a very long name indeed that goes on and on").substring (0, 40));
}

TEST_CASE ("Solo, removal and lanes decide which mics play where", "[rig]")
{
    juce::ValueTree ui ("ui");
    REQUIRE (rig::apply (ui, message (1, "[" + roomGroup + "," + closeGroup + "," + micOp ("a", "room") + "," + micOp ("b", "spots") + ","
                                            + micOp ("c", "spots") + "]")).ok);
    CHECK (rig::micsOf (ui).size() == 3);

    REQUIRE (rig::apply (ui, message (2, R"([{"op":"set","id":"c","fields":{"solo":true}}])")).ok);
    REQUIRE (rig::micsOf (ui).size() == 1);
    CHECK (rig::micsOf (ui)[0].seed == micSeed ("c"));

    // A lane plays one group: giving it to another takes it from the first.
    REQUIRE (rig::apply (ui, message (3, R"([{"op":"assignGroup","group":"room","slot":1},{"op":"assignGroup","group":"spots","slot":1}])")).ok);
    const auto snap = rig::snapshot (ui);
    CHECK (snap["groups"][0]["slot"].isVoid());
    CHECK (static_cast<int> (snap["groups"][1]["slot"]) == 1);

    // Removing a group takes its mics.
    REQUIRE (rig::apply (ui, message (4, R"([{"op":"remove","id":"spots"}])")).ok);
    CHECK (rig::snapshot (ui)["mics"].size() == 1);
    CHECK (rig::micsOf (ui).size() == 1);
    CHECK_FALSE (rig::lanesOf (ui)[0].used);
}

TEST_CASE ("A lane's gain follows its level, mute and Close/Far", "[rig]")
{
    CHECK (rig::laneGain (0.0f, false, 0.0f, 0) == 1.0f);
    CHECK (rig::laneGain (-6.0f, false, 0.0f, 0) == Catch::Approx (0.501187f));
    CHECK (rig::laneGain (12.0f, false, 0.0f, 0) == Catch::Approx (3.981072f));
    CHECK (rig::laneGain (-60.0f, false, 0.0f, 0) == 0.0f);
    CHECK (rig::laneGain (0.0f, true, 0.0f, 0) == 0.0f);
    CHECK (rig::laneGain (std::nanf (""), false, 0.0f, 0) == 0.0f);

    // Towards far turns the close groups down; the far ones and neutral ones stay.
    CHECK (rig::laneGain (0.0f, false, 50.0f, -1) == Catch::Approx (0.5f));
    CHECK (rig::laneGain (0.0f, false, 50.0f, 1) == 1.0f);
    CHECK (rig::laneGain (0.0f, false, -100.0f, 1) == 0.0f);
    CHECK (rig::laneGain (0.0f, false, -100.0f, 0) == 1.0f);
}

TEST_CASE ("A rig from a newer Drenched is kept, played as the main pair and said so", "[rig]")
{
    juce::ValueTree ui ("ui");
    REQUIRE (rig::apply (ui, message (1, "[" + roomGroup + "," + micOp ("a", "room") + "]")).ok);
    ui.getChildWithName (rig::tree).setProperty ("version", 2, nullptr);

    CHECK_FALSE (rig::readable (ui));
    CHECK (rig::micsOf (ui).empty());
    CHECK (rig::apply (ui, message (2, R"([{"op":"remove","id":"a"}])")).code == "CONFLICT");
    CHECK (rig::snapshot (ui)["mics"].size() == 1);
}

TEST_CASE ("A session with a rig needs version 4 to read it, and keeps it", "[rig][sessions]")
{
    testing::Plugin p;
    juce::MemoryBlock withRig, without;

    testing::onMessageThread ([&]
    {
        p->getStateInformation (without);
        REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "," + micOp ("a", "room") + "]")).ok);
        p->getStateInformation (withRig);
    });

    const auto xmlOf = [] (const juce::MemoryBlock& block)
    {
        auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), static_cast<int> (block.getSize()));
        REQUIRE (xml != nullptr);
        return xml;
    };

    CHECK (xmlOf (without)->getIntAttribute ("minReader", 0) == 0);
    CHECK (xmlOf (withRig)->getIntAttribute ("minReader", 0) == 4);

    testing::Plugin q;
    testing::onMessageThread ([&]
    {
        q->setStateInformation (withRig.getData(), static_cast<int> (withRig.getSize()));
        CHECK (rig::snapshot (q->getUiState())["mics"].size() == 1);
        CHECK_FALSE (q->savedByNewer());
    });
}

TEST_CASE ("A group lane plays its mics at its level, and mute silences it", "[rig][audio]")
{
    const auto play = [] (bool muted, float levelDb, int blockSize, bool withRig = true)
    {
        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, "modelled-room", nullptr);
            set (*p, ParamIDs::mix, 100.0f);
            set (*p, ParamIDs::micGroupMute[0], muted ? 1.0f : 0.0f);
            set (*p, ParamIDs::micGroupLevel[0], levelDb);

            if (withRig)
                REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + R"(,{"op":"assignGroup","group":"room","slot":1},)"
                                                             + micOp ("a", "room", R"(,"pan":-1)") + "," + micOp ("b", "room", R"(,"pan":1)") + "]")).ok);

            p->prepareToPlay (48000.0, blockSize);
        });

        REQUIRE (testing::builderIdle (*p));
        CHECK (p->laneRunning (0) == withRig);
        return playImpulse (*p, blockSize, 48000);
    };

    const auto open = play (false, 0.0f, 512);
    const auto quieter = play (false, -12.0f, 512);
    const auto muted = play (true, 0.0f, 512);

    const auto openTail = tailEnergy (open, 512);
    REQUIRE (openTail > 0.0);

    // Every mic is in the lane, so the main kernel plays nothing: muted, the room is silent.
    CHECK (tailEnergy (muted, 512) < 1.0e-6 * openTail);
    CHECK (10.0 * std::log10 (tailEnergy (quieter, 512) / openTail) == Catch::Approx (-12.0).margin (0.1));

    // The same in any block size, larger than a lane takes at once too.
    const auto big = play (false, 0.0f, 4096);
    REQUIRE (big.size() >= open.size());
    double worst = 0.0;

    for (std::size_t block = 0; block < 48000 / 4096; ++block)
        for (int c = 0; c < 2; ++c)
            for (int n = 0; n < 4096; ++n)
            {
                const auto t = block * 4096 + static_cast<std::size_t> (n);
                const auto small = open[(t / 512) * 1024 + static_cast<std::size_t> (c) * 512 + t % 512];
                const auto large = big[block * 8192 + static_cast<std::size_t> (c) * 4096 + static_cast<std::size_t> (n)];
                worst = std::max (worst, static_cast<double> (std::abs (small - large)));
            }

    CHECK (worst < 1.0e-5);
}

TEST_CASE ("An empty rig plays the main pair exactly as no rig does", "[rig][audio]")
{
    const auto play = [] (bool emptyRig)
    {
        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, "modelled-chapel", nullptr);

            if (emptyRig)
                REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "]")).ok);

            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));
        return playImpulse (*p, 512, 24000);
    };

    const auto none = play (false);
    const auto empty = play (true);
    REQUIRE (none.size() == empty.size());
    CHECK (none == empty);
}

TEST_CASE ("A recorded room captured in B-format plays the rig at its spot; a stereo one keeps its main pair", "[rig][audio][library]")
{
    // Every room with a B-format original says so to the interface, and its file reads.
    int spatial = 0;

    for (const auto& space : library::spaces())
    {
        INFO (space.id.toStdString());
        CHECK (static_cast<bool> (space.info["spatial"]) == (space.spatialData != nullptr));

        if (space.spatialData != nullptr)
        {
            ++spatial;
            juce::String error;
            const auto response = library::loadSpatial (space, error);
            REQUIRE (response != nullptr);
            CHECK (response->ambisonic);
            CHECK ((response->speakers.size() == 4 || response->speakers.size() == 8));
        }
    }

    // Each room recorded in B-format, both with one source and with a source on each side.
    CHECK (spatial >= 12);

    const auto play = [] (const juce::String& id, bool withRig)
    {
        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, id, nullptr);
            p->storeScene (8, id);
            p->recallScene (8, true);
            set (*p, ParamIDs::mix, 100.0f);

            // One figure-eight facing the sides: nothing like the main pair's supercardioids.
            if (withRig)
                REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "," + micOp ("a", "room", R"(,"pattern":1,"aim":{"az":90,"el":0})") + "]")).ok);

            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));
        return playImpulse (*p, 512, 24000);
    };

    // A stereo-only room: the rig is kept but the room plays exactly as before.
    CHECK (play ("stpauls-ortf", false) == play ("stpauls-ortf", true));

    // A B-format room: the mic is heard in place of the main pair, at about the room's level.
    const auto main = play ("york-dixon", false), mics = play ("york-dixon", true);
    REQUIRE (main.size() == mics.size());
    CHECK (main != mics);
    const auto ratio = tailEnergy (mics, 512) / tailEnergy (main, 512);
    CHECK (ratio > 0.25);
    CHECK (ratio < 4.0);

    // A room recorded with a source on each side plays its spot mics in true stereo.
    const auto twoMain = play ("york-guildhall", false), twoMics = play ("york-guildhall", true);
    CHECK (twoMain != twoMics);
    const auto twoRatio = tailEnergy (twoMics, 512) / tailEnergy (twoMain, 512);
    CHECK (twoRatio > 0.25);
    CHECK (twoRatio < 4.0);
}

TEST_CASE ("Your own B-format file plays the rig at its spot; your stereo file keeps its main pair", "[rig][audio]")
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("drenched-own-spot");
    dir.createDirectory();

    // A decaying room, with sound from the sides in Y that the main pair barely hears.
    const auto write = [&] (const juce::String& name, int channels)
    {
        const auto file = dir.getChildFile (name);
        file.deleteFile();
        constexpr int n = 24000;
        juce::AudioBuffer<float> buffer (channels, n);
        juce::Random random (7);
        const float gains[] { 1.0f, 0.9f, 0.1f, 0.3f };

        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < n; ++i)
                buffer.setSample (c, i, gains[c] * (random.nextFloat() * 2.0f - 1.0f) * std::exp (-6.0f * static_cast<float> (i) / n));

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (file), 48000.0,
                                                                              static_cast<unsigned int> (channels), 24, {}, 0));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (buffer, 0, n);
        return file;
    };

    const auto play = [] (const juce::File& file, bool withRig)
    {
        juce::MemoryBlock session;
        {
            testing::Plugin fresh;
            auto ui = fresh->getUiState();
            ui.setProperty (UiIDs::spaceId, "user", nullptr);
            ui.setProperty (UiIDs::irPath, file.getFullPathName(), nullptr);
            ui.setProperty (UiIDs::irName, file.getFileNameWithoutExtension(), nullptr);
            testing::onMessageThread ([&] { fresh->getStateInformation (session); });
        }

        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            p->setStateInformation (session.getData(), static_cast<int> (session.getSize()));
            set (*p, ParamIDs::mix, 100.0f);

            if (withRig)
                REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "," + micOp ("a", "room", R"(,"pattern":1,"aim":{"az":90,"el":0})") + "]")).ok);

            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));
        return playImpulse (*p, 512, 24000);
    };

    // A stereo file: the rig is kept but the file plays exactly as before.
    const auto stereo = write ("own-stereo.wav", 2);
    CHECK (play (stereo, false) == play (stereo, true));

    // A B-format file (known by its name): the mic is heard in place of the main pair.
    const auto bFormat = write ("own-hall AmbiX.wav", 4);
    const auto main = play (bFormat, false), mics = play (bFormat, true);
    REQUIRE (main.size() == mics.size());
    CHECK (main != mics);
    const auto ratio = tailEnergy (mics, 512) / tailEnergy (main, 512);
    CHECK (ratio > 0.25);
    CHECK (ratio < 4.0);

    dir.deleteRecursively();
}

TEST_CASE ("The mics in your own pair of B-format files hear each side of the sound from its own source", "[rig][audio][truesurround]")
{
    const auto dir = testing::ownTempFile ("drenched-own-pair-spot");
    REQUIRE (dir.createDirectory().wasOk());

    // A room from a source on each side: a file each, with noise of its own in every channel.
    juce::Random random (11);

    for (const auto* name : { "Hall AmbiX L.wav", "Hall AmbiX R.wav" })
    {
        std::vector<std::vector<float>> room;

        for (const auto gain : { 0.5f, 0.45f, 0.05f, 0.15f })
        {
            auto& channel = room.emplace_back (12000);

            for (std::size_t n = 0; n < channel.size(); ++n)
                channel[n] = gain * (random.nextFloat() * 2.0f - 1.0f) * std::exp (-6.0f * static_cast<float> (n) / 12000.0f);
        }

        REQUIRE (wholeFile::write (dir.getChildFile (name), DrenchedProcessor::waveFile (room, 48000.0, {}, AmbisonicFormat::ambiX)));
    }

    // What an impulse into one input sounds like in one output, through a figure-eight facing the sides.
    const auto hear = [&] (const char* name, int input, int output)
    {
        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            juce::MemoryBlock session;
            auto ui = p->getUiState();
            ui.setProperty (UiIDs::spaceId, "user", nullptr);
            ui.setProperty (UiIDs::irPath, dir.getChildFile (name).getFullPathName(), nullptr);
            ui.setProperty (UiIDs::irName, "Hall", nullptr);
            p->getStateInformation (session);
            p->setStateInformation (session.getData(), static_cast<int> (session.getSize()));
            set (*p, ParamIDs::mix, 100.0f);

            // The room's own decay, as the interface sets it: a longer one would mostly be noise,
            // which every file has its own of.
            for (const auto& id : ParamIDs::decay)
                set (*p, id, 0.29f);

            REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "," + micOp ("a", "room", R"(,"pattern":1,"aim":{"az":90,"el":0})") + "]")).ok);
            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));
        std::vector<float> heard;
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;

        while (heard.size() < 12288)
        {
            buffer.clear();

            if (heard.empty())
                buffer.setSample (input, 0, 1.0f);

            p->processBlock (buffer, midi);
            heard.insert (heard.end(), buffer.getReadPointer (output), buffer.getReadPointer (output) + 512);
        }

        return heard;
    };

    // How alike two of them are, 1 being the same but for the level.
    const auto alike = [] (const std::vector<float>& a, const std::vector<float>& b)
    {
        const auto product = [] (const std::vector<float>& x, const std::vector<float>& y) { return std::inner_product (x.begin(), x.end(), y.begin(), 0.0); };
        const auto energies = product (a, a) * product (b, b);
        return energies > 0.0 ? product (a, b) / std::sqrt (energies) : 0.0;
    };

    // Either file by itself is a room with one source, which both sides of the sound play from.
    const auto left = hear ("Hall AmbiX L.wav", 0, 0), right = hear ("Hall AmbiX R.wav", 0, 0);
    CHECK (alike (left, hear ("Hall AmbiX L.wav", 1, 1)) > 0.999);
    CHECK (std::abs (alike (left, right)) < 0.2);

    // Together each side plays from its own.
    for (int output = 0; output < 2; ++output)
    {
        INFO ("output " << output);
        CHECK (alike (hear ("Hall AmbiX {L,R}.wav", 0, output), left) > 0.999);
        CHECK (alike (hear ("Hall AmbiX {L,R}.wav", 1, output), right) > 0.999);
    }

    dir.deleteRecursively();
}

TEST_CASE ("Extra spots download, are checked before they play, and play when chosen", "[rig][audio][spots]")
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("drenched-spots-test");
    root.deleteRecursively();
    const auto server = root.getChildFile ("server"), store = root.getChildFile ("store");
    REQUIRE (server.getChildFile ("york-dixon").createDirectory());

    // A spot for the Dixon Studio: St Margaret's capture, which sounds nothing like it.
    const auto* other = library::find ("york-stmargarets");
    REQUIRE (other != nullptr);
    REQUIRE (other->spatialData != nullptr);
    const juce::MemoryBlock bytes (other->spatialData, static_cast<size_t> (other->spatialSize));
    REQUIRE (server.getChildFile ("york-dixon/test-spot.foa.flac").replaceWithData (bytes.getData(), bytes.getSize()));

    Spot spot;
    spot.room = "york-dixon";
    spot.id = "test-spot";
    spot.name = "Test spot";
    spot.file = "york-dixon/test-spot.foa.flac";
    spot.sha256 = juce::SHA256 (bytes).toHexString();
    spot.bytes = static_cast<juce::int64> (bytes.getSize());
    spots::addForTesting (spot);
    const auto base = juce::URL (server).toString (false) + "/";

    // Every listed spot is in a room with a bundled captured spot, under its own name.
    for (const auto* listed : spots::all())
    {
        INFO ((listed->room + "/" + listed->id).toStdString());
        REQUIRE (library::find (listed->room) != nullptr);
        CHECK (library::find (listed->room)->spatialData != nullptr);
        CHECK (listed->name.isNotEmpty());
        CHECK (spots::bundledName (listed->room).isNotEmpty());
    }

    SECTION ("A download is checked, kept, read, and a damaged file is deleted")
    {
        // Nowhere to download from yet: said so, nothing kept.
        spots::useForTesting ({}, store);
        CHECK (spots::download (spot, {}).isNotEmpty());
        CHECK_FALSE (spots::downloaded (spot));

        spots::useForTesting (base, store);
        juce::int64 seen = 0;
        CHECK (spots::download (spot, [&] (juce::int64 done, juce::int64 total) { seen = done; CHECK (total == spot.bytes); return true; }) == "");
        CHECK (seen == spot.bytes);
        REQUIRE (spots::downloaded (spot));
        juce::String error;
        const auto loaded = spots::load (spot, error);
        INFO (error);
        REQUIRE (loaded != nullptr);
        CHECK (loaded->ambisonic);
        CHECK (loaded->speakers.size() == 4);

        // The same size, other bytes: refused and deleted, so it can be fetched again.
        juce::MemoryBlock damaged (bytes);
        static_cast<char*> (damaged.getData())[1000] ^= 0x55;
        REQUIRE (spots::fileOf (spot).replaceWithData (damaged.getData(), damaged.getSize()));
        CHECK (spots::load (spot, error) == nullptr);
        CHECK (error.contains ("damaged"));
        CHECK_FALSE (spots::fileOf (spot).exists());

        // A file on the server that isn't the one listed is never kept.
        REQUIRE (server.getChildFile (spot.file).replaceWithData (damaged.getData(), damaged.getSize()));
        CHECK (spots::download (spot, {}).isNotEmpty());
        CHECK_FALSE (spots::fileOf (spot).exists());

        // Stopped part way: nothing kept.
        REQUIRE (server.getChildFile (spot.file).replaceWithData (bytes.getData(), bytes.getSize()));
        CHECK (spots::download (spot, [] (juce::int64, juce::int64) { return false; }) == "Stopped.");
        CHECK_FALSE (spots::fileOf (spot).exists());
    }

    SECTION ("A chosen spot plays once downloaded, and the session keeps it")
    {
        const auto play = [] (testing::Plugin& p, const juce::String& spotId)
        {
            testing::onMessageThread ([&]
            {
                p->getUiState().setProperty (UiIDs::spaceId, "york-dixon", nullptr);
                p->chooseSpot ("york-dixon", spotId);
                p->storeScene (8, "york-dixon");
                p->recallScene (8, true);
                set (*p, ParamIDs::mix, 100.0f);
                REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "," + micOp ("a", "room", R"(,"pattern":1,"aim":{"az":90,"el":0})") + "]")).ok);
                p->prepareToPlay (48000.0, 512);
            });

            REQUIRE (testing::builderIdle (*p));
            return playImpulse (*p, 512, 24000);
        };

        // Not downloaded (and nowhere to download it from): the bundled spot plays on.
        spots::useForTesting ({}, store);
        testing::Plugin a, b;
        const auto bundled = play (a, {});
        CHECK (play (b, "test-spot") == bundled);
        CHECK (testing::onMessageThread ([&] { return b->spotsInfo ("york-dixon")["chosen"].toString(); }) == "test-spot");

        // Downloaded: the mics stand at the chosen spot.
        spots::useForTesting (base, store);
        REQUIRE (spots::download (spot, {}) == "");
        testing::Plugin c;
        const auto chosen = play (c, "test-spot");
        CHECK (chosen != bundled);

        const auto info = testing::onMessageThread ([&] { return c->spotsInfo ("york-dixon"); });
        CHECK (info["playing"].toString() == "test-spot");
        CHECK (info["bundled"].toString() == spots::bundledName ("york-dixon"));
        bool listed = false;

        for (const auto& entry : *info["spots"].getArray())
            if (entry["id"].toString() == "test-spot")
                listed = static_cast<bool> (entry["have"]);

        CHECK (listed);

        // The session remembers the spot, and plays it when loaded again.
        juce::MemoryBlock session;
        testing::onMessageThread ([&] { c->getStateInformation (session); });
        testing::Plugin d;
        testing::onMessageThread ([&]
        {
            d->setStateInformation (session.getData(), static_cast<int> (session.getSize()));
            d->prepareToPlay (48000.0, 512);
        });
        REQUIRE (testing::builderIdle (*d));
        CHECK (testing::onMessageThread ([&] { return chosenSpotOf (*d); }) == "test-spot");
        // As the chosen spot sounds (to rounding: a session builds its room its own way),
        // not as the bundled one.
        const auto restored = playImpulse (*d, 512, 24000);
        const auto distance = [] (const std::vector<float>& x, const std::vector<float>& y)
        {
            double d = 0.0, e = 0.0;

            for (size_t i = 0; i < x.size(); ++i)
            {
                d += (static_cast<double> (x[i]) - y[i]) * (static_cast<double> (x[i]) - y[i]);
                e += static_cast<double> (y[i]) * y[i];
            }

            return d / e;
        };
        REQUIRE (restored.size() == chosen.size());
        CHECK (distance (restored, chosen) < 1.0e-6);
        CHECK (distance (bundled, chosen) > 0.01);

        // Back to the bundled spot.
        testing::Plugin e;
        CHECK (play (e, {}) == bundled);
    }

    spots::useForTesting ({}, {});
    root.deleteRecursively();
}

TEST_CASE ("A scene keeps the mics and the spot, and an older scene leaves them alone", "[rig][scenes]")
{
    testing::Plugin p;

    testing::onMessageThread ([&]
    {
        auto ui = p->getUiState();
        ui.setProperty (UiIDs::spaceId, "modelled-chapel", nullptr);

        // Scene 1: one mic in the Main mix; scene 2: two, the second on Group 1; scene 3: none.
        REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "," + micOp ("a", "room") + "]")).ok);
        ui.setProperty (UiIDs::spots, "york-dixon/r1-rir-bformat", nullptr);
        REQUIRE (p->storeScene (1, "One mic") == 1);

        REQUIRE (p->applyRigMessage (message (2, "[" + closeGroup + R"(,{"op":"assignGroup","group":"spots","slot":1},)"
                                                    + micOp ("b", "spots", R"(,"pattern":1)") + "]")).ok);
        ui.setProperty (UiIDs::spots, "york-dixon/r2-rir-bformat", nullptr);
        REQUIRE (p->storeScene (2, "Two mics") == 2);

        ui.removeChild (ui.getChildWithName (rig::tree), nullptr);
        ui.setProperty (UiIDs::spots, "", nullptr);
        REQUIRE (p->storeScene (3, "No mics") == 3);

        const auto micsNow = [&] { return rig::snapshot (p->getUiState())["mics"].size(); };

        p->recallScene (1);
        CHECK (micsNow() == 1);
        CHECK (p->playingMics().size() == 1);
        CHECK (chosenSpotOf (*p) == "r1-rir-bformat");

        p->recallScene (2);
        CHECK (micsNow() == 2);
        CHECK (p->playingMics().size() == 2);
        CHECK (chosenSpotOf (*p) == "r2-rir-bformat");
        const auto rev = static_cast<juce::int64> (rig::snapshot (p->getUiState())["rev"]);

        p->recallScene (3, true); // as an offline bounce recalls it
        CHECK_FALSE (rig::exists (p->getUiState()));
        CHECK (p->playingMics().empty());
        CHECK (chosenSpotOf (*p).isEmpty());

        // A recalled rig is newer than any the page holds, so the page takes it.
        p->recallScene (2);
        CHECK (static_cast<juce::int64> (rig::snapshot (p->getUiState())["rev"]) == 1);
        p->recallScene (1);
        CHECK (static_cast<juce::int64> (rig::snapshot (p->getUiState())["rev"]) == 2);
        CHECK (rev >= 1);

        // Updating a scene replaces the mics it kept, never adds to them.
        p->recallScene (2);
        REQUIRE (p->storeScene (1, {}) == 1);
        p->recallScene (3);
        p->recallScene (1);
        CHECK (micsNow() == 2);

        // A scene stored before scenes kept the mics (no keepsRig, no rig) leaves them as they are.
        juce::ValueTree old (SceneIDs::scene);
        old.setProperty (SceneIDs::number, 9, nullptr);
        old.setProperty (SceneIDs::name, "Old", nullptr);
        old.setProperty (SceneIDs::spaceId, "modelled-hall", nullptr);
        p->getState().state.getOrCreateChildWithName (SceneIDs::tree, nullptr).appendChild (old, nullptr);
        p->recallScene (9);
        CHECK (micsNow() == 2);
        CHECK (p->getUiState().getProperty (UiIDs::spaceId).toString() == "modelled-hall");
    });

    // The scenes' mics go with the session.
    juce::MemoryBlock saved;
    testing::onMessageThread ([&] { p->getStateInformation (saved); });
    testing::Plugin q;

    testing::onMessageThread ([&]
    {
        q->setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        q->recallScene (2);
        CHECK (rig::snapshot (q->getUiState())["mics"].size() == 2);
        q->recallScene (3);
        CHECK_FALSE (rig::exists (q->getUiState()));
    });
}

TEST_CASE ("A group can ask for its lane's own output, and the session keeps it", "[rig][outputs]")
{
    juce::ValueTree ui ("ui");
    REQUIRE (rig::apply (ui, message (1, "[" + roomGroup + "," + closeGroup + R"(,{"op":"assignGroup","group":"room","slot":2}])")).ok);

    // A group plays in the main mix until it asks, as every group did before there was a choice.
    CHECK (rig::snapshot (ui)["groups"][0]["output"].toString() == "main");
    CHECK_FALSE (rig::lanesOf (ui)[1].ownOutput);

    REQUIRE (rig::apply (ui, message (2, R"([{"op":"set","id":"room","fields":{"output":"own"}}])")).ok);
    CHECK (rig::snapshot (ui)["groups"][0]["output"].toString() == "own");
    CHECK (rig::lanesOf (ui)[1].ownOutput);
    CHECK_FALSE (rig::lanesOf (ui)[0].ownOutput);

    // Anything else is refused, and leaves the rig as it was.
    const auto bad = rig::apply (ui, message (3, R"([{"op":"set","id":"room","fields":{"output":"aux"}}])"));
    CHECK_FALSE (bad.ok);
    CHECK (bad.code == "BAD_PAYLOAD");
    CHECK (rig::lanesOf (ui)[1].ownOutput);

    // A group can be added already asking, and asked back to the main mix.
    REQUIRE (rig::apply (ui, message (4, R"([{"op":"add","group":{"id":"far","name":"Far","output":"own","slot":3}}])")).ok);
    CHECK (rig::lanesOf (ui)[2].ownOutput);
    REQUIRE (rig::apply (ui, message (5, R"([{"op":"set","id":"far","fields":{"output":"main"}}])")).ok);
    CHECK_FALSE (rig::lanesOf (ui)[2].ownOutput);
    CHECK (rig::snapshot (ui)["groups"][2]["output"].toString() == "main");
}

TEST_CASE ("A group's reverberation folds onto a group output with other speakers", "[rig][outputs][layouts]")
{
    using Set = juce::AudioChannelSet;
    const auto stereoToMono = channelLayouts::fold (Set::stereo(), Set::mono());
    CHECK (stereoToMono[0][0] == Catch::Approx (std::sqrt (0.5f)));
    CHECK (stereoToMono[0][1] == Catch::Approx (std::sqrt (0.5f)));

    const auto same = channelLayouts::fold (Set::create5point1(), Set::create5point1());

    for (std::size_t t = 0; t < 6; ++t)
        for (std::size_t f = 0; f < 6; ++f)
            CHECK (same[t][f] == (t == f ? 1.0f : 0.0f));

    // 5.1 is L R C LFE Ls Rs: on a stereo output, L and R stay whole, the centre splits
    // between them, each surround goes to its side at -3 dB and the LFE is left out.
    const auto down = channelLayouts::fold (Set::create5point1(), Set::stereo());
    CHECK (down[0][0] == 1.0f);
    CHECK (down[1][1] == 1.0f);
    CHECK (down[0][2] == Catch::Approx (std::sqrt (0.5f)));
    CHECK (down[1][2] == Catch::Approx (std::sqrt (0.5f)));
    CHECK (down[0][3] == 0.0f);
    CHECK (down[1][3] == 0.0f);
    CHECK (down[0][4] == Catch::Approx (std::sqrt (0.5f)));
    CHECK (down[1][4] == 0.0f);
    CHECK (down[1][5] == Catch::Approx (std::sqrt (0.5f)));
    CHECK (down[0][5] == 0.0f);

    // Stereo onto 5.1 plays on its own two speakers.
    const auto up = channelLayouts::fold (Set::stereo(), Set::create5point1());
    CHECK (up[0][0] == 1.0f);
    CHECK (up[1][1] == 1.0f);
    CHECK (up[2][0] == 0.0f);
    CHECK (up[4][0] == 0.0f);
}

namespace
{
    /** Main output stereo, and Mic group 1's output as asked (disabled: off). */
    bool groupOutputLayout (DrenchedProcessor& p, const juce::AudioChannelSet& group)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (juce::AudioChannelSet::stereo());
        layout.inputBuses.add (juce::AudioChannelSet::disabled()); // the sidechain
        layout.outputBuses.add (juce::AudioChannelSet::stereo());
        layout.outputBuses.add (group);

        while (layout.outputBuses.size() < p.getBusCount (false))
            layout.outputBuses.add (juce::AudioChannelSet::disabled());

        return testing::onMessageThread ([&] { return p.setBusesLayout (layout); });
    }

    /** An impulse through the plugin in blocks the size the host's buses ask for: every
        channel of every block, main output first. */
    std::vector<std::vector<float>> playImpulseAllChannels (DrenchedProcessor& p, int blockSize, int totalSamples)
    {
        const auto channels = std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
        std::vector<std::vector<float>> out (static_cast<std::size_t> (channels));
        juce::AudioBuffer<float> buffer (channels, blockSize);
        juce::MidiBuffer midi;
        juce::Random noise (7);

        for (int start = 0; start < totalSamples; start += blockSize)
        {
            buffer.clear();

            // A host may hand over the group outputs holding anything: here, noise.
            for (int c = 2; c < channels; ++c)
                for (int n = 0; n < blockSize; ++n)
                    buffer.setSample (c, n, noise.nextFloat() - 0.5f);

            if (start == 0)
            {
                buffer.setSample (0, 0, 1.0f);
                buffer.setSample (1, 0, 1.0f);
            }

            p.processBlock (buffer, midi);

            for (int c = 0; c < channels; ++c)
                for (int n = 0; n < blockSize; ++n)
                    out[static_cast<std::size_t> (c)].push_back (buffer.getSample (c, n));
        }

        return out;
    }

    double energyOf (const std::vector<float>& channel, std::size_t from = 0)
    {
        double e = 0.0;

        for (auto i = from; i < channel.size(); ++i)
            e += static_cast<double> (channel[i]) * channel[i];

        return e;
    }
}

TEST_CASE ("A group on its own output plays there, not in the main mix, and the outputs add up to the mix", "[rig][outputs][audio]")
{
    const auto play = [] (const juce::AudioChannelSet& groupBus, bool own)
    {
        testing::Plugin p;
        REQUIRE (groupOutputLayout (*p, groupBus));

        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, "modelled-room", nullptr);
            set (*p, ParamIDs::mix, 50.0f);
            REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + R"(,{"op":"assignGroup","group":"room","slot":1},)"
                                                         + micOp ("a", "room", R"(,"pan":-1)") + "]")).ok);

            if (own)
                REQUIRE (p->applyRigMessage (message (2, R"([{"op":"set","id":"room","fields":{"output":"own"}}])")).ok);

            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));
        CHECK (p->laneOnOwnOutput (0) == (own && ! groupBus.isDisabled()));
        return playImpulseAllChannels (*p, 512, 48000);
    };

    const auto inMix = play (juce::AudioChannelSet::stereo(), false);
    const auto onOwn = play (juce::AudioChannelSet::stereo(), true);
    REQUIRE (inMix.size() == 4);
    REQUIRE (onOwn.size() == 4);

    const auto skip = static_cast<std::size_t> (4800); // the dry impulse long gone
    const auto mixTail = energyOf (inMix[0], skip) + energyOf (inMix[1], skip);
    REQUIRE (mixTail > 0.0);

    // In the main mix, the group's output is silent, whatever the host left in it.
    CHECK (energyOf (inMix[2]) == 0.0);
    CHECK (energyOf (inMix[3]) == 0.0);

    // On its own output, the main output keeps only the dry sound (every mic is in the
    // group), the group output has the room, and the two add up to the mix.
    CHECK (energyOf (onOwn[0], skip) + energyOf (onOwn[1], skip) < 1.0e-9 * mixTail);
    CHECK (energyOf (onOwn[2], skip) + energyOf (onOwn[3], skip) == Catch::Approx (mixTail).epsilon (1.0e-3));

    double worst = 0.0;

    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t n = 0; n < inMix[c].size(); ++n)
            worst = std::max (worst, static_cast<double> (std::abs (inMix[c][n] - (onOwn[c][n] + onOwn[c + 2][n]))));

    CHECK (worst < 1.0e-5);

    // Asked for, but with the output off in the host, the group stays in the main mix.
    const auto off = play (juce::AudioChannelSet::disabled(), true);
    REQUIRE (off.size() == 2);

    for (std::size_t c = 0; c < 2; ++c)
        CHECK (off[c] == inMix[c]);

    // A mono group output takes both sides at a level that keeps the power.
    const auto mono = play (juce::AudioChannelSet::mono(), true);
    REQUIRE (mono.size() == 3);
    CHECK (energyOf (mono[2], skip) > 0.25 * mixTail);
}

TEST_CASE ("Group outputs can be off or any layout the main output can be", "[rig][outputs][host]")
{
    using Set = juce::AudioChannelSet;
    testing::Plugin p;
    CHECK (p->getBusCount (false) == 1 + micGroupSlots + 1); // and the Ambisonic output

    for (const auto& set : { Set::disabled(), Set::mono(), Set::stereo(), Set::create5point1(), Set::create7point1point4() })
    {
        INFO (set.getDescription());
        CHECK (groupOutputLayout (*p, set));
    }

    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (Set::stereo());
    layout.inputBuses.add (juce::AudioChannelSet::disabled()); // the sidechain
    layout.outputBuses.add (Set::stereo());
    layout.outputBuses.add (Set::discreteChannels (3));

    while (layout.outputBuses.size() < p->getBusCount (false))
        layout.outputBuses.add (Set::disabled());

    CHECK_FALSE (testing::onMessageThread ([&] { return p->checkBusesLayoutSupported (layout); }));

    // The page hears which channels each group output has, as the host numbers them.
    REQUIRE (groupOutputLayout (*p, Set::stereo()));
    const auto names = testing::onMessageThread ([&] { return p->groupOutputNames(); });
    REQUIRE (names.size() == micGroupSlots);
    CHECK (names[0].toString() == "3-4");
    CHECK (names[1].toString().isEmpty());
}

namespace
{
    /** The room in Mic group 1 (one mic at 4, 9, 3, of the pattern given) and a mic nearer
        the stage in Mic group 2, muted: it only sets when time zero falls, as any other mic
        of the rig does, so a move of group 1 is heard as a later or earlier arrival. */
    std::vector<float> playMoved (const char* moved, float value, float pattern = 0.0f, bool bouncing = false)
    {
        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            p->setNonRealtime (bouncing);
            p->getUiState().setProperty (UiIDs::spaceId, "modelled-room", nullptr);
            set (*p, ParamIDs::mix, 100.0f);
            set (*p, ParamIDs::micGroupMute[1], 1.0f);

            if (moved != nullptr)
                set (*p, moved, value);

            const auto front = R"({"op":"add","group":{"id":"front","name":"Front","role":"close","closeFar":"close"}})";
            REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + "," + front
                                                         + R"(,{"op":"assignGroup","group":"room","slot":1},{"op":"assignGroup","group":"front","slot":2},)"
                                                         + micOp ("a", "room", R"(,"pattern":)" + juce::String (pattern)) // the later key wins
                                                         + R"(,{"op":"add","mic":{"id":"f","group":"front","anchor":{"free":{"x":4,"y":3,"z":3}},"aim":{"az":0,"el":0},"pattern":0}}])")).ok);
            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));
        REQUIRE (p->laneRunning (0));

        // The left output alone, end to end.
        const auto both = playImpulse (*p, 512, 48000);
        std::vector<float> left;

        for (std::size_t t = 0; t < 48000; ++t)
            left.push_back (both[(t / 512) * 1024 + t % 512]);

        return left;
    }

    std::size_t onsetOf (const std::vector<float>& x)
    {
        float peak = 0.0f;

        for (const auto v : x)
            peak = std::max (peak, std::abs (v));

        for (std::size_t i = 0; i < x.size(); ++i)
            if (std::abs (x[i]) > 0.05f * peak)
                return i;

        return x.size();
    }
}

TEST_CASE ("A mic group's Across, Along and Turn move what its lane hears, and only its lane", "[rig][audio][move]")
{
    const auto still = playMoved (nullptr, 0.0f);
    REQUIRE (onsetOf (still) < still.size());

    // A group with no mics moved changes nothing at all.
    CHECK (playMoved (ParamIDs::micGroupAlong[2], 5.0f) == still);
    CHECK (playMoved (ParamIDs::micGroupTurn[3], 90.0f) == still);

    // Group 1 five metres further back hears the room later, by no more than five metres take.
    const auto back = playMoved (ParamIDs::micGroupAlong[0], 5.0f);
    const auto later = static_cast<double> (onsetOf (back)) - static_cast<double> (onsetOf (still));
    INFO ("onset moved by " << later << " samples");
    CHECK (later > 200.0);
    CHECK (later < 5.0 / 343.0 * 48000.0 + 8.0);

    // Across moves it too, and changes what it hears.
    CHECK (playMoved (ParamIDs::micGroupAcross[0], 3.0f) != still);

    // A cardioid turned round hears the stage from behind: its first sound is far quieter.
    const auto firstPeak = [] (const std::vector<float>& x)
    {
        const auto from = onsetOf (x);
        float peak = 0.0f;

        for (auto i = from; i < std::min (x.size(), from + 48); ++i)
            peak = std::max (peak, std::abs (x[i]));

        return peak;
    };

    const auto facing = playMoved (nullptr, 0.0f, 0.5f);
    const auto turned = playMoved (ParamIDs::micGroupTurn[0], 180.0f, 0.5f);
    REQUIRE (turned != facing);
    CHECK (firstPeak (turned) < 0.5f * firstPeak (facing));
}

TEST_CASE ("At a captured spot a mic group moves only in a build that allows it", "[rig][audio][move][library]")
{
    const auto play = [] (float along)
    {
        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            p->getUiState().setProperty (UiIDs::spaceId, "york-dixon", nullptr);
            p->storeScene (8, "york-dixon");
            p->recallScene (8, true);
            set (*p, ParamIDs::mix, 100.0f);
            set (*p, ParamIDs::micGroupAlong[0], along);
            REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + R"(,{"op":"assignGroup","group":"room","slot":1},)"
                                                         + micOp ("a", "room", R"(,"pattern":0.5)") + "]")).ok);
            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));
        REQUIRE (p->laneRunning (0));
        return playImpulse (*p, 512, 24000);
    };

    const auto still = play (0.0f), moved = play (1.0f);
    REQUIRE (still.size() == moved.size());

    // Held until a patent attorney clears it: a build without DRENCHED_LISTENER_MOVE plays the
    // group at the spot wherever Along says, as every earlier version did.
    if (DrenchedProcessor::movesAtSpot())
        CHECK (moved != still);
    else
        CHECK (moved == still);
}

TEST_CASE ("A bounce follows Across, Along and Turn automation at the same place every time", "[rig][audio][move][host]")
{
    const auto bounce = [] (int changeAtBlock)
    {
        testing::Plugin p;

        testing::onMessageThread ([&]
        {
            p->setNonRealtime (true);
            p->getUiState().setProperty (UiIDs::spaceId, "modelled-room", nullptr);
            set (*p, ParamIDs::mix, 100.0f);
            REQUIRE (p->applyRigMessage (message (1, "[" + roomGroup + R"(,{"op":"assignGroup","group":"room","slot":1},)"
                                                         + micOp ("a", "room", R"(,"pan":-1)") + "," + micOp ("b", "room", R"(,"pan":1)") + "]")).ok);
            p->prepareToPlay (48000.0, 512);
        });

        REQUIRE (testing::builderIdle (*p));

        std::vector<float> out;
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer midi;
        juce::Random noise (11);

        for (int block = 0; block < 200; ++block)
        {
            if (block == changeAtBlock)
            {
                set (*p, ParamIDs::micGroupAlong[0], -4.0f);
                set (*p, ParamIDs::micGroupTurn[0], 60.0f);
            }

            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < 512; ++n)
                    buffer.setSample (c, n, noise.nextFloat() - 0.5f);

            p->processBlock (buffer, midi);

            for (int n = 0; n < 512; ++n)
                out.push_back (buffer.getSample (0, n));
        }

        return out;
    };

    const auto unmoved = bounce (-1);
    const auto first = bounce (100);
    const auto second = bounce (100);

    CHECK (first == second);
    CHECK (std::equal (unmoved.begin(), unmoved.begin() + 100 * 512, first.begin()));
    CHECK_FALSE (std::equal (unmoved.begin() + 100 * 512, unmoved.end(), first.begin() + 100 * 512));
}
