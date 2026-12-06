// The export. The plugin's own engine plays the slices or the pattern offline, in a copy of the plugin
// with the same settings, sample and send seed, so the result sounds as the plugin does.

#include "PluginProcessor.h"
#include "FileClipboard.h"

namespace
{
    // The transport the copy sees: the export's tempo, stopped, so its own sequencer stays quiet.
    struct ExportPlayHead : public juce::AudioPlayHead
    {
        double bpm = 120.0;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            info.setIsPlaying (false);
            return info;
        }
    };

    constexpr int renderBlock = 512;
    constexpr float silence = 1.0e-5f;     // -100 dB
    constexpr int ticksPerBeat = 960;
    constexpr int maxPreRollPasses = 16;
}

double QuickchopProcessor::sliceSeconds (const SliceLayout& layout, const SampleData& sample, int slice) const
{
    juce::int64 start = 0, end = 0;
    sliceBounds (layout, sample.numSamples(), slice, start, end);
    return (double) (end - start) / sample.sampleRate / std::pow (2.0, (double) transposeParam->load() / 12.0);
}

std::vector<QuickchopProcessor::ExportNote> QuickchopProcessor::exportNotes (ExportSource source, double& lengthBeats) const
{
    std::vector<ExportNote> notes;
    lengthBeats = 0.0;
    const auto sample = getUiSample();

    if (sample == nullptr)
        return notes;

    const auto layout = currentLayout (*sample);

    if (source == ExportSource::slices)
    {
        // Each slice plays for its own length, one after the other.
        const double beatsPerSecond = projectBpm() / 60.0;

        for (int i = 0; i < layout.count; ++i)
        {
            const double beats = sliceSeconds (layout, *sample, i) * beatsPerSecond;
            notes.push_back ({ lengthBeats, lengthBeats + beats, i, 1.0f });
            lengthBeats += beats;
        }

        return notes;
    }

    // One pass of the pattern, as the sequencer plays it. Hits are cut at the end of the pass.
    const auto clock = patternClock();
    lengthBeats = clock.steps * clock.stepBeats;

    clock.forEachHit (0, lengthBeats, [this] (int index) { return getPatternStep (index); },
                      [&] (juce::int64, int, int, const PatternStep& step, double on, double off)
    {
        if (on < lengthBeats)
            notes.push_back ({ on, juce::jmin (off, lengthBeats), step.slice % layout.count, (float) step.velocity * 0.01f });
    });

    return notes;
}

QuickchopProcessor::ExportAudio QuickchopProcessor::renderExportAudio (ExportSource source, bool tails)
{
    ExportAudio result;
    result.sampleRate = currentSampleRate;
    double lengthBeats = 0.0;
    const auto notes = exportNotes (source, lengthBeats);
    const auto sample = getUiSample();

    if (sample == nullptr || lengthBeats <= 0.0)
        return result;

    // The copy plays notes with the sequencer, the shuffle and random slices off, and the first slice on
    // note 0, so note n plays slice n and every slice has a key.
    ExportPlayHead head;
    head.bpm = projectBpm();
    QuickchopProcessor copy;
    copy.apvts.replaceState (apvts.copyState());

    for (auto [id, value] : { std::pair { "seqOn", 0.0f }, { "shuffleOn", 0.0f }, { "randomSliceChance", 0.0f }, { "rootNote", 0.0f } })
    {
        auto* param = copy.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    copy.sendSeed = sendSeed.load();
    copy.installSample (sample);
    copy.setPlayHead (&head);
    copy.prepareToPlay (result.sampleRate, renderBlock);

    // How long a note can sound after its note off: the release, or in One shot mode the rest of its slice.
    const double samplesPerBeat = 60.0 / head.bpm * result.sampleRate;
    double ringSeconds = releaseParam->load() * 0.001;

    if (playModeParam->load() < 0.5f && loopParam->load() < 0.5f)
    {
        const auto layout = currentLayout (*sample);

        for (const auto& n : notes)
            ringSeconds = juce::jmax (ringSeconds, sliceSeconds (layout, *sample, n.slice) - (n.off - n.on) * samplesPerBeat / result.sampleRate);
    }

    // Without tails, passes before the kept one play the tails that wrap into its start.
    const int passLength = juce::jmax (1, juce::roundToInt (lengthBeats * samplesPerBeat));
    const double tailSeconds = GlobalEffects::tailSeconds (effectSettings()) + ringSeconds;
    const int preRoll = tails ? 0 : juce::jmin (maxPreRollPasses, (int) std::ceil (tailSeconds * result.sampleRate / passLength));
    const auto keepFrom = (juce::int64) preRoll * passLength;
    const int keepLength = tails ? passLength + (int) std::ceil (tailSeconds * result.sampleRate) : passLength;

    struct Event
    {
        juce::int64 sample;
        bool on;
        int note;
        float velocity;
    };

    std::vector<Event> events;
    events.reserve ((size_t) (preRoll + 1) * notes.size() * 2);

    for (int pass = 0; pass <= preRoll; ++pass)
        for (const auto& n : notes)
        {
            const auto offset = (juce::int64) pass * passLength;
            events.push_back ({ offset + juce::roundToInt (n.on * samplesPerBeat), true, n.slice, n.velocity });
            events.push_back ({ offset + juce::roundToInt (n.off * samplesPerBeat), false, n.slice, 0.0f });
        }

    // At the same sample a note off comes first, so a slice that follows itself starts again.
    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b)
    {
        return a.sample != b.sample ? a.sample < b.sample : (! a.on && b.on);
    });

    result.buffer.setSize (2, keepLength);
    result.buffer.clear();
    juce::AudioBuffer<float> block (2, renderBlock);
    juce::MidiBuffer midi;
    size_t next = 0;
    int lastSound = -1;
    const auto end = keepFrom + keepLength;

    for (juce::int64 pos = 0; pos < end;)
    {
        const int num = (int) juce::jmin ((juce::int64) renderBlock, end - pos);
        midi.clear();

        for (; next < events.size() && events[next].sample < pos + num; ++next)
        {
            const auto& e = events[next];
            midi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.note, e.velocity) : juce::MidiMessage::noteOff (1, e.note),
                           (int) (e.sample - pos));
        }

        block.setSize (2, num, false, false, true);
        copy.processBlock (block, midi);

        if (pos + num > keepFrom)
        {
            const int from = (int) juce::jmax ((juce::int64) 0, keepFrom - pos);
            const auto to = (int) (pos + from - keepFrom);

            for (int ch = 0; ch < 2; ++ch)
                result.buffer.copyFrom (ch, to, block, ch, from, num - from);

            for (int i = from; i < num; ++i)
                if (std::abs (block.getSample (0, i)) > silence || std::abs (block.getSample (1, i)) > silence)
                    lastSound = to + i - from;
        }

        pos += num;
    }

    // Tails end where the sound does.
    if (tails)
        result.buffer.setSize (2, juce::jmax (passLength, lastSound + 1), true);

    return result;
}

juce::MidiFile QuickchopProcessor::exportMidi (ExportSource source) const
{
    double lengthBeats = 0.0;
    const auto notes = exportNotes (source, lengthBeats);
    const auto sample = getUiSample();
    const int count = sample != nullptr ? currentLayout (*sample).count : 0;
    const int root = juce::roundToInt (rootParam->load());
    const bool shuffle = shuffleParam->load() > 0.5f;

    // The key that plays each slice: the next note up from First slice note, or with Shuffle slices on,
    // the key the shuffle gives that slice. Slices past note 127 have none.
    std::vector<int> keyOf ((size_t) count, -1);

    for (int key = 0; key < count && root + key <= 127; ++key)
        keyOf[(size_t) (shuffle ? shuffledSlice (shuffleSeed.load(), key, count) : key)] = root + key;

    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / projectBpm())), 0.0);
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);

    for (const auto& n : notes)
    {
        const int key = keyOf[(size_t) n.slice];

        if (key < 0)
            continue;

        track.addEvent (juce::MidiMessage::noteOn (1, key, n.velocity), n.on * ticksPerBeat);
        track.addEvent (juce::MidiMessage::noteOff (1, key), n.off * ticksPerBeat);
    }

    // The end of the track sets the item's length, so a pattern that ends with rests keeps them.
    track.addEvent (juce::MidiMessage::endOfTrack(), lengthBeats * ticksPerBeat);

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticksPerBeat);
    file.addTrack (track);
    return file;
}

QuickchopProcessor::ExportFile QuickchopProcessor::writeExport (ExportSource source, bool asMidi, const juce::File& folder)
{
    ExportFile result;
    const auto sample = getUiSample();

    if (sample == nullptr)
    {
        result.error = "No sample loaded.";
        return result;
    }

    if (! folder.createDirectory())
    {
        result.error = "Could not create the folder " + folder.getFullPathName() + ".";
        return result;
    }

    // A new file each time, so items already pasted into a project never change.
    const auto name = sample->file.getFileNameWithoutExtension() + (source == ExportSource::slices ? " slices" : " pattern");
    const juce::String extension = asMidi ? ".mid" : ".wav";
    result.file = folder.getChildFile (name + extension);

    for (int n = 2; result.file.exists(); ++n)
        result.file = folder.getChildFile (name + " " + juce::String (n) + extension);
    auto fileStream = std::make_unique<juce::FileOutputStream> (result.file);
    bool written = fileStream->openedOk();
    std::unique_ptr<juce::OutputStream> out = std::move (fileStream);

    if (written && asMidi)
    {
        const auto midi = exportMidi (source);
        written = midi.writeTo (*out, 0);
        int notes = 0;

        for (const auto* e : *midi.getTrack (0))
            notes += e->message.isNoteOn() ? 1 : 0;

        result.length = juce::String (notes) + (notes == 1 ? " note" : " notes");
    }
    else if (written)
    {
        const auto audio = renderExportAudio (source, exportTailsOn());
        const auto options = juce::AudioFormatWriterOptions{}
                                 .withSampleRate (audio.sampleRate)
                                 .withNumChannels (2)
                                 .withBitsPerSample (32)
                                 .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);

        // The writer takes the stream and closes it when it goes.
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (out, options);
        written = writer != nullptr && writer->writeFromAudioSampleBuffer (audio.buffer, 0, audio.buffer.getNumSamples());

        result.length = juce::String ((double) audio.buffer.getNumSamples() / audio.sampleRate, 2) + " seconds";
    }

    out.reset();   // closes the file before anything reads it

    if (! written)
    {
        result.file.deleteFile();
        result.error = "Could not write " + result.file.getFullPathName() + ".";
        result.file = juce::File();
    }

    return result;
}

juce::String QuickchopProcessor::exportToClipboard (ExportSource source, bool asMidi)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Quickchop");
    const auto result = writeExport (source, asMidi, folder);

    if (result.error.isNotEmpty())
        return result.error;

    if (! copyFileToClipboard (result.file))
        return "Could not copy " + result.file.getFileName() + " to the clipboard.";

    return juce::String ("Copied ") + (source == ExportSource::slices ? "slices" : "pattern")
         + (asMidi ? " as MIDI, " : " as audio, ") + result.length + ".";
}
