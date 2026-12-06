#include "StepEditor.h"

namespace
{
    constexpr int statusHeight = 28;
    constexpr int stepsPerRow = 16;

    juce::String hitsText (int hits) { return juce::String (hits) + (hits == 1 ? " hit" : " hits"); }
}

StepEditor::StepEditor (QuickchopProcessor& p) : processor (p)
{
    setTitle ("Step editor");
    setWantsKeyboardFocus (true);
}

void StepEditor::startWatching()
{
    timerCallback();
    startTimerHz (30);
}

void StepEditor::stopWatching()
{
    stopTimer();
}

void StepEditor::timerCallback()
{
    const int version = processor.getPatternVersion();
    const int playing = processor.getPlayingStep();
    const int steps = processor.getSequencerSteps();
    const int slices = processor.getPatternSliceCount();

    if (version == shownVersion && playing == shownPlaying && steps == shownSteps && slices == shownSlices)
        return;

    shownVersion = version;
    shownPlaying = playing;
    shownSteps = steps;
    shownSlices = slices;
    cursor = juce::jmin (cursor, steps - 1);   // the cursor stays on its step unless the pattern got shorter
    repaint();
}

// A step's slice wraps around the slice count, as the sequencer plays it.
juce::String StepEditor::stepText (int index, int sliceCount) const
{
    const auto s = processor.getPatternStep (index);

    if (s.isRest())
        return "rest";

    auto text = "slice " + juce::String (s.slice % sliceCount + 1) + ", velocity " + juce::String (s.velocity) + "%";
    return s.hits > 1 ? text + ", " + hitsText (s.hits) : text;
}

juce::String StepEditor::statusText() const
{
    const int steps = processor.getSequencerSteps();
    const int index = juce::jmin (cursor, steps - 1);
    return "Step " + juce::String (index + 1) + " of " + juce::String (steps) + ", "
           + stepText (index, processor.getPatternSliceCount());
}

void StepEditor::announce (const juce::String& text)
{
    lastAnnouncement = text;

    // Keys reach the editor only while it is on screen. The headless tests press them off screen, silently.
    if (isShowing())
        juce::AccessibilityHandler::postAnnouncement (text, juce::AccessibilityHandler::AnnouncementPriority::high);
}

void StepEditor::edit (const PatternStep& step, const juce::String& change)
{
    // At a limit nothing changes, and the host is not told of a change.
    if (step != processor.getPatternStep (cursor))
        processor.setPatternStep (cursor, step);

    repaint();
    announce (change + ", step " + juce::String (cursor + 1));
}

bool StepEditor::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();

    // Command, Control and Option keys belong to the host and to the editor's page shortcuts.
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;

    const bool shift = mods.isShiftDown();
    const int code = k.getKeyCode();
    const int steps = processor.getSequencerSteps();
    cursor = juce::jlimit (0, steps - 1, cursor);
    const auto step = processor.getPatternStep (cursor);

    auto moveTo = [&] (int index)
    {
        cursor = juce::jlimit (0, steps - 1, index);
        repaint();
        announce (statusText());
        return true;
    };

    if (code == juce::KeyPress::leftKey)   return moveTo (cursor - 1);
    if (code == juce::KeyPress::rightKey)  return moveTo (cursor + 1);
    if (code == juce::KeyPress::homeKey)   return moveTo (0);
    if (code == juce::KeyPress::endKey)    return moveTo (steps - 1);

    if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        // A rest sits below the first slice.
        const int count = processor.getPatternSliceCount();
        auto changed = step;
        changed.slice = juce::jlimit (-1, count - 1, (step.isRest() ? -1 : step.slice % count) + (code == juce::KeyPress::upKey ? 1 : -1));
        edit (changed, changed.isRest() ? juce::String ("Rest") : "Slice " + juce::String (changed.slice + 1));
        return true;
    }

    const bool velocityKey = code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey;
    const bool hitsKey = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code) == 'r';

    if ((velocityKey || hitsKey) && step.isRest())
    {
        announce ("Rest, step " + juce::String (cursor + 1));
        return true;
    }

    if (velocityKey)
    {
        auto changed = step;
        changed.velocity = juce::jlimit (1, 100, step.velocity + (code == juce::KeyPress::pageUpKey ? 1 : -1) * (shift ? 1 : 10));
        edit (changed, "Velocity " + juce::String (changed.velocity) + "%");
        return true;
    }

    if (hitsKey)
    {
        auto changed = step;
        changed.hits = juce::jlimit (1, 4, step.hits + (shift ? -1 : 1));
        edit (changed, hitsText (changed.hits));
        return true;
    }

    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
    {
        auto changed = step;
        changed.slice = -1;
        edit (changed, "Rest");
        return true;
    }

    return false;
}

juce::Rectangle<int> StepEditor::cellBounds (int index, int steps) const
{
    auto area = getLocalBounds().withTrimmedTop (statusHeight).reduced (6);
    const int rows = steps > stepsPerRow ? 2 : 1;
    const int w = area.getWidth() / stepsPerRow;
    const int h = area.getHeight() / rows;
    return { area.getX() + (index % stepsPerRow) * w, area.getY() + (index / stepsPerRow) * h, w, h };
}

void StepEditor::mouseDown (const juce::MouseEvent& e)
{
    const int steps = processor.getSequencerSteps();

    for (int i = 0; i < steps; ++i)
        if (cellBounds (i, steps).contains (e.getPosition()))
            cursor = i;

    grabKeyboardFocus();
    repaint();
}

void StepEditor::paint (juce::Graphics& g)
{
    const bool focused = hasKeyboardFocus (false);
    auto bounds = getLocalBounds();
    g.fillAll (juce::Colour (0xff151515));
    g.setColour (focused ? juce::Colour (0xff5b9bd5) : juce::Colour (0xff3a3a3a));
    g.drawRect (bounds, focused ? 2 : 1);

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (17.0f));
    g.drawText (statusText(), bounds.removeFromTop (statusHeight).reduced (8, 0), juce::Justification::centredLeft, true);

    const int steps = processor.getSequencerSteps();
    const int slices = processor.getPatternSliceCount();
    const int playing = processor.getPlayingStep();
    g.setFont (juce::FontOptions (13.0f));

    for (int i = 0; i < steps; ++i)
    {
        auto cell = cellBounds (i, steps).reduced (1);
        const auto s = processor.getPatternStep (i);

        // Each beat of four steps starts a little lighter; the playing step is lit.
        g.setColour (i == playing ? juce::Colour (0xff7a6420) : juce::Colour (i % 4 == 0 ? 0xff2c2c2c : 0xff222222));
        g.fillRect (cell);

        if (! s.isRest())
        {
            auto inner = cell.reduced (2);
            auto label = inner.removeFromTop (16);
            g.setColour (juce::Colour (0xff3d6fb0));
            g.fillRect (inner.removeFromBottom (juce::roundToInt ((float) inner.getHeight() * (float) s.velocity * 0.01f)));
            g.setColour (juce::Colours::white);
            g.drawText (juce::String (s.slice % slices + 1), label, juce::Justification::centred, false);

            // One mark per extra hit, across the bottom of the cell.
            for (int h = 1; h < s.hits; ++h)
                g.fillRect (cell.getX() + 3 + (h - 1) * 6, cell.getBottom() - 6, 4, 4);
        }

        if (i == cursor)
        {
            g.setColour (focused ? juce::Colours::white : juce::Colours::grey);
            g.drawRect (cell, 2);
        }
    }
}

std::unique_ptr<juce::AccessibilityHandler> StepEditor::createAccessibilityHandler()
{
    // A group whose description is the status, so a screen reader says where the cursor is when the
    // editor gets the focus.
    class Handler final : public juce::AccessibilityHandler
    {
    public:
        explicit Handler (StepEditor& e) : juce::AccessibilityHandler (e, juce::AccessibilityRole::group), editor (e) {}
        juce::String getDescription() const override { return editor.statusText(); }

    private:
        StepEditor& editor;
    };

    return std::make_unique<Handler> (*this);
}
