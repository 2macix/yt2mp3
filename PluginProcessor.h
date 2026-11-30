#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

class YouTubeZapierdalaczAudioProcessor : public juce::AudioProcessor
{
public:
    struct StateSnapshot
    {
        juce::String statusText { "Gotowy - wklej link z YouTube" };
        bool isBusy { false };
        bool isReady { false };
        juce::String bpmText { "-" };
        juce::String keyText { "-" };
        juce::String detuneText;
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

    juce::File getBinDirectory() const;
    juce::File getOutputDirectory() const;

    void ensureToolsInstalled();
    void processDownloadJob(const juce::String& url);
    void updateState(const juce::String& status, bool busy, bool ready,
                     const juce::String& bpm = {}, const juce::String& key = {},
                     const juce::String& detune = {}, const juce::File& file = {});

    mutable juce::CriticalSection stateLock;
    StateSnapshot currentState;
    juce::String pendingUrl;
    bool hasPendingJob { false };

    WorkerThread worker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(YouTubeZapierdalaczAudioProcessor)
};
