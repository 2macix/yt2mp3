#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class YouTubeToTrackAudioProcessorEditor : public juce::AudioProcessorEditor,
                                           private juce::Timer
{
public:
    explicit YouTubeToTrackAudioProcessorEditor(YouTubeToTrackAudioProcessor&);
    ~YouTubeToTrackAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void triggerDownloadFromInput();

    YouTubeToTrackAudioProcessor& audioProcessor;

    juce::TextEditor urlEditor;
    juce::TextButton actionButton;

    YouTubeToTrackAudioProcessor::StateSnapshot cachedState;
    juce::Rectangle<int> dragZoneBounds;

    float spinnerPhase = 0.0f;
    float pulsePhase = 0.0f;
    bool isHoveringDragZone = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeToTrackAudioProcessorEditor)
};
