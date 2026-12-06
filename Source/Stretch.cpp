#include "Stretch.h"

#include "signalsmith-stretch/signalsmith-stretch.h"
#include <algorithm>
#include <cmath>

bool StretchSettings::active() const noexcept
{
    return std::abs (lengthFactor - 1.0) > 1.0e-6 || std::abs (semitones) > 1.0e-3f;
}

namespace Stretch
{
int outputLength (int numSamples, const StretchSettings& settings) noexcept
{
    const double factor = std::clamp (settings.lengthFactor, StretchSettings::minFactor, StretchSettings::maxFactor);
    return std::max (1, (int) std::lround (numSamples * factor));
}

std::shared_ptr<SampleData> process (const SampleData& source, const StretchSettings& settings,
                                     const std::function<bool()>& shouldCancel)
{
    const int channels = source.numChannels();
    const int inLength = source.numSamples();
    const int outLength = outputLength (inLength, settings);

    // A fixed seed, so the same settings always render the same samples.
    signalsmith::stretch::SignalsmithStretch<float> stretch (1);
    stretch.presetDefault (channels, (float) source.sampleRate);
    stretch.setTransposeSemitones (settings.semitones);

    // Input samples per output sample. A sample shorter than the stretcher's first read is padded with
    // silence, and the copy cut back to its length at the end.
    const double rate = (double) inLength / outLength;
    const int seekLength = stretch.outputSeekLength ((float) rate);
    const int paddedIn = std::max (inLength, 2 * seekLength);
    const int paddedOut = paddedIn == inLength ? outLength : (int) std::lround (paddedIn / rate);

    juce::AudioBuffer<float> padded;
    const auto* input = &source.buffer;

    if (paddedIn > inLength)
    {
        padded.setSize (channels, paddedIn);
        padded.clear();

        for (int c = 0; c < channels; ++c)
            padded.copyFrom (c, 0, source.buffer, c, 0, inLength);

        input = &padded;
    }

    auto result = std::make_shared<SampleData>();
    result->buffer.setSize (channels, paddedOut);
    result->buffer.clear();
    result->sampleRate = source.sampleRate;
    result->file = source.file;

    const float* in[2] = {};
    float* out[2] = {};

    auto inputAt = [&] (int offset) -> const float* const*
    {
        for (int c = 0; c < channels; ++c)
            in[c] = input->getReadPointer (c, offset);
        return in;
    };

    auto outputAt = [&] (int offset) -> float* const*
    {
        for (int c = 0; c < channels; ++c)
            out[c] = result->buffer.getWritePointer (c, offset);
        return out;
    };

    // As SignalsmithStretch::exact() does, in parts so a render can stop between them: the seek lines the
    // output's start up with the input's, the middle follows, and the flush puts the last input sample on
    // the last output sample.
    stretch.outputSeek (inputAt (0), seekLength);

    const int middleIn = paddedIn - seekLength;
    const int middleOut = (int) (paddedOut - seekLength / rate);
    const int part = std::max (1, (int) source.sampleRate);    // about a second of input

    for (int done = 0; done < middleIn;)
    {
        if (shouldCancel && shouldCancel())
            return nullptr;

        const int next = std::min (middleIn, done + part);
        const auto outFrom = (int) ((juce::int64) middleOut * done / middleIn);
        const auto outTo = (int) ((juce::int64) middleOut * next / middleIn);
        stretch.process (inputAt (seekLength + done), next - done, outputAt (outFrom), outTo - outFrom);
        done = next;
    }

    stretch.flush (outputAt (middleOut), paddedOut - middleOut, (float) rate);

    if (paddedOut != outLength)
        result->buffer.setSize (channels, outLength, true);

    return result;
}
}
