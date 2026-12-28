#pragma once

#include "Preset.hpp"

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace m35
{

struct SampleData final
{
    double sampleRate = 44100.0;
    int channels = 1;
    std::vector<float> left;
    std::vector<float> right;
    // Precomputed by the asynchronous sample loader; the UI only resamples
    // this small cache instead of scanning the audio file on every refresh.
    std::vector<float> peaks;

    int size() const { return static_cast<int> (left.size()); }
    bool valid() const { return sampleRate > 0.0 && ! left.empty(); }
};

std::vector<float> computeWaveformPeaks (const SampleData& sample, int numberOfPeaks);

struct Runtime final
{
    Preset preset;
    std::vector<std::shared_ptr<const SampleData>> samples;
};

struct EngineParameters final
{
    EngineMode engine = EngineMode::Notes;
    PlaybackMode playback = PlaybackMode::OneShot;
    float masterVolume = 1.0f;
    float pitchShift = 0.0f;
    float timeStretch = 1.0f;
    Envelope envelope;
    Effects effects;

    // The selected layer can be edited/automatable without changing the NKA
    // until the user explicitly saves the preset.
    int selectedSample = 0;
    int rootNote = 60;
    float sampleVolume = 1.0f;
    float samplePitch = 0.0f;
    float samplePan = 0.0f;
    float start = 0.0f;
    float end = 1.0f;
    bool reverse = false;
    bool loop = false;
    float loopBeats = 1.0f;
    int sliceCount = 8;
};

class AudioEngine final
{
public:
    AudioEngine();
    ~AudioEngine();
    AudioEngine (const AudioEngine&) = delete;
    AudioEngine& operator= (const AudioEngine&) = delete;

    void prepare (double sampleRate, int maxBlockSize);
    void setRuntime (std::shared_ptr<const Runtime> runtime);
    void setParameters (const EngineParameters& parameters);
    void setSelectedSample (int index);
    void setTempo (double beatsPerMinute);

    void noteOn (int note, float velocity);
    void noteOff (int note);
    void allNotesOff();

    // outputs may contain one or two channel pointers. The engine always
    // writes, rather than accumulates into, the supplied output buffers.
    void process (float* const* outputs, int numOutputs, int numSamples);

    int activeVoices() const;
    std::vector<float> getPeaks (int numberOfPeaks) const;

private:
    // Ownership stays on non-real-time threads; audio observes raw pointers
    // protected by the hazard pointer maintained in Impl.
    mutable std::mutex runtimeOwnerMutex_;
    std::shared_ptr<const Runtime> currentRuntimeOwner_;
    std::vector<std::shared_ptr<const Runtime>> retiredRuntimeOwners_;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace m35
