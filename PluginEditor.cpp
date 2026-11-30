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
    urlEditor.setTextToShowWhenEmpty("Wklej link z YouTube / SoundCloud...", juce::Colour(0xff8e94ab));
    urlEditor.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff171924));
    urlEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
    urlEditor.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff272b3b));
    urlEditor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff7c5cff));
    urlEditor.setFont(juce::FontOptions(14.0f));
    urlEditor.onReturnKey = [this] { triggerDownloadFromInput(); };
    addAndMakeVisible(urlEditor);

    actionButton.setButtonText("POBIERZ");
    actionButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff171924));
    actionButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff242838));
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
        spinnerPhase += 0.14f;

    if (cachedState.isReady)
        pulsePhase += 0.09f;
    else
        pulsePhase = 0.0f;

    repaint();
}

void YouTubeZapierdalaczAudioProcessorEditor::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();

    // Tlo w dokladnym odcieniu ze zdjecia (#e4e3ad -> #d8d79e)
    juce::ColourGradient bgGrad(juce::Colour(0xffe4e3ad), 0.0f, 0.0f,
                                juce::Colour(0xffd8d79e), 0.0f, bounds.getBottom(), false);
    g.setGradientFill(bgGrad);
    g.fillAll();

    // Ciemny pasek akcentu u gory dopasowany do kafelkow
    g.setColour(juce::Colour(0xff171924));
    g.fillRect(0.0f, 0.0f, bounds.getWidth(), 3.0f);

    // Tytul i podtytul w ciemnym graficie dla idealnego kontrastu na zoltym tle
    g.setColour(juce::Colour(0xff171924));
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("YOUTUBE ZAPIERDALACZ", 22, 16, 300, 24, juce::Justification::left);

    g.setColour(juce::Colour(0xff4a4f38));
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
    g.drawText("24-bit / 48 kHz WAV", 22, 38, 300, 16, juce::Justification::left);

    // Wskaznik statusu w prawym gornym rogu
    auto statusDotArea = juce::Rectangle<float>(bounds.getWidth() - 38.0f, 22.0f, 16.0f, 16.0f);
    if (cachedState.isBusy)
    {
        g.setColour(juce::Colour(0xff171924));
        juce::Path arc;
        arc.addCentredArc(statusDotArea.getCentreX(), statusDotArea.getCentreY(), 7.0f, 7.0f,
                          0.0f, spinnerPhase, spinnerPhase + 4.2f, true);
        g.strokePath(arc, juce::PathStrokeType(2.2f));
    }
    else
    {
        g.setColour(cachedState.isReady ? juce::Colour(0xff1d9e5e) : juce::Colour(0xff6b7054));
        g.fillEllipse(statusDotArea.reduced(4.0f));
    }

    // Ciemna karta BPM / TONACJA
    auto cardArea = juce::Rectangle<float>(22.0f, 118.0f, bounds.getWidth() - 44.0f, 86.0f);
    g.setColour(juce::Colour(0xff171924));
    g.fillRoundedRectangle(cardArea, 10.0f);
    g.setColour(juce::Colour(0xff272b3b));
    g.drawRoundedRectangle(cardArea, 10.0f, 1.0f);

    auto halfW = cardArea.getWidth() * 0.5f;
    g.setColour(juce::Colour(0xff252838));
    g.drawLine(cardArea.getX() + halfW, cardArea.getY() + 14.0f,
               cardArea.getX() + halfW, cardArea.getBottom() - 14.0f, 1.0f);

    g.setColour(juce::Colour(0xff8e94ab));
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText("TEMPO", (int)cardArea.getX() + 16, (int)cardArea.getY() + 14, (int)halfW - 24, 16, juce::Justification::left);
    g.drawText("TONACJA", (int)(cardArea.getX() + halfW) + 16, (int)cardArea.getY() + 14, (int)halfW - 24, 16, juce::Justification::left);

    g.setColour(cachedState.isReady ? juce::Colour(0xff26d07c) : juce::Colours::white);
    g.setFont(juce::FontOptions(21.0f, juce::Font::bold));
    g.drawText(cachedState.bpmText, (int)cardArea.getX() + 16, (int)cardArea.getY() + 36, (int)halfW - 24, 32, juce::Justification::left);

    g.setColour(cachedState.isReady ? juce::Colour(0xff64b5ff) : juce::Colours::white);
    g.drawText(cachedState.keyText, (int)(cardArea.getX() + halfW) + 16, (int)cardArea.getY() + 36, (int)halfW - 24, 32, juce::Justification::left);

    // Kafelek Drag & Drop na dole
    dragZoneBounds = juce::Rectangle<int>(22, 218, getWidth() - 44, 64);
    auto dzFloat = dragZoneBounds.toFloat();

    if (cachedState.isReady && cachedState.readyFile.existsAsFile())
    {
        float pulse = 0.5f + 0.5f * std::sin(pulsePhase);
        float hoverBoost = isHoveringDragZone ? 0.14f : 0.0f;

        auto fillCol = juce::Colour(0xff171924).brighter(0.04f * pulse + hoverBoost);
        auto borderCol = juce::Colour(0xff26d07c).interpolatedWith(juce::Colours::white, 0.25f * pulse + hoverBoost);

        g.setColour(fillCol);
        g.fillRoundedRectangle(dzFloat, 10.0f);
        g.setColour(borderCol);
        g.drawRoundedRectangle(dzFloat, 10.0f, isHoveringDragZone ? 2.2f : (1.4f + 0.6f * pulse));

        g.setColour(juce::Colour(0xff26d07c));
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawText("PRZECIAGNIJ DO DAW:", dragZoneBounds.getX() + 14, dragZoneBounds.getY() + 10, dragZoneBounds.getWidth() - 28, 16, juce::Justification::left);

        g.setColour(juce::Colours::white);
        g.setFont(juce::FontOptions(13.5f, juce::Font::bold));
        g.drawText(cachedState.readyFile.getFileName(), dragZoneBounds.getX() + 14, dragZoneBounds.getY() + 29, dragZoneBounds.getWidth() - 28, 22, juce::Justification::left, true);
    }
    else
    {
        g.setColour(juce::Colour(0xff171924));
        g.fillRoundedRectangle(dzFloat, 10.0f);
        g.setColour(juce::Colour(0xff272b3b));
        g.drawRoundedRectangle(dzFloat, 10.0f, 1.0f);

        g.setColour(juce::Colour(0xff8e94ab));
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(cachedState.statusText, dragZoneBounds, juce::Justification::centred, true);
    }

    // Podpis FFsociety w prawym dolnym rogu
    g.setColour(juce::Colour(0xff3d422e));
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
    bool canDrag = cachedState.isReady && cachedState.readyFile.existsAsFile();
    bool nowHover = canDrag && dragZoneBounds.contains(e.getPosition());

    if (nowHover != isHoveringDragZone)
    {
        isHoveringDragZone = nowHover;
        setMouseCursor(isHoveringDragZone ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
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
