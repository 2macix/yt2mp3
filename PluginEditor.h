#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class YouTubeToTrackAudioProcessorEditor : public juce::AudioProcessorEditor,
                                           public juce::DragAndDropContainer,
                                           private juce::Timer
{
public:
    explicit YouTubeToTrackAudioProcessorEditor(YouTubeToTrackAudioProcessor&);
    ~YouTubeToTrackAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    void timerCallback() override;
    void triggerDownloadFromInput();

    YouTubeToTrackAudioProcessor& audioProcessor;
    YouTubeToTrackAudioProcessor::StateSnapshot cachedState;

    juce::TextEditor urlEditor;
    juce::TextButton actionButton;
    juce::Rectangle<int> dragZoneBounds;

    float spinnerPhase = 0.0f;
    float pulsePhase = 0.0f;
    bool isHoveringDragZone = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeToTrackAudioProcessorEditor)
};
