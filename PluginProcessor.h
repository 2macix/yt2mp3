#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>

class YouTubeToTrackAudioProcessor : public juce::AudioProcessor,
                                     private juce::Thread
{
public:
    YouTubeToTrackAudioProcessor();
    ~YouTubeToTrackAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "YouTubeToTrack"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void startDownload(const juce::String& rawUrl);
    static juce::String cleanUrl(const juce::String& raw);

    juce::String getStatusText() const;
    juce::String getTempoText() const;
    juce::String getKeyText() const;
    juce::File getDownloadedFile() const;
    bool isBusy() const { return busy.load(); }
    bool areToolsReady() const { return toolsReady.load(); }

private:
    void run() override;
    void ensureToolsInstalled();
    void processDownloadTask(const juce::String& url);

    juce::File getAppDataDir() const;
    juce::File getBinDir() const;
    juce::File getMediaDir() const;

    static int extractBpm(const juce::String& text);
    static juce::String extractKey(const juce::String& text);
    static juce::String extractDetune(const juce::String& text);

    enum class TaskType { None, InstallTools, Download };
    std::atomic<TaskType> currentTask { TaskType::None };
    std::atomic<bool> busy { false };
    std::atomic<bool> toolsReady { false };

    juce::CriticalSection stateLock;
    juce::String pendingUrl;
    juce::String statusText { "Sprawdzanie narzedzi..." };
    juce::String tempoText;
    juce::String keyText;
    juce::File downloadedFile;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (YouTubeToTrackAudioProcessor)
};
