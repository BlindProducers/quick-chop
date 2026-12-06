#pragma once

#include "PluginProcessor.h"

// The sequencer's step editor: a single keyboard stop that shows and edits the pattern. Screen
// readers read where the cursor is as its description, and it speaks the result of every key.
//
// Left and Right move one step, Home and End to the first and last step. Up and Down change the
// step's slice, and Down from the first slice makes a rest. Page Up and Page Down change the
// velocity by 10, with Shift by 1. R adds a hit to the step and Shift R removes one. Delete and
// Backspace make the step a rest. Other keys, such as comma, period and Space, pass on.
class StepEditor : public juce::Component,
                   private juce::Timer
{
public:
    explicit StepEditor (QuickchopProcessor&);

    // Follows the pattern, the step count and the playing step while the editor is on screen.
    void startWatching();
    void stopWatching();

    juce::String statusText() const;
    const juce::String& getLastAnnouncement() const noexcept { return lastAnnouncement; }

    bool keyPressed (const juce::KeyPress&) override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

private:
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void timerCallback() override;
    void announce (const juce::String& text);
    void edit (const PatternStep& step, const juce::String& change);
    juce::String stepText (int index, int sliceCount) const;
    juce::Rectangle<int> cellBounds (int index, int steps) const;

    QuickchopProcessor& processor;
    int cursor = 0;     // the step being edited
    int shownVersion = -1, shownPlaying = -2, shownSteps = -1, shownSlices = -1;
    juce::String lastAnnouncement;
};
