#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>

class YouTubeZapierdalaczAudioProcessor : public juce::AudioProcessor
{
public:
    struct StateSnapshot
    {
        juce::String statusText { "Gotowy - wklej link lub upusc plik audio" };
        juce::String bpmText { "-" };
        juce::String keyText { "-" };
        bool isBusy { false };
        bool isReady { false };
        float progress { 0.0f };
        juce::File readyFile;
    };

    YouTubeZapierdalaczAudioProcessor();
    ~YouTubeZapierdalaczAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioSampleBuffer&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    void startDownload(const juce::String& rawUrl);
    void analyzeLocalFile(const juce::File& file);
    void setProgressStatus(const juce::String& status, float progressVal);
    StateSnapshot getStateSnapshot() const;

    juce::File getBinDirectory() const;
    juce::File getOutputDirectory() const;

private:
    class WorkerThread : public juce::Thread
    {
    public:
        explicit WorkerThread(YouTubeZapierdalaczAudioProcessor& p);
        void run() override;
    private:
        YouTubeZapierdalaczAudioProcessor& processor;
    };

    void ensureToolsInstalled();
    void processDownloadJob(const juce::String& url);
    void processLocalAnalysisJob(const juce::File& file);
    void updateState(const juce::String& status, bool busy, bool ready,
                     float progressVal = 0.0f,
                     const juce::String& bpm = {}, const juce::String& key = {},
                     const juce::File& file = {});

    mutable juce::CriticalSection stateLock;
    StateSnapshot currentState;
    juce::String pendingUrl;
    bool hasPendingDownload { false };
    juce::File pendingLocalFile;
    bool hasPendingLocalAnalysis { false };

    WorkerThread worker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeZapierdalaczAudioProcessor)
};
