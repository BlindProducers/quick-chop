// Headless test: loads a synthetic sample made of four constant-level slices,
// plays MIDI notes through the processor and checks which slice is heard.
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <set>

struct TestPlayHead : juce::AudioPlayHead
{
    double bpm = 240.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        return i;
    }
};

// A host transport: plays from a position in beats, which render advances after each block.
struct TransportPlayHead : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0;
    bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setBpm (bpm);
        i.setPpqPosition (ppq);
        i.setIsPlaying (playing);
        return i;
    }
};

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::cout << "FAIL: " << msg << std::endl; } else std::cout << "ok:   " << msg << std::endl; } while (0)

static void setParam (QuickchopProcessor& p, const char* id, float realValue)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (realValue));
}

// Renders numBlocks blocks and returns the sample at given positions of left channel
static std::vector<float> render (QuickchopProcessor& p, juce::MidiBuffer first, int numBlocks, int blockSize = 512,
                                  std::vector<juce::MidiBuffer> later = {}, double sampleRate = 44100.0)
{
    std::vector<float> out;
    p.prepareToPlay (sampleRate, blockSize); // also clears all voices
    for (int b = 0; b < numBlocks; ++b)
    {
        juce::AudioBuffer<float> buf (2, blockSize);
        juce::MidiBuffer midi;
        if (b == 0) midi = first;
        else if ((size_t) (b - 1) < later.size()) midi = later[(size_t) (b - 1)];
        p.processBlock (buf, midi);
        if (auto* transport = dynamic_cast<TransportPlayHead*> (p.getPlayHead()))
            transport->ppq += blockSize * transport->bpm / (60.0 * sampleRate);
        for (int i = 0; i < blockSize; ++i) out.push_back (buf.getSample (0, i));
    }
    return out;
}

// Writes a mono 16-bit WAV at 44100 Hz, replacing the file. sampleAt (i) gives sample i.
template <typename SampleAt>
static void writeMonoWav (const juce::File& file, int numSamples, SampleAt sampleAt)
{
    file.deleteFile();
    juce::AudioBuffer<float> b (1, numSamples);
    for (int i = 0; i < numSamples; ++i)
        b.setSample (0, i, sampleAt (i));
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream());
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1)
                                          .withBitsPerSample (16));
    w->writeFromAudioSampleBuffer (b, 0, numSamples);
}

// Writes the test sample: 4 slices of 4000 frames at 44100 Hz, levels 0.1 to 0.4.
static void writeLevels (const juce::File& file)
{
    writeMonoWav (file, 16000, [] (int i) { return 0.1f * (float) (i / 4000 + 1); });
}

// Deletes an editor the way a host does: the processor forgets it first, so a new one can open.
struct EditorCloser
{
    void operator() (juce::AudioProcessorEditor* ed) const
    {
        ed->getAudioProcessor()->editorBeingDeleted (ed);
        delete ed;
    }
};
using EditorPtr = std::unique_ptr<juce::AudioProcessorEditor, EditorCloser>;

static juce::MidiBuffer note (bool on, int n, int pos = 0)
{
    juce::MidiBuffer m;
    m.addEvent (on ? juce::MidiMessage::noteOn (1, n, (juce::uint8) 127) : juce::MidiMessage::noteOff (1, n), pos);
    return m;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    // Build the test sample: 4 slices of 4000 frames at 44100 Hz, levels 0.1..0.4
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("quickchop_test");
    dir.deleteRecursively();
    dir.createDirectory();
    auto wav = dir.getChildFile ("levels.wav");
    writeLevels (wav);
    // second file for folder navigation
    wav.copyFileTo (dir.getChildFile ("levels2.wav"));

    QuickchopProcessor p;
    p.prepareToPlay (44100.0, 512);
    setParam (p, "slices", 4);
    setParam (p, "rootNote", 36);
    setParam (p, "velocity", 0);
    setParam (p, "release", 5);
    setParam (p, "gridMode", 0);   // the plugin defaults to tempo sync and gate, the tests start from equal slices and one shot
    setParam (p, "playMode", 0);

    juce::String msg;
    CHECK (p.loadSample (wav, msg), "sample loads");
    std::cout << "   summary: " << p.getSampleSummary() << std::endl;

    // Slice 3 is note 38 (levels 0.3). Check a block in the middle.
    auto o = render (p, note (true, 38), 9);
    CHECK (std::abs (o[2000] - 0.3f) < 0.01f, "note 38 plays slice 3 (0.3), got " + juce::String (o[2000]));
    CHECK (std::abs (o[100]) < 0.31f && o[0] < 0.05f, "starts with a fade in (no click), first sample " + juce::String (o[0]));
    CHECK (p.getLastSlice() == 2, "last slice index is 2");

    // One shot ends by itself after 4000 samples
    CHECK (std::abs (o[2047]) > 0.2f && std::abs (o[4095 - 100]) < 0.01f, "one shot slice ends by itself, tail sample " + juce::String (o[4095 - 100]));

    // Out of range notes are silent
    o = render (p, note (true, 35), 2);
    CHECK (std::abs (o[300]) < 1e-6f, "note below range is silent");
    o = render (p, note (true, 40), 2);
    CHECK (std::abs (o[300]) < 1e-6f, "note above range is silent");

    // Slice 1 and 4
    o = render (p, note (true, 36), 2);
    CHECK (std::abs (o[300] - 0.1f) < 0.01f, "note 36 plays slice 1");
    o = render (p, note (true, 39), 2);
    CHECK (std::abs (o[300] - 0.4f) < 0.01f, "note 39 plays slice 4");

    // Gate mode: note off should stop sound well before the slice ends
    setParam (p, "playMode", 1);
    o = render (p, note (true, 37), 3, 512, { note (false, 37, 0), juce::MidiBuffer() });
    CHECK (std::abs (o[512 - 10] - 0.2f) < 0.01f, "gate: sound while held");
    CHECK (std::abs (o[1024 + 400]) < 1e-6f, "gate: silent after note off + release");

    // One shot ignores note off
    setParam (p, "playMode", 0);
    o = render (p, note (true, 37), 3, 512, { note (false, 37, 0), juce::MidiBuffer() });
    CHECK (std::abs (o[1024 + 100] - 0.2f) < 0.01f, "one shot: continues after note off");

    // Decay falls to the sustain level and holds it there: slice 3 (0.3), decay 10 ms, sustain 50%
    setParam (p, "decay", 10);
    setParam (p, "sustain", 50);
    o = render (p, note (true, 38), 6);
    CHECK (o[200] > 0.2f && std::abs (o[2000] - 0.15f) < 0.005f,
           "decay and sustain: " + juce::String (o[200], 3) + " falls to " + juce::String (o[2000], 3));
    setParam (p, "decay", 200);
    setParam (p, "sustain", 100);

    // Random slice chance at 100 percent: mono notes on key 36 play any slice, and the same
    // ones again when playback starts over
    {
        setParam (p, "randomSliceChance", 100);
        setParam (p, "voiceMode", 1);
        std::vector<juce::MidiBuffer> later (15);
        for (int b = 1; b < 8; ++b)
            later[(size_t) (2 * b - 1)] = note (true, 36);
        auto run = [&]
        {
            const auto out = render (p, note (true, 36), 16, 512, later);
            juce::Array<int> levels;
            for (int b = 0; b < 8; ++b)
                levels.add (juce::roundToInt (out[(size_t) (b * 1024 + 300)] * 10.0f));
            return levels;
        };
        const auto first = run();
        juce::StringArray shown;
        for (auto l : first) shown.add (juce::String (l));
        CHECK (first == run() && first.contains (2) && first.contains (3) && first.contains (4),
               "random slice chance: other slices play, the same ones each time: " + shown.joinIntoString (" "));
        setParam (p, "randomSliceChance", 0);
        setParam (p, "voiceMode", 0);
    }

    // Shuffle: every key plays a different slice, in an order the seed sets and the project keeps
    {
        juce::Array<int> a, b, sortedA;
        for (int k = 0; k < 16; ++k)
        {
            a.add (QuickchopProcessor::shuffledSlice (12345u, k, 16));
            b.add (QuickchopProcessor::shuffledSlice (54321u, k, 16));
        }
        sortedA = a;
        sortedA.sort();
        bool fullOrder = true;
        for (int k = 0; k < 16; ++k)
            fullOrder = fullOrder && sortedA[k] == k;
        CHECK (fullOrder && a != b, "shuffle: a seed gives an order of all the slices, another seed a different order");

        auto keyLevels = [&] (QuickchopProcessor& q)
        {
            juce::Array<int> levels;
            for (int n = 36; n < 40; ++n)
                levels.add (juce::roundToInt (render (q, note (true, n), 2)[300] * 10.0f));
            return levels;
        };
        p.newShuffle();
        const auto order = keyLevels (p);
        auto sorted = order;
        sorted.sort();
        CHECK (sorted == juce::Array<int> ({ 1, 2, 3, 4 }), "shuffle: each key plays a different slice");

        juce::MemoryBlock st;
        p.getStateInformation (st);
        QuickchopProcessor q;
        q.setStateInformation (st.getData(), (int) st.getSize());
        CHECK (keyLevels (q) == order, "shuffle: the order is saved with the project");
        setParam (p, "shuffleOn", 0);
        CHECK (keyLevels (p) == juce::Array<int> ({ 1, 2, 3, 4 }), "shuffle off: keys play their own slices");
    }

    // Mono: second note cuts the first
    setParam (p, "voiceMode", 1);
    {
        juce::MidiBuffer a = note (true, 36);
        auto o2 = render (p, a, 3, 512, { note (true, 39), juce::MidiBuffer() });
        CHECK (std::abs (o2[1024 + 300] - 0.4f) < 0.01f, "mono: second slice is heard cleanly (0.4), got " + juce::String (o2[1024 + 300]));
    }
    // Poly: both overlap (0.1 + 0.4)
    setParam (p, "voiceMode", 0);
    {
        auto o2 = render (p, note (true, 36), 3, 512, { note (true, 39), juce::MidiBuffer() });
        CHECK (std::abs (o2[1024 + 300] - 0.5f) < 0.01f, "poly: slices overlap (0.5), got " + juce::String (o2[1024 + 300]));
    }

    // Different host sample rate: slice length scales
    {
        auto o2 = render (p, note (true, 36), 12, 512, {}, 48000.0);
        // slice = 4000 / 44100 s = 4354 host samples
        CHECK (std::abs (o2[2000] - 0.1f) < 0.01f && std::abs (o2[4354 + 300]) < 1e-6f, "48k host: slice length follows resample ratio");
    }

    // Slice count change
    setParam (p, "slices", 8);
    o = render (p, note (true, 36 + 5), 2);
    CHECK (std::abs (o[300] - 0.3f) < 0.01f, "8 slices: slice 6 starts in the third quarter (0.3)");
    setParam (p, "slices", 4);

    // Warning when slices overflow MIDI range
    setParam (p, "rootNote", 120);
    setParam (p, "slices", 16);
    std::cout << "   overflow summary: " << p.getSampleSummary() << std::endl;
    CHECK (p.getSampleSummary().contains ("Warning"), "overflow warning present");
    setParam (p, "rootNote", 36);
    setParam (p, "slices", 4);


    // ---- Tempo sync mode ----
    // 44100 frames: four 11025 frame blocks of constant level 0.1, 0.2, 0.3, 0.4
    auto tempoWav = dir.getChildFile ("tempo.wav");
    writeMonoWav (tempoWav, 44100, [] (int i) { return 0.1f * (float) (i / 11025 + 1); });
    CHECK (p.loadSample (tempoWav, msg), "tempo sample loads");
    setParam (p, "gridMode", 1);
    setParam (p, "division", 3);        // 1/8
    setParam (p, "chopBpm", 120.0f); // 1/8 at 120 BPM = 0.25 s = 11025 frames
    setParam (p, "rootNote", 36);
    std::cout << "   tempo summary: " << p.getSampleSummary() << std::endl;
    CHECK (p.getSampleSummary().contains ("4 slices") && p.getSampleSummary().contains ("reports no tempo"), "no host tempo: 1/8 at 120 BPM gives 4 slices");
    o = render (p, note (true, 38), 4);
    CHECK (std::abs (o[1000] - 0.3f) < 0.01f, "tempo sync: note 38 plays third 1/8 chop (0.3)");

    // 60 BPM: 1/8 = 0.5 s = 22050 frames, so only 2 slices
    setParam (p, "chopBpm", 60.0f);
    CHECK (p.getSampleSummary().contains ("2 slices"), "60 BPM gives 2 slices");
    o = render (p, note (true, 37), 3);
    CHECK (std::abs (o[100] - 0.3f) < 0.01f, "60 BPM: slice 2 starts at 22050 (0.3)");
    o = render (p, note (true, 38), 2);
    CHECK (std::abs (o[300]) < 1e-6f, "60 BPM: note 38 has no slice");
    o = render (p, note (true, 36), 60);
    CHECK (std::abs (o[22050 - 300] - 0.2f) < 0.01f && std::abs (o[22050 + 300]) < 1e-6f, "60 BPM: slice is exactly 0.5 s long");

    // 90 BPM: 1/8 = 14700 frames, 3 slices, last is shorter and not dropped
    setParam (p, "chopBpm", 90.0f);
    CHECK (p.getSampleSummary().contains ("3 slices"), "90 BPM gives 3 slices");

    // 1/16 triplet at 120 BPM: 1/6 beat = 0.0833 s = 3675 frames, 12 slices
    setParam (p, "chopBpm", 120.0f);
    setParam (p, "division", 8);
    CHECK (p.getSampleSummary().contains ("12 slices"), "1/16 triplet at 120 BPM gives 12 slices");

    // Host tempo overrides the fallback: 240 BPM, 1/8 = 5512.5 frames, 8 slices
    TestPlayHead ph;
    p.setPlayHead (&ph);
    setParam (p, "division", 3);
    setParam (p, "chopBpm", 60.0f);
    o = render (p, note (true, 38), 2);   // runs processBlock so the tempo is read
    std::cout << "   host tempo summary: " << p.getSampleSummary() << std::endl;
    CHECK (p.getSampleSummary().contains ("8 slices") && p.getSampleSummary().contains ("following the host tempo"), "host tempo 240 BPM gives 8 slices");
    CHECK (std::abs (o[100] - 0.2f) < 0.01f, "host tempo: note 38 starts at 11025 (0.2)");
    p.setPlayHead (nullptr);
    auto& tempoWav2 = tempoWav;

    // ---- Chop at this tempo ----
    CHECK (p.loadSample (tempoWav2, msg), "tempo sample reloads");
    setParam (p, "gridMode", 1);
    setParam (p, "division", 3);        // 1/8
    setParam (p, "followHost", 0);
    setParam (p, "chopBpm", 120.0f);    // 1/8 at 120 BPM = 11025 frames, 4 slices
    TestPlayHead ph2;                   // the host says 240 BPM, which must be ignored now
    p.setPlayHead (&ph2);
    o = render (p, note (true, 38), 4);
    std::cout << "   chop tempo summary: " << p.getSampleSummary() << std::endl;
    CHECK (p.getSampleSummary().contains ("4 slices") && p.getSampleSummary().contains ("set by Chop at this tempo"), "chop tempo: grid uses the slider and ignores the host tempo");
    CHECK (std::abs (o[1000] - 0.3f) < 0.01f, "chop tempo: note 38 plays the third chop (0.3)");
    o = render (p, note (true, 36), 60);
    CHECK (std::abs (o[11025 - 300] - 0.1f) < 0.01f && std::abs (o[11025 + 300]) < 1e-6f, "chop tempo: slice lasts 11025 frames at normal speed");
    setParam (p, "chopBpm", 60.0f);     // 1/8 at 60 BPM = 22050 frames, 2 slices
    CHECK (p.getSampleSummary().contains ("2 slices"), "chop tempo 60 BPM gives 2 slices");
    setParam (p, "chopBpm", 120.0f);
    setParam (p, "followHost", 1);      // follow the host again: 240 BPM, 8 slices
    o = render (p, note (true, 38), 2);
    CHECK (p.getSampleSummary().contains ("8 slices") && p.getSampleSummary().contains ("following the host tempo"), "follow project tempo uses the host tempo");
    CHECK (std::abs (o[100] - 0.2f) < 0.01f, "follow project tempo: note 38 starts at 11025 (0.2)");
    p.setPlayHead (nullptr);
    render (p, juce::MidiBuffer(), 1);  // let the processor notice there is no host tempo
    CHECK (p.getSampleSummary().contains ("4 slices") && p.getSampleSummary().contains ("reports no tempo"), "without a host tempo the slider value is used");
    CHECK (QuickchopProcessor::computeLayout (44100, 44100.0, true, 16, 0.5, 120.0).count == 4, "computeLayout tempo math");
    setParam (p, "gridMode", 0);
    setParam (p, "division", 4);
    p.loadSample (wav, msg);
    tempoWav.deleteFile(); // keep the folder navigation test below unchanged
    // make sure the earlier equal mode behavior is unchanged
    o = render (p, note (true, 38), 4);
    CHECK (std::abs (o[1000] - 0.3f) < 0.01f, "back in equal mode, note 38 plays slice 3 again");


    // ---- Loop ----
    setParam (p, "loop", 1);
    setParam (p, "playMode", 0);    // one shot, loop must still release on note off
    {
        std::vector<juce::MidiBuffer> later (9);
        later.push_back (note (false, 38, 0));
        later.push_back (juce::MidiBuffer());
        o = render (p, note (true, 38), 13, 512, later);
        CHECK (std::abs (o[3900] - 0.3f) < 0.01f, "loop: no end fade at the slice end");
        CHECK (std::abs (o[5000] - 0.3f) < 0.01f && std::abs (o[512 * 9 + 100] - 0.3f) < 0.01f, "loop: slice repeats past its length while held");
        CHECK (std::abs (o[512 * 11]) < 1e-6f, "loop: note off releases even in one shot mode");
    }
    setParam (p, "loop", 0);
    o = render (p, note (true, 38), 13);
    CHECK (std::abs (o[5000]) < 1e-6f, "loop off: slice ends by itself");

    // ---- Loop modes ----
    {
        // One slice holding a ramp from 0 to 1, so each output sample shows where its playhead is.
        const int n = 4410;
        const auto rampWav = dir.getChildFile ("loop").getChildFile ("ramp.wav");   // apart from the folder navigation test's files
        rampWav.getParentDirectory().createDirectory();
        rampWav.deleteFile();
        {
            juce::AudioBuffer<float> b (1, n);
            for (int i = 0; i < n; ++i) b.setSample (0, i, (float) i / (float) n);
            std::unique_ptr<juce::OutputStream> os (rampWav.createOutputStream());
            juce::WavAudioFormat wav;
            auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1)
                                                  .withBitsPerSample (32)
                                                  .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
            w->writeFromAudioSampleBuffer (b, 0, n);
        }

        QuickchopProcessor q;
        q.prepareToPlay (44100.0, 512);
        CHECK (q.loadSample (rampWav, msg), "loop modes: ramp loads");
        for (auto [id, value] : { std::pair { "gridMode", 0.0f }, { "slices", 1.0f }, { "playMode", 1.0f }, { "velocity", 0.0f },
                                  { "attack", 0.0f }, { "loop", 1.0f }, { "loopStart", 50.0f } })
            setParam (q, id, value);

        // Holds slice 1 for 24 blocks and returns both channels.
        auto play = [&q]
        {
            std::array<std::vector<float>, 2> out;
            q.prepareToPlay (44100.0, 512);
            for (int b = 0; b < 24; ++b)
            {
                juce::AudioBuffer<float> buf (2, 512);
                auto midi = b == 0 ? note (true, 36) : juce::MidiBuffer();
                q.processBlock (buf, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i) out[(size_t) ch].push_back (buf.getSample (ch, i));
            }
            return out;
        };
        auto near = [] (float a, double b) { return std::abs (a - b) < 0.002; };

        // The note plays from the slice start to the loop end (4410), then loops the second half.
        auto o2 = play();
        const bool forward = near (o2[0][5000], 0.6338) && near (o2[0][6715], 0.5227);
        setParam (q, "loopMode", 1);
        o2 = play();
        const bool reverse = near (o2[0][5000], 0.8662) && near (o2[0][6715], 0.9773);
        setParam (q, "loopMode", 2);
        o2 = play();
        const bool pingPong = near (o2[0][5000], 0.8662) && near (o2[0][6715], 0.5227);
        setParam (q, "loopMode", 3);
        setParam (q, "loopStart", 0);
        o2 = play();
        const bool shrink = near (o2[0][7710], 0.7483) && near (o2[0][7810], 0.0210) && near (o2[0][10298], 0.0226);
        CHECK (forward && reverse && pingPong && shrink,
               juce::String ("loop modes: forward, reverse, ping pong and shrink reach the expected positions")
                   + (forward ? "" : ", not forward") + (reverse ? "" : ", not reverse") + (pingPong ? "" : ", not ping pong")
                   + (shrink ? "" : ", not shrink"));

        // Split channels: linked, each side has its own mode; unlinked, the right one has its own loop, shifted.
        setParam (q, "loopMode", 0);
        setParam (q, "loopStart", 50);
        setParam (q, "loopSplit", 1);
        setParam (q, "loopModeRight", 1);
        o2 = play();
        const bool linked = near (o2[0][5000], 0.6338) && near (o2[1][5000], 0.8662);
        setParam (q, "loopLink", 0);
        setParam (q, "loopModeRight", 0);
        setParam (q, "loopEndRight", 25);
        setParam (q, "loopShiftRight", 50);
        o2 = play();
        const bool ownLoop = near (o2[0][3400], 0.7710) && near (o2[1][3400], 0.5210);
        CHECK (linked && ownLoop, "loop split: linked sides keep their own modes, an unlinked side loops its own shifted region");
        setParam (q, "loopSplit", 0);

        // A crossfade takes the step out of the seams of Forward, Reverse and Shrink. Shrink's shortest repeats
        // crossfade back to back, which bends the ramp a little without a step.
        auto largestStep = [&] (const std::vector<float>& x)
        {
            float m = 0.0f;
            for (size_t i = 100; i < x.size(); ++i) m = juce::jmax (m, std::abs (x[i] - x[i - 1]));
            return m;
        };
        const float hard = largestStep (play()[0]);
        setParam (q, "loopCrossfade", 50);
        float faded = 0.0f;
        for (float mode : { 0.0f, 1.0f, 3.0f })
        {
            setParam (q, "loopMode", mode);
            faded = juce::jmax (faded, largestStep (play()[0]));
        }
        CHECK (hard > 0.4f && faded < 0.02f, "loop crossfade: the seam's largest step falls from " + juce::String (hard, 3)
                                                  + " to " + juce::String (faded, 4));
    }


    // ---- Transpose ----
    setParam (p, "gridMode", 0);
    setParam (p, "slices", 4);
    setParam (p, "transpose", 12.0f);   // one octave up: double speed, slice lasts 2000 host frames
    o = render (p, note (true, 38), 10);
    CHECK (std::abs (o[1500] - 0.3f) < 0.01f && std::abs (o[2000 + 300]) < 1e-6f, "transpose +12: slice plays at double speed");
    CHECK (p.getSampleSummary().contains ("Transposed up 12.00"), "transpose is mentioned in the summary");
    setParam (p, "transpose", -12.0f);  // one octave down: half speed, slice lasts 8000 host frames
    o = render (p, note (true, 38), 20);
    CHECK (std::abs (o[7500] - 0.3f) < 0.01f && std::abs (o[8000 + 300]) < 1e-6f, "transpose -12: slice plays at half speed");
    setParam (p, "transpose", 0.0f);
    o = render (p, note (true, 38), 10);
    CHECK (std::abs (o[3500] - 0.3f) < 0.01f && std::abs (o[4000 + 300]) < 1e-6f, "transpose 0: original speed");
    {
        auto* tp = p.apvts.getParameter ("transpose");
        CHECK (tp->getValueForText ("minus 7.5 semitones") != tp->getValueForText ("plus 7.5 semitones"), "transpose text parsing distinguishes minus and plus");
        CHECK (std::abs (tp->convertFrom0to1 (tp->getValueForText ("-7.5")) + 7.5f) < 0.01f, "transpose parses minus 7.5");
    }


    // ---- Page keys and context menu trigger ----
    {
        QuickchopProcessor kp;
        ParamSlider sl;
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        juce::SliderParameterAttachment att (*kp.apvts.getParameter ("slices"), sl, nullptr);
        sl.pageStep = 8.0;
        sl.setSize (200, 30);

        auto key = [] (int code, int mods = 0) { return juce::KeyPress (code, juce::ModifierKeys (mods), 0); };

        CHECK (juce::roundToInt (kp.apvts.getRawParameterValue ("slices")->load()) == 16, "slices starts at 16");
        CHECK (sl.keyPressed (key (juce::KeyPress::pageUpKey)), "page up is handled");
        CHECK (juce::roundToInt (kp.apvts.getRawParameterValue ("slices")->load()) == 24, "page up adds 8 slices and reaches the parameter");
        sl.keyPressed (key (juce::KeyPress::pageDownKey));
        sl.keyPressed (key (juce::KeyPress::pageDownKey));
        sl.keyPressed (key (juce::KeyPress::pageDownKey));
        CHECK (juce::roundToInt (kp.apvts.getRawParameterValue ("slices")->load()) == 1, "page down clamps at the minimum");
        sl.keyPressed (key (juce::KeyPress::endKey));
        CHECK (juce::roundToInt (kp.apvts.getRawParameterValue ("slices")->load()) == 128, "end jumps to the maximum");
        sl.keyPressed (key (juce::KeyPress::homeKey));
        CHECK (juce::roundToInt (kp.apvts.getRawParameterValue ("slices")->load()) == 1, "home jumps to the minimum");
        sl.keyPressed (key (juce::KeyPress::rightKey));
        CHECK (juce::roundToInt (kp.apvts.getRawParameterValue ("slices")->load()) == 2, "arrow keys still step by one");
        CHECK (! sl.keyPressed (key (juce::KeyPress::pageUpKey, juce::ModifierKeys::commandModifier)), "page up with a modifier is ignored");

        // Proportional step on a skewed range
        ParamSlider skew;
        skew.setSliderStyle (juce::Slider::LinearHorizontal);
        skew.setNormalisableRange (juce::NormalisableRange<double> (0.0, 500.0, 0.1, 0.4));
        skew.setValue (0.0, juce::dontSendNotification);
        skew.keyPressed (key (juce::KeyPress::pageUpKey));
        CHECK (std::abs (skew.getValue() - skew.proportionOfLengthToValue (0.1)) < 0.2 && skew.getValue() > 0.0, "page up on a skewed slider moves by ten percent of its length");

        // Context menu keyboard trigger
        bool opened = false, viaMouse = true;
        sl.onContextMenu = [&] (bool m) { opened = true; viaMouse = m; };
        CHECK (sl.keyPressed (key (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier)) && opened && ! viaMouse, "shift F10 opens the context menu");
        opened = false;
        CHECK (! sl.keyPressed (key (juce::KeyPress::F10Key)) && ! opened, "F10 alone does not");

        // Right click opens the menu and does not move the slider
        sl.setValue (5.0, juce::sendNotificationSync);
        opened = false;
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        juce::MouseEvent rightDown (source, { 150.0f, 10.0f }, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier), 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, &sl, &sl,
                                    juce::Time::getCurrentTime(), { 150.0f, 10.0f }, juce::Time::getCurrentTime(), 1, false);
        sl.mouseDown (rightDown);
        sl.mouseUp (rightDown);
        CHECK (opened && viaMouse, "right click opens the context menu");
        CHECK (juce::roundToInt (sl.getValue()) == 5, "right click does not change the slider value");

        // Combo box and toggle share the behaviour
        ParamCombo cb;
        bool cbOpened = false;
        cb.onContextMenu = [&] (bool) { cbOpened = true; };
        cb.keyPressed (key (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier));
        CHECK (cbOpened, "combo box opens its context menu with shift F10");
        ParamToggle tb;
        bool tbOpened = false;
        tb.onContextMenu = [&] (bool) { tbOpened = true; };
        tb.keyPressed (key (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier));
        CHECK (tbOpened, "toggle opens its context menu with shift F10");
    }


    // ---- Pitch envelope ----
    {
        auto ramp = dir.getChildFile ("ramp.wav");
        writeMonoWav (ramp, 44100, [] (int i) { return 0.9f * (float) i / 44100.0f; });
        CHECK (p.loadSample (ramp, msg), "ramp sample loads");
        setParam (p, "gridMode", 0);
        setParam (p, "slices", 1);
        setParam (p, "rootNote", 36);
        setParam (p, "transpose", 0);
        setParam (p, "loop", 0);
        setParam (p, "pitchEnv", 0);
        setParam (p, "pitchEnvStart", 12.0f);
        auto off = render (p, note (true, 36), 10);
        setParam (p, "pitchEnv", 1);
        auto up = render (p, note (true, 36), 10);

        const float slope = 0.9f / 44100.0f;
        CHECK (std::abs ((off[3000] - off[2500]) - 500 * slope) < 1e-4f, "ramp plays at normal speed without the envelope");
        CHECK ((up[300] - up[200]) > 1.4f * (off[300] - off[200]), "envelope: playback is clearly faster at the start (+12 semitones)");
        CHECK (std::abs ((up[3000] - up[2500]) - 500 * slope) < 1e-4f, "envelope: back to normal speed after the stab");
        const float extra = up[4000] - off[4000];
        CHECK (extra > 0.0065f && extra < 0.0085f, "envelope gains about 368 source samples in total, got " + juce::String (extra, 5));
        // Negative start pitch lags behind
        setParam (p, "pitchEnvStart", -12.0f);
        auto down = render (p, note (true, 36), 10);
        CHECK (down[4000] < off[4000] - 0.002f, "negative start pitch lags behind the normal playback");
        CHECK (std::abs ((down[3000] - down[2500]) - 500 * slope) < 1e-4f, "negative envelope also returns to normal speed");

        // Start of zero changes nothing, toggle off ignores the slider
        setParam (p, "pitchEnvStart", 0.0f);
        auto zero = render (p, note (true, 36), 10);
        CHECK (std::abs (zero[4000] - off[4000]) < 1e-4f, "start of 0 semitones changes nothing");
        setParam (p, "pitchEnvStart", 24.0f);
        setParam (p, "pitchEnv", 0);
        auto ignored = render (p, note (true, 36), 10);
        CHECK (std::abs (ignored[4000] - off[4000]) < 1e-4f, "toggle off ignores the start slider");

        // Envelope works at another host rate and stays the same length in time
        setParam (p, "pitchEnv", 1);
        setParam (p, "pitchEnvStart", 12.0f);
        auto up96 = render (p, note (true, 36), 20, 512, {}, 96000.0);
        setParam (p, "pitchEnv", 0);
        auto off96 = render (p, note (true, 36), 20, 512, {}, 96000.0);
        const float extra96 = up96[8000] - off96[8000];
        CHECK (extra96 > 0.0065f && extra96 < 0.0085f, "envelope has the same effect at 96 kHz, got " + juce::String (extra96, 5));
        setParam (p, "pitchEnvStart", 12.0f);
        std::cout << "   envelope summary check" << std::endl;
        setParam (p, "pitchEnv", 1);
        CHECK (p.getSampleSummary().contains ("Pitch envelope is on"), "summary mentions the pitch envelope");
        setParam (p, "pitchEnv", 0);
        ramp.deleteFile();
        p.loadSample (wav, msg);
        setParam (p, "slices", 4);
    }


    // ---- Mangle engine ----
    {
        const double sr = 44100.0;
        auto makeSample = [&] (int n, int channels = 1)
        {
            auto s = std::make_shared<SampleData>();
            s->buffer.setSize (channels, n);
            s->buffer.clear();
            s->sampleRate = sr;
            return s;
        };
        auto addSine = [&] (SampleData& s, float freq, float amp, int from, int to)
        {
            for (int c = 0; c < s.numChannels(); ++c)
                for (int i = from; i < to; ++i)
                    s.buffer.addSample (c, i, amp * std::sin (2.0f * juce::MathConstants<float>::pi * freq * (float) i / (float) sr));
        };
        // Strongest frequency in a stretch of the first channel
        auto dominant = [&] (const SampleData& s, int from)
        {
            juce::dsp::FFT fft (13);
            std::vector<float> d (2 * 8192, 0.0f);
            for (int i = 0; i < 8192; ++i)
                d[(size_t) i] = s.buffer.getSample (0, from + i) * (0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / 8192.0f));
            fft.performRealOnlyForwardTransform (d.data(), true);
            int best = 1; float bestMag = 0.0f;
            for (int k = 1; k < 4096; ++k)
            {
                const float m = std::hypot (d[(size_t) (2 * k)], d[(size_t) (2 * k + 1)]);
                if (m > bestMag) { bestMag = m; best = k; }
            }
            return (double) best * sr / 8192.0;
        };
        auto magAt = [&] (const SampleData& s, int from, double freq)
        {
            juce::dsp::FFT fft (13);
            std::vector<float> d (2 * 8192, 0.0f);
            for (int i = 0; i < 8192; ++i)
                d[(size_t) i] = s.buffer.getSample (0, from + i) * (0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * (float) i / 8192.0f));
            fft.performRealOnlyForwardTransform (d.data(), true);
            const int k = juce::roundToInt (freq * 8192.0 / sr);
            return std::hypot (d[(size_t) (2 * k)], d[(size_t) (2 * k + 1)]);
        };

        // Nothing active means nothing to do
        MangleSettings off;
        CHECK (! off.anyActive() && Mangle::process (*makeSample (1000), off) == nullptr, "mangle: no effect active returns nothing");

        // Pass through: spectral stage with no change must rebuild the signal
        auto tone = makeSample (44100, 2);
        addSine (*tone, 440.0f, 0.5f, 0, 44100);
        addSine (*tone, 3100.0f, 0.2f, 0, 44100);
        MangleSettings pass;
        pass.diffuse = true;
        pass.diffuseAmount = 0.0f;
        auto res = Mangle::process (*tone, pass);
        float maxErr = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 44100; ++i)
                maxErr = juce::jmax (maxErr, std::abs (res->buffer.getSample (c, i) - tone->buffer.getSample (c, i)));
        CHECK (res != nullptr && res->numSamples() == 44100 && res->numChannels() == 2, "mangle: length and channels are kept");
        CHECK (maxErr < 2e-3f, "mangle: spectral pass through reconstructs the signal, max error " + juce::String (maxErr, 6));

        // Window sizes: every size reconstructs, and a big window keeps the pitch while smearing
        for (int order = 9; order <= 15; ++order)
        {
            MangleSettings w = pass;
            w.windowOrder = order;
            auto r = Mangle::process (*tone, w);
            float err = 0.0f;
            for (int i = 0; i < 44100; ++i)
                err = juce::jmax (err, std::abs (r->buffer.getSample (0, i) - tone->buffer.getSample (0, i)));
            CHECK (r != nullptr && err < 3e-3f, "mangle: window order " + juce::String (order) + " reconstructs, error " + juce::String (err, 6));
        }
        {
            auto t = makeSample (88200);
            addSine (*t, 1000.0f, 0.5f, 0, 88200);
            MangleSettings w;
            w.diffuse = true;
            w.windowOrder = 14;
            auto r = Mangle::process (*t, w);
            CHECK (r != nullptr && std::abs (dominant (*r, 30000) - 1000.0) < 12.0, "mangle: phase diffuse in a big window keeps the pitch, "
                   + juce::String (r ? dominant (*r, 30000) : 0.0));
        }

        // Frequency blur widens a partial but keeps it centred
        {
            auto t = makeSample (88200);
            addSine (*t, 1000.0f, 0.5f, 0, 88200);
            MangleSettings w;
            w.windowOrder = 14;
            w.blur = true;
            w.blurSemitones = 0.01f;
            auto narrow = Mangle::process (*t, w);
            w.blurSemitones = 4.0f;
            auto wide = Mangle::process (*t, w);
            const double rn = magAt (*narrow, 30000, 1060.0) / magAt (*narrow, 30000, 1000.0);
            const double rw = magAt (*wide, 30000, 1060.0) / magAt (*wide, 30000, 1000.0);
            CHECK (rn < 0.05 && rw > 0.05, "mangle: blur widens the partial, side to centre " + juce::String (rn, 4) + " to " + juce::String (rw, 3));
            {
                double sum = 0.0, weighted = 0.0;
                for (double f = 700.0; f <= 1300.0; f += 5.4)
                {
                    const double m = magAt (*wide, 30000, f);
                    sum += m * m;
                    weighted += m * m * f;
                }
                CHECK (std::abs (weighted / sum - 1000.0) < 40.0, "mangle: blurred partial stays centred, centre " + juce::String (weighted / sum, 1));
            }
            bool finite = true;
            for (int i = 0; i < 88200; ++i)
                finite = finite && std::isfinite (wide->buffer.getSample (0, i));
            CHECK (finite, "mangle: blur output is finite");
        }

        // Cepstral: pitch is kept, the envelope can be flattened, moved, and the fine structure removed
        {
            auto harm = [&] (bool resonance)
            {
                auto t = makeSample (88200);
                for (int h = 1; h <= 40; ++h)
                {
                    const float f = 200.0f * (float) h;
                    const float a = resonance ? 0.02f + std::exp (-std::pow ((f - 1000.0f) / 250.0f, 2.0f)) : 1.0f / (float) h;
                    addSine (*t, f, 0.3f * a, 0, 88200);
                }
                return t;
            };
            MangleSettings c;
            c.windowOrder = 12;
            c.cepstral = true;
            c.formantSemitones = 0.0f;

            auto saw = harm (false);
            auto same = Mangle::process (*saw, c);
            CHECK (same != nullptr && std::abs (magAt (*same, 30000, 2400) / magAt (*same, 30000, 400) - magAt (*saw, 30000, 2400) / magAt (*saw, 30000, 400)) < 0.05,
                   "mangle: cepstral with neutral settings leaves the balance alone");

            c.envelopeDepth = 0.0f;
            auto flat = Mangle::process (*saw, c);
            const double before = magAt (*saw, 30000, 2400) / magAt (*saw, 30000, 400);
            const double after = magAt (*flat, 30000, 2400) / magAt (*flat, 30000, 400);
            CHECK (after > before * 2.5, "mangle: flat envelope evens out the harmonics, " + juce::String (before, 3) + " to " + juce::String (after, 3));
            CHECK (magAt (*flat, 30000, 1000) / magAt (*flat, 30000, 1100) > 5.0, "mangle: flat envelope keeps the pitch");

            c.envelopeDepth = 1.0f;
            c.fineDepth = 0.0f;
            auto nofine = Mangle::process (*saw, c);
            const double orig = magAt (*saw, 30000, 1000) / magAt (*saw, 30000, 1100);
            const double lost = magAt (*nofine, 30000, 1000) / magAt (*nofine, 30000, 1100);
            CHECK (orig > 20.0 && lost < orig * 0.25, "mangle: no fine structure weakens the harmonics, " + juce::String (orig, 1) + " to " + juce::String (lost, 1));

            auto res1 = harm (true);
            c.fineDepth = 1.0f;
            c.formantSemitones = 12.0f;
            auto moved = Mangle::process (*res1, c);
            const double r0 = magAt (*res1, 30000, 2000) / magAt (*res1, 30000, 1000);
            const double r1 = magAt (*moved, 30000, 2000) / magAt (*moved, 30000, 1000);
            CHECK (r0 < 0.2 && r1 > 1.0, "mangle: formant shift of an octave moves the resonance, " + juce::String (r0, 3) + " to " + juce::String (r1, 3));
            CHECK (magAt (*moved, 30000, 2000) / magAt (*moved, 30000, 2100) > 5.0 && magAt (*moved, 30000, 600) / magAt (*moved, 30000, 700) > 3.0,
                   "mangle: formant shift keeps the harmonic pitch");
            bool finite = true;
            for (int i = 0; i < 88200; ++i)
                finite = finite && std::isfinite (moved->buffer.getSample (0, i));
            CHECK (finite, "mangle: cepstral output is finite");
        }

        auto sine1k = makeSample (44100);
        addSine (*sine1k, 1000.0f, 0.5f, 0, 44100);

        MangleSettings mir; mir.mirror = true;
        CHECK (std::abs (dominant (*Mangle::process (*sine1k, mir), 20000) - 21050.0) < 40.0, "mangle: mirror flips 1000 Hz to about 21050 Hz");

        MangleSettings sh; sh.shift = true; sh.shiftHz = 500.0f;
        CHECK (std::abs (dominant (*Mangle::process (*sine1k, sh), 20000) - 1500.0) < 30.0, "mangle: bin shift of 500 Hz moves 1000 Hz to about 1500 Hz");
        sh.shiftHz = -500.0f;
        CHECK (std::abs (dominant (*Mangle::process (*sine1k, sh), 20000) - 500.0) < 30.0, "mangle: negative bin shift moves it down");

        // Gate removes the quiet 5 kHz partial and keeps the loud 1 kHz one
        auto two = makeSample (44100);
        addSine (*two, 1000.0f, 0.5f, 0, 44100);
        addSine (*two, 5000.0f, 0.005f, 0, 44100);
        MangleSettings gt; gt.gate = true; gt.gateDb = -30.0f;
        auto gated = Mangle::process (*two, gt);
        const double before = magAt (*two, 20000, 5000.0) / magAt (*two, 20000, 1000.0);
        const double after = magAt (*gated, 20000, 5000.0) / magAt (*gated, 20000, 1000.0);
        CHECK (after < before * 0.05, "mangle: spectral gate removes quiet partials, ratio " + juce::String (before, 4) + " to " + juce::String (after, 5));

        // Freeze holds the first spectrum: 1 kHz for 0.3 s then 2 kHz
        auto sweep = makeSample (44100 * 2);
        addSine (*sweep, 1000.0f, 0.5f, 0, 13230);
        addSine (*sweep, 2000.0f, 0.5f, 13230, 44100 * 2);
        MangleSettings fr; fr.freeze = true; fr.freezeMs = 2000.0f; fr.freezeMix = 1.0f;
        CHECK (std::abs (dominant (*sweep, 60000) - 2000.0) < 20.0, "mangle: test signal is 2000 Hz late in the sample");
        CHECK (std::abs (dominant (*Mangle::process (*sweep, fr), 60000) - 1000.0) < 30.0, "mangle: freeze holds the opening 1000 Hz");
        fr.freezeMs = 50.0f;
        CHECK (std::abs (dominant (*Mangle::process (*sweep, fr), 60000) - 2000.0) < 30.0, "mangle: short freeze length tracks the signal");

        // Smear makes sound ring on after the source stopped
        auto burst = makeSample (44100);
        addSine (*burst, 1000.0f, 0.5f, 0, 8820);
        MangleSettings sm; sm.smear = true; sm.smearMs = 1000.0f;
        auto smeared = Mangle::process (*burst, sm);
        auto rms = [] (const SampleData& s, int a, int b) { return s.buffer.getRMSLevel (0, a, b - a); };
        CHECK (rms (*burst, 13000, 17000) < 1e-6f && rms (*smeared, 13000, 17000) > 0.05f, "mangle: smear keeps ringing after the burst, rms " + juce::String (rms (*smeared, 13000, 17000), 4));
        CHECK (rms (*smeared, 40000, 44000) < rms (*smeared, 13000, 17000), "mangle: smear decays");

        // Diffuse and disperse spread a click out in time
        auto click = makeSample (44100);
        click->buffer.setSample (0, 20000, 1.0f);
        MangleSettings df; df.diffuse = true; df.diffuseAmount = 1.0f;
        auto diffused = Mangle::process (*click, df);
        CHECK (rms (*diffused, 20800, 21800) > 1e-3f, "mangle: phase diffusion spreads a click into a wash");
        MangleSettings dp; dp.disperse = true; dp.disperseStages = 64; dp.disperseFreq = 800.0f;
        auto dispersed = Mangle::process (*click, dp);
        CHECK (rms (*dispersed, 20800, 24800) > 1e-4f, "mangle: dispersion turns a click into a chirp");

        // Scramble, crush: change the signal, stay finite and keep the original loudness
        for (int which = 0; which < 2; ++which)
        {
            MangleSettings ms;
            if (which == 0) ms.scramble = true; else ms.crush = true;
            auto r = Mangle::process (*tone, ms);
            bool finite = true;
            for (int i = 0; i < 44100; ++i) finite = finite && std::isfinite (r->buffer.getSample (0, i));
            const float diff = std::abs (r->buffer.getSample (0, 9000) - tone->buffer.getSample (0, 9000));
            CHECK (finite && std::abs (r->buffer.getMagnitude (0, 44100) - tone->buffer.getMagnitude (0, 44100)) < 1e-3f,
                   juce::String (which == 0 ? "mangle: scramble" : "mangle: crush") + " is finite and keeps the peak level");
            CHECK (diff > 1e-4f || r->buffer.getRMSLevel (0, 0, 44100) != tone->buffer.getRMSLevel (0, 0, 44100), juce::String (which == 0 ? "mangle: scramble" : "mangle: crush") + " changes the sound");
        }

        // Dry wet mix
        MangleSettings half = mir; half.mix = 0.5f;
        auto mixed = Mangle::process (*sine1k, half);
        auto full = Mangle::process (*sine1k, mir);
        CHECK (std::abs (mixed->buffer.getSample (0, 15000) - 0.5f * (sine1k->buffer.getSample (0, 15000) + full->buffer.getSample (0, 15000))) < 1e-4f, "mangle: mix blends dry and processed");

        // Cancel
        int calls = 0;
        auto longer = makeSample (44100 * 3);
        CHECK (Mangle::process (*longer, mir, [&] { return ++calls > 1; }) == nullptr, "mangle: can be cancelled");

        // Speed on a long stereo sample with every effect on
        auto big = makeSample (44100 * 60, 2);
        addSine (*big, 220.0f, 0.4f, 0, 44100 * 60);
        MangleSettings all;
        all.disperse = all.mirror = all.shift = all.scramble = all.diffuse = all.freeze = all.smear = all.gate = all.crush = true;
        all.blur = all.cepstral = true;
        all.windowOrder = 15;
        auto startTime = juce::Time::getMillisecondCounterHiRes();
        auto bigRes = Mangle::process (*big, all);
        const double secs = (juce::Time::getMillisecondCounterHiRes() - startTime) / 1000.0;
        std::cout << "   mangle: 60 s stereo with every effect on took " << secs << " s" << std::endl;
        CHECK (bigRes != nullptr && secs < 20.0, "mangle: a one minute stereo sample renders in a reasonable time");
    }

    // ---- Clipboard path parsing ----
    {
        auto f = dir.getChildFile ("levels.wav");
        f.create();
        CHECK (QuickchopProcessor::parsePathText (f.getFullPathName()) == f, "path: plain path");
        CHECK (QuickchopProcessor::parsePathText ("  \"" + f.getFullPathName() + "\"  \n") == f, "path: quoted with whitespace");
        CHECK (QuickchopProcessor::parsePathText ("'" + f.getFullPathName() + "'") == f, "path: single quoted");
        CHECK (QuickchopProcessor::parsePathText ("\n\n" + f.getFullPathName() + "\nsecond line") == f, "path: first non empty line");
        CHECK (QuickchopProcessor::parsePathText ("file://" + f.getFullPathName()) == f, "path: file URL");
        CHECK (QuickchopProcessor::parsePathText ("levels.wav") == juce::File(), "path: relative path rejected");
        CHECK (QuickchopProcessor::parsePathText ("hello world") == juce::File(), "path: plain words rejected");
        CHECK (QuickchopProcessor::parsePathText ("") == juce::File(), "path: empty rejected");
        f.deleteFile();
        // real audio file for the load tests
        writeLevels (wav);
        CHECK (p.loadSampleFromPathText ("\"" + wav.getFullPathName() + "\"", msg), "clipboard load: quoted path loads");
        CHECK (p.getUiSample()->file == wav, "clipboard load: correct file");
        CHECK (! p.loadSampleFromPathText ("", msg) && msg.contains ("empty"), "clipboard load: empty message: " + msg);
        CHECK (! p.loadSampleFromPathText ("just some words", msg) && msg.contains ("full file path"), "clipboard load: not a path message");
        CHECK (! p.loadSampleFromPathText (dir.getFullPathName(), msg) && msg.contains ("folder"), "clipboard load: folder message");
        CHECK (! p.loadSampleFromPathText (dir.getChildFile ("nope.wav").getFullPathName(), msg) && msg.contains ("No file"), "clipboard load: missing file message");
        auto txt = dir.getChildFile ("notes.wav");
        txt.replaceWithText ("not audio");
        CHECK (! p.loadSampleFromPathText (txt.getFullPathName(), msg) && msg.contains ("not supported"), "clipboard load: not audio message: " + msg);
        txt.deleteFile();
        CHECK (p.getUiSample()->file == wav, "failed clipboard loads keep the current sample");
    }

    // Defaults
    {
        QuickchopProcessor d;
        CHECK (d.isTempoMode(), "default grid mode is tempo sync");
        CHECK (d.apvts.getRawParameterValue ("playMode")->load() > 0.5f, "default playback mode is gate");
        CHECK (d.apvts.getRawParameterValue ("followHost")->load() > 0.5f, "default follows the project tempo");
    }

    // Note names
    CHECK (QuickchopProcessor::noteName (60) == "C4" && QuickchopProcessor::noteName (36) == "C2", "note names");
    CHECK (QuickchopProcessor::parseNoteName ("C#3") == 49 && QuickchopProcessor::parseNoteName ("Bb2") == 46
           && QuickchopProcessor::parseNoteName ("38") == 38, "note parsing");

    // Folder navigation
    CHECK (p.loadAdjacentSample (1, msg), "next sample loads: " + msg);
    CHECK (p.getUiSample()->file.getFileName() == "levels2.wav", "next sample is levels2.wav, is " + p.getUiSample()->file.getFileName());
    CHECK (p.loadAdjacentSample (1, msg) && p.getUiSample()->file.getFileName() == "levels.wav", "navigation wraps");

    // State round trip
    juce::MemoryBlock state;
    p.getStateInformation (state);
    setParam (p, "slices", 7);
    QuickchopProcessor q;
    q.prepareToPlay (44100.0, 512);
    q.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (q.getUiSample() != nullptr && q.getUiSample()->file == wav, "state restores sample path");
    CHECK (juce::roundToInt (q.apvts.getRawParameterValue ("slices")->load()) == 4, "state restores slices");
    {
        auto o2 = render (q, note (true, 38), 3);
        CHECK (std::abs (o2[1000] - 0.3f) < 0.01f, "restored instance plays");
    }

    // Missing file in state
    wav.deleteFile();
    dir.getChildFile ("levels2.wav").deleteFile();
    QuickchopProcessor r;
    r.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (r.getSampleSummary().contains ("could not be found"), "missing file reported: " + r.getSampleSummary());

    // Unsupported file
    auto bad = dir.getChildFile ("bad.wav");
    bad.replaceWithText ("not audio");
    CHECK (! p.loadSample (bad, msg), "bad file rejected: " + msg);

    // Mangle integration in the processor
    {
        QuickchopProcessor m;
        m.prepareToPlay (44100.0, 512);
        juce::String mmsg;
        auto mwav = dir.getChildFile ("mangle.wav");
        writeMonoWav (mwav, 16000, [] (int i) { return 0.5f * std::sin (i * 0.05f); });
        CHECK (m.loadSample (mwav, mmsg), "mangle: sample loads");
        const auto original = m.getUiSample();
        const auto layoutBefore = m.currentLayout (*m.getUiSample());

        for (auto id : { "mangleMix", "diffuseOn", "diffuseAmount", "disperseOn", "disperseStages", "disperseFreq", "freezeOn", "freezeMs",
                         "freezeMix", "scrambleOn", "scrambleWidth", "shiftOn", "shiftHz", "smearOn", "smearMs", "gateOn", "gateDb",
                         "crushOn", "crushDb", "mirrorOn", "spectralWindow", "blurOn", "blurWidth", "cepOn", "cepFormant", "cepEnvelope", "cepFine", "cepDetail" })
            CHECK (m.apvts.getParameter (id) != nullptr, juce::String ("mangle parameter exists: ") + id);

        CHECK (! m.readMangleSettings().anyActive(), "mangle: nothing active by default");

        setParam (m, "mirrorOn", 1.0f);
        m.rebuildMangleNow();
        const auto mangled = m.getUiSample();
        CHECK (mangled != original && mangled != nullptr, "mangle: blocking bake replaces the sample");
        CHECK (mangled != nullptr && mangled->numSamples() == original->numSamples(), "mangle: length preserved");
        {
            const auto lay = m.currentLayout (*m.getUiSample());
            CHECK (lay.count == layoutBefore.count && lay.lengthSrc == layoutBefore.lengthSrc, "mangle: slice grid unchanged");
        }

        // the audio thread plays the baked sample
        {
            m.prepareToPlay (44100.0, 512);
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer mm = note (true, 36);
            m.processBlock (b, mm);
            CHECK (b.getMagnitude (0, 512) > 0.0f, "mangle: baked sample is audible");
        }

        // state round trip keeps the settings and re-bakes
        juce::MemoryBlock state;
        m.getStateInformation (state);
        QuickchopProcessor m2;
        m2.setStateInformation (state.getData(), (int) state.getSize());
        CHECK (m2.readMangleSettings().mirror, "mangle: setting restored from state");
        m2.rebuildMangleNow();
        CHECK (m2.getUiSample() != nullptr, "mangle: state restore leaves a sample");

        setParam (m, "mirrorOn", 0.0f);
        m.rebuildMangleNow();
        CHECK (m.getUiSample() == original, "mangle: all effects off gives the original back");

        // Random effects: each slice gets the set number of included effects, the same for the same seed
        {
            RandomEffects r;
            r.include[(size_t) MangleEffect::gate] = r.include[(size_t) MangleEffect::mirror] = r.include[(size_t) MangleEffect::crush] = true;
            r.perSlice = 1;
            r.seed = 77;
            MangleSettings base;
            base.crush = true;   // switched on for every slice already, so not picked again
            int correct = 0, gates = 0, mirrors = 0;
            for (int i = 0; i < 16; ++i)
            {
                const auto s = r.forSlice (base, i);
                const bool others = s.diffuse || s.disperse || s.freeze || s.scramble || s.shift || s.blur || s.cepstral || s.smear;
                correct += (s.crush && s.gate != s.mirror && ! others && r.forSlice (base, i).gate == s.gate) ? 1 : 0;
                gates += s.gate ? 1 : 0;
                mirrors += s.mirror ? 1 : 0;
            }
            CHECK (correct == 16 && gates > 0 && mirrors > 0, "random effects: one included effect per slice, varied and repeatable: gate "
                   + juce::String (gates) + ", mirror " + juce::String (mirrors));
            r.sliceChance = 0.0f;
            CHECK (! r.forSlice (base, 3).gate && ! r.forSlice (base, 3).mirror, "random effects: no slice gets effects at 0 percent");
        }

        // Per slice render: with every slice picked, every slice changes; with none, the original stays
        {
            for (auto* id : QuickchopProcessor::includeParamIds)
                setParam (m, id, juce::String (id) == "includeMirror" ? 1.0f : 0.0f);
            setParam (m, "fxPerSlice", 1);
            setParam (m, "fxRandomOn", 1);
            m.rebuildMangleNow();
            const auto baked = m.getUiSample();
            const auto lay = m.currentLayout (*original);
            int changed = 0;
            for (int i = 0; i < lay.count; ++i)
            {
                juce::int64 st = 0, en = 0;
                QuickchopProcessor::sliceBounds (lay, original->numSamples(), i, st, en);
                float diff = 0.0f;
                for (auto k = st; k < en; ++k)
                    diff = juce::jmax (diff, std::abs (baked->buffer.getSample (0, (int) k) - original->buffer.getSample (0, (int) k)));
                changed += diff > 0.01f ? 1 : 0;
            }
            CHECK (lay.count > 1 && changed == lay.count, "random effects: every slice rendered with its effect: "
                   + juce::String (changed) + " of " + juce::String (lay.count));
            setParam (m, "fxSliceChance", 0);
            m.rebuildMangleNow();
            CHECK (m.getUiSample() == original, "random effects: no slice picked gives the original back");

            // Setting variation moves every effect a slice plays: those picked for it, and those switched on
            // on the Mangle page, such as a gate at 0 dB, which can only move down.
            setParam (m, "fxSliceChance", 100);
            for (auto* id : QuickchopProcessor::includeParamIds)
                setParam (m, id, juce::String (id) == "includeCrush" ? 1.0f : 0.0f);
            setParam (m, "gateOn", 1);
            setParam (m, "gateDb", 0);
            setParam (m, "crushDb", 6);
            auto collect = [&] (std::set<float>& gate, std::set<float>& crush)
            {
                bool bothOn = true;
                for (const auto& region : m.bakeRegions (original->numSamples(), original->sampleRate))
                {
                    bothOn = bothOn && region.settings.gate && region.settings.crush;
                    gate.insert (region.settings.gateDb);
                    crush.insert (region.settings.crushDb);
                }
                return bothOn;
            };
            std::set<float> gateFull, crushFull, gateHalf, crushHalf, gateNone, crushNone;
            setParam (m, "fxVariation", 100);
            CHECK (collect (gateFull, crushFull) && gateFull.size() > 1 && *gateFull.begin() < -40.0f && crushFull.size() > 1,
                   "setting variation: a gate at 0 dB on the Mangle page moves down on each slice, lowest "
                   + juce::String (*gateFull.begin()) + " dB, and the picked crush varies too");
            setParam (m, "fxVariation", 50);
            collect (gateHalf, crushHalf);
            CHECK (*gateHalf.begin() >= -40.0f && *gateHalf.begin() < -5.0f, "setting variation at 50 percent reaches halfway down the range: lowest "
                   + juce::String (*gateHalf.begin()) + " dB");
            setParam (m, "fxVariation", 0);
            collect (gateNone, crushNone);
            CHECK (gateNone == std::set<float> { 0.0f } && crushNone == std::set<float> { 6.0f }, "setting variation at 0 percent: the Mangle page settings");
            setParam (m, "fxVariation", 100);
            setParam (m, "fxSliceChance", 0);
            bool kept = true;
            for (const auto& region : m.bakeRegions (original->numSamples(), original->sampleRate))
                kept = kept && region.settings.gate && ! region.settings.crush && std::abs (region.settings.gateDb) < 0.001f;
            CHECK (kept, "setting variation leaves slices without random effects at the Mangle page settings");
            setParam (m, "gateOn", 0);
            setParam (m, "gateDb", -30);
            setParam (m, "fxSliceChance", 100);
            setParam (m, "fxVariation", 50);
            setParam (m, "fxRandomOn", 0);
        }

        // Output filters
        {
            auto rms = [] (const std::vector<float>& v)
            {
                double a = 0; size_t from = v.size() / 2;
                for (size_t i = from; i < v.size(); ++i) a += (double) v[i] * v[i];
                return std::sqrt (a / (double) (v.size() - from));
            };
            const auto flat = rms (render (m, note (true, 36), 8));
            CHECK (flat > 0.01, "filters: reference level " + juce::String (flat));
            setParam (m, "lowpass", 100.0f);
            const auto lowed = rms (render (m, note (true, 36), 8));
            CHECK (lowed < flat * 0.2, "filters: lowpass at 100 Hz removes a 350 Hz tone, " + juce::String (lowed));
            setParam (m, "lowpass", 20000.0f);
            setParam (m, "highpass", 4000.0f);
            const auto highed = rms (render (m, note (true, 36), 8));
            CHECK (highed < flat * 0.2, "filters: highpass at 4 kHz removes a 350 Hz tone, " + juce::String (highed));
            setParam (m, "highpass", 20.0f);
            const auto back = rms (render (m, note (true, 36), 8));
            CHECK (std::abs (back - flat) < flat * 0.001, "filters: both off is transparent");
            setParam (m, "lowpass", 5000.0f);
            const auto open = rms (render (m, note (true, 36), 8));
            CHECK (open > flat * 0.9, "filters: lowpass at 5 kHz leaves a 350 Hz tone " + juce::String (open) + " hp=" + juce::String (m.apvts.getRawParameterValue ("highpass")->load()) + " lp=" + juce::String (m.apvts.getRawParameterValue ("lowpass")->load()));
            // An octave above the cutoff, 48 dB per octave takes far more away than 12.
            setParam (m, "lowpass", 175.0f);
            const auto shallow = rms (render (m, note (true, 36), 8));
            setParam (m, "filterSlope", 3);
            const auto steep = rms (render (m, note (true, 36), 8));
            CHECK (shallow > flat * 0.15 && steep < shallow * 0.25, "filters: 48 dB per octave cuts more than 12: " + juce::String (shallow / flat) + ", " + juce::String (steep / flat));
            setParam (m, "filterSlope", 0);
            setParam (m, "lowpass", 20000.0f);
            CHECK (m.apvts.getParameter ("highpass")->getText (0.0f, 50) == "Off", "filters: highpass text at minimum is Off");
            CHECK (m.apvts.getParameter ("lowpass")->getText (1.0f, 50) == "Off", "filters: lowpass text at maximum is Off");
            CHECK (std::abs (m.apvts.getParameter ("lowpass")->convertFrom0to1 (m.apvts.getParameter ("lowpass")->getValueForText ("8 kHz")) - 8000.0f) < 2.0f, "filters: typing 8 kHz");
        }

        // Lowpass envelope (fast filter sweep at the start of every note)
        {
            auto segRms = [] (const std::vector<float>& v, size_t a, size_t b)
            {
                double acc = 0;
                for (size_t i = a; i < b; ++i) acc += (double) v[i] * v[i];
                return std::sqrt (acc / (double) (b - a));
            };
            const auto plain = render (m, note (true, 36), 10);
            const double plainFirst = segRms (plain, 200, 1200), plainLast = segRms (plain, 4000, 5000);
            CHECK (std::abs (plainLast / plainFirst - 1.0) < 0.1, "lowpass envelope: off leaves the level steady");

            setParam (m, "lpEnv", 1.0f);
            setParam (m, "lpEnvCutoff", 100.0f);
            setParam (m, "lpEnvDirection", 0.0f);
            const auto down = render (m, note (true, 36), 10);
            const double dFirst = segRms (down, 200, 1200), dLast = segRms (down, 4000, 5000);
            CHECK (dFirst > plainFirst * 0.8 && dLast < dFirst * 0.3, "lowpass envelope: high to low starts bright and closes, "
                   + juce::String (dFirst / plainFirst, 3) + " then " + juce::String (dLast / plainFirst, 3));

            setParam (m, "lpEnvDirection", 1.0f);
            setParam (m, "lpEnvCutoff", 40.0f);
            const auto up = render (m, note (true, 36), 10);
            const double uFirst = segRms (up, 100, 400), uLast = segRms (up, 4000, 5000);
            CHECK (uFirst < plainFirst * 0.3 && uLast > plainFirst * 0.8, "lowpass envelope: low to high starts dull and opens, "
                   + juce::String (uFirst / plainFirst, 3) + " then " + juce::String (uLast / plainFirst, 3));

            bool finite = true;
            for (auto v : up) finite = finite && std::isfinite (v);
            for (auto v : down) finite = finite && std::isfinite (v);
            CHECK (finite, "lowpass envelope: output is finite");

            // a second note gets its own sweep
            juce::MidiBuffer second = note (true, 36);
            std::vector<juce::MidiBuffer> later (6);
            later[3] = note (false, 36);
            later[5] = note (true, 37);
            const auto two = render (m, note (true, 36), 14, 512, later);
            CHECK (segRms (two, 6 * 512 + 100, 6 * 512 + 400) < plainFirst * 0.4, "lowpass envelope: each note restarts the sweep");
            setParam (m, "lpEnv", 0.0f);
        }
    }

    // ---- Pattern generator ----
    {
        GrooveSettings g;
        g.seed = 77;
        g.sliceCount = 16;
        const auto a = makeGroove (g);
        CHECK (a == makeGroove (g), "generator: the same settings give the same pattern");
        g.seed = 78;
        CHECK (a != makeGroove (g), "generator: another seed gives another pattern");

        bool sections = true, inRange = true;
        std::set<int> firstSlices;
        std::array<int, 16> hitsPerSlice {};
        int hits = 0;
        for (juce::uint32 seed = 1; seed <= 40; ++seed)
        {
            g.seed = seed;
            const auto p = makeGroove (g);
            auto cell = [&p] (int c) { return std::vector<PatternStep> (p.begin() + c * 4, p.begin() + c * 4 + 4); };
            sections = sections && ! p[0].isRest() && (cell (0) == cell (1) || cell (0) == cell (2));   // every form repeats motif A early
            firstSlices.insert (p[0].slice);
            std::set<int> used;
            for (auto& st : p)
            {
                inRange = inRange && st.slice < 16 && st.velocity >= 1 && st.velocity <= 100 && st.hits >= 1 && st.hits <= 4;
                if (! st.isRest())
                {
                    ++hitsPerSlice[(size_t) st.slice];
                    ++hits;
                    used.insert (st.slice);
                }
            }
            // At the default Variety a pattern uses up to four slices.
            inRange = inRange && used.size() <= 4;
        }
        CHECK (sections, "generator: the pattern starts with a hit, and motif A returns within the first three beats");
        CHECK (inRange, "generator: slices, velocities and hits stay in range, and the default Variety uses at most 4 slices");
        CHECK (firstSlices.size() >= 10 && *std::max_element (hitsPerSlice.begin(), hitsPerSlice.end()) * 16 < hits * 3,
               "generator: patterns start on many different slices (" + juce::String ((int) firstSlices.size())
               + " of 16) and no slice gets much more than its share of the hits");

        g.seed = 5;
        g.rests = 0.0f; g.repeats = 0.0f; g.accents = 0.0f;
        const auto plain = makeGroove (g);
        CHECK (std::all_of (plain.begin(), plain.end(), [] (const PatternStep& st) { return ! st.isRest() && st.hits == 1 && st.velocity == 100; }),
               "generator: no rests, rolls or accents when those are at 0");

        auto restsAt = [&] (float rests)
        {
            g.rests = rests;
            std::set<int> r;
            const auto p = makeGroove (g);
            for (int i = 0; i < maxPatternSteps; ++i)
                if (p[(size_t) i].isRest()) r.insert (i);
            return r;
        };
        const auto few = restsAt (0.3f), many = restsAt (0.8f);
        CHECK (! few.empty() && many.size() > few.size() && std::includes (many.begin(), many.end(), few.begin(), few.end()),
               "generator: more rests keep the rests there were");

        g.rests = 0.0f;
        g.variety = 0.0f;
        const auto one = makeGroove (g);
        CHECK (std::all_of (one.begin(), one.end(), [&one] (const PatternStep& st) { return st.slice == one[0].slice; }), "generator: no variety plays a single slice");
    }

    // ---- Sequencer ----
    {
        QuickchopProcessor q;
        q.prepareToPlay (44100.0, 512);
        setParam (q, "gridMode", 0);
        setParam (q, "slices", 4);
        setParam (q, "playMode", 1);      // gate: each hit ends with its step
        setParam (q, "release", 5);
        setParam (q, "velocity", 0);
        setParam (q, "seqOn", 1);
        setParam (q, "seqSteps", 4);
        setParam (q, "seqRate", 3);       // 1/16: at 120 BPM a step lasts 5512.5 samples
        const auto seqWav = dir.getChildFile ("sequencer.wav");
        writeLevels (seqWav);
        CHECK (q.loadSample (seqWav, msg), "sequencer: sample loads");

        for (int i = 0; i < maxPatternSteps; ++i)
            q.setPatternStep (i, PatternStep {});      // rests
        q.setPatternStep (1, { 2, 100, 1 });           // slice 3, level 0.3, on the second step

        TransportPlayHead transport;
        q.setPlayHead (&transport);

        auto onsetAfter = [] (const std::vector<float>& o, int from)
        {
            for (int i = from; i < (int) o.size(); ++i)
                if (std::abs (o[(size_t) i]) > 0.001f) return i;
            return -1;
        };

        auto o = render (q, {}, 60);
        CHECK (onsetAfter (o, 0) >= 5513 && onsetAfter (o, 0) <= 5520, "sequencer: the second step starts on its sixteenth: " + juce::String (onsetAfter (o, 0)));
        CHECK (std::abs (o[7000] - 0.3f) < 0.01f && std::abs (o[11025 + 400]) < 1e-6f, "sequencer: the step plays its slice and stops at the step's end");
        CHECK (onsetAfter (o, 12000) >= 22050 + 5513 && onsetAfter (o, 12000) <= 22050 + 5520, "sequencer: four steps loop every beat");

        setParam (q, "seqSwing", 50);     // the second step moves a quarter of a step later
        transport.ppq = 0.0;
        o = render (q, {}, 30);
        CHECK (onsetAfter (o, 0) >= 6891 && onsetAfter (o, 0) <= 6898, "sequencer: swing delays the offbeat step: " + juce::String (onsetAfter (o, 0)));
        setParam (q, "seqSwing", 0);

        // Two hits, the second half a step later. With 8 slices of 2000 samples, the first hit ends before the second starts.
        setParam (q, "slices", 8);
        q.setPatternStep (1, { 2, 100, 2 });           // slice 3, level 0.2
        transport.ppq = 0.0;
        o = render (q, {}, 30);
        CHECK (std::abs (o[6500] - 0.2f) < 0.01f && std::abs (o[7900]) < 1e-6f && onsetAfter (o, 7600) >= 8269 && onsetAfter (o, 7600) <= 8275,
               "sequencer: a step with two hits plays its slice twice: " + juce::String (onsetAfter (o, 7600)));
        setParam (q, "slices", 4);

        transport.playing = false;
        o = render (q, {}, 4);
        CHECK (std::abs (o[1000]) < 1e-6f && q.getPlayingStep() == -1, "sequencer: silent while the transport is stopped");
        q.setPlayHead (nullptr);

        // The pattern and its edits are saved; replacing the generator settings does not make it again
        q.setPatternStep (5, { 3, 70, 3 });
        juce::MemoryBlock st;
        q.getStateInformation (st);
        QuickchopProcessor r;
        setParam (r, "genRests", 90);
        r.setStateInformation (st.getData(), (int) st.getSize());
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        CHECK (r.getPatternStep (5) == PatternStep ({ 3, 70, 3 }) && r.getPatternStep (1) == PatternStep ({ 2, 100, 2 }) && r.getPatternStep (0).isRest(),
               "sequencer: the edited pattern is restored with the project");

        setParam (r, "genRests", 0);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        CHECK (! r.getPatternStep (1).isRest() && ! r.getPatternStep (2).isRest(), "sequencer: a generator setting makes the pattern again");
    }

    // ---- Output effects ----
    {
        QuickchopProcessor f;
        setParam (f, "gridMode", 0);
        setParam (f, "slices", 4);
        setParam (f, "playMode", 0);
        setParam (f, "release", 5);
        setParam (f, "velocity", 0);
        setParam (f, "chopBpm", 120);      // without a host tempo the delay follows Chop at this tempo
        const auto fxWav = dir.getChildFile ("effects.wav");
        writeLevels (fxWav);
        CHECK (f.loadSample (fxWav, msg), "effects: sample loads");

        // A dotted eighth at 120 BPM is 16537.5 samples. Without feedback there is one echo.
        setParam (f, "delayOn", 1);
        setParam (f, "delayAmount", 100);
        setParam (f, "delayFeedback", 0);
        setParam (f, "delayFilter", 0);
        auto o = render (f, note (true, 36), 60);
        CHECK (std::abs (o[2000] - 0.1f) < 0.005f && std::abs (o[10000]) < 1e-6f && std::abs (o[18500] - 0.1f) < 0.005f && std::abs (o[25000]) < 1e-6f,
               "effects: the delay repeats a slice once a dotted eighth later: " + juce::String (o[18500]));

        // With Random sends, each slice goes to the delay as its seed says. Slices sent elsewhere have no echo.
        setParam (f, "sendRandomOn", 1);
        std::set<bool> seen;
        bool routed = true;
        for (int slice = 0; slice < 4; ++slice)
        {
            const bool toDelay = (QuickchopProcessor::sendFor (1, slice, 0.5f, 0.5f) & QuickchopProcessor::sendDelay) != 0;
            o = render (f, note (true, 36 + slice), 60);
            routed = routed && (std::abs (o[18500]) > 0.05f) == toDelay && std::abs (o[2000] - 0.1f * (float) (slice + 1)) < 0.005f;
            seen.insert (toDelay);
        }
        CHECK (routed && seen.size() == 2, "effects: Random sends send some slices to the delay and not others, and every slice plays");
        setParam (f, "sendRandomOn", 0);

        // Ping pong: the first echo plays on the left, the second on the right, the third on the left.
        setParam (f, "delayFeedback", 50);
        setParam (f, "delayPingPong", 1);
        o = render (f, note (true, 36), 110);
        CHECK (std::abs (o[18500] - 0.1f) < 0.005f && std::abs (o[35000]) < 1e-4f && std::abs (o[51500] - 0.025f) < 0.003f,
               "effects: ping pong echoes alternate sides: " + juce::String (o[18500]) + ", " + juce::String (o[35000]) + ", " + juce::String (o[51500]));
        setParam (f, "delayPingPong", 0);
        setParam (f, "delayOn", 0);

        // The reverb rings on after the slice and dies away.
        setParam (f, "reverbOn", 1);
        setParam (f, "reverbAmount", 100);
        setParam (f, "reverbTime", 1.0f);
        o = render (f, note (true, 36), 300);
        auto rms = [&o] (int from, int length)
        {
            double sum = 0.0;
            for (int i = from; i < from + length; ++i)
                sum += (double) o[(size_t) i] * o[(size_t) i];
            return std::sqrt (sum / length);
        };
        CHECK (rms (13000, 4410) > 1.0e-3 && rms (140000, 4410) < 1.0e-5 && std::isfinite (rms (0, (int) o.size())),
               "effects: the reverb rings on after the slice and dies away: " + juce::String (rms (13000, 4410)) + ", " + juce::String (rms (140000, 4410)));

        // The reverb's low cut takes its sound down, and the slice plays on untouched.
        const auto open = rms (13000, 4410);
        setParam (f, "reverbLowCut", 8000.0f);
        setParam (f, "reverbSlope", 3);
        o = render (f, note (true, 36), 40);
        CHECK (rms (13000, 4410) < open * 0.1 && std::abs (o[2000] - 0.1f) < 0.01f,
               "effects: the reverb's low cut takes its sound down: " + juce::String (rms (13000, 4410) / open));
    }

    // ---- Stretch ----
    {
        QuickchopProcessor st;
        const auto stWav = dir.getChildFile ("stretch.wav");
        writeLevels (stWav);
        CHECK (st.loadSample (stWav, msg), "stretch: sample loads");
        const auto original = st.getUiSample();
        auto length = [&] { st.rebuildMangleNow(); return st.getUiSample()->numSamples(); };

        setParam (st, "stretchMode", 2);
        setParam (st, "stretchLength", 200);
        CHECK (length() == 32000, "stretch: Fixed at 200 percent doubles the length");

        // A loop at 100 BPM stretched to 140 BPM: its 1/32 chops fall where the original's did.
        setParam (st, "stretchMode", 1);
        setParam (st, "sampleTempo", 100);
        setParam (st, "followHost", 0);
        setParam (st, "chopBpm", 140);
        setParam (st, "gridMode", 1);
        setParam (st, "division", 5);
        const auto stretched = length();
        const auto before = QuickchopProcessor::computeLayout (16000, 44100.0, true, 16, 0.125, 100.0);
        const auto after = st.currentLayout (*st.getUiSample());
        CHECK (stretched == 11429 && after.count == before.count && std::abs (after.lengthSrc / before.lengthSrc - 100.0 / 140.0) < 1.0e-9
                   && st.getSampleSummary().contains ("Stretched from 100.0 to 140.0 BPM."),
               "stretch: Tempo stretches a 100 BPM loop to 140 BPM and its chops stay in line: " + juce::String (stretched));

        // Pitch keeps the length; stretching back to nothing gives the original again.
        setParam (st, "stretchMode", 0);
        setParam (st, "stretchPitch", 12);
        CHECK (length() == 16000 && st.getUiSample() != original, "stretch: Pitch keeps the length");
        setParam (st, "stretchPitch", 0);
        CHECK (length() == 16000 && st.getUiSample() == original, "stretch: off plays the loaded sample");
    }

    // ---- Export ----
    {
        using Source = QuickchopProcessor::ExportSource;
        QuickchopProcessor x;
        x.prepareToPlay (44100.0, 512);
        const auto xWav = dir.getChildFile ("export.wav");
        writeLevels (xWav);
        CHECK (x.loadSample (xWav, msg), "export: sample loads");
        setParam (x, "gridMode", 0);
        setParam (x, "slices", 4);
        setParam (x, "playMode", 0);
        setParam (x, "release", 5);
        setParam (x, "velocity", 0);
        setParam (x, "chopBpm", 120);      // 16 steps of 1/16 last 2 seconds
        setParam (x, "seqRate", 3);
        setParam (x, "seqSteps", 16);
        for (int i = 0; i < maxPatternSteps; ++i)
            x.setPatternStep (i, PatternStep {});
        x.setPatternStep (4, { 0, 100, 1 });      // slice 1, level 0.1, on beat 2
        x.setPatternStep (12, { 2, 100, 1 });     // slice 3, level 0.3, on beat 4

        auto a = x.renderExportAudio (Source::pattern, false);
        CHECK (a.buffer.getNumSamples() == 88200 && std::abs (a.buffer.getSample (0, 22150) - 0.1f) < 0.005f
                   && std::abs (a.buffer.getSample (0, 2000)) < 1.0e-6f,
               "export: the pattern renders one pass, " + juce::String (a.buffer.getNumSamples()) + " samples");

        // A quarter note echo of the last hit falls on the end of the pass: without tails it wraps to the start.
        setParam (x, "delayOn", 1);
        setParam (x, "delayAmount", 100);
        setParam (x, "delayFeedback", 0);
        setParam (x, "delayFilter", 0);
        setParam (x, "delayTime", 5);
        a = x.renderExportAudio (Source::pattern, false);
        const auto withTails = x.renderExportAudio (Source::pattern, true);
        CHECK (a.buffer.getNumSamples() == 88200 && std::abs (a.buffer.getSample (0, 2000) - 0.3f) < 0.01f
                   && withTails.buffer.getNumSamples() > 88200 && std::abs (withTails.buffer.getSample (0, 2000)) < 1.0e-6f
                   && std::abs (withTails.buffer.getSample (0, 90200) - 0.3f) < 0.01f,
               "export: without tails the echo wraps into the start, with tails it plays after the pass");
        setParam (x, "delayOn", 0);

        // Slices play in order even with Shuffle slices on; the MIDI keys follow the shuffle.
        setParam (x, "shuffleOn", 1);
        a = x.renderExportAudio (Source::slices, false);
        CHECK (a.buffer.getNumSamples() == 16000 && std::abs (a.buffer.getSample (0, 2000) - 0.1f) < 0.005f
                   && std::abs (a.buffer.getSample (0, 14000) - 0.4f) < 0.005f,
               "export: the slices render in order");
        bool keysMatch = true;
        int notes = 0;
        const auto slicesMidi = x.exportMidi (Source::slices);
        for (const auto* e : *slicesMidi.getTrack (0))
            if (e->message.isNoteOn())
            {
                keysMatch = keysMatch && e->message.getVelocity() == 127 && std::abs (e->message.getTimeStamp() - notes * 4000.0 / 44100.0 * 2.0 * 960.0) < 0.5
                            && QuickchopProcessor::shuffledSlice (1, e->message.getNoteNumber() - 36, 4) == notes;
                ++notes;
            }
        const auto patternMidi = x.exportMidi (Source::pattern);
        const auto* last = patternMidi.getTrack (0)->getEventPointer (patternMidi.getTrack (0)->getNumEvents() - 1);
        CHECK (keysMatch && notes == 4 && last->message.isEndOfTrackMetaEvent() && std::abs (last->message.getTimeStamp() - 3840.0) < 0.5,
               "export: MIDI plays the slices in order on the shuffled keys, and the pattern's MIDI is one pass long");
        setParam (x, "shuffleOn", 0);

        // Each export is a new file named after the sample.
        const auto folder = dir.getChildFile ("exports");
        folder.deleteRecursively();
        const auto first = x.writeExport (Source::slices, false, folder);
        const auto second = x.writeExport (Source::slices, false, folder);
        const auto midiFile = x.writeExport (Source::pattern, true, folder);
        CHECK (first.error.isEmpty() && first.file.getFileName() == "export slices.wav" && second.file.getFileName() == "export slices 2.wav"
                   && second.file.getSize() > 0 && midiFile.file.getFileName() == "export pattern.mid" && midiFile.length == "2 notes",
               "export: writes a new WAV each time and a MIDI file, " + first.length + ", " + midiFile.length);

        // In One shot mode the last hit plays its whole slice, past the end of a 1 second pass.
        setParam (x, "seqRate", 5);
        x.setPatternStep (15, { 3, 100, 1 });
        a = x.renderExportAudio (Source::pattern, false);
        const auto ringing = x.renderExportAudio (Source::pattern, true);
        CHECK (a.buffer.getNumSamples() == 44100 && std::abs (a.buffer.getSample (0, 300) - 0.4f) < 0.005f
                   && ringing.buffer.getNumSamples() > 45000 && std::abs (ringing.buffer.getSample (0, 44600) - 0.4f) < 0.005f,
               "export: a One shot hit plays to the end of its slice");
    }

    // Editor builds, lays out, paints, and exposes accessibility handlers
    {
        QuickchopProcessor e;
        e.prepareToPlay (44100.0, 512);
        auto wav2 = dir.getChildFile ("levels3.wav");
        writeMonoWav (wav2, 16000, [] (int i) { return 0.5f * std::sin (i * 0.05f); });
        e.loadSample (wav2, msg);
        EditorPtr ed (e.createEditorAndMakeActive());
        CHECK (ed != nullptr && ed->getWidth() > 0, "editor created");
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::PNGImageFormat png;
        juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile ("editor.png");
        out.deleteFile();
        juce::FileOutputStream fos (out);
        png.writeImageToStream (img, fos);
        int accessibleChildren = 0, unnamed = 0;
        int described = ed->getDescription().isNotEmpty() ? 1 : 0;
        std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
        {
            for (auto* ch : c->getChildren())
            {
                if (ch->getDescription().isNotEmpty()) ++described;
                if (ch->isAccessible() && ch->isVisible() && ch->getWantsKeyboardFocus())
                {
                    ++accessibleChildren;
                    if (ch->getTitle().isEmpty()) ++unnamed;
                }
                walk (ch);
            }
        };
        walk (ed.get());
        CHECK (described == 0, "no control has a description, which screen readers read as a hint: " + juce::String (described));
        // Finds a visible control by its title. Groups share their toggle's title, so they are skipped.
        // With skipPages, the page buttons are skipped too, to find the Sequencer toggle.
        std::function<juce::Component*(juce::Component*, const juce::String&, bool)> findIn =
            [&] (juce::Component* c, const juce::String& title, bool skipPages) -> juce::Component*
        {
            for (auto* ch : c->getChildren())
            {
                if (! ch->isVisible() || (skipPages && ch->getTitle() == "Pages")) continue;
                if (ch->getTitle() == title && ch->isAccessible() && dynamic_cast<ControlGroup*> (ch) == nullptr) return ch;
                if (auto* r = findIn (ch, title, skipPages)) return r;
            }
            return nullptr;
        };
        auto findByTitle = [&] (juce::Component* c, const juce::String& title, bool skipPages = false) { return findIn (c, title, skipPages); };

        auto valueBoxOf = [] (juce::Component* slider) -> juce::Label*
        {
            if (slider != nullptr)
                for (auto* ch : slider->getChildren())
                    if (auto* l = dynamic_cast<juce::Label*> (ch))
                        return l;
            return nullptr;
        };

        auto groupOf = [] (juce::Component* c) -> juce::String
        {
            auto* g = c != nullptr ? dynamic_cast<ControlGroup*> (c->getParentComponent()) : nullptr;
            return g != nullptr ? g->getTitle() : juce::String ("none");
        };

        // Each slider shows its value in its own box, which is not a separate Tab stop
        for (auto name : { "Slices", "Chop at this tempo", "First slice note", "Transpose", "Velocity sensitivity", "Attack", "Decay",
                           "Sustain", "Release", "Sample tempo", "Length", "Pitch" })
        {
            auto* sliderComp = findByTitle (ed.get(), name);
            auto* box = valueBoxOf (sliderComp);
            CHECK (box != nullptr && ! box->getWantsKeyboardFocus() && box->getText().isNotEmpty(),
                   juce::String (name) + ": value shows in the slider's own box");
        }

        for (auto [name, group] : { std::pair { "Grid mode", "Slicing" }, { "Voice mode", "Playback" }, { "Decay", "Amp envelope" },
                                    { "Sustain", "Amp envelope" }, { "Mode", "Stretch" }, { "Pitch", "Stretch" }, { "Load sample", "Sample" },
                                    { "Export", "Sample" } })
            CHECK (groupOf (findByTitle (ed.get(), name)) == group, juce::String (name) + " is in the " + group + " group");

        // Slider keys: arrow, Shift arrow, page and reset steps, and the screen reader's adjust step
        if (auto* ts = dynamic_cast<ParamSlider*> (findByTitle (ed.get(), "Transpose")))
        {
            auto transposeValue = [&] { return e.apvts.getRawParameterValue ("transpose")->load(); };
            ts->setValue (0.0, juce::sendNotificationSync);
            ts->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
            CHECK (std::abs (transposeValue() - 1.0f) < 0.001f, "up arrow on Transpose moves one semitone");
            ts->keyPressed (juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0));
            CHECK (std::abs (transposeValue() - 0.9f) < 0.001f, "shift down arrow on Transpose moves a tenth of a semitone");
            ts->keyPressed (juce::KeyPress (juce::KeyPress::pageUpKey));
            CHECK (std::abs (transposeValue() - 12.9f) < 0.001f, "page up on Transpose moves an octave");
            ts->keyPressed (juce::KeyPress (juce::KeyPress::backspaceKey));
            CHECK (std::abs (transposeValue()) < 0.001f, "backspace resets Transpose to its default");
            CHECK (ts->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)) && valueBoxOf (ts)->isBeingEdited(), "return on a slider opens its value box");
            ts->hideTextBox (true);
        }
        if (auto* hp = dynamic_cast<ParamSlider*> (findByTitle (ed.get(), "Highpass")))
        {
            hp->setValue (1000.0, juce::sendNotificationSync);
            hp->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
            const double moved = hp->getValue() - 1000.0;
            CHECK (moved > 20.0 && moved < 200.0, "up arrow on Highpass moves a share of its skewed range: " + juce::String (moved));
            const auto voiceOverStep = hp->stepSize(); // the adjust step the slider's accessibility value interface reports
            CHECK (voiceOverStep > 20.0 && voiceOverStep < 200.0, "screen reader adjust step matches the arrow step: " + juce::String (voiceOverStep));
            hp->keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
        }

        // Typing a value: Return opens the slider's box with a field named after the slider.
        // Closing it keeps the text (as Return does) or discards it (as Escape does).
        auto typeValue = [&] (const juce::String& title, const juce::String& text, bool keep = true) -> juce::String
        {
            auto* slider = dynamic_cast<ParamSlider*> (findByTitle (ed.get(), title));
            auto* box = valueBoxOf (slider);
            if (box == nullptr || ! slider->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)))
                return "no value box";
            auto* field = box->getCurrentTextEditor();
            if (field == nullptr)
                return "no field";
            const auto fieldTitle = field->getTitle();
            field->setText (text, false);
            box->hideEditor (! keep);
            return fieldTitle;
        };
        auto slicesValue = [&] { return juce::roundToInt (e.apvts.getRawParameterValue ("slices")->load()); };
        setParam (e, "gridMode", 0);    // equal slices, so the Slices slider is available
        juce::MessageManager::getInstance()->runDispatchLoopUntil (250);

        CHECK (typeValue ("Slices", "37") == "Slices", "the typing field is named after its slider");
        CHECK (slicesValue() == 37, "typing 37 for Slices sets 37 slices");
        CHECK (valueBoxOf (findByTitle (ed.get(), "Slices"))->getText().contains ("37 slices"),
               "the box shows the formatted value: " + valueBoxOf (findByTitle (ed.get(), "Slices"))->getText());
        typeValue ("Slices", "5", false);
        CHECK (slicesValue() == 37, "a discarded entry leaves the value alone");
        typeValue ("Transpose", "minus 3.5");
        CHECK (std::abs (e.apvts.getRawParameterValue ("transpose")->load() + 3.5f) < 0.01f, "typing minus 3.5 for Transpose");
        typeValue ("Transpose", "999");
        CHECK (std::abs (e.apvts.getRawParameterValue ("transpose")->load() - 24.0f) < 0.01f, "out of range input is clamped");
        typeValue ("First slice note", "D3");
        CHECK (juce::roundToInt (e.apvts.getRawParameterValue ("rootNote")->load()) == 50, "typing D3 for the first slice note sets note 50");

        // A change from the host updates the box
        {
            auto* prm = e.apvts.getParameter ("slices");
            prm->setValueNotifyingHost (prm->convertTo0to1 (12));
            CHECK (valueBoxOf (findByTitle (ed.get(), "Slices"))->getText().contains ("12 slices"), "the box follows parameter changes");
        }
        CHECK (accessibleChildren >= 13 && unnamed == 0, "focusable accessible controls all have names: " + juce::String (accessibleChildren) + ", unnamed " + juce::String (unnamed));

        // ---- Mangle page ----
        {
            auto* mainBtn = findByTitle (ed.get(), "Main");
            auto* mangleBtn = dynamic_cast<juce::Button*> (findByTitle (ed.get(), "Mangle"));
            CHECK (mainBtn != nullptr && mangleBtn != nullptr, "page buttons exist and are accessible");
            CHECK (findByTitle (ed.get(), "Slices") != nullptr, "main page: Slices reachable");
            CHECK (findByTitle (ed.get(), "Phase diffuse") == nullptr, "main page: mangle controls hidden from accessibility");

            if (mangleBtn != nullptr)
            {
                mangleBtn->setToggleState (true, juce::sendNotificationSync);
                CHECK (findByTitle (ed.get(), "Slices") == nullptr, "mangle page: main controls hidden");

                int count = 0, unnamed2 = 0;
                std::function<void (juce::Component*)> walk2 = [&] (juce::Component* c)
                {
                    for (auto* ch : c->getChildren())
                    {
                        if (ch->isAccessible() && ch->isVisible() && ch->getWantsKeyboardFocus())
                        {
                            ++count;
                            if (ch->getTitle().isEmpty()) ++unnamed2;
                        }
                        walk2 (ch);
                    }
                };
                walk2 (ed.get());
                CHECK (count >= 18 && unnamed2 == 0, "mangle page: focusable controls named (effect sliders are disabled while their toggle is off): " + juce::String (count) + ", unnamed " + juce::String (unnamed2));

                {
                    auto img2 = ed->createComponentSnapshot (ed->getLocalBounds());
                    juce::File out2 = juce::File::getCurrentWorkingDirectory().getChildFile ("editor_mangle.png");
                    out2.deleteFile();
                    juce::FileOutputStream fos2 (out2);
                    juce::PNGImageFormat png2;
                    png2.writeImageToStream (img2, fos2);
                }
                for (auto name : { "Mangle mix", "Spectral window", "Phase diffuse", "Phase diffuse amount", "Disperse",
                                   "Disperse stages", "Disperse frequency", "Spectral freeze", "Freeze length", "Freeze mix", "Bin scramble",
                                   "Scramble width", "Bin shift", "Bin shift amount", "Frequency blur", "Frequency blur width", "Cepstral timbre",
                                   "Formant shift", "Envelope depth", "Fine structure depth", "Envelope detail", "Spectral smear", "Smear time",
                                   "Spectral gate", "Gate threshold", "Spectral crush", "Crush step", "Spectral mirror" })
                    CHECK (findByTitle (ed.get(), name) != nullptr, juce::String ("mangle page has ") + name);

                for (auto [name, group] : { std::pair { "Phase diffuse", "Phase diffuse" }, { "Phase diffuse amount", "Phase diffuse" },
                                            { "Freeze mix", "Spectral freeze" }, { "Envelope detail", "Cepstral timbre" }, { "Mangle mix", "Mangle" } })
                    CHECK (groupOf (findByTitle (ed.get(), name)) == group, juce::String (name) + " is in the " + group + " group");

                // Toggle on from the page triggers a background render
                auto* shiftToggle = dynamic_cast<juce::Button*> (findByTitle (ed.get(), "Bin shift"));
                CHECK (shiftToggle != nullptr, "bin shift toggle found");
                if (shiftToggle != nullptr)
                {
                    const auto before = e.getUiSample();
                    const int renders = e.getMangleRenderCount();
                    shiftToggle->setToggleState (true, juce::sendNotificationSync);
                    CHECK (std::abs (e.apvts.getRawParameterValue ("shiftOn")->load() - 1.0f) < 0.01f, "toggle sets the parameter");

                    // run the message loop until the debounce and the render have finished
                    const auto t0 = juce::Time::getMillisecondCounter();
                    while (e.getMangleRenderCount() == renders && juce::Time::getMillisecondCounter() - t0 < 5000)
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);

                    CHECK (e.getMangleRenderCount() > renders, "async render finished");
                    CHECK (e.getUiSample() != before, "async render replaced the playing sample");
                    CHECK (! e.isMangleBusy(), "not busy after render");

                    shiftToggle->setToggleState (false, juce::sendNotificationSync);
                    const int renders2 = e.getMangleRenderCount();
                    const auto t1 = juce::Time::getMillisecondCounter();
                    while (e.getMangleRenderCount() == renders2 && juce::Time::getMillisecondCounter() - t1 < 5000)
                        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
                    CHECK (e.getUiSample() == before, "turning the effect off restores the original sample");
                }

                if (auto* mainButton = dynamic_cast<juce::Button*> (mainBtn))
                    mainButton->setToggleState (true, juce::sendNotificationSync);
                CHECK (findByTitle (ed.get(), "Slices") != nullptr && findByTitle (ed.get(), "Phase diffuse") == nullptr,
                       "switching back shows the main page again");
            }

            // A value's text parses back to the same value, so opening and closing a box without typing changes nothing
            for (auto id : { "cepFormant", "shiftHz", "lpEnvCutoff", "pitchEnvStart", "transpose", "highpass", "lowpass" })
            {
                auto* prm = e.apvts.getParameter (id);
                for (float real : { prm->convertFrom0to1 (0.3f), prm->convertFrom0to1 (0.77f) })
                {
                    prm->setValueNotifyingHost (prm->convertTo0to1 (real));
                    const float before = e.apvts.getRawParameterValue (id)->load();
                    const auto text = prm->getText (prm->convertTo0to1 (before), 50);
                    const float parsed = prm->convertFrom0to1 (prm->getValueForText (text));
                    CHECK (std::abs (parsed - before) <= std::abs (before) * 0.02f + 0.06f,
                           juce::String ("text round trip keeps ") + id + ": " + text + " parses to " + juce::String (parsed) + " from " + juce::String (before));
                }
            }

            // Movement page
            if (auto* stabsBtn = dynamic_cast<juce::Button*> (findByTitle (ed.get(), "Movement")))
            {
                stabsBtn->setToggleState (true, juce::sendNotificationSync);
                {
                    auto img3 = ed->createComponentSnapshot (ed->getLocalBounds());
                    juce::File out3 = juce::File::getCurrentWorkingDirectory().getChildFile ("editor_movement.png");
                    out3.deleteFile();
                    juce::FileOutputStream fos3 (out3);
                    juce::PNGImageFormat png3;
                    png3.writeImageToStream (img3, fos3);
                }
                CHECK (findByTitle (ed.get(), "Slices") == nullptr && findByTitle (ed.get(), "Phase diffuse") == nullptr, "movement page hides the other pages");
                for (auto [name, group] : { std::pair { "Pitch envelope", "Pitch envelope" }, { "Pitch envelope start", "Pitch envelope" },
                                            { "Pitch envelope decay", "Pitch envelope" }, { "Lowpass envelope", "Lowpass envelope" },
                                            { "Lowpass envelope direction", "Lowpass envelope" }, { "Lowpass envelope cutoff", "Lowpass envelope" },
                                            { "Lowpass envelope decay", "Lowpass envelope" } })
                    CHECK (groupOf (findByTitle (ed.get(), name)) == group, juce::String ("movement page has ") + name + " in the " + group + " group");
                if (auto* lpToggle = dynamic_cast<juce::Button*> (findByTitle (ed.get(), "Lowpass envelope")))
                {
                    lpToggle->setToggleState (true, juce::sendNotificationSync);
                    CHECK (e.apvts.getRawParameterValue ("lpEnv")->load() > 0.5f, "movement page: lowpass envelope toggle sets the parameter");
                    lpToggle->setToggleState (false, juce::sendNotificationSync);
                }
                if (auto* mainButton2 = dynamic_cast<juce::Button*> (mainBtn))
                    mainButton2->setToggleState (true, juce::sendNotificationSync);
                CHECK (findByTitle (ed.get(), "Pitch envelope") == nullptr && findByTitle (ed.get(), "Slices") != nullptr,
                       "pitch envelope is no longer on the main page");
            }
            CHECK (findByTitle (ed.get(), "Movement") != nullptr, "movement page button exists");

            // Random page
            if (auto* randomBtn = dynamic_cast<juce::Button*> (findByTitle (ed.get(), "Random")))
            {
                randomBtn->setToggleState (true, juce::sendNotificationSync);
                {
                    auto img4 = ed->createComponentSnapshot (ed->getLocalBounds());
                    juce::File out4 = juce::File::getCurrentWorkingDirectory().getChildFile ("editor_random.png");
                    out4.deleteFile();
                    juce::FileOutputStream fos4 (out4);
                    juce::PNGImageFormat png4;
                    png4.writeImageToStream (img4, fos4);
                }
                for (auto [name, group] : { std::pair { "Shuffle slices", "Slice randomizer" }, { "New shuffle", "Slice randomizer" },
                                            { "Random slice chance", "Slice randomizer" }, { "Random effects", "Effect randomizer" },
                                            { "New random effects", "Effect randomizer" }, { "Effects per slice", "Effect randomizer" },
                                            { "Slices with effects", "Effect randomizer" },
                                            { "Setting variation", "Effect randomizer" }, { "Include Phase diffuse", "Included effects" },
                                            { "Include Spectral mirror", "Included effects" }, { "Random sends", "Send randomizer" },
                                            { "New random sends", "Send randomizer" }, { "Delay chance", "Send randomizer" },
                                            { "Reverb chance", "Send randomizer" } })
                    CHECK (groupOf (findByTitle (ed.get(), name)) == group, juce::String ("random page has ") + name + " in the " + group + " group");
                if (auto* mainButton3 = dynamic_cast<juce::Button*> (mainBtn))
                    mainButton3->setToggleState (true, juce::sendNotificationSync);
            }
            CHECK (findByTitle (ed.get(), "Random") != nullptr, "random page button exists");

            // Sequencer page and its step editor
            if (auto* seqBtn = dynamic_cast<juce::Button*> (findByTitle (ed.get(), "Sequencer")))
            {
                seqBtn->setToggleState (true, juce::sendNotificationSync);
                {
                    auto img5 = ed->createComponentSnapshot (ed->getLocalBounds());
                    juce::File out5 = juce::File::getCurrentWorkingDirectory().getChildFile ("editor_sequencer.png");
                    out5.deleteFile();
                    juce::FileOutputStream fos5 (out5);
                    juce::PNGImageFormat png5;
                    png5.writeImageToStream (img5, fos5);
                }
                for (auto [name, group] : { std::pair { "Steps", "Sequencer" }, { "Step length", "Sequencer" }, { "Swing", "Sequencer" },
                                            { "New pattern", "Pattern generator" },
                                            { "Variety", "Pattern generator" }, { "Rests", "Pattern generator" }, { "Repeats", "Pattern generator" },
                                            { "Accents", "Pattern generator" }, { "Sequencer", "Pages" } })
                    CHECK (groupOf (findByTitle (ed.get(), name)) == group, juce::String ("sequencer page has ") + name + " in the " + group + " group");

                // The step editor is a group of its own, between the Sequencer and Pattern generator groups.
                // Every key speaks: what changed first, then where. Off screen it keeps the text without speaking.
                if (auto* steps = dynamic_cast<StepEditor*> (findByTitle (ed.get(), "Step editor")))
                {
                    setParam (e, "seqSteps", 16);
                    for (int i = 0; i < maxPatternSteps; ++i)
                        e.setPatternStep (i, { 1, 100, 1 });

                    auto press = [&] (int code, juce::ModifierKeys mods = {}) { return steps->keyPressed (juce::KeyPress (code, mods, 0)) ? steps->getLastAnnouncement() : juce::String ("passed on"); };
                    const auto shift = juce::ModifierKeys::shiftModifier;
                    using KP = juce::KeyPress;

                    for (auto [said, expected] : {
                             std::pair { press (KP::rightKey), juce::String ("Step 2 of 16, slice 2, velocity 100%") },
                             { press (KP::leftKey), "Step 1 of 16, slice 2, velocity 100%" },
                             { press (KP::leftKey), "Step 1 of 16, slice 2, velocity 100%" },
                             { press (KP::endKey), "Step 16 of 16, slice 2, velocity 100%" },
                             { press (KP::homeKey), "Step 1 of 16, slice 2, velocity 100%" },
                             { press (KP::upKey), "Slice 3, step 1" },
                             { press (KP::downKey), "Slice 2, step 1" },
                             { press (KP::pageDownKey), "Velocity 90%, step 1" },
                             { press (KP::pageUpKey, shift), "Velocity 91%, step 1" },
                             { press ('r'), "2 hits, step 1" },
                             { press ('r', shift), "1 hit, step 1" },
                             { press (KP::rightKey), "Step 2 of 16, slice 2, velocity 100%" },
                             { press (KP::deleteKey), "Rest, step 2" },
                             { press (KP::pageUpKey), "Rest, step 2" },
                             { press ('r'), "Rest, step 2" },
                             { press (KP::downKey), "Rest, step 2" },
                             { press (KP::upKey), "Slice 1, step 2" },
                             { press (KP::downKey), "Rest, step 2" },
                             { press (KP::backspaceKey), "Rest, step 2" },
                             { press (KP::homeKey), "Step 1 of 16, slice 2, velocity 91%" },
                             { press (',' ), "passed on" },
                             { press ('.'), "passed on" },
                             { press (KP::spaceKey), "passed on" },
                             { press ('1', juce::ModifierKeys::altModifier), "passed on" } })
                        CHECK (said == expected, "step editor says \"" + said + "\", expected \"" + expected + "\"");

                    CHECK (e.getPatternStep (0) == PatternStep ({ 1, 91, 1 }) && e.getPatternStep (1).isRest(), "step editor keys edit the pattern");
                    CHECK (steps->statusText() == "Step 1 of 16, slice 2, velocity 91%", "step editor status is its description: " + steps->statusText());
                }

                // Comma and period move between the groups; from the page buttons, comma wraps to the last group
                auto* qe = dynamic_cast<QuickchopEditor*> (ed.get());
                CHECK (qe->groupJumpTarget (findByTitle (ed.get(), "Steps"), 1) == findByTitle (ed.get(), "Step editor"), "period moves to the next group");
                CHECK (qe->groupJumpTarget (findByTitle (ed.get(), "Step editor"), -1) == findByTitle (ed.get(), "Sequencer", true), "comma moves to the previous group");
                CHECK (qe->groupJumpTarget (findByTitle (ed.get(), "Accents"), 1) == findByTitle (ed.get(), "Sequencer"), "period wraps to the page buttons, on the current page's button");
                CHECK (qe->groupJumpTarget (findByTitle (ed.get(), "Main"), -1) == findByTitle (ed.get(), "New pattern"), "comma wraps to the last group");
                CHECK (qe->groupJumpTarget (findByTitle (ed.get(), "Main"), 1) == findByTitle (ed.get(), "Load sample"), "period moves from the pages to the sample group");

                // Option 1 to 7 open the pages in the order of their buttons
                CHECK (qe->keyPressed (juce::KeyPress ('4', juce::ModifierKeys::altModifier, 0)) && e.lastEditorPage.load() == 1, "Option 4 opens the mangle page");
                CHECK (qe->keyPressed (juce::KeyPress ('3', juce::ModifierKeys::altModifier, 0)) && e.lastEditorPage.load() == 2, "Option 3 opens the movement page");
                CHECK (qe->keyPressed (juce::KeyPress ('2', juce::ModifierKeys::altModifier, 0)) && e.lastEditorPage.load() == 6, "Option 2 opens the loop page");
                for (auto [name, group] : { std::pair { "Loop chop", "Loop" }, { "Crossfade", "Loop" }, { "Split channels", "Loop" },
                                            { "Link channels", "Loop" } })
                    CHECK (groupOf (findByTitle (ed.get(), name)) == group, juce::String ("loop page has ") + name + " in the " + group + " group");
                bool rightGroup = false;
                for (auto* c : ed->getChildren())
                    rightGroup = rightGroup || (c->isVisible() && c->getTitle() == "Right channel");
                CHECK (rightGroup, "loop page has the Right channel group");
                CHECK (qe->keyPressed (juce::KeyPress ('1', juce::ModifierKeys::altModifier, 0)) && e.lastEditorPage.load() == 0, "Option 1 opens the main page");
                CHECK (qe->keyPressed (juce::KeyPress ('7', juce::ModifierKeys::altModifier, 0)) && e.lastEditorPage.load() == 5, "Option 7 opens the effects page");
                {
                    auto img6 = ed->createComponentSnapshot (ed->getLocalBounds());
                    juce::File out6 = juce::File::getCurrentWorkingDirectory().getChildFile ("editor_effects.png");
                    out6.deleteFile();
                    juce::FileOutputStream fos6 (out6);
                    juce::PNGImageFormat png6;
                    png6.writeImageToStream (img6, fos6);
                }
                for (auto [name, group] : { std::pair { "Delay", "Delay" }, { "Time", "Delay" }, { "Feedback", "Delay" }, { "Filter", "Delay" },
                                            { "Ping pong", "Delay" }, { "Reverb", "Reverb" }, { "Low cut", "Reverb" }, { "High cut", "Reverb" },
                                            { "Slope", "Reverb" }, { "OTT", "OTT" }, { "Volume", "Output" }, { "Lowpass", "Output" } })
                    CHECK (groupOf (findByTitle (ed.get(), name)) == group, juce::String ("effects page has ") + name + " in the " + group + " group");
                for (auto name : { "Volume", "Highpass", "Lowpass", "Low cut", "High cut" })
                {
                    auto* box = valueBoxOf (findByTitle (ed.get(), name));
                    CHECK (box != nullptr && ! box->getWantsKeyboardFocus() && box->getText().isNotEmpty(),
                           juce::String (name) + ": value shows in the slider's own box");
                }
                CHECK (! qe->keyPressed (juce::KeyPress ('8', juce::ModifierKeys::altModifier, 0)), "Option 8 passes on");
            }
            CHECK (findByTitle (ed.get(), "Sequencer") != nullptr, "sequencer page button exists");

            // The page is remembered when the window is closed and reopened, and in saved state
            if (mangleBtn != nullptr)
            {
                mangleBtn->setToggleState (true, juce::sendNotificationSync);
                juce::MemoryBlock st;
                e.getStateInformation (st);
                ed.reset();
                ed.reset (e.createEditorAndMakeActive());
                CHECK (findByTitle (ed.get(), "Phase diffuse") != nullptr && findByTitle (ed.get(), "Slices") == nullptr,
                       "reopened editor opens on the mangle page");
                QuickchopProcessor other;
                other.setStateInformation (st.getData(), (int) st.getSize());
                CHECK (other.lastEditorPage.load() == 1, "page is saved in the project state");
                if (auto* mb = dynamic_cast<juce::Button*> (findByTitle (ed.get(), "Main")))
                    mb->setToggleState (true, juce::sendNotificationSync);
                ed.reset();
                ed.reset (e.createEditorAndMakeActive());
                CHECK (findByTitle (ed.get(), "Slices") != nullptr, "reopened editor opens on the main page after switching back");
            }
        }
    }

    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << std::endl;
    return failures;
}
