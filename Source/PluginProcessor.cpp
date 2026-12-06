#include "PluginProcessor.h"
#include <cstring>
#include "PluginEditor.h"

//==============================================================================
juce::String QuickchopProcessor::noteName (int midiNote)
{
    static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    midiNote = juce::jlimit (0, 127, midiNote);
    // REAPER convention: middle C (60) is C4.
    return juce::String (names[midiNote % 12]) + juce::String (midiNote / 12 - 1);
}

int QuickchopProcessor::parseNoteName (const juce::String& text)
{
    auto s = text.trim().toUpperCase();

    if (s.isEmpty())
        return 36;

    if (s.containsOnly ("0123456789"))
        return juce::jlimit (0, 127, s.getIntValue());

    static const int base[7] = { 9, 11, 0, 2, 4, 5, 7 }; // A B C D E F G
    const auto c = s[0];

    if (c < 'A' || c > 'G')
        return juce::jlimit (0, 127, s.getIntValue());

    int n = base[c - 'A'];
    int i = 1;

    if (s[i] == '#')      { ++n; ++i; }
    else if (s[i] == 'B') { --n; ++i; }

    const int octave = s.substring (i).getIntValue();
    return juce::jlimit (0, 127, (octave + 1) * 12 + n);
}

//==============================================================================
const juce::StringArray& QuickchopProcessor::divisionNames()
{
    static const juce::StringArray names { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32",
                                           "1/4 triplet", "1/8 triplet", "1/16 triplet",
                                           "1/8 dotted", "1/16 dotted" };
    return names;
}

double QuickchopProcessor::beatsForDivision (int index)
{
    // Length in quarter note beats, in the same order as divisionNames().
    static const double beats[] = { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125,
                                    2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0,
                                    0.75, 0.375 };
    return beats[juce::jlimit (0, (int) (sizeof (beats) / sizeof (beats[0])) - 1, index)];
}

QuickchopProcessor::SliceLayout QuickchopProcessor::computeLayout (int total, double srcRate, bool tempoMode,
                                                                   int slices, double beats, double bpm)
{
    SliceLayout l;

    if (total < 2)
    {
        l.count = 1;
        l.lengthSrc = (double) juce::jmax (0, total);
        return l;
    }

    if (! tempoMode)
    {
        l.count = juce::jlimit (1, maxSlices, slices);
        l.lengthSrc = (double) total / (double) l.count;
        return l;
    }

    bpm = juce::jlimit (20.0, 999.0, bpm);

    l.lengthSrc = juce::jmax (2.0, beats * 60.0 / bpm * srcRate);

    const int wanted = (int) std::ceil ((double) total / l.lengthSrc - 0.001);
    l.truncated = wanted > maxSlices;
    l.count = juce::jlimit (1, maxSlices, wanted);
    return l;
}

void QuickchopProcessor::sliceBounds (const SliceLayout& l, juce::int64 total, int index,
                                      juce::int64& start, juce::int64& end)
{
    start = juce::jmin (total, (juce::int64) std::llround ((double) index * l.lengthSrc));
    end = (index >= l.count - 1 && ! l.truncated) ? total
                                                   : juce::jmin (total, (juce::int64) std::llround ((double) (index + 1) * l.lengthSrc));
}

double QuickchopProcessor::effectiveBpm() const noexcept
{
    // The host tempo is used when following the host and the host reports one.
    // Otherwise the grid uses the "Chop at this tempo" setting.
    return usingHostTempo() ? hostBpm.load() : (double) chopBpmParam->load();
}

QuickchopProcessor::SliceLayout QuickchopProcessor::currentLayout (const SampleData& s) const
{
    return currentLayout (s.numSamples(), s.sampleRate);
}

QuickchopProcessor::SliceLayout QuickchopProcessor::currentLayout (int numSamples, double sampleRate) const
{
    return computeLayout (numSamples, sampleRate, isTempoMode(),
                          juce::roundToInt (slicesParam->load()),
                          beatsForDivision (juce::roundToInt (divisionParam->load())),
                          effectiveBpm());
}

//==============================================================================
// Reads text such as "plus 5.0 semitones", "minus 3", "-3", "800 Hz" or "2.5 kHz".
static float parseSignedValue (const juce::String& text)
{
    auto s = text.trim().toLowerCase();
    const bool neg = s.startsWith ("minus") || s.startsWith ("-");
    float v = s.retainCharacters ("0123456789.").getFloatValue();
    if (s.contains ("khz") || s.endsWith ("k"))
        v *= 1000.0f;
    return neg ? -v : v;
}

juce::AudioProcessorValueTreeState::ParameterLayout QuickchopProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    p.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "gridMode", 1 }, "Grid mode", StringArray { "Equal slices", "Tempo sync" }, 1));

    p.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "division", 1 }, "Chop length", QuickchopProcessor::divisionNames(), 4));

    p.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "followHost", 1 }, "Follow project tempo", true));

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "chopBpm", 1 }, "Chop at this tempo", NormalisableRange<float> (20.0f, 300.0f, 0.1f), 120.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return String (v, 1) + " BPM";
        })));

    p.push_back (std::make_unique<AudioParameterInt> (
        ParameterID { "slices", 1 }, "Slices", 1, maxSlices, 16,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int)
        {
            return String (v) + (v == 1 ? " slice" : " slices");
        })));

    p.push_back (std::make_unique<AudioParameterInt> (
        ParameterID { "rootNote", 1 }, "First slice note", 0, 127, 36,
        AudioParameterIntAttributes()
            .withStringFromValueFunction ([] (int v, int) { return QuickchopProcessor::noteName (v); })
            .withValueFromStringFunction ([] (const String& t) { return QuickchopProcessor::parseNoteName (t); })));

    p.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "playMode", 1 }, "Playback mode", StringArray { "One shot", "Gate" }, 1));

    p.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "voiceMode", 1 }, "Voice mode", StringArray { "Polyphonic", "Monophonic" }, 0));

    p.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "loop", 1 }, "Loop chop", false));

    // Semitones to two decimals, for Transpose and the stretch's Pitch.
    const auto semitoneAttributes = AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int)
        {
            const auto abs = String (std::abs (v), 2);
            if (std::abs (v) < 0.005f)
                return String ("0 semitones");
            return String (v > 0 ? "plus " : "minus ") + abs + " semitones";
        })
        .withValueFromStringFunction ([] (const String& t)
        {
            auto s = t.trim().toLowerCase();
            const bool neg = s.startsWith ("minus") || s.startsWith ("-");
            const float amount = s.retainCharacters ("0123456789.").getFloatValue();
            return juce::jlimit (-24.0f, 24.0f, neg ? -amount : amount);
        });

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "transpose", 1 }, "Transpose", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f, semitoneAttributes));

    p.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { "pitchEnv", 1 }, "Pitch envelope", false));

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "pitchEnvStart", 1 }, "Pitch envelope start", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 12.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int)
            {
                if (std::abs (v) < 0.05f)
                    return String ("0 semitones");
                return String (v > 0 ? "plus " : "minus ") + String (std::abs (v), 1) + " semitones";
            })
            .withValueFromStringFunction ([] (const String& t)
            {
                auto s = t.trim().toLowerCase();
                const bool neg = s.startsWith ("minus") || s.startsWith ("-");
                const float amount = s.retainCharacters ("0123456789.").getFloatValue();
                return juce::jlimit (-24.0f, 24.0f, neg ? -amount : amount);
            })));

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "gain", 1 }, "Volume", NormalisableRange<float> (-48.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return String (v, 1) + " dB";
        })));

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "attack", 1 }, "Attack", NormalisableRange<float> (0.0f, 500.0f, 0.1f, 0.4f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return String (v, 1) + " ms";
        })));

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "release", 1 }, "Release", NormalisableRange<float> (1.0f, 2000.0f, 0.1f, 0.4f), 20.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return String (v, 1) + " ms";
        })));

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "velocity", 1 }, "Velocity sensitivity", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return String (juce::roundToInt (v)) + " percent";
        })));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "lpEnv", 1 }, "Lowpass envelope", false));
    p.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "lpEnvDirection", 1 }, "Lowpass envelope direction", StringArray { "High to low", "Low to high" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "lpEnvCutoff", 1 }, "Lowpass envelope cutoff", NormalisableRange<float> (40.0f, 8000.0f, 1.0f, 0.35f), 300.0f,
        AudioParameterFloatAttributes().withValueFromStringFunction ([] (const String& t) { return parseSignedValue (t); })
            .withStringFromValueFunction ([] (float v, int)
        {
            return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (juce::roundToInt (v)) + " Hz";
        })));

    // ---- Output filters ----
    auto filterText = [] (float v, int, float offValue, bool offAtMin)
    {
        if (offAtMin ? v <= offValue + 0.5f : v >= offValue - 0.5f)
            return String ("Off");
        return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (juce::roundToInt (v)) + " Hz";
    };
    auto filterParse = [] (const String& t, float offValue)
    {
        auto s = t.trim().toLowerCase();
        if (s.startsWith ("off"))
            return offValue;
        float v = s.getFloatValue();
        if (s.contains ("k"))
            v *= 1000.0f;
        return v;
    };

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "highpass", 1 }, "Highpass", NormalisableRange<float> (20.0f, 8000.0f, 1.0f, 0.3f), 20.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([=] (float v, int) { return filterText (v, 0, 20.0f, true); })
            .withValueFromStringFunction ([=] (const String& t) { return filterParse (t, 20.0f); })));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "lowpass", 1 }, "Lowpass", NormalisableRange<float> (100.0f, 20000.0f, 1.0f, 0.3f), 20000.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([=] (float v, int) { return filterText (v, 0, 20000.0f, false); })
            .withValueFromStringFunction ([=] (const String& t) { return filterParse (t, 20000.0f); })));

    // ---- Mangle section ----
    auto percent = [] (float v, int) { return String (juce::roundToInt (v)) + " percent"; };
    auto hertz = [] (float v, int) { return String (juce::roundToInt (v)) + " Hz"; };
    auto millis = [] (float v, int) { return String (juce::roundToInt (v)) + " ms"; };

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "mangleMix", 1 }, "Mangle mix", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "diffuseOn", 1 }, "Phase diffuse", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "diffuseAmount", 1 }, "Phase diffuse amount", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "disperseOn", 1 }, "Disperse", false));
    p.push_back (std::make_unique<AudioParameterInt> (
        ParameterID { "disperseStages", 1 }, "Disperse stages", 1, 128, 24,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return String (v) + (v == 1 ? " stage" : " stages"); })));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "disperseFreq", 1 }, "Disperse frequency", NormalisableRange<float> (50.0f, 8000.0f, 1.0f, 0.35f), 800.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (hertz)));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "freezeOn", 1 }, "Spectral freeze", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "freezeMs", 1 }, "Freeze length", NormalisableRange<float> (20.0f, 2000.0f, 1.0f, 0.4f), 250.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (millis)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "freezeMix", 1 }, "Freeze mix", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "scrambleOn", 1 }, "Bin scramble", false));
    p.push_back (std::make_unique<AudioParameterInt> (
        ParameterID { "scrambleWidth", 1 }, "Scramble width", 1, 256, 16,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return String (v) + (v == 1 ? " bin" : " bins"); })));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "shiftOn", 1 }, "Bin shift", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "shiftHz", 1 }, "Bin shift amount", NormalisableRange<float> (-4000.0f, 4000.0f, 1.0f), 200.0f,
        AudioParameterFloatAttributes().withValueFromStringFunction ([] (const String& t) { return juce::jlimit (-4000.0f, 4000.0f, parseSignedValue (t)); })
            .withStringFromValueFunction ([] (float v, int)
        {
            if (std::abs (v) < 0.5f)
                return String ("0 Hz");
            return String (v > 0 ? "plus " : "minus ") + String (juce::roundToInt (std::abs (v))) + " Hz";
        })));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "smearOn", 1 }, "Spectral smear", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "smearMs", 1 }, "Smear time", NormalisableRange<float> (20.0f, 2000.0f, 1.0f, 0.4f), 300.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (millis)));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "gateOn", 1 }, "Spectral gate", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "gateDb", 1 }, "Gate threshold", NormalisableRange<float> (-80.0f, 0.0f, 1.0f), -30.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v)) + " dB"; })));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "crushOn", 1 }, "Spectral crush", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "crushDb", 1 }, "Crush step", NormalisableRange<float> (1.0f, 24.0f, 1.0f), 6.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (juce::roundToInt (v)) + " dB steps"; })));

    p.push_back (std::make_unique<AudioParameterChoice> (
        ParameterID { "spectralWindow", 1 }, "Spectral window",
        StringArray { "512 samples, 12 ms", "1024 samples, 23 ms", "2048 samples, 46 ms", "4096 samples, 93 ms",
                      "8192 samples, 186 ms", "16384 samples, 372 ms", "32768 samples, 743 ms" }, 2));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "blurOn", 1 }, "Frequency blur", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "blurWidth", 1 }, "Frequency blur width", NormalisableRange<float> (0.05f, 12.0f, 0.05f, 0.5f), 1.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, v < 1.0f ? 2 : 1) + " semitones wide"; })));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "cepOn", 1 }, "Cepstral timbre", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "cepFormant", 1 }, "Formant shift", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 5.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int)
            {
                if (std::abs (v) < 0.05f)
                    return String ("0 semitones");
                return String (v > 0 ? "plus " : "minus ") + String (std::abs (v), 1) + " semitones";
            })
            .withValueFromStringFunction ([] (const String& t) { return juce::jlimit (-24.0f, 24.0f, parseSignedValue (t)); })));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "cepEnvelope", 1 }, "Envelope depth", NormalisableRange<float> (0.0f, 200.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "cepFine", 1 }, "Fine structure depth", NormalisableRange<float> (0.0f, 200.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "cepDetail", 1 }, "Envelope detail", NormalisableRange<float> (0.3f, 6.0f, 0.1f, 0.6f), 1.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " ms"; })));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "mirrorOn", 1 }, "Spectral mirror", false));

    // ---- Envelope controls added in version 2 ----
    // Kept at the end of the list so the order hosts see stays the same. The defaults reproduce
    // version 1, which had no decay stage and fixed envelope speeds. A decay time is the time
    // to fall to one percent of the starting value.
    auto millisOneDecimal = [] (float v, int) { return String (v, 1) + " ms"; };

    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "decay", 2 }, "Decay", NormalisableRange<float> (1.0f, 5000.0f, 0.1f, 0.3f), 200.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (millisOneDecimal)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "sustain", 2 }, "Sustain", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "pitchEnvDecay", 2 }, "Pitch envelope decay", NormalisableRange<float> (5.0f, 2000.0f, 0.1f, 0.3f), 46.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (millisOneDecimal)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "lpEnvDecay", 2 }, "Lowpass envelope decay", NormalisableRange<float> (10.0f, 5000.0f, 0.1f, 0.3f), 184.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (millisOneDecimal)));

    // ---- Randomizer, added in version 2 ----
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "shuffleOn", 2 }, "Shuffle slices", false));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "randomSliceChance", 2 }, "Random slice chance", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "fxRandomOn", 2 }, "Random effects", false));
    p.push_back (std::make_unique<AudioParameterInt> (
        ParameterID { "fxPerSlice", 2 }, "Effects per slice", 1, numMangleEffects, 2,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int)
        {
            return String (v) + (v == 1 ? " effect" : " effects");
        })));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "fxSliceChance", 2 }, "Slices with effects", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "fxVariation", 2 }, "Setting variation", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));

    const char* const effectNames[] = { "Phase diffuse", "Disperse", "Spectral freeze", "Bin scramble", "Bin shift",
                                        "Frequency blur", "Cepstral timbre", "Spectral smear", "Spectral gate",
                                        "Spectral crush", "Spectral mirror" };

    for (int i = 0; i < numMangleEffects; ++i)
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { QuickchopProcessor::includeParamIds[(size_t) i], 2 },
                                                           String ("Include ") + effectNames[i], true));

    // ---- Sequencer and its pattern generator, added in version 2 ----
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "seqOn", 2 }, "Sequencer", false));
    p.push_back (std::make_unique<AudioParameterInt> (
        ParameterID { "seqSteps", 2 }, "Sequencer steps", 1, maxPatternSteps, 16,
        AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return String (v) + (v == 1 ? " step" : " steps"); })));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "seqRate", 2 }, "Sequencer step length",
                                                         QuickchopProcessor::sequencerRateNames(), 3));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "seqSwing", 2 }, "Sequencer swing", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));

    for (auto [id, name, value] : { std::tuple { "genVariety", "Pattern variety", 50.0f }, { "genRests", "Pattern rests", 20.0f },
                                    { "genRepeats", "Pattern repeats", 10.0f }, { "genAccents", "Pattern accents", 50.0f } })
        p.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id, 2 }, name, NormalisableRange<float> (0.0f, 100.0f, 1.0f), value,
            AudioParameterFloatAttributes().withStringFromValueFunction (percent)));

    // ---- Output effects and the send randomizer, added in version 2 ----
    auto percentParam = [&p, &percent] (const char* id, const char* name, float maximum, float value)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { id, 2 }, name, NormalisableRange<float> (0.0f, maximum, 1.0f), value,
            AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    };

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "delayOn", 2 }, "Delay", false));
    percentParam ("delayAmount", "Delay amount", 100.0f, 35.0f);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "delayTime", 2 }, "Delay time",
                                                         QuickchopProcessor::delayTimeNames(), 4));
    percentParam ("delayFeedback", "Delay feedback", 90.0f, 40.0f);
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "delayFilter", 2 }, "Delay filter", true));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "delayPingPong", 2 }, "Delay ping pong", false));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "reverbOn", 2 }, "Reverb", false));
    percentParam ("reverbAmount", "Reverb amount", 100.0f, 30.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "reverbTime", 2 }, "Reverb time", NormalisableRange<float> (0.5f, 20.0f, 0.1f, 0.4f), 4.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " s"; })));

    auto cutParams = [&] (const char* lowId, const char* lowName, const char* highId, const char* highName,
                          const char* slopeId, const char* slopeName)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { lowId, 2 }, lowName, NormalisableRange<float> (20.0f, 8000.0f, 1.0f, 0.3f), 20.0f,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([=] (float v, int) { return filterText (v, 0, 20.0f, true); })
                .withValueFromStringFunction ([=] (const String& t) { return filterParse (t, 20.0f); })));
        p.push_back (std::make_unique<AudioParameterFloat> (
            ParameterID { highId, 2 }, highName, NormalisableRange<float> (100.0f, 20000.0f, 1.0f, 0.3f), 20000.0f,
            AudioParameterFloatAttributes()
                .withStringFromValueFunction ([=] (float v, int) { return filterText (v, 0, 20000.0f, false); })
                .withValueFromStringFunction ([=] (const String& t) { return filterParse (t, 20000.0f); })));
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { slopeId, 2 }, slopeName,
                                                             QuickchopProcessor::slopeNames(), 0));
    };

    cutParams ("reverbLowCut", "Reverb low cut", "reverbHighCut", "Reverb high cut", "reverbSlope", "Reverb filter slope");

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "ottOn", 2 }, "OTT", false));
    percentParam ("ottAmount", "OTT amount", 100.0f, 50.0f);
    percentParam ("ottTime", "OTT time", 100.0f, 50.0f);

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "sendRandomOn", 2 }, "Random sends", false));
    percentParam ("sendDelayChance", "Delay send chance", 100.0f, 50.0f);
    percentParam ("sendReverbChance", "Reverb send chance", 100.0f, 50.0f);

    // The output filters' slope, added in version 2, after the filters it shapes.
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "filterSlope", 2 }, "Filter slope",
                                                         QuickchopProcessor::slopeNames(), 0));

    // ---- Stretch, added in version 2 ----
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "stretchMode", 2 }, "Stretch mode",
                                                         StringArray { "Off", "Tempo", "Fixed" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "sampleTempo", 2 }, "Sample tempo", NormalisableRange<float> (20.0f, 300.0f, 0.1f), 120.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " BPM"; })));
    NormalisableRange<float> lengthRange (25.0f, 400.0f, 1.0f);
    lengthRange.setSkewForCentre (100.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "stretchLength", 2 }, "Stretch length", lengthRange, 100.0f,
                                                        AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
    p.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { "stretchPitch", 2 }, "Stretch pitch", NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f, semitoneAttributes));

    // Whether audio exports run on until the effects' tails die away, added in version 2.
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "exportTails", 2 }, "Render tails", false));

    // ---- Loop page, added in version 2. The Loop settings play on both channels, or on the left one with
    // Split loop channels on, and the Right loop settings on the right one. ----
    const auto loopPercent = AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " percent"; });
    const auto loopShiftText = AudioParameterFloatAttributes()
        .withStringFromValueFunction ([] (float v, int)
        {
            if (std::abs (v) < 0.05f)
                return String ("0 percent");
            return String (v > 0 ? "plus " : "minus ") + String (std::abs (v), 1) + " percent";
        })
        .withValueFromStringFunction ([] (const String& t) { return juce::jlimit (-100.0f, 100.0f, parseSignedValue (t)); });

    auto addLoopSide = [&] (const String& idSuffix, const String& name)
    {
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "loopMode" + idSuffix, 2 }, name + " mode",
                                                             StringArray { "Forward", "Reverse", "Ping pong", "Shrink" }, 0));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "loopStart" + idSuffix, 2 }, name + " start",
                                                            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, loopPercent));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "loopEnd" + idSuffix, 2 }, name + " end",
                                                            NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f, loopPercent));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "loopCrossfade" + idSuffix, 2 }, name + " crossfade",
                                                            NormalisableRange<float> (0.0f, 50.0f, 1.0f), 0.0f,
                                                            AudioParameterFloatAttributes().withStringFromValueFunction (percent)));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "loopShift" + idSuffix, 2 }, name + " shift",
                                                            NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f, loopShiftText));
    };

    addLoopSide ({}, "Loop");
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "loopSplit", 2 }, "Split loop channels", false));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "loopLink", 2 }, "Link loop channels", true));
    addLoopSide ("Right", "Right loop");

    return { p.begin(), p.end() };
}

const juce::StringArray& QuickchopProcessor::slopeNames()
{
    static const juce::StringArray names { "12 dB per octave", "24 dB per octave", "36 dB per octave", "48 dB per octave" };
    return names;
}

// The settings of a highpass and lowpass that are off at their end stops.
static CutSettings cutSettings (float lowCutHz, float highCutHz, float slopeIndex) noexcept
{
    CutSettings c;
    c.lowCutOn = lowCutHz > 20.5f;
    c.lowCutHz = lowCutHz;
    c.highCutOn = highCutHz < 19999.5f;
    c.highCutHz = highCutHz;
    c.sections = 1 + juce::jlimit (0, 3, juce::roundToInt (slopeIndex));
    return c;
}

const juce::StringArray& QuickchopProcessor::delayTimeNames()
{
    static const juce::StringArray names { "1/16", "1/8 triplet", "1/8", "1/4 triplet", "1/8 dotted", "1/4", "1/4 dotted", "1/2" };
    return names;
}

double QuickchopProcessor::delayTimeBeats (int index)
{
    // In quarter note beats, in the same order as delayTimeNames().
    static const double beats[] = { 0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 0.75, 1.0, 1.5, 2.0 };
    return beats[juce::jlimit (0, (int) (sizeof (beats) / sizeof (beats[0])) - 1, index)];
}

double QuickchopProcessor::projectBpm() const noexcept
{
    return hostBpmValid.load() ? hostBpm.load() : (double) chopBpmParam->load();
}

GlobalEffectSettings QuickchopProcessor::effectSettings() const noexcept
{
    const double bpm = projectBpm();
    GlobalEffectSettings s;
    s.delayOn = delayOnParam->load() > 0.5f;
    s.delayAmount = delayAmountParam->load() * 0.01f;
    s.delaySeconds = delayTimeBeats (juce::roundToInt (delayTimeParam->load())) * 60.0 / juce::jmax (1.0, bpm);
    s.delayFeedback = delayFeedbackParam->load() * 0.01f;
    s.delayFilter = delayFilterParam->load() > 0.5f;
    s.delayPingPong = delayPingPongParam->load() > 0.5f;
    s.reverbOn = reverbOnParam->load() > 0.5f;
    s.reverbAmount = reverbAmountParam->load() * 0.01f;
    s.reverbSeconds = reverbTimeParam->load();
    s.reverbCut = cutSettings (reverbLowCutParam->load(), reverbHighCutParam->load(), reverbSlopeParam->load());
    s.ottOn = ottOnParam->load() > 0.5f;
    s.ottAmount = ottAmountParam->load() * 0.01f;
    s.ottTime = ottTimeParam->load() * 0.01f;
    return s;
}

double QuickchopProcessor::getTailLengthSeconds() const
{
    return 2.0 + GlobalEffects::tailSeconds (effectSettings());
}

const juce::StringArray& QuickchopProcessor::sequencerRateNames()
{
    static const juce::StringArray names { "1/4", "1/8", "1/8 triplet", "1/16", "1/16 triplet", "1/32" };
    return names;
}

double QuickchopProcessor::sequencerStepBeats (int rateIndex)
{
    // In quarter note beats, in the same order as sequencerRateNames().
    static const double beats[] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
    return beats[juce::jlimit (0, (int) (sizeof (beats) / sizeof (beats[0])) - 1, rateIndex)];
}

const std::array<const char*, numMangleEffects> QuickchopProcessor::includeParamIds {
    "includeDiffuse", "includeDisperse", "includeFreeze", "includeScramble", "includeShift", "includeBlur",
    "includeCepstral", "includeSmear", "includeGate", "includeCrush", "includeMirror" };

//==============================================================================
static const char* const mangleParamIds[] = {
    "mangleMix", "diffuseOn", "diffuseAmount", "disperseOn", "disperseStages", "disperseFreq",
    "freezeOn", "freezeMs", "freezeMix", "scrambleOn", "scrambleWidth", "shiftOn", "shiftHz",
    "smearOn", "smearMs", "gateOn", "gateDb", "crushOn", "crushDb", "mirrorOn",
    "spectralWindow", "blurOn", "blurWidth", "cepOn", "cepFormant", "cepEnvelope", "cepFine", "cepDetail",
    "fxRandomOn" };

// The slice grid and the randomizer settings. They change the mangle render only while effects
// are picked per slice, as do the include toggles.
static const char* const perSliceParamIds[] = { "slices", "gridMode", "division", "chopBpm", "followHost",
                                                "fxPerSlice", "fxSliceChance", "fxVariation" };

// The stretch, rendered before the mangle effects.
static const char* const stretchParamIds[] = { "stretchMode", "sampleTempo", "stretchLength", "stretchPitch" };

// The pattern generator's settings. Changing one makes the pattern again from the same seed.
static const char* const generatorParamIds[] = { "genVariety", "genRests", "genRepeats", "genAccents" };

// The settings of each effect, in MangleEffect order. Setting variation moves these.
static const std::array<std::vector<const char*>, numMangleEffects> effectSettingIds {
    std::vector<const char*> { "diffuseAmount" }, { "disperseStages", "disperseFreq" }, { "freezeMs", "freezeMix" },
    { "scrambleWidth" }, { "shiftHz" }, { "blurWidth" }, { "cepFormant", "cepEnvelope", "cepFine", "cepDetail" },
    { "smearMs" }, { "gateDb" }, { "crushDb" }, {} };

QuickchopProcessor::QuickchopProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "QuickchopState", createLayout())
{
    formatManager.registerBasicFormats();

    gridModeParam    = apvts.getRawParameterValue ("gridMode");
    divisionParam    = apvts.getRawParameterValue ("division");
    chopBpmParam     = apvts.getRawParameterValue ("chopBpm");
    followHostParam  = apvts.getRawParameterValue ("followHost");
    loopParam        = apvts.getRawParameterValue ("loop");
    transposeParam   = apvts.getRawParameterValue ("transpose");
    pitchEnvParam      = apvts.getRawParameterValue ("pitchEnv");
    pitchEnvStartParam = apvts.getRawParameterValue ("pitchEnvStart");
    lpEnvParam         = apvts.getRawParameterValue ("lpEnv");
    lpEnvDirParam      = apvts.getRawParameterValue ("lpEnvDirection");
    lpEnvCutoffParam   = apvts.getRawParameterValue ("lpEnvCutoff");
    slicesParam    = apvts.getRawParameterValue ("slices");
    rootParam      = apvts.getRawParameterValue ("rootNote");
    playModeParam  = apvts.getRawParameterValue ("playMode");
    voiceModeParam = apvts.getRawParameterValue ("voiceMode");
    gainParam      = apvts.getRawParameterValue ("gain");
    attackParam    = apvts.getRawParameterValue ("attack");
    decayParam     = apvts.getRawParameterValue ("decay");
    sustainParam   = apvts.getRawParameterValue ("sustain");
    releaseParam   = apvts.getRawParameterValue ("release");
    pitchEnvDecayParam = apvts.getRawParameterValue ("pitchEnvDecay");
    lpEnvDecayParam    = apvts.getRawParameterValue ("lpEnvDecay");
    velocityParam  = apvts.getRawParameterValue ("velocity");
    highpassParam  = apvts.getRawParameterValue ("highpass");
    lowpassParam   = apvts.getRawParameterValue ("lowpass");
    shuffleParam           = apvts.getRawParameterValue ("shuffleOn");
    randomSliceChanceParam = apvts.getRawParameterValue ("randomSliceChance");
    fxRandomParam          = apvts.getRawParameterValue ("fxRandomOn");
    seqOnParam    = apvts.getRawParameterValue ("seqOn");
    seqStepsParam = apvts.getRawParameterValue ("seqSteps");
    seqRateParam  = apvts.getRawParameterValue ("seqRate");
    seqSwingParam = apvts.getRawParameterValue ("seqSwing");
    delayOnParam       = apvts.getRawParameterValue ("delayOn");
    delayAmountParam   = apvts.getRawParameterValue ("delayAmount");
    delayTimeParam     = apvts.getRawParameterValue ("delayTime");
    delayFeedbackParam = apvts.getRawParameterValue ("delayFeedback");
    delayFilterParam   = apvts.getRawParameterValue ("delayFilter");
    delayPingPongParam = apvts.getRawParameterValue ("delayPingPong");
    reverbOnParam      = apvts.getRawParameterValue ("reverbOn");
    reverbAmountParam  = apvts.getRawParameterValue ("reverbAmount");
    reverbTimeParam    = apvts.getRawParameterValue ("reverbTime");
    reverbLowCutParam  = apvts.getRawParameterValue ("reverbLowCut");
    reverbHighCutParam = apvts.getRawParameterValue ("reverbHighCut");
    reverbSlopeParam   = apvts.getRawParameterValue ("reverbSlope");
    filterSlopeParam   = apvts.getRawParameterValue ("filterSlope");
    ottOnParam         = apvts.getRawParameterValue ("ottOn");
    ottAmountParam     = apvts.getRawParameterValue ("ottAmount");
    ottTimeParam       = apvts.getRawParameterValue ("ottTime");
    sendRandomParam       = apvts.getRawParameterValue ("sendRandomOn");
    delaySendChanceParam  = apvts.getRawParameterValue ("sendDelayChance");
    reverbSendChanceParam = apvts.getRawParameterValue ("sendReverbChance");
    stretchModeParam   = apvts.getRawParameterValue ("stretchMode");
    sampleTempoParam   = apvts.getRawParameterValue ("sampleTempo");
    stretchLengthParam = apvts.getRawParameterValue ("stretchLength");
    stretchPitchParam  = apvts.getRawParameterValue ("stretchPitch");
    exportTailsParam   = apvts.getRawParameterValue ("exportTails");
    loopSplitParam     = apvts.getRawParameterValue ("loopSplit");
    loopLinkParam      = apvts.getRawParameterValue ("loopLink");

    for (size_t side = 0; side < loopParams.size(); ++side)
    {
        const char* const ids[] = { "loopMode", "loopStart", "loopEnd", "loopCrossfade", "loopShift" };

        for (size_t k = 0; k < loopParams[side].size(); ++k)
            loopParams[side][k] = apvts.getRawParameterValue (juce::String (ids[k]) + (side == 0 ? "" : "Right"));
    }

    for (auto* id : mangleParamIds)
        apvts.addParameterListener (id, this);
    for (auto* id : perSliceParamIds)
        apvts.addParameterListener (id, this);
    for (auto* id : includeParamIds)
        apvts.addParameterListener (id, this);
    for (auto* id : stretchParamIds)
        apvts.addParameterListener (id, this);
    for (auto* id : generatorParamIds)
        apvts.addParameterListener (id, this);

    regeneratePattern();
}


QuickchopProcessor::~QuickchopProcessor()
{
    stopTimer();
    cancelPendingUpdate();

    for (auto* id : mangleParamIds)
        apvts.removeParameterListener (id, this);
    for (auto* id : perSliceParamIds)
        apvts.removeParameterListener (id, this);
    for (auto* id : includeParamIds)
        apvts.removeParameterListener (id, this);
    for (auto* id : stretchParamIds)
        apvts.removeParameterListener (id, this);
    for (auto* id : generatorParamIds)
        apvts.removeParameterListener (id, this);

    bakeThread.reset();
}

void QuickchopProcessor::parameterChanged (const juce::String& id, float)
{
    auto listed = [&id] (auto begin, auto end) { return std::any_of (begin, end, [&id] (const char* p) { return id == p; }); };

    // The slice grid's settings matter to the render only while effects are picked per slice, but its
    // tempo also sets the length of a stretch to the tempo.
    if (listed (std::begin (generatorParamIds), std::end (generatorParamIds)))
        patternDirty = true;
    else if (fxRandomParam->load() > 0.5f || stretchFollowsTempo()
             || ! (listed (std::begin (perSliceParamIds), std::end (perSliceParamIds)) || listed (includeParamIds.begin(), includeParamIds.end())))
        mangleDirty = true;
    else
        return;

    triggerAsyncUpdate();
}

void QuickchopProcessor::handleAsyncUpdate()
{
    if (patternDirty.exchange (false))
        regeneratePattern();

    if (mangleDirty.exchange (false))
        startTimer (200);     // a pause, so a moving control renders once
}

// The mangle settings for the given parameter values.
static MangleSettings mangleSettingsFrom (const std::function<float (const char*)>& get)
{
    MangleSettings s;
    s.mix = get ("mangleMix") * 0.01f;
    s.diffuse = get ("diffuseOn") > 0.5f;
    s.diffuseAmount = get ("diffuseAmount") * 0.01f;
    s.disperse = get ("disperseOn") > 0.5f;
    s.disperseStages = juce::roundToInt (get ("disperseStages"));
    s.disperseFreq = get ("disperseFreq");
    s.freeze = get ("freezeOn") > 0.5f;
    s.freezeMs = get ("freezeMs");
    s.freezeMix = get ("freezeMix") * 0.01f;
    s.scramble = get ("scrambleOn") > 0.5f;
    s.scrambleWidth = juce::roundToInt (get ("scrambleWidth"));
    s.shift = get ("shiftOn") > 0.5f;
    s.shiftHz = get ("shiftHz");
    s.smear = get ("smearOn") > 0.5f;
    s.smearMs = get ("smearMs");
    s.gate = get ("gateOn") > 0.5f;
    s.gateDb = get ("gateDb");
    s.crush = get ("crushOn") > 0.5f;
    s.crushDb = get ("crushDb");
    s.mirror = get ("mirrorOn") > 0.5f;
    s.windowOrder = 9 + juce::jlimit (0, 6, juce::roundToInt (get ("spectralWindow")));
    s.blur = get ("blurOn") > 0.5f;
    s.blurSemitones = get ("blurWidth");
    s.cepstral = get ("cepOn") > 0.5f;
    s.formantSemitones = get ("cepFormant");
    s.envelopeDepth = get ("cepEnvelope") * 0.01f;
    s.fineDepth = get ("cepFine") * 0.01f;
    s.envelopeDetailMs = get ("cepDetail");
    return s;
}

MangleSettings QuickchopProcessor::readMangleSettings() const
{
    return mangleSettingsFrom ([this] (const char* id) { return apvts.getRawParameterValue (id)->load(); });
}

std::shared_ptr<const SampleData> QuickchopProcessor::getSourceSample() const
{
    const juce::ScopedLock sl (uiLock);
    return sourceSample;
}

StretchSettings QuickchopProcessor::stretchSettings() const noexcept
{
    StretchSettings s;
    s.semitones = stretchPitchParam->load();
    const int mode = juce::roundToInt (stretchModeParam->load());

    if (mode == 1)
        s.lengthFactor = (double) sampleTempoParam->load() / juce::jmax (1.0, effectiveBpm());
    else if (mode == 2)
        s.lengthFactor = (double) stretchLengthParam->load() * 0.01;

    s.lengthFactor = juce::jlimit (StretchSettings::minFactor, StretchSettings::maxFactor, s.lengthFactor);
    return s;
}

QuickchopProcessor::BakeResult QuickchopProcessor::renderBake (const BakeJob& job, const std::function<bool()>& shouldCancel)
{
    BakeResult r { job.source, job.stretch, job.stretched, nullptr };

    if (r.stretched == nullptr)
        r.stretched = Stretch::process (*job.source, job.stretch, shouldCancel);

    if (r.stretched == nullptr)
        return {};

    r.sample = anyMangle (job.regions) ? Mangle::processRegions (*r.stretched, job.regions, shouldCancel) : r.stretched;
    return r.sample != nullptr ? r : BakeResult {};
}

bool QuickchopProcessor::anyMangle (const std::vector<MangleRegion>& regions) noexcept
{
    return std::any_of (regions.begin(), regions.end(), [] (const MangleRegion& r) { return r.settings.anyActive(); });
}

// Renders on a background thread and hands the result back to the message thread. Starting a new
// render cancels a running one.
class QuickchopProcessor::BakeThread : public juce::Thread
{
public:
    BakeThread (QuickchopProcessor& o, BakeJob j, int gen)
        : juce::Thread ("Quickchop render"), owner (&o), job (std::move (j)), generation (gen) {}

    ~BakeThread() override { stopThread (10000); }

    void run() override
    {
        auto result = renderBake (job, [this] { return threadShouldExit(); });

        if (result.sample == nullptr || threadShouldExit())
            return;

        juce::MessageManager::callAsync ([weak = owner, result, gen = generation]
        {
            if (weak != nullptr)
                weak->finishBake (result, gen);
        });
    }

private:
    juce::WeakReference<QuickchopProcessor> owner;
    BakeJob job;
    int generation;
};

std::vector<MangleRegion> QuickchopProcessor::bakeRegions (int numSamples, double sampleRate) const
{
    const auto settings = readMangleSettings();
    const juce::int64 total = numSamples;

    if (fxRandomParam->load() < 0.5f)
        return { { 0, total, settings } };

    RandomEffects random;
    for (size_t i = 0; i < includeParamIds.size(); ++i)
        random.include[i] = apvts.getRawParameterValue (includeParamIds[i])->load() > 0.5f;
    random.perSlice = juce::roundToInt (apvts.getRawParameterValue ("fxPerSlice")->load());
    random.sliceChance = apvts.getRawParameterValue ("fxSliceChance")->load() * 0.01f;
    random.seed = effectSeed.load();
    const float variation = apvts.getRawParameterValue ("fxVariation")->load() * 0.01f;

    const auto layout = currentLayout (numSamples, sampleRate);
    std::vector<MangleRegion> regions;
    regions.reserve ((size_t) layout.count);

    for (int i = 0; i < layout.count; ++i)
    {
        MangleRegion region;
        sliceBounds (layout, total, i, region.start, region.end);
        region.settings = random.forSlice (settings, i);

        if (variation > 0.0f && random.picksFor (i))
            region.settings = varySettings (region.settings, variation, i);

        regions.push_back (region);
    }

    return regions;
}

// Moves the settings of every effect a slice plays (on in picked) from their Mangle page values
// toward a random value. At a variation of 1 any value is equally likely.
// Values move along each parameter's own curve, so frequencies and times vary evenly.
MangleSettings QuickchopProcessor::varySettings (const MangleSettings& picked, float variation, int slice) const
{
    static_assert (numMangleEffects <= 32, "each slice has 32 variation streams");
    const auto seed = effectSeed.load();
    std::vector<std::pair<const char*, float>> values;

    // Every effect the slice plays, whether picked for it or switched on on the Mangle page. Each effect
    // draws from its own stream, apart from the picking streams, so switching one effect on or off leaves
    // the others' variations as they were.
    for (int e = 0; e < numMangleEffects; ++e)
    {
        if (! picked.enabled ((MangleEffect) e))
            continue;

        auto rng = SeededRandom::forStream (seed, 0x10000u + (juce::uint32) slice * 32u + (juce::uint32) e);

        for (auto* id : effectSettingIds[(size_t) e])
        {
            auto* param = apvts.getParameter (id);
            const float current = param->getValue();
            values.emplace_back (id, param->convertFrom0to1 (current + variation * (rng.nextFloat() - current)));
        }
    }

    auto varied = mangleSettingsFrom ([&] (const char* id)
    {
        for (const auto& [variedId, value] : values)
            if (std::strcmp (variedId, id) == 0)
                return value;

        return apvts.getRawParameterValue (id)->load();
    });

    for (int e = 0; e < numMangleEffects; ++e)
        varied.enabled ((MangleEffect) e) = picked.enabled ((MangleEffect) e);

    return varied;
}

void QuickchopProcessor::installSample (std::shared_ptr<const SampleData> data)
{
    {
        const juce::ScopedLock sl (uiLock);
        uiSample = data;
        keepAlive.push_back (data);
        if (keepAlive.size() > 6)
            keepAlive.erase (keepAlive.begin());
    }

    {
        const juce::SpinLock::ScopedLockType sl (handoverLock);
        pendingSample = data;
    }
    hasPending = true;
}

void QuickchopProcessor::finishBake (const BakeResult& result, int generation)
{
    // A stretched copy stays for the next render, which needs it again unless the stretch changed.
    if (result.stretched != nullptr && result.stretched != result.source)
        stretchCache = { result.source, result.stretch, result.stretched };

    if (generation != bakeGeneration.load())
        return;

    if (result.sample != nullptr)
    {
        installSample (result.sample);
        ++mangleRenderCount;
    }

    mangleBusy = false;
}

void QuickchopProcessor::launchBake (bool blocking)
{
    auto src = getSourceSample();

    if (src == nullptr)
        return;

    // The slices of a stretched sample follow its new length, which is known before it is rendered.
    BakeJob job;
    job.source = src;
    job.stretch = stretchSettings();
    const bool stretch = job.stretch.active();
    job.regions = bakeRegions (stretch ? Stretch::outputLength (src->numSamples(), job.stretch) : src->numSamples(), src->sampleRate);

    if (! stretch)
        job.stretched = src;
    else if (stretchCache.source == src && stretchCache.settings == job.stretch)
        job.stretched = stretchCache.sample;

    const int generation = ++bakeGeneration;
    bakeThread.reset(); // cancels a running render
    bakedBpm = effectiveBpm();

    if (job.stretched != nullptr && ! anyMangle (job.regions))
    {
        mangleBusy = false;

        if (getUiSample() != job.stretched)
        {
            installSample (job.stretched);
            ++mangleRenderCount;
        }
        return;
    }

    if (blocking)
    {
        finishBake (renderBake (job, {}), generation);
        return;
    }

    mangleBusy = true;
    bakeThread = std::make_unique<BakeThread> (*this, std::move (job), generation);
    bakeThread->startThread();
}

void QuickchopProcessor::rebuildMangleNow()
{
    stopTimer();
    launchBake (true);
}

bool QuickchopProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void QuickchopProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    globalEffects.prepare (sampleRate);
    sendBuses.setSize (6, juce::jmax (samplesPerBlock, 4096));
    noteRandom = SeededRandom::forStream (shuffleSeed.load(), 1);
    wasPlaying = false;
    seqRunning = false;
    playingStep = -1;
    for (auto& v : voices)
        v.active = false;

    outputCut.prepare (sampleRate);
    outputGain = -1.0f;
}

void QuickchopProcessor::applyOutput (juce::AudioBuffer<float>& buffer)
{
    const int n = buffer.getNumSamples();
    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getWritePointer (1);
    const auto cut = cutSettings (highpassParam->load(), lowpassParam->load(), filterSlopeParam->load());

    if (outputCut.running (cut))
    {
        outputCut.setTarget (cut);
        outputCut.process (L, R, n);
    }

    // Volume glides over the block from where the last one ended.
    const float gain = juce::Decibels::decibelsToGain (gainParam->load(), -48.0f);
    const float from = outputGain < 0.0f ? gain : outputGain;
    outputGain = gain;

    if (std::abs (gain - from) > 1.0e-6f)
        buffer.applyGainRamp (0, n, from, gain);
    else if (std::abs (gain - 1.0f) > 1.0e-6f)
        buffer.applyGain (gain);
}

//==============================================================================
// Sample loading (message thread)
bool QuickchopProcessor::loadSample (const juce::File& file, juce::String& resultMessage)
{
    if (! file.existsAsFile())
    {
        resultMessage = "File not found: " + file.getFullPathName();
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));

    if (reader == nullptr)
    {
        resultMessage = "Could not open " + file.getFileName() + ". The file format is not supported.";
        return false;
    }

    constexpr juce::int64 maxFrames = 30000000; // roughly 10 minutes at 48 kHz

    if (reader->lengthInSamples < 2)
    {
        resultMessage = file.getFileName() + " is empty.";
        return false;
    }

    if (reader->lengthInSamples > maxFrames)
    {
        resultMessage = file.getFileName() + " is too long. The limit is about ten minutes.";
        return false;
    }

    auto data = std::make_shared<SampleData>();
    const int channels = reader->numChannels > 1 ? 2 : 1;
    const int frames = (int) reader->lengthInSamples;

    data->buffer.setSize (channels, frames);
    data->buffer.clear();
    data->sampleRate = reader->sampleRate > 0 ? reader->sampleRate : 44100.0;
    data->file = file;

    if (! reader->read (&data->buffer, 0, frames, 0, true, channels > 1))
    {
        resultMessage = "Could not read audio data from " + file.getFileName() + ".";
        return false;
    }

    {
        const juce::ScopedLock sl (uiLock);
        sourceSample = data;
    }

    stretchCache = {};

    {
        const juce::ScopedLock sl (pathLock);
        samplePath = file.getFullPathName();
        lastDirectory = file.getParentDirectory().getFullPathName();
        missingPath = {};
    }

    // Play the original straight away, the mangled version replaces it once it is rendered.
    installSample (data);
    launchBake (false);

    resultMessage = "Loaded " + file.getFileName() + ". " + getSampleSummary();
    return true;
}

juce::File QuickchopProcessor::parsePathText (const juce::String& text)
{
    juce::String line;

    for (auto& l : juce::StringArray::fromLines (text))
        if (l.trim().isNotEmpty())
        {
            line = l.trim();
            break;
        }

    // Strip matching quotes, as added by "Copy as path" in Windows Explorer.
    while (line.length() >= 2
           && ((line.startsWithChar ('"') && line.endsWithChar ('"'))
               || (line.startsWithChar ('\'') && line.endsWithChar ('\''))))
        line = line.substring (1, line.length() - 1).trim();

    if (line.startsWithIgnoreCase ("file://"))
    {
        line = juce::URL::removeEscapeChars (line.substring (7));

        // file:///C:/folder/file.wav
        if (line.length() > 2 && line[0] == '/' && line[2] == ':')
            line = line.substring (1);
    }

   #if ! JUCE_WINDOWS
    line = line.replace ("\\ ", " "); // shell style escaped spaces
   #endif

    if (line == "~" || line.startsWith ("~/"))
        line = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName() + line.substring (1);

    if (line.isEmpty() || ! juce::File::isAbsolutePath (line))
        return {};

    return juce::File (line);
}

bool QuickchopProcessor::loadSampleFromPathText (const juce::String& text, juce::String& resultMessage)
{
    if (text.trim().isEmpty())
    {
        resultMessage = "The clipboard is empty or does not contain text.";
        return false;
    }

    const auto file = parsePathText (text);

    if (file == juce::File())
    {
        resultMessage = "The clipboard does not contain a full file path.";
        return false;
    }

    if (file.isDirectory())
    {
        resultMessage = "The path on the clipboard is a folder, not a file.";
        return false;
    }

    if (! file.existsAsFile())
    {
        resultMessage = "No file was found at the path on the clipboard: " + file.getFullPathName();
        return false;
    }

    return loadSample (file, resultMessage);
}

bool QuickchopProcessor::loadAdjacentSample (int delta, juce::String& resultMessage)
{
    juce::File current;
    {
        const juce::ScopedLock sl (pathLock);
        if (samplePath.isNotEmpty())
            current = juce::File (samplePath);
        else if (missingPath.isNotEmpty())
            current = juce::File (missingPath);
    }

    if (current == juce::File() || ! current.getParentDirectory().isDirectory())
    {
        resultMessage = "No sample loaded.";
        return false;
    }

    juce::Array<juce::File> files;
    current.getParentDirectory().findChildFiles (files, juce::File::findFiles, false, getWildcard());

    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural (b.getFileName()) < 0;
    });

    if (files.isEmpty())
    {
        resultMessage = "No audio files found in the folder.";
        return false;
    }

    int index = files.indexOf (current);
    if (index < 0)
        index = delta > 0 ? -1 : 0;

    const int n = files.size();
    index = ((index + delta) % n + n) % n;

    juce::String msg;
    const bool ok = loadSample (files[index], msg);

    resultMessage = ok ? ("File " + juce::String (index + 1) + " of " + juce::String (n) + ". " + msg) : msg;
    return ok;
}

std::shared_ptr<const SampleData> QuickchopProcessor::getUiSample() const
{
    const juce::ScopedLock sl (uiLock);
    return uiSample;
}

juce::File QuickchopProcessor::getStartDirectory() const
{
    const juce::ScopedLock sl (pathLock);
    if (lastDirectory.isNotEmpty() && juce::File (lastDirectory).isDirectory())
        return juce::File (lastDirectory);
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory);
}

juce::String QuickchopProcessor::getSampleSummary() const
{
    auto s = getUiSample();

    if (s == nullptr)
    {
        juce::String missing;
        {
            const juce::ScopedLock sl (pathLock);
            missing = missingPath;
        }
        if (missing.isNotEmpty())
            return "The saved sample could not be found: " + missing + ".";

        return "No sample loaded.";
    }

    const auto layout = currentLayout (*s);
    const int slices = layout.count;
    const int root = juce::roundToInt (rootParam->load());
    const int playable = juce::jmin (slices, 128 - root);
    const double sliceSeconds = layout.lengthSrc / s->sampleRate;

    juce::String t;
    t << "Sample " << s->file.getFileName() << ", "
      << juce::String (s->lengthSeconds(), 2) << " seconds, "
      << (s->numChannels() > 1 ? "stereo" : "mono") << ". ";

    if (isTempoMode())
    {
        const auto division = divisionNames()[juce::roundToInt (divisionParam->load())];
        const char* source = usingHostTempo() ? "following the host tempo"
                           : followHostParam->load() > 0.5f ? "from Chop at this tempo, because the host reports no tempo"
                                                            : "set by Chop at this tempo";
        t << "Tempo sync, " << division << " chops at " << juce::String (effectiveBpm(), 1) << " BPM, "
          << source << ". " << juce::String (sliceSeconds, 3) << " seconds each, ";

        t << slices << (slices == 1 ? " slice" : " slices") << ". ";

        if (layout.truncated)
            t << "Only the first 128 slices are available. ";
    }
    else
    {
        t << slices << (slices == 1 ? " slice" : " slices") << " of "
          << juce::String (sliceSeconds, 3) << " seconds each. ";
    }

    t << "Slice 1 is note " << noteName (root);

    if (playable > 1)
        t << ", slice " << playable << " is note " << noteName (root + playable - 1);

    t << ".";

    if (std::abs (transposeParam->load()) >= 0.005f)
        t << " Transposed " << (transposeParam->load() > 0 ? "up " : "down ")
          << juce::String (std::abs (transposeParam->load()), 2) << " semitones.";

    const int stretchMode = juce::roundToInt (stretchModeParam->load());

    if (stretchMode == 1)
        t << " Stretched from " << juce::String (sampleTempoParam->load(), 1) << " to " << juce::String (effectiveBpm(), 1) << " BPM.";
    else if (stretchMode == 2)
        t << " Stretched to " << juce::roundToInt (stretchLengthParam->load()) << " percent.";

    if (std::abs (stretchPitchParam->load()) >= 0.005f)
        t << " Pitch shifted " << (stretchPitchParam->load() > 0 ? "up " : "down ")
          << juce::String (std::abs (stretchPitchParam->load()), 2) << " semitones.";

    if (pitchEnvParam->load() > 0.5f && std::abs (pitchEnvStartParam->load()) >= 0.05f)
        t << " Pitch envelope is on, starting " << juce::String (std::abs (pitchEnvStartParam->load()), 1)
          << " semitones " << (pitchEnvStartParam->load() > 0 ? "above." : "below.");

    if (loopParam->load() > 0.5f)
        t << " Loop is on.";

    if (shuffleParam->load() > 0.5f)
        t << " Slices are shuffled.";

    if (randomSliceChanceParam->load() >= 0.5f)
        t << " Random slice chance " << juce::roundToInt (randomSliceChanceParam->load()) << " percent.";

    if (fxRandomParam->load() > 0.5f)
        t << " Random effects are on.";

    if (playable < slices)
        t << " Warning: only " << playable << " of " << slices
          << " slices fit inside the MIDI note range.";

    return t;
}

//==============================================================================
// Audio thread
void QuickchopProcessor::updateSampleFromMessageThread()
{
    if (! hasPending.load())
        return;

    const juce::SpinLock::ScopedTryLockType sl (handoverLock);

    if (sl.isLocked())
    {
        audioSample = pendingSample;
        hasPending = false;

        for (auto& v : voices)
            v.active = false;

        lastSlice = -1;
    }
}

void QuickchopProcessor::beginRelease (Voice& v, float hostSamples) const noexcept
{
    if (v.releasing)
        return;

    v.releasing = true;

    if (v.level <= 0.0f)
    {
        v.active = false;
        return;
    }

    v.releaseDec = v.level / juce::jmax (1.0f, hostSamples);
}

void QuickchopProcessor::startVoice (int note, float velocity)
{
    const int key = note - bp.rootNote;

    if (audioSample != nullptr && key >= 0 && key < blockLayout.count)
        startSlice (pickSlice (key, blockLayout.count), note, velocity);
}

void QuickchopProcessor::startSlice (int idx, int noteId, float velocity)
{
    juce::int64 start = 0, end = 0;
    sliceBounds (blockLayout, audioSample->numSamples(), idx, start, end);

    if (end - start < 2)
        return;

    if (bp.mono)
        for (auto& other : voices)
            if (other.active && ! other.releasing)
                beginRelease (other, (float) (0.005 * currentSampleRate));

    Voice* chosen = nullptr;

    for (auto& v : voices)
        if (! v.active) { chosen = &v; break; }

    if (chosen == nullptr)
    {
        chosen = &voices[0];
        for (auto& v : voices)
            if (v.age < chosen->age)
                chosen = &v;
    }

    // Transpose is plain re-pitching: it changes playback speed and does not follow the tempo.
    const double ratio = audioSample->sampleRate / currentSampleRate * bp.pitchRatio;
    const double sliceHostSamples = (double) (end - start) / ratio;
    const float minFade = (float) (0.001 * currentSampleRate);
    const float fade = juce::jlimit (minFade, juce::jmax (minFade, (float) (sliceHostSamples * 0.5)),
                                     juce::jmax (minFade, bp.releaseSamples));

    chosen->active = true;
    chosen->releasing = false;
    chosen->note = noteId;
    chosen->slice = idx;
    chosen->send = bp.randomSends ? sendFor (bp.sendSeed, idx, bp.delaySendChance, bp.reverbSendChance) : sendBoth;
    chosen->heads.fill (LoopHead());

    for (auto& h : chosen->heads)
        h.pos = (double) start;

    chosen->end = (double) end;
    chosen->ratio = ratio;
    chosen->fadeHostSamples = fade;
    // Decay times are the time to fall to one percent, so each sample (or each 8 sample control
    // step of the filter) multiplies the envelope by 100 ^ (-step / decay time).
    const double ln100 = std::log (100.0);
    chosen->pitchOffset = bp.pitchEnv ? bp.pitchEnvStart : 0.0;
    chosen->pitchDecay = std::exp (-ln100 / (bp.pitchEnvDecaySeconds * currentSampleRate));
    chosen->lpActive = bp.lpEnv;
    chosen->lpHighToLow = bp.lpEnvHighToLow;
    chosen->lpCutoff = bp.lpEnvCutoff;
    chosen->lpX = 1.0f;
    chosen->lpDecay = (float) std::exp (-8.0 * ln100 / (bp.lpEnvDecaySeconds * currentSampleRate));
    chosen->ic1L = chosen->ic2L = chosen->ic1R = chosen->ic2R = 0.0f;
    chosen->lpCounter = 0;
    chosen->loop = bp.loop;
    chosen->start = (double) start;
    chosen->fadeStart = (double) end - (double) fade * ratio;
    chosen->level = 0.0f;
    chosen->attacking = true;
    chosen->attackInc = 1.0f / juce::jmax (minFade, bp.attackSamples);
    chosen->sustain = bp.sustain;
    chosen->decayDec = (1.0f - bp.sustain) / juce::jmax (1.0f, bp.decaySamples);
    chosen->releaseDec = 0.0f;
    chosen->gain = 1.0f - bp.velocitySensitivity * (1.0f - velocity);
    chosen->age = ++voiceCounter;

    lastSlice = idx;
}

void QuickchopProcessor::releaseNote (int note)
{
    for (auto& v : voices)
        if (v.active && ! v.releasing && v.note == note && (bp.gate || v.loop))
            beginRelease (v, juce::jmax ((float) (0.001 * currentSampleRate), bp.releaseSamples));
}

void QuickchopProcessor::releaseAll (bool immediate)
{
    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        if (immediate)
            v.active = false;
        else
            beginRelease (v, juce::jmax ((float) (0.001 * currentSampleRate), bp.releaseSamples));
    }
}

int QuickchopProcessor::shuffledSlice (juce::uint32 seed, int key, int count) noexcept
{
    // Fisher-Yates shuffle of the slice numbers, made again for each note: at most 128 swaps
    // and no allocation, and it follows the slice count when that changes with the tempo.
    std::array<int, maxSlices> order;
    count = juce::jlimit (1, maxSlices, count);

    for (int i = 0; i < count; ++i)
        order[(size_t) i] = i;

    SeededRandom rng (seed);

    for (int i = count - 1; i > 0; --i)
        std::swap (order[(size_t) i], order[(size_t) rng.nextInt (i + 1)]);

    return order[(size_t) juce::jlimit (0, count - 1, key)];
}

int QuickchopProcessor::pickSlice (int key, int count) noexcept
{
    if (bp.randomSliceChance > 0.0f && noteRandom.nextFloat() < bp.randomSliceChance)
        return noteRandom.nextInt (count);

    return bp.shuffle ? shuffledSlice (bp.shuffleSeed, key, count) : key;
}

void QuickchopProcessor::newShuffle()
{
    shuffleSeed = (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u;

    auto* param = apvts.getParameter ("shuffleOn");
    param->beginChangeGesture();
    param->setValueNotifyingHost (1.0f);
    param->endChangeGesture();
}

void QuickchopProcessor::newRandomEffects()
{
    effectSeed = (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u;

    auto* param = apvts.getParameter ("fxRandomOn");
    const bool wasOn = param->getValue() > 0.5f;
    param->beginChangeGesture();
    param->setValueNotifyingHost (1.0f);
    param->endChangeGesture();

    if (wasOn) // switching it on renders already
    {
        mangleDirty = true;
        triggerAsyncUpdate();
    }
}

void QuickchopProcessor::newRandomSends()
{
    sendSeed = (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u;

    auto* param = apvts.getParameter ("sendRandomOn");
    param->beginChangeGesture();
    param->setValueNotifyingHost (1.0f);
    param->endChangeGesture();
}

int QuickchopProcessor::sendFor (juce::uint32 seed, int slice, float delayChance, float reverbChance) noexcept
{
    auto rng = SeededRandom::forStream (seed, (juce::uint32) slice);
    const bool delay = rng.nextFloat() < delayChance;
    const bool reverb = rng.nextFloat() < reverbChance;
    return (delay ? sendDelay : sendNone) | (reverb ? sendReverb : sendNone);
}

void QuickchopProcessor::handleMidi (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        startVoice (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        releaseNote (m.getNoteNumber());
    else if (m.isAllSoundOff())
        releaseAll (true);
    else if (m.isAllNotesOff())
        releaseAll (false);
}

void QuickchopProcessor::updateVoiceFilter (Voice& v)
{
    const float hi = (float) juce::jmin (20000.0, currentSampleRate * 0.45);
    const float lo = juce::jmin (v.lpCutoff, hi * 0.9f);
    const float fc = v.lpHighToLow ? lo * std::pow (hi / lo, v.lpX) : hi * std::pow (lo / hi, v.lpX);
    const float g = std::tan (juce::MathConstants<float>::pi * fc / (float) currentSampleRate);
    const float k = 1.0f / 0.9f;
    v.lpA1 = 1.0f / (1.0f + g * (g + k));
    v.lpA2 = g * v.lpA1;
    v.lpA3 = g * v.lpA2;

    v.lpX *= v.lpDecay;

    if (v.lpX < 0.001f)
    {
        v.lpX = 0.0f;

        if (! v.lpHighToLow)
            v.lpActive = false; // fully open again, nothing left to filter
    }
}

QuickchopProcessor::LoopSettings QuickchopProcessor::loopSettings (int side) const noexcept
{
    const auto& prm = loopParams[(size_t) side];
    LoopSettings s;
    s.mode = (LoopMode) juce::jlimit (0, 3, juce::roundToInt (prm[0]->load()));
    s.start = prm[1]->load() * 0.01f;
    s.end = prm[2]->load() * 0.01f;
    s.crossfade = prm[3]->load() * 0.01f;
    s.shift = prm[4]->load() * 0.01f;
    return s;
}

QuickchopProcessor::LoopRegion QuickchopProcessor::loopRegion (const Voice& v, const LoopSettings& settings) const noexcept
{
    // Start and end may be either way round. A loop is at least a millisecond long, so one whose start is
    // on its end still plays.
    const double length = v.end - v.start;
    const double hostMs = v.ratio * 0.001 * currentSampleRate;
    const double minLength = juce::jmin (length, juce::jmax (2.0, hostMs));
    double from = v.start + length * juce::jmin (settings.start, settings.end);
    double to = v.start + length * juce::jmax (settings.start, settings.end);

    if (to - from < minLength)
    {
        to = juce::jmin (v.end, from + minLength);
        from = to - minLength;
    }

    // Shift moves the loop through the slice and stops at the slice's edges.
    const double shift = juce::jlimit (v.start - from, v.end - to, (double) settings.shift * length);

    LoopRegion r;
    r.mode = settings.mode;
    r.start = from + shift;
    r.end = to + shift;
    r.crossfade = settings.crossfade;
    r.shortest = juce::jmin (r.end - r.start, juce::jmax (minLength, 5.0 * hostMs));
    return r;
}

void QuickchopProcessor::advanceHead (LoopHead& h, const LoopRegion& r, double step) noexcept
{
    h.pos += h.dir * step;

    if (h.fade < 1.0f)
    {
        h.fadePos += h.fadeDir * step;
        h.fade = juce::jmin (1.0f, h.fade + h.fadeStep);
    }

    // Moves to target. The sound before the jump fades out over fadeLength source samples, and a jump
    // from far outside the loop, after the loop moved, is a plain jump to its edge.
    auto jump = [&h, step] (double over, double fadeLength, double target, double edge)
    {
        if (over > fadeLength + step)
        {
            h.pos = edge;
            h.fade = 1.0f;
            return;
        }

        if (fadeLength > step)
        {
            h.fadePos = h.pos;
            h.fadeDir = h.dir;
            h.fade = 0.0f;
            h.fadeStep = (float) (step / fadeLength);
        }

        h.pos = target;
    };

    // Turns back at an edge, reflecting what went past it.
    auto bounce = [&h, &r] (double edge)
    {
        h.pos = juce::jlimit (r.start, r.end, 2.0 * edge - h.pos);
        h.dir = -h.dir;
    };

    switch (r.mode)
    {
        case LoopMode::pingPong:
            if (h.dir > 0.0 ? h.pos >= r.end : h.pos <= r.start)
                bounce (h.dir > 0.0 ? r.end : r.start);
            break;

        case LoopMode::reverse:
            if (h.dir > 0.0)
            {
                // The note plays forward from the slice start, then turns back at the loop end.
                if (h.pos >= r.end)
                    bounce (r.end);
            }
            else
            {
                const double fadeLength = r.crossfade * (r.end - r.start);
                const double seam = r.start + fadeLength;

                if (h.pos <= seam)
                    jump (seam - h.pos, fadeLength, r.end - (seam - h.pos), r.end);
            }
            break;

        case LoopMode::forward:
        case LoopMode::shrink:
        {
            h.dir = 1.0;    // after a change from Reverse or Ping pong

            // Shrink shortens each repeat to three quarters of the last. A crossfade ends before the next
            // one starts.
            const bool shrink = r.mode == LoopMode::shrink;
            const double full = r.end - r.start;
            const double length = shrink && h.shrinkLength > 0.0 ? juce::jmin (h.shrinkLength, full) : full;
            const double next = shrink ? juce::jmax (r.shortest, 0.75 * length) : length;
            const double fadeLength = juce::jmin (r.crossfade * length, (1.0 - r.crossfade) * next);
            const double seam = r.start + length - fadeLength;

            if (h.pos >= seam)
            {
                jump (h.pos - seam, fadeLength, r.start + (h.pos - seam), r.start);

                if (shrink)
                    h.shrinkLength = next;
            }
            break;
        }
    }
}

float QuickchopProcessor::readHead (const float* data, const LoopHead& h, int last) noexcept
{
    auto read = [data, last] (double pos)
    {
        const int i0 = juce::jlimit (0, last, (int) pos);
        const int i1 = juce::jmin (i0 + 1, last);
        const float f = juce::jlimit (0.0f, 1.0f, (float) (pos - (double) i0));
        return data[i0] + (data[i1] - data[i0]) * f;
    };

    if (h.fade >= 1.0f)
        return read (h.pos);

    // Close to a quarter sine, so the power stays even, as the two sides of a loop seam are seldom alike,
    // and it starts and ends without a step.
    auto curve = [] (float x) { return x * (1.5f - 0.5f * x * x); };
    return read (h.pos) * curve (h.fade) + read (h.fadePos) * curve (1.0f - h.fade);
}

void QuickchopProcessor::renderVoice (Voice& v, float* outL, float* outR, int num)
{
    const auto& s = *audioSample;
    const float* L = s.buffer.getReadPointer (0);
    const float* R = s.numChannels() > 1 ? s.buffer.getReadPointer (1) : L;
    const int last = s.numSamples() - 1;

    // The loop follows its settings every block, so automating them moves the loop of a playing note.
    const bool split = v.loop && bp.loopSplit;
    std::array<LoopRegion, 2> regions;

    if (v.loop)
    {
        regions[0] = loopRegion (v, bp.loops[0]);

        if (split)
            regions[1] = loopRegion (v, bp.loops[1]);
    }

    auto& head = v.heads[0];

    for (int i = 0; i < num; ++i)
    {
        if (! v.loop && head.pos >= v.end)
        {
            v.active = false;
            break;
        }

        const float l = readHead (L, head, last);
        const float r = readHead (R, split ? v.heads[1] : head, last);

        if (! v.releasing)
        {
            if (v.attacking)
            {
                v.level += v.attackInc;

                if (v.level >= 1.0f)
                {
                    v.level = 1.0f;
                    v.attacking = false;
                }
            }
            else if (v.level > v.sustain)
            {
                v.level = juce::jmax (v.sustain, v.level - v.decayDec);

                if (v.level <= 0.0f)
                {
                    v.active = false; // decayed to a sustain of zero: nothing left to hear
                    return;
                }
            }

            if (! v.loop && head.pos >= v.fadeStart)
                beginRelease (v, v.fadeHostSamples);
        }
        else
        {
            v.level -= v.releaseDec;

            if (v.level <= 0.0f)
            {
                v.active = false;
                return;
            }
        }

        if (! v.active)
            return;

        float fl = l, fr = r;

        if (v.lpActive)
        {
            // Resonant two pole lowpass whose cutoff sweeps once per note. The coefficients
            // are updated every 8 samples.
            if ((v.lpCounter++ & 7) == 0)
                updateVoiceFilter (v);

            if (v.lpActive)
            {
                const float v3L = fl - v.ic2L;
                const float v1L = v.lpA1 * v.ic1L + v.lpA2 * v3L;
                const float v2L = v.ic2L + v.lpA2 * v.ic1L + v.lpA3 * v3L;
                v.ic1L = 2.0f * v1L - v.ic1L;
                v.ic2L = 2.0f * v2L - v.ic2L;
                fl = v2L;

                const float v3R = fr - v.ic2R;
                const float v1R = v.lpA1 * v.ic1R + v.lpA2 * v3R;
                const float v2R = v.ic2R + v.lpA2 * v.ic1R + v.lpA3 * v3R;
                v.ic1R = 2.0f * v1R - v.ic1R;
                v.ic2R = 2.0f * v2R - v.ic2R;
                fr = v2R;
            }
        }

        const float g = v.level * v.gain;
        outL[i] += fl * g;
        outR[i] += fr * g;

        double step = v.ratio;

        if (v.pitchOffset != 0.0)
        {
            step *= std::exp2 (v.pitchOffset * (1.0 / 12.0));
            v.pitchOffset *= v.pitchDecay;

            if (std::abs (v.pitchOffset) < 0.005)
                v.pitchOffset = 0.0;
        }

        if (! v.loop)
        {
            head.pos += step;
        }
        else
        {
            advanceHead (head, regions[0], step);

            if (split)
                advanceHead (v.heads[1], regions[1], step);
        }
    }

    // Without Split channels the right playhead follows the left one, ready for Split to be turned on.
    if (! split)
        v.heads[1] = head;
}

void QuickchopProcessor::renderSegment (juce::AudioBuffer<float>& buffer, int start, int num)
{
    if (num <= 0 || audioSample == nullptr)
        return;

    auto* outL = buffer.getWritePointer (0) + start;
    auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) + start : outL;

    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        // Voices sent to an effect play into its pair of send channels: 0 delay, 2 reverb, 4 both.
        if (routeSends && v.send != sendNone)
        {
            const int channel = 2 * (v.send - 1);
            renderVoice (v, sendBuses.getWritePointer (channel) + start, sendBuses.getWritePointer (channel + 1) + start, num);
        }
        else
        {
            renderVoice (v, outL, outR, num);
        }
    }
}

void QuickchopProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    buffer.clear();

    updateSampleFromMessageThread();

    const double sr = currentSampleRate;
    double ppq = 0.0;
    bool ppqValid = false, transportPlaying = false;

    {
        bool valid = false, playing = false;

        if (auto* ph = getPlayHead())
        {
            if (auto pos = ph->getPosition())
            {
                playing = pos->getIsPlaying();

                if (auto beats = pos->getPpqPosition())
                {
                    ppq = *beats;
                    ppqValid = true;
                }

                if (auto b = pos->getBpm())
                    if (*b > 0.0)
                    {
                        hostBpm = *b;
                        valid = true;
                    }
            }
        }

        hostBpmValid = valid;

        // Random slices start from the same point each time playback starts, so renders repeat.
        if (playing && ! wasPlaying)
            noteRandom = SeededRandom::forStream (shuffleSeed.load(), 1);

        wasPlaying = playing;
        transportPlaying = playing;
    }

    bp.tempoMode = isTempoMode();
    bp.beats = beatsForDivision (juce::roundToInt (divisionParam->load()));
    bp.bpm = effectiveBpm();
    bp.slices = juce::jlimit (1, maxSlices, juce::roundToInt (slicesParam->load()));
    bp.rootNote = juce::jlimit (0, 127, juce::roundToInt (rootParam->load()));
    bp.gate = playModeParam->load() > 0.5f;
    bp.mono = voiceModeParam->load() > 0.5f;
    bp.loop = loopParam->load() > 0.5f;
    bp.pitchRatio = std::pow (2.0, (double) transposeParam->load() / 12.0);
    bp.pitchEnv = pitchEnvParam->load() > 0.5f;
    bp.pitchEnvStart = (double) pitchEnvStartParam->load();
    bp.lpEnv = lpEnvParam->load() > 0.5f;
    bp.lpEnvHighToLow = lpEnvDirParam->load() < 0.5f;
    bp.lpEnvCutoff = lpEnvCutoffParam->load();
    bp.pitchEnvDecaySeconds = (double) pitchEnvDecayParam->load() * 0.001;
    bp.lpEnvDecaySeconds = (double) lpEnvDecayParam->load() * 0.001;
    bp.velocitySensitivity = juce::jlimit (0.0f, 1.0f, velocityParam->load() * 0.01f);
    bp.attackSamples = (float) (attackParam->load() * 0.001 * sr);
    bp.decaySamples = (float) (decayParam->load() * 0.001 * sr);
    bp.sustain = juce::jlimit (0.0f, 1.0f, sustainParam->load() * 0.01f);
    bp.releaseSamples = (float) (releaseParam->load() * 0.001 * sr);
    bp.shuffle = shuffleParam->load() > 0.5f;
    bp.shuffleSeed = shuffleSeed.load();
    bp.randomSliceChance = randomSliceChanceParam->load() * 0.01f;
    bp.randomSends = sendRandomParam->load() > 0.5f;
    bp.sendSeed = sendSeed.load();
    bp.delaySendChance = delaySendChanceParam->load() * 0.01f;
    bp.reverbSendChance = reverbSendChanceParam->load() * 0.01f;
    bp.loopSplit = loopSplitParam->load() > 0.5f;
    bp.loops[0] = loopSettings (0);
    bp.loops[1] = loopSettings (1);

    if (loopLinkParam->load() > 0.5f)   // linked channels share the loop, each with its own mode
    {
        const auto rightMode = bp.loops[1].mode;
        bp.loops[1] = bp.loops[0];
        bp.loops[1].mode = rightMode;
    }

    // Sends matter only with Random sends on and the delay or the reverb running. Hosts send blocks no
    // longer than prepareToPlay said; a longer one plays every voice into both effects.
    const auto fx = effectSettings();
    routeSends = bp.randomSends && globalEffects.usesSends (fx) && numSamples <= sendBuses.getNumSamples();

    if (routeSends)
        sendBuses.clear (0, numSamples);

    // With effects picked per slice, the render follows the slice grid, which can follow the
    // host tempo. Ask once for a new render when that tempo changes. Parameter changes, such
    // as Chop at this tempo, ask through parameterChanged.
    if (((fxRandomParam->load() > 0.5f && bp.tempoMode) || stretchFollowsTempo()) && usingHostTempo()
        && std::abs (bp.bpm - bakedBpm.load()) > 0.001)
    {
        bakedBpm = bp.bpm;
        mangleDirty = true;
        triggerAsyncUpdate();
    }

    if (audioSample != nullptr)
        blockLayout = computeLayout (audioSample->numSamples(), audioSample->sampleRate, bp.tempoMode, bp.slices, bp.beats, bp.bpm);

    scheduleSequencer (transportPlaying && ppqValid && hostBpmValid.load(), ppq, hostBpm.load(), numSamples);

    // Render up to each event, then play it. At the same sample, sequencer events come first.
    int pos = 0, nextSeq = 0;

    auto playSequencerUntil = [&] (int limit)
    {
        for (; nextSeq < numSeqEvents && seqEvents[(size_t) nextSeq].sample <= limit; ++nextSeq)
        {
            const int evPos = juce::jlimit (pos, numSamples, seqEvents[(size_t) nextSeq].sample);
            renderSegment (buffer, pos, evPos - pos);
            pos = evPos;
            playSequencerEvent (seqEvents[(size_t) nextSeq]);
        }
    };

    for (const auto meta : midi)
    {
        const int evPos = juce::jlimit (pos, numSamples, meta.samplePosition);
        playSequencerUntil (evPos);
        renderSegment (buffer, pos, evPos - pos);
        pos = evPos;
        handleMidi (meta.getMessage());
    }

    playSequencerUntil (numSamples);
    renderSegment (buffer, pos, numSamples - pos);

    // The output holds every voice; the sends hold the voices sent to each effect.
    const float* sends[6] = {};

    if (routeSends)
        for (int ch = 0; ch < 6; ++ch)
        {
            buffer.addFrom (ch & 1, 0, sendBuses, ch, 0, numSamples);
            sends[ch] = sendBuses.getReadPointer (ch);
        }

    globalEffects.process (fx, buffer.getWritePointer (0), buffer.getWritePointer (1), routeSends ? sends : nullptr, numSamples);
    applyOutput (buffer);
}

//==============================================================================
// Sequencer
int QuickchopProcessor::getSequencerSteps() const noexcept
{
    return juce::jlimit (1, maxPatternSteps, juce::roundToInt (seqStepsParam->load()));
}

void QuickchopProcessor::scheduleSequencer (bool transportRunning, double ppq, double bpm, int numSamples)
{
    numSeqEvents = 0;

    if (! transportRunning || seqOnParam->load() < 0.5f || audioSample == nullptr || bpm <= 0.0)
    {
        if (seqRunning)
        {
            releaseSequencerVoices();
            seqRunning = false;
            playingStep = -1;
        }

        return;
    }

    const double beatsPerSample = bpm / (60.0 * currentSampleRate);
    const double blockEnd = ppq + numSamples * beatsPerSample;
    double from = ppq;

    // Carry on exactly where the last block ended, so no hit is lost or played twice. The host's
    // position may differ a little, after a tempo change within the block. A jump, such as a loop
    // or a move of the play cursor, cuts the hits that are still sounding.
    if (seqRunning && std::abs (ppq - seqNextPpq) <= juce::jmax (2.0 * beatsPerSample, 0.01))
        from = seqNextPpq;
    else if (seqRunning)
        releaseSequencerVoices();

    seqRunning = true;
    seqNextPpq = blockEnd;

    const auto clock = patternClock();
    auto sampleAt = [&] (double beat) { return juce::jlimit (0, numSamples - 1, (int) std::ceil ((beat - ppq) / beatsPerSample - 1.0e-6)); };

    auto add = [this] (const SequencerEvent& e)
    {
        if (numSeqEvents < (int) seqEvents.size())
            seqEvents[(size_t) numSeqEvents++] = e;
    };

    // Steps before this one have ended before the block starts. Events come out in time order.
    clock.forEachHit (juce::jmax ((juce::int64) 0, (juce::int64) std::floor (from / clock.stepBeats) - 1), blockEnd,
                      [this] (int index) { return getPatternStep (index); },
                      [&] (juce::int64 n, int index, int h, const PatternStep& step, double on, double off)
    {
        const int noteId = -1 - (int) ((n * 4 + h) % 1000000);

        if (on >= from && on < blockEnd)
            add ({ sampleAt (on), noteId, step.slice, index, (float) step.velocity * 0.01f, true });

        if (off >= from && off < blockEnd)
            add ({ sampleAt (off), noteId, step.slice, index, 0.0f, false });
    });
}

QuickchopProcessor::PatternClock QuickchopProcessor::patternClock() const noexcept
{
    PatternClock c;
    c.steps = getSequencerSteps();
    c.stepBeats = sequencerStepBeats (juce::roundToInt (seqRateParam->load()));
    c.swingDelay = (double) seqSwingParam->load() * 0.01 * 0.5 * c.stepBeats;
    return c;
}

void QuickchopProcessor::playSequencerEvent (const SequencerEvent& e)
{
    if (! e.on)
    {
        releaseNote (e.noteId);
        return;
    }

    startSlice (e.slice % blockLayout.count, e.noteId, e.velocity);
    playingStep = e.step;
}

void QuickchopProcessor::releaseSequencerVoices()
{
    for (auto& v : voices)
        if (v.active && ! v.releasing && v.note < 0 && (bp.gate || v.loop))
            beginRelease (v, juce::jmax ((float) (0.001 * currentSampleRate), bp.releaseSamples));
}

//==============================================================================
// Pattern (message thread)
PatternStep QuickchopProcessor::getPatternStep (int index) const noexcept
{
    return PatternStep::unpack (pattern[(size_t) juce::jlimit (0, maxPatternSteps - 1, index)].load (std::memory_order_relaxed));
}

void QuickchopProcessor::setPatternStep (int index, const PatternStep& step)
{
    pattern[(size_t) juce::jlimit (0, maxPatternSteps - 1, index)] = step.pack();
    ++patternVersion;
    tellHostPatternChanged();
}

void QuickchopProcessor::newPattern()
{
    patternSeed = (juce::uint32) juce::Random::getSystemRandom().nextInt() | 1u;
    regeneratePattern();
    tellHostPatternChanged();
}

int QuickchopProcessor::getPatternSliceCount() const
{
    if (auto s = getUiSample())
        return currentLayout (*s).count;

    return isTempoMode() ? 16 : juce::jlimit (1, maxSlices, juce::roundToInt (slicesParam->load()));
}

void QuickchopProcessor::regeneratePattern()
{
    auto amount = [this] (const char* id) { return apvts.getRawParameterValue (id)->load() * 0.01f; };

    GrooveSettings g;
    g.seed = patternSeed.load();
    g.sliceCount = getPatternSliceCount();
    g.variety = amount ("genVariety");
    g.rests = amount ("genRests");
    g.repeats = amount ("genRepeats");
    g.accents = amount ("genAccents");
    storePattern (makeGroove (g));
}

void QuickchopProcessor::storePattern (const Pattern& p)
{
    for (size_t i = 0; i < p.size(); ++i)
        pattern[i] = p[i].pack();

    ++patternVersion;
}

// Tells the host once the edits pause, so a held key makes one change.
void QuickchopProcessor::tellHostPatternChanged()
{
    const int notice = ++hostNoticeCount;

    juce::Timer::callAfterDelay (600, [weak = juce::WeakReference<QuickchopProcessor> (this), notice]
    {
        if (weak != nullptr && weak->hostNoticeCount == notice)
            weak->updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    });
}

// Each step as "slice,velocity,hits", with slice -1 for a rest, separated by spaces.
juce::String QuickchopProcessor::patternToText() const
{
    juce::StringArray steps;

    for (int i = 0; i < maxPatternSteps; ++i)
    {
        const auto s = getPatternStep (i);
        steps.add (juce::String (s.slice) + "," + juce::String (s.velocity) + "," + juce::String (s.hits));
    }

    return steps.joinIntoString (" ");
}

Pattern QuickchopProcessor::patternFromText (const juce::String& text)
{
    Pattern p;
    const auto steps = juce::StringArray::fromTokens (text, " ", "");

    for (int i = 0; i < juce::jmin (maxPatternSteps, steps.size()); ++i)
    {
        const auto fields = juce::StringArray::fromTokens (steps[i], ",", "");

        if (fields.size() == 3)
            p[(size_t) i] = { juce::jlimit (-1, maxSlices - 1, fields[0].getIntValue()), juce::jlimit (1, 100, fields[1].getIntValue()),
                              juce::jlimit (1, 4, fields[2].getIntValue()) };
    }

    return p;
}

//==============================================================================
juce::AudioProcessorEditor* QuickchopProcessor::createEditor()
{
    return new QuickchopEditor (*this);
}

void QuickchopProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();

    {
        const juce::ScopedLock sl (pathLock);
        state.setProperty ("samplePath", samplePath.isNotEmpty() ? samplePath : missingPath, nullptr);
        state.setProperty ("lastDirectory", lastDirectory, nullptr);
    }
    state.setProperty ("editorPage", lastEditorPage.load(), nullptr);
    state.setProperty ("shuffleSeed", (int) shuffleSeed.load(), nullptr);
    state.setProperty ("effectSeed", (int) effectSeed.load(), nullptr);
    state.setProperty ("patternSeed", (int) patternSeed.load(), nullptr);
    state.setProperty ("sendSeed", (int) sendSeed.load(), nullptr);
    state.setProperty ("pattern", patternToText(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void QuickchopProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));

    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    auto tree = juce::ValueTree::fromXml (*xml);
    lastEditorPage = juce::jlimit (0, numPages - 1, (int) tree.getProperty ("editorPage", 0));
    shuffleSeed = (juce::uint32) (int) tree.getProperty ("shuffleSeed", 1);
    effectSeed = (juce::uint32) (int) tree.getProperty ("effectSeed", 1);
    patternSeed = (juce::uint32) (int) tree.getProperty ("patternSeed", 1);
    sendSeed = (juce::uint32) (int) tree.getProperty ("sendSeed", 1);
    apvts.replaceState (tree);

    // The saved pattern keeps its edits. A project without one gets the generator's pattern. Either
    // way, the generator settings that replaceState just changed must not make it again.
    const auto patternText = tree.getProperty ("pattern").toString();
    patternDirty = false;

    if (patternText.isNotEmpty())
        storePattern (patternFromText (patternText));
    else
        regeneratePattern();

    const auto path = tree.getProperty ("samplePath").toString();

    {
        const juce::ScopedLock sl (pathLock);
        lastDirectory = tree.getProperty ("lastDirectory").toString();
    }

    if (path.isNotEmpty())
    {
        juce::String msg;
        if (! loadSample (juce::File (path), msg))
        {
            const juce::ScopedLock sl (pathLock);
            missingPath = path;
        }
    }
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new QuickchopProcessor();
}
