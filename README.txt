QUICKCHOP
A simple sample slicer instrument. Load a sample, choose how many slices,
and each slice is played by its own MIDI note.

HOW IT WORKS
- Load a sample with the Load sample button.
- Choose a Grid mode.
  Equal slices: set Slices to the grid size and the sample is divided into that many equal parts.
  Tempo sync: set Chop length to a note value (1/1, 1/2, 1/4, 1/8, 1/16, 1/32, triplets or dotted)
  and every slice is that long at the current project tempo. The number of slices follows from the
  length of the sample, up to 128. The last slice can be shorter than the others.
- Slice 1 is played by the note set in First slice note (default C2, MIDI 36).
  Slice 2 is the next note up, and so on. Notes follow the REAPER convention
  where middle C (MIDI 60) is C4.
- Notes outside the slice range play nothing.
- In Tempo sync mode the sample plays at its normal speed and is only cut at tempo grid points. With
  Follow project tempo on, the chops line up with the beats when the sample's own tempo matches the
  project tempo. If it does not, either turn Follow project tempo off and set Chop at this tempo to the
  tempo of the sample, or set Stretch mode to Tempo and Sample tempo to the tempo of the sample, so the
  sample is stretched to the project tempo. Slice boundaries are worked out when a note starts, so
  changing the tempo affects the next note you play.
- Defaults: Tempo sync, Follow project tempo on, Gate playback mode.

PAGES
The Pages group at the top has one button per page: Main, Loop, Movement, Mangle, Random, Sequencer and
Effects. Option 1 to 7 open them from the keyboard. Quickchop remembers the open page when you close and
reopen the window, and saves it in the project.

CONTROLS
Grid mode             Tempo sync (default) or Equal slices.
Slices                1 to 128 equal slices. Used in Equal slices mode, unavailable in Tempo sync mode.
Chop length           Note value of each slice. Used in Tempo sync mode, unavailable in Equal slices mode.
                      The default is 1/16.
Follow project tempo  Toggle, on by default, Tempo sync mode only. When on, the chop grid follows the
                      tempo reported by the host. When off, the grid uses Chop at this tempo.
Chop at this tempo    Tempo in BPM (20 to 300) that the chop grid is calculated at, Tempo sync mode only.
                      The sample always plays at its original speed, only the cut points depend on this
                      value, so set it to the tempo of the loop. It is used when Follow project tempo is
                      off, and also when it is on but the host reports no tempo (for example in the
                      standalone app).
First slice note      The MIDI note for slice 1. You can type a note name such as C2 or a number.
Playback mode         Gate (default) plays only while the key is held. One shot plays the whole slice.
Voice mode            Polyphonic lets slices overlap. Monophonic cuts the previous slice when a new one starts.
Transpose             Pitch shift from minus 24 to plus 24 semitones, in steps of 0.01. This simply re-pitches the
                      sample, so it also changes playback speed (up an octave is twice as fast). It does not
                      follow the tempo and does not change where the chops are cut. Type values such as 7,
                      -5 or minus 3.5. Applies to notes played after the change. To change the pitch without
                      the speed, use Stretch pitch.
Attack                Fade in, 0 to 500 ms. A tiny fade is always applied to avoid clicks.
Decay                 Time to fall from full level to the Sustain level after the attack, 1 to 5000 ms
                      (default 200).
Sustain               Level held after the decay, 0 to 100 percent. At 100 (the default) Decay has no
                      effect. At 0 the note ends when the decay finishes.
Release               Fade out, 1 to 2000 ms. Used at note off in Gate mode and at the end of each slice.
Velocity sensitivity  0 percent means every note is equally loud, 100 percent means full velocity response.
Stretch mode          Off (default), Tempo or Fixed. Stretches the whole sample to a new length without changing
                      its pitch, before it is sliced, so the slice grid follows the new length. Tempo stretches
                      it from Sample tempo to the project tempo, or to Chop at this tempo when Follow project
                      tempo is off or the host reports no tempo: a loop at 100 BPM in a 140 BPM project then
                      plays at 140 BPM, and its chops land where they did in the original. Fixed sets the new
                      length with Stretch length. The length changes by four times at most.
Sample tempo          20 to 300 BPM (default 120). The tempo of the loaded sample. Tempo mode only.
Stretch length        25 to 400 percent of the original length (default 100). Fixed mode only.
Stretch pitch         Pitch shift from minus 24 to plus 24 semitones that keeps the length, in every mode.
                      Unlike Transpose, it is rendered into the sample.
                      The stretch is rendered in the background like the Mangle effects, before them, a moment
                      after a change. In Tempo mode it renders again when the project tempo changes. In the
                      window these controls are the Stretch group's Mode, Sample tempo, Length and Pitch.
Load from clipboard   Loads the audio file whose full path is on the clipboard. To copy a path on macOS, select
                      the file in Finder and press Option Command C. On Windows, use Copy as path in Explorer
                      (the quotes it adds are handled). Also accepts file:// links and paths starting with ~.
                      If the clipboard does not hold a usable path, the reason is announced and the current
                      sample is kept.
Previous sample / Next sample
                      Load the previous or next audio file in the same folder as the current sample.
                      Useful for auditioning a folder of loops. They wrap around at the ends.
Export                Opens the export menu. See EXPORT.

The Sample information text describes the loaded sample and which notes play which slices.
When a sample loads, the summary is announced to your screen reader.

LOOP PAGE
With Loop chop on, a note plays from the start of its slice to the loop's end, then repeats the loop for as
long as its key is held, and releasing the key fades it out, even in One shot mode. Loop chop is read when a
note starts. The other settings follow changes while a note plays, so automating Loop shift sweeps the loop
through the slice. In the window the controls are named Mode, Start, End and so on, in the Loop and Right
channel groups; the names below are their full parameter names.

Loop chop             Toggle, off by default. The other loop settings are unavailable while it is off.
Loop mode             Forward (default) jumps from the loop's end back to its start. Reverse turns back at
                      the loop's end and plays the loop backwards, jumping from its start back to its end.
                      Ping pong plays the loop forwards and backwards in turn. Shrink plays it forwards, each
                      repeat three quarters as long as the one before, down to 5 milliseconds.
Loop start            0 to 100 percent of the slice (default 0).
Loop end              0 to 100 percent of the slice (default 100). Start and end may be either way round. A
                      loop is at least 1 millisecond long.
Loop crossfade        0 to 50 percent of the loop's length (default 0). Fades the loop's end into its start at
                      each jump, so the seam does not click. Unavailable in Ping pong, which never jumps.
Loop shift            Minus 100 to plus 100 percent of the slice (default 0). Moves the loop's start and end
                      together through the slice, keeping its length, and stops at the slice's edges.
Split loop channels   Toggle, off by default. When on, the Loop settings play on the left channel and the
                      Right loop settings on the right one, each reading the sample's own channel. A mono
                      sample plays on both.
Link loop channels    Toggle, on by default, available with Split loop channels on. When on, the right channel
                      loops the same part of the slice with its own mode, for example Forward on the left and
                      Reverse on the right. When off, it uses its own start, end, crossfade and shift.
Right loop mode, Right loop start, Right loop end, Right loop crossfade, Right loop shift
                      The right channel's settings, as above. Available with Split loop channels on; with Link
                      loop channels on, only Right loop mode.

MOVEMENT PAGE
The Movement page has two envelopes that move the pitch and a lowpass filter at the start of every note. Both run once per note, not at
each loop repeat.

Pitch envelope        Toggle. When on, every note starts at the pitch set by Pitch envelope start and slides
                      back to normal pitch.
Pitch envelope start  Starting pitch in semitones relative to normal, minus 24 to plus 24. Positive values
                      give a downward zap, negative values an upward one. It adds to Transpose, and does
                      not follow the tempo.
Pitch envelope decay  Time the slide takes to come within 1 percent of normal pitch, 5 to 2000 ms (default 46).
                      Short times give a stab or a zap, long times a slow glide.
Lowpass envelope      Toggle. When on, every note gets a resonant 12 dB per octave lowpass sweep.
Lowpass envelope direction
                      High to low: the note starts bright and the filter closes down to the cutoff, where it
                      stays. Low to high: the note starts dull, at the cutoff, and the filter opens up fully.
Lowpass envelope cutoff
                      40 Hz to 8 kHz, default 300 Hz. The low end of the sweep. It is a per note filter,
                      separate from the output Highpass and Lowpass on the Effects page, and is applied before
                      them. Applies to notes played after the change.
Lowpass envelope decay
                      Time the sweep takes to come within 1 percent of its end, 10 to 5000 ms (default 184).
                      Short times sound like a stab or a pluck.

MANGLE PAGE
The Mangle page has spectral effects. They are baked into a copy of the sample: a moment after you change a control
(a fraction of a second after you stop), the sample is re-rendered in the background and the mangled version
replaces what the keys play. Nothing runs while you play, so there is no added latency and almost no CPU use.
A one minute stereo sample with every effect on renders in a couple of seconds. The length never changes, so
the slice grid stays exactly the same. The original file is kept, so turning effects off brings it back.
While a render runs, the Mangle group shows "Rendering…" as its first item. Notes played while it renders
use the previous version.
Each effect has a toggle. Its sliders are unavailable while the toggle is off. Everything is a host parameter.
Order of processing: Disperse, then Mirror, Bin shift, Bin scramble, Frequency blur, Cepstral timbre,
Phase diffuse, Spectral freeze,
Spectral smear, Spectral gate, Spectral crush. The result is matched to the loudness of the original.

Mangle mix            0 to 100 percent. Balance between the original and the mangled sound. Default 100.
Phase diffuse         Randomises the phase of every frequency band. Transients melt into a washy, ghostly
                      texture. Amount: 0 to 100 percent.
Disperse              Delays lows and highs by different amounts, so hits become falling chirps and laser
                      zaps. Stages: 1 to 128 (more is a longer sweep). Frequency: 50 to 8000 Hz.
Spectral freeze       Holds the spectrum of a short moment and sustains it, one moment after another.
                      Length: 20 to 2000 ms. Freeze mix: 0 to 100 percent.
Bin scramble          Shuffles neighbouring frequency bins in a fixed random order. Width: 1 to 256 bins.
Bin shift             Moves every frequency by a fixed number of Hz, minus 4000 to plus 4000. Harmonics
                      become inharmonic and metallic. Timing is unchanged.
Spectral smear        Each band keeps ringing after it was loud, like a cloud of reverb. Time: 20 to 2000 ms.
Spectral gate         Removes every band quieter than the threshold, relative to the loudest band at that
                      moment. Threshold: minus 80 to 0 dB.
Spectral crush        Rounds band levels to coarse steps for a gritty digital texture. Step: 1 to 24 dB.
Spectral mirror       Toggle only. Flips the spectrum upside down.
Spectral window       Analysis window of all spectral effects, 512 to 32768 samples (default 2048).
                      Small windows keep timing sharp. Large windows see single notes in fine detail
                      and blur time, so with Phase diffuse, Spectral smear or Spectral freeze the notes
                      stay clearly pitched while attacks melt away. Try 8192 or 16384 for lush washes.
Frequency blur        Widens every partial into a soft band, so each note becomes a chorus of itself while
                      the pitch stays recognisable. Width: 0.05 to 12 semitones, total, and it scales with
                      frequency so low and high notes blur equally in musical terms. Works best with a
                      larger spectral window, because the window sets how finely low notes are resolved.
Cepstral timbre       Splits the sound into its smooth envelope (the timbre) and fine structure (the pitch
                      harmonics), and treats them separately. The pitch never moves.
  Formant shift       Moves the timbre up or down, minus 24 to plus 24 semitones (default plus 5). Plus gives
                      a smaller, brighter, chipmunk like character, minus a bigger, darker one.
  Envelope depth      0 to 200 percent. Zero flattens the timbre so every harmonic is equally loud,
                      200 exaggerates it.
  Fine structure depth  0 to 200 percent. Lower values blur the harmonics into breath and noise, higher
                      values make the harmonics more pronounced.
  Envelope detail     0.3 to 6 ms (default 1.5). The split point between timbre and pitch. If a low note
                      gets mixed up with the timbre, lower this. Higher notes can take larger values.

RANDOM PAGE
The Random page has the randomizers. Every random choice comes from a seed saved in the project, so a
project always plays and renders the same. The New buttons pick a new seed.

Shuffle slices        Toggle. When on, every key plays a different slice, in a random order. The order follows
                      the slice count when it changes.
New shuffle           Picks a new order and switches Shuffle slices on.
Random slice chance   0 to 100 percent (default 0). How often a note plays a random slice instead of its own.
                      The random choices start over each time playback starts.
Random effects        Toggle. When on, the Mangle render gives each slice its own random set of the included
                      effects. Effects switched on on the Mangle page stay on for every slice. The render runs
                      again when the slice grid changes.
New random effects    Picks new effects for every slice and switches Random effects on.
Effects per slice     1 to 11 (default 2). How many included effects a slice gets, if that many are included
                      and not already on.
Slices with effects   0 to 100 percent (default 100). The share of slices that get random effects and
                      varied settings. The others keep the Mangle page settings.
Setting variation     0 to 100 percent (default 50). How far the settings of every effect a slice plays, picked
                      or switched on on the Mangle page, move from their Mangle page values toward a random
                      value, separately for each slice. At 0 the Mangle page values are used. At 100 any value
                      in the setting's range is possible. Frequencies and times vary along the same curve as
                      their sliders.
Include (one per effect)
                      Toggles, all on by default. The effects Random effects can pick.
Random sends          Toggle. When on, each slice goes to the delay, the reverb, both or neither on the
                      Effects page, as picked by a seed saved in the project. When off, every slice goes to
                      both. OTT always gets every slice.
New random sends      Picks new sends for every slice and switches Random sends on.
Delay chance          0 to 100 percent (default 50). The share of slices sent to the delay.
Reverb chance         0 to 100 percent (default 50). The share of slices sent to the reverb. Each chance
                      decides only its own effect: changing one keeps which slices go to the other.

SEQUENCER PAGE
The sequencer plays a pattern of slices in time with the project while the host plays. Steps count from the
start of the project, so a pattern that fills whole bars lines up with them. It plays slices directly, so
First slice note, Shuffle slices and Random slice chance do not apply to it. Playback mode, Voice mode and
the envelopes do: in Gate mode each hit ends with its step, in One shot mode it plays its whole slice. MIDI
notes still play as usual alongside it.

Sequencer             Toggle. Plays the pattern while the host plays.
Steps                 1 to 32 (default 16). The length of the pattern.
Step length           1/4, 1/8, 1/8 triplet, 1/16 (default), 1/16 triplet or 1/32.
Swing                 0 to 100 percent (default 0). Delays every second step, by up to half a step. About 67
                      percent gives a triplet shuffle.
Step editor           The pattern, one step at a time (keys below). Each step plays a slice or rests, with a
                      velocity and 1 to 4 hits spread evenly over the step. When the sample has fewer slices
                      than a step's slice number, the number wraps around.
New pattern           Makes a new pattern from a new seed.
Variety               0 to 100 percent (default 50). How many different slices the pattern uses, from 1 to 8.
Rests                 0 to 100 percent (default 20). How often steps rest. Steps on the beat rest least.
Repeats               0 to 100 percent (default 10). How often a step plays 2 to 4 hits, mostly at the ends
                      of phrases.
Accents               0 to 100 percent (default 50). How much softer the steps between the beats play.

The generator picks its slices at random from the whole sample and invents three motifs of four steps, one
beat at 1/16. B keeps the first half of A and ends differently, and C starts on a different slice from A. It
arranges them in sections such as A A B A or A B A B, so motifs return as they would in a written part. The
first 16 steps end with a small change, and steps 17 to 32 repeat the arrangement and end with a fill.
Changing Variety, Rests, Repeats or Accents makes the pattern again from the same seed and replaces edits
made in the step editor. Each setting changes only its own part: raising Rests keeps the rests there were
and adds more.
The pattern and its seed are saved in the project.

EFFECTS PAGE
Three effects on the whole output, in this order: delay, reverb and OTT, all off by default. Each fades in
and out when switched, and uses no processing time while it has nothing to play. The Output group comes
after them. In the window each group's controls are named Amount, Time and so on; the names below are their
full parameter names.

Delay                 Toggle. Echoes in time with the project tempo, or with Chop at this tempo when the host
                      reports none.
Delay amount          0 to 100 percent (default 35). The level of the echoes.
Delay time            1/16, 1/8 triplet, 1/8, 1/4 triplet, 1/8 dotted (default), 1/4, 1/4 dotted or 1/2, at
                      most 4 seconds.
Delay feedback        0 to 90 percent (default 40). How much of each echo comes back as the next one.
Delay filter          Toggle, on by default. Each repeat passes a highpass at 350 Hz and a lowpass at 3.5 kHz,
                      so the echoes get thinner and darker as they repeat.
Delay ping pong       Toggle, off by default. The echoes alternate between left and right, starting on the
                      left. The delay takes its input in mono.
Reverb                Toggle. A large, slowly moving reverb. With the delay on, the echoes go into it too.
Reverb amount         0 to 100 percent (default 30). The level of the reverb.
Reverb time           0.5 to 20 seconds (default 4). How long the reverb takes to fall by 60 dB.
Reverb low cut        Highpass on the reverb's sound only, 20 Hz to 8 kHz. Off at the lowest setting (default).
Reverb high cut       Lowpass on the reverb's sound only, 100 Hz to 20 kHz. Off at the highest setting (default).
Reverb filter slope   12 (default), 24, 36 or 48 dB per octave, for both reverb filters.
OTT                   Toggle. Compresses the output in three bands, split at 120 Hz and 2.5 kHz: loud parts
                      are turned down and quiet parts up, so tails and details come forward. The overall
                      loudness changes little.
OTT amount            0 to 100 percent (default 50). How strongly it compresses.
OTT time              0 to 100 percent (default 50). How fast it reacts: at 0 four times faster than at 50,
                      at 100 four times slower.
Highpass              Output highpass filter, 20 Hz to 8 kHz. Off at the lowest setting (default).
Lowpass               Output lowpass filter, 100 Hz to 20 kHz. Off at the highest setting (default).
                      You can type values such as 800 or 2.5 kHz, or Off.
Filter slope          12 (default), 24, 36 or 48 dB per octave, for both output filters.
Volume                -48 to +12 dB, after the filters. It sets the level of the effects' tails too.

EXPORT
The Export button in the Sample group opens a menu that renders the slices or the pattern to a file and puts
the file on the clipboard, as copying a file in Finder or Explorer does, ready to paste into a project.

Copy slices as audio  Every slice once, in order, each for its full length.
Copy pattern as audio One pass of the sequencer's pattern, whether or not Sequencer is on.
Copy slices as MIDI   One note per slice, in order, each as long as its slice, at full velocity.
Copy pattern as MIDI  One note per hit of the pattern, with its step's velocity, one pass long.
Render tails          Shown as "Render tails: off" (the default) or "Render tails: on". Choosing it switches
                      it. When off, an audio export is exactly as long as the slices or one pass
                      of the pattern, and the echoes, reverb and notes that ring past its end are added to its
                      start, so it loops without a cut. When on, the export plays once and goes on until they
                      die away.

Quickchop's own engine renders the audio with every setting, the Mangle and Effects pages and Volume
included, as a stereo 32-bit float WAV at the project's sample rate. Random slice chance is left out.
MIDI notes are on the keys that play those slices, so they follow First slice note and Shuffle slices.
Slices with no key below note 128 are left out. When Quickchop plays the MIDI back, Random slice chance
applies to it, and with Sequencer on the pattern plays as well.
Both follow the project tempo, or Chop at this tempo when the host reports none, and a MIDI file holds that
tempo. Files go to the Quickchop folder in your Music folder, named after the sample, such as
"Loop pattern.wav". When the name is taken a number is added, so files already pasted never change. After
an export Quickchop announces what it copied and its length, such as "Copied pattern as audio, 2.00
seconds."

KEYBOARD AND MENUS
- Tab and Shift Tab move through every control and wrap around.
- Comma and period move to the first control of the previous and next group, and wrap around. In the
  Pages group they land on the open page's button.
- Option 1 to 7 open the Main, Loop, Movement, Mangle, Random, Sequencer and Effects pages and move to
  the page's first control.
- Sliders: Up and Right raise the value by one step, Down and Left lower it. With Shift the arrows move a
  tenth of a step, except on sliders with whole-number values. Page Up and Page Down move a larger step.
  Home and End go to the minimum and maximum, Backspace and Delete reset the default, and Return opens the
  slider's value box to type a value. VoiceOver's own adjust keys move one step.
  Steps (arrow, Page Up and Page Down):
    Slices, Disperse stages, Scramble width   1, 8
    First slice note                          1, 12 (an octave)
    Transpose, Pitch envelope start,
    Stretch pitch                             1 semitone, 12 semitones
    Chop at this tempo, Sample tempo          1 BPM, 10 BPM
    Volume                                    1 dB, 6 dB
    Formant shift                             1 semitone, 3 semitones
    Envelope depth, Fine structure depth      1 percent, 10 percent
    Envelope detail                           0.1 ms, 0.5 ms
    Bin shift                                 10 Hz, 100 Hz
    Gate threshold                            1 dB, 10 dB
    Crush step                                1 dB, 3 dB
    Effects per slice                         1, 3
    Steps                                     1, 4
    Delay feedback, Stretch length,
    Loop start, end, crossfade and shift      1 percent, 10 percent
    Reverb time                               0.1 seconds, 1 second
    Frequency blur width                      1 percent of the slider's length, 1 semitone
    All other sliders                         1 and 10 percent of the slider's length
- Step editor:
    Left, Right           previous and next step
    Home, End             first and last step
    Up, Down              next and previous slice. Down from slice 1 makes a rest, Up from a rest plays slice 1.
    Page Up, Page Down    velocity up or down by 10 percent, with Shift by 1
    R, Shift R            one hit more or one fewer, 1 to 4
    Delete, Backspace     make the step a rest
  Moving reads the step, such as "Step 3 of 16, slice 5, velocity 80%". An edit says what changed and
  where, such as "Velocity 70%, step 3". Other keys, such as Space, comma and period, pass on.
- Context menu: right click a control (Control click on a Mac) or press Shift+F10 while it has focus.
  In a VST3 host that offers parameter menus, such as REAPER, the menu holds the host's own options
  (for example showing the track envelope for automation) followed by "Reset to default". Without a
  host menu it holds only "Reset to default". The sliders also offer the menu to VoiceOver as its
  "show menu" action. The right click never changes the slider value.

SCREEN READER NOTES
- Every control has a name. Controls have no hint text: this README describes them.
- Controls sit in named groups: Pages at the top, Sample below it, then Slicing, Playback, Amp envelope and
  Stretch on the main page, Loop and Right channel on the Loop page, one group per envelope on the Movement
  page, one per effect on the Mangle page,
  Slice randomizer, Effect randomizer, Included effects and Send randomizer on the Random page, Sequencer,
  Step editor and Pattern generator on the Sequencer page, and Delay, Reverb, OTT and Output on the Effects
  page.
- The step editor is a single stop. VoiceOver reads the step under its cursor when it gets the focus.
- Every setting is also a normal plugin parameter, so it appears in REAPER's own
  parameter list for the plugin and can be automated or controlled with OSARA.
  Only loading the sample, editing the pattern and the export need the plugin window.
- Each slider shows its value in a box beside it. The box is not a separate stop: press Return on the
  slider, type a value and press Return to set it, or Escape to discard it. Both go back to the slider.
- Supported files: WAV, AIFF, FLAC, OGG, MP3, and on macOS anything CoreAudio can read (M4A and more).
- The sample path is saved in your project. If the file moves, Quickchop tells you it could not be found
  and you can use Load sample to choose it again.

BUILDING (macOS)
Requirements: Xcode command line tools and CMake. The plugin runs on macOS 11 or later.

  cd quick-chop
  cmake -B build -DJUCE_DIR=/path/to/your/JUCE
  cmake --build build --config Release

If you leave out -DJUCE_DIR, JUCE 8.0.17 is downloaded automatically.
The build copies Quickchop.vst3 to ~/Library/Audio/Plug-Ins/VST3 and Quickchop.component
to ~/Library/Audio/Plug-Ins/Components. In REAPER, rescan plugins (Preferences, Plug-ins, VST,
Re-scan) and add Quickchop as an instrument on a track.

BUILDING (Windows)
  cmake -B build
  cmake --build build --config Release --target Quickchop_VST3
The VST3 is copied to C:\Program Files\Common Files\VST3 (run the build from an administrator prompt),
or find it in build\Quickchop_artefacts\Release\VST3. To skip the copy, add -DCOPY_PLUGIN_AFTER_BUILD=OFF
to the first command.
A GitHub Actions workflow is included that builds macOS and Windows versions on every push.

HEADLESS TEST
  cmake -B build -DQUICKCHOP_BUILD_TESTS=ON
  cmake --build build --target QuickchopTest
Runs a render test that checks slice routing, one shot and gate modes, mono and poly, resampling, the
amp envelope, the randomizers, state saving, folder navigation, the mangle effects and background
rendering, the stretch's lengths, the sequencer's timing and swing, the pattern generator, the delay's
timing and ping pong, random sends, the reverb's tail, the filter slopes, the export's length, tails, slice
order, MIDI keys and file names, the loop modes, split and linked loops, the loop crossfade, the slider keys, what each step editor key says, typing values, the control
groups, the group and page keys, and that all controls have names and no descriptions.

LICENSES
Quickchop is licensed under the GNU Affero General Public License 3.0; see LICENSE. It uses JUCE under
JUCE's AGPL licence.
The stretch uses Signalsmith Stretch and Signalsmith Linear by Signalsmith Audio, under the MIT license.
Their license texts are in the ThirdParty folder.
