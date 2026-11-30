#include "PluginEditor.h"
#include <cmath>

YouTubeToTrackAudioProcessorEditor::YouTubeToTrackAudioProcessorEditor(YouTubeToTrackAudioProcessor& p)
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
    actionButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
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

YouTubeToTrackAudioProcessorEditor::~YouTubeToTrackAudioProcessorEditor()
{
    stopTimer();
}

void YouTubeToTrackAudioProcessorEditor::triggerDownloadFromInput()
{
    auto text = urlEditor.getText().trim();
    if (text.isNotEmpty())
        audioProcessor.startDownload(text);
}

void YouTubeToTrackAudioProcessorEditor::timerCallback()
{
    cachedState = audioProcessor.getStateSnapshot();
    actionButton.setEnabled(!cachedState.isBusy);
    urlEditor.setEnabled(!cachedState.isBusy);

    if (cachedState.isBusy)
        spinnerPhase += 0.14f;

    if (cachedState.isReady && cachedState.readyFile.existsAsFile())
        pulsePhase += 0.09f;
    else
        pulsePhase = 0.0f;

    auto mousePos = getMouseXYRelative();
    bool canDrag = cachedState.isReady && cachedState.readyFile.existsAsFile();
    bool nowHover = canDrag && dragZoneBounds.contains(mousePos);

    if (nowHover != isHoveringDragZone)
    {
        isHoveringDragZone = nowHover;
        setMouseCursor(isHoveringDragZone ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }
    else if (!canDrag && isHoveringDragZone)
    {
        isHoveringDragZone = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }

    repaint();
}

void YouTubeToTrackAudioProcessorEditor::paint(juce::Graphics& g)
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
    g.drawText("YOUTUBE TO TRACK", 22, 16, 260, 24, juce::Justification::left);

    g.setColour(juce::Colour(0xff7f859c));
    g.setFont(juce::FontOptions(11.5f));
    g.drawText("24-bit / 48 kHz WAV  |  Auto BPM & Key", 22, 38, 300, 16, juce::Justification::left);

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
        float hoverBoost = isHoveringDragZone ? 0.14f : 0.0f;

        auto fillCol = juce::Colour(0xff152b24).brighter(pulse * 0.12f + hoverBoost);
        auto borderCol = juce::Colour(0xff26d07c).withAlpha(0.55f + 0.45f * pulse);

        g.setColour(juce::Colour(0xff26d07c).withAlpha(0.08f + 0.08f * pulse));
        g.fillRoundedRectangle(dzFloat.expanded(2.0f), 11.5f);

        g.setColour(fillCol);
        g.fillRoundedRectangle(dzFloat, 10.0f);

        g.setColour(borderCol);
        g.drawRoundedRectangle(dzFloat, 10.0f, isHoveringDragZone ? 2.0f : 1.5f);

        g.setColour(juce::Colour(0xff26d07c));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("ZLAP I PRZECIAGNIJ DO DAW:", dragZoneBounds.getX() + 14, dragZoneBounds.getY() + 10, dragZoneBounds.getWidth() - 28, 16, juce::Justification::left);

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

void YouTubeToTrackAudioProcessorEditor::resized()
{
    urlEditor.setBounds(22, 68, getWidth() - 142, 36);
    actionButton.setBounds(getWidth() - 110, 68, 88, 36);
}

void YouTubeToTrackAudioProcessorEditor::mouseMove(const juce::MouseEvent& e)
{
    bool canDrag = cachedState.isReady && cachedState.readyFile.existsAsFile();
    bool nowHover = canDrag && dragZoneBounds.contains(e.getPosition());
    if (nowHover != isHoveringDragZone)
    {
        isHoveringDragZone = nowHover;
        setMouseCursor(isHoveringDragZone ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void YouTubeToTrackAudioProcessorEditor::mouseExit(const juce::MouseEvent&)
{
    if (isHoveringDragZone)
    {
        isHoveringDragZone = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void YouTubeToTrackAudioProcessorEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (cachedState.isReady && cachedState.readyFile.existsAsFile())
    {
        if (dragZoneBounds.contains(e.getMouseDownPosition()) && e.getDistanceFromDragStart() > 4)
        {
            juce::StringArray files;
            files.add(cachedState.readyFile.getFullPathName());
            performExternalDragDropOfFiles(files, false, this);
        }
    }
}
