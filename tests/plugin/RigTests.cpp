#include "PluginTestHelpers.h"

#include <Library.h>
#include <RigState.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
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
