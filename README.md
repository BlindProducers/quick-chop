# Quickchop

Quickchop is a sample slicer instrument for macOS and Windows, available as a VST3 plugin, an Audio Unit (macOS only) and a standalone application. It divides a sample into slices and maps each slice to a MIDI note. All controls are accessible from the keyboard and with screen readers.

Made by [Veljko Szabo](https://github.com/veljkoszb) in collaboration with Blind Producers.

## Overview

The plugin is divided into pages:

- **Main**: slicing, playback, amp envelope and time stretch.
- **Loop**: looping within each slice, with optional independent settings per channel.
- **Movement**: per-note pitch and lowpass envelopes.
- **Mangle**: eleven spectral effects, rendered offline into the sample.
- **Random**: slice shuffling, per-slice random effects and random effect sends.
- **Sequencer**: step sequencer of up to 32 steps with a pattern generator.
- **Effects**: delay, reverb, multiband compression, output filters and volume.

The Pages group at the top of the window selects the page. The Sample group below it is shown on every page. The open page is saved with the project.

Control names in this document are the names shown in the window. Host parameter names are longer, for example Delay amount for the Delay group's Amount.

Supported formats are WAV, AIFF, FLAC, OGG and MP3, and on macOS any format Core Audio reads, such as M4A. The project stores the path to the sample file.

## Installation

The [Releases](https://github.com/BlindProducers/quick-chop/releases) page has an installer for each system:

- **macOS** (Apple silicon, macOS 11 or later): `Quickchop-<version>-macOS.pkg` installs the VST3 and Audio Unit plugins in `/Library/Audio/Plug-Ins` and the standalone application in `/Applications`.
- **Windows** (64-bit, Windows 10 or later): `Quickchop-<version>-Windows.exe` installs `Quickchop.vst3` in `C:\Program Files\Common Files\VST3` and the standalone application in `C:\Program Files\Blind Producers\Quickchop`.

The installers are not signed. macOS blocks the package on first open until it is allowed under System Settings > Privacy & Security. On Windows, SmartScreen may require More info, then Run anyway.

## Slicing

Grid mode selects how the sample is divided:

- **Tempo sync** (default): each slice is one Chop length at the current tempo. The number of slices follows from the sample length, up to 128. The last slice may be shorter.
- **Equal slices**: the sample is divided into the number of equal slices set by Slices.

Slice 1 is mapped to First slice note (default C2, MIDI note 36), and each following slice to the next note up. Note names follow the REAPER convention, with middle C (MIDI note 60) as C4.

In Tempo sync mode the tempo sets the slice points only; the sample plays at its original speed. With Follow project tempo on, the grid uses the host tempo, so slices align with the beat only when the sample's tempo matches the project tempo. For a sample at a different tempo, either turn Follow project tempo off and set Chop at this tempo to the sample's tempo, or set Stretch Mode to Tempo to stretch the sample to the project tempo. Slice points are computed at note on, so a tempo change applies from the next note.

## Sample group

- **Load sample**: opens a file dialog.
- **Load sample from clipboard**: loads the audio file whose path is on the clipboard. Accepts plain and quoted paths, `file://` URLs and paths starting with `~`. If the clipboard holds no valid path, the current sample is kept and the reason is announced.
- **Previous sample in folder**, **Next sample in folder**: load the previous or next audio file in the current sample's folder, wrapping at either end.
- **Export**: opens the [export](#export) menu.
- **Sample information** (Main page only): a summary of the loaded sample and its slice-to-note mapping, also announced when a sample loads.

## Main page

### Slicing

- **Grid mode**: Tempo sync (default) or Equal slices.
- **Slices**: 1 to 128 (default 16). Equal slices mode only.
- **Chop length**: 1/1, 1/2, 1/4, 1/8, 1/16 (default) or 1/32; 1/4, 1/8 or 1/16 triplet; 1/8 or 1/16 dotted. Tempo sync mode only.
- **Follow project tempo**: on by default. Tempo sync mode only. When off, the grid uses Chop at this tempo.
- **Chop at this tempo**: 20 to 300 BPM (default 120). Tempo sync mode only. The grid tempo when Follow project tempo is off or the host reports no tempo.
- **First slice note**: MIDI note 0 to 127 (default C2). Accepts a note name or a number.

### Playback

- **Playback mode**: Gate (default) plays while the key is held; One shot plays the whole slice.
- **Voice mode**: Polyphonic (default) or Monophonic. In Monophonic mode a new note cuts the previous one.
- **Transpose**: -24 to +24 semitones in steps of 0.01 (default 0). Pitch shift by resampling, so playback speed changes with pitch. Slice points are unaffected. Applies from the next note. For pitch shifting at constant speed, use Stretch Pitch.
- **Velocity sensitivity**: 0 to 100 percent (default 50). At 0, velocity has no effect on level.

### Amp envelope

- **Attack**: 0 to 500 ms (default 0). A minimal fade-in is always applied to prevent clicks.
- **Decay**: 1 to 5000 ms (default 200).
- **Sustain**: 0 to 100 percent (default 100). At 0, the note ends when the decay completes.
- **Release**: 1 to 2000 ms (default 20). Applied at note off in Gate mode and at the end of each slice.

### Stretch

Time-stretches the whole sample at constant pitch before slicing, using Signalsmith Stretch. The slice grid follows the new length. The stretch is rendered in the background shortly after a change, before the Mangle effects. In Tempo mode it is rendered again when the project tempo changes.

- **Mode**: Off (default), Tempo or Fixed. Tempo stretches from Sample tempo to the project tempo, or to Chop at this tempo when Follow project tempo is off or the host reports no tempo. Fixed stretches to Length. The stretch factor is limited to 0.25 to 4.
- **Sample tempo**: 20 to 300 BPM (default 120). Tempo mode only.
- **Length**: 25 to 400 percent of the original length (default 100). Fixed mode only.
- **Pitch**: -24 to +24 semitones (default 0). Pitch shift at constant length, available in every mode and rendered into the sample.

## Loop page

With Loop chop on, a note plays from the start of its slice to the loop end, then repeats the loop while the key is held. Key release fades the note out, in One shot mode as well. Loop chop is read at note on; the other loop settings also apply to notes already playing, so they can be automated.

### Loop

- **Loop chop**: off by default. The other loop settings are disabled while it is off.
- **Mode**: Forward (default), Reverse, Ping pong or Shrink. Forward jumps from the loop end to the loop start. Reverse plays the loop backwards once the loop end is reached, jumping from the loop start to the loop end. Ping pong alternates direction at each end. Shrink plays forwards, with each repeat 75 percent of the length of the previous one, down to 5 ms.
- **Start**: 0 to 100 percent of the slice (default 0).
- **End**: 0 to 100 percent of the slice (default 100). Start and End may be in either order. The minimum loop length is 1 ms.
- **Crossfade**: 0 to 50 percent of the loop length (default 0). Crossfades the loop end into the loop start at each jump. Disabled in Ping pong mode.
- **Shift**: -100 to +100 percent of the slice (default 0). Offsets Start and End together, keeping the loop length, within the slice boundaries.
- **Split channels**: off by default. When on, the left channel uses the Loop group and the right channel the Right channel group, each reading the corresponding channel of the sample. A mono sample feeds both.
- **Link channels**: on by default. Requires Split channels. When on, the right channel uses the Loop group's Start, End, Crossfade and Shift, with its own Mode.

### Right channel

Mode, Start, End, Crossfade and Shift for the right channel. Enabled with Split channels on; with Link channels on, only Mode is enabled.

## Movement page

Two envelopes triggered at each note on, one for pitch and one for a lowpass filter. Loop repeats do not retrigger them.

### Pitch envelope

- **Pitch envelope**: off by default. Each note starts at the offset set by Pitch envelope start and returns to its normal pitch.
- **Pitch envelope start**: -24 to +24 semitones (default +12), added to Transpose.
- **Pitch envelope decay**: 5 to 2000 ms (default 46). Time to reach within 1 percent of the normal pitch.

### Lowpass envelope

- **Lowpass envelope**: off by default. A resonant 12 dB per octave lowpass filter on each note, swept by the envelope.
- **Lowpass envelope direction**: High to low (default) sweeps from fully open down to the cutoff and holds there. Low to high sweeps from the cutoff to fully open.
- **Lowpass envelope cutoff**: 40 Hz to 8 kHz (default 300 Hz). The lower end of the sweep. Applies from the next note.
- **Lowpass envelope decay**: 10 to 5000 ms (default 184). Time to reach within 1 percent of the end of the sweep.

## Mangle page

Spectral effects rendered offline into a copy of the sample, using a short-time Fourier transform with square-root Hann windows at 75 percent overlap. A render starts in the background a fraction of a second after the last change. Until it completes, notes play the previous render and the Mangle group's first item reads "Rendering…". No processing runs during playback, so the effects add no latency. The sample length is preserved, so the slice grid does not change, and the original sample is retained.

Each effect has its own group, starting with an on/off toggle named after the effect (off by default). Processing order is Disperse, Spectral mirror, Bin shift, Bin scramble, Frequency blur, Cepstral timbre, Phase diffuse, Spectral freeze, Spectral smear, Spectral gate and Spectral crush. Disperse runs in the time domain, before the transform. The output is loudness-matched to the original.

### Mangle

- **Mangle mix**: 0 to 100 percent (default 100). Balance between the original and the processed sample.
- **Spectral window**: FFT size for all effects, 512 to 32768 samples (default 2048). Larger sizes trade time resolution for frequency resolution.

### Phase diffuse

Adds a random offset to the phase of each bin.

- **Phase diffuse amount**: 0 to 100 percent (default 100). Range of the offset, up to ±180 degrees at 100 percent.

### Disperse

A cascade of identical second-order allpass filters (Q 0.707), which delays frequencies near the allpass frequency more than others.

- **Disperse stages**: 1 to 128 (default 24). Number of allpass filters.
- **Disperse frequency**: 50 to 8000 Hz (default 800). The allpass frequency.

### Spectral freeze

Captures the magnitude and phase of one frame and holds them for the freeze length, advancing each bin's phase at its centre frequency, then captures the next frame.

- **Freeze length**: 20 to 2000 ms (default 250). Hold time per captured frame.
- **Freeze mix**: 0 to 100 percent (default 100). Blend of held and current magnitudes. Above 50 percent, the held phase is used.

### Bin scramble

Swaps each bin with a random bin up to Scramble width away, in a fixed permutation shared by all channels. The DC and Nyquist bins are not moved.

- **Scramble width**: 1 to 256 bins (default 16), specified at a 2048-sample window and scaled with Spectral window.

### Bin shift

Shifts every bin by a fixed frequency offset, rounded to the nearest bin. As a linear shift, it does not preserve harmonic ratios. Bins shifted out of range are discarded.

- **Bin shift amount**: -4000 to +4000 Hz (default 200).

### Frequency blur

Replaces each bin's power with the mean power of a band centred on it, with a bandwidth proportional to frequency. Bins that gain level from their neighbours receive randomised phase; the original peak keeps its phase.

- **Frequency blur width**: 0.05 to 12 semitones (default 1), the approximate total bandwidth. Resolution at low frequencies depends on Spectral window.

### Cepstral timbre

Separates each frame's log magnitude spectrum into the spectral envelope and the fine structure by liftering the real cepstrum, and processes them separately. Phases and bin frequencies are unchanged, so the pitch is preserved.

- **Formant shift**: -24 to +24 semitones (default +5). Shifts the spectral envelope along the frequency axis.
- **Envelope depth**: 0 to 200 percent (default 100). Scales the envelope's deviation from its mean log magnitude. At 0 the envelope is flat.
- **Fine structure depth**: 0 to 200 percent (default 100). Scales the fine structure in log magnitude. At 0 it is removed.
- **Envelope detail**: 0.3 to 6 ms (default 1.5). Lifter cutoff quefrency. The lifter is flat up to this value and fades out at twice the value, so pitch periods shorter than about twice the value are treated as part of the envelope.

### Spectral smear

Holds each bin's magnitude when it falls, with an exponential decay from the last value.

- **Smear time**: 20 to 2000 ms (default 300). Decay time constant.

### Spectral gate

Sets every bin below the threshold to zero. The threshold is relative to the loudest bin in the frame.

- **Gate threshold**: -80 to 0 dB (default -30).

### Spectral crush

Quantises each bin's magnitude to steps in decibels.

- **Crush step**: 1 to 24 dB (default 6).

### Spectral mirror

Reverses the order of the bins, mapping 0 Hz to the Nyquist frequency and the Nyquist frequency to 0 Hz. It has only its toggle.

## Random page

Random choices are derived from seeds stored in the project, so playback and renders are reproducible. The New buttons generate a new seed.

### Slice randomizer

- **Shuffle slices**: off by default. Maps the keys to the slices in a random permutation, which is updated when the slice count changes.
- **New shuffle**: generates a new permutation and turns Shuffle slices on.
- **Random slice chance**: 0 to 100 percent (default 0). Probability that a note plays a random slice instead of its mapped slice. The random sequence restarts when playback starts.

### Effect randomizer

- **Random effects**: off by default. Assigns each slice a random set of the included effects in the Mangle render. Effects that are on in the Mangle page apply to every slice. The render runs again when the slice grid changes.
- **New random effects**: generates new assignments and turns Random effects on.
- **Effects per slice**: 1 to 11 (default 2). Number of included effects per slice, limited to the effects that are included and not already on.
- **Slices with effects**: 0 to 100 percent (default 100). Share of slices with random effects and varied settings. The other slices use the Mangle page settings.
- **Setting variation**: 0 to 100 percent (default 50). Per-slice interpolation of each active effect's settings from the Mangle page values towards random values. At 100 percent, any value in a setting's range can occur. Frequencies and times vary on the same scale as their sliders.

### Included effects

One toggle per effect, such as Include Phase diffuse, all on by default. Random effects picks only from the included effects.

### Send randomizer

- **Random sends**: off by default. Routes each slice to the delay, the reverb, both or neither. When off, every slice is sent to both. OTT always processes every slice.
- **New random sends**: generates new routing and turns Random sends on.
- **Delay chance**: 0 to 100 percent (default 50). Share of slices sent to the delay.
- **Reverb chance**: 0 to 100 percent (default 50). Share of slices sent to the reverb. The two chances are independent: changing one does not change which slices are sent to the other effect.

## Sequencer page

Plays a pattern of slices in sync with the host transport, with steps counted from the start of the project. The sequencer triggers slices directly, so First slice note, Shuffle slices and Random slice chance do not apply to it; Playback mode, Voice mode and the envelopes do. In Gate mode each hit ends at the end of its step. Incoming MIDI notes play alongside the pattern.

### Sequencer

- **Sequencer**: off by default. Plays the pattern while the host transport runs.
- **Steps**: 1 to 32 (default 16).
- **Step length**: 1/4, 1/8, 1/8 triplet, 1/16 (default), 1/16 triplet or 1/32.
- **Swing**: 0 to 100 percent (default 0). Delays every second step by up to half a step. About 67 percent corresponds to triplet swing.

### Step editor

Edits the pattern one step at a time; see [Step editor keys](#step-editor-keys). Each step holds a slice number or a rest, a velocity, and 1 to 4 hits spread evenly over the step. Slice numbers above the slice count wrap around.

### Pattern generator

- **New pattern**: generates a pattern from a new seed.
- **Variety**: 0 to 100 percent (default 50). Number of distinct slices in the pattern, from 1 to 8.
- **Rests**: 0 to 100 percent (default 20). Rest probability, lowest on the beat.
- **Repeats**: 0 to 100 percent (default 10). Probability of 2 to 4 hits on a step, weighted towards the ends of phrases.
- **Accents**: 0 to 100 percent (default 50). Velocity reduction of the steps between beats.

The generator selects slices at random from the whole sample and builds three motifs of four 1/16 steps. Motif B shares the first half of A with a different ending, and C starts on a different slice from A. The motifs are arranged in sections such as A A B A or A B A B. Steps 1 to 16 end with a variation; steps 17 to 32 repeat the arrangement and end with a fill.

Changing Variety, Rests, Repeats or Accents regenerates the pattern from the same seed, replacing edits made in the step editor. Each parameter affects only its own aspect of the pattern: raising Rests keeps the existing rests and adds new ones. The pattern and its seed are saved with the project.

## Effects page

Delay, reverb and OTT-style multiband compression on the plugin output, in that order, followed by the Output group. All three effects are off by default. Voices reach the delay and the reverb through sends (see [Send randomizer](#send-randomizer)); the delay output of voices sent to both effects also feeds the reverb. Each effect crossfades when switched on or off, and stops processing once its output has decayed to silence.

### Delay

Tempo-synced stereo delay, using the host tempo, or Chop at this tempo when the host reports none.

- **Delay**: on/off.
- **Amount**: 0 to 100 percent (default 35). Wet level.
- **Time**: 1/16, 1/8 triplet, 1/8, 1/4 triplet, 1/8 dotted (default), 1/4, 1/4 dotted or 1/2, limited to 4 seconds.
- **Feedback**: 0 to 90 percent (default 40).
- **Filter**: on by default. A 350 Hz highpass and a 3.5 kHz lowpass filter in the feedback loop.
- **Ping pong**: off by default. The input enters the left channel in mono, and each repeat alternates sides.

### Reverb

Modulated reverb consisting of a pre-delay, an 8-channel diffuser and a 16-line feedback delay network.

- **Reverb**: on/off.
- **Amount**: 0 to 100 percent (default 30). Wet level.
- **Time**: 0.5 to 20 seconds (default 4). Decay time to -60 dB.
- **Low cut**: highpass filter on the wet signal, 20 Hz to 8 kHz. Off at the minimum (default).
- **High cut**: lowpass filter on the wet signal, 100 Hz to 20 kHz. Off at the maximum (default).
- **Slope**: 12 (default), 24, 36 or 48 dB per octave, for both reverb filters.

### OTT

Three-band compressor with crossovers at 120 Hz and 2.5 kHz. Each band is compressed downwards above one threshold and upwards below another.

- **OTT**: on/off.
- **Amount**: 0 to 100 percent (default 50). Scales each band's gain change in decibels.
- **Time**: 0 to 100 percent (default 50). Compressor speed: four times faster at 0 and four times slower at 100 than at 50.

### Output

- **Volume**: -48 to +12 dB (default 0). Applied last, after the effects and the filters.
- **Highpass**: 20 Hz to 8 kHz. Off at the minimum (default).
- **Lowpass**: 100 Hz to 20 kHz. Off at the maximum (default).
- **Slope**: 12 (default), 24, 36 or 48 dB per octave, for both output filters.

The output and reverb filters are Butterworth cascades of up to four 2-pole state-variable filters, with smoothed cutoff changes. Their typed values accept Hz, kHz or Off.

## Export

The Export button in the Sample group opens a menu that renders audio or MIDI to a file and places the file on the system clipboard, as a file manager's copy command does.

- **Copy slices as audio**: every slice once, in order, at full length.
- **Copy pattern as audio**: one pass of the sequencer pattern, whether or not Sequencer is on.
- **Copy slices as MIDI**: one note per slice, in order, each the length of its slice, at full velocity.
- **Copy pattern as MIDI**: one note per pattern hit, at its step's velocity, one pass long.
- **Render tails**: shown as "Render tails: off" (default) or "Render tails: on"; selecting it toggles the setting. When off, audio exports are exactly the length of the slices or of one pattern pass, and any signal past the end, such as delay, reverb and release, is wrapped to the start so the file loops without a cut. When on, the export continues until the output decays to silence.

Audio is rendered by Quickchop's engine with all settings applied except Random slice chance, including the Mangle and Effects pages and Volume, as a 32-bit float stereo WAV file at the project sample rate.

MIDI notes use the keys mapped to the slices, so they follow First slice note and Shuffle slices. Slices with no key below MIDI note 128 are omitted. When the MIDI plays back through Quickchop, Random slice chance applies, and with Sequencer on the pattern also plays.

Both formats use the host tempo, or Chop at this tempo when the host reports none. MIDI files include the tempo. Files are written to a Quickchop folder in the user's Music folder, named after the sample, for example "Loop pattern.wav". A number is appended when a name is taken, so earlier exports are never overwritten. A completed export is announced with its type and length, for example "Copied pattern as audio, 2.00 seconds."

## Keyboard

- Tab and Shift Tab move through all controls, wrapping at either end.
- Comma and Period move to the first control of the previous or next group, wrapping at either end. In the Pages group they move to the open page's button.
- Option 1 to 7 (Alt on Windows) open the Main, Loop, Movement, Mangle, Random, Sequencer and Effects pages and focus the page's first control.
- Shift F10, right click or Control click opens a control's context menu. In VST3 hosts that provide parameter menus, such as REAPER, the menu lists the host's items followed by Reset to default; otherwise it holds only Reset to default. Sliders also expose the menu as the VoiceOver Show menu action. Right click does not change slider values.

### Sliders

- Up and Right increase the value by one step; Down and Left decrease it. With Shift, the arrow keys move a tenth of a step, except on integer parameters.
- Page Up and Page Down move a larger step.
- Home and End set the minimum and maximum.
- Backspace and Delete reset the default.
- Return opens the value field. Return confirms the typed value and Escape cancels it. The value field is not a separate Tab stop.
- VoiceOver increment and decrement move one step.

| Slider | Arrow step | Page step |
| --- | --- | --- |
| Slices, Disperse stages, Scramble width | 1 | 8 |
| First slice note | 1 | 12 |
| Transpose, Pitch envelope start, Stretch Pitch | 1 semitone | 12 semitones |
| Chop at this tempo, Sample tempo | 1 BPM | 10 BPM |
| Volume | 1 dB | 6 dB |
| Formant shift | 1 semitone | 3 semitones |
| Envelope depth, Fine structure depth | 1 percent | 10 percent |
| Envelope detail | 0.1 ms | 0.5 ms |
| Bin shift amount | 10 Hz | 100 Hz |
| Gate threshold | 1 dB | 10 dB |
| Crush step | 1 dB | 3 dB |
| Effects per slice | 1 | 3 |
| Steps | 1 | 4 |
| Delay Feedback, Stretch Length, and the loops' Start, End, Crossfade and Shift | 1 percent | 10 percent |
| Reverb Time | 0.1 seconds | 1 second |
| Frequency blur width | 1 percent of the range | 1 semitone |
| All other sliders | 1 percent of the range | 10 percent of the range |

### Step editor keys

The step editor is a single Tab stop. Its accessibility description is the step under the cursor, so screen readers read it on focus.

| Key | Action |
| --- | --- |
| Left, Right | Previous and next step |
| Home, End | First and last step |
| Up, Down | Next and previous slice. Down from slice 1 sets a rest; Up from a rest sets slice 1. |
| Page Up, Page Down | Velocity up or down by 10 percent; with Shift, by 1 percent |
| R, Shift R | One hit more or one hit fewer, from 1 to 4 |
| Delete, Backspace | Set the step to a rest |

Every key is announced. Navigation reads the step, for example "Step 3 of 16, slice 5, velocity 80%". Edits report the change and the step, for example "Velocity 70%, step 3". Other keys, such as Space, Comma and Period, are passed on.

## Accessibility

- Controls have accessible names and no help text.
- Every setting is a host parameter, so it can be automated and controlled through the host, for example with OSARA in REAPER. Only loading a sample, editing the step pattern and exporting require the plugin window.

## Building

Requirements: CMake 3.22 or later, Git, and a C++17 compiler (Xcode command line tools on macOS, Visual Studio 2022 on Windows). CMake fetches JUCE 8.0.17 at configure time; `-DJUCE_DIR=<path>` uses a local JUCE checkout instead. The plugin requires macOS 11 or later.

### macOS

```sh
git clone https://github.com/BlindProducers/quick-chop.git
cd quick-chop
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

Builds the VST3, the Audio Unit and the standalone application. The VST3 and the Audio Unit are copied to `~/Library/Audio/Plug-Ins/VST3` and `~/Library/Audio/Plug-Ins/Components`. The standalone application is in `build/Quickchop_artefacts/Release/Standalone`.

### Windows

```
git clone https://github.com/BlindProducers/quick-chop.git
cd quick-chop
cmake -B build
cmake --build build --config Release --target Quickchop_VST3
```

The VST3 is copied to `C:\Program Files\Common Files\VST3`, which requires an administrator prompt. `-DCOPY_PLUGIN_AFTER_BUILD=OFF` on the first `cmake` command disables the copy; the plugin is then in `build\Quickchop_artefacts\Release\VST3`.

### Tests

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DQUICKCHOP_BUILD_TESTS=ON
cmake --build build --config Release --target QuickchopTest
ctest --test-dir build -C Release --output-on-failure
```

The tests are headless and need no audio device or host. They cover the engine, loops, Mangle effects, stretch, sequencer, output effects and export, and the editor's control names, groups, key handling and step editor announcements. GitHub Actions builds and tests Quickchop on macOS and Windows for every pull request and every push to `main`.

## License

Quickchop is licensed under the GNU Affero General Public License 3.0; see [LICENSE](LICENSE). It uses [JUCE](https://juce.com) under the same licence, and [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) and [Signalsmith Linear](https://github.com/Signalsmith-Audio/linear) by Signalsmith Audio under the MIT License, whose text is in the `ThirdParty` folder.
