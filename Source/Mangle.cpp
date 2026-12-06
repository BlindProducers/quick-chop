#include "Mangle.h"
#include "SeededRandom.h"
#include <cmath>
#include <vector>

namespace
{
    constexpr float twoPi = 6.28318530717958647692f;

    using Rng = SeededRandom;

    bool cancelled (const std::function<bool()>& c) { return c && c(); }

    // Cascade of identical second order allpass filters. Every stage delays frequencies
    // around the chosen frequency more than the rest, which turns hits into chirps.
    bool disperse (float* data, int n, double sampleRate, int stages, float freq,
                   const std::function<bool()>& shouldCancel)
    {
        const double w0 = juce::MathConstants<double>::twoPi * juce::jlimit (20.0, sampleRate * 0.45, (double) freq) / sampleRate;
        const double alpha = std::sin (w0) / (2.0 * 0.70710678);
        const double cosw = std::cos (w0);
        const double a0 = 1.0 + alpha;
        const double b0 = (1.0 - alpha) / a0, b1 = (-2.0 * cosw) / a0, b2 = (1.0 + alpha) / a0;
        const double a1 = b1, a2 = b0;

        for (int s = 0; s < stages; ++s)
        {
            if (cancelled (shouldCancel))
                return false;

            double z1 = 0.0, z2 = 0.0;

            for (int i = 0; i < n; ++i)
            {
                const double x = data[i];
                const double y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                data[i] = (float) y;
            }
        }

        return true;
    }

    // Short time Fourier transform processing of one channel.
    bool spectral (const float* in, float* out, int n, double sampleRate, const MangleSettings& s, int channel,
                   const std::vector<int>& permutation, const std::function<bool()>& shouldCancel)
    {
        const int fftOrder = juce::jlimit (9, 15, s.windowOrder);
        const int fftSize = 1 << fftOrder;
        const int hopSize = fftSize / 4;
        const int numBins = fftSize / 2 + 1;
        juce::dsp::FFT fft (fftOrder);

        std::vector<float> window ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (twoPi * (float) i / (float) fftSize));

        const int padded = n + 2 * fftSize;
        std::vector<float> input ((size_t) padded, 0.0f), output ((size_t) padded, 0.0f);
        std::copy (in, in + n, input.begin() + fftSize);

        const int numFrames = (padded - fftSize) / hopSize + 1;

        std::vector<float> data ((size_t) fftSize * 2);
        std::vector<float> mag ((size_t) numBins), phs ((size_t) numBins);
        std::vector<float> tmpMag ((size_t) numBins), tmpPhs ((size_t) numBins);
        std::vector<float> freezeMag ((size_t) numBins, 0.0f), freezePhs ((size_t) numBins, 0.0f);
        std::vector<float> prevMag ((size_t) numBins, 0.0f), prevPhs ((size_t) numBins, 0.0f);
        std::vector<float> advance ((size_t) numBins);
        std::vector<float> cep, envLog, logMag, shiftedEnv, prefix;
        std::vector<float> lifter;

        if (s.cepstral)
        {
            cep.assign ((size_t) fftSize * 2, 0.0f);
            envLog.assign ((size_t) numBins, 0.0f);
            logMag.assign ((size_t) numBins, 0.0f);
            shiftedEnv.assign ((size_t) numBins, 0.0f);
            lifter.assign ((size_t) numBins, 0.0f);

            // Smooth low pass in quefrency, flat up to the cut off and fading out to twice that.
            const float q = juce::jlimit (2.0f, (float) fftSize * 0.2f, (float) (s.envelopeDetailMs * 0.001 * sampleRate));
            for (int k = 0; k < numBins; ++k)
                lifter[(size_t) k] = (float) k <= q ? 1.0f : ((float) k >= 2.0f * q ? 0.0f
                                         : 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * ((float) k - q) / q));
        }

        if (s.blur)
            prefix.assign ((size_t) numBins + 1, 0.0f);

        for (int k = 0; k < numBins; ++k)
            advance[(size_t) k] = twoPi * (float) k * (float) hopSize / (float) fftSize;

        const int freezeFrames = juce::jmax (1, juce::roundToInt (s.freezeMs * 0.001 * sampleRate / hopSize));
        const float smearDecay = std::exp (-(float) hopSize / juce::jmax (1.0f, (float) (s.smearMs * 0.001 * sampleRate)));
        const int shiftBins = juce::roundToInt (s.shiftHz / (sampleRate / fftSize));
        const float blurRatio = std::pow (2.0f, juce::jlimit (0.01f, 24.0f, s.blurSemitones) / 24.0f) - 1.0f;
        const float envMean = 1.0f / (float) numBins;
        const float formantRatio = std::pow (2.0f, juce::jlimit (-24.0f, 24.0f, s.formantSemitones) / 12.0f);
        const float gateRatio = juce::Decibels::decibelsToGain (s.gateDb, -100.0f);
        Rng rng (0x9E3779B9u + (juce::uint32) channel * 7919u);

        for (int f = 0; f < numFrames; ++f)
        {
            if ((f & 63) == 0 && cancelled (shouldCancel))
                return false;

            const int pos = f * hopSize;

            for (int i = 0; i < fftSize; ++i)
                data[(size_t) i] = input[(size_t) (pos + i)] * window[(size_t) i];

            std::fill (data.begin() + fftSize, data.end(), 0.0f);
            fft.performRealOnlyForwardTransform (data.data(), true);

            for (int k = 0; k < numBins; ++k)
            {
                const float re = data[(size_t) (2 * k)], im = data[(size_t) (2 * k + 1)];
                mag[(size_t) k] = std::sqrt (re * re + im * im);
                phs[(size_t) k] = std::atan2 (im, re);
            }

            if (s.mirror)
            {
                std::reverse (mag.begin(), mag.end());
                std::reverse (phs.begin(), phs.end());
            }

            if (s.shift && shiftBins != 0)
            {
                for (int k = 0; k < numBins; ++k)
                {
                    const int src = k - shiftBins;
                    const bool ok = src >= 0 && src < numBins;
                    tmpMag[(size_t) k] = ok ? mag[(size_t) src] : 0.0f;
                    tmpPhs[(size_t) k] = ok ? phs[(size_t) src] : 0.0f;
                }
                mag.swap (tmpMag);
                phs.swap (tmpPhs);
            }

            if (s.scramble)
            {
                for (int k = 0; k < numBins; ++k)
                {
                    const int src = permutation[(size_t) k];
                    tmpMag[(size_t) k] = mag[(size_t) src];
                    tmpPhs[(size_t) k] = phs[(size_t) src];
                }
                mag.swap (tmpMag);
                phs.swap (tmpPhs);
            }

            if (s.blur)
            {
                // Average the power of neighbouring bins over a window that grows with frequency,
                // so low notes are blurred as little (in musical terms) as high ones.
                prefix[0] = 0.0f;
                for (int k = 0; k < numBins; ++k)
                    prefix[(size_t) k + 1] = prefix[(size_t) k] + mag[(size_t) k] * mag[(size_t) k];

                auto cumulative = [&] (float x)   // integral of the power over [-0.5, x]
                {
                    const float p = juce::jlimit (0.0f, (float) numBins, x + 0.5f);
                    const int i = juce::jmin (numBins - 1, (int) p);
                    return prefix[(size_t) i] + (prefix[(size_t) i + 1] - prefix[(size_t) i]) * (p - (float) i);
                };

                for (int k = 0; k < numBins; ++k)
                {
                    const float h = blurRatio * (float) k;
                    const float lo = juce::jmax (-0.5f, (float) k - h - 0.5f);
                    const float hi = juce::jmin ((float) numBins - 0.5f, (float) k + h + 0.5f);
                    const float width = hi - lo;
                    tmpMag[(size_t) k] = width > 1.0e-6f ? std::sqrt (juce::jmax (0.0f, (cumulative (hi) - cumulative (lo)) / width)) : mag[(size_t) k];

                    // Bins that only gained level from their neighbours get random phases. This turns
                    // the widened partial into a soft band of sound instead of a short pulse, while
                    // the strong bin in the middle keeps its own phase and so the pitch.
                    const float share = tmpMag[(size_t) k] > 1.0e-12f ? juce::jmin (1.0f, mag[(size_t) k] / tmpMag[(size_t) k]) : 1.0f;
                    phs[(size_t) k] += (1.0f - share * share) * (rng.nextFloat() * 2.0f - 1.0f) * (twoPi * 0.5f);
                }
                mag.swap (tmpMag);
            }

            if (s.cepstral)
            {
                const float frameMax = *std::max_element (mag.begin(), mag.end());

                if (frameMax > 1.0e-7f)
                {
                    const float floorLevel = frameMax * 1.0e-5f;

                    // Real cepstrum of the log spectrum (a real, even signal).
                    std::fill (cep.begin(), cep.end(), 0.0f);
                    for (int k = 0; k < numBins; ++k)
                    {
                        logMag[(size_t) k] = std::log (juce::jmax (mag[(size_t) k], floorLevel));
                        cep[(size_t) k] = logMag[(size_t) k];
                        if (k > 0 && k < numBins - 1)
                            cep[(size_t) (fftSize - k)] = logMag[(size_t) k];
                    }

                    fft.performRealOnlyForwardTransform (cep.data(), true);

                    // Keep only the low quefrencies, which describe the smooth envelope.
                    const float scale = 1.0f / (float) fftSize;
                    std::vector<float>& lowCep = tmpPhs; // reuse a scratch buffer of numBins floats
                    for (int k = 0; k < numBins; ++k)
                        lowCep[(size_t) k] = cep[(size_t) (2 * k)] * scale * lifter[(size_t) k];

                    std::fill (cep.begin(), cep.end(), 0.0f);
                    for (int k = 0; k < numBins; ++k)
                    {
                        cep[(size_t) k] = lowCep[(size_t) k];
                        if (k > 0 && k < numBins - 1)
                            cep[(size_t) (fftSize - k)] = lowCep[(size_t) k];
                    }

                    fft.performRealOnlyForwardTransform (cep.data(), true);

                    float meanEnv = 0.0f;
                    for (int k = 0; k < numBins; ++k)
                    {
                        envLog[(size_t) k] = cep[(size_t) (2 * k)];
                        meanEnv += envLog[(size_t) k];
                    }
                    meanEnv *= envMean;

                    // Move the envelope along the frequency axis. The harmonics stay where they are.
                    for (int k = 0; k < numBins; ++k)
                    {
                        const float srcPos = (float) k / formantRatio;
                        const int i0 = juce::jlimit (0, numBins - 1, (int) srcPos);
                        const int i1 = juce::jmin (numBins - 1, i0 + 1);
                        const float fr = juce::jlimit (0.0f, 1.0f, srcPos - (float) i0);
                        shiftedEnv[(size_t) k] = srcPos >= (float) (numBins - 1) ? envLog[(size_t) (numBins - 1)]
                                                                                  : envLog[(size_t) i0] * (1.0f - fr) + envLog[(size_t) i1] * fr;
                    }

                    for (int k = 0; k < numBins; ++k)
                    {
                        const float fine = logMag[(size_t) k] - envLog[(size_t) k];
                        const float env = meanEnv + s.envelopeDepth * (shiftedEnv[(size_t) k] - meanEnv);
                        const float value = env + s.fineDepth * fine;
                        mag[(size_t) k] = std::exp (juce::jlimit (-60.0f, 60.0f, value));
                    }
                }
            }

            if (s.diffuse)
                for (int k = 0; k < numBins; ++k)
                    phs[(size_t) k] += s.diffuseAmount * (rng.nextFloat() * 2.0f - 1.0f) * (twoPi * 0.5f);

            if (s.freeze)
            {
                // Count groups from the frame centred on the first sample, so the first
                // snapshot is taken of the sample itself and not of the silent padding.
                const int relative = f - (fftSize / 2) / hopSize;
                const int step = relative < 0 ? 0 : relative % freezeFrames;

                if (step == 0)
                {
                    freezeMag = mag;
                    freezePhs = phs;
                }

                for (int k = 0; k < numBins; ++k)
                {
                    const float held = freezeMag[(size_t) k];
                    mag[(size_t) k] = s.freezeMix * held + (1.0f - s.freezeMix) * mag[(size_t) k];

                    if (s.freezeMix > 0.5f)
                        phs[(size_t) k] = freezePhs[(size_t) k] + (float) step * advance[(size_t) k];
                }
            }

            if (s.smear)
            {
                for (int k = 0; k < numBins; ++k)
                {
                    const float held = prevMag[(size_t) k] * smearDecay;

                    if (mag[(size_t) k] < held)
                    {
                        mag[(size_t) k] = held;
                        phs[(size_t) k] = prevPhs[(size_t) k] + advance[(size_t) k];
                    }

                    prevMag[(size_t) k] = mag[(size_t) k];
                    prevPhs[(size_t) k] = phs[(size_t) k];
                }
            }

            if (s.gate)
            {
                const float peak = *std::max_element (mag.begin(), mag.end());
                const float threshold = peak * gateRatio;

                for (auto& m : mag)
                    if (m < threshold)
                        m = 0.0f;
            }

            if (s.crush)
            {
                for (auto& m : mag)
                {
                    if (m <= 1.0e-9f)
                        continue;

                    const float db = 20.0f * std::log10 (m);
                    m = std::pow (10.0f, std::round (db / s.crushDb) * s.crushDb * 0.05f);
                }
            }

            for (int k = 0; k < numBins; ++k)
            {
                data[(size_t) (2 * k)] = mag[(size_t) k] * std::cos (phs[(size_t) k]);
                data[(size_t) (2 * k + 1)] = (k == 0 || k == numBins - 1) ? 0.0f : mag[(size_t) k] * std::sin (phs[(size_t) k]);
            }

            fft.performRealOnlyInverseTransform (data.data());

            // Square root Hann analysis and synthesis windows at 75 percent overlap add up to 2.
            for (int i = 0; i < fftSize; ++i)
                output[(size_t) (pos + i)] += data[(size_t) i] * window[(size_t) i] * 0.5f;
        }

        std::copy (output.begin() + fftSize, output.begin() + fftSize + n, out);
        return true;
    }

    float peakOf (const juce::AudioBuffer<float>& b)
    {
        return b.getMagnitude (0, b.getNumSamples());
    }
}

namespace Mangle
{
    std::shared_ptr<SampleData> process (const SampleData& source, const MangleSettings& s,
                                         const std::function<bool()>& shouldCancel)
    {
        if (! s.anyActive())
            return nullptr;

        auto result = std::make_shared<SampleData>();
        result->buffer.makeCopyOf (source.buffer);
        result->sampleRate = source.sampleRate;
        result->file = source.file;

        const int n = source.numSamples();
        const int channels = source.numChannels();

        // Allpass dispersion comes first, it works in the time domain.
        if (s.disperse)
            for (int c = 0; c < channels; ++c)
                if (! disperse (result->buffer.getWritePointer (c), n, source.sampleRate,
                                juce::jlimit (1, 256, s.disperseStages), s.disperseFreq, shouldCancel))
                    return nullptr;

        if (s.anySpectral())
        {
            // The scramble permutation is the same for every channel so the stereo image survives.
            const int numBins = (1 << juce::jlimit (9, 15, s.windowOrder)) / 2 + 1;
            std::vector<int> permutation ((size_t) numBins);
            for (int k = 0; k < numBins; ++k)
                permutation[(size_t) k] = k;

            Rng rng (0xC0FFEEu);
            const int width = juce::jlimit (1, 8192, juce::roundToInt ((float) s.scrambleWidth * std::ldexp (1.0f, juce::jlimit (9, 15, s.windowOrder) - 11)));

            for (int k = 1; k < numBins - 1; ++k)
            {
                const int j = juce::jlimit (1, numBins - 2, k + (int) (rng.next() % (juce::uint32) (2 * width + 1)) - width);
                std::swap (permutation[(size_t) k], permutation[(size_t) j]);
            }

            for (int c = 0; c < channels; ++c)
            {
                std::vector<float> copy (result->buffer.getReadPointer (c), result->buffer.getReadPointer (c) + n);

                if (! spectral (copy.data(), result->buffer.getWritePointer (c), n, source.sampleRate, s, c,
                                permutation, shouldCancel))
                    return nullptr;
            }
        }

        // Keep the loudness of the original so that no setting can suddenly blast.
        const float srcPeak = peakOf (source.buffer);
        const float wetPeak = peakOf (result->buffer);

        if (wetPeak > 1.0e-6f && srcPeak > 0.0f)
            result->buffer.applyGain (juce::jmin (64.0f, srcPeak / wetPeak));

        if (s.mix < 0.999f)
        {
            for (int c = 0; c < channels; ++c)
            {
                auto* wet = result->buffer.getWritePointer (c);
                const auto* dry = source.buffer.getReadPointer (c);

                for (int i = 0; i < n; ++i)
                    wet[i] = dry[i] * (1.0f - s.mix) + wet[i] * s.mix;
            }
        }

        return result;
    }
}

bool& MangleSettings::enabled (MangleEffect e) noexcept
{
    switch (e)
    {
        case MangleEffect::diffuse:  return diffuse;
        case MangleEffect::disperse: return disperse;
        case MangleEffect::freeze:   return freeze;
        case MangleEffect::scramble: return scramble;
        case MangleEffect::shift:    return shift;
        case MangleEffect::blur:     return blur;
        case MangleEffect::cepstral: return cepstral;
        case MangleEffect::smear:    return smear;
        case MangleEffect::gate:     return gate;
        case MangleEffect::crush:    return crush;
        case MangleEffect::mirror:   break;
    }

    return mirror;
}

bool RandomEffects::picksFor (int slice) const noexcept
{
    return SeededRandom::forStream (seed, (juce::uint32) slice).nextFloat() < sliceChance;
}

MangleSettings RandomEffects::forSlice (const MangleSettings& base, int slice) const
{
    auto settings = base;

    if (! picksFor (slice))
        return settings;

    auto rng = SeededRandom::forStream (seed, (juce::uint32) slice);
    rng.next();   // the number picksFor used

    // The included effects that are not on already, shuffled only as far as needed.
    std::array<MangleEffect, numMangleEffects> candidates {};
    int count = 0;

    for (int i = 0; i < numMangleEffects; ++i)
        if (include[(size_t) i] && ! settings.enabled ((MangleEffect) i))
            candidates[(size_t) count++] = (MangleEffect) i;

    for (int k = 0; k < juce::jmin (perSlice, count); ++k)
    {
        std::swap (candidates[(size_t) k], candidates[(size_t) (k + rng.nextInt (count - k))]);
        settings.enabled (candidates[(size_t) k]) = true;
    }

    return settings;
}

namespace Mangle
{
    std::shared_ptr<SampleData> processRegions (const SampleData& source, const std::vector<MangleRegion>& regions,
                                                const std::function<bool()>& shouldCancel)
    {
        const juce::int64 n = source.numSamples();

        if (regions.size() == 1 && regions.front().start <= 0 && regions.front().end >= n)
            return process (source, regions.front().settings, shouldCancel);

        auto result = std::make_shared<SampleData>();
        result->buffer.makeCopyOf (source.buffer);
        result->sampleRate = source.sampleRate;
        result->file = source.file;

        SampleData part;
        part.sampleRate = source.sampleRate;
        bool rendered = false;

        for (const auto& region : regions)
        {
            if (cancelled (shouldCancel))
                return nullptr;

            const int start = (int) juce::jlimit<juce::int64> (0, n, region.start);
            const int length = (int) juce::jlimit<juce::int64> (0, n, region.end) - start;

            if (length < 2 || ! region.settings.anyActive())
                continue;

            part.buffer.setSize (source.numChannels(), length, false, false, true);

            for (int c = 0; c < source.numChannels(); ++c)
                part.buffer.copyFrom (c, 0, source.buffer, c, start, length);

            auto wet = process (part, region.settings, shouldCancel);

            if (wet == nullptr)
                return nullptr;

            for (int c = 0; c < source.numChannels(); ++c)
                result->buffer.copyFrom (c, start, wet->buffer, c, 0, length);

            rendered = true;
        }

        return rendered ? result : nullptr;
    }
}
