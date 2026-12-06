#pragma once

#include "SampleData.h"
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <functional>
#include <memory>
#include <vector>

// The effects that can be switched on and off, in the order the randomizer lists them.
enum class MangleEffect { diffuse, disperse, freeze, scramble, shift, blur, cepstral, smear, gate, crush, mirror };
constexpr int numMangleEffects = 11;

// Settings for the mangle section. The effects are applied offline to a copy of the
// loaded sample, so they add no latency and almost no CPU cost while playing.
struct MangleSettings
{
    float mix = 1.0f;                 // 0 to 1, dry/wet

    bool disperse = false;            // chain of allpass filters (phase dispersion)
    int disperseStages = 24;
    float disperseFreq = 800.0f;      // Hz

    bool mirror = false;              // flip the spectrum upside down
    bool shift = false;               // move every bin up or down
    float shiftHz = 200.0f;
    bool scramble = false;            // shuffle bins with their neighbours
    int scrambleWidth = 16;           // bins
    bool diffuse = false;             // random phase per bin and frame
    float diffuseAmount = 1.0f;       // 0 to 1
    bool freeze = false;              // hold the spectrum, grab a new one every freezeMs
    float freezeMs = 250.0f;
    float freezeMix = 1.0f;           // 0 to 1
    bool smear = false;               // spectral peaks ring on after they happened
    float smearMs = 300.0f;
    bool gate = false;                // keep only bins close to the loudest one
    float gateDb = -30.0f;
    bool crush = false;               // quantise bin levels in decibel steps
    float crushDb = 6.0f;

    int windowOrder = 11;             // spectral window is 2^windowOrder samples, 9 to 15 (default 2048)

    bool blur = false;                // smooth levels across neighbouring bins, widening every partial
    float blurSemitones = 1.0f;       // total width, scales with frequency

    bool cepstral = false;            // split spectrum into envelope (timbre) and fine structure (pitch)
    float formantSemitones = 5.0f;    // move the envelope up or down, the pitch stays
    float envelopeDepth = 1.0f;       // 0 flat, 1 original, 2 exaggerated
    float fineDepth = 1.0f;           // 0 no harmonic detail, 1 original, 2 exaggerated
    float envelopeDetailMs = 1.5f;    // quefrency cut off between envelope and fine structure

    bool anySpectral() const noexcept { return mirror || shift || scramble || diffuse || freeze || smear || gate || crush || blur || cepstral; }
    bool anyActive() const noexcept   { return mix > 0.001f && (disperse || anySpectral()); }

    // The on and off switch of one effect.
    bool& enabled (MangleEffect e) noexcept;
    bool enabled (MangleEffect e) const noexcept { return const_cast<MangleSettings&> (*this).enabled (e); }
};

// Picks effects for each slice at random. The same seed always picks the same effects, and a
// slice keeps its effects when the number of slices changes.
struct RandomEffects
{
    std::array<bool, numMangleEffects> include {};   // the effects it may pick
    int perSlice = 2;                                  // effects added to a slice that gets any
    float sliceChance = 1.0f;                          // share of slices that get effects, 0 to 1
    juce::uint32 seed = 1;

    // Whether the slice gets random effects, as Slices with effects decides.
    bool picksFor (int slice) const noexcept;

    // The settings of one slice: base, with the effects picked for this slice switched on as well.
    MangleSettings forSlice (const MangleSettings& base, int slice) const;
};

// A stretch of the sample rendered with its own settings.
struct MangleRegion
{
    juce::int64 start = 0, end = 0;
    MangleSettings settings;
};

namespace Mangle
{
    // Returns the processed copy (same length and format as the source), or nullptr if
    // shouldCancel returned true. When no effect is active it returns nullptr as well,
    // callers should check settings.anyActive() first.
    std::shared_ptr<SampleData> process (const SampleData& source, const MangleSettings& settings,
                                         const std::function<bool()>& shouldCancel = {});

    // Renders each region on its own, as if it were a sample of its own. The rest of the copy
    // stays as it was. Returns nullptr if shouldCancel returned true or no region has an active effect.
    std::shared_ptr<SampleData> processRegions (const SampleData& source, const std::vector<MangleRegion>& regions,
                                                const std::function<bool()>& shouldCancel = {});
}
