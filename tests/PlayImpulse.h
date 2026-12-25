#pragma once

#include <drenched/ConvolutionReverb.h>
#include <drenched/KernelBuilder.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace testing
{
    /** What each of the request's outputs plays, fully wet, for an impulse into one input:
        built by a KernelBuilder and played through a ConvolutionReverb with as many inputs
        as outputs, `seconds` long. Silent if nothing was built. */
    inline std::vector<std::vector<float>> playImpulse (const drenched::ImpulseResponseRequest& request, std::size_t input, double seconds)
    {
        drenched::ConvolutionReverb reverb;
        reverb.prepare (request.sampleRate, request.outputs, request.outputs);
        drenched::KernelBuilder builder (reverb);
        builder.buildNow (request);

        const auto length = static_cast<std::size_t> (seconds * request.sampleRate);
        std::vector<std::vector<float>> channels (request.outputs.size(), std::vector<float> (length, 0.0f));
        channels[input][0] = 1.0f;
        drenched::ReverbControls controls;
        controls.mix = 1.0f;

        for (std::size_t pos = 0; pos < length; pos += 256)
        {
            std::vector<float*> block;

            for (auto& channel : channels)
                block.push_back (channel.data() + pos);

            reverb.process (block.data(), block.size(), std::min<std::size_t> (256, length - pos), controls);
        }

        return channels;
    }
}
