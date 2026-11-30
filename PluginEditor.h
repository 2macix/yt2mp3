#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class YouTubeZapierdalaczAudioProcessorEditor : public juce::AudioProcessorEditor,
                                                public juce::DragAndDropContainer,
                                                private juce::Timer
{
public:
    explicit YouTubeZapierdalaczAudioProcessorEditor(YouTubeZapierdalaczAudioProcessor&);
    ~YouTubeZapierdalaczAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void triggerDownloadFromInput();

    YouTubeZapierdalaczAudioProcessor& audioProcessor;
    YouTubeZapierdalaczAudioProcessor::StateSnapshot cachedState;

    juce::TextEditor urlEditor;
    juce::TextButton actionButton;
    juce::Rectangle<int> dragZoneBounds;
    float spinnerPhase { 0.0f };
    float pulsePhase { 0.0f };
    bool isHoveringDragZone { false };
    bool dragStartedInGesture { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeZapierdalaczAudioProcessorEditor)
};
