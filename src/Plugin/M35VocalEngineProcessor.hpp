#pragma once

#include "Core/AudioEngine.hpp"
#include "Core/PresetLibrary.hpp"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

class M35VocalEngineEditor;

class M35VocalEngineProcessor final : public juce::AudioProcessor,
                                      private juce::AsyncUpdater,
                                      private juce::Timer
{
public:
    M35VocalEngineProcessor();
    ~M35VocalEngineProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "M35 Vocal Engine"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    m35::PresetLibrary& getLibrary() { return library; }
    m35::Preset getCurrentPreset() const;
    std::filesystem::path getCurrentPresetPath() const;
    juce::String getLastError() const;
    bool isInitialLoadPending() const { return initialLoadPending.load(); }
    std::vector<float> getWaveformPeaks (int numberOfPeaks);

    void setPresetChangedCallback (std::function<void (const m35::Preset&)> callback);
    void loadPresetFile (const std::filesystem::path& path);
    void loadPresetData (const m35::Preset& preset, bool applyParameters = true);
    m35::Preset newPreset();
    std::filesystem::path savePreset (const m35::Preset& preset,
                                      const std::filesystem::path& destination = {});
    std::filesystem::path duplicateCurrentPreset();
    bool deleteCurrentPreset();
    void rescanLibrary();
    bool addLibraryRoot (const juce::String& path);
    void startLibraryInitialization();

    int getSelectedSample() const { return selectedSample.load(); }
    void setSelectedSample (int index);

private:
    struct LoadRequest
    {
        std::uint64_t generation = 0;
        m35::Preset preset;
    };

    m35::PresetLibrary library { std::filesystem::path {}, true, true };
    std::atomic<bool> libraryInitializationStarted { false };
    m35::AudioEngine engine;
    std::atomic<int> selectedSample { 0 };

    mutable std::mutex stateMutex;
    m35::Preset currentPreset;
    std::filesystem::path currentPresetPath;
    std::string lastError;
    std::function<void (const m35::Preset&)> presetChangedCallback;

    std::thread loaderThread;
    std::mutex loaderMutex;
    std::condition_variable loaderCondition;
    std::deque<LoadRequest> loadQueue;
    bool loaderStopping = false;
    std::atomic<bool> loaderStartPending { false };
    std::atomic<std::uint64_t> loadGeneration { 0 };
    // Host parameter notifications and library I/O are deferred until the
    // message thread can run after the host has finished constructing the VST3.
    std::atomic<bool> initializing { true };
    std::atomic<bool> initialLoadPending { true };
    std::mutex initialLoadMutex;
    std::shared_ptr<m35::Preset> initialPreset;
    std::string initialLoadError;
    bool initialLoadScheduled = false;
    bool initialLoadReady = false;
    bool initialLoadDestroying = false;

    void handleAsyncUpdate() override;
    void timerCallback() override;
    void loadInitialPresetOnWorker (const std::filesystem::path& path);
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    m35::EngineParameters readParameters() const;
    void synchronizePresetFromParameters (m35::Preset& preset) const;
    void applyPresetToParameters (const m35::Preset& preset);
    void restoreParametersSilently (const juce::ValueTree& savedState);
    void setParameter (const char* id, double value);
    void requestRuntime (const m35::Preset& preset);
    void loaderLoop();
    void notifyPresetChanged (const m35::Preset& preset);
    void setError (const juce::String& error);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (M35VocalEngineProcessor)
};
