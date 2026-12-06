#pragma once

#include <array>
#include <cstdint>
#include <vector>

// A highpass and a lowpass that share one slope.
struct CutSettings
{
    bool lowCutOn = false;          // the highpass
    float lowCutHz = 20.0f;
    bool highCutOn = false;         // the lowpass
    float highCutHz = 20000.0f;
    int sections = 1;               // 1 to 4: 12, 24, 36 or 48 dB per octave
};

// The output effects' settings for one block, read from the parameters.
struct GlobalEffectSettings
{
    bool delayOn = false;
    float delayAmount = 0.35f;      // echo level, 0 to 1
    double delaySeconds = 0.375;
    float delayFeedback = 0.4f;     // 0 to 0.9
    bool delayFilter = true;
    bool delayPingPong = false;     // echoes alternate left and right

    bool reverbOn = false;
    float reverbAmount = 0.3f;      // reverb level, 0 to 1
    float reverbSeconds = 4.0f;     // time to fall by 60 dB
    CutSettings reverbCut;          // on the reverb's sound only

    bool ottOn = false;
    float ottAmount = 0.5f;         // 0 to 1
    float ottTime = 0.5f;           // 0 to 1: 0.5 is the normal speed, the ends four times faster and slower
};

namespace globalfx
{
    // A 2-pole state variable filter in TPT form. One set of coefficients serves many filters.
    struct SvfCoeffs
    {
        float k = 1.41421356f, a1 = 1.0f, a2 = 0.0f, a3 = 0.0f;
        void set (double sampleRate, double hz, double q = 0.70710678);
        void setWarped (double g, double q) noexcept;     // g = tan (pi * hz / sampleRate)
    };

    struct Svf
    {
        float ic1 = 0.0f, ic2 = 0.0f;
        void reset() noexcept { ic1 = ic2 = 0.0f; }
    };

    // A stereo highpass and lowpass, each a Butterworth cascade of up to four 2-pole sections. Cutoffs
    // glide, and filters and sections fade in and out, so no change clicks. Call setTarget once per
    // block, then tick each sample.
    class CutFilters
    {
    public:
        static constexpr int maxSections = 4;

        void prepare (double sampleRate);
        void reset() noexcept;
        bool running (const CutSettings& s) const noexcept;    // on, or still fading out
        void setTarget (const CutSettings& s) noexcept;
        void tick (float& l, float& r) noexcept;
        void process (float* L, float* R, int num) noexcept;

    private:
        struct Side
        {
            bool highpass = true;
            bool started = false;
            float logHz = 0.0f, logTarget = 0.0f, wet = 0.0f, wetTarget = 0.0f;
            std::array<Svf, maxSections> l, r;
            std::array<SvfCoeffs, maxSections> c;
            std::array<float, maxSections> mix {}, mixTarget {};

            void reset() noexcept;
        };

        void update (Side& side) noexcept;
        void tick (Side& side, float& l, float& r) noexcept;

        double sr = 44100.0;
        float smooth = 1.0f, glide = 1.0f;
        int sections = 1, countdown = 0;
        Side lowCut, highCut;
    };

    // A ring buffer of a power of two length, written and read at a position shared by all rings.
    struct Ring
    {
        std::vector<float> data;
        std::uint32_t mask = 0;

        void prepare (int minLength);
        void clear() noexcept;
    };

    // One stereo echo with feedback. The filter sits in the loop, so every repeat is filtered again.
    // At a pingPong of 1 the input goes in on the left in mono and each repeat crosses to the other side.
    class Echo
    {
    public:
        void prepare (int maxDelaySamples);
        void clear() noexcept;
        void tick (float inL, float inR, float& outL, float& outR, std::uint32_t whole, float fraction,
                   float feedback, float pingPong, float filterMix, const SvfCoeffs& hp, const SvfCoeffs& lp) noexcept;

    private:
        Ring left, right;
        std::uint32_t pos = 0;
        Svf hpL, hpR, lpL, lpR;
    };

    // A large modulated reverb: pre-delay, an 8 channel diffuser and a 16 line feedback delay network.
    class Reverb
    {
    public:
        void prepare (double sampleRate);
        void clear() noexcept;
        void setTime (float seconds) noexcept;
        void tick (float inL, float inR, float& outL, float& outR) noexcept;
        void endBlock() noexcept;

        static constexpr int lines = 16, channels = 8, steps = 4;

    private:
        double sr = 44100.0;
        std::uint32_t pos = 0;
        Ring preL, preR;
        std::uint32_t preDelay = 1;
        SvfCoeffs inHp, inLp;
        Svf hpL, hpR, lpL, lpR;

        std::array<std::array<Ring, channels>, steps> diffuser;
        std::array<std::array<std::uint32_t, channels>, steps> diffuserDelay {};
        std::array<std::array<float, channels>, steps> diffuserSign {};

        std::array<Ring, lines> tank;
        std::array<float, lines> length {}, gainLow {}, gainHigh {}, damp {};
        std::array<float, lines> lfoC {}, lfoS {}, rotC {}, rotS {};
        std::array<float, lines> signL {}, signR {};
        float dampCoef = 0.5f, modDepth = 0.0f, time = -1.0f, outGain = -1.0f, outGainTarget = 0.0f, gainCoef = 0.0f;
        float guardPower = 0.0f, guardCoef = 0.0f, guardGain = 1.0f;
    };

    // Three bands, each compressed downward above a threshold and upward below another, as the
    // "over the top" style multiband compressors do. Amount scales every band's gain change in dB.
    class Squash
    {
    public:
        void prepare (double sampleRate);
        void reset() noexcept;
        void setTime (float time01) noexcept;
        void tick (float& l, float& r, float amount) noexcept;

        static constexpr int bands = 3;

    private:
        struct Channel { Svf split1, low1, high1, split2, low2, high2, allpass; };

        double sr = 44100.0;
        SvfCoeffs crossLow, crossHigh;
        std::array<Channel, 2> channel;
        std::array<float, bands> env {}, peak {}, attack {}, release {};
        float time = -1.0f;
    };
}

// Delay, reverb and OTT-style compression on the plugin's output, in that order. The voices reach the
// delay and the reverb through sends; everything goes through the compressor. The delay's echoes of
// voices sent to both go on into the reverb.
class GlobalEffects
{
public:
    void prepare (double sampleRate);   // allocates
    void reset() noexcept;

    // True while the delay or the reverb is on or still fading out, when it matters where voices go.
    bool usesSends (const GlobalEffectSettings& s) const noexcept;

    // L and R hold every voice and receive the result. sends has six channels, left and right of the
    // voices sent to the delay only, to the reverb only, and to both. Without sends, every voice goes
    // to both.
    void process (const GlobalEffectSettings& s, float* L, float* R, const float* const* sends, int num) noexcept;

    // How long the output can ring on after the input stops.
    static double tailSeconds (const GlobalEffectSettings& s) noexcept;

    static constexpr double maxDelaySeconds = 4.0;

private:
    // Counts silent input. A unit with nothing left to play stops until input comes again.
    struct Idle
    {
        std::int64_t silent = 1 << 30;
        bool update (bool input, int num, std::int64_t tail) noexcept;
    };

    void clearDelay() noexcept;
    void clearReverb() noexcept;

    double sr = 44100.0;
    float smooth = 1.0f, timeSmooth = 1.0f;
    globalfx::SvfCoeffs echoHp, echoLp;
    globalfx::Echo echoOnly, echoBoth;
    globalfx::Reverb reverb;
    globalfx::CutFilters reverbCut;
    globalfx::Squash squash;
    Idle echoOnlyIdle, echoBothIdle, reverbIdle;

    float delayWet = 0.0f, feedback = 0.0f, pingPong = 0.0f, filterMix = 1.0f, reverbWet = 0.0f, ottMix = 0.0f, ottAmount = 0.0f;
    double delaySamples = -1.0;
    bool delayCleared = true, reverbCleared = true, squashCleared = true;
};
