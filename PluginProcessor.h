#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

class YouTubeZapierdalaczAudioProcessor : public juce::AudioProcessor
{
public:
    struct StateSnapshot
    {
        juce::String statusText { "Gotowy - wklej link lub upusc plik audio" };
        bool isBusy { false };
        bool isReady { false };
        juce::String bpmText { "-" };
        juce::String keyText { "-" };
        juce::File readyFile;
    };

    YouTubeZapierdalaczAudioProcessor();
    ~YouTubeZapierdalaczAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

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
    StateSnapshot getStateSnapshot() const;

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

    juce::File getBinDirectory() const;
    juce::File getOutputDirectory() const;

    void updateState(const juce::String& status, bool busy, bool ready,
                     const juce::String& bpm = {}, const juce::String& key = {},
                     const juce::File& file = {});

    WorkerThread worker;
    mutable juce::CriticalSection stateLock;
    StateSnapshot currentState;

    juce::String pendingUrl;
    juce::File pendingLocalFile;
    bool hasPendingDownload { false };
    bool hasPendingLocalAnalysis { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeZapierdalaczAudioProcessor)
};
