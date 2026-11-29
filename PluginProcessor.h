#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

struct PluginStateSnapshot
{
    bool isBusy = false;
    bool toolsReady = false;
    juce::String statusText;
    juce::String titleText;
    juce::String tempoText;
    juce::String keyText;
    juce::String readyFilePath;
    juce::String readyFileName;
};

class YouTubeToTrackAudioProcessor : public juce::AudioProcessor
{
public:
    YouTubeToTrackAudioProcessor();
    ~YouTubeToTrackAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void startDownload (const juce::String& rawUrl);
    PluginStateSnapshot getStateSnapshot() const;

private:
    class WorkerThread : public juce::Thread
    {
    public:
        WorkerThread (YouTubeToTrackAudioProcessor& owner)
            : juce::Thread ("YouTubeToTrackWorker"), processor (owner) {}

        void run() override;

    private:
        YouTubeToTrackAudioProcessor& processor;
    };

    friend class WorkerThread;
    WorkerThread workerThread { *this };

    mutable juce::CriticalSection stateLock;
    PluginStateSnapshot currentState;
    juce::String pendingUrl;
    std::atomic<bool> hasNewDownloadJob { false };

    juce::File getBinDirectory() const;
    juce::File getOutputDirectory() const;
    bool checkToolsInstalled() const;
    void ensureToolsInstalled();
    void processDownloadJob (const juce::String& url);

    static juce::String cleanYouTubeUrl (const juce::String& url);
    static juce::String sanitizeFileName (const juce::String& name);
    static int extractBpm (const juce::String& title, const juce::String& description);
    static juce::String extractKey (const juce::String& title, const juce::String& description);
    static juce::String extractDetune (const juce::String& title, const juce::String& description);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (YouTubeToTrackAudioProcessor)
};
