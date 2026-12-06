#pragma once

#include <juce_core/juce_core.h>
#include <array>

// One step of the sequencer's pattern.
struct PatternStep
{
    int slice = -1;        // slice index, or -1 for a rest
    int velocity = 100;    // percent, 1 to 100
    int hits = 1;          // times the step plays its slice, 1 to 4, spread evenly over the step

    bool isRest() const noexcept { return slice < 0; }

    bool operator== (const PatternStep& o) const noexcept { return slice == o.slice && velocity == o.velocity && hits == o.hits; }
    bool operator!= (const PatternStep& o) const noexcept { return ! (*this == o); }

    // Packed into one word, so the audio thread reads a step atomically.
    juce::uint32 pack() const noexcept
    {
        return (juce::uint32) (slice + 1) | ((juce::uint32) velocity << 8) | ((juce::uint32) hits << 16);
    }

    static PatternStep unpack (juce::uint32 w) noexcept
    {
        PatternStep s;
        s.slice = (int) (w & 0xffu) - 1;
        s.velocity = juce::jlimit (1, 100, (int) ((w >> 8) & 0xffu));
        s.hits = juce::jlimit (1, 4, (int) ((w >> 16) & 0xfu));
        return s;
    }
};

constexpr int maxPatternSteps = 32;
using Pattern = std::array<PatternStep, maxPatternSteps>;

struct GrooveSettings
{
    juce::uint32 seed = 1;
    int sliceCount = 16;
    float variety = 0.5f;   // 0 to 1: how many different slices the motifs use, from 1 to 8
    float rests = 0.2f;     // 0 to 1
    float repeats = 0.1f;   // 0 to 1: how often a step plays more than one hit
    float accents = 0.5f;   // 0 to 1: how much softer the offbeats are than the beats
};

// Makes a 32 step pattern from short motifs of four steps, arranged in sections such as A A B A.
// The second 16 steps repeat the arrangement and end with a fill. The same settings always give
// the same pattern, and each setting changes only its own part of it.
Pattern makeGroove (const GrooveSettings& settings);
