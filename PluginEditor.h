#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

typedef decltype(((juce::Component*) nullptr)->getBounds()) IntRect;

class UrlTextEditor : public juce::TextEditor
{
public:
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& event) override;
};

class ZaqrwiaczYtScAudioProcessorEditor : public juce::AudioProcessorEditor,
                                          public juce::FileDragAndDropTarget,
                                          private juce::Timer
{
public:
    explicit ZaqrwiaczYtScAudioProcessorEditor(ZaqrwiaczYtScAudioProcessor&);
    ~ZaqrwiaczYtScAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    bool keyPressed(const juce::KeyPress& key) override;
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

    ZaqrwiaczYtScAudioProcessor& audioProcessor;

    UrlTextEditor urlInput;
    juce::TextButton downloadButton { "POBIERZ" };

    IntRect dragAreaBounds;
    bool isFileDraggedOver { false };
    bool isHoveringDragZone { false };
    bool dragStartedInGesture { false };
    float pulsePhase { 0.0f };
    float displayedProgress { 0.0f };

    ZaqrwiaczYtScAudioProcessor::StateSnapshot cachedState;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ZaqrwiaczYtScAudioProcessorEditor)
};
