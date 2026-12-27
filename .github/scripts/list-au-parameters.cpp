// Prints the number of each of an Audio Unit's parameters, one a line, in the order it lists them
// to a host. auval prints the same parameters folder by folder, which hides that order.
//
// Usage: list-au-parameters <type> <subtype> <manufacturer>, such as aufx Drn1 Drnc

#include <AudioToolbox/AudioToolbox.h>

#include <cstdio>
#include <string_view>
#include <vector>

namespace
{
    /** The number macOS keeps for a code of four letters. */
    OSType numberOf (std::string_view code)
    {
        OSType number = 0;

        for (const auto letter : code)
            number = (number << 8) | static_cast<unsigned char> (letter);

        return number;
    }

    int stop (const char* why, OSStatus status = noErr)
    {
        std::fprintf (stderr, "%s (%d)\n", why, static_cast<int> (status));
        return 1;
    }
}

int main (int numArguments, char** arguments)
{
    if (numArguments != 4)
        return stop ("Usage: list-au-parameters <type> <subtype> <manufacturer>");

    const AudioComponentDescription wanted { numberOf (arguments[1]), numberOf (arguments[2]), numberOf (arguments[3]), 0, 0 };
    const auto component = AudioComponentFindNext (nullptr, &wanted);

    if (component == nullptr)
        return stop ("No such Audio Unit is installed");

    AudioUnit unit = nullptr;

    if (const auto status = AudioComponentInstanceNew (component, &unit); status != noErr)
        return stop ("The Audio Unit didn't open", status);

    UInt32 bytes = 0;

    if (const auto status = AudioUnitGetPropertyInfo (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &bytes, nullptr);
        status != noErr)
        return stop ("The Audio Unit didn't say how long its list is", status);

    std::vector<AudioUnitParameterID> parameters (bytes / sizeof (AudioUnitParameterID));

    if (const auto status = AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, parameters.data(), &bytes);
        status != noErr)
        return stop ("The Audio Unit didn't give its list", status);

    for (const auto parameter : parameters)
        std::printf ("%u\n", static_cast<unsigned int> (parameter));

    AudioComponentInstanceDispose (unit);
    return 0;
}
