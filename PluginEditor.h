#pragma once
#include "PluginProcessor.h"

class DragFileTile : public juce::Component
{
public:
    DragFileTile() = default;
    void setFile(const juce::File& f) { file = f; repaint(); }
    void paint(juce::Graphics& g) override;
    void mouseDrag(const juce::MouseEvent& e) override;

private:
    juce::File file;
    bool dragging = false;
};

class YouTubeToTrackAudioProcessorEditor : public juce::AudioProcessorEditor,
                                           private juce::Timer
{
public:
    YouTubeToTrackAudioProcessorEditor (YouTubeToTrackAudioProcessor&);
    ~YouTubeToTrackAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void triggerFromClipboardOrInput();

    YouTubeToTrackAudioProcessor& audioProcessor;

    juce::TextEditor urlInput;
    juce::TextButton downloadButton { "Pobierz" };
    juce::Label statusLabel;
    juce::Label tempoLabel;
    juce::Label keyLabel;
    DragFileTile dragTile;

    bool autoTriggeredOnOpen = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (YouTubeToTrackAudioProcessorEditor)
};
