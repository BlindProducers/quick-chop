#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

// A loaded sample. Immutable once created, shared between threads.
struct SampleData
{
    juce::AudioBuffer<float> buffer;   // 1 or 2 channels
    double sampleRate = 44100.0;
    juce::File file;

    int numSamples() const noexcept  { return buffer.getNumSamples(); }
    int numChannels() const noexcept { return buffer.getNumChannels(); }
    double lengthSeconds() const noexcept { return sampleRate > 0 ? numSamples() / sampleRate : 0.0; }
};
