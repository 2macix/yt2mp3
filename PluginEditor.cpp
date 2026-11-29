#include "PluginProcessor.h"
#include "PluginEditor.h"

YouTubeToTrackAudioProcessorEditor::YouTubeToTrackAudioProcessorEditor (YouTubeToTrackAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setSize (440, 320);

    titleLabel.setText ("YouTube to Track", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (titleLabel);

    urlEditor.setMultiLine (false);
    urlEditor.setReturnKeyStartsNewLine (false);
    urlEditor.setTextToShowWhenEmpty ("Wklej link z YouTube lub SoundCloud...", juce::Colours::grey);
    urlEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff252528));
    urlEditor.setColour (juce::TextEditor::textColourId, juce::Colours::white);
    urlEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3f3f46));
    urlEditor.onReturnKey = [this] { startDownloadFromUI(); };
    addAndMakeVisible (urlEditor);

    pasteButton.setButtonText ("Schowek");
    pasteButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff333338));
    pasteButton.onClick = [this]
    {
        auto clip = juce::SystemClipboard::getTextFromClipboard().trim();
        if (clip.isNotEmpty())
        {
            urlEditor.setText (clip, false);
            startDownloadFromUI();
        }
    };
    addAndMakeVisible (pasteButton);

    downloadButton.setButtonText ("Pobierz");
    downloadButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2563eb));
    downloadButton.onClick = [this] { startDownloadFromUI(); };
    addAndMakeVisible (downloadButton);

    statusLabel.setText ("Gotowy", juce::dontSendNotification);
    statusLabel.setFont (juce::FontOptions (14.0f));
    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa1a1aa));
    statusLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (statusLabel);

    tempoLabel.setText ("", juce::dontSendNotification);
    tempoLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    tempoLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    tempoLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (tempoLabel);

    keyLabel.setText ("", juce::dontSendNotification);
    keyLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    keyLabel.setColour (juce::Colours::white);
    keyLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (keyLabel);

    dragTileLabel.setText ("", juce::dontSendNotification);
    dragTileLabel.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    dragTileLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff16a34a));
    dragTileLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    dragTileLabel.setJustificationType (juce::Justification::centred);
    dragTileLabel.setInterceptsMouseClicks (false, false);
    dragTileLabel.setVisible (false);
    addAndMakeVisible (dragTileLabel);

    auto initialClip = juce::SystemClipboard::getTextFromClipboard().trim();
    if (initialClip.containsIgnoreCase ("youtube.com") || initialClip.containsIgnoreCase ("youtu.be") || initialClip.containsIgnoreCase ("soundcloud.com"))
    {
        urlEditor.setText (initialClip, false);
    }

    startTimerHz (10);
}

YouTubeToTrackAudioProcessorEditor::~YouTubeToTrackAudioProcessorEditor()
{
    stopTimer();
}

void YouTubeToTrackAudioProcessorEditor::startDownloadFromUI()
{
    auto text = urlEditor.getText().trim();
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
    g.fillAll (juce::Colour (0xff18181b));

    if (dragTileLabel.isVisible())
    {
        g.setColour (juce::Colour (0xff22c55e));
        g.drawRoundedRectangle (dragTileBounds.toFloat(), 6.0f, 1.5f);
    }
}

void YouTubeToTrackAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (18);

    titleLabel.setBounds (area.removeFromTop (28));
    area.removeFromTop (12);

    auto inputRow = area.removeFromTop (32);
    downloadButton.setBounds (inputRow.removeFromRight (84));
    inputRow.removeFromRight (6);
    pasteButton.setBounds (inputRow.removeFromRight (76));
    inputRow.removeFromRight (6);
    urlEditor.setBounds (inputRow);

    area.removeFromTop (16);
    statusLabel.setBounds (area.removeFromTop (24));

    area.removeFromTop (10);
    tempoLabel.setBounds (area.removeFromTop (24));
    keyLabel.setBounds (area.removeFromTop (24));

    area.removeFromTop (14);
    dragTileBounds = area.removeFromTop (48);
    dragTileLabel.setBounds (dragTileBounds);
}

void YouTubeToTrackAudioProcessorEditor::timerCallback()
{
    auto state = audioProcessor.getStateSnapshot();

    statusLabel.setText (state.statusMessage, juce::dontSendNotification);
    downloadButton.setEnabled (! state.isBusy);
    pasteButton.setEnabled (! state.isBusy);

    if (state.detectedBpm > 0)
        tempoLabel.setText ("Tempo: " + juce::String (state.detectedBpm) + " BPM", juce::dontSendNotification);
    else
        tempoLabel.setText ("", juce::dontSendNotification);

    if (state.detectedKey.isNotEmpty() || state.detectedDetune.isNotEmpty())
    {
        juce::String keyText = state.detectedKey.isNotEmpty() ? state.detectedKey : "x";
        if (state.detectedDetune.isNotEmpty())
            keyText += " (" + state.detectedDetune + ")";
        keyLabel.setText ("Tonacja: " + keyText, juce::dontSendNotification);
    }
    else
    {
        keyLabel.setText ("", juce::dontSendNotification);
    }

    if (state.readyFile.existsAsFile())
    {
        currentReadyFile = state.readyFile;
        dragTileLabel.setText ("Przeciagnij do DAW: " + currentReadyFile.getFileName(), juce::dontSendNotification);
        dragTileLabel.setVisible (true);
    }
    else
    {
        currentReadyFile = juce::File();
        dragTileLabel.setVisible (false);
    }

    repaint();
}

void YouTubeToTrackAudioProcessorEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (currentReadyFile.existsAsFile() && dragTileBounds.contains (e.getMouseDownPosition()))
    {
        if (e.getDistanceFromDragStart() > 4)
        {
            juce::StringArray files;
            files.add (currentReadyFile.getFullPathName());
            performExternalDragDropOfFiles (files, false);
        }
    }
}
