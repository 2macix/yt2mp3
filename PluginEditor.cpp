#include "PluginProcessor.h"
#include "PluginEditor.h"

YouTubeToTrackAudioProcessorEditor::YouTubeToTrackAudioProcessorEditor (YouTubeToTrackAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setSize (520, 340);

    titleLabel.setText ("YOUTUBE TO TRACK", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xfff4f4f8));
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("24-BIT / 48 KHZ WAV  •  AUTO BPM & KEY", juce::dontSendNotification);
    subtitleLabel.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    subtitleLabel.setColour (juce::Label::textColourId, juce::Colour (0xff7e8299));
    subtitleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (subtitleLabel);

    urlEditor.setMultiLine (false);
    urlEditor.setReturnKeyStartsNewLine (false);
    urlEditor.setTextToShowWhenEmpty ("Wklej link z YouTube / SoundCloud...", juce::Colour (0xff6e7285));
    urlEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff181a24));
    urlEditor.setColour (juce::TextEditor::textColourId, juce::Colour (0xfff2f3f7));
    urlEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff2b2e40));
    urlEditor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff7c5cff));
    urlEditor.setFont (juce::FontOptions (13.5f));
    urlEditor.onReturnKey = [this] { startDownloadFromUI (urlEditor.getText()); };
    addAndMakeVisible (urlEditor);

    pasteButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff7c5cff));
    pasteButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff6747eb));
    pasteButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    pasteButton.onClick = [this]
    {
        auto clip = juce::SystemClipboard::getTextFromClipboard().trim();
        if (clip.startsWithIgnoreCase ("http://") || clip.startsWithIgnoreCase ("https://"))
        {
            urlEditor.setText (clip, false);
            startDownloadFromUI (clip);
            juce::SystemClipboard::copyTextToClipboard (clip);
        }
        else if (urlEditor.getText().trim().isNotEmpty())
        {
            startDownloadFromUI (urlEditor.getText());
        }
    };
    addAndMakeVisible (pasteButton);

    downloadButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff252838));
    downloadButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffd5d8e6));
    downloadButton.onClick = [this] { startDownloadFromUI (urlEditor.getText()); };
    addAndMakeVisible (downloadButton);

    statusLabel.setText ("Gotowy.", juce::dontSendNotification);
    statusLabel.setFont (juce::FontOptions (13.0f));
    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb4b8cc));
    statusLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (statusLabel);

    tempoLabel.setText ("TEMPO: -", juce::dontSendNotification);
    tempoLabel.setFont (juce::FontOptions (14.5f, juce::Font::bold));
    tempoLabel.setColour (juce::Label::textColourId, juce::Colour (0xff38e89e));
    tempoLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (tempoLabel);

    keyLabel.setText ("TONACJA: -", juce::dontSendNotification);
    keyLabel.setFont (juce::FontOptions (14.5f, juce::Font::bold));
    keyLabel.setColour (juce::Label::textColourId, juce::Colour (0xff64b5ff));
    keyLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (keyLabel);

    dragTileLabel.setText ("Tutaj pojawi sie gotowy plik WAV do przeciagniecia do DAW", juce::dontSendNotification);
    dragTileLabel.setFont (juce::FontOptions (13.5f, juce::Font::bold));
    dragTileLabel.setColour (juce::Label::textColourId, juce::Colour (0xff6e738a));
    dragTileLabel.setJustificationType (juce::Justification::centred);
    dragTileLabel.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (dragTileLabel);

    brandLabel.setText ("FFsociety", juce::dontSendNotification);
    brandLabel.setFont (juce::FontOptions (11.5f, juce::Font::bold));
    brandLabel.setColour (juce::Label::textColourId, juce::Colour (0xff565b73));
    brandLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (brandLabel);

    auto initialClip = juce::SystemClipboard::getTextFromClipboard().trim();
    if (initialClip.startsWithIgnoreCase ("http://") || initialClip.startsWithIgnoreCase ("https://"))
        urlEditor.setText (initialClip, false);

    startTimerHz (20);
}

YouTubeToTrackAudioProcessorEditor::~YouTubeToTrackAudioProcessorEditor()
{
    stopTimer();
}

void YouTubeToTrackAudioProcessorEditor::startDownloadFromUI (const juce::String& url)
{
    auto text = url.trim();
    if (text.isEmpty())
        text = juce::SystemClipboard::getTextFromClipboard().trim();

    if (text.isNotEmpty())
    {
        urlEditor.setText (text, false);
        audioProcessor.startDownload (text);
    }
}

void YouTubeToTrackAudioProcessorEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient bgGrad (juce::Colour (0xff12131c), 0.0f, 0.0f,
                                 juce::Colour (0xff0b0c12), 0.0f, (float) getHeight(), false);
    g.setGradientFill (bgGrad);
    g.fillAll();

    g.setColour (juce::Colour (0xff7c5cff));
    g.fillRect (0, 0, getWidth(), 3);

    g.setColour (juce::Colour (0xff171924));
    g.fillRoundedRectangle (infoCardBounds.toFloat(), 10.0f);
    g.setColour (juce::Colour (0xff272a3d));
    g.drawRoundedRectangle (infoCardBounds.toFloat(), 10.0f, 1.0f);

    auto midX = infoCardBounds.getCentreX();
    g.setColour (juce::Colour (0xff272a3d));
    g.drawLine ((float) midX, (float) infoCardBounds.getY() + 10.0f,
                (float) midX, (float) infoCardBounds.getBottom() - 10.0f, 1.0f);

    bool hasFile = currentReadyFile.isNotEmpty();
    auto tileRect = dragTileBounds.toFloat();

    if (hasFile)
    {
        juce::ColourGradient tileGrad (juce::Colour (0xff16382b), tileRect.getX(), tileRect.getY(),
                                       juce::Colour (0xff112b22), tileRect.getRight(), tileRect.getBottom(), false);
        g.setGradientFill (tileGrad);
        g.fillRoundedRectangle (tileRect, 12.0f);

        g.setColour (juce::Colour (0xff38e89e));
        g.drawRoundedRectangle (tileRect, 12.0f, 1.8f);
    }
    else
    {
        g.setColour (juce::Colour (0xff141620));
        g.fillRoundedRectangle (tileRect, 12.0f);

        g.setColour (juce::Colour (0xff26293b));
        g.drawRoundedRectangle (tileRect, 12.0f, 1.2f);
    }

    if (isBusyNow)
    {
        auto cx = (float) getWidth() - 34.0f;
        auto cy = 34.0f;
        juce::Path arc;
        arc.addCentredArc (cx, cy, 9.0f, 9.0f, 0.0f, spinnerAngle, spinnerAngle + 4.2f, true);
        g.setColour (juce::Colour (0xff7c5cff));
        g.strokePath (arc, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void YouTubeToTrackAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (22, 18);

    auto header = area.removeFromTop (44);
    titleLabel.setBounds (header.removeFromTop (24));
    subtitleLabel.setBounds (header.removeFromTop (18));

    area.removeFromTop (12);

    auto inputRow = area.removeFromTop (36);
    downloadButton.setBounds (inputRow.removeFromRight (84));
    inputRow.removeFromRight (8);
    pasteButton.setBounds (inputRow.removeFromRight (126));
    inputRow.removeFromRight (8);
    urlEditor.setBounds (inputRow);

    area.removeFromTop (14);

    statusLabel.setBounds (area.removeFromTop (22));

    area.removeFromTop (10);

    infoCardBounds = area.removeFromTop (52);
    auto cardInner = infoCardBounds.reduced (8, 4);
    tempoLabel.setBounds (cardInner.removeFromLeft (cardInner.getWidth() / 2));
    keyLabel.setBounds (cardInner);

    area.removeFromTop (14);

    auto footer = area.removeFromBottom (18);
    brandLabel.setBounds (footer);

    area.removeFromBottom (6);
    dragTileBounds = area;
    dragTileLabel.setBounds (dragTileBounds.reduced (14, 8));
}

void YouTubeToTrackAudioProcessorEditor::timerCallback()
{
    auto state = audioProcessor.getStateSnapshot();

    isBusyNow = state.isBusy;
    if (isBusyNow)
        spinnerAngle += 0.35f;

    pasteButton.setEnabled (! state.isBusy);
    downloadButton.setEnabled (! state.isBusy);

    statusLabel.setText (state.statusText, juce::dontSendNotification);
    tempoLabel.setText ("TEMPO: " + state.tempoText, juce::dontSendNotification);
    keyLabel.setText ("TONACJA: " + state.keyText, juce::dontSendNotification);

    if (state.readyFilePath.isNotEmpty() && juce::File (state.readyFilePath).existsAsFile())
    {
        currentReadyFile = state.readyFilePath;
        dragTileLabel.setText ("PRZECIAGNIJ DO DAW:  " + state.readyFileName, juce::dontSendNotification);
        dragTileLabel.setColour (juce::Label::textColourId, juce::Colour (0xff7affc6));
        dragTileLabel.setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }
    else
    {
        currentReadyFile = {};
        dragTileLabel.setText (state.isBusy
            ? "Trwa przetwarzanie pliku WAV..."
            : "Tutaj pojawi sie gotowy plik WAV do przeciagniecia do DAW", juce::dontSendNotification);
        dragTileLabel.setColour (juce::Label::textColourId, juce::Colour (0xff6e738a));
        dragTileLabel.setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    repaint();
}

void YouTubeToTrackAudioProcessorEditor::mouseDown (const juce::MouseEvent& event)
{
    if (currentReadyFile.isNotEmpty() && dragTileBounds.contains (event.getPosition()))
    {
        juce::StringArray files;
        files.add (currentReadyFile);
        performExternalDragDropOfFiles (files, false, this);
    }
}

void YouTubeToTrackAudioProcessorEditor::mouseDrag (const juce::MouseEvent& event)
{
    if (currentReadyFile.isNotEmpty() && dragTileBounds.contains (event.getMouseDownPosition()))
    {
        juce::StringArray files;
        files.add (currentReadyFile);
        performExternalDragDropOfFiles (files, false, this);
    }
}
