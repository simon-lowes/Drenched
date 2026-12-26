#include "MessageLoop.h"
#include "PluginTestHelpers.h"

#include <ChannelLayouts.h>
#include <Library.h>
#include <MovedFiles.h>
#include <RecordingCache.h>
#include <SplitFiles.h>
#include <WholeFile.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#if ! JUCE_WINDOWS
 #include <sys/stat.h>
#endif

using namespace drenched;

/*  Impulse responses that come as several files, one for each microphone, speaker or
    ambisonic channel (see SplitFiles.h). */

namespace
{
    using Sound = std::vector<std::vector<float>>;

    struct Folder
    {
        Folder() { REQUIRE (root.createDirectory().wasOk()); }
        ~Folder() { root.deleteRecursively(); }

        juce::File operator/ (const juce::String& name) const { return root.getChildFile (name); }

        std::vector<juce::File> all (const juce::StringArray& names) const
        {
            std::vector<juce::File> files;

            for (const auto& name : names)
                files.push_back (root.getChildFile (name));

            return files;
        }

        juce::File root = testing::ownTempFile ("drenched-split-files");
    };

    /** Writes a 24-bit file of the format its name says, with this layout or JUCE's for that many channels. */
    void write (const juce::File& file, const Sound& sound, double rate = 48000.0, const juce::AudioChannelSet& layout = {})
    {
        file.deleteFile();
        juce::WavAudioFormat wav;
        juce::FlacAudioFormat flac;
        juce::AiffAudioFormat aiff;
        juce::AudioFormat& format = file.hasFileExtension ("flac") ? static_cast<juce::AudioFormat&> (flac)
                                  : file.hasFileExtension ("aiff") ? static_cast<juce::AudioFormat&> (aiff)
                                                                   : static_cast<juce::AudioFormat&> (wav);

        std::vector<const float*> channels;

        for (const auto& channel : sound)
            channels.push_back (channel.data());

        const auto options = juce::AudioFormatWriterOptions().withSampleRate (rate).withBitsPerSample (24).withNumChannels (static_cast<int> (sound.size()));
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        REQUIRE (stream != nullptr);
        const auto writer = format.createWriterFor (stream, layout.size() > 0 ? options.withChannelLayout (layout) : options);
        REQUIRE (writer != nullptr);
        REQUIRE (writer->writeFromFloatArrays (channels.data(), static_cast<int> (channels.size()), static_cast<int> (sound.front().size())));
    }

    /** Noise that dies away in half a second, another for each channel, after its direct sound. */
    Sound room (size_t channels, size_t length = 24000)
    {
        Sound sound;

        for (size_t c = 0; c < channels; ++c)
        {
            sound.push_back (testing::noise (length, 31u + static_cast<unsigned> (c)));

            for (size_t n = 0; n < length; ++n)
                sound[c][n] *= 0.4f * static_cast<float> (std::pow (10.0, -3.0 * static_cast<double> (n) / 24000.0));

            sound[c][0] = 0.8f - 0.02f * static_cast<float> (c);
        }

        return sound;
    }

    std::shared_ptr<const RecordedResponse> read (const juce::File& path)
    {
        juce::String error;
        auto response = DrenchedProcessor::readImpulseResponse (path, error);
        INFO (error);
        REQUIRE (response != nullptr);
        return response;
    }

    /** Writes both files of a set, each half of the channels. */
    void writePair (const juce::File& path, const Sound& sound, const juce::AudioChannelSet& layout = {})
    {
        const auto files = splitFiles::filesOf (path);
        REQUIRE (files.size() == 2);
        const auto middle = sound.begin() + static_cast<std::ptrdiff_t> (sound.size() / 2);
        write (files[0], Sound (sound.begin(), middle), 48000.0, layout);
        write (files[1], Sound (middle, sound.end()), 48000.0, layout);
    }

    /** What is in files, all their channels one after the other. */
    Sound soundOf (const std::vector<juce::File>& files)
    {
        Sound sound;

        for (const auto& file : files)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file.createInputStream()));
            REQUIRE (reader != nullptr);
            juce::AudioBuffer<float> buffer (static_cast<int> (reader->numChannels), static_cast<int> (reader->lengthInSamples));
            REQUIRE (reader->read (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), 0, buffer.getNumSamples()));

            for (int c = 0; c < buffer.getNumChannels(); ++c)
                sound.emplace_back (buffer.getReadPointer (c), buffer.getReadPointer (c) + buffer.getNumSamples());
        }

        return sound;
    }

    juce::String errorOf (const juce::File& path)
    {
        juce::String error;
        CHECK (DrenchedProcessor::readImpulseResponse (path, error) == nullptr);
        return error;
    }

    void checkSame (const RecordedResponse& a, const RecordedResponse& b)
    {
        CHECK (a.channels == b.channels);
        CHECK (a.ambisonic == b.ambisonic);
        CHECK ((a.layout == b.layout));
        CHECK ((a.speakers == b.speakers));
        CHECK ((a.responses.paths == b.responses.paths));
        CHECK ((a.room.decaySeconds == b.room.decaySeconds));
        CHECK (a.responses.paths[0].size() > 1000);
    }

    struct Set
    {
        const char* name;          // of a set,
        const char* channels;      // how many each of its files has, as they are named,
        const char* order;         // the order they are read in, ".1" and ".2" being those of a stereo file,
        const char* speakers = ""; // and for a surround set whose each is, in JUCE's short names
        std::optional<AmbisonicFormat> bFormat {};
    };
}

TEST_CASE ("The names of a set's files say what each is, and the same names always the same", "[split]")
{
    // Sessions name sets by these words. Add to the list, but never change a line that is in it.
    static const Set sets[] {
        { "Hall {LL,LR,RL,RR}.wav", "1111", "LL|LR|RL|RR" },
        { "Hall {RR,LR,LL,RL}.wav", "1111", "LL|LR|RL|RR" },
        { "Hall_{ll,lr,rl,rr}_48k.wav", "1111", "ll|lr|rl|rr" },
        { "Hall {LtoL,LtoR,RtoL,RtoR}.wav", "1111", "LtoL|LtoR|RtoL|RtoR" },
        { "Hall {L2L,L2R,R2L,R2R}.wav", "1111", "L2L|L2R|R2L|R2R" },
        { "Hall {L-R,L-L,R-R,R-L}.wav", "1111", "L-L|L-R|R-L|R-R" },
        { "Hall {L to L,L to R,R to L,R to R}.wav", "1111", "L to L|L to R|R to L|R to R" },
        { "Hall {LeftLeft,LeftRight,RightLeft,RightRight}.wav", "1111", "LeftLeft|LeftRight|RightLeft|RightRight" },
        { "Hall {Left to Left,Left to Right,Right to Left,Right to Right}.wav", "1111",
          "Left to Left|Left to Right|Right to Left|Right to Right" },

        { "Hall {W,X,Y,Z}.wav", "1111", "W|X|Y|Z", "", AmbisonicFormat::fuMa },
        { "Hall {z,y,x,w}.wav", "1111", "w|x|y|z", "", AmbisonicFormat::fuMa },
        { "Hall FuMa {W,X,Y,Z}.wav", "1111", "W|X|Y|Z", "", AmbisonicFormat::fuMa },
        { "Hall AmbiX {W,X,Y,Z}.wav", "1111", "W|Y|Z|X", "", AmbisonicFormat::ambiX },
        { "Hall {W,X,Y,Z} ambix.wav", "1111", "W|Y|Z|X", "", AmbisonicFormat::ambiX },

        { "Hall {L,R}.wav", "11", "L|R" },
        { "Hall {R,L}.wav", "11", "L|R" },
        { "Hall {L,R}.wav", "22", "L.1|L.2|R.1|R.2" },
        { "Hall {Left,Right}.wav", "11", "Left|Right" },
        { "Hall {LEFT,RIGHT}.wav", "22", "LEFT.1|LEFT.2|RIGHT.1|RIGHT.2" },
        { "Hall {FL,FR}.wav", "11", "FL|FR" },
        { "Hall {RF,LF}.wav", "11", "LF|RF" },
        { "Hall {Front Left,Front Right}.wav", "11", "Front Left|Front Right" },
        { "Hall {left-front,right-front}.wav", "11", "left-front|right-front" },

        { "Hall {1,2}.wav", "11", "1|2" },
        { "Hall {2,1}.wav", "22", "1.1|1.2|2.1|2.2" },
        { "Hall {01,03,02,04}.wav", "1111", "01|02|03|04" },
        { "Hall {0,1,2,3}.wav", "1111", "0|1|2|3" },
        { "Hall AmbiX {1,2,3,4}.wav", "1111", "1|2|3|4", "", AmbisonicFormat::ambiX },
        { "Hall B-format {1,2,3,4}.wav", "1111", "1|2|3|4", "", AmbisonicFormat::fuMa },
        { "Hall {1,10,2,3,4,5,6,7,8,9}.wav", "1111111111", "1|2|3|4|5|6|7|8|9|10" },

        { "Hall {L,R,C}.wav", "111", "L|R|C", "L R C" },
        { "Hall {C,L,R}.wav", "111", "L|R|C", "L R C" },
        { "Hall {L,R,Centre}.wav", "111", "L|R|Centre", "L R C" },
        { "Hall {L,R,Center,Sub}.wav", "1111", "L|R|Center|Sub", "L R C Lfe" },
        { "Hall {L,R,Ls,Rs}.wav", "1111", "L|R|Ls|Rs", "L R Ls Rs" },
        { "Hall {L,R,C,LFE,Ls,Rs}.wav", "111111", "L|R|C|LFE|Ls|Rs", "L R C Lfe Ls Rs" },
        { "Hall {C,L,LFE,Ls,R,Rs}.wav", "111111", "L|R|C|LFE|Ls|Rs", "L R C Lfe Ls Rs" },
        { "Hall {L,R,C,Subwoofer,Left Surround,Right Surround}.wav", "111111", "L|R|C|Subwoofer|Left Surround|Right Surround", "L R C Lfe Ls Rs" },
        { "Hall {L,R,C,LFE,Surround Left,Surround Right}.wav", "111111", "L|R|C|LFE|Surround Left|Surround Right", "L R C Lfe Ls Rs" },
        { "Hall {L,R,C,Ls,Rs,Cs}.wav", "111111", "L|R|C|Ls|Rs|Cs", "L R C Ls Rs Cs" },
        { "Hall {L,R,C,S}.wav", "1111", "L|R|C|S", "L R C Cs" },

        // One pair behind the front is the surround pair, whatever it is called.
        { "Hall {L,R,C,LFE,SL,SR}.wav", "111111", "L|R|C|LFE|SL|SR", "L R C Lfe Ls Rs" },
        { "Hall {FL,FR,FC,LFE,BL,BR}.wav", "111111", "FL|FR|FC|LFE|BL|BR", "L R C Lfe Ls Rs" },
        { "Hall {L,R,Lb,Rb}.wav", "1111", "L|R|Lb|Rb", "L R Ls Rs" },
        { "Hall {LF,RF,LR,RR}.wav", "1111", "LF|RF|LR|RR", "L R Ls Rs" },
        { "Hall {FL,FR,RL,RR}.wav", "1111", "FL|FR|RL|RR", "L R Ls Rs" },
        { "Hall {Front Left,Front Right,Rear Left,Rear Right}.wav", "1111", "Front Left|Front Right|Rear Left|Rear Right", "L R Ls Rs" },
        { "Hall {L,R,Left Side,Right Side}.wav", "1111", "L|R|Left Side|Right Side", "L R Ls Rs" },
        { "Hall {L,R,Back Left,Back Right}.wav", "1111", "L|R|Back Left|Back Right", "L R Ls Rs" },
        { "Hall {L,R,Lrs,Rrs}.wav", "1111", "L|R|Lrs|Rrs", "L R Ls Rs" },

        // Of two, Ls and Rs are whichever the others are not.
        { "Hall {L,R,C,LFE,Lss,Rss,Lsr,Rsr}.wav", "11111111", "L|R|C|LFE|Lss|Rss|Lsr|Rsr", "L R C Lfe Lss Rss Lrs Rrs" },
        { "Hall {L,R,C,LFE,Ls,Rs,Lb,Rb}.wav", "11111111", "L|R|C|LFE|Ls|Rs|Lb|Rb", "L R C Lfe Lss Rss Lrs Rrs" },
        { "Hall {L,R,C,LFE,Ls,Rs,Lss,Rss}.wav", "11111111", "L|R|C|LFE|Lss|Rss|Ls|Rs", "L R C Lfe Lss Rss Lrs Rrs" },
        { "Hall {L,R,C,LFE,SL,SR,BL,BR}.wav", "11111111", "L|R|C|LFE|SL|SR|BL|BR", "L R C Lfe Lss Rss Lrs Rrs" },
        { "Hall {L,R,Lm,Rm,Ls,Rs}.wav", "111111", "L|R|Lm|Rm|Ls|Rs", "L R Lss Rss Lrs Rrs" },

        { "Hall {L,R,C,LFE,Lss,Rss,Lsr,Rsr,Ltf,Rtf,Ltr,Rtr}.wav", "111111111111",
          "L|R|C|LFE|Lss|Rss|Ltf|Rtf|Ltr|Rtr|Lsr|Rsr", "L R C Lfe Lss Rss Tfl Tfr Trl Trr Lrs Rrs" },
        { "Hall {L,R,C,LFE,Ls,Rs,Ltf,Rtf,Ltb,Rtb}.wav", "1111111111",
          "L|R|C|LFE|Ls|Rs|Ltf|Rtf|Ltb|Rtb", "L R C Lfe Ls Rs Tfl Tfr Trl Trr" },
        { "Hall {L,R,C,LFE,Ls,Rs,Ltm,Rtm}.wav", "11111111", "L|R|C|LFE|Ls|Rs|Ltm|Rtm", "L R C Lfe Ls Rs Tsl Tsr" },
        { "Hall {L,R,Lw,Rw,Lc,Rc,Tc}.wav", "1111111", "L|R|Lc|Rc|Tc|Lw|Rw", "L R Lc Rc Tm Wl Wr" },

        // Stereo files of a pair each.
        { "Hall {LR,C,LFE,LsRs}.wav", "2112", "LR.1|LR.2|C|LFE|LsRs.1|LsRs.2", "L R C Lfe Ls Rs" },
        { "Hall {LR,CLFE,LsRs}.wav", "222", "LR.1|LR.2|CLFE.1|CLFE.2|LsRs.1|LsRs.2", "L R C Lfe Ls Rs" },
        { "Hall {L-R,C-Sub,Ls-Rs,Lb-Rb}.wav", "2222", "L-R.1|L-R.2|C-Sub.1|C-Sub.2|Ls-Rs.1|Ls-Rs.2|Lb-Rb.1|Lb-Rb.2", "L R C Lfe Lss Rss Lrs Rrs" },
        { "Hall {Front,Rear}.wav", "22", "Front.1|Front.2|Rear.1|Rear.2", "L R Ls Rs" },
        { "Hall {Surround,Front}.wav", "22", "Front.1|Front.2|Surround.1|Surround.2", "L R Ls Rs" },
        { "Hall {Back,Side,Front}.wav", "222", "Front.1|Front.2|Side.1|Side.2|Back.1|Back.2", "L R Lss Rss Lrs Rrs" },
        { "Hall {Front,C,LFE,Rear}.wav", "2112", "Front.1|Front.2|C|LFE|Rear.1|Rear.2", "L R C Lfe Ls Rs" },
    };

    for (const auto& set : sets)
    {
        INFO (set.name << " with " << set.channels);
        const Folder folder;
        const auto path = folder / set.name;
        const auto files = splitFiles::filesOf (path);
        REQUIRE (files.size() == std::strlen (set.channels));

        // Every channel says which it is.
        const juce::String name (set.name);
        const auto parts = juce::StringArray::fromTokens (name.fromFirstOccurrenceOf ("{", false, false).upToFirstOccurrenceOf ("}", false, false), ",", "");
        juce::StringArray labels;

        for (size_t f = 0; f < files.size(); ++f)
        {
            const auto part = parts[static_cast<int> (f)];
            CHECK (files[f].getFileName() == name.upToFirstOccurrenceOf ("{", false, false) + part + name.fromFirstOccurrenceOf ("}", false, false));
            Sound sound;

            for (int c = 0; c < set.channels[f] - '0'; ++c)
            {
                labels.add (set.channels[f] == '1' ? part : part + "." + juce::String (c + 1));
                sound.emplace_back (size_t { 64 }, static_cast<float> (labels.size()) / 64.0f);
            }

            write (files[f], sound);
        }

        juce::String error;
        const auto opened = splitFiles::open (path, error);
        INFO (error);
        REQUIRE (opened.reader != nullptr);
        REQUIRE (static_cast<int> (opened.reader->numChannels) == labels.size());
        juce::AudioBuffer<float> read (labels.size(), 64);
        REQUIRE (opened.reader->read (&read, 0, 64, 0, true, true));
        juce::StringArray order;

        for (int c = 0; c < labels.size(); ++c)
            order.add (labels[juce::roundToInt (read.getSample (c, 63) * 64.0f) - 1]);

        CHECK (order.joinIntoString ("|") == set.order);
        CHECK (opened.bFormat == set.bFormat);
        SpeakerLayout speakers;

        for (const auto& speaker : juce::StringArray::fromTokens (set.speakers, " ", ""))
            speakers.push_back (channelLayouts::speakerFor (juce::AudioChannelSet::getChannelTypeFromAbbreviation (speaker)).value());

        CHECK ((opened.speakers == speakers));
    }
}

TEST_CASE ("A name in braces that isn't a set's is any other file's", "[split]")
{
    for (const auto* name : { "Hall.wav", "", "{}", "Hall {}.wav", "Hall {L}.wav", "Hall {L,L}.wav", "Hall {L,l}.wav", "Hall {L,Left}.wav",
                              "Hall {L,}.wav", "Hall {,L,R}.wav", "Hall {L,Q}.wav", "Hall {near,far}.wav", "Hall {L;R}.wav", "Hall L,R.wav",
                              "Hall {L,R.wav", "Hall L,R}.wav", "Hall }L,R{.wav", "Hall (L,R).wav",
                              "Hall {LL,LR,RL}.wav", "Hall {LL,RR}.wav", "Hall {W,X,Y}.wav", "Hall {W,X,Y,C}.wav",
                              "Hall {C,LFE}.wav", "Hall {Ls,Rs}.wav", "Hall {L,R,Ls}.wav", "Hall {L,C}.wav", "Hall {Rear,Side}.wav", "Hall {LR,L}.wav",
                              "Hall {L,R,LsRs,Ls,Rs}.wav", "Hall {Front,L,R}.wav",
                              "Hall {2,3}.wav", "Hall {1,3}.wav", "Hall {1,1}.wav", "Hall {1,01}.wav", "Hall {-1,0}.wav", "Hall {1,2,L}.wav", "Hall {00001,2}.wav",
                              "Hall {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17}.wav",
                              ".{L,R}.wav", "~{L,R}.wav", "~me/{L,R}.wav" })
    {
        INFO (name);
        CHECK (splitFiles::namesOf (name).isEmpty());
        CHECK (splitFiles::inWords (name) == name);
    }

    // As many as there can be, and names that are more than a set's.
    CHECK (splitFiles::namesOf ("Hall {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16}.wav").size() == 16);
    CHECK (splitFiles::namesOf ("{old} Hall {L,R} {near}.wav") == juce::StringArray { "{old} Hall L {near}.wav", "{old} Hall R {near}.wav" });
    CHECK (splitFiles::namesOf ("Hall {L,R} {1,2}.wav") == juce::StringArray { "Hall {L,R} 1.wav", "Hall {L,R} 2.wav" });
    CHECK (splitFiles::namesOf ("Hall {{L,R}}.wav") == juce::StringArray { "Hall {L}.wav", "Hall {R}.wav" });
    CHECK (splitFiles::namesOf ("Hall, big {L,R}.wav") == juce::StringArray { "Hall, big L.wav", "Hall, big R.wav" });
    CHECK (splitFiles::namesOf ("{L,R}") == juce::StringArray { "L", "R" });

    // However long it is, or made to take long.
    const auto started = juce::Time::getMillisecondCounterHiRes();
    CHECK (splitFiles::namesOf (juce::String::repeatedString ("{L,R", 200000)).isEmpty());
    CHECK (splitFiles::namesOf (juce::String::repeatedString ("{", 1000) + "}").isEmpty());
    CHECK (splitFiles::namesOf (juce::String::repeatedString ("a", 1025) + "{L,R}").isEmpty());
    CHECK (juce::Time::getMillisecondCounterHiRes() - started < 5000.0);
}

TEST_CASE ("A set goes by the name its files share", "[split]")
{
    const Folder folder;

    const auto check = [&folder] (const char* set, const char* name, const char* label, const char* words)
    {
        INFO (set);
        CHECK (splitFiles::nameOf (folder / set) == name);
        CHECK (splitFiles::labelOf (folder / set) == label);
        CHECK (splitFiles::inWords (set) == words);
    };

    check ("Hall.wav", "Hall", "Hall.wav", "Hall.wav");
    check ("Hall {L,R}.wav", "Hall", "Hall L+R.wav", "Hall L.wav and Hall R.wav");
    check ("Hall_{L,R}_48k.wav", "Hall_48k", "Hall_L+R_48k.wav", "Hall_L_48k.wav and Hall_R_48k.wav");
    check ("Hall-{Left,Right}.wav", "Hall", "Hall-Left+Right.wav", "Hall-Left.wav and Hall-Right.wav");
    check ("Hall{L,R}2.wav", "Hall2", "HallL+R2.wav", "HallL2.wav and HallR2.wav");
    check ("Hall ({L,R}).wav", "Hall", "Hall (L+R).wav", "Hall (L).wav and Hall (R).wav");
    check ("Hall [{L,R}] close.wav", "Hall close", "Hall [L+R] close.wav", "Hall [L] close.wav and Hall [R] close.wav");
    check ("{L,R} Hall.wav", "Hall", "L+R Hall.wav", "L Hall.wav and R Hall.wav");
    check ("Hall {L,R,C}.wav", "Hall", "Hall L+R+C.wav", "Hall L.wav, Hall R.wav and Hall C.wav");
    check ("Hall {W,X,Y,Z}.wav", "Hall", "Hall W+X+Y+Z.wav", "Hall W.wav, Hall X.wav and 2 more");

    // Nothing but what tells the files apart: their folder's name.
    CHECK (splitFiles::stemOf ("{L,R}.wav").isEmpty());
    CHECK (splitFiles::nameOf (folder / "{L,R}.wav") == folder.root.getFileName());

    SECTION ("a set of another name is a set of the same kind")
    {
        CHECK (splitFiles::renamed ("Hall_{L,R}_48k.wav", "Mine") == "Mine {L,R}.wav");
        CHECK (splitFiles::renamed ("Hall {RR,RL,LR,LL}.aif", "Mine") == "Mine {RR,RL,LR,LL}.aif");
        CHECK (splitFiles::renamed ("Hall {L,R}.wav", "Mine {1,2}") == "Mine {1,2} {L,R}.wav");
        CHECK (splitFiles::renamed ("Hall.wav", "Mine") == "Mine.wav");
        CHECK (splitFiles::renamed ("Hall", "Mine") == "Mine");
        CHECK (splitFiles::renamed ("Hall {L,R}.wav", "~mine").isEmpty());
        CHECK (splitFiles::renamed ("Hall {L,R}.wav", juce::String::repeatedString ("a", 2000)).isEmpty());
    }

    SECTION ("a file that has such a name is a file")
    {
        const auto file = folder / "Hall {L,R}.wav";
        write (file, room (1));
        CHECK (splitFiles::filesAt (file) == std::vector<juce::File> { file });
        CHECK (splitFiles::nameOf (file) == "Hall {L,R}");
        CHECK (splitFiles::labelOf (file) == "Hall {L,R}.wav");
        CHECK (splitFiles::bytesOf (file) == file.getSize());
        CHECK (movedFiles::isFile (file));
        CHECK (read (file)->channels == 1);
    }

    SECTION ("its files are missing one by one")
    {
        const auto set = folder / "Hall {L,R}.wav";
        CHECK (splitFiles::missingInWords (set) == "Hall L.wav and Hall R.wav");
        CHECK (splitFiles::bytesOf (set) == 0);
        CHECK_FALSE (movedFiles::isFile (set));
        CHECK (errorOf (set) == "Drenched can't find Hall L.wav and Hall R.wav.");

        REQUIRE ((folder / "Hall L.wav").replaceWithText ("12345"));
        CHECK (splitFiles::missingInWords (set) == "Hall R.wav");
        CHECK_FALSE (movedFiles::isFile (set));
        CHECK (errorOf (set) == "Drenched can't find Hall R.wav.");

        REQUIRE ((folder / "Hall R.wav").replaceWithText ("123"));
        CHECK (splitFiles::bytesOf (set) == 8);
        CHECK (movedFiles::isFile (set));
        CHECK (movedFiles::isFile (set, 8));
        CHECK_FALSE (movedFiles::isFile (set, 5));
        CHECK (errorOf (set) == "Hall L.wav isn't an audio file Drenched can read. Use WAV, AIFF, FLAC or SOFA.");
    }

    SECTION ("names from anyone are cut to what a file can have")
    {
        const auto longName = juce::String::repeatedString ("a", 300);
        CHECK (splitFiles::clipped ("Hall.wav") == "Hall.wav");
        CHECK (splitFiles::clipped (longName + ".wav") == longName.substring (0, 255));
        CHECK (splitFiles::clipped (longName + "{L,R}.wav") == longName + "{L,R}.wav");
        CHECK (splitFiles::clipped (juce::String::repeatedString (longName, 4) + "{L,R}.wav") == longName.substring (0, 255));
    }
}

TEST_CASE ("Files chosen together are one impulse response, or it is said why not", "[split]")
{
    const Folder folder;

    // As they are chosen, and in the opposite order.
    const auto pathOf = [&folder] (const juce::StringArray& names, juce::String& problem)
    {
        auto files = folder.all (names);
        const auto path = splitFiles::pathFor (files, problem);
        std::reverse (files.begin(), files.end());
        juce::String other;
        CHECK (splitFiles::pathFor (files, other) == path);
        CHECK (problem.isEmpty() == other.isEmpty());
        return path;
    };

    const auto set = [&] (const juce::StringArray& names, const char* pathInUtf8)
    {
        const auto path = juce::String::fromUTF8 (pathInUtf8);
        INFO (names.joinIntoString (" | "));
        juce::String problem;
        CHECK (pathOf (names, problem).getFileName() == path);
        CHECK (problem.isEmpty());

        // Which names the same files again.
        auto again = splitFiles::namesOf (path);
        auto given = names;
        again.sort (false);
        given.sort (false);
        CHECK (again == given);
    };

    set ({ "Hall R.wav", "Hall L.wav" }, "Hall {L,R}.wav");
    set ({ "Hall-L.wav", "Hall-R.wav" }, "Hall-{L,R}.wav");
    set ({ "HallL.wav", "HallR.wav" }, "Hall{L,R}.wav");
    set ({ "L.wav", "R.wav" }, "{L,R}.wav");
    set ({ "L Hall.wav", "R Hall.wav" }, "{L,R} Hall.wav");
    set ({ "Hall Left.aiff", "Hall Right.aiff" }, "Hall {Left,Right}.aiff");
    set ({ "Hall FL.wav", "Hall FR.wav" }, "Hall {FL,FR}.wav");
    set ({ "Hall_L_48k.wav", "Hall_R_48k.wav" }, "Hall_{L,R}_48k.wav");
    set ({ "Hall 1 L.wav", "Hall 1 R.wav" }, "Hall 1 {L,R}.wav");
    set ({ "Hall L2.wav", "Hall R2.wav" }, "Hall {L,R}2.wav");
    set ({ "Hall (L).wav", "Hall (R).wav" }, "Hall ({L,R}).wav");
    set ({ "Hall.L.wav", "Hall.R.wav" }, "Hall.{L,R}.wav");
    set ({ "Hall {old} L.wav", "Hall {old} R.wav" }, "Hall {old} {L,R}.wav");
    set ({ "Hall, big L.wav", "Hall, big R.wav" }, "Hall, big {L,R}.wav");
    set ({ juce::String::fromUTF8 ("K\xc3\xb6ln L.wav"), juce::String::fromUTF8 ("K\xc3\xb6ln R.wav") }, "K\xc3\xb6ln {L,R}.wav");
    set ({ "Hall LL.wav", "Hall LR.wav", "Hall RL.wav", "Hall RR.wav" }, "Hall {LL,LR,RL,RR}.wav");
    set ({ "Hall RtoR.wav", "Hall LtoL.wav", "Hall RtoL.wav", "Hall LtoR.wav" }, "Hall {LtoL,LtoR,RtoL,RtoR}.wav");
    set ({ "Hall L to L.wav", "Hall L to R.wav", "Hall R to L.wav", "Hall R to R.wav" }, "Hall {L to L,L to R,R to L,R to R}.wav");
    set ({ "Hall X.wav", "Hall W.wav", "Hall Z.wav", "Hall Y.wav" }, "Hall {W,X,Y,Z}.wav");
    set ({ "Hall C.wav", "Hall L.wav", "Hall LFE.wav", "Hall Ls.wav", "Hall R.wav", "Hall Rs.wav" }, "Hall {L,R,C,LFE,Ls,Rs}.wav");
    set ({ "Hall Front.wav", "Hall Rear.wav" }, "Hall {Front,Rear}.wav");
    set ({ "Hall Front Left.wav", "Hall Front Right.wav", "Hall Rear Left.wav", "Hall Rear Right.wav" },
         "Hall {Front Left,Front Right,Rear Left,Rear Right}.wav");
    set ({ "Hall 1.wav", "Hall 2.wav" }, "Hall {1,2}.wav");
    set ({ "Hall.0.wav", "Hall.1.wav", "Hall.2.wav", "Hall.3.wav" }, "Hall.{0,1,2,3}.wav");
    set ({ "Hall 09.wav", "Hall 10.wav", "Hall 01.wav", "Hall 02.wav", "Hall 03.wav", "Hall 04.wav", "Hall 05.wav", "Hall 06.wav", "Hall 07.wav", "Hall 08.wav" },
         "Hall {01,02,03,04,05,06,07,08,09,10}.wav");

    const auto refused = [&] (const juce::StringArray& names, const char* why)
    {
        INFO (names.joinIntoString (" | "));
        juce::String problem;
        CHECK (splitFiles::pathFor (folder.all (names), problem) == juce::File());
        CHECK (problem == why);
        juce::String other;
        CHECK (pathOf (names, other) == juce::File());
    };

    const auto* unclear = "Drenched can't tell from their names which channel each file is. Name them alike but for the channel, such as Hall L and Hall R.";
    const auto* numbers = "The numbers in their names have to run from 1 without a gap, one for each channel.";
    refused ({ "Hall.wav", "Plate.wav" }, unclear);
    refused ({ "Hall.wav", "Hall R.wav" }, unclear);
    refused ({ "Hall near.wav", "Hall far.wav" }, unclear);
    refused ({ "Hall 1 L.wav", "Hall 2 R.wav" }, unclear);
    refused ({ "HALLL.wav", "HALLR.wav" }, unclear);
    refused ({ "Hall L {1,2}.wav", "Hall R {1,2}.wav" }, unclear); // which would name others
    refused ({ "Hall 1.wav", "Hall 3.wav" }, numbers);
    refused ({ "Hall 10.wav", "Hall 11.wav" }, numbers);
    refused ({ "Hall LL.wav", "Hall RR.wav" }, "True stereo in separate files takes four, LL, LR, RL and RR. LR and RL aren't here.");
    refused ({ "Hall LL.wav", "Hall LR.wav", "Hall RL.wav" }, "True stereo in separate files takes four, LL, LR, RL and RR. RR isn't here.");
    refused ({ "Hall W.wav", "Hall X.wav", "Hall Y.wav" }, "B-format in separate files takes four, W, X, Y and Z. Z isn't here.");
    refused ({ "Hall L.wav", "Hall Left.wav" }, "Hall L.wav and Hall Left.wav are for the same speaker.");
    refused ({ "Hall Ls.wav", "Hall Rs.wav" }, "The files for the left and right have to be among them.");
    refused ({ "Hall L.wav", "Hall C.wav" }, "There is no file for the right to go with Hall L.wav.");
    refused ({ "Hall L.wav", "Hall R.wav", "Hall Rs.wav" }, "There is no file for the left to go with Hall Rs.wav.");
    refused ({ "Hall L.wav", "Hall R.aif" }, "The names of one impulse response's files have to end alike. Hall L.wav and Hall R.aif don't.");
    refused ({ "Hall L.sofa", "Hall R.sofa" }, "A SOFA file has every channel in it already. Load Hall L.sofa on its own.");
    refused ({ "Near/Hall L.wav", "Far/Hall R.wav" }, "The files of one impulse response have to be in the same folder.");
    juce::StringArray many;

    for (int n = 1; n <= 17; ++n)
        many.add ("Hall " + juce::String (n) + ".wav");

    refused (many, "One impulse response can have up to 16 files, and that is 17.");

    // JUCE would look for a name that begins like these in somebody's home folder.
    const auto exactly = [&folder] (const char* name) { return juce::File (folder.root.getFullPathName() + juce::File::getSeparatorString() + name); };
    juce::String why;
    CHECK (splitFiles::pathFor ({ exactly ("~L.wav"), exactly ("~R.wav") }, why) == juce::File());
    CHECK (why == unclear);

    // One is itself, whatever it is called.
    juce::String problem ("before");
    CHECK (splitFiles::pathFor ({ folder / "Hall L.wav" }, problem) == folder / "Hall L.wav");
    CHECK (problem.isEmpty());
    CHECK (splitFiles::pathFor ({}, problem) == juce::File());
}

TEST_CASE ("Only files that clearly belong together are put together in a list", "[split]")
{
    const Folder folder;

    const auto gathered = [&folder] (const juce::StringArray& names)
    {
        INFO (names.joinIntoString (" | "));
        const auto together = splitFiles::gather (folder.all (names));

        const auto inFolder = [&folder] (const juce::File& file) { return file.getRelativePathFrom (folder.root).replaceCharacter ('\\', '/'); };

        // Each is in it once, on its own or in a set.
        juce::StringArray listed, again;

        for (const auto& path : together)
        {
            listed.add (inFolder (path));

            for (const auto& file : splitFiles::filesAt (path))
                again.add (inFolder (file));
        }

        auto given = names;
        again.sort (false);
        given.sort (false);
        CHECK (again == given);
        return listed;
    };

    const auto apart = [&] (const juce::StringArray& names) { CHECK (gathered (names) == names); };

    CHECK (gathered ({ "Hall L.wav", "Hall R.wav", "Plate.wav" }) == juce::StringArray { "Hall {L,R}.wav", "Plate.wav" });
    CHECK (gathered ({ "Aisle.wav", "R Hall.wav", "Barn.wav", "L Hall.wav" }) == juce::StringArray { "Aisle.wav", "{L,R} Hall.wav", "Barn.wav" });
    CHECK (gathered ({ "Hall L 1.wav", "Hall L 2.wav", "Hall R 1.wav", "Hall R 2.wav" }) == juce::StringArray { "Hall {L,R} 1.wav", "Hall {L,R} 2.wav" });
    CHECK (gathered ({ "Hall LL.wav", "Hall LR.wav", "Hall RL.wav", "Hall RR.wav" }) == juce::StringArray { "Hall {LL,LR,RL,RR}.wav" });
    CHECK (gathered ({ "Hall L to L.wav", "Hall L to R.wav", "Hall R to L.wav", "Hall R to R.wav" }) == juce::StringArray { "Hall {L to L,L to R,R to L,R to R}.wav" });
    CHECK (gathered ({ "Hall W.wav", "Hall X.wav", "Hall Y.wav", "Hall Z.wav" }) == juce::StringArray { "Hall {W,X,Y,Z}.wav" });
    CHECK (gathered ({ "Near/Hall L.wav", "Far/Hall L.wav", "Near/Hall R.wav", "Far/Hall R.wav" }) == juce::StringArray { "Near/Hall {L,R}.wav", "Far/Hall {L,R}.wav" });

    apart ({ "Hall L.wav" });
    apart ({ "Hall L.wav", "Hall R.aif" });
    apart ({ "Hall L.wav", "Barn R.wav" });
    apart ({ "Near/Hall L.wav", "Far/Hall R.wav" });
    apart ({ "Hall L.sofa", "Hall R.sofa" });
    apart ({ "Church Front.wav", "Church Rear.wav" });                       // two places in it, for all anyone knows
    apart ({ "Hall 1.wav", "Hall 2.wav" });                                  // two takes
    apart ({ "Hall A.wav", "Hall L.wav", "Hall R.wav" });                    // an alphabet
    apart ({ "Hall K.wav", "Hall W.wav", "Hall X.wav", "Hall Y.wav", "Hall Z.wav" });
    apart ({ "Hall W.wav", "Hall X.wav", "Hall Y.wav" });
    apart ({ "Hall LL.wav", "Hall LR.wav", "Hall RL.wav" });
    apart ({ "Small.wav", "Smarl.wav" });
    apart ({});

    SECTION ("surround, a microphone in each file")
    {
        const juce::StringArray names { "Hall C.wav", "Hall L.wav", "Hall LFE.wav", "Hall Ls.wav", "Hall R.wav", "Hall Rs.wav" };

        // Not on the word of their names alone.
        CHECK (gathered (names) == juce::StringArray { "Hall C.wav", "Hall {L,R}.wav", "Hall LFE.wav", "Hall Ls.wav", "Hall Rs.wav" });

        for (const auto& name : names)
            write (folder / name, room (1, 64));

        CHECK (gathered (names) == juce::StringArray { "Hall {L,R,C,LFE,Ls,Rs}.wav" });

        // Less a centre surround without its fellow, or a microphone somewhere else.
        auto more = names;
        more.add ("Hall Ltf.wav");
        CHECK (gathered (more) == juce::StringArray { "Hall {L,R,C,LFE,Ls,Rs}.wav", "Hall Ltf.wav" });
    }

    SECTION ("or a stereo recording from each of a few places")
    {
        const juce::StringArray names { "Hall C.wav", "Hall L.wav", "Hall R.wav" };

        for (const auto& name : names)
            write (folder / name, room (2, 64));

        CHECK (gathered (names) == juce::StringArray { "Hall C.wav", "Hall {L,R}.wav" });
    }

    SECTION ("or a stereo file for each pair")
    {
        const juce::StringArray names { "Hall C.wav", "Hall LFE.wav", "Hall LR.wav", "Hall LsRs.wav" };

        for (const auto& name : names)
            write (folder / name, room (name.contains ("R") ? 2 : 1, 64));

        CHECK (gathered (names) == juce::StringArray { "Hall {LR,C,LFE,LsRs}.wav" });
    }
}

TEST_CASE ("A file opened without the others of its set says which they are", "[split]")
{
    const Folder folder;

    for (const auto* name : { "Hall L.wav", "Hall R.wav", "Hall.wav", "Barn L.wav", "Barn far LL.wav", "Barn far LR.wav", "Barn far RL.wav",
                              "Barn far RR.wav", "Church 1.wav", "Church 2.wav", "Loft L.wav", "Loft R.aif", "._Barn R.wav" })
        write (folder / name, room (1, 64));

    const auto others = [&folder] (const char* name) { return splitFiles::othersOf (folder / name).joinIntoString (" | "); };

    CHECK (others ("Hall L.wav") == "Hall R.wav");
    CHECK (others ("Hall R.wav") == "Hall L.wav");
    CHECK (others ("Barn far RL.wav") == "Barn far LL.wav | Barn far LR.wav | Barn far RR.wav");

    for (const auto* whole : { "Hall.wav", "Barn L.wav", "Church 1.wav", "Loft L.wav", "Hall {L,R}.wav", "Not there L.wav" })
    {
        INFO (whole);
        CHECK (others (whole).isEmpty());
    }
}

TEST_CASE ("A set plays exactly as one file with all of its channels does", "[split]")
{
    const Folder folder;
    const auto sound = room (8);

    // One file for each channel, or for each two.
    const auto split = [&] (const char* path, const std::vector<size_t>& channels, size_t each = 1)
    {
        const auto files = splitFiles::filesOf (folder / path);
        REQUIRE (files.size() * each == channels.size());

        for (size_t f = 0; f < files.size(); ++f)
        {
            Sound part;

            for (size_t c = 0; c < each; ++c)
                part.push_back (sound[channels[f * each + c]]);

            write (files[f], part);
        }

        return read (folder / path);
    };

    const auto whole = [&] (const char* name, const std::vector<size_t>& channels, const juce::AudioChannelSet& layout = {})
    {
        Sound all;

        for (const auto c : channels)
            all.push_back (sound[c]);

        write (folder / name, all, 48000.0, layout);
        return read (folder / name);
    };

    SECTION ("stereo")
    {
        const auto set = split ("Hall {R,L}.wav", { 1, 0 });
        checkSame (*set, *whole ("Whole.wav", { 0, 1 }));
        CHECK (set->name == "Hall");
    }

    SECTION ("stereo in other formats")
    {
        checkSame (*split ("Hall {L,R}.flac", { 0, 1 }), *whole ("Whole.wav", { 0, 1 }));
        checkSame (*split ("Hall {L,R}.aiff", { 0, 1 }), *whole ("Whole.wav", { 0, 1 }));
    }

    SECTION ("true stereo")
    {
        const auto file = whole ("Whole.wav", { 0, 1, 2, 3 });
        CHECK_FALSE (file->isSurround());
        checkSame (*split ("Hall {LR,LL,RR,RL}.wav", { 1, 0, 3, 2 }), *file);
        checkSame (*split ("Barn {1,2,3,4}.wav", { 0, 1, 2, 3 }), *file);
        checkSame (*split ("Nave {L,R}.wav", { 0, 1, 2, 3 }, 2), *file);
        checkSame (*split ("Aisle {1,2}.wav", { 0, 1, 2, 3 }, 2), *file);
    }

    SECTION ("B-format")
    {
        checkSame (*split ("Hall {W,X,Y,Z}.wav", { 0, 1, 2, 3 }), *whole ("Whole B-format.wav", { 0, 1, 2, 3 }));
        const auto ambiX = split ("Hall AmbiX {W,X,Y,Z}.wav", { 0, 1, 2, 3 });
        CHECK (ambiX->ambisonic);
        checkSame (*ambiX, *whole ("Whole AmbiX.wav", { 0, 2, 3, 1 }));
        checkSame (*split ("Barn AmbiX {1,2,3,4}.wav", { 0, 2, 3, 1 }), *ambiX);
    }

    SECTION ("surround")
    {
        const auto file = whole ("Whole.wav", { 0, 1, 2, 3, 4, 5 }, juce::AudioChannelSet::create5point1());
        CHECK (file->isSurround());
        checkSame (*split ("Hall {C,L,LFE,Ls,R,Rs}.wav", { 2, 0, 3, 4, 1, 5 }), *file);
        checkSame (*split ("Barn {LR,CLFE,LsRs}.wav", { 0, 1, 2, 3, 4, 5 }, 2), *file);
        checkSame (*split ("Nave {1,2,3,4,5,6}.wav", { 0, 1, 2, 3, 4, 5 }), *file);
    }

    SECTION ("surround with two pairs behind, each at its own speaker")
    {
        // A file's channels can't be in the order a set's are read in, but are the same.
        const auto file = whole ("Whole.wav", { 0, 1, 2, 3, 4, 5, 6, 7 }); // L R C LFE, back, side
        const auto set = split ("Hall {L,R,C,LFE,Lb,Rb,Lss,Rss}.wav", { 0, 1, 2, 3, 4, 5, 6, 7 });
        REQUIRE (file->layout.size() == 8);
        REQUIRE (set->layout.size() == 8);

        for (size_t c = 0; c < file->layout.size(); ++c)
        {
            const auto there = std::find (set->layout.begin(), set->layout.end(), file->layout[c]);
            REQUIRE (there != set->layout.end());
            CHECK ((set->speakers[static_cast<size_t> (there - set->layout.begin())] == file->speakers[c]));
        }
    }

    SECTION ("four microphones that aren't true stereo")
    {
        const auto set = split ("Hall {L,R,Ls,Rs}.wav", { 0, 1, 2, 3 });
        CHECK (set->isSurround());
        CHECK (channelLayouts::nameOf (set->layout) == "4.0");
        CHECK (set->speakers.size() == 4);
    }

    SECTION ("files of other lengths, silent after their end")
    {
        auto half = sound[1];
        half.resize (half.size() / 2);
        write (folder / "Hall L.wav", { sound[0] });
        write (folder / "Hall R.wav", { half });
        half.resize (sound[0].size(), 0.0f);
        write (folder / "Whole.wav", { sound[0], half });
        checkSame (*read (folder / "Hall {L,R}.wav"), *read (folder / "Whole.wav"));

        // Read in pieces too, over the end of the shorter, and by a caller who wants some of it.
        juce::String error;
        const auto opened = splitFiles::open (folder / "Hall {L,R}.wav", error);
        REQUIRE (opened.reader != nullptr);
        CHECK (opened.reader->lengthInSamples == static_cast<juce::int64> (sound[0].size()));
        const auto start = static_cast<juce::int64> (sound[0].size() / 2 - 10);
        juce::AudioBuffer<float> piece (2, 20);
        piece.applyGain (0.0f);
        REQUIRE (opened.reader->read (&piece, 0, 20, start, true, true));

        for (int n = 0; n < 20; ++n)
        {
            CHECK (std::abs (piece.getSample (0, n) - sound[0][static_cast<size_t> (start + n)]) < 1.0e-6f);
            CHECK (std::abs (piece.getSample (1, n) - half[static_cast<size_t> (start + n)]) < 1.0e-6f);
        }

        float right[20];
        std::fill (std::begin (right), std::end (right), 9.0f);
        float* const wanted[] { nullptr, right };
        REQUIRE (opened.reader->read (wanted, 2, start, 20));
        CHECK (std::equal (std::begin (right), std::end (right), piece.getReadPointer (1)));
    }
}

TEST_CASE ("A left and a right that are each a whole recording are the room from a source on each side", "[split][truesurround]")
{
    using T = juce::AudioChannelSet;
    const Folder folder;

    struct Pair
    {
        const char* name;       // of the set
        size_t microphones;     // in each file
        T layout;               // that the files have
        const char* speakers;   // what they are for,
        std::optional<AmbisonicFormat> bFormat {}; // or in which directions
    };

    for (const auto& pair : { Pair { "Trio {L,R}.wav", 3, {}, "3.0" },
                              Pair { "Quad {Left,Right}.wav", 4, {}, "4.0" },
                              Pair { "Five {L,R}.flac", 5, {}, "5.0" },
                              Pair { "Hall {FR,FL}.wav", 6, T::create5point1(), "5.1" },
                              Pair { "Barn {L,R}.wav", 12, {}, "7.1.4" },
                              Pair { "Nave AmbiX {L,R}.wav", 4, {}, "", AmbisonicFormat::ambiX },
                              Pair { "Nave B-format {L,R}.wav", 4, {}, "", AmbisonicFormat::fuMa },
                              Pair { "Aisle {L,R}.amb", 4, {}, "", AmbisonicFormat::fuMa },
                              Pair { "Crypt AmbiX {L,R}.wav", 9, {}, "", AmbisonicFormat::ambiX } })
    {
        INFO (pair.name);
        const auto path = folder / pair.name;
        writePair (path, room (2 * pair.microphones, 12000), pair.layout);
        juce::String error;
        const auto opened = splitFiles::open (path, error);
        CHECK (error.isEmpty());
        REQUIRE (opened.reader != nullptr);
        CHECK (opened.sources == 2);
        CHECK (opened.bFormat == pair.bFormat);
        CHECK (channelLayouts::nameOf (opened.speakers) == (pair.bFormat.has_value() ? "0.0" : pair.speakers));

        // The left source first, whichever is named first.
        auto files = splitFiles::filesOf (path);

        if (path.getFileName().contains ("FR,"))
            std::swap (files[0], files[1]);

        const auto all = soundOf (files);
        REQUIRE (all.size() == 2 * pair.microphones);
        const auto set = read (path);
        CHECK (set->isTrueSurround());
        CHECK (set->channels == static_cast<int> (all.size()));
        checkSame (*set, pair.bFormat.has_value() ? *prepareAmbisonicResponse (all, 48000.0, "", *pair.bFormat, 2)
                                                  : *prepareRecordedResponse (all, 48000.0, "", opened.speakers));

        // Either file on its own is the recording it was: one source, or true stereo.
        for (const auto& file : files)
        {
            const auto alone = read (file);
            CHECK (alone->channels == static_cast<int> (pair.microphones));
            CHECK_FALSE (alone->isTrueSurround());
            CHECK (splitFiles::open (file, error).sources == 1);
        }
    }

    SECTION ("told by the files' details as well as their names")
    {
        const auto sound = room (8, 12000);

        for (const auto format : { AmbisonicFormat::ambiX, AmbisonicFormat::ambiXN3D, AmbisonicFormat::fuMa })
        {
            const auto path = folder / "Stage {L,R}.wav";
            const auto files = splitFiles::filesOf (path);
            REQUIRE (wholeFile::write (files[0], DrenchedProcessor::waveFile (Sound (sound.begin(), sound.begin() + 4), 48000.0, {}, format)));
            REQUIRE (wholeFile::write (files[1], DrenchedProcessor::waveFile (Sound (sound.begin() + 4, sound.end()), 48000.0, {}, format)));
            juce::String error;
            const auto opened = splitFiles::open (path, error);
            CHECK (opened.bFormat == format);
            CHECK (opened.sources == 2);
        }
    }

    SECTION ("a left and a right in the list are still one row, whatever each has")
    {
        writePair (folder / "Vault {L,R}.wav", room (12, 64));
        const auto listed = splitFiles::gather (folder.all ({ "Vault L.wav", "Vault R.wav" }));
        REQUIRE (listed.size() == 1);
        CHECK (listed[0] == folder / "Vault {L,R}.wav");
    }
}

TEST_CASE ("Each side of the sound plays as every microphone heard the source on that side", "[split][truesurround][plugin][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    using T = juce::AudioChannelSet;
    const Folder folder;

    for (const auto& [name, output] : { std::pair { "Hall {L,R}.wav", T::create5point1() }, std::pair { "Nave AmbiX {L,R}.wav", T::ambisonic (1) } })
    {
        INFO (name);
        const auto path = folder / name;
        const auto channels = static_cast<size_t> (output.size());
        writePair (path, room (2 * channels, 12000));

        testing::Plugin plugin;
        auto& p = *plugin;
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (T::stereo());
        layout.inputBuses.add (T::disabled());
        layout.outputBuses.add (output);

        while (layout.outputBuses.size() < p.getBusCount (false))
            layout.outputBuses.add (T::disabled());

        REQUIRE (p.setBusesLayout (layout));
        p.prepareToPlay (48000.0, 512);

        const auto files = splitFiles::filesOf (path);
        p.loadChosenFilesAsync ({ files[1], files[0] }, false);
        const auto called = splitFiles::nameOf (path);
        REQUIRE (testing::pumpUntil ([&] { const auto recording = p.playingRecording(); return recording != nullptr && juce::String (recording->name) == called; }, 30000));

        const auto info = p.impulseResponseInfo();
        CHECK (static_cast<bool> (info["trueSurround"]));
        CHECK (static_cast<int> (info["ch"]) == static_cast<int> (2 * channels));
        CHECK (info["layout"].toString() == (output == T::create5point1() ? "5.1" : ""));
        CHECK (static_cast<bool> (info["bformat"]) == (output.getAmbisonicOrder() == 1));

        // The room alone, at once and unfiltered.
        for (const auto& [id, value] : { std::pair { ParamIDs::mix, 100.0f }, std::pair { ParamIDs::predelay, 0.0f },
                                         std::pair { ParamIDs::wetLowCut, 20.0f }, std::pair { ParamIDs::wetHighCut, 20000.0f } })
        {
            auto* const parameter = p.getState().getParameter (id);
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        }

        testing::pumpFor (200);
        REQUIRE (testing::builderIdle (p));

        juce::AudioBuffer<float> buffer (static_cast<int> (std::max<size_t> (2, channels)), 512);
        juce::MidiBuffer midi;

        const auto play = [&] (std::optional<int> input, int samples)
        {
            Sound out (channels);

            for (int start = 0; start < samples; start += 512)
            {
                buffer.clear();

                if (start == 0 && input.has_value())
                    buffer.setSample (*input, 0, 1.0f);

                p.processBlock (buffer, midi);

                for (size_t c = 0; c < channels; ++c)
                    out[c].insert (out[c].end(), buffer.getReadPointer (static_cast<int> (c)), buffer.getReadPointer (static_cast<int> (c)) + 512);
            }

            return out;
        };

        play ({}, 48000); // the room moves in
        const auto recording = p.playingRecording();
        REQUIRE (recording->speakers.size() == 2 * channels);

        // How alike what is heard is to a channel of the recording, 1 being the same but for the level.
        const auto alike = [&] (const std::vector<float>& heard, size_t channel)
        {
            const auto& was = recording->speakers[channel];
            const auto latency = static_cast<size_t> (p.getLatencySamples());
            double best = 0.0, energy = 0.0;

            for (const auto x : was)
                energy += static_cast<double> (x) * x;

            // The silence before the direct sound isn't played.
            for (size_t lead = 0; lead <= 48; ++lead)
            {
                double both = 0.0, played = 0.0;

                for (size_t n = lead; n < was.size() && n - lead + latency < heard.size(); ++n)
                {
                    const auto x = static_cast<double> (heard[n - lead + latency]);
                    both += x * was[n];
                    played += x * x;
                }

                best = std::max (best, played > 0.0 ? both / std::sqrt (energy * played) : 0.0);
            }

            return best;
        };

        for (int input = 0; input < 2; ++input)
        {
            const auto heard = play (input, 48000);

            for (size_t c = 0; c < channels; ++c)
            {
                INFO ("input " << input << ", channel " << c);
                const auto source = static_cast<size_t> (input) * channels;

                if (output.getTypeOfChannel (static_cast<int> (c)) == T::LFE) // plays no reverberation
                    continue;

                CHECK (alike (heard[c], source + c) > 0.9);
                CHECK (alike (heard[c], (channels - source) + c) < 0.2);
            }
        }

        p.releaseResources();
    }
}

TEST_CASE ("A set whose files don't fit together says which doesn't", "[split]")
{
    const Folder folder;
    write (folder / "Hall L.wav", room (1));

    SECTION ("another sample rate")
    {
        write (folder / "Hall R.wav", room (1), 44100.0);
        CHECK (errorOf (folder / "Hall {L,R}.wav") == "Hall L.wav is at 48000 Hz and Hall R.wav is at 44100 Hz. "
                                                      "The files of one impulse response have to be at the same sample rate.");
    }

    SECTION ("another number of channels")
    {
        write (folder / "Hall R.wav", room (2));
        CHECK (errorOf (folder / "Hall {R,L}.wav") == "Hall L.wav has 1 channel and Hall R.wav has 2 channels, so they don't belong together.");
    }

    SECTION ("more channels than its name says")
    {
        for (const auto* name : { "Hall LL.wav", "Hall LR.wav", "Hall RL.wav", "Hall RR.wav" })
            write (folder / name, room (juce::String (name).contains ("RL") ? 2 : 1));

        CHECK (errorOf (folder / "Hall {LL,LR,RL,RR}.wav") == "Hall RL.wav has 2 channels. By its name it should have one.");

        write (folder / "Barn LR.wav", room (2));
        write (folder / "Barn LsRs.wav", room (1));
        CHECK (errorOf (folder / "Barn {LR,LsRs}.wav") == "Barn LsRs.wav has 1 channel. By its name it should have two.");
    }

    SECTION ("a recording each, but nothing says of what, or not the same")
    {
        writePair (folder / "Hall {L,R}.wav", room (18, 64));
        CHECK (errorOf (folder / "Hall {L,R}.wav") == "Hall L.wav and Hall R.wav have 9 channels each, and nothing says which speakers or directions those are for. "
                                                      "If they are B-format, put AmbiX or FuMa in their names.");

        const juce::String apart ("The channels of Barn L.wav and Barn R.wav aren't for the same speakers or directions, so they don't belong together.");
        auto sides = juce::AudioChannelSet::createLCR();
        sides.addChannel (juce::AudioChannelSet::leftSurroundSide);
        sides.addChannel (juce::AudioChannelSet::rightSurroundSide);
        write (folder / "Barn L.wav", room (5, 64), 48000.0, juce::AudioChannelSet::create5point0());
        write (folder / "Barn R.wav", room (5, 64), 48000.0, sides);
        CHECK (errorOf (folder / "Barn {L,R}.wav") == apart);

        write (folder / "Barn L.wav", room (4, 64));
        REQUIRE (wholeFile::write (folder / "Barn R.wav", DrenchedProcessor::waveFile (room (4, 64), 48000.0, {}, AmbisonicFormat::ambiX)));
        CHECK (errorOf (folder / "Barn {L,R}.wav") == apart);
    }

    SECTION ("more channels than an impulse response can have")
    {
        writePair (folder / "Hall {L,R}.wav", room (40, 64));
        CHECK (errorOf (folder / "Hall {L,R}.wav") == "Together the files have 40 channels. One impulse response can have up to 16 for each side.");
        CHECK (errorOf (folder / "Hall L.wav") == "Hall L.wav has 20 channels. One impulse response can have up to 16.");

        write (folder / "Hall 1.wav", room (6, 64));
        write (folder / "Hall 2.wav", room (6, 64));
        write (folder / "Hall 3.wav", room (6, 64));
        CHECK (errorOf (folder / "Hall {1,2,3}.wav") == "Together the files have 18 channels. One impulse response can have up to 16.");
    }

    SECTION ("one that isn't a recording")
    {
        REQUIRE ((folder / "Hall R.wav").replaceWithText ("not audio"));
        CHECK (errorOf (folder / "Hall {L,R}.wav") == "Hall R.wav isn't an audio file Drenched can read. Use WAV, AIFF, FLAC or SOFA.");
    }

    SECTION ("nothing in any of them")
    {
        write (folder / "Hall L.wav", { std::vector<float> (24000, 0.0f) });
        write (folder / "Hall R.wav", { std::vector<float> (24000, 0.0f) });
        CHECK (errorOf (folder / "Hall {L,R}.wav") == "The file is silent.");
    }

   #if ! JUCE_WINDOWS
    SECTION ("a pipe, which would never end")
    {
        REQUIRE (::mkfifo ((folder / "Hall R.wav").getFullPathName().toRawUTF8(), 0600) == 0);
        CHECK (errorOf (folder / "Hall {L,R}.wav").contains ("can't find"));
    }

    SECTION ("one on a network share nobody here has used")
    {
        // //tmp/... is the same folder here, but looks like another computer's.
        write (folder / "Hall R.wav", room (1));
        CHECK (errorOf (juce::File ("/" + (folder / "Hall {L,R}.wav").getFullPathName()))
               == "Hall L.wav and Hall R.wav are on a network share Drenched hasn't been used with on this computer. Load them once yourself to use them.");
    }
   #endif
}

TEST_CASE ("A set that changed is read again, whichever of its files it was", "[split][cache]")
{
    const Folder folder;
    const auto set = folder / "Hall {L,R}.wav";
    REQUIRE ((folder / "Hall L.wav").replaceWithText ("left"));
    REQUIRE ((folder / "Hall R.wav").replaceWithText ("right"));
    const auto first = RecordingCache::keyOf (set);
    CHECK (RecordingCache::keyOf (set) == first);

    REQUIRE ((folder / "Hall R.wav").replaceWithText ("wrong"));
    const auto second = RecordingCache::keyOf (set);
    CHECK (second != first);

    REQUIRE ((folder / "Hall L.wav").replaceWithText ("lift"));
    CHECK (RecordingCache::keyOf (set) != second);
}

TEST_CASE ("A set that moved is found where it is now, if all of it is", "[split][moved]")
{
    const Folder folder;
    const auto home = folder / "home", there = home.getChildFile ("Music");
    REQUIRE (there.createDirectory().wasOk());
    const juce::String saved ("C:\\Users\\alice\\Music\\Hall {L,R}.wav");
    REQUIRE (there.getChildFile ("Hall L.wav").replaceWithText ("12"));
    CHECK (movedFiles::find (saved, home, {}) == juce::File());

    REQUIRE (there.getChildFile ("Hall R.wav").replaceWithText ("345"));
    CHECK (movedFiles::find (saved, home, {}) == there.getChildFile ("Hall {L,R}.wav"));
    CHECK (movedFiles::find (saved, home, {}, {}, 5) == there.getChildFile ("Hall {L,R}.wav"));
    CHECK (movedFiles::find (saved, home, {}, {}, 4) == juce::File());
    CHECK (movedFiles::find ("/Volumes/Gone/Hall {L,R}.wav", home, { there }) == there.getChildFile ("Hall {L,R}.wav"));
}

TEST_CASE ("A session and its scenes keep playing a set, and say which of its files are gone", "[split][plugin][messageloop]")
{
    DRENCHED_NEEDS_MESSAGE_LOOP();
    const Folder folder;
    const auto sound = room (2);
    write (folder / "Hall L.wav", { sound[0] });
    write (folder / "Hall R.wav", { sound[1] });
    const auto set = folder / "Hall {L,R}.wav";

    const auto playing = [] (const DrenchedProcessor& p)
    {
        const auto recording = p.playingRecording();
        return recording != nullptr ? juce::String (recording->name) : juce::String();
    };

    const auto shown = [] (DrenchedProcessor& p, const juce::Identifier& id) { return p.getUiState().getProperty (id).toString(); };
    juce::MemoryBlock session;

    {
        testing::Plugin plugin;
        auto& p = *plugin;
        p.prepareToPlay (48000.0, 512);

        // Chosen in any order. Two that aren't one say so, and change nothing.
        p.loadChosenFilesAsync ({ folder / "Hall R.wav", folder / "Hall L.wav" }, false);
        REQUIRE (testing::pumpUntil ([&] { return playing (p) == "Hall"; }, 30000));
        CHECK (shown (p, UiIDs::irPath) == set.getFullPathName());
        CHECK (shown (p, UiIDs::irName) == "Hall");
        CHECK (p.impulseResponseInfo()["name"].toString() == "Hall");
        CHECK (static_cast<int> (p.impulseResponseInfo()["ch"]) == 2);

        p.loadChosenFilesAsync ({ folder / "Hall L.wav", folder / "Plate.wav" }, false);
        CHECK (shown (p, UiIDs::irError).startsWith ("Drenched can't tell from their names"));
        CHECK (shown (p, UiIDs::irPath) == set.getFullPathName());

        REQUIRE (p.storeScene (0, "Set") == 1);
        p.getUiState().setProperty (UiIDs::spaceId, library::spaces().front().id, nullptr);
        REQUIRE (testing::pumpUntil ([&] { return playing (p) == library::spaces().front().info["name"].toString(); }, 30000));
        p.recallScene (1);
        REQUIRE (testing::pumpUntil ([&] { return playing (p) == "Hall"; }, 30000));
        p.getStateInformation (session);
        p.releaseResources();
    }

    const auto open = [&session] (DrenchedProcessor& p)
    {
        p.setStateInformation (session.getData(), static_cast<int> (session.getSize()));
        p.prepareToPlay (48000.0, 512);
    };

    SECTION ("as it was")
    {
        testing::Plugin plugin;
        open (*plugin);
        CHECK (testing::pumpUntil ([&] { return playing (*plugin) == "Hall"; }, 30000));
        CHECK_FALSE (static_cast<bool> (plugin->impulseResponseInfo()["missing"]));
        plugin->releaseResources();
    }

    SECTION ("with one file gone, which is looked for by that file or by both")
    {
        const auto elsewhere = folder / "Elsewhere";
        REQUIRE (elsewhere.createDirectory().wasOk());
        REQUIRE ((folder / "Hall R.wav").moveFileTo (elsewhere.getChildFile ("Hall R.wav")));
        testing::Plugin plugin;
        auto& p = *plugin;
        open (p);
        CHECK (static_cast<bool> (p.impulseResponseInfo()["missing"]));
        CHECK (DrenchedProcessor::missingFileOf (p.currentSettings()) == "Hall {L,R}.wav");

        // The one found on its own isn't the set, and is played as what it is.
        p.loadChosenFilesAsync ({ elsewhere.getChildFile ("Hall R.wav") }, true);
        REQUIRE (testing::pumpUntil ([&] { return playing (p) == "Hall R"; }, 30000));
        CHECK (p.playingRecording()->channels == 1);

        // With the rest beside it, it stands for them all.
        open (p);
        REQUIRE (static_cast<bool> (p.impulseResponseInfo()["missing"]));
        REQUIRE ((folder / "Hall L.wav").copyFileTo (elsewhere.getChildFile ("Hall L.wav")));
        p.loadChosenFilesAsync ({ elsewhere.getChildFile ("Hall R.wav") }, true);
        REQUIRE (testing::pumpUntil ([&] { return playing (p) == "Hall"; }, 30000));
        CHECK (shown (p, UiIDs::irPath) == elsewhere.getChildFile ("Hall {L,R}.wav").getFullPathName());
        CHECK_FALSE (static_cast<bool> (p.impulseResponseInfo()["missing"]));

        // But chosen afresh, not looked for, it is one file.
        p.loadChosenFilesAsync ({ elsewhere.getChildFile ("Hall R.wav") }, false);
        CHECK (testing::pumpUntil ([&] { return playing (p) == "Hall R"; }, 30000));
        p.releaseResources();
    }
}
