#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class YouTubeToTrackAudioProcessorEditor : public juce::AudioProcessorEditor,
                                           public juce::DragAndDropContainer,
                                           private juce::Timer
{
public:
    explicit YouTubeToTrackAudioProcessorEditor (YouTubeToTrackAudioProcessor&);
    ~YouTubeToTrackAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDrag (const juce::MouseEvent& event) override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    YouTubeToTrackAudioProcessor& audioProcessor;

    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::TextEditor urlEditor;
    juce::TextButton pasteButton { "Wklej i Pobierz" };
    juce::TextButton downloadButton { "Pobierz" };

    juce::Label statusLabel;
    juce::Label tempoLabel;
    juce::Label keyLabel;
    juce::Label dragTileLabel;
    juce::Label brandLabel;

    juce::Rectangle<int> infoCardBounds;
    juce::Rectangle<int> dragTileBounds;

    juce::String currentReadyFile;
    bool isDragHovered = false;
    bool isBusyNow = false;
    float spinnerAngle = 0.0f;

    void startDownloadFromUI (const juce::String& url);
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (YouTubeToTrackAudioProcessorEditor)
};
