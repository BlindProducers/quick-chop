#include "GlobalEffects.h"

#include <algorithm>
#include <cmath>

namespace globalfx
{
namespace
{
    constexpr double pi = 3.14159265358979323846;

    struct SvfOut { float low, band; };

    inline SvfOut run (Svf& s, const SvfCoeffs& c, float x) noexcept
    {
        const float v3 = x - s.ic2;
        const float v1 = c.a1 * s.ic1 + c.a2 * v3;
        const float v2 = s.ic2 + c.a2 * s.ic1 + c.a3 * v3;
        s.ic1 = 2.0f * v1 - s.ic1;
        s.ic2 = 2.0f * v2 - s.ic2;
        return { v2, v1 };
    }

    inline float highOf (const SvfCoeffs& c, float x, SvfOut o) noexcept { return x - c.k * o.band - o.low; }
    inline float highpass (Svf& s, const SvfCoeffs& c, float x) noexcept { return highOf (c, x, run (s, c, x)); }
    inline float lowpass (Svf& s, const SvfCoeffs& c, float x) noexcept { return run (s, c, x).low; }

    // Fast Walsh-Hadamard transforms, scaled so they keep the signal's energy.
    template <int size>
    inline void hadamard (float* x) noexcept
    {
        for (int h = 1; h < size; h *= 2)
            for (int i = 0; i < size; i += 2 * h)
                for (int j = i; j < i + h; ++j)
                {
                    const float a = x[j], b = x[j + h];
                    x[j] = a + b;
                    x[j + h] = a - b;
                }

        const float scale = 1.0f / std::sqrt ((float) size);

        for (int i = 0; i < size; ++i)
            x[i] *= scale;
    }

    // Fixed numbers for the reverb's delays and modulation, so it sounds the same everywhere.
    struct Numbers
    {
        std::uint32_t state = 0x2545F491u;

        float next() noexcept
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return (float) (state >> 8) * (1.0f / 16777216.0f);
        }

        template <typename Array>
        void shuffle (Array& a) noexcept
        {
            for (int i = (int) a.size() - 1; i > 0; --i)
                std::swap (a[(size_t) i], a[(size_t) std::min (i, (int) (next() * (float) (i + 1)))]);
        }
    };

    inline float onePoleCoef (double seconds, double sampleRate)
    {
        return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate)));
    }

    // A fade below this has ended.
    constexpr float fadeDone = 1.0e-4f;
}

void SvfCoeffs::set (double sampleRate, double hz, double q)
{
    setWarped (std::tan (pi * std::min (hz, sampleRate * 0.45) / sampleRate), q);
}

void SvfCoeffs::setWarped (double g, double q) noexcept
{
    k = (float) (1.0 / q);
    a1 = (float) (1.0 / (1.0 + g * (g + 1.0 / q)));
    a2 = (float) g * a1;
    a3 = (float) g * a2;
}

void Ring::prepare (int minLength)
{
    std::uint32_t size = 1;

    while (size < (std::uint32_t) minLength)
        size <<= 1;

    data.assign (size, 0.0f);
    mask = size - 1;
}

void Ring::clear() noexcept
{
    std::fill (data.begin(), data.end(), 0.0f);
}

//==============================================================================
void Echo::prepare (int maxDelaySamples)
{
    left.prepare (maxDelaySamples + 2);
    right.prepare (maxDelaySamples + 2);
    clear();
}

void Echo::clear() noexcept
{
    left.clear();
    right.clear();
    hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset();
}

// The echo lies whole + fraction samples back, between the samples whole and whole + 1 back. whole is
// at least 1.
inline void Echo::tick (float inL, float inR, float& outL, float& outR, std::uint32_t whole, float fraction,
                        float feedback, float pingPong, float filterMix, const SvfCoeffs& hp, const SvfCoeffs& lp) noexcept
{
    const std::uint32_t newer = (pos - whole) & left.mask, older = (pos - whole - 1) & left.mask;
    outL = left.data[newer] + fraction * (left.data[older] - left.data[newer]);
    outR = right.data[newer] + fraction * (right.data[older] - right.data[newer]);

    // Crossing a share of each side's feedback to the other side keeps the loop's gain as it is.
    const float mono = 0.5f * (inL + inR);
    float wl = inL + pingPong * (mono - inL) + feedback * (outL + pingPong * (outR - outL));
    float wr = (1.0f - pingPong) * inR + feedback * (outR + pingPong * (outL - outR));
    wl += filterMix * (lowpass (lpL, lp, highpass (hpL, hp, wl)) - wl);
    wr += filterMix * (lowpass (lpR, lp, highpass (hpR, hp, wr)) - wr);

    left.data[pos & left.mask] = wl;
    right.data[pos & right.mask] = wr;
    ++pos;
}

//==============================================================================
// Signal flow: pre-delay, a highpass and lowpass on the way in, a diffuser of 4 steps on 8 channels
// (left on even channels, right on odd ones; each step delays every channel by its own time, flips
// some polarities and mixes them with a Hadamard matrix), then 16 delay lines mixed by a Hadamard
// matrix. Each line's length drifts slowly with its own sine, read with cubic interpolation, which
// keeps the tail from ringing at fixed pitches. Per line, a gain sets the decay time, and a one-pole
// split makes the highs decay 2.5 times as fast. Two orthogonal sums of the lines give left and right.
namespace
{
    constexpr double preDelayMs = 18.0;
    constexpr double diffusionMs = 50.0;       // all four diffuser steps together
    constexpr double meanLineMs = 70.0;
    constexpr double modulationMs = 0.9;
    constexpr double dampingHz = 4500.0;
    constexpr float highDecayFactor = 2.5f;
    constexpr float inputScale = 0.5f;         // each diffuser channel feeds two lines
    constexpr float outputScale = 0.35f;       // at 4 s; other times are scaled by (4 s / time)^0.35
    constexpr float guardLimit = 0.5f;         // about -6 dBFS RMS

    inline float hermite (const Ring& r, std::uint32_t pos, float delay) noexcept
    {
        const auto whole = (std::uint32_t) delay;
        const float t = 1.0f - (delay - (float) whole);
        const float xm1 = r.data[(pos - whole - 2) & r.mask];
        const float x0 = r.data[(pos - whole - 1) & r.mask];
        const float x1 = r.data[(pos - whole) & r.mask];
        const float x2 = r.data[(pos - whole + 1) & r.mask];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    inline bool oddParity (unsigned v) noexcept
    {
        bool odd = false;

        for (; v != 0; v &= v - 1)
            odd = ! odd;

        return odd;
    }
}

void Reverb::prepare (double sampleRate)
{
    sr = sampleRate;
    auto samples = [this] (double ms) { return ms * 0.001 * sr; };
    Numbers numbers;

    preDelay = (std::uint32_t) std::max (1.0, std::round (samples (preDelayMs)));
    preL.prepare ((int) preDelay + 1);
    preR.prepare ((int) preDelay + 1);
    inHp.set (sr, 110.0);
    inLp.set (sr, 11000.0);

    // Step k spans 2^k / 15 of the diffusion time, its channels' delays spread over that span.
    for (int k = 0; k < steps; ++k)
    {
        const double span = diffusionMs * (double) (1 << k) / 15.0;
        std::array<int, channels> order { 0, 1, 2, 3, 4, 5, 6, 7 };
        numbers.shuffle (order);

        for (int c = 0; c < channels; ++c)
        {
            const auto d = (std::uint32_t) std::max (1.0, std::round (samples (span * ((double) order[(size_t) c] + numbers.next()) / channels)));
            diffuserDelay[(size_t) k][(size_t) c] = d;
            diffuser[(size_t) k][(size_t) c].prepare ((int) d + 1);
            diffuserSign[(size_t) k][(size_t) c] = numbers.next() < 0.5f ? -1.0f : 1.0f;
        }
    }

    // Line lengths from 0.55 to 1.45 times the mean, spread evenly on a log scale, a little apart from
    // exact ratios, in shuffled order. Each line's sine runs at its own rate.
    std::array<int, lines> order {};
    for (int i = 0; i < lines; ++i)
        order[(size_t) i] = i;
    numbers.shuffle (order);
    modDepth = (float) samples (modulationMs);

    for (int i = 0; i < lines; ++i)
    {
        const double ratio = 0.55 * std::pow (1.45 / 0.55, (double) order[(size_t) i] / (lines - 1)) * (1.0 + 0.04 * (numbers.next() - 0.5));
        length[(size_t) i] = (float) samples (meanLineMs * ratio);
        tank[(size_t) i].prepare ((int) (length[(size_t) i] + modDepth) + 4);

        const double rate = 0.12 + 0.5 * (double) ((i * 7) % lines) / (lines - 1);
        const double phase = 2.0 * pi * numbers.next();
        lfoC[(size_t) i] = (float) std::cos (phase);
        lfoS[(size_t) i] = (float) std::sin (phase);
        rotC[(size_t) i] = (float) std::cos (2.0 * pi * rate / sr);
        rotS[(size_t) i] = (float) std::sin (2.0 * pi * rate / sr);

        signL[(size_t) i] = oddParity (5u & (unsigned) i) ? -1.0f : 1.0f;
        signR[(size_t) i] = oddParity (10u & (unsigned) i) ? -1.0f : 1.0f;
    }

    dampCoef = (float) (1.0 - std::exp (-2.0 * pi * dampingHz / sr));
    guardCoef = onePoleCoef (0.1, sr);
    gainCoef = onePoleCoef (0.05, sr);
    clear();
}

void Reverb::clear() noexcept
{
    preL.clear();
    preR.clear();
    hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset();

    for (auto& step : diffuser)
        for (auto& r : step)
            r.clear();

    for (auto& r : tank)
        r.clear();

    damp.fill (0.0f);
    outGain = -1.0f;
    time = -1.0f;
    guardPower = 0.0f;
    guardGain = 1.0f;
}

void Reverb::setTime (float seconds) noexcept
{
    if (std::abs (seconds - time) < 1.0e-6f)
        return;

    time = seconds;

    // Longer times hold more energy. This keeps a sustained sound's reverb within a few dB from 1 s to 20 s.
    outGainTarget = outputScale * std::pow (4.0f / seconds, 0.35f);

    if (outGain < 0.0f)
        outGain = outGainTarget;

    // A line of d samples loses 60 dB in the decay time: a gain of 10^(-3 d / (time x rate)) per pass.
    for (int i = 0; i < lines; ++i)
    {
        const double g = std::pow (10.0, -3.0 * (double) length[(size_t) i] / ((double) seconds * sr));
        gainLow[(size_t) i] = (float) g;
        gainHigh[(size_t) i] = (float) std::pow (g, (double) highDecayFactor);
    }
}

inline void Reverb::tick (float inL, float inR, float& outL, float& outR) noexcept
{
    preL.data[pos & preL.mask] = inL;
    preR.data[pos & preR.mask] = inR;
    float xl = preL.data[(pos - preDelay) & preL.mask];
    float xr = preR.data[(pos - preDelay) & preR.mask];
    xl = lowpass (lpL, inLp, highpass (hpL, inHp, xl)) * guardGain;
    xr = lowpass (lpR, inLp, highpass (hpR, inHp, xr)) * guardGain;

    float x[channels];
    for (int c = 0; c < channels; ++c)
        x[c] = (c & 1) != 0 ? xr : xl;

    for (int k = 0; k < steps; ++k)
    {
        for (int c = 0; c < channels; ++c)
        {
            auto& r = diffuser[(size_t) k][(size_t) c];
            r.data[pos & r.mask] = x[c];
            x[c] = r.data[(pos - diffuserDelay[(size_t) k][(size_t) c]) & r.mask] * diffuserSign[(size_t) k][(size_t) c];
        }

        hadamard<channels> (x);
    }

    float y[lines];
    float ol = 0.0f, orr = 0.0f;

    for (int i = 0; i < lines; ++i)
    {
        const auto n = (size_t) i;
        float v = hermite (tank[n], pos, length[n] + modDepth * lfoS[n]);

        const float c = lfoC[n];
        lfoC[n] = c * rotC[n] - lfoS[n] * rotS[n];
        lfoS[n] = c * rotS[n] + lfoS[n] * rotC[n];

        damp[n] += dampCoef * (v - damp[n]);
        v = gainLow[n] * damp[n] + gainHigh[n] * (v - damp[n]);
        y[i] = v;
        ol += signL[n] * v;
        orr += signR[n] * v;
    }

    hadamard<lines> (y);

    for (int i = 0; i < lines; ++i)
    {
        auto& r = tank[(size_t) i];
        r.data[pos & r.mask] = y[i] + (i < channels ? x[i] : -x[i - channels]) * inputScale;
    }

    outGain += gainCoef * (outGainTarget - outGain);
    outL = ol * outGain;
    outR = orr * outGain;
    guardPower += guardCoef * (0.5f * (outL * outL + outR * outR) - guardPower);
    ++pos;
}

// Once a block: keeps the sines at full size, and turns the input down while the reverb is louder
// than the guard's limit, so long times with loud sustained input can't build up without end.
void Reverb::endBlock() noexcept
{
    for (int i = 0; i < lines; ++i)
    {
        const auto n = (size_t) i;
        const float m = 1.0f / std::sqrt (lfoC[n] * lfoC[n] + lfoS[n] * lfoS[n]);
        lfoC[n] *= m;
        lfoS[n] *= m;
    }

    const float rms = std::sqrt (guardPower);
    guardGain = rms > guardLimit ? std::max (0.05f, guardGain * guardLimit / rms) : std::min (1.0f, guardGain * 1.05f);
}

//==============================================================================
// Bands split at 120 Hz and 2.5 kHz by Linkwitz-Riley crossovers (two Butterworth stages each), with
// the low band passed through the upper crossover's allpass, so the bands add up to an allpass and
// the compressor at amount 0 changes only the phase.
namespace
{
    constexpr float lowCrossoverHz = 120.0f, highCrossoverHz = 2500.0f;
    // Measured on drums peaking at -9 dBFS: amount 50 % raises the RMS level by about 0.6 dB and the
    // peaks by about 2 dB, amount 100 % by about 1.2 dB and 3 dB. Louder input comes out denser, not louder.
    constexpr float downThreshold = -16.0f;             // dBFS
    constexpr float upThreshold = -32.0f;
    constexpr float downSlope = 1.0f - 1.0f / 4.0f;     // 4:1 above the downward threshold
    constexpr float upSlope = 1.0f - 1.0f / 3.0f;       // 3:1 below the upward threshold
    constexpr float maxBoost = 18.0f;                   // dB
    constexpr float floorDb = -75.0f;                   // below this the boost fades out over 20 dB
    constexpr float makeup[Squash::bands] = { 1.0f, 2.0f, 3.0f };
    constexpr float attackMs[Squash::bands] = { 12.0f, 6.0f, 2.5f };
    constexpr float releaseMs[Squash::bands] = { 180.0f, 110.0f, 70.0f };
    constexpr float dbPerNeper = 8.6858896f, nepersPerDb = 0.11512925f;
}

void Squash::prepare (double sampleRate)
{
    sr = sampleRate;
    crossLow.set (sr, lowCrossoverHz);
    crossHigh.set (sr, highCrossoverHz);
    time = -1.0f;
    reset();
}

void Squash::reset() noexcept
{
    for (auto& c : channel)
        for (auto* s : { &c.split1, &c.low1, &c.high1, &c.split2, &c.low2, &c.high2, &c.allpass })
            s->reset();

    env.fill (0.0f);
    peak.fill (0.0f);
}

void Squash::setTime (float time01) noexcept
{
    if (std::abs (time01 - time) < 1.0e-6f)
        return;

    time = time01;
    const double scale = std::pow (4.0, 2.0 * (double) time01 - 1.0);

    for (int b = 0; b < bands; ++b)
    {
        attack[(size_t) b] = onePoleCoef (attackMs[b] * 0.001 * scale, sr);
        release[(size_t) b] = onePoleCoef (releaseMs[b] * 0.001 * scale, sr);
    }
}

inline void Squash::tick (float& l, float& r, float amount) noexcept
{
    float band[2][bands];
    const float in[2] = { l, r };

    for (int c = 0; c < 2; ++c)
    {
        auto& ch = channel[(size_t) c];
        const float x = in[c];
        const auto s1 = run (ch.split1, crossLow, x);
        const float rest = highpass (ch.high1, crossLow, highOf (crossLow, x, s1));
        const float low = lowpass (ch.low1, crossLow, s1.low);
        const auto s2 = run (ch.split2, crossHigh, rest);
        band[c][1] = lowpass (ch.low2, crossHigh, s2.low);
        band[c][2] = highpass (ch.high2, crossHigh, highOf (crossHigh, rest, s2));
        band[c][0] = low - 2.0f * crossHigh.k * run (ch.allpass, crossHigh, low).band;
    }

    float outL = 0.0f, outR = 0.0f;

    for (int b = 0; b < bands; ++b)
    {
        const auto n = (size_t) b;
        // The downward side follows the level with the attack time, which lets a hit's start through.
        // The upward side follows it at once, so a boost given to a quiet gap ends when a hit arrives.
        const float e = std::max (std::abs (band[0][b]), std::abs (band[1][b]));
        env[n] += (e > env[n] ? attack[n] : release[n]) * (e - env[n]);
        peak[n] = e > peak[n] ? e : peak[n] + release[n] * (e - peak[n]);

        const float down = std::max (0.0f, dbPerNeper * std::log (env[n] + 1.0e-9f) - downThreshold) * downSlope;
        const float level = dbPerNeper * std::log (peak[n] + 1.0e-9f);
        float up = std::min (maxBoost, std::max (0.0f, upThreshold - level) * upSlope);

        if (level < floorDb)
            up *= std::max (0.0f, (level - floorDb + 20.0f) * 0.05f);

        const float gain = std::exp ((up - down + makeup[b]) * amount * nepersPerDb);
        outL += band[0][b] * gain;
        outR += band[1][b] * gain;
    }

    l = outL;
    r = outR;
}

//==============================================================================
namespace
{
    // The Q of each section of 2, 4, 6 and 8 pole Butterworth filters, lowest first, so the resonant
    // sections come after the others have taken the level down near the cutoff.
    constexpr float butterworthQ[CutFilters::maxSections][CutFilters::maxSections] = {
        { 0.70710678f },
        { 0.54119610f, 1.30656296f },
        { 0.51763809f, 0.70710678f, 1.93185165f },
        { 0.50979558f, 0.60134489f, 0.89997622f, 2.56291545f } };

    // Samples between coefficient updates while a cutoff glides.
    constexpr int cutUpdateInterval = 32;
}

void CutFilters::Side::reset() noexcept
{
    for (int k = 0; k < maxSections; ++k)
    {
        l[(size_t) k].reset();
        r[(size_t) k].reset();
    }

    wet = 0.0f;
    started = false;
}

void CutFilters::prepare (double sampleRate)
{
    sr = sampleRate;
    smooth = onePoleCoef (0.02, sr);
    glide = (float) (1.0 - std::exp (-cutUpdateInterval / (0.03 * sr)));
    lowCut.highpass = true;
    highCut.highpass = false;
    reset();
}

void CutFilters::reset() noexcept
{
    lowCut.reset();
    highCut.reset();
    lowCut.wetTarget = highCut.wetTarget = 0.0f;
    countdown = 0;
}

bool CutFilters::running (const CutSettings& s) const noexcept
{
    return s.lowCutOn || s.highCutOn || lowCut.wet > 0.0f || highCut.wet > 0.0f;
}

void CutFilters::setTarget (const CutSettings& s) noexcept
{
    sections = std::clamp (s.sections, 1, maxSections);

    auto set = [this] (Side& side, bool on, float hz)
    {
        side.wetTarget = on ? 1.0f : 0.0f;
        side.logTarget = (float) std::log (std::clamp ((double) hz, 10.0, sr * 0.45));

        for (int k = 0; k < maxSections; ++k)
            side.mixTarget[(size_t) k] = k < sections ? 1.0f : 0.0f;

        // A filter switched on starts at its cutoff and slope, and fades in.
        if (on && ! side.started)
        {
            side.started = true;
            side.logHz = side.logTarget;
            side.mix = side.mixTarget;
            countdown = 0;
        }
    };

    set (lowCut, s.lowCutOn, s.lowCutHz);
    set (highCut, s.highCutOn, s.highCutHz);
}

void CutFilters::update (Side& side) noexcept
{
    if (! side.started)
        return;

    if (side.wetTarget == 0.0f && side.wet < fadeDone)
    {
        side.reset();
        return;
    }

    side.logHz += glide * (side.logTarget - side.logHz);
    const double g = std::tan (pi * std::exp ((double) side.logHz) / sr);

    for (int k = 0; k < maxSections; ++k)
    {
        if (side.mixTarget[(size_t) k] == 0.0f && side.mix[(size_t) k] < fadeDone)
        {
            side.mix[(size_t) k] = 0.0f;
            side.l[(size_t) k].reset();
            side.r[(size_t) k].reset();
        }

        side.c[(size_t) k].setWarped (g, k < sections ? butterworthQ[sections - 1][k] : 0.70710678);
    }
}

inline void CutFilters::tick (Side& side, float& l, float& r) noexcept
{
    side.wet += smooth * (side.wetTarget - side.wet);
    float x = l, y = r;

    for (int k = 0; k < maxSections; ++k)
    {
        float& mix = side.mix[(size_t) k];
        mix += smooth * (side.mixTarget[(size_t) k] - mix);

        if (mix == 0.0f)
            continue;

        const auto& c = side.c[(size_t) k];
        const float fx = side.highpass ? highpass (side.l[(size_t) k], c, x) : lowpass (side.l[(size_t) k], c, x);
        const float fy = side.highpass ? highpass (side.r[(size_t) k], c, y) : lowpass (side.r[(size_t) k], c, y);
        x += mix * (fx - x);
        y += mix * (fy - y);
    }

    l += side.wet * (x - l);
    r += side.wet * (y - r);
}

void CutFilters::tick (float& l, float& r) noexcept
{
    if (--countdown < 0)
    {
        countdown = cutUpdateInterval - 1;
        update (lowCut);
        update (highCut);
    }

    if (lowCut.started)
        tick (lowCut, l, r);

    if (highCut.started)
        tick (highCut, l, r);
}

void CutFilters::process (float* L, float* R, int num) noexcept
{
    for (int i = 0; i < num; ++i)
        tick (L[i], R[i]);
}
}

//==============================================================================
using namespace globalfx;

namespace
{
    bool hasSignal (const float* p, int num) noexcept
    {
        for (int i = 0; i < num; ++i)
            if (p[i] != 0.0f)
                return true;

        return false;
    }
}

bool GlobalEffects::Idle::update (bool input, int num, std::int64_t tail) noexcept
{
    silent = input ? 0 : silent + num;
    return silent <= tail;
}

void GlobalEffects::prepare (double sampleRate)
{
    sr = sampleRate;
    smooth = onePoleCoef (0.02, sr);
    timeSmooth = onePoleCoef (0.08, sr);
    echoHp.set (sr, 350.0);
    echoLp.set (sr, 3500.0);

    const int maxDelay = (int) std::ceil (maxDelaySeconds * sr) + 4;
    echoOnly.prepare (maxDelay);
    echoBoth.prepare (maxDelay);
    reverb.prepare (sr);
    reverbCut.prepare (sr);
    squash.prepare (sr);

    delayCleared = reverbCleared = squashCleared = false;
    reset();
}

void GlobalEffects::reset() noexcept
{
    clearDelay();
    clearReverb();

    if (! squashCleared)
        squash.reset();

    squashCleared = true;
    delayWet = reverbWet = ottMix = ottAmount = 0.0f;
}

void GlobalEffects::clearDelay() noexcept
{
    if (! delayCleared)
    {
        echoOnly.clear();
        echoBoth.clear();
    }

    delayCleared = true;
    echoOnlyIdle = {};
    echoBothIdle = {};
    delaySamples = -1.0;
}

void GlobalEffects::clearReverb() noexcept
{
    if (! reverbCleared)
    {
        reverb.clear();
        reverbCut.reset();
    }

    reverbCleared = true;
    reverbIdle = {};
}

bool GlobalEffects::usesSends (const GlobalEffectSettings& s) const noexcept
{
    return (s.delayOn && s.delayAmount > 0.0f) || (s.reverbOn && s.reverbAmount > 0.0f) || delayWet > 0.0f || reverbWet > 0.0f;
}

double GlobalEffects::tailSeconds (const GlobalEffectSettings& s) noexcept
{
    double tail = 0.0;

    if (s.delayOn)
    {
        const double fb = std::clamp ((double) s.delayFeedback, 0.0, 0.9);
        tail += s.delaySeconds * (1.0 + (fb > 0.01 ? std::log (1.0e-5) / std::log (fb) : 0.0));
    }

    if (s.reverbOn)
        tail += 1.7 * s.reverbSeconds + 0.3;

    return tail;
}

void GlobalEffects::process (const GlobalEffectSettings& s, float* L, float* R, const float* const* sends, int num) noexcept
{
    // At amount 0 the delay and the reverb count as off.
    const bool delayOn = s.delayOn && s.delayAmount > 0.0f;
    const bool reverbOn = s.reverbOn && s.reverbAmount > 0.0f;
    const bool delayRuns = delayOn || delayWet > 0.0f;
    const bool reverbRuns = reverbOn || reverbWet > 0.0f;
    const bool ottRuns = s.ottOn || ottMix > 0.0f;

    if (num <= 0 || (! delayRuns && ! reverbRuns && ! ottRuns))
        return;

    const float* bothL = sends != nullptr ? sends[4] : L;
    const float* bothR = sends != nullptr ? sends[5] : R;
    const float delayTarget = delayOn ? s.delayAmount : 0.0f;
    const float reverbTarget = reverbOn ? s.reverbAmount : 0.0f;
    const float ottTarget = s.ottOn ? 1.0f : 0.0f;

    // Each echo line and the reverb stop once their input has been silent for longer than their tail.
    bool onlyActive = false, bothActive = false, reverbActive = false, reverbCutRuns = false;
    const float feedbackTarget = std::clamp (s.delayFeedback, 0.0f, 0.9f);
    const float filterTarget = s.delayFilter ? 1.0f : 0.0f;
    const float pingPongTarget = s.delayPingPong ? 1.0f : 0.0f;
    const double delayTargetSamples = std::clamp (s.delaySeconds * sr, 2.0, maxDelaySeconds * sr);

    if (delayRuns)
    {
        delayCleared = false;

        if (delaySamples < 0.0)
        {
            delaySamples = delayTargetSamples;
            feedback = feedbackTarget;
            pingPong = pingPongTarget;
            filterMix = filterTarget;
        }

        const double repeats = feedbackTarget > 0.01f ? std::log (1.0e-5) / std::log ((double) feedbackTarget) : 0.0;
        const auto tail = (std::int64_t) (std::max (delaySamples, delayTargetSamples) * (repeats + 1.0)) + num;
        onlyActive = echoOnlyIdle.update (sends != nullptr && (hasSignal (sends[0], num) || hasSignal (sends[1], num)), num, tail);
        bothActive = echoBothIdle.update (hasSignal (bothL, num) || hasSignal (bothR, num), num, tail);
    }

    if (reverbRuns)
    {
        reverbCleared = false;
        reverb.setTime (s.reverbSeconds);
        const bool input = (sends != nullptr && (hasSignal (sends[2], num) || hasSignal (sends[3], num)))
                           || hasSignal (bothL, num) || hasSignal (bothR, num)
                           || (bothActive && (delayWet > 0.0f || delayTarget > 0.0f));
        reverbActive = reverbIdle.update (input, num, (std::int64_t) ((1.7 * s.reverbSeconds + 0.3) * sr));
        reverbCutRuns = reverbCut.running (s.reverbCut);

        if (reverbCutRuns)
            reverbCut.setTarget (s.reverbCut);
    }

    if (ottRuns)
    {
        squashCleared = false;
        squash.setTime (s.ottTime);
    }

    for (int i = 0; i < num; ++i)
    {
        float outL = L[i], outR = R[i];
        float revL = bothL[i], revR = bothR[i];

        if (sends != nullptr)
        {
            revL += sends[2][i];
            revR += sends[3][i];
        }

        if (delayRuns)
        {
            delayWet += smooth * (delayTarget - delayWet);
            feedback += smooth * (feedbackTarget - feedback);
            pingPong += smooth * (pingPongTarget - pingPong);
            filterMix += smooth * (filterTarget - filterMix);
            delaySamples += timeSmooth * (delayTargetSamples - delaySamples);
            const auto whole = (std::uint32_t) delaySamples;
            const float fraction = (float) (delaySamples - (double) whole);
            float echoL = 0.0f, echoR = 0.0f;

            if (onlyActive)
            {
                float a, b;
                echoOnly.tick (sends != nullptr ? sends[0][i] : 0.0f, sends != nullptr ? sends[1][i] : 0.0f,
                               a, b, whole, fraction, feedback, pingPong, filterMix, echoHp, echoLp);
                echoL += a;
                echoR += b;
            }

            if (bothActive)
            {
                float a, b;
                echoBoth.tick (bothL[i], bothR[i], a, b, whole, fraction, feedback, pingPong, filterMix, echoHp, echoLp);
                echoL += a;
                echoR += b;
                revL += delayWet * a;
                revR += delayWet * b;
            }

            outL += delayWet * echoL;
            outR += delayWet * echoR;
        }

        if (reverbRuns)
        {
            reverbWet += smooth * (reverbTarget - reverbWet);

            if (reverbActive)
            {
                float a, b;
                reverb.tick (revL, revR, a, b);

                if (reverbCutRuns)
                    reverbCut.tick (a, b);

                outL += reverbWet * a;
                outR += reverbWet * b;
            }
        }

        if (ottRuns)
        {
            ottMix += smooth * (ottTarget - ottMix);
            ottAmount += smooth * (s.ottAmount - ottAmount);
            float l = outL, r = outR;
            squash.tick (l, r, ottAmount);
            outL += ottMix * (l - outL);
            outR += ottMix * (r - outR);
        }

        L[i] = outL;
        R[i] = outR;
    }

    if (reverbActive)
        reverb.endBlock();

    // A unit switched off is cleared once its fade ends, so it starts empty when switched on again.
    if (! delayOn && delayRuns && delayWet < fadeDone)
    {
        delayWet = 0.0f;
        clearDelay();
    }

    if (! reverbOn && reverbRuns && reverbWet < fadeDone)
    {
        reverbWet = 0.0f;
        clearReverb();
    }

    if (! s.ottOn && ottRuns && ottMix < fadeDone)
    {
        ottMix = 0.0f;
        squash.reset();
        squashCleared = true;
    }
}
