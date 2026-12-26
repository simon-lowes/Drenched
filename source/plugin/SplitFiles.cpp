#include "SplitFiles.h"

#include "ChannelLayouts.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <utility>

namespace drenched::splitFiles
{

namespace
{
    using Channels = juce::AudioChannelSet;
    using Speakers = std::vector<Channels::ChannelType>;

    /** What a word in a file's name can say about it. One word can say several things ("LR"
        is a left source heard on the right, or the left and right in one file): which it is
        depends on the words of the files beside it. */
    struct Word
    {
        int path = -1;      // of true stereo: 0 to 3 for LL LR RL RR
        int component = -1; // of B-format: 0 to 3 for W X Y Z
        Speakers speakers;  // the speaker it is for, or the two of a stereo file
        bool plain = true;  // means this wherever it stands, or only when the files were chosen together
    };

    /** Every word understood, in lower case without the spaces and dashes inside. Add to it
        freely, but never change or take away what is there: sessions name files by it. */
    const std::map<juce::String, Word>& words()
    {
        using C = Channels;

        static const auto all = []
        {
            struct Pair { const char* left; const char* right; C::ChannelType leftSpeaker, rightSpeaker; };

            static constexpr Pair pairs[] {
                { "l", "r", C::left, C::right }, { "left", "right", C::left, C::right },
                { "fl", "fr", C::left, C::right }, { "lf", "rf", C::left, C::right },
                { "frontleft", "frontright", C::left, C::right }, { "leftfront", "rightfront", C::left, C::right },

                // Behind the front pair: see speakersOf().
                { "ls", "rs", C::leftSurround, C::rightSurround },
                { "leftsurround", "rightsurround", C::leftSurround, C::rightSurround },
                { "surroundleft", "surroundright", C::leftSurround, C::rightSurround },
                { "sl", "sr", C::leftSurroundSide, C::rightSurroundSide }, { "lss", "rss", C::leftSurroundSide, C::rightSurroundSide },
                { "lm", "rm", C::leftSurroundSide, C::rightSurroundSide },
                { "sideleft", "sideright", C::leftSurroundSide, C::rightSurroundSide },
                { "leftside", "rightside", C::leftSurroundSide, C::rightSurroundSide },
                { "lsr", "rsr", C::leftSurroundRear, C::rightSurroundRear }, { "lrs", "rrs", C::leftSurroundRear, C::rightSurroundRear },
                { "rls", "rrs", C::leftSurroundRear, C::rightSurroundRear }, { "lb", "rb", C::leftSurroundRear, C::rightSurroundRear },
                { "bl", "br", C::leftSurroundRear, C::rightSurroundRear }, { "rl", "rr", C::leftSurroundRear, C::rightSurroundRear },
                { "rearleft", "rearright", C::leftSurroundRear, C::rightSurroundRear },
                { "leftrear", "rightrear", C::leftSurroundRear, C::rightSurroundRear },
                { "backleft", "backright", C::leftSurroundRear, C::rightSurroundRear },
                { "leftback", "rightback", C::leftSurroundRear, C::rightSurroundRear },

                { "lc", "rc", C::leftCentre, C::rightCentre },
                { "lw", "rw", C::wideLeft, C::wideRight }, { "leftwide", "rightwide", C::wideLeft, C::wideRight },
                { "wideleft", "wideright", C::wideLeft, C::wideRight },

                { "ltf", "rtf", C::topFrontLeft, C::topFrontRight }, { "tfl", "tfr", C::topFrontLeft, C::topFrontRight },
                { "topfrontleft", "topfrontright", C::topFrontLeft, C::topFrontRight },
                { "ltm", "rtm", C::topSideLeft, C::topSideRight }, { "lts", "rts", C::topSideLeft, C::topSideRight },
                { "tsl", "tsr", C::topSideLeft, C::topSideRight }, { "topsideleft", "topsideright", C::topSideLeft, C::topSideRight },
                { "ltr", "rtr", C::topRearLeft, C::topRearRight }, { "ltb", "rtb", C::topRearLeft, C::topRearRight },
                { "tbl", "tbr", C::topRearLeft, C::topRearRight }, { "trl", "trr", C::topRearLeft, C::topRearRight },
                { "toprearleft", "toprearright", C::topRearLeft, C::topRearRight },
                { "topbackleft", "topbackright", C::topRearLeft, C::topRearRight },
            };

            static constexpr std::pair<const char*, C::ChannelType> singles[] {
                { "c", C::centre }, { "centre", C::centre }, { "center", C::centre }, { "fc", C::centre },
                { "frontcentre", C::centre }, { "frontcenter", C::centre },
                { "lfe", C::LFE }, { "sub", C::LFE }, { "subwoofer", C::LFE },
                { "cs", C::centreSurround }, { "s", C::centreSurround }, { "bc", C::centreSurround },
                { "tc", C::topMiddle }, { "topcentre", C::topMiddle }, { "topcenter", C::topMiddle },
            };

            std::map<juce::String, Word> known;

            for (const auto& [left, right, leftSpeaker, rightSpeaker] : pairs)
            {
                known[left].speakers = { leftSpeaker };
                known[right].speakers = { rightSpeaker };
                known[juce::String (left) + right].speakers = { leftSpeaker, rightSpeaker };
            }

            for (const auto& [name, speaker] : singles)
                known[name].speakers = { speaker };

            for (const auto* centre : { "c", "centre", "center" })
                for (const auto* low : { "lfe", "sub" })
                    known[juce::String (centre) + low].speakers = { C::centre, C::LFE };

            // Two stereo files, one from the front of a room and one from the back.
            const auto ofTwo = [&known] (const char* name, C::ChannelType left, C::ChannelType right)
            {
                known[name].speakers = { left, right };
                known[name].plain = false;
            };

            ofTwo ("front", C::left, C::right);
            ofTwo ("surround", C::leftSurround, C::rightSurround);
            ofTwo ("side", C::leftSurroundSide, C::rightSurroundSide);
            ofTwo ("rear", C::leftSurroundRear, C::rightSurroundRear);
            ofTwo ("back", C::leftSurroundRear, C::rightSurroundRear);

            for (const auto& side : { std::array { "l", "r" }, std::array { "left", "right" } })
                for (const auto* between : { "", "to", "2" })
                    for (size_t from = 0; from < 2; ++from)
                        for (size_t to = 0; to < 2; ++to)
                            known[juce::String (side[from]) + between + side[to]].path = static_cast<int> (2 * from + to);

            for (int n = 0; n < 4; ++n)
                known[juce::String::charToString (juce::String ("wxyz")[n])].component = n;

            return known;
        }();

        return all;
    }

    const Word* wordFor (const juce::String& part)
    {
        const auto found = words().find (part.removeCharacters (" _-.").toLowerCase());
        return found != words().end() ? &found->second : nullptr;
    }

    //==============================================================================
    /** How a set's files make one recording. */
    struct Reading
    {
        enum class Kind { trueStereo, bFormat, sides, surround, numbered };

        Kind kind {};
        std::vector<size_t> order;      // which part comes first, and so on
        std::vector<Speakers> speakers; // of surround: whose channels each file has, in that order
    };

    bool isLeft (Channels::ChannelType type)
    {
        return type == Channels::left || type == Channels::leftSurround || type == Channels::leftSurroundSide
            || type == Channels::leftSurroundRear || type == Channels::leftCentre || type == Channels::wideLeft
            || type == Channels::topFrontLeft || type == Channels::topSideLeft || type == Channels::topRearLeft;
    }

    /** The same speaker on the other side, or itself for one in the middle. */
    Channels::ChannelType opposite (Channels::ChannelType type)
    {
        using C = Channels;

        static constexpr std::pair<C::ChannelType, C::ChannelType> sides[] {
            { C::left, C::right }, { C::leftSurround, C::rightSurround }, { C::leftSurroundSide, C::rightSurroundSide },
            { C::leftSurroundRear, C::rightSurroundRear }, { C::leftCentre, C::rightCentre }, { C::wideLeft, C::wideRight },
            { C::topFrontLeft, C::topFrontRight }, { C::topSideLeft, C::topSideRight }, { C::topRearLeft, C::topRearRight },
        };

        for (const auto& [left, right] : sides)
        {
            if (type == left)  return right;
            if (type == right) return left;
        }

        return type;
    }

    /** The speakers each word is for, as they stand together; {} if one is for none. */
    std::vector<Speakers> speakersOf (const std::vector<juce::String>& parts)
    {
        using C = Channels;
        std::vector<Speakers> out;
        std::set<C::ChannelType> all;

        const auto says = [&parts] (const char* word)
        {
            return std::any_of (parts.begin(), parts.end(), [word] (const juce::String& part) { return part.equalsIgnoreCase (word); });
        };

        for (const auto& part : parts)
        {
            const auto* word = wordFor (part);

            if (word == nullptr || word->speakers.empty())
                return {};

            // Beside a right rear, LR is the left one.
            out.push_back (part.equalsIgnoreCase ("lr") && says ("rr") ? Speakers { C::leftSurroundRear } : word->speakers);
            all.insert (out.back().begin(), out.back().end());
        }

        // One pair behind the front is the surround pair, whatever it is called. Of two, one is
        // at the sides and one at the back: Ls and Rs are whichever the others are not.
        const auto surround = all.count (C::leftSurround) + all.count (C::rightSurround) > 0;
        const auto side = all.count (C::leftSurroundSide) + all.count (C::rightSurroundSide) > 0;
        const auto rear = all.count (C::leftSurroundRear) + all.count (C::rightSurroundRear) > 0;

        for (auto& speakers : out)
        {
            for (auto& speaker : speakers)
            {
                const auto left = isLeft (speaker);

                if ((speaker == C::leftSurroundSide || speaker == C::rightSurroundSide) && ! surround && ! rear)
                    speaker = left ? C::leftSurround : C::rightSurround;
                else if ((speaker == C::leftSurroundRear || speaker == C::rightSurroundRear) && ! surround && ! side)
                    speaker = left ? C::leftSurround : C::rightSurround;
                else if ((speaker == C::leftSurround || speaker == C::rightSurround) && side && ! rear)
                    speaker = left ? C::leftSurroundRear : C::rightSurroundRear;
                else if ((speaker == C::leftSurround || speaker == C::rightSurround) && rear && ! side)
                    speaker = left ? C::leftSurroundSide : C::rightSurroundSide;
            }
        }

        return out;
    }

    // More than any system lets a file's name have, and few enough that a session from
    // somebody else can't keep Drenched busy taking one apart.
    constexpr int longestName = 1024;

    bool isNumber (const juce::String& part)
    {
        return part.isNotEmpty() && part.length() <= 4 && part.containsOnly ("0123456789");
    }

    /** What files told apart by these parts of their names make together, if anything. */
    std::optional<Reading> readingOf (const std::vector<juce::String>& parts)
    {
        using Kind = Reading::Kind;

        if (parts.size() < 2 || parts.size() > maxChannels)
            return {};

        // Sorted by what each is, and each something else than the rest.
        const auto sorted = [&parts] (Kind kind, const std::vector<int>& places) -> std::optional<Reading>
        {
            Reading reading { kind, {}, {} };

            for (size_t n = 0; n < parts.size(); ++n)
                reading.order.push_back (n);

            std::sort (reading.order.begin(), reading.order.end(), [&places] (size_t a, size_t b) { return places[a] < places[b]; });

            for (size_t n = 1; n < parts.size(); ++n)
                if (places[reading.order[n]] == places[reading.order[n - 1]])
                    return {};

            return reading;
        };

        if (std::all_of (parts.begin(), parts.end(), isNumber))
        {
            std::vector<int> numbers;

            for (const auto& part : parts)
                numbers.push_back (part.getIntValue());

            auto reading = sorted (Kind::numbered, numbers);
            const auto [first, last] = std::minmax_element (numbers.begin(), numbers.end());
            return *first <= 1 && *last - *first + 1 == static_cast<int> (numbers.size()) ? reading : std::nullopt;
        }

        for (const auto kind : { Kind::trueStereo, Kind::bFormat })
        {
            std::vector<int> places;

            for (const auto& part : parts)
                if (const auto* word = wordFor (part))
                    places.push_back (kind == Kind::trueStereo ? word->path : word->component);

            if (places.size() == 4 && parts.size() == 4 && *std::min_element (places.begin(), places.end()) >= 0)
                if (auto reading = sorted (kind, places))
                    return reading;
        }

        const auto speakers = speakersOf (parts);

        if (speakers.empty())
            return {};

        std::set<Channels::ChannelType> all;
        size_t count = 0;
        std::vector<int> places;

        for (const auto& file : speakers)
        {
            all.insert (file.begin(), file.end());
            count += file.size();
            places.push_back (static_cast<int> (file.front()));
        }

        // A speaker twice, no front pair, or one side without the other: a file too many or too few.
        if (all.size() != count || count > maxChannels || all.count (Channels::left) == 0
            || ! std::all_of (all.begin(), all.end(), [&all] (Channels::ChannelType type) { return all.count (opposite (type)) > 0; }))
            return {};

        auto reading = sorted (count == 2 ? Kind::sides : Kind::surround, places);

        if (reading.has_value() && reading->kind == Kind::surround)
            for (const auto n : reading->order)
                reading->speakers.push_back (speakers[n]);

        return reading;
    }

    //==============================================================================
    /** A set's file name taken apart: "Hall {L,R}.wav" is "Hall ", L and R, ".wav". */
    struct Name
    {
        juce::String before, after; // after has the extension
        std::vector<juce::String> parts;
        Reading reading;

        juce::String file (size_t part) const { return before + parts[part] + after; }

        juce::String whole() const
        {
            juce::StringArray inside;

            for (const auto& part : parts)
                inside.add (part);

            return before + "{" + inside.joinIntoString (",") + "}" + after;
        }
    };

    std::optional<Name> nameFrom (const juce::String& fileName)
    {
        if (fileName.length() > longestName)
            return {};

        // The last braces that hold a set: a name may well have others.
        for (auto open = fileName.lastIndexOfChar ('{'); open >= 0; open = fileName.substring (0, open).lastIndexOfChar ('{'))
        {
            const auto close = fileName.indexOfChar (open, '}');

            if (close < 0)
                continue;

            Name name { fileName.substring (0, open), fileName.substring (close + 1), {}, {} };

            for (const auto& part : juce::StringArray::fromTokens (fileName.substring (open + 1, close), ",", ""))
                name.parts.push_back (part);

            auto reading = readingOf (name.parts);

            if (! reading.has_value())
                continue;

            // Hidden files aren't listed, and JUCE takes a ~ at the start for somebody's home folder.
            for (size_t n = 0; n < name.parts.size(); ++n)
                if (const auto first = name.file (n)[0]; first == '.' || first == '~')
                    return {};

            name.reading = std::move (*reading);
            return name;
        }

        return {};
    }

    /** The name of the set of these files, or {} if whoever reads it wouldn't find these very
        files again. */
    juce::String wholeName (const juce::String& before, const std::vector<juce::String>& parts, const juce::String& after)
    {
        const auto name = Name { before, after, parts, {} }.whole();
        const auto again = nameFrom (name);
        return again.has_value() && again->before == before && again->after == after && again->parts == parts ? name : juce::String();
    }

    /** The same with the files in the order they are read in, so that the same files always
        go by the same path. */
    juce::String canonical (const juce::String& before, const std::vector<juce::String>& parts, const juce::String& after)
    {
        const auto reading = readingOf (parts);

        if (! reading.has_value())
            return {};

        std::vector<juce::String> sorted;

        for (const auto n : reading->order)
            sorted.push_back (parts[n]);

        return wholeName (before, sorted, after);
    }

    /** What is left of a name once what told its files apart is gone: "Hall_{L,R}_48k" is
        "Hall_48k", "Hall ({L,R})" is "Hall". */
    juce::String joined (juce::String before, juce::String after)
    {
        const juce::String between (" _-.+&");

        for (const auto& [open, close] : { std::pair { '(', ')' }, std::pair { '[', ']' } })
        {
            if (before.trimEnd().endsWithChar (open) && after.trimStart().startsWithChar (close))
            {
                before = before.trimEnd().dropLastCharacters (1);
                after = after.trimStart().substring (1);
            }
        }

        const auto start = before.trimCharactersAtEnd (between);
        const auto end = after.trimCharactersAtStart (between);

        if (start.isEmpty() || end.isEmpty())
            return (start + end).trim();

        const auto gap = before.length() > start.length() ? before.substring (start.length()) : after.dropLastCharacters (end.length());
        return (start + gap + end).trim();
    }

    //==============================================================================
    /** Whether a word can begin or end between these two characters of a name: at anything
        but a letter or digit, between letters and digits, and at a capital after a small
        letter ("HallL"). Zero stands for the name's own beginning and end. */
    bool isEdge (juce::juce_wchar left, juce::juce_wchar right)
    {
        using F = juce::CharacterFunctions;

        if (! F::isLetterOrDigit (left) || ! F::isLetterOrDigit (right) || F::isDigit (left) != F::isDigit (right))
            return true;

        return F::isLowerCase (left) && F::isUpperCase (right);
    }

    bool isEdge (const juce::String& name, int place)
    {
        return isEdge (place > 0 ? name[place - 1] : juce::juce_wchar(), place < name.length() ? name[place] : juce::juce_wchar());
    }

    /** What the names of files chosen together have in common, and what tells them apart. */
    struct Told
    {
        juce::String before, after; // neither with the extension
        std::vector<juce::String> parts;
    };

    Told toldApart (const std::vector<juce::String>& stems)
    {
        // What all the names begin and end with, back to where a word can start and end.
        auto shortest = stems.front().length();

        for (const auto& stem : stems)
            shortest = std::min (shortest, stem.length());

        const auto alike = [&stems] (auto characterOf)
        {
            return std::all_of (stems.begin(), stems.end(), [&] (const juce::String& stem) { return characterOf (stem) == characterOf (stems.front()); });
        };

        int start = 0, end = 0;

        while (start < shortest && alike ([start] (const juce::String& stem) { return stem[start]; }))
            ++start;

        while (end < shortest - start && alike ([end] (const juce::String& stem) { return stem[stem.length() - 1 - end]; }))
            ++end;

        const auto everywhere = [&stems] (auto holds) { return std::all_of (stems.begin(), stems.end(), holds); };

        while (start > 0 && ! everywhere ([&] (const juce::String& stem) { return stem.length() > start + end && isEdge (stem, start); }))
            --start;

        while (end > 0 && ! everywhere ([&] (const juce::String& stem) { return stem.length() > start + end && isEdge (stem, stem.length() - end); }))
            --end;

        Told told { stems.front().substring (0, start), stems.front().substring (stems.front().length() - end), {} };

        for (const auto& stem : stems)
            told.parts.push_back (stem.substring (start, stem.length() - end));

        return told;
    }

    /** What keeps files from being one for each speaker of a layout; {} if their names
        aren't those of speakers, or nothing does. */
    juce::String problemWithSpeakers (const std::vector<juce::String>& parts, const std::vector<juce::String>& names)
    {
        const auto speakers = speakersOf (parts);

        if (speakers.empty())
            return {};

        std::map<Channels::ChannelType, size_t> whose;

        for (size_t n = 0; n < speakers.size(); ++n)
            for (const auto speaker : speakers[n])
                if (const auto [there, added] = whose.emplace (speaker, n); ! added)
                    return names[there->second] + " and " + names[n] + " are for the same speaker.";

        if (whose.count (Channels::left) + whose.count (Channels::right) == 0)
            return "The files for the left and right have to be among them.";

        for (const auto& [speaker, n] : whose)
            if (whose.count (opposite (speaker)) == 0)
                return "There is no file for the " + juce::String (isLeft (speaker) ? "right" : "left") + " to go with " + names[n] + ".";

        return {};
    }

    /** The files of a kind the names can't say, or not all of them. */
    juce::String problemWith (const std::vector<juce::String>& parts, const std::vector<juce::String>& names)
    {
        const juce::String unclear ("Drenched can't tell from their names which channel each file is. "
                                    "Name them alike but for the channel, such as Hall L and Hall R.");

        // Which of the four that a set of this kind always has aren't there, if these are all of that kind.
        const auto missing = [&parts] (int Word::* place, const juce::StringArray& all) -> juce::String
        {
            juce::StringArray left (all);

            for (const auto& part : parts)
            {
                const auto* word = wordFor (part);

                if (word == nullptr || word->*place < 0)
                    return {};

                left.removeString (all[word->*place]);
            }

            return left.isEmpty() ? juce::String() : inSentence (left) + (left.size() == 1 ? " isn't here." : " aren't here.");
        };

        if (std::all_of (parts.begin(), parts.end(), isNumber))
            return "The numbers in their names have to run from 1 without a gap, one for each channel.";

        if (const auto left = missing (&Word::path, { "LL", "LR", "RL", "RR" }); left.isNotEmpty())
            return "True stereo in separate files takes four, LL, LR, RL and RR. " + left;

        if (const auto left = missing (&Word::component, { "W", "X", "Y", "Z" }); left.isNotEmpty())
            return "B-format in separate files takes four, W, X, Y and Z. " + left;

        const auto problem = problemWithSpeakers (parts, names);
        return problem.isNotEmpty() ? problem : unclear;
    }

    //==============================================================================
    /** A set's files read as the channels of one: each file's in turn, silent after its end. */
    class JoinedReader final : public juce::AudioFormatReader
    {
    public:
        explicit JoinedReader (std::vector<std::unique_ptr<juce::AudioFormatReader>> filesToRead)
            : AudioFormatReader (nullptr, "Split files"), files (std::move (filesToRead))
        {
            sampleRate = files.front()->sampleRate;
            bitsPerSample = 32;
            usesFloatingPointData = true;

            for (const auto& file : files)
            {
                numChannels += file->numChannels;
                lengthInSamples = std::max (lengthInSamples, file->lengthInSamples);
            }
        }

        // Which speakers they are for is for whoever opened them to say (Opened::speakers).
        juce::AudioChannelSet getChannelLayout() override { return Channels::discreteChannels (static_cast<int> (numChannels)); }

        bool readSamples (int* const* destChannels, int numDestChannels, int startOffsetInDestBuffer,
                          juce::int64 startSampleInFile, int numSamples) override
        {
            int channel = 0;

            for (const auto& file : files)
            {
                const auto count = static_cast<int> (file->numChannels);
                const auto there = static_cast<int> (std::clamp<juce::int64> (file->lengthInSamples - startSampleInFile, 0, numSamples));
                std::array<float*, maxChannels> into {};
                bool wanted = false;

                for (int c = 0; c < count; ++c, ++channel)
                {
                    if (channel >= numDestChannels || destChannels[channel] == nullptr)
                        continue;

                    auto* const samples = reinterpret_cast<float*> (destChannels[channel]) + startOffsetInDestBuffer;
                    std::fill (samples + there, samples + numSamples, 0.0f);
                    into[static_cast<size_t> (c)] = samples;
                    wanted = true;
                }

                if (wanted && there > 0 && ! file->read (into.data(), count, startSampleInFile, there))
                    return false;
            }

            return true;
        }

    private:
        std::vector<std::unique_ptr<juce::AudioFormatReader>> files;
    };

    std::unique_ptr<juce::AudioFormatReader> readerFor (const juce::File& file, juce::String& error)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        // .amb files are WAV files under another name.
        if (reader == nullptr)
            reader.reset (formats.createReaderFor (file.createInputStream()));

        if (reader == nullptr)
            error = file.getFileName() + " isn't an audio file Drenched can read. Use WAV, AIFF, FLAC or SOFA.";

        return reader;
    }

    juce::String channelsOf (const juce::AudioFormatReader& reader)
    {
        return juce::String (reader.numChannels) + (reader.numChannels == 1 ? " channel" : " channels");
    }

    /** What a file's channels are for, when there are more than two: directions, for a B-format
        recording, or else speakers. Neither when nothing says. */
    struct Whose
    {
        std::optional<AmbisonicFormat> bFormat;
        SpeakerLayout speakers;
    };

    Whose whoseChannels (const juce::File& file, juce::AudioFormatReader& reader)
    {
        const auto channels = static_cast<int> (reader.numChannels);

        if (const auto bFormat = channelLayouts::bFormatOf (file, reader.metadataValues, channels))
            return { bFormat, {} };

        return { {}, channelLayouts::fileLayout (reader.getChannelLayout(), channels) };
    }
}

//==============================================================================
juce::StringArray namesOf (const juce::String& fileName)
{
    juce::StringArray names;

    if (const auto name = nameFrom (fileName))
        for (size_t n = 0; n < name->parts.size(); ++n)
            names.add (name->file (n));

    return names;
}

std::vector<juce::File> filesOf (const juce::File& path)
{
    std::vector<juce::File> files;

    for (const auto& name : namesOf (path.getFileName()))
        files.push_back (path.getSiblingFile (name));

    return files;
}

std::vector<juce::File> filesAt (const juce::File& path)
{
    auto files = filesOf (path);
    return files.empty() || path.existsAsFile() ? std::vector<juce::File> { path } : files;
}

juce::int64 bytesOf (const juce::File& path)
{
    juce::int64 bytes = 0;

    for (const auto& file : filesAt (path))
        bytes += file.getSize();

    return bytes;
}

juce::String stemOf (const juce::String& fileName)
{
    const auto withoutEnding = [] (const juce::String& name) { return name.upToLastOccurrenceOf (".", false, false); };
    const auto name = nameFrom (fileName);
    return name.has_value() ? joined (name->before, withoutEnding (name->after)) : withoutEnding (fileName);
}

juce::String nameOf (const juce::File& path)
{
    if (! nameFrom (path.getFileName()).has_value() || path.existsAsFile())
        return path.getFileNameWithoutExtension();

    const auto stem = stemOf (path.getFileName());
    return stem.isNotEmpty() ? stem : path.getParentDirectory().getFileName();
}

juce::String labelOf (const juce::File& path)
{
    const auto name = nameFrom (path.getFileName());

    if (! name.has_value() || path.existsAsFile())
        return path.getFileName();

    juce::StringArray parts;

    for (const auto& part : name->parts)
        parts.add (part);

    return name->before + parts.joinIntoString ("+") + name->after;
}

juce::String inSentence (const juce::StringArray& names)
{
    if (names.size() <= 1)
        return names[0];

    if (names.size() == 2)
        return names[0] + " and " + names[1];

    if (names.size() == 3)
        return names[0] + ", " + names[1] + " and " + names[2];

    return names[0] + ", " + names[1] + " and " + juce::String (names.size() - 2) + " more";
}

juce::String inWords (const juce::String& fileName)
{
    const auto names = namesOf (fileName);
    return names.isEmpty() ? fileName : inSentence (names);
}

juce::String missingInWords (const juce::File& path)
{
    juce::StringArray missing;

    for (const auto& file : filesAt (path))
        if (! file.existsAsFile())
            missing.add (file.getFileName());

    return missing.isEmpty() ? inWords (path.getFileName()) : inSentence (missing);
}

juce::String clipped (const juce::String& fileName)
{
    return nameFrom (fileName).has_value() ? fileName : fileName.substring (0, 255);
}

juce::String renamed (const juce::String& fileName, const juce::String& name)
{
    const auto dot = fileName.lastIndexOfChar ('.');
    const auto ending = dot < 0 ? juce::String() : fileName.substring (dot);

    // A space keeps the words apart, whatever the name ends in.
    if (const auto set = nameFrom (fileName))
        return wholeName (name + " ", set->parts, ending);

    return name + ending;
}

juce::File pathFor (const std::vector<juce::File>& files, juce::String& problem)
{
    problem = {};

    if (files.size() == 1)
        return files.front();

    if (files.empty())
        return {};

    if (files.size() > maxChannels)
    {
        problem = "One impulse response can have up to " + juce::String (maxChannels) + " files, and that is " + juce::String (files.size()) + ".";
        return {};
    }

    const auto folder = files.front().getParentDirectory();
    const auto ending = files.front().getFileExtension();
    std::vector<juce::String> names, stems;

    for (const auto& file : files)
    {
        if (file.hasFileExtension ("sofa"))
        {
            problem = "A SOFA file has every channel in it already. Load " + file.getFileName() + " on its own.";
            return {};
        }

        if (file.getParentDirectory() != folder)
        {
            problem = "The files of one impulse response have to be in the same folder.";
            return {};
        }

        if (file.getFileExtension() != ending)
        {
            problem = "The names of one impulse response's files have to end alike. " + files.front().getFileName() + " and " + file.getFileName() + " don't.";
            return {};
        }

        names.push_back (file.getFileName());
        stems.push_back (file.getFileNameWithoutExtension());
    }

    const auto told = toldApart (stems);
    const auto path = canonical (told.before, told.parts, told.after + ending);

    if (path.isEmpty())
    {
        problem = problemWith (told.parts, names);
        return {};
    }

    return folder.getChildFile (path);
}

std::vector<juce::File> gather (const std::vector<juce::File>& files)
{
    // Each place in a name that may say which channel it is, with the names that differ there only.
    struct Said { juce::String part; size_t file; };
    struct Place { juce::String before, after; int start = 0; std::vector<Said> said; bool letters = false; };

    std::map<juce::String, Place> places;

    for (size_t n = 0; n < files.size(); ++n)
    {
        if (files[n].hasFileExtension ("sofa"))
            continue;

        const auto stem = files[n].getFileNameWithoutExtension();
        const auto ending = files[n].getFileExtension();
        std::vector<int> edges;

        for (int c = 0; c <= stem.length(); ++c)
            if (isEdge (stem, c))
                edges.push_back (c);

        for (size_t a = 0; a < edges.size(); ++a)
        {
            // Up to "Left to Right", with its spaces.
            for (size_t b = a + 1; b < edges.size() && b <= a + 7 && edges[b] - edges[a] <= 24; ++b)
            {
                using F = juce::CharacterFunctions;

                if (! F::isLetter (stem[edges[a]]) || ! F::isLetter (stem[edges[b] - 1]))
                    continue;

                const auto part = stem.substring (edges[a], edges[b]);
                const auto oneLetter = part.length() == 1;
                const auto* word = wordFor (part);

                if ((word == nullptr || ! word->plain) && ! oneLetter)
                    continue;

                const auto before = stem.substring (0, edges[a]), after = stem.substring (edges[b]) + ending;
                auto& place = places[files[n].getParentDirectory().getFullPathName() + "\n" + before + "\n" + after];
                place.before = before;
                place.after = after;
                place.start = edges[a];

                // Beside letters that stand for nothing, L and R are only two more of the alphabet.
                if (word == nullptr)
                    place.letters = true;
                else
                    place.said.push_back ({ part, n });
            }
        }
    }

    struct Found
    {
        juce::File path;
        std::vector<size_t> files;
        int start = 0;
        size_t first = 0;               // the file to look into,
        juce::uint32 channelsThere = 0; // and how many channels it has to have; 0 for no need to look
    };

    std::vector<Found> found;

    for (const auto& [key, place] : places)
    {
        const auto add = [&, &place = place] (const std::vector<Said>& said)
        {
            std::vector<juce::String> parts;

            for (const auto& s : said)
                parts.push_back (s.part);

            const auto reading = readingOf (parts);
            const auto name = canonical (place.before, parts, place.after);

            if (! reading.has_value() || name.isEmpty())
                return;

            Found set { files[said.front().file].getSiblingFile (name), {}, place.start, said[reading->order.front()].file,
                        reading->kind == Reading::Kind::surround ? static_cast<juce::uint32> (reading->speakers.front().size()) : 0u };

            for (const auto& s : said)
                set.files.push_back (s.file);

            found.push_back (std::move (set));
        };

        const auto those = [&place = place] (auto wanted)
        {
            std::vector<Said> out;

            for (const auto& s : place.said)
                if (wanted (s))
                    out.push_back (s);

            return out;
        };

        if (const auto paths = those ([] (const Said& s) { return wordFor (s.part)->path >= 0; }); paths.size() == 4)
            add (paths);

        if (place.letters)
            continue;

        if (const auto components = those ([] (const Said& s) { return wordFor (s.part)->component >= 0; }); components.size() == 4)
            add (components);

        // The speakers, but for one whose other side isn't there.
        auto speakers = those ([] (const Said& s) { return ! wordFor (s.part)->speakers.empty(); });
        std::vector<juce::String> parts;

        for (const auto& s : speakers)
            parts.push_back (s.part);

        const auto whose = speakersOf (parts);
        std::set<Channels::ChannelType> all;

        for (const auto& w : whose)
            all.insert (w.begin(), w.end());

        for (size_t n = whose.size(); n-- > 0;)
            if (! std::all_of (whose[n].begin(), whose[n].end(), [&all] (Channels::ChannelType type) { return all.count (opposite (type)) > 0; }))
                speakers.erase (speakers.begin() + static_cast<std::ptrdiff_t> (n));

        add (speakers);

        // The left and right alone too, in case these turn out to be a recording from each place.
        if (speakers.size() > 2)
            add (those ([] (const Said& s)
            {
                const auto& of = wordFor (s.part)->speakers;
                return of == Speakers { Channels::left } || of == Speakers { Channels::right };
            }));
    }

    // A file in two sets goes with the larger, or the one told apart later in the name.
    std::stable_sort (found.begin(), found.end(), [] (const Found& a, const Found& b)
    {
        return a.files.size() != b.files.size() ? a.files.size() > b.files.size() : a.start > b.start;
    });

    std::map<size_t, const Found*> taken;

    for (const auto& set : found)
    {
        if (std::any_of (set.files.begin(), set.files.end(), [&taken] (size_t n) { return taken.count (n) > 0; }))
            continue;

        if (set.channelsThere > 0)
        {
            juce::String error;

            if (const auto reader = readerFor (files[set.first], error); reader == nullptr || reader->numChannels != set.channelsThere)
                continue;
        }

        for (const auto n : set.files)
            taken[n] = &set;
    }

    std::vector<juce::File> out;
    std::set<const Found*> listed;

    for (size_t n = 0; n < files.size(); ++n)
    {
        if (const auto set = taken.find (n); set == taken.end())
            out.push_back (files[n]);
        else if (listed.insert (set->second).second)
            out.push_back (set->second->path);
    }

    return out;
}

juce::StringArray othersOf (const juce::File& file)
{
    if (! file.existsAsFile())
        return {};

    // Only names that differ in one short place can belong together, which spares a large
    // folder's other files being looked into.
    constexpr int longestPart = 24;
    const auto stem = file.getFileNameWithoutExtension();

    const auto alike = [&stem] (const juce::String& other)
    {
        const auto shortest = std::min (stem.length(), other.length());
        int start = 0, end = 0;

        while (start < shortest && stem[start] == other[start])
            ++start;

        while (end < shortest - start && stem[stem.length() - 1 - end] == other[other.length() - 1 - end])
            ++end;

        return std::max (stem.length(), other.length()) - start - end <= longestPart;
    };

    std::vector<juce::File> files;

    for (const auto& item : juce::RangedDirectoryIterator (file.getParentDirectory(), false, "*", juce::File::findFiles))
        if (const auto other = item.getFile(); other.getFileExtension() == file.getFileExtension()
                                               && ! other.getFileName().startsWithChar ('.') && alike (other.getFileNameWithoutExtension()))
            files.push_back (other);

    std::sort (files.begin(), files.end()); // the disk's order is any

    for (const auto& path : gather (files))
    {
        auto names = namesOf (path.getFileName());

        if (const auto own = names.indexOf (file.getFileName()); own >= 0 && ! path.existsAsFile())
        {
            names.remove (own);
            return names;
        }
    }

    return {};
}

Opened open (const juce::File& path, juce::String& error)
{
    using Kind = Reading::Kind;
    Opened opened;
    const auto files = filesAt (path);

    if (files.size() == 1)
    {
        opened.reader = readerFor (path, error);

        if (opened.reader != nullptr)
            opened.bFormat = channelLayouts::bFormatOf (path, opened.reader->metadataValues, static_cast<int> (opened.reader->numChannels));

        return opened;
    }

    const auto name = nameFrom (path.getFileName());
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
    juce::uint32 channels = 0;

    for (size_t n = 0; n < name->reading.order.size(); ++n)
    {
        const auto& file = files[name->reading.order[n]];
        auto reader = readerFor (file, error);

        if (reader == nullptr)
            return opened;

        const auto& first = readers.empty() ? *reader : *readers.front();
        const auto firstName = files[name->reading.order.front()].getFileName();

        if (! juce::exactlyEqual (reader->sampleRate, first.sampleRate))
        {
            error = firstName + " is at " + juce::String (juce::roundToInt (first.sampleRate)) + " Hz and " + file.getFileName() + " is at "
                  + juce::String (juce::roundToInt (reader->sampleRate)) + " Hz. The files of one impulse response have to be at the same sample rate.";
            return opened;
        }

        // One channel for each microphone, speaker or component. A left and a right can be a
        // recording of any kind each as well, and numbered files whatever they all are.
        const auto kind = name->reading.kind;
        const auto alike = kind == Kind::sides || kind == Kind::numbered;
        const auto wanted = kind == Kind::surround ? name->reading.speakers[n].size() : size_t { 1 };

        if (alike && reader->numChannels != first.numChannels)
        {
            error = firstName + " has " + channelsOf (first) + " and " + file.getFileName() + " has " + channelsOf (*reader)
                  + ", so they don't belong together.";
            return opened;
        }

        if (! alike && reader->numChannels != wanted)
        {
            error = file.getFileName() + " has " + channelsOf (*reader) + ". By its name it should have " + (wanted == 1 ? "one." : "two.");
            return opened;
        }

        channels += reader->numChannels;
        readers.push_back (std::move (reader));
    }

    // A left and a right of more than two channels are each the room as every microphone
    // heard a source on that side.
    const auto sources = name->reading.kind == Kind::sides && channels > 4 ? 2 : 1;

    if (channels > static_cast<juce::uint32> (sources) * maxChannels)
    {
        error = "Together the files have " + juce::String (channels) + " channels. One impulse response can have up to " + juce::String (maxChannels)
              + (sources == 2 ? " for each side." : ".");
        return opened;
    }

    if (sources == 2)
    {
        const auto left = whoseChannels (files[name->reading.order[0]], *readers[0]);
        const auto right = whoseChannels (files[name->reading.order[1]], *readers[1]);

        if (left.speakers != right.speakers || left.bFormat != right.bFormat)
        {
            error = "The channels of " + inWords (path.getFileName()) + " aren't for the same speakers or directions, so they don't belong together.";
            return opened;
        }

        if (left.speakers.empty() && ! left.bFormat.has_value())
        {
            error = inWords (path.getFileName()) + " have " + channelsOf (*readers.front()) + " each, and nothing says which speakers or directions those are for. "
                    "If they are B-format, put AmbiX or FuMa in their names.";
            return opened;
        }

        opened.speakers = left.speakers;
        opened.bFormat = left.bFormat;
        opened.sources = sources;
    }

    if (name->reading.kind == Kind::bFormat || (name->reading.kind == Kind::numbered && (channels == 4 || channels == 9 || channels == 16)))
        opened.bFormat = channelLayouts::bFormatNamed (nameOf (path) + path.getFileExtension());

    if (name->reading.kind == Kind::bFormat)
    {
        // W X Y Z is FuMa's order. AmbiX's is W Y Z X.
        if (opened.bFormat == AmbisonicFormat::ambiX)
            std::rotate (readers.begin() + 1, readers.begin() + 2, readers.end());
        else
            opened.bFormat = AmbisonicFormat::fuMa;
    }

    for (const auto& file : name->reading.speakers)
        for (const auto speaker : file)
            opened.speakers.push_back (channelLayouts::speakerFor (speaker).value_or (Speaker {}));

    opened.reader = std::make_unique<JoinedReader> (std::move (readers));
    return opened;
}

std::optional<Tracks> tracksOf (const juce::StringArray& fileNames, juce::String& problem)
{
    using Kind = Reading::Kind;
    problem = {};
    std::vector<juce::String> names, stems;

    for (const auto& name : fileNames)
    {
        const auto dot = name.lastIndexOfChar ('.');
        names.push_back (name);
        stems.push_back (dot > 0 ? name.substring (0, dot) : name);

        if (! name.substring (stems.back().length()).equalsIgnoreCase (names.front().substring (stems.front().length())))
        {
            problem = "The files of one recording have to be of the same kind. " + names.front() + " and " + name + " aren't.";
            return {};
        }
    }

    if (names.size() < 2 || names.size() > maxChannels)
    {
        problem = "One recording can have up to " + juce::String (maxChannels) + " files, and that is " + juce::String (fileNames.size()) + ".";
        return {};
    }

    const auto told = toldApart (stems);
    const auto& parts = told.parts;
    Tracks tracks;
    tracks.name = joined (told.before, told.after);

    // Unlike an impulse response's, a recorder's inputs start at any number and can leave some out.
    if (std::all_of (parts.begin(), parts.end(), isNumber))
    {
        std::map<int, size_t> inputs;

        for (size_t n = 0; n < parts.size(); ++n)
            inputs.emplace (parts[n].getIntValue(), n);

        if (inputs.size() == parts.size())
        {
            for (const auto& [number, n] : inputs)
                tracks.files.push_back ({ n, 0 });

            // "Nave_Tr1" is of Nave.
            const auto start = told.before.trimCharactersAtEnd (" _-.");
            const auto word = std::max (start.lastIndexOfAnyOf (" _-."), -1) + 1;

            if (word > 0 && juce::StringArray { "tr", "trk", "track", "ch", "chan", "channel", "in", "input", "mic" }.contains (start.substring (word), true))
                tracks.name = joined (start.substring (0, word), told.after);

            tracks.bFormat = channelLayouts::bFormatNamed (tracks.name + ".wav");
            return tracks;
        }
    }

    if (const auto reading = readingOf (parts); reading.has_value() && reading->kind != Kind::trueStereo && reading->kind != Kind::numbered)
    {
        if (reading->kind != Kind::surround)
        {
            for (const auto n : reading->order)
                tracks.files.push_back ({ n, 1 });

            if (reading->kind == Kind::bFormat)
            {
                tracks.bFormat = channelLayouts::bFormatNamed (tracks.name + ".wav").value_or (AmbisonicFormat::fuMa);

                // W X Y Z is FuMa's order. AmbiX's is W Y Z X.
                if (tracks.bFormat == AmbisonicFormat::ambiX)
                    std::rotate (tracks.files.begin() + 1, tracks.files.begin() + 2, tracks.files.end());
            }

            return tracks;
        }

        // What is made of the recording says whose its channels are by their order alone.
        SpeakerLayout there;
        std::map<size_t, Tracks::Track> placed;

        for (const auto& file : reading->speakers)
            for (const auto type : file)
                there.push_back (channelLayouts::speakerFor (type).value_or (Speaker {}));

        const auto wanted = channelLayouts::fileLayout ({}, static_cast<int> (there.size()));
        SpeakerLayout inOrder;

        for (size_t n = 0; n < reading->order.size(); ++n)
        {
            const auto first = channelLayouts::speakerFor (reading->speakers[n].front()).value_or (Speaker {});
            const auto place = std::find (wanted.begin(), wanted.end(), first);
            placed[static_cast<size_t> (place - wanted.begin())] = { reading->order[n], reading->speakers[n].size() };
        }

        for (const auto& [place, track] : placed)
        {
            tracks.files.push_back (track);
            const auto at = static_cast<size_t> (std::find (reading->order.begin(), reading->order.end(), track.file) - reading->order.begin());

            for (const auto type : reading->speakers[at])
                inOrder.push_back (channelLayouts::speakerFor (type).value_or (Speaker {}));
        }

        if (! wanted.empty() && inOrder == wanted)
            return tracks;

        problem = "Microphones for those speakers don't make a layout Drenched can capture. Load those for stereo, quad, 5.0, 5.1, 7.0, 7.1, 7.1.2 or 7.1.4.";
        return {};
    }

    problem = problemWithSpeakers (parts, names);

    if (problem.isEmpty())
        problem = "Drenched can't tell from their names which microphone each file is. Name them alike but for a number or the side, such as Nave 1 and Nave 2, or Nave L and Nave R.";

    return {};
}

std::unique_ptr<juce::AudioFormatReader> join (std::vector<std::unique_ptr<juce::AudioFormatReader>> readers)
{
    return std::make_unique<JoinedReader> (std::move (readers));
}

} // namespace drenched::splitFiles
