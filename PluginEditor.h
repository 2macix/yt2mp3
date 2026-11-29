#pragma once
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

private:
    void timerCallback() override;
    void triggerDownloadFromInput();

    YouTubeToTrackAudioProcessor& audioProcessor;

    juce::TextEditor urlEditor;
    juce::TextButton actionButton;
    juce::Rectangle<int> dragZoneBounds;

    YouTubeToTrackAudioProcessor::StateSnapshot cachedState;
    float spinnerPhase { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeToTrackAudioProcessorEditor)
};
