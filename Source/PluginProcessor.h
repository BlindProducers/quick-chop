#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "SampleData.h"
#include "Mangle.h"
#include "SeededRandom.h"
#include "Groove.h"
#include "GlobalEffects.h"
#include "Stretch.h"
#include <array>
#include <memory>
#include <vector>

//==============================================================================
class QuickchopProcessor : public juce::AudioProcessor,
                          private juce::AsyncUpdater,
                          private juce::Timer,
                          private juce::AudioProcessorValueTreeState::Listener
{
public:
    QuickchopProcessor();
    ~QuickchopProcessor() override;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Quickchop"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    // Sample handling (message thread only)
    bool loadSample (const juce::File& file, juce::String& resultMessage);
    bool loadAdjacentSample (int delta, juce::String& resultMessage);

    // Loads the file whose path is in the given text, usually taken from the clipboard.
    // Accepts plain paths, quoted paths, file:// URLs and paths starting with ~.
    bool loadSampleFromPathText (const juce::String& text, juce::String& resultMessage);
    static juce::File parsePathText (const juce::String& text);
    std::shared_ptr<const SampleData> getUiSample() const;
    juce::String getWildcard() const { return formatManager.getWildcardForAllFormats(); }
    juce::File getStartDirectory() const;

    // Human readable description of the current sample and slice layout.
    juce::String getSampleSummary() const;

    // Slice that was most recently triggered, or -1. Safe from any thread.
    int getLastSlice() const noexcept { return lastSlice.load(); }

    // How the sample is divided. In equal mode every slice has the same length and the
    // count is chosen by the user. In tempo mode every slice is one note value long at
    // the current tempo and the count follows from the sample length.
    struct SliceLayout
    {
        int count = 1;
        double lengthSrc = 0.0;   // slice length in source samples
        bool truncated = false;   // more slices would fit than the 128 allowed
    };

    static SliceLayout computeLayout (int totalSamples, double srcRate, bool tempoMode,
                                      int slices, double beats, double bpm);
    static void sliceBounds (const SliceLayout& layout, juce::int64 total, int index,
                             juce::int64& start, juce::int64& end);
    static double beatsForDivision (int index);
    static const juce::StringArray& divisionNames();

    SliceLayout currentLayout (const SampleData& s) const;
    SliceLayout currentLayout (int numSamples, double sampleRate) const;
    bool isTempoMode() const noexcept { return gridModeParam->load() > 0.5f; }
    double effectiveBpm() const noexcept;
    // True when the chop grid is following a tempo reported by the host.
    bool usingHostTempo() const noexcept { return followHostParam->load() > 0.5f && hostBpmValid.load(); }

    // Stretch and Mangle. The loaded sample is stretched, then the mangle effects are rendered into the
    // stretched copy, offline on a background thread a moment after a control changes.
    MangleSettings readMangleSettings() const;

    // The stretch the next render does. In Tempo mode the sample goes from Sample tempo to the tempo
    // the slice grid uses.
    StretchSettings stretchSettings() const noexcept;
    bool stretchFollowsTempo() const noexcept { return juce::roundToInt (stretchModeParam->load()) == 1; }

    // What the next mangle render does to a sample of this length: one region for the whole sample,
    // or with Random effects on, one region for each slice with its own effects and settings.
    std::vector<MangleRegion> bakeRegions (int numSamples, double sampleRate) const;
    void rebuildMangleNow();                       // blocking version, used by tests
    bool isMangleBusy() const noexcept { return mangleBusy.load(); }
    int getMangleRenderCount() const noexcept { return mangleRenderCount.load(); }

    // Randomizer (message thread). Each picks a new seed and switches its randomizer on. The seeds
    // are saved in the project, so it always plays and renders the same.
    void newShuffle();
    void newRandomEffects();
    void newRandomSends();

    // Where a slice's voices go with Random sends on: the delay, the reverb, both, or neither. The same
    // seed gives each slice the same choice, and each chance decides only its own effect.
    enum Send { sendNone = 0, sendDelay = 1, sendReverb = 2, sendBoth = 3 };
    static int sendFor (juce::uint32 seed, int slice, float delayChance, float reverbChance) noexcept;

    // The slice a key plays when the slices are shuffled. The same seed and count give the same order.
    static int shuffledSlice (juce::uint32 seed, int key, int count) noexcept;

    // The parameters that let the effect randomizer pick each effect, in MangleEffect order.
    static const std::array<const char*, numMangleEffects> includeParamIds;

    // Sequencer. While the host plays, it plays the pattern in time with the project, one step per
    // step length, counted from the project start.
    static const juce::StringArray& sequencerRateNames();
    static double sequencerStepBeats (int rateIndex);
    int getSequencerSteps() const noexcept;

    // The pattern (any thread for reading, message thread for changes). Each change raises the
    // version, and edits and new patterns tell the host the project changed once they pause.
    PatternStep getPatternStep (int index) const noexcept;
    void setPatternStep (int index, const PatternStep& step);
    void newPattern();                                  // a new seed for the generator
    int getPatternVersion() const noexcept { return patternVersion.load(); }

    // Slices the pattern plays from: those of the loaded sample. A step's slice wraps around this count.
    int getPatternSliceCount() const;

    // The step the sequencer played last, or -1 while it is stopped.
    int getPlayingStep() const noexcept { return playingStep.load(); }

    // Export (message thread): the slices in order, or one pass of the sequencer's pattern, as audio with
    // every setting and effect, or as MIDI notes that play the same on this plugin. Both use the host
    // tempo, or Chop at this tempo without one, and audio the host's sample rate.
    enum class ExportSource { slices, pattern };

    struct ExportAudio
    {
        juce::AudioBuffer<float> buffer;
        double sampleRate = 44100.0;
    };

    // Without tails the audio is exactly one pass long, and the tails of the pass before wrap into its
    // start, so it loops cleanly. With tails it runs on until they have died away.
    ExportAudio renderExportAudio (ExportSource source, bool tails);
    juce::MidiFile exportMidi (ExportSource source) const;

    // Writes the export to a new file in folder, named after the sample. Audio uses Render tails.
    struct ExportFile
    {
        juce::File file;
        juce::String length;    // such as "3.84 seconds" or "16 notes"
        juce::String error;     // what went wrong, or empty
    };

    ExportFile writeExport (ExportSource source, bool asMidi, const juce::File& folder);

    // Writes the export to the Music/Quickchop folder and puts the file on the clipboard, ready to paste
    // into a project. Returns what to announce.
    juce::String exportToClipboard (ExportSource source, bool asMidi);
    bool exportTailsOn() const noexcept { return exportTailsParam->load() > 0.5f; }

    // Output effects. The delay follows the host tempo, or Chop at this tempo without one.
    static const juce::StringArray& delayTimeNames();
    static const juce::StringArray& slopeNames();      // the filter slopes, 12 to 48 dB per octave
    static double delayTimeBeats (int index);
    GlobalEffectSettings effectSettings() const noexcept;

    // Which editor page was open last (0 main, 1 mangle, 2 movement, 3 random, 4 sequencer, 5 effects).
    // Kept when the window closes and saved in the project.
    static constexpr int numPages = 7;
    std::atomic<int> lastEditorPage { 0 };

    static juce::String noteName (int midiNote);
    static int parseNoteName (const juce::String& text);

    juce::AudioProcessorValueTreeState apvts;

    static constexpr int maxSlices = 128;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    //==========================================================================
    enum class LoopMode { forward, reverse, pingPong, shrink };

    // A side's loop settings: the Loop settings, or the right channel's with Split channels on. Start, end
    // and shift are fractions of the slice, the crossfade a fraction of the loop.
    struct LoopSettings
    {
        LoopMode mode = LoopMode::forward;
        float start = 0.0f, end = 1.0f, crossfade = 0.0f, shift = 0.0f;
    };

    // A side's loop for one voice in source samples, worked out each block.
    struct LoopRegion
    {
        LoopMode mode = LoopMode::forward;
        double start = 0.0, end = 0.0;
        float crossfade = 0.0f;
        double shortest = 0.0;      // Shrink stops shortening here
    };

    // A playhead through the sample. A voice has one per output channel, which move as one until Split
    // channels is on.
    struct LoopHead
    {
        double pos = 0.0;
        double dir = 1.0;               // 1 forward, -1 backward
        double shrinkLength = 0.0;      // Shrink: the loop's current length, 0 before the first repeat
        double fadePos = 0.0;           // where the sound before the last jump reads during a crossfade
        double fadeDir = 1.0;
        float fade = 1.0f;              // crossfade progress, 1 when none runs
        float fadeStep = 0.0f;
    };

    struct Voice
    {
        bool active = false;
        bool releasing = false;
        bool loop = false;
        double start = 0.0;
        double pitchOffset = 0.0;   // semitones, decays towards zero after the note starts
        double pitchDecay = 0.0;    // per sample multiplier
        bool lpActive = false;      // lowpass envelope filter running
        bool lpHighToLow = true;
        float lpCutoff = 300.0f;
        float lpX = 1.0f;           // envelope position, 1 at the start of the note and 0 when done
        float lpDecay = 1.0f;       // per control step multiplier
        float lpA1 = 0.0f, lpA2 = 0.0f, lpA3 = 0.0f;
        float ic1L = 0.0f, ic2L = 0.0f, ic1R = 0.0f, ic2R = 0.0f;
        int lpCounter = 0;
        int note = 0;
        int slice = 0;
        int send = sendBoth;
        std::array<LoopHead, 2> heads;
        double end = 0.0;
        double fadeStart = 0.0;     // source position where the end-of-slice fade begins
        double ratio = 1.0;         // source samples per host sample
        float fadeHostSamples = 1.0f;
        float level = 0.0f;
        bool attacking = true;
        float attackInc = 1.0f;
        float decayDec = 0.0f;      // per sample, from full level down to sustain
        float sustain = 1.0f;
        float releaseDec = 0.0f;
        float gain = 1.0f;
        juce::uint64 age = 0;
    };

    struct BlockParams
    {
        int slices = 16;
        bool tempoMode = false;
        double beats = 0.25;
        double bpm = 120.0;
        int rootNote = 36;
        bool gate = false;
        bool mono = false;
        bool loop = false;
        double pitchRatio = 1.0;
        bool pitchEnv = false;
        double pitchEnvStart = 0.0;
        double pitchEnvDecaySeconds = 0.046;
        bool lpEnv = false;
        bool lpEnvHighToLow = true;
        float lpEnvCutoff = 300.0f;
        double lpEnvDecaySeconds = 0.184;
        float velocitySensitivity = 0.5f;
        float attackSamples = 1.0f;
        float decaySamples = 1.0f;
        float sustain = 1.0f;
        float releaseSamples = 1.0f;
        bool shuffle = false;
        juce::uint32 shuffleSeed = 1;
        float randomSliceChance = 0.0f;     // 0 to 1
        bool randomSends = false;
        juce::uint32 sendSeed = 1;
        float delaySendChance = 0.5f, reverbSendChance = 0.5f;
        bool loopSplit = false;
        std::array<LoopSettings, 2> loops;   // left (or both channels) and right
    };

    void updateSampleFromMessageThread();
    void handleMidi (const juce::MidiMessage& m);
    void startVoice (int note, float velocity);
    void startSlice (int slice, int noteId, float velocity);
    int pickSlice (int key, int count) noexcept;
    void releaseNote (int note);
    void releaseAll (bool immediate);
    void beginRelease (Voice& v, float hostSamples) const noexcept;
    void renderSegment (juce::AudioBuffer<float>& buffer, int start, int num);
    void renderVoice (Voice& v, float* outL, float* outR, int num);
    LoopRegion loopRegion (const Voice& v, const LoopSettings& settings) const noexcept;
    LoopSettings loopSettings (int side) const noexcept;
    static void advanceHead (LoopHead& h, const LoopRegion& r, double step) noexcept;
    static float readHead (const float* data, const LoopHead& h, int last) noexcept;

    // Sequencer, audio thread. Hits use negative note ids, so MIDI note offs never end them.
    struct SequencerEvent
    {
        int sample = 0;
        int noteId = -1;
        int slice = 0;
        int step = 0;
        float velocity = 1.0f;
        bool on = true;
    };

    // The timing of the sequencer's hits, shared by playback and the export. Swing delays every second
    // step, by up to half a step.
    struct PatternClock
    {
        int steps = 16;
        double stepBeats = 0.25, swingDelay = 0.0;

        double stepStart (juce::int64 n) const noexcept { return (double) n * stepBeats + ((n & 1) != 0 ? swingDelay : 0.0); }

        // Calls hit (n, index, h, step, on, off) for each hit of steps first and on that start before
        // endBeat, in time order. n counts steps from the project start, index is the step in the pattern,
        // h the hit within the step, and on and off are in beats from the project start.
        template <typename GetStep, typename Hit>
        void forEachHit (juce::int64 first, double endBeat, GetStep&& getStep, Hit&& hit) const
        {
            for (auto n = first; stepStart (n) < endBeat; ++n)
            {
                const int index = (int) (n % steps);
                const auto step = getStep (index);

                if (step.isRest())
                    continue;

                const double t0 = stepStart (n);
                const double hitBeats = (stepStart (n + 1) - t0) / step.hits;

                for (int h = 0; h < step.hits; ++h)
                {
                    const double on = t0 + h * hitBeats;
                    hit (n, index, h, step, on, on + hitBeats);
                }
            }
        }
    };

    PatternClock patternClock() const noexcept;
    void scheduleSequencer (bool transportRunning, double ppq, double bpm, int numSamples);
    void playSequencerEvent (const SequencerEvent& e);
    void releaseSequencerVoices();

    // A note of the export, in beats from its start.
    struct ExportNote
    {
        double on = 0.0, off = 0.0;
        int slice = 0;
        float velocity = 1.0f;
    };

    std::vector<ExportNote> exportNotes (ExportSource source, double& lengthBeats) const;

    // How long a slice plays from start to end at the Transpose speed.
    double sliceSeconds (const SliceLayout& layout, const SampleData& sample, int slice) const;

    // The host tempo, or Chop at this tempo when the host reports none. The delay and the export follow it.
    double projectBpm() const noexcept;

    //==========================================================================
    // One render: the loaded sample, stretched unless stretched is set already, then mangled.
    struct BakeJob
    {
        std::shared_ptr<const SampleData> source, stretched;
        StretchSettings stretch;
        std::vector<MangleRegion> regions;
    };

    struct BakeResult
    {
        std::shared_ptr<const SampleData> source;
        StretchSettings stretch;
        std::shared_ptr<const SampleData> stretched, sample;   // sample is empty when the render stopped
    };

    // The last stretched copy and what it was made from (message thread).
    struct StretchCache
    {
        std::shared_ptr<const SampleData> source;
        StretchSettings settings;
        std::shared_ptr<const SampleData> sample;
    };

    class BakeThread;
    static BakeResult renderBake (const BakeJob& job, const std::function<bool()>& shouldCancel);
    static bool anyMangle (const std::vector<MangleRegion>& regions) noexcept;
    void launchBake (bool blocking);
    void installSample (std::shared_ptr<const SampleData> data);
    void finishBake (const BakeResult& result, int generation);
    std::shared_ptr<const SampleData> getSourceSample() const;
    MangleSettings varySettings (const MangleSettings& picked, float variation, int slice) const;
    void parameterChanged (const juce::String& id, float) override;
    void handleAsyncUpdate() override;
    void timerCallback() override { stopTimer(); launchBake (false); }

    juce::AudioFormatManager formatManager;
    std::shared_ptr<const SampleData> sourceSample;    // the loaded file, guarded by uiLock
    std::atomic<int> bakeGeneration { 0 };
    std::atomic<bool> mangleBusy { false };
    std::atomic<int> mangleRenderCount { 0 };
    std::unique_ptr<BakeThread> bakeThread;
    StretchCache stretchCache;
    std::atomic<double> bakedBpm { 0.0 };          // the tempo of the slice grid and the stretch the last render used

    std::atomic<juce::uint32> shuffleSeed { 1 }, effectSeed { 1 }, patternSeed { 1 }, sendSeed { 1 };

    // What the next async update does: make the pattern again, render the mangle, or both.
    std::atomic<bool> patternDirty { false }, mangleDirty { false };

    void regeneratePattern();
    void storePattern (const Pattern& p);
    void tellHostPatternChanged();
    juce::String patternToText() const;
    static Pattern patternFromText (const juce::String& text);

    std::array<std::atomic<juce::uint32>, maxPatternSteps> pattern;   // PatternStep::pack()
    std::atomic<int> patternVersion { 0 }, playingStep { -1 };
    int hostNoticeCount = 0;           // message thread: the last edit's number, for the pause before telling the host

    // Message thread side
    mutable juce::CriticalSection uiLock;
    std::shared_ptr<const SampleData> uiSample;
    std::vector<std::shared_ptr<const SampleData>> keepAlive;
    juce::String samplePath;
    juce::String missingPath;
    juce::String lastDirectory;
    mutable juce::CriticalSection pathLock;

    // Hand over to audio thread
    juce::SpinLock handoverLock;
    std::shared_ptr<const SampleData> pendingSample;
    std::atomic<bool> hasPending { false };

    // Audio thread side
    std::shared_ptr<const SampleData> audioSample;
    std::array<Voice, 32> voices;
    juce::uint64 voiceCounter = 0;
    double currentSampleRate = 44100.0;
    BlockParams bp;
    SeededRandom noteRandom { 1 };     // random slice chance, restarted when playback starts
    bool wasPlaying = false;
    SliceLayout blockLayout;           // the slice grid of this block, set when a sample is loaded

    std::array<SequencerEvent, 512> seqEvents;
    int numSeqEvents = 0;
    bool seqRunning = false;
    double seqNextPpq = 0.0;           // where the last block ended, in beats

    // Output effects. While sends are in use, voices sent to an effect play into its pair of channels
    // in sendBuses (delay only, reverb only, both) instead of the output.
    GlobalEffects globalEffects;
    juce::AudioBuffer<float> sendBuses;
    bool routeSends = false;

    // The output section after the effects: the highpass and lowpass, off at their end stops, then Volume.
    void applyOutput (juce::AudioBuffer<float>& buffer);
    void updateVoiceFilter (Voice& v);
    globalfx::CutFilters outputCut;
    float outputGain = -1.0f;      // the gain the last block ended at
    std::atomic<int> lastSlice { -1 };
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<bool> hostBpmValid { false };

    std::atomic<float>* gridModeParam = nullptr;
    std::atomic<float>* divisionParam = nullptr;
    std::atomic<float>* chopBpmParam = nullptr;
    std::atomic<float>* followHostParam = nullptr;
    std::atomic<float>* loopParam = nullptr;
    std::atomic<float>* loopSplitParam = nullptr;
    std::atomic<float>* loopLinkParam = nullptr;

    // The loop settings of each side: mode, start, end, crossfade and shift.
    std::array<std::array<std::atomic<float>*, 5>, 2> loopParams {};
    std::atomic<float>* transposeParam = nullptr;
    std::atomic<float>* pitchEnvParam = nullptr;
    std::atomic<float>* lpEnvParam = nullptr;
    std::atomic<float>* lpEnvDirParam = nullptr;
    std::atomic<float>* lpEnvCutoffParam = nullptr;
    std::atomic<float>* pitchEnvStartParam = nullptr;
    std::atomic<float>* slicesParam = nullptr;
    std::atomic<float>* rootParam = nullptr;
    std::atomic<float>* playModeParam = nullptr;
    std::atomic<float>* voiceModeParam = nullptr;
    std::atomic<float>* gainParam = nullptr;
    std::atomic<float>* attackParam = nullptr;
    std::atomic<float>* decayParam = nullptr;
    std::atomic<float>* sustainParam = nullptr;
    std::atomic<float>* releaseParam = nullptr;
    std::atomic<float>* pitchEnvDecayParam = nullptr;
    std::atomic<float>* lpEnvDecayParam = nullptr;
    std::atomic<float>* velocityParam = nullptr;
    std::atomic<float>* highpassParam = nullptr;
    std::atomic<float>* lowpassParam = nullptr;
    std::atomic<float>* shuffleParam = nullptr;
    std::atomic<float>* randomSliceChanceParam = nullptr;
    std::atomic<float>* fxRandomParam = nullptr;
    std::atomic<float>* seqOnParam = nullptr;
    std::atomic<float>* seqStepsParam = nullptr;
    std::atomic<float>* seqRateParam = nullptr;
    std::atomic<float>* seqSwingParam = nullptr;
    std::atomic<float>* delayOnParam = nullptr;
    std::atomic<float>* delayAmountParam = nullptr;
    std::atomic<float>* delayTimeParam = nullptr;
    std::atomic<float>* delayFeedbackParam = nullptr;
    std::atomic<float>* delayFilterParam = nullptr;
    std::atomic<float>* delayPingPongParam = nullptr;
    std::atomic<float>* reverbOnParam = nullptr;
    std::atomic<float>* reverbAmountParam = nullptr;
    std::atomic<float>* reverbTimeParam = nullptr;
    std::atomic<float>* reverbLowCutParam = nullptr;
    std::atomic<float>* reverbHighCutParam = nullptr;
    std::atomic<float>* reverbSlopeParam = nullptr;
    std::atomic<float>* filterSlopeParam = nullptr;
    std::atomic<float>* ottOnParam = nullptr;
    std::atomic<float>* ottAmountParam = nullptr;
    std::atomic<float>* ottTimeParam = nullptr;
    std::atomic<float>* sendRandomParam = nullptr;
    std::atomic<float>* delaySendChanceParam = nullptr;
    std::atomic<float>* reverbSendChanceParam = nullptr;
    std::atomic<float>* stretchModeParam = nullptr;
    std::atomic<float>* sampleTempoParam = nullptr;
    std::atomic<float>* stretchLengthParam = nullptr;
    std::atomic<float>* stretchPitchParam = nullptr;
    std::atomic<float>* exportTailsParam = nullptr;

    JUCE_DECLARE_WEAK_REFERENCEABLE (QuickchopProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QuickchopProcessor)
};
