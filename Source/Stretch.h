#pragma once

#include "SampleData.h"
#include <functional>
#include <memory>

// How the whole sample is stretched before it is sliced: a new length and a pitch shift, each
// independent of the other.
struct StretchSettings
{
    double lengthFactor = 1.0;      // new length over the original's, 0.25 to 4
    float semitones = 0.0f;         // pitch shift, -24 to 24

    bool active() const noexcept;

    // Exactly the same settings, which render exactly the same copy.
    bool operator== (const StretchSettings& o) const noexcept
    {
        return std::equal_to<double>() (lengthFactor, o.lengthFactor) && std::equal_to<float>() (semitones, o.semitones);
    }

    static constexpr double minFactor = 0.25, maxFactor = 4.0;
};

namespace Stretch
{
    // The length in samples of a sample of numSamples once stretched.
    int outputLength (int numSamples, const StretchSettings& settings) noexcept;

    // Renders the stretched copy with Signalsmith Stretch, or returns nullptr if shouldCancel returned true.
    // The same input and settings always give the same result.
    std::shared_ptr<SampleData> process (const SampleData& source, const StretchSettings& settings,
                                         const std::function<bool()>& shouldCancel = {});
}
