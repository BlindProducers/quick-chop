#pragma once

#include <juce_core/juce_core.h>

// Random numbers that are the same on every computer for the same seed, so a project always
// renders the same. No allocation, so they are safe on the audio thread.
struct SeededRandom
{
    explicit SeededRandom (juce::uint32 seed) noexcept : state (seed != 0 ? seed : 1u) {}

    // Unrelated numbers for each stream (such as each slice) of one seed.
    static SeededRandom forStream (juce::uint32 seed, juce::uint32 stream) noexcept
    {
        return SeededRandom (mix (seed ^ mix (stream + 0x9E3779B9u)));
    }

    juce::uint32 next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    float nextFloat() noexcept { return (float) (next() >> 8) * (1.0f / 16777216.0f); }                 // [0, 1)
    int nextInt (int limit) noexcept { return (int) (((juce::uint64) next() * (juce::uint64) limit) >> 32); } // [0, limit)

private:
    static juce::uint32 mix (juce::uint32 h) noexcept
    {
        h ^= h >> 16;
        h *= 0x85EBCA6Bu;
        h ^= h >> 13;
        h *= 0xC2B2AE35u;
        h ^= h >> 16;
        return h;
    }

    juce::uint32 state;
};
