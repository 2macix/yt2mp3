#include "PluginEditor.h"
#include <cmath>

YouTubeZapierdalaczAudioProcessorEditor::YouTubeZapierdalaczAudioProcessorEditor(YouTubeZapierdalaczAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    setSize(480, 320);

    urlEditor.setMultiLine(false);
    urlEditor.setReturnKeyStartsNewLine(false);
    urlEditor.setScrollbarsShown(false);
    urlEditor.setCaretVisible(true);
    urlEditor.setPopupMenuEnabled(true);
    urlEditor.setTextToShowWhenEmpty("Wklej link z YouTube / SoundCloud...", juce::Colour(0xff6b7085));
    urlEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff1a1c26));
    urlEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
    urlEditor.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff2e3244));
    urlEditor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff7c5cff));
    urlEditor.setFont(juce::FontOptions(14.0f));
    urlEditor.onReturnKey = [this] { triggerDownloadFromInput(); };
    addAndMakeVisible(urlEditor);

    actionButton.setButtonText("POBIERZ");
    actionButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff7c5cff));
    actionButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff6546e8));
    actionButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    actionButton.onClick = [this]
    {
        if (urlEditor.getText().trim().isEmpty())
        {
            auto clip = juce::SystemClipboard::getTextFromClipboard().trim();
            if (clip.startsWithIgnoreCase("http://") || clip.startsWithIgnoreCase("https://"))
                urlEditor.setText(clip, false);
        }
        triggerDownloadFromInput();
    };
    addAndMakeVisible(actionButton);

    auto clip = juce::SystemClipboard::getTextFromClipboard().trim();
    if (clip.startsWithIgnoreCase("http://") || clip.startsWithIgnoreCase("https://"))
    {
        urlEditor.setText(clip, false);
        triggerDownloadFromInput();
    }

    startTimerHz(30);
}

YouTubeZapierdalaczAudioProcessorEditor::~YouTubeZapierdalaczAudioProcessorEditor()
{
    stopTimer();
}

void YouTubeZapierdalaczAudioProcessorEditor::triggerDownloadFromInput()
{
    auto text = urlEditor.getText().trim();
    if (text.isNotEmpty())
        audioProcessor.startDownload(text);
}

void YouTubeZapierdalaczAudioProcessorEditor::timerCallback()
{
    cachedState = audioProcessor.getStateSnapshot();
    actionButton.setEnabled(!cachedState.isBusy);
    urlEditor.setEnabled(!cachedState.isBusy);

    if (cachedState.isBusy)
        spinnerPhase += 0.16f;

    if (cachedState.isReady && cachedState.readyFile.existsAsFile())
        pulsePhase += 0.14f;
    else
        pulsePhase = 0.0f;

    repaint();
}

void YouTubeZapierdalaczAudioProcessorEditor::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    juce::ColourGradient bgGrad(juce::Colour(0xff12131c), 0.0f, 0.0f,
                                juce::Colour(0xff0b0c12), 0.0f, bounds.getBottom(), false);
    g.setGradientFill(bgGrad);
    g.fillAll();

    g.setColour(juce::Colour(0xff7c5cff));
    g.fillRect(0.0f, 0.0f, bounds.getWidth(), 3.0f);

    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("YOUTUBE ZAPIERDALACZ", 22, 16, 300, 24, juce::Justification::left);

    g.setColour(juce::Colour(0xff7f859c));
    g.setFont(juce::FontOptions(11.5f));
    g.drawText("24-bit / 48 kHz WAV", 22, 38, 300, 16, juce::Justification::left);

    auto statusDotArea = juce::Rectangle<float>(bounds.getWidth() - 38.0f, 22.0f, 16.0f, 16.0f);
    if (cachedState.isBusy)
    {
        g.setColour(juce::Colour(0xff7c5cff));
        juce::Path arc;
        arc.addCentredArc(statusDotArea.getCentreX(), statusDotArea.getCentreY(), 7.0f, 7.0f,
                          0.0f, spinnerPhase, spinnerPhase + 4.2f, true);
        g.strokePath(arc, juce::PathStrokeType(2.2f));
    }
    else
    {
        g.setColour(cachedState.isReady ? juce::Colour(0xff26d07c) : juce::Colour(0xff4a4f66));
        g.fillEllipse(statusDotArea.reduced(4.0f));
    }

    auto cardArea = juce::Rectangle<float>(22.0f, 118.0f, bounds.getWidth() - 44.0f, 86.0f);
    g.setColour(juce::Colour(0xff171924));
    g.fillRoundedRectangle(cardArea, 10.0f);
    g.setColour(juce::Colour(0xff272b3b));
    g.drawRoundedRectangle(cardArea, 10.0f, 1.0f);

    auto halfW = cardArea.getWidth() * 0.5f;
    g.setColour(juce::Colour(0xff252838));
    g.drawLine(cardArea.getX() + halfW, cardArea.getY() + 14.0f,
               cardArea.getX() + halfW, cardArea.getBottom() - 14.0f, 1.0f);

    g.setColour(juce::Colour(0xff7f859c));
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText("TEMPO", (int)cardArea.getX() + 16, (int)cardArea.getY() + 14, (int)halfW - 24, 16, juce::Justification::left);
    g.drawText("TONACJA", (int)(cardArea.getX() + halfW) + 16, (int)cardArea.getY() + 14, (int)halfW - 24, 16, juce::Justification::left);

    g.setColour(cachedState.isReady ? juce::Colour(0xff26d07c) : juce::Colours::white);
    g.setFont(juce::FontOptions(21.0f, juce::Font::bold));
    g.drawText(cachedState.bpmText, (int)cardArea.getX() + 16, (int)cardArea.getY() + 36, (int)halfW - 24, 32, juce::Justification::left);

    g.setColour(cachedState.isReady ? juce::Colour(0xff64b5ff) : juce::Colours::white);
    g.drawText(cachedState.keyText, (int)(cardArea.getX() + halfW) + 16, (int)cardArea.getY() + 36, (int)halfW - 24, 32, juce::Justification::left);

    dragZoneBounds = juce::Rectangle<int>(22, 218, getWidth() - 44, 64);
    auto dzFloat = dragZoneBounds.toFloat();

    if (cachedState.isReady && cachedState.readyFile.existsAsFile())
    {
        float pulse = 0.5f + 0.5f * std::sin(pulsePhase);
        auto baseBg = juce::Colour(0xff132a22);
        auto brightBg = juce::Colour(0xff1e4d3b);
        auto fillCol = baseBg.interpolatedWith(brightBg, isHoveringDragZone ? 1.0f : pulse);

        auto baseBorder = juce::Colour(0xff1d9c5e);
        auto brightBorder = juce::Colour(0xff52ffaa);
        auto borderCol = baseBorder.interpolatedWith(brightBorder, isHoveringDragZone ? 1.0f : pulse);

        g.setColour(fillCol);
        g.fillRoundedRectangle(dzFloat, 10.0f);
        g.setColour(borderCol);
        g.drawRoundedRectangle(dzFloat, 10.0f, isHoveringDragZone ? 2.4f : (1.5f + 0.9f * pulse));

        g.setColour(brightBorder);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("PRZECIAGNIJ DO DAW:", dragZoneBounds.getX() + 14, dragZoneBounds.getY() + 10, dragZoneBounds.getWidth() - 28, 16, juce::Justification::left);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
        g.drawText(cachedState.readyFile.getFileName(), dragZoneBounds.getX() + 14, dragZoneBounds.getY() + 29, dragZoneBounds.getWidth() - 28, 22, juce::Justification::left, true);
    }
    else
    {
        g.setColour(juce::Colour(0xff141620));
        g.fillRoundedRectangle(dzFloat, 10.0f);
        g.setColour(juce::Colour(0xff242736));
        g.drawRoundedRectangle(dzFloat, 10.0f, 1.0f);

        g.setColour(juce::Colour(0xff8e94ab));
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(cachedState.statusText, dragZoneBounds, juce::Justification::centred, true);
    }

    g.setColour(juce::Colour(0xff5b6078));
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText("FFsociety", getWidth() - 100, getHeight() - 24, 78, 16, juce::Justification::right);
}

void YouTubeZapierdalaczAudioProcessorEditor::resized()
{
    urlEditor.setBounds(22, 68, getWidth() - 142, 36);
    actionButton.setBounds(getWidth() - 110, 68, 88, 36);
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (dragStartedInGesture)
        return;

    if (cachedState.isReady && cachedState.readyFile.existsAsFile())
    {
        if (dragZoneBounds.contains(e.getMouseDownPosition()) && e.getDistanceFromDragStart() > 5)
        {
            dragStartedInGesture = true;
            juce::StringArray files;
            files.add(cachedState.readyFile.getFullPathName());
            performExternalDragDropOfFiles(files, false, this);
        }
    }
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseUp(const juce::MouseEvent&)
{
    dragStartedInGesture = false;
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseMove(const juce::MouseEvent& e)
{
    bool canDrag = cachedState.isReady && cachedState.readyFile.existsAsFile()
                   && dragZoneBounds.contains(e.getPosition());

    if (canDrag != isHoveringDragZone)
    {
        isHoveringDragZone = canDrag;
        setMouseCursor(canDrag ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void YouTubeZapierdalaczAudioProcessorEditor::mouseExit(const juce::MouseEvent&)
{
    dragStartedInGesture = false;
    if (isHoveringDragZone)
    {
        isHoveringDragZone = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}
