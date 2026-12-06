#include "PluginEditor.h"

//==============================================================================
WaveformView::WaveformView (QuickchopProcessor& p) : processor (p)
{
    setAccessible (false);
    setInterceptsMouseClicks (false, false);
}

void WaveformView::rebuildPeaks (const SampleData& s, int width)
{
    peaks.assign ((size_t) juce::jmax (1, width), { 0.0f, 0.0f });
    const int n = s.numSamples();

    for (int x = 0; x < width; ++x)
    {
        const int a = (int) ((juce::int64) n * x / width);
        const int b = juce::jmax (a + 1, (int) ((juce::int64) n * (x + 1) / width));
        const int step = juce::jmax (1, (b - a) / 256);
        float lo = 0.0f, hi = 0.0f;

        for (int i = a; i < b && i < n; i += step)
        {
            float v = s.buffer.getSample (0, i);

            if (s.numChannels() > 1)
                v = 0.5f * (v + s.buffer.getSample (1, i));

            lo = juce::jmin (lo, v);
            hi = juce::jmax (hi, v);
        }

        peaks[(size_t) x] = { lo, hi };
    }
}

void WaveformView::refresh()
{
    auto s = processor.getUiSample();
    const auto layout = s != nullptr ? processor.currentLayout (*s) : QuickchopProcessor::SliceLayout();
    const int last = processor.getLastSlice();

    if (s.get() == shownSample && layout.count == shownCount && juce::exactlyEqual (layout.lengthSrc, shownLength) && last == shownSlice)
        return;

    shownSample = s.get();
    shownCount = layout.count;
    shownLength = layout.lengthSrc;
    shownSlice = last;
    repaint();
}

void WaveformView::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds();
    g.setColour (juce::Colours::black);
    g.fillRect (bounds);
    g.setColour (juce::Colours::white);
    g.drawRect (bounds, 1);

    auto s = processor.getUiSample();

    if (s == nullptr)
    {
        g.setFont (18.0f);
        g.drawText ("No sample loaded", bounds, juce::Justification::centred);
        return;
    }

    const int w = bounds.getWidth();
    const int h = bounds.getHeight();

    if (s != cachedFor || w != cachedWidth)
    {
        rebuildPeaks (*s, w);
        cachedFor = s;
        cachedWidth = w;
    }

    const auto layout = processor.currentLayout (*s);
    const int sliceCount = layout.count;
    const int last = processor.getLastSlice();
    const auto total = (juce::int64) s->numSamples();

    auto xOf = [&] (juce::int64 samplePos) { return (float) ((double) w * (double) samplePos / (double) total); };

    if (last >= 0 && last < sliceCount)
    {
        juce::int64 st = 0, en = 0;
        QuickchopProcessor::sliceBounds (layout, total, last, st, en);
        g.setColour (juce::Colour (0xff2a5d9f));
        g.fillRect (xOf (st), 0.0f, xOf (en) - xOf (st), (float) h);
    }

    g.setColour (juce::Colours::white);
    const float mid = (float) h * 0.5f;

    for (int x = 0; x < w; ++x)
    {
        const auto pk = peaks[(size_t) x];
        g.drawVerticalLine (x, mid - pk.second * mid * 0.95f, mid - pk.first * mid * 0.95f + 1.0f);
    }

    if (sliceCount * 3 <= w)
    {
        g.setColour (juce::Colours::yellow);
        for (int i = 1; i < sliceCount; ++i)
        {
            juce::int64 st = 0, en = 0;
            QuickchopProcessor::sliceBounds (layout, total, i, st, en);
            g.drawVerticalLine ((int) xOf (st), 0.0f, (float) h);
        }
    }
}

//==============================================================================
double ParamSlider::steppedValue (double valueStep, double lengthFraction, double direction)
{
    const double current = getValue();
    double target = valueStep > 0.0
                        ? current + direction * valueStep
                        : proportionOfLengthToValue (juce::jlimit (0.0, 1.0, valueToProportionOfLength (current) + direction * lengthFraction));

    // Move by at least the parameter's resolution, so rounding never swallows a fine step.
    const double interval = getInterval();

    if (interval > 0.0 && std::abs (target - current) < interval)
        target = current + direction * interval;

    return juce::jlimit (getMinimum(), getMaximum(), target);
}

double ParamSlider::stepSize()
{
    // Measured both ways, so a slider at its maximum still steps down by a full step.
    const double current = getValue();
    return juce::jmax (steppedValue (step, 0.01, 1.0) - current, current - steppedValue (step, 0.01, -1.0));
}

void ParamSlider::setKeyboardValue (double newValue)
{
    const double previous = getValue();
    setValue (newValue, juce::sendNotificationSync);

    // A changed value is spoken by the screen reader already. At either end of the range
    // nothing changes, so say the value again.
    if (juce::exactlyEqual (getValue(), previous))
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
}

bool ParamSlider::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    const bool increase = code == juce::KeyPress::upKey || code == juce::KeyPress::rightKey;
    const bool decrease = code == juce::KeyPress::downKey || code == juce::KeyPress::leftKey;
    const bool page = code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey;

    // An open context menu passes Left and Right on to this slider. The menu has the
    // focus, so the value must not change behind it.
    if (isCurrentlyBlockedByAnotherModalComponent()
        && (increase || decrease || page || code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey))
        return true;

    const auto mods = k.getModifiers();
    const bool shiftOnly = mods.isShiftDown() && ! mods.isCommandDown() && ! mods.isCtrlDown() && ! mods.isAltDown();

    if (isEnabled() && (shiftOnly || ! mods.isAnyModifierKeyDown()))
    {
        if (increase || decrease)
        {
            const double scale = shiftOnly ? 0.1 : 1.0;
            setKeyboardValue (steppedValue (step * scale, 0.01 * scale, increase ? 1.0 : -1.0));
            return true;
        }

        if (! shiftOnly)
        {
            if (page)
            {
                setKeyboardValue (steppedValue (pageStep, 0.1, code == juce::KeyPress::pageUpKey ? 1.0 : -1.0));
                return true;
            }

            if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
            {
                setKeyboardValue (code == juce::KeyPress::homeKey ? getMinimum() : getMaximum());
                return true;
            }

            if ((code == juce::KeyPress::backspaceKey || code == juce::KeyPress::deleteKey) && isDoubleClickReturnEnabled())
            {
                setKeyboardValue (getDoubleClickReturnValue());
                return true;
            }

            if (code == juce::KeyPress::returnKey && getTextBoxPosition() != NoTextBox && isTextBoxEditable())
            {
                showTextBox();
                return true;
            }
        }
    }

    return ParamControl<juce::Slider>::keyPressed (k);
}

// JUCE makes an editable value box a Tab stop of its own. Return opens it instead, so each
// slider stays a single stop. JUCE sets the box up again on these two changes.
void ParamSlider::keepValueBoxOutOfTabOrder()
{
    for (auto* child : getChildren())
    {
        if (auto* box = dynamic_cast<juce::Label*> (child))
        {
            box->setWantsKeyboardFocus (false);
            box->setFocusContainerType (FocusContainerType::none);
        }
    }
}

void ParamSlider::lookAndFeelChanged()
{
    ParamControl<juce::Slider>::lookAndFeelChanged();
    keepValueBoxOutOfTabOrder();
}

void ParamSlider::enablementChanged()
{
    ParamControl<juce::Slider>::enablementChanged();
    keepValueBoxOutOfTabOrder();
}

namespace
{
    // Same behaviour as the value interface JUCE gives a slider, except that VoiceOver's
    // adjust actions move by the same step as the arrow keys.
    class SliderValueInterface final : public juce::AccessibilityValueInterface
    {
    public:
        explicit SliderValueInterface (ParamSlider& s) : slider (s) {}

        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return slider.getValue(); }

        void setValue (double newValue) override
        {
            juce::Slider::ScopedDragNotification drag (slider);
            slider.setValue (newValue, juce::sendNotificationSync);
        }

        juce::String getCurrentValueAsString() const override { return slider.getTextFromValue (slider.getValue()); }
        void setValueAsString (const juce::String& s) override { setValue (slider.getValueFromText (s)); }

        AccessibleValueRange getRange() const override
        {
            return { { slider.getMinimum(), slider.getMaximum() }, slider.stepSize() };
        }

    private:
        ParamSlider& slider;
    };
}

std::unique_ptr<juce::AccessibilityHandler> ParamSlider::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (
        *this,
        juce::AccessibilityRole::slider,
        juce::AccessibilityActions().addAction (juce::AccessibilityActionType::showMenu,
                                                [this] { if (onContextMenu) onContextMenu (false); }),
        juce::AccessibilityHandler::Interfaces { std::make_unique<SliderValueInterface> (*this) });
}

//==============================================================================
ControlGroup::ControlGroup (const juce::String& name)
{
    setTitle (name);
    setFocusContainerType (FocusContainerType::focusContainer);
    setInterceptsMouseClicks (false, true);
}

void ControlGroup::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff3a3a3a));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f, 1.0f);
}

std::unique_ptr<juce::AccessibilityHandler> ControlGroup::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
}

juce::Label* QuickchopLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    // JUCE keeps this box away from screen readers, so each slider is a single stop.
    auto* box = LookAndFeel_V4::createSliderTextBox (slider);
    box->setFont (juce::FontOptions (17.0f));
    box->setJustificationType (juce::Justification::centredRight);

    box->onEditorShow = [box, &slider]
    {
        if (auto* field = box->getCurrentTextEditor())
            field->setTitle (slider.getTitle());
    };

    // Return and Escape close the box and leave the focus nowhere, so give it back to the
    // slider. Tab or a click elsewhere has already moved it on, and it stays there.
    box->onEditorHide = [safeSlider = juce::Component::SafePointer<juce::Slider> (&slider)]
    {
        juce::MessageManager::callAsync ([safeSlider]
        {
            if (safeSlider == nullptr || ! safeSlider->isShowing())
                return;

            auto* focused = juce::Component::getCurrentlyFocusedComponent();

            if (focused == nullptr || safeSlider->isParentOf (focused) || focused->isParentOf (safeSlider))
                safeSlider->grabKeyboardFocus();
        });
    };

    return box;
}

//==============================================================================
QuickchopEditor::QuickchopEditor (QuickchopProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), waveform (p), stepEditor (p)
{
    // The editor is not a focus container of its own: the plugin wrapper's top-level view is,
    // and JUCE presents that view to screen readers as a group named after the plugin. The page
    // buttons and the control groups sit directly in that one Quickchop group, and Tab moves
    // through every control and wraps around inside it.

    // ---- Page buttons ----
    const char* const pageNames[] = { "Main", "Loop", "Movement", "Mangle", "Random", "Sequencer", "Effects" };

    for (size_t i = 0; i < pageButtons.size(); ++i)
    {
        auto& b = pageButtons[i];
        b.setButtonText (pageNames[i]);
        b.setTitle (pageNames[i]);
        b.setClickingTogglesState (true);
        b.setToggleable (true);
        b.setRadioGroupId (4711);
        b.setWantsKeyboardFocus (true);
        b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3d6fb0));
        b.onClick = [this, i] { if (pageButtons[i].getToggleState()) showPage (pageOrder[i]); };
        pagesGroup.addAndMakeVisible (b);
    }

    // ---- Sample ----
    loadButton.setTitle ("Load sample");
    clipboardButton.setTitle ("Load sample from clipboard");
    previousButton.setTitle ("Previous sample in folder");
    nextButton.setTitle ("Next sample in folder");
    exportButton.setTitle ("Export");

    for (auto* b : { &loadButton, &clipboardButton, &previousButton, &nextButton, &exportButton })
    {
        b->setWantsKeyboardFocus (true);
        sampleGroup.addAndMakeVisible (*b);
    }

    loadButton.onClick = [this] { chooseFile(); };
    clipboardButton.onClick = [this]
    {
        juce::String msg;
        audioProcessor.loadSampleFromPathText (juce::SystemClipboard::getTextFromClipboard(), msg);
        announce (msg);
    };
    previousButton.onClick = [this]
    {
        juce::String msg;
        audioProcessor.loadAdjacentSample (-1, msg);
        announce (msg);
    };
    nextButton.onClick = [this]
    {
        juce::String msg;
        audioProcessor.loadAdjacentSample (1, msg);
        announce (msg);
    };
    exportButton.onClick = [this] { showExportMenu(); };

    sampleGroup.addAndMakeVisible (waveform);

    // Read-only status text that can receive keyboard focus so it can be read on demand.
    infoLabel.setJustificationType (juce::Justification::topLeft);
    infoLabel.setFont (juce::FontOptions (17.0f));
    infoLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    infoLabel.setWantsKeyboardFocus (true);
    infoLabel.setTitle ("Sample information");
    sampleGroup.addAndMakeVisible (infoLabel);

    // ---- Main page ----
    setupCombo (gridMode, slicingGroup, "gridMode", "Grid mode");
    setupSlider (slices, slicingGroup, "slices", "Slices");
    setupCombo (division, slicingGroup, "division", "Chop length");
    setupToggle (followButton, slicingGroup, "followHost", "Follow project tempo");
    setupSlider (chopTempo, slicingGroup, "chopBpm", "Chop at this tempo");
    setupSlider (rootNote, slicingGroup, "rootNote", "First slice note");

    setupCombo (playMode, playbackGroup, "playMode", "Playback mode");
    setupCombo (voiceMode, playbackGroup, "voiceMode", "Voice mode");
    setupSlider (transpose, playbackGroup, "transpose", "Transpose");
    setupSlider (velocity, playbackGroup, "velocity", "Velocity sensitivity");

    setupSlider (attack, ampGroup, "attack", "Attack");
    setupSlider (decay, ampGroup, "decay", "Decay");
    setupSlider (sustain, ampGroup, "sustain", "Sustain");
    setupSlider (release, ampGroup, "release", "Release");


    // ---- Movement page ----
    setupToggle (pitchEnvButton, pitchEnvGroup, "pitchEnv", "Pitch envelope");
    setupSlider (pitchEnv, pitchEnvGroup, "pitchEnvStart", "Pitch envelope start");
    setupSlider (pitchEnvDecay, pitchEnvGroup, "pitchEnvDecay", "Pitch envelope decay");

    setupToggle (lpEnvButton, lpEnvGroup, "lpEnv", "Lowpass envelope");
    setupCombo (lpEnvDirection, lpEnvGroup, "lpEnvDirection", "Lowpass envelope direction");
    setupSlider (lpEnvCutoff, lpEnvGroup, "lpEnvCutoff", "Lowpass envelope cutoff");
    setupSlider (lpEnvDecay, lpEnvGroup, "lpEnvDecay", "Lowpass envelope decay");

    // ---- Mangle page ----
    mangleStatus.setFont (juce::FontOptions (17.0f));
    mangleStatus.setColour (juce::Label::textColourId, juce::Colours::white);
    mangleStatus.setWantsKeyboardFocus (true);
    mangleStatus.setTitle ("Mangle status");
    mangleStatus.setText ("Rendering…", juce::dontSendNotification);
    mangleGroup.addChildComponent (mangleStatus);
    setupSlider (mangleMix, mangleGroup, "mangleMix", "Mangle mix");
    setupCombo (spectralWindow, mangleGroup, "spectralWindow", "Spectral window");

    setupToggle (diffuseOn, diffuseGroup, "diffuseOn", "Phase diffuse");
    setupSlider (diffuseAmt, diffuseGroup, "diffuseAmount", "Phase diffuse amount");
    setupToggle (disperseOn, disperseGroup, "disperseOn", "Disperse");
    setupSlider (disperseStages, disperseGroup, "disperseStages", "Disperse stages");
    setupSlider (disperseFreq, disperseGroup, "disperseFreq", "Disperse frequency");
    setupToggle (freezeOn, freezeGroup, "freezeOn", "Spectral freeze");
    setupSlider (freezeMs, freezeGroup, "freezeMs", "Freeze length");
    setupSlider (freezeMix, freezeGroup, "freezeMix", "Freeze mix");
    setupToggle (scrambleOn, scrambleGroup, "scrambleOn", "Bin scramble");
    setupSlider (scrambleWidth, scrambleGroup, "scrambleWidth", "Scramble width");
    setupToggle (shiftOn, shiftGroup, "shiftOn", "Bin shift");
    setupSlider (shiftHz, shiftGroup, "shiftHz", "Bin shift amount");
    setupToggle (blurOn, blurGroup, "blurOn", "Frequency blur");
    setupSlider (blurWidth, blurGroup, "blurWidth", "Frequency blur width");
    setupToggle (cepOn, cepGroup, "cepOn", "Cepstral timbre");
    setupSlider (cepFormant, cepGroup, "cepFormant", "Formant shift");
    setupSlider (cepEnvelope, cepGroup, "cepEnvelope", "Envelope depth");
    setupSlider (cepFine, cepGroup, "cepFine", "Fine structure depth");
    setupSlider (cepDetail, cepGroup, "cepDetail", "Envelope detail");
    setupToggle (smearOn, smearGroup, "smearOn", "Spectral smear");
    setupSlider (smearMs, smearGroup, "smearMs", "Smear time");
    setupToggle (gateOn, gateGroup, "gateOn", "Spectral gate");
    setupSlider (gateDb, gateGroup, "gateDb", "Gate threshold");
    setupToggle (crushOn, crushGroup, "crushOn", "Spectral crush");
    setupSlider (crushDb, crushGroup, "crushDb", "Crush step");
    setupToggle (mirrorOn, mirrorGroup, "mirrorOn", "Spectral mirror");

    // ---- Random page ----
    setupToggle (shuffleButton, sliceRandomGroup, "shuffleOn", "Shuffle slices");
    newShuffleButton.setTitle ("New shuffle");
    newShuffleButton.setWantsKeyboardFocus (true);
    newShuffleButton.onClick = [this]
    {
        audioProcessor.newShuffle();
        announce ("Slices shuffled.");
    };
    sliceRandomGroup.addAndMakeVisible (newShuffleButton);
    setupSlider (randomSliceChance, sliceRandomGroup, "randomSliceChance", "Random slice chance");

    setupToggle (effectRandomButton, effectRandomGroup, "fxRandomOn", "Random effects");
    newEffectsButton.setTitle ("New random effects");
    newEffectsButton.setWantsKeyboardFocus (true);
    newEffectsButton.onClick = [this] { audioProcessor.newRandomEffects(); };
    effectRandomGroup.addAndMakeVisible (newEffectsButton);
    setupSlider (effectsPerSlice, effectRandomGroup, "fxPerSlice", "Effects per slice");
    setupSlider (slicesWithEffects, effectRandomGroup, "fxSliceChance", "Slices with effects");
    setupSlider (settingVariation, effectRandomGroup, "fxVariation", "Setting variation");

    for (size_t i = 0; i < includeToggles.size(); ++i)
    {
        const auto* id = QuickchopProcessor::includeParamIds[i];
        setupToggle (includeToggles[i], includeGroup, id, audioProcessor.apvts.getParameter (id)->getName (100));
    }

    setupToggle (sendRandomButton, sendRandomGroup, "sendRandomOn", "Random sends");
    newSendsButton.setTitle ("New random sends");
    newSendsButton.setWantsKeyboardFocus (true);
    newSendsButton.onClick = [this]
    {
        audioProcessor.newRandomSends();
        announce ("New sends picked.");
    };
    sendRandomGroup.addAndMakeVisible (newSendsButton);
    setupSlider (delaySendChance, sendRandomGroup, "sendDelayChance", "Delay chance");
    setupSlider (reverbSendChance, sendRandomGroup, "sendReverbChance", "Reverb chance");

    // ---- Sequencer page ----
    setupToggle (sequencerButton, sequencerGroup, "seqOn", "Sequencer");
    setupSlider (seqSteps, sequencerGroup, "seqSteps", "Steps");
    setupCombo (seqRate, sequencerGroup, "seqRate", "Step length");
    setupSlider (seqSwing, sequencerGroup, "seqSwing", "Swing");

    newPatternButton.setTitle ("New pattern");
    newPatternButton.setWantsKeyboardFocus (true);
    newPatternButton.onClick = [this]
    {
        audioProcessor.newPattern();
        announce ("New pattern made.");
    };
    generatorGroup.addAndMakeVisible (newPatternButton);
    setupSlider (genVariety, generatorGroup, "genVariety", "Variety");
    setupSlider (genRests, generatorGroup, "genRests", "Rests");
    setupSlider (genRepeats, generatorGroup, "genRepeats", "Repeats");
    setupSlider (genAccents, generatorGroup, "genAccents", "Accents");

    // ---- Loop page: the Loop settings play on both channels, or on the left one with Split channels on ----
    setupToggle (loopButton, loopGroup, "loop", "Loop chop");
    setupCombo (loopMode, loopGroup, "loopMode", "Mode");
    setupSlider (loopStart, loopGroup, "loopStart", "Start");
    setupSlider (loopEnd, loopGroup, "loopEnd", "End");
    setupSlider (loopCrossfade, loopGroup, "loopCrossfade", "Crossfade");
    setupSlider (loopShift, loopGroup, "loopShift", "Shift");
    setupToggle (loopSplitButton, loopGroup, "loopSplit", "Split channels");
    setupToggle (loopLinkButton, loopGroup, "loopLink", "Link channels");
    setupCombo (loopModeRight, loopRightGroup, "loopModeRight", "Mode");
    setupSlider (loopStartRight, loopRightGroup, "loopStartRight", "Start");
    setupSlider (loopEndRight, loopRightGroup, "loopEndRight", "End");
    setupSlider (loopCrossfadeRight, loopRightGroup, "loopCrossfadeRight", "Crossfade");
    setupSlider (loopShiftRight, loopRightGroup, "loopShiftRight", "Shift");

    for (auto* s : { &loopStart, &loopEnd, &loopCrossfade, &loopShift, &loopStartRight, &loopEndRight, &loopCrossfadeRight,
                     &loopShiftRight })
    {
        s->slider.step = 1.0;               // percent
        s->slider.pageStep = 10.0;
    }

    setupCombo (stretchMode, stretchGroup, "stretchMode", "Mode");
    setupSlider (sampleTempo, stretchGroup, "sampleTempo", "Sample tempo");
    setupSlider (stretchLength, stretchGroup, "stretchLength", "Length");
    setupSlider (stretchPitch, stretchGroup, "stretchPitch", "Pitch");

    // ---- Effects page ----
    setupToggle (delayButton, delayGroup, "delayOn", "Delay");
    setupSlider (delayAmount, delayGroup, "delayAmount", "Amount");
    setupCombo (delayTime, delayGroup, "delayTime", "Time");
    setupSlider (delayFeedback, delayGroup, "delayFeedback", "Feedback");
    setupToggle (delayFilterButton, delayGroup, "delayFilter", "Filter");
    setupToggle (delayPingPongButton, delayGroup, "delayPingPong", "Ping pong");
    setupToggle (reverbButton, reverbGroup, "reverbOn", "Reverb");
    setupSlider (reverbAmount, reverbGroup, "reverbAmount", "Amount");
    setupSlider (reverbTime, reverbGroup, "reverbTime", "Time");
    setupSlider (reverbLowCut, reverbGroup, "reverbLowCut", "Low cut");
    setupSlider (reverbHighCut, reverbGroup, "reverbHighCut", "High cut");
    setupCombo (reverbSlope, reverbGroup, "reverbSlope", "Slope");
    setupToggle (ottButton, ottGroup, "ottOn", "OTT");
    setupSlider (ottAmount, ottGroup, "ottAmount", "Amount");
    setupSlider (ottTime, ottGroup, "ottTime", "Time");
    setupSlider (gain, outputGroup, "gain", "Volume");
    setupSlider (highpass, outputGroup, "highpass", "Highpass");
    setupSlider (lowpass, outputGroup, "lowpass", "Lowpass");
    setupCombo (filterSlope, outputGroup, "filterSlope", "Slope");

    // On these rows a toggle takes the label's place.
    for (auto* s : { &chopTempo, &pitchEnv, &diffuseAmt, &disperseStages, &freezeMs, &scrambleWidth, &shiftHz,
                     &blurWidth, &cepFormant, &smearMs, &gateDb, &crushDb })
        s->label.setVisible (false);

    // Arrow and Page Up and Page Down step sizes. Sliders left at zero step by one and ten
    // percent of their length: the filters, the times and the percentages.
    slices.slider.step = 1.0;
    slices.slider.pageStep = 8.0;
    rootNote.slider.step = 1.0;
    rootNote.slider.pageStep = 12.0;       // one octave
    transpose.slider.step = 1.0;           // semitones
    transpose.slider.pageStep = 12.0;
    pitchEnv.slider.step = 1.0;
    pitchEnv.slider.pageStep = 12.0;
    chopTempo.slider.step = 1.0;           // BPM
    chopTempo.slider.pageStep = 10.0;
    sampleTempo.slider.step = 1.0;
    sampleTempo.slider.pageStep = 10.0;
    stretchLength.slider.step = 1.0;       // percent
    stretchLength.slider.pageStep = 10.0;
    stretchPitch.slider.step = 1.0;        // semitones
    stretchPitch.slider.pageStep = 12.0;
    gain.slider.step = 1.0;                // dB
    gain.slider.pageStep = 6.0;
    velocity.slider.pageStep = 10.0;       // percent
    mangleMix.slider.pageStep = 10.0;
    diffuseAmt.slider.pageStep = 10.0;
    freezeMix.slider.pageStep = 10.0;
    blurWidth.slider.pageStep = 1.0;       // semitones
    cepFormant.slider.step = 1.0;
    cepFormant.slider.pageStep = 3.0;
    cepEnvelope.slider.step = 1.0;         // percent of a 0 to 200 range
    cepFine.slider.step = 1.0;
    cepEnvelope.slider.pageStep = 10.0;
    cepFine.slider.pageStep = 10.0;
    cepDetail.slider.step = 0.1;           // ms
    cepDetail.slider.pageStep = 0.5;
    disperseStages.slider.step = 1.0;
    disperseStages.slider.pageStep = 8.0;
    scrambleWidth.slider.step = 1.0;
    scrambleWidth.slider.pageStep = 8.0;
    shiftHz.slider.step = 10.0;
    shiftHz.slider.pageStep = 100.0;
    gateDb.slider.step = 1.0;
    gateDb.slider.pageStep = 10.0;
    crushDb.slider.step = 1.0;
    crushDb.slider.pageStep = 3.0;
    effectsPerSlice.slider.step = 1.0;
    effectsPerSlice.slider.pageStep = 3.0;
    seqSteps.slider.step = 1.0;
    seqSteps.slider.pageStep = 4.0;
    for (auto* s : { &seqSwing, &genVariety, &genRests, &genRepeats, &genAccents, &delaySendChance, &reverbSendChance,
                     &delayAmount, &reverbAmount, &ottAmount, &ottTime })
        s->slider.pageStep = 10.0;          // percent
    delayFeedback.slider.step = 1.0;        // percent of a 0 to 90 range
    delayFeedback.slider.pageStep = 10.0;
    reverbTime.slider.step = 0.1;           // seconds
    reverbTime.slider.pageStep = 1.0;

    // ---- Groups ----
    addAndMakeVisible (pagesGroup);
    addAndMakeVisible (sampleGroup);

    for (int page = 0; page < QuickchopProcessor::numPages; ++page)
        for (auto& entry : pageGroups (page))
            addChildComponent (*entry.first);

    // Set last, so every slider, which is in place by now, makes its value box with this look and feel.
    lookAndFeel.setColourScheme (juce::LookAndFeel_V4::getMidnightColourScheme());
    lookAndFeel.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2b2b2b));
    lookAndFeel.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    setLookAndFeel (&lookAndFeel);

    setResizable (true, true);
    setResizeLimits (520, 1020, 1400, 1800);
    setSize (640, 1100);

    if (resizableCorner != nullptr)
        resizableCorner->setAccessible (false); // otherwise screen readers find an empty, unnamed group

    showPage (audioProcessor.lastEditorPage.load());
    startTimerHz (10);
}

QuickchopEditor::~QuickchopEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

std::unique_ptr<juce::AccessibilityHandler> QuickchopEditor::createAccessibilityHandler()
{
    // Ignored, so it adds no second Quickchop group inside the wrapper's (see the constructor).
    return createIgnoredAccessibilityHandler (*this);
}

void QuickchopEditor::setupSlider (SliderRow& row, juce::Component& group, const juce::String& paramId,
                                   const juce::String& title)
{
    row.label.setText (title, juce::dontSendNotification);
    row.label.setFont (juce::FontOptions (17.0f));
    row.label.setAccessible (false); // the slider itself carries the name
    group.addAndMakeVisible (row.label);

    // The value shows in the slider's own box. Return opens it to type a value.
    row.slider.setSliderStyle (juce::Slider::LinearHorizontal);
    row.slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 160, 28);
    row.slider.setTitle (title);
    row.slider.setWantsKeyboardFocus (true);
    group.addAndMakeVisible (row.slider);

    // The attachment also sets the default that Backspace, Delete and a double click return to.
    row.attachment = std::make_unique<juce::SliderParameterAttachment> (*audioProcessor.apvts.getParameter (paramId),
                                                                        row.slider, nullptr);
    row.slider.onContextMenu = [this, paramId, &row] (bool viaMouse) { showParameterMenu (paramId, row.slider, viaMouse); };
}

void QuickchopEditor::setupCombo (ComboRow& row, juce::Component& group, const juce::String& paramId,
                                  const juce::String& title)
{
    row.label.setText (title, juce::dontSendNotification);
    row.label.setFont (juce::FontOptions (17.0f));
    row.label.setAccessible (false);
    group.addAndMakeVisible (row.label);

    auto* param = dynamic_cast<juce::AudioParameterChoice*> (audioProcessor.apvts.getParameter (paramId));
    jassert (param != nullptr);

    row.box.addItemList (param->choices, 1);
    row.box.setTitle (title);
    row.box.setWantsKeyboardFocus (true);
    group.addAndMakeVisible (row.box);

    row.attachment = std::make_unique<juce::ComboBoxParameterAttachment> (*param, row.box, nullptr);
    row.box.onContextMenu = [this, paramId, &row] (bool viaMouse) { showParameterMenu (paramId, row.box, viaMouse); };
}

void QuickchopEditor::setupToggle (ParamToggle& button, juce::Component& group, const juce::String& paramId,
                                   const juce::String& title)
{
    button.setTitle (title);
    button.setButtonText (title);
    button.setWantsKeyboardFocus (true);
    group.addAndMakeVisible (button);
    toggleAttachments.push_back (std::make_unique<juce::ButtonParameterAttachment> (*audioProcessor.apvts.getParameter (paramId),
                                                                                    button, nullptr));
    button.onContextMenu = [this, paramId, &button] (bool viaMouse) { showParameterMenu (paramId, button, viaMouse); };
}

std::vector<std::pair<juce::Component*, int>> QuickchopEditor::pageGroups (int page)
{
    switch (page)
    {
        case 0:  return { { &slicingGroup, 5 }, { &playbackGroup, 4 }, { &ampGroup, 4 }, { &stretchGroup, 4 } };
        case 1:  return { { &mangleGroup, 3 }, { &diffuseGroup, 1 }, { &disperseGroup, 2 }, { &freezeGroup, 2 },
                          { &scrambleGroup, 1 }, { &shiftGroup, 1 }, { &blurGroup, 1 }, { &cepGroup, 4 },
                          { &smearGroup, 1 }, { &gateGroup, 1 }, { &crushGroup, 1 }, { &mirrorGroup, 1 } };
        case 2:  return { { &pitchEnvGroup, 2 }, { &lpEnvGroup, 4 } };
        case 3:  return { { &sliceRandomGroup, 2 }, { &effectRandomGroup, 4 }, { &includeGroup, (numMangleEffects + 1) / 2 },
                          { &sendRandomGroup, 3 } };
        case 4:  return { { &sequencerGroup, 4 }, { &stepEditor, 3 }, { &generatorGroup, 5 } };
        case 6:  return { { &loopGroup, 8 }, { &loopRightGroup, 5 } };
        default: return { { &delayGroup, 6 }, { &reverbGroup, 6 }, { &ottGroup, 3 }, { &outputGroup, 4 } };
    }
}

void QuickchopEditor::showPage (int page)
{
    currentPage = juce::jlimit (0, QuickchopProcessor::numPages - 1, page);
    audioProcessor.lastEditorPage = currentPage;

    for (int i = 0; i < QuickchopProcessor::numPages; ++i)
        for (auto& entry : pageGroups (i))
            entry.first->setVisible (i == currentPage);

    // The sample information shows on the main page only.
    infoLabel.setVisible (currentPage == 0);

    for (size_t i = 0; i < pageButtons.size(); ++i)
        pageButtons[i].setToggleState (pageOrder[i] == currentPage, juce::dontSendNotification);

    if (currentPage == 4)
        stepEditor.startWatching();
    else
        stepEditor.stopWatching();

    resized();
    timerCallback();
}

juce::Component* QuickchopEditor::groupJumpTarget (const juce::Component* from, int direction)
{
    std::vector<juce::Component*> groups { &pagesGroup, &sampleGroup };

    for (auto& entry : pageGroups (currentPage))
        groups.push_back (entry.first);

    const int n = (int) groups.size();
    int current = -1;

    for (int i = 0; i < n; ++i)
        if (from != nullptr && (groups[(size_t) i] == from || groups[(size_t) i]->isParentOf (from)))
            current = i;

    // From outside every group, period goes to the first group and comma to the last. A group with
    // nothing to focus, its controls all off, is passed over.
    juce::KeyboardFocusTraverser traverser;

    for (int tries = 1; tries <= n; ++tries)
    {
        const int index = current < 0 ? (direction > 0 ? tries - 1 : n - tries) : ((current + direction * tries) % n + n) % n;
        auto* group = groups[(size_t) index];

        if (group == &pagesGroup)
            for (size_t i = 0; i < pageButtons.size(); ++i)
                if (pageOrder[i] == currentPage)
                    return &pageButtons[i];

        if (group->getWantsKeyboardFocus())    // the step editor
            return group;

        if (auto* target = traverser.getDefaultComponent (group))
            return target;
    }

    return nullptr;
}

bool QuickchopEditor::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    const int code = k.getKeyCode();

    if (mods.isAltDown() && ! mods.isCommandDown() && ! mods.isCtrlDown() && ! mods.isShiftDown()
        && code >= '1' && code < '1' + QuickchopProcessor::numPages)
    {
        const int page = pageOrder[code - '1'];
        showPage (page);

        // To the first control of the page's first group, even when the focus is in that group already.
        if (auto* target = juce::KeyboardFocusTraverser().getDefaultComponent (pageGroups (page).front().first))
            target->grabKeyboardFocus();

        return true;
    }

    if (! mods.isAnyModifierKeyDown() && (code == ',' || code == '.'))
    {
        if (auto* target = groupJumpTarget (getCurrentlyFocusedComponent(), code == '.' ? 1 : -1))
            target->grabKeyboardFocus();

        return true;
    }

    return false;
}

void QuickchopEditor::announce (const juce::String& text)
{
    if (text.isNotEmpty())
        juce::AccessibilityHandler::postAnnouncement (text, juce::AccessibilityHandler::AnnouncementPriority::high);
}

void QuickchopEditor::showParameterMenu (const juce::String& paramId, juce::Component& source, bool viaMouse)
{
    auto* param = audioProcessor.apvts.getParameter (paramId);

    if (param == nullptr)
        return;

    // Start with the options the host offers for this parameter, such as showing its
    // automation envelope, then add our own entries.
    juce::PopupMenu menu;

    if (auto* host = getHostContext())
        if (auto hostMenu = host->getContextMenuForParameter (param))
            menu = hostMenu->getEquivalentPopupMenu();

    if (menu.getNumItems() > 0)
        menu.addSeparator();

    const auto name = param->getName (100);

    menu.addItem ("Reset " + name + " to default", [this, param, name]
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->getDefaultValue());
        param->endChangeGesture();
        announce (name + " reset to " + param->getCurrentValueAsText());
    });

    auto options = juce::PopupMenu::Options().withParentComponent (nullptr).withTargetComponent (&source);

    if (viaMouse)
        options = options.withTargetScreenArea (juce::Rectangle<int> (juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition()).expanded (1));

    menu.showMenuAsync (options);
}

void QuickchopEditor::showExportMenu()
{
    using Source = QuickchopProcessor::ExportSource;
    juce::PopupMenu menu;
    juce::Component::SafePointer<QuickchopEditor> safe (this);

    auto addExport = [&] (const char* text, Source source, bool asMidi)
    {
        menu.addItem (text, [safe, source, asMidi]
        {
            if (safe != nullptr)
                safe->announce (safe->audioProcessor.exportToClipboard (source, asMidi));
        });
    };

    addExport ("Copy slices as audio", Source::slices, false);
    addExport ("Copy pattern as audio", Source::pattern, false);
    addExport ("Copy slices as MIDI", Source::slices, true);
    addExport ("Copy pattern as MIDI", Source::pattern, true);
    menu.addSeparator();

    // VoiceOver reads no tick on a JUCE menu item, so the text gives the state.
    const bool tailsOn = audioProcessor.exportTailsOn();

    menu.addItem (tailsOn ? "Render tails: on" : "Render tails: off", [safe, tailsOn]
    {
        if (safe == nullptr)
            return;

        auto* tails = safe->audioProcessor.apvts.getParameter ("exportTails");
        tails->beginChangeGesture();
        tails->setValueNotifyingHost (tailsOn ? 0.0f : 1.0f);
        tails->endChangeGesture();
        safe->announce (tailsOn ? "Render tails off." : "Render tails on.");
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withParentComponent (nullptr).withTargetComponent (&exportButton));
}

void QuickchopEditor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a sample to slice",
                                                   audioProcessor.getStartDirectory(),
                                                   audioProcessor.getWildcard(),
                                                   true);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (file == juce::File())
                                  return;

                              juce::String msg;
                              audioProcessor.loadSample (file, msg);
                              announce (msg);
                          });
}

void QuickchopEditor::timerCallback()
{
    const auto info = audioProcessor.getSampleSummary();

    if (info != lastInfo)
    {
        lastInfo = info;
        infoLabel.setText (info, juce::dontSendNotification);
    }

    auto on = [this] (const char* id) { return audioProcessor.apvts.getRawParameterValue (id)->load() > 0.5f; };

    auto enable = [] (std::initializer_list<juce::Component*> components, bool enabled)
    {
        for (auto* c : components)
            c->setEnabled (enabled);
    };

    auto enableRows = [] (std::initializer_list<SliderRow*> rows, bool enabled)
    {
        for (auto* row : rows)
        {
            row->label.setEnabled (enabled);
            row->slider.setEnabled (enabled);
        }
    };

    // Only the controls that apply to the current grid mode are available.
    const bool tempoMode = audioProcessor.isTempoMode();
    enableRows ({ &slices }, ! tempoMode);
    enable ({ &division.label, &division.box, &followButton }, tempoMode);
    chopTempo.slider.setEnabled (tempoMode && ! on ("followHost"));

    const int stretch = juce::roundToInt (audioProcessor.apvts.getRawParameterValue ("stretchMode")->load());
    enableRows ({ &sampleTempo }, stretch == 1);
    enableRows ({ &stretchLength }, stretch == 2);

    // The loop settings apply only with Loop chop on, the right channel's only with Split channels on, and
    // with Link channels on the right channel has only its own mode. Ping pong has no seam to crossfade.
    const auto pingPong = [this] (const char* id)
    {
        return juce::roundToInt (audioProcessor.apvts.getRawParameterValue (id)->load()) == 2;
    };
    const bool loopOn = on ("loop");
    const bool split = loopOn && on ("loopSplit");
    const bool ownRegion = split && ! on ("loopLink");
    enable ({ &loopMode.label, &loopMode.box, &loopSplitButton }, loopOn);
    enableRows ({ &loopStart, &loopEnd, &loopShift }, loopOn);
    enableRows ({ &loopCrossfade }, loopOn && ! pingPong ("loopMode"));
    enable ({ &loopLinkButton, &loopModeRight.label, &loopModeRight.box }, split);
    enableRows ({ &loopStartRight, &loopEndRight, &loopShiftRight }, ownRegion);
    enableRows ({ &loopCrossfadeRight }, ownRegion && ! pingPong ("loopModeRight"));

    enableRows ({ &pitchEnv, &pitchEnvDecay }, on ("pitchEnv"));
    enableRows ({ &lpEnvCutoff, &lpEnvDecay }, on ("lpEnv"));
    enable ({ &lpEnvDirection.label, &lpEnvDirection.box }, on ("lpEnv"));

    enableRows ({ &diffuseAmt }, on ("diffuseOn"));
    enableRows ({ &disperseStages, &disperseFreq }, on ("disperseOn"));
    enableRows ({ &freezeMs, &freezeMix }, on ("freezeOn"));
    enableRows ({ &scrambleWidth }, on ("scrambleOn"));
    enableRows ({ &shiftHz }, on ("shiftOn"));
    enableRows ({ &blurWidth }, on ("blurOn"));
    enableRows ({ &cepFormant, &cepEnvelope, &cepFine, &cepDetail }, on ("cepOn"));
    enableRows ({ &smearMs }, on ("smearOn"));
    enableRows ({ &gateDb }, on ("gateOn"));
    enableRows ({ &crushDb }, on ("crushOn"));

    // Shown only while a render runs.
    mangleStatus.setVisible (audioProcessor.isMangleBusy());

    waveform.refresh();
}

void QuickchopEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black);
}

void QuickchopEditor::resized()
{
    constexpr int gap = 8, groupGap = 6, pad = 4, buttonH = 44;
    auto r = getLocalBounds().reduced (14);

    pagesGroup.setBounds (r.removeFromTop (38 + 2 * pad));
    r.removeFromTop (groupGap);

    {
        auto row = pagesGroup.getLocalBounds().reduced (pad);
        const int pageW = (row.getWidth() - (QuickchopProcessor::numPages - 1) * gap) / QuickchopProcessor::numPages;

        for (auto& b : pageButtons)
        {
            b.setBounds (&b == &pageButtons.back() ? row : row.removeFromLeft (pageW));
            row.removeFromLeft (gap);
        }
    }

    // The sample group: two rows of buttons, the waveform and, on the main page, the sample information.
    const int waveformH = juce::jmax (80, r.getHeight() / 8);
    const int infoH = currentPage == 0 ? 6 + 92 : 0;
    sampleGroup.setBounds (r.removeFromTop (2 * buttonH + gap + 10 + waveformH + infoH + 2 * pad));
    r.removeFromTop (groupGap);

    {
        auto area = sampleGroup.getLocalBounds().reduced (pad);
        auto row = area.removeFromTop (buttonH);
        const int half = (row.getWidth() - gap) / 2;
        loadButton.setBounds (row.removeFromLeft (half));
        clipboardButton.setBounds (row.removeFromRight (half));
        area.removeFromTop (gap);
        row = area.removeFromTop (buttonH);
        const int third = (row.getWidth() - 2 * gap) / 3;
        previousButton.setBounds (row.removeFromLeft (third));
        exportButton.setBounds (row.removeFromRight (third));
        row.removeFromLeft (gap);
        row.removeFromRight (gap);
        nextButton.setBounds (row);
        area.removeFromTop (10);
        waveform.setBounds (area.removeFromTop (waveformH));
        area.removeFromTop (6);
        infoLabel.setBounds (area.removeFromTop (92));
    }

    // The groups of the current page share the height left, in proportion to their rows.
    const auto groups = pageGroups (currentPage);
    int rows = 0;

    for (auto& [group, n] : groups)
        rows += n;

    const int rowH = juce::jlimit (28, 44, (r.getHeight() - (int) groups.size() * (2 * pad + groupGap)) / rows);
    const int labelW = juce::jmax (150, (r.getWidth() - 2 * pad) / 3);

    for (auto& [group, n] : groups)
    {
        group->setBounds (r.removeFromTop (n * rowH + 2 * pad));
        r.removeFromTop (groupGap);
    }

    auto rowsOf = [&] (ControlGroup& group) { return group.getLocalBounds().reduced (pad); };
    auto nextRow = [rowH] (juce::Rectangle<int>& area) { return area.removeFromTop (rowH).reduced (0, 3); };

    auto placeCombo = [&] (juce::Rectangle<int>& area, ComboRow& c)
    {
        auto row = nextRow (area);
        c.label.setBounds (row.removeFromLeft (labelW));
        c.box.setBounds (row);
    };

    // A slider row starts with its label, or with a toggle in the label's place.
    auto placeSlider = [&] (juce::Rectangle<int>& area, SliderRow& s, juce::Component* toggle = nullptr)
    {
        auto row = nextRow (area);
        (toggle != nullptr ? *toggle : s.label).setBounds (row.removeFromLeft (labelW));
        s.slider.setBounds (row);
    };

    if (currentPage == 0)
    {
        auto area = rowsOf (slicingGroup);
        placeCombo (area, gridMode);
        placeSlider (area, slices);
        placeCombo (area, division);
        placeSlider (area, chopTempo, &followButton);
        placeSlider (area, rootNote);

        area = rowsOf (playbackGroup);
        placeCombo (area, playMode);
        placeCombo (area, voiceMode);
        placeSlider (area, transpose);
        placeSlider (area, velocity);

        area = rowsOf (ampGroup);
        for (auto* s : { &attack, &decay, &sustain, &release })
            placeSlider (area, *s);

        area = rowsOf (stretchGroup);
        placeCombo (area, stretchMode);
        for (auto* s : { &sampleTempo, &stretchLength, &stretchPitch })
            placeSlider (area, *s);
    }
    else if (currentPage == 1)
    {
        auto area = rowsOf (mangleGroup);
        mangleStatus.setBounds (nextRow (area));
        placeSlider (area, mangleMix);
        placeCombo (area, spectralWindow);

        area = rowsOf (diffuseGroup);
        placeSlider (area, diffuseAmt, &diffuseOn);

        area = rowsOf (disperseGroup);
        placeSlider (area, disperseStages, &disperseOn);
        placeSlider (area, disperseFreq);

        area = rowsOf (freezeGroup);
        placeSlider (area, freezeMs, &freezeOn);
        placeSlider (area, freezeMix);

        area = rowsOf (scrambleGroup);
        placeSlider (area, scrambleWidth, &scrambleOn);

        area = rowsOf (shiftGroup);
        placeSlider (area, shiftHz, &shiftOn);

        area = rowsOf (blurGroup);
        placeSlider (area, blurWidth, &blurOn);

        area = rowsOf (cepGroup);
        placeSlider (area, cepFormant, &cepOn);
        for (auto* s : { &cepEnvelope, &cepFine, &cepDetail })
            placeSlider (area, *s);

        area = rowsOf (smearGroup);
        placeSlider (area, smearMs, &smearOn);

        area = rowsOf (gateGroup);
        placeSlider (area, gateDb, &gateOn);

        area = rowsOf (crushGroup);
        placeSlider (area, crushDb, &crushOn);

        area = rowsOf (mirrorGroup);
        mirrorOn.setBounds (nextRow (area));
    }
    else if (currentPage == 3)
    {
        // A toggle in the label's place, followed by the button that picks a new random choice.
        auto placeToggleButton = [&] (juce::Rectangle<int>& area, ParamToggle& toggle, juce::Button& button)
        {
            auto row = nextRow (area);
            toggle.setBounds (row.removeFromLeft (labelW));
            button.setBounds (row.removeFromLeft (juce::jmin (row.getWidth(), 220)));
        };

        auto area = rowsOf (sliceRandomGroup);
        placeToggleButton (area, shuffleButton, newShuffleButton);
        placeSlider (area, randomSliceChance);

        area = rowsOf (effectRandomGroup);
        placeToggleButton (area, effectRandomButton, newEffectsButton);
        placeSlider (area, effectsPerSlice);
        placeSlider (area, slicesWithEffects);
        placeSlider (area, settingVariation);

        // Two columns, filled row by row so Tab reads them in that order.
        area = rowsOf (includeGroup);
        const int columnW = area.getWidth() / 2;

        for (int i = 0; i < numMangleEffects; ++i)
            includeToggles[(size_t) i].setBounds (juce::Rectangle<int> (area.getX() + (i % 2) * columnW, area.getY() + (i / 2) * rowH,
                                                                       columnW, rowH).reduced (0, 3));

        area = rowsOf (sendRandomGroup);
        placeToggleButton (area, sendRandomButton, newSendsButton);
        placeSlider (area, delaySendChance);
        placeSlider (area, reverbSendChance);
    }
    else if (currentPage == 4)
    {
        auto area = rowsOf (sequencerGroup);
        sequencerButton.setBounds (nextRow (area));
        placeSlider (area, seqSteps);
        placeCombo (area, seqRate);
        placeSlider (area, seqSwing);

        area = rowsOf (generatorGroup);
        newPatternButton.setBounds (nextRow (area).removeFromLeft (juce::jmin (area.getWidth(), 220)));

        for (auto* s : { &genVariety, &genRests, &genRepeats, &genAccents })
            placeSlider (area, *s);
    }
    else if (currentPage == 6)
    {
        auto area = rowsOf (loopGroup);
        loopButton.setBounds (nextRow (area));
        placeCombo (area, loopMode);
        for (auto* s : { &loopStart, &loopEnd, &loopCrossfade, &loopShift })
            placeSlider (area, *s);
        loopSplitButton.setBounds (nextRow (area));
        loopLinkButton.setBounds (nextRow (area));

        area = rowsOf (loopRightGroup);
        placeCombo (area, loopModeRight);
        for (auto* s : { &loopStartRight, &loopEndRight, &loopCrossfadeRight, &loopShiftRight })
            placeSlider (area, *s);
    }
    else if (currentPage == 5)
    {
        auto area = rowsOf (delayGroup);
        delayButton.setBounds (nextRow (area));
        placeSlider (area, delayAmount);
        placeCombo (area, delayTime);
        placeSlider (area, delayFeedback);
        delayFilterButton.setBounds (nextRow (area));
        delayPingPongButton.setBounds (nextRow (area));

        area = rowsOf (reverbGroup);
        reverbButton.setBounds (nextRow (area));
        placeSlider (area, reverbAmount);
        placeSlider (area, reverbTime);
        placeSlider (area, reverbLowCut);
        placeSlider (area, reverbHighCut);
        placeCombo (area, reverbSlope);

        area = rowsOf (ottGroup);
        ottButton.setBounds (nextRow (area));
        placeSlider (area, ottAmount);
        placeSlider (area, ottTime);

        area = rowsOf (outputGroup);
        for (auto* s : { &gain, &highpass, &lowpass })
            placeSlider (area, *s);
        placeCombo (area, filterSlope);
    }
    else
    {
        auto area = rowsOf (pitchEnvGroup);
        placeSlider (area, pitchEnv, &pitchEnvButton);
        placeSlider (area, pitchEnvDecay);

        area = rowsOf (lpEnvGroup);
        lpEnvButton.setBounds (nextRow (area));
        placeCombo (area, lpEnvDirection);
        placeSlider (area, lpEnvCutoff);
        placeSlider (area, lpEnvDecay);
    }
}
