#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class YouTubeZapierdalaczAudioProcessorEditor : public juce::AudioProcessorEditor,
                                                public juce::DragAndDropContainer,
                                                public juce::FileDragAndDropTarget,
                                                private juce::Timer
{
public:
    explicit YouTubeZapierdalaczAudioProcessorEditor(YouTubeZapierdalaczAudioProcessor&);
    ~YouTubeZapierdalaczAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray& files, int x, int y) override;
    void fileDragExit(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void triggerDownload();

    YouTubeZapierdalaczAudioProcessor& audioProcessor;

    juce::TextEditor urlInput;
    juce::TextButton downloadButton { "POBIERZ" };

    juce::Rectangle<int> dragAreaBounds;
    YouTubeZapierdalaczAudioProcessor::StateSnapshot cachedState;
    bool dragStartedInGesture { false };
    bool isHoveringDragZone { false };
    bool isFileDraggedOver { false };
    float pulsePhase { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeZapierdalaczAudioProcessorEditor)
};
