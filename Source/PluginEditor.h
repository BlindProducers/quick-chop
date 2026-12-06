#pragma once

#include "PluginProcessor.h"
#include "StepEditor.h"

//==============================================================================
// Purely visual aid for sighted users. Hidden from screen readers.
class WaveformView : public juce::Component
{
public:
    explicit WaveformView (QuickchopProcessor& p);
    void paint (juce::Graphics&) override;

    // Repaints when the sample, the slice grid or the played slice has changed.
    void refresh();

private:
    void rebuildPeaks (const SampleData& s, int width);

    QuickchopProcessor& processor;
    std::shared_ptr<const SampleData> cachedFor;
    int cachedWidth = 0;
    std::vector<std::pair<float, float>> peaks;

    const SampleData* shownSample = nullptr;
    int shownCount = -1, shownSlice = -2;
    double shownLength = -1.0;
};

//==============================================================================
// Controls bound to a plugin parameter. They add a context menu that can be opened
// with a right click (Control click on a Mac) or with Shift+F10. The slider exposes
// a "show menu" action to screen readers such as VoiceOver.
template <class Base>
class ParamControl : public Base
{
public:
    // The argument is true when the menu was opened with the mouse.
    std::function<void (bool)> onContextMenu;

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            swallowing = true;
            if (onContextMenu)
                onContextMenu (true);
            return;
        }

        swallowing = false;
        Base::mouseDown (e);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! swallowing)
            Base::mouseDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (swallowing)
        {
            swallowing = false;
            return;
        }

        Base::mouseUp (e);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::F10Key && k.getModifiers().isShiftDown()
            && ! k.getModifiers().isCtrlDown() && ! k.getModifiers().isAltDown())
        {
            if (onContextMenu)
                onContextMenu (false);
            return true;
        }

        return Base::keyPressed (k);
    }

private:
    bool swallowing = false;
};

// Keys: arrows move one step, Shift with an arrow a tenth of a step, Page Up and Page Down
// a page step. Home and End go to the ends, Backspace and Delete reset to the default, and
// Return opens the value box to type a value. VoiceOver's own adjust actions also move one step.
class ParamSlider : public ParamControl<juce::Slider>
{
public:
    // Amount the arrow keys change the value by. Zero means one percent of the slider
    // length, which suits sliders with a skewed range such as frequencies and times.
    double step = 0.0;

    // Amount Page Up and Page Down change the value by. Zero means ten percent of the
    // slider length.
    double pageStep = 0.0;

    bool keyPressed (const juce::KeyPress& k) override;
    void lookAndFeelChanged() override;
    void enablementChanged() override;

    // Value change of one arrow key step up from the current value.
    double stepSize();

protected:
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    double steppedValue (double valueStep, double lengthFraction, double direction);
    void setKeyboardValue (double newValue);
    void keepValueBoxOutOfTabOrder();
};

using ParamCombo = ParamControl<juce::ComboBox>;
using ParamToggle = ParamControl<juce::ToggleButton>;

//==============================================================================
// A named group of related controls, such as one envelope or one effect. Screen readers
// present it as a group. Tab moves through its controls as if they sat in the editor.
class ControlGroup : public juce::Component
{
public:
    explicit ControlGroup (const juce::String& name);
    void paint (juce::Graphics&) override;

protected:
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
};

// Gives every slider's value box the editor's font, names the field VoiceOver reads while a
// value is typed, and returns the focus to the slider afterwards.
class QuickchopLookAndFeel : public juce::LookAndFeel_V4
{
public:
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

//==============================================================================
class QuickchopEditor : public juce::AudioProcessorEditor,
                        private juce::Timer
{
public:
    explicit QuickchopEditor (QuickchopProcessor&);
    ~QuickchopEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Comma and period move to the first control of the previous and next group. Option 1 to 6
    // open the pages, in the order of their buttons, and move to the page's first control.
    bool keyPressed (const juce::KeyPress&) override;

    // Where comma (-1) or period (1) moves the focus from the given component: the first control
    // of the group before or after it, or in the page group the current page's button.
    juce::Component* groupJumpTarget (const juce::Component* from, int direction);

private:
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void timerCallback() override;
    void chooseFile();
    void announce (const juce::String& text);
    void showParameterMenu (const juce::String& paramId, juce::Component& source, bool viaMouse);
    void showExportMenu();
    void showPage (int page);

    // The groups of a page, top to bottom, each with its number of rows. Each is a ControlGroup, or
    // the step editor, which screen readers present as a group of its own.
    std::vector<std::pair<juce::Component*, int>> pageGroups (int page);

    struct SliderRow
    {
        juce::Label label;
        ParamSlider slider;
        std::unique_ptr<juce::SliderParameterAttachment> attachment;
    };

    struct ComboRow
    {
        juce::Label label;
        ParamCombo box;
        std::unique_ptr<juce::ComboBoxParameterAttachment> attachment;
    };

    void setupSlider (SliderRow& row, juce::Component& group, const juce::String& paramId, const juce::String& title);
    void setupCombo (ComboRow& row, juce::Component& group, const juce::String& paramId, const juce::String& title);
    void setupToggle (ParamToggle& button, juce::Component& group, const juce::String& paramId, const juce::String& title);

    QuickchopProcessor& audioProcessor;
    QuickchopLookAndFeel lookAndFeel;

    // Page buttons from left to right, and the page each one shows (0 main, 1 mangle, 2 movement,
    // 3 random, 4 sequencer, 5 effects, 6 loop, the numbers saved in projects).
    static constexpr int pageOrder[QuickchopProcessor::numPages] = { 0, 6, 2, 1, 3, 4, 5 };
    std::array<juce::TextButton, QuickchopProcessor::numPages> pageButtons;
    int currentPage = 0;

    ControlGroup pagesGroup { "Pages" }, sampleGroup { "Sample" }, slicingGroup { "Slicing" }, playbackGroup { "Playback" },
                 ampGroup { "Amp envelope" }, stretchGroup { "Stretch" }, outputGroup { "Output" },
                 pitchEnvGroup { "Pitch envelope" }, lpEnvGroup { "Lowpass envelope" },
                 mangleGroup { "Mangle" }, diffuseGroup { "Phase diffuse" }, disperseGroup { "Disperse" },
                 freezeGroup { "Spectral freeze" }, scrambleGroup { "Bin scramble" }, shiftGroup { "Bin shift" },
                 blurGroup { "Frequency blur" }, cepGroup { "Cepstral timbre" }, smearGroup { "Spectral smear" },
                 gateGroup { "Spectral gate" }, crushGroup { "Spectral crush" }, mirrorGroup { "Spectral mirror" },
                 sliceRandomGroup { "Slice randomizer" }, effectRandomGroup { "Effect randomizer" },
                 includeGroup { "Included effects" }, sendRandomGroup { "Send randomizer" },
                 sequencerGroup { "Sequencer" }, generatorGroup { "Pattern generator" },
                 delayGroup { "Delay" }, reverbGroup { "Reverb" }, ottGroup { "OTT" },
                 loopGroup { "Loop" }, loopRightGroup { "Right channel" };

    // Sample
    juce::TextButton loadButton { "Load sample" };
    juce::TextButton clipboardButton { "Load from clipboard" };
    juce::TextButton previousButton { "Previous sample" };
    juce::TextButton nextButton { "Next sample" };
    juce::TextButton exportButton { "Export" };
    WaveformView waveform;
    juce::Label infoLabel;

    // Main page
    ComboRow gridMode, division, playMode, voiceMode;
    SliderRow slices, chopTempo, rootNote, transpose, velocity, attack, decay, sustain, release,
              sampleTempo, stretchLength, stretchPitch;
    ComboRow stretchMode;
    ParamToggle followButton;

    // Loop page
    ParamToggle loopButton, loopSplitButton, loopLinkButton;
    ComboRow loopMode, loopModeRight;
    SliderRow loopStart, loopEnd, loopCrossfade, loopShift, loopStartRight, loopEndRight, loopCrossfadeRight, loopShiftRight;

    // Movement page
    ParamToggle pitchEnvButton, lpEnvButton;
    SliderRow pitchEnv, pitchEnvDecay, lpEnvCutoff, lpEnvDecay;
    ComboRow lpEnvDirection;

    // Mangle page
    juce::Label mangleStatus;
    ComboRow spectralWindow;
    SliderRow mangleMix, diffuseAmt, disperseStages, disperseFreq, freezeMs, freezeMix, scrambleWidth, shiftHz,
              blurWidth, cepFormant, cepEnvelope, cepFine, cepDetail, smearMs, gateDb, crushDb;
    ParamToggle diffuseOn, disperseOn, freezeOn, scrambleOn, shiftOn, blurOn, cepOn, smearOn, gateOn, crushOn, mirrorOn;

    // Random page
    ParamToggle shuffleButton, effectRandomButton;
    juce::TextButton newShuffleButton { "New shuffle" }, newEffectsButton { "New random effects" };
    SliderRow randomSliceChance, effectsPerSlice, slicesWithEffects, settingVariation;
    std::array<ParamToggle, numMangleEffects> includeToggles;
    ParamToggle sendRandomButton;
    juce::TextButton newSendsButton { "New random sends" };
    SliderRow delaySendChance, reverbSendChance;

    // Sequencer page
    ParamToggle sequencerButton;
    SliderRow seqSteps, seqSwing, genVariety, genRests, genRepeats, genAccents;
    ComboRow seqRate;
    StepEditor stepEditor;
    juce::TextButton newPatternButton { "New pattern" };

    // Effects page
    ParamToggle delayButton, delayFilterButton, delayPingPongButton, reverbButton, ottButton;
    SliderRow delayAmount, delayFeedback, reverbAmount, reverbTime, reverbLowCut, reverbHighCut, ottAmount, ottTime,
              gain, highpass, lowpass;
    ComboRow delayTime, reverbSlope, filterSlope;

    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> toggleAttachments;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::String lastInfo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QuickchopEditor)
};
