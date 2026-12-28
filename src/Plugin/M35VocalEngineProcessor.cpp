#include "M35VocalEngineProcessor.hpp"

#include "M35VocalEngineEditor.hpp"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{

juce::File toJuceFile (const std::filesystem::path& path)
{
    return juce::File (juce::String (path.string()));
}

struct AudioFileLoadResult
{
    std::shared_ptr<m35::SampleData> sample;
    bool truncated = false;
};

AudioFileLoadResult readAudioFile (const std::filesystem::path& path,
                                   std::size_t& remainingPresetBytes,
                                   const std::atomic<std::uint64_t>& currentGeneration,
                                   std::uint64_t expectedGeneration)
{
    juce::AudioFormatManager manager;
    manager.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (manager.createReaderFor (toJuceFile (path)));
    if (reader == nullptr) throw std::runtime_error ("Unsupported or damaged audio file");
    if (reader->numChannels == 0 || reader->lengthInSamples <= 0)
        throw std::runtime_error ("Audio file has no frames");
    if (reader->numChannels > 8)
        throw std::runtime_error ("Audio file has too many channels");

    constexpr juce::int64 maximumFramesPerSample = 3000000;
    constexpr juce::int64 readChunkFrames = 65536;
    const auto channels = std::min (2u, reader->numChannels);
    const auto bytesPerFrame = sizeof (float) * static_cast<std::size_t> (channels);
    const auto framesAllowedByBudget = static_cast<juce::int64> (remainingPresetBytes / bytesPerFrame);
    if (framesAllowedByBudget <= 0)
        throw std::runtime_error ("Preset sample memory budget reached (64 MiB total)");

    const auto framesToRead = std::min ({ reader->lengthInSamples, maximumFramesPerSample,
                                          framesAllowedByBudget });
    const auto wasTruncated = framesToRead < reader->lengthInSamples;

    auto result = std::make_shared<m35::SampleData>();
    result->sampleRate = reader->sampleRate;
    result->channels = static_cast<int> (channels);
    result->left.resize (static_cast<std::size_t> (framesToRead));
    if (channels == 2) result->right.resize (result->left.size());

    // Decode in cancellable chunks; a newer selection invalidates old work.
    for (juce::int64 start = 0; start < framesToRead; start += readChunkFrames)
    {
        if (currentGeneration.load() != expectedGeneration) return {};
        const auto chunkFrames = static_cast<int> (std::min (readChunkFrames, framesToRead - start));
        float* destinations[2] = {
            result->left.data() + static_cast<std::size_t> (start),
            result->right.empty() ? nullptr : result->right.data() + static_cast<std::size_t> (start)
        };
        if (! reader->read (destinations, static_cast<int> (channels), start, chunkFrames))
            throw std::runtime_error ("Audio decoding failed");
    }

    if (currentGeneration.load() != expectedGeneration) return {};
    remainingPresetBytes -= static_cast<std::size_t> (framesToRead) * bytesPerFrame;
    result->peaks = m35::computeWaveformPeaks (*result, 1024);
    return { std::move (result), wasTruncated };
}

} // namespace

M35VocalEngineProcessor::M35VocalEngineProcessor()
    : juce::AudioProcessor (BusesProperties()
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "M35_PARAMETERS", createParameterLayout())
{
    // Keep VST3 construction free of disk access and worker-thread startup.
    // The library and sample loader start only when actually needed.
}

void M35VocalEngineProcessor::startLibraryInitialization()
{
    if (libraryInitializationStarted.exchange (true)) return;

    // The editor calls this after the host's createEditor callback has returned.
    // All settings reads, path checks and directory enumeration stay on the
    // library worker, never on FL Studio's plug-in construction thread.
    library.enableAsyncRescan();
    const auto root = getCurrentPreset().library_root;
    library.runAsync ([this, root] { library.initialize (root); });

    // AsyncUpdater is thread-safe and transfers initial preset application to
    // JUCE's message thread. If the scan is still running, handleAsyncUpdate
    // starts its polling timer there.
    if (initialLoadPending.load())
        triggerAsyncUpdate();
}

void M35VocalEngineProcessor::timerCallback()
{
    handleAsyncUpdate();
}

void M35VocalEngineProcessor::handleAsyncUpdate()
{
    // A preset can be restored by a host callback before the editor exists.
    // Do not create threads from setStateInformation()/host callbacks. Start
    // the sample worker on this deferred message-thread turn instead.
    bool startedLoader = false;
    bool loaderStartFailed = false;
    {
        std::lock_guard lock (loaderMutex);
        if (loaderStartPending.exchange (false) && ! loaderStopping && ! loaderThread.joinable())
        {
            try
            {
                loaderThread = std::thread (&M35VocalEngineProcessor::loaderLoop, this);
                startedLoader = true;
            }
            catch (...)
            {
                loadQueue.clear();
                loaderStartFailed = true;
            }
        }
    }
    if (startedLoader) loaderCondition.notify_one();
    if (loaderStartFailed) setError ("Could not start the sample loader thread");

    if (! initialLoadPending.load())
    {
        stopTimer();
        return;
    }

    // Wait for the metadata scan, but never decode an audio file as part of
    // plug-in startup. Loading the first preset used to run immediately after
    // indexing and made every host pay the cost of sample I/O/decoding just
    // for opening the editor. Users load audio only after choosing a preset.
    if (library.getRevision() == 0)
    {
        startTimerHz (10);
        return;
    }

    if (! initialLoadPending.exchange (false))
    {
        stopTimer();
        return;
    }
    stopTimer();

    try
    {
        // Start from a lightweight, silent state. Preset selection remains
        // asynchronous through the library worker and the dedicated audio
        // loader thread.
        loadPresetData (m35::Preset {});
    }
    catch (const std::exception& error)
    {
        setError (juce::String (error.what()));
    }
    catch (...)
    {
        setError ("Could not initialize the vocal engine");
    }

    initializing = false;
}

void M35VocalEngineProcessor::loadInitialPresetOnWorker (const std::filesystem::path& path)
{
    std::shared_ptr<m35::Preset> loaded;
    std::string error;
    try
    {
        loaded = std::make_shared<m35::Preset> (library.loadPreset (path));
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
    }
    catch (...)
    {
        error = "Could not load the initial preset";
    }

    bool notify = false;
    {
        std::lock_guard lock (initialLoadMutex);
        if (! initialLoadDestroying && initialLoadPending.load())
        {
            initialPreset = std::move (loaded);
            initialLoadError = std::move (error);
            initialLoadReady = true;
            notify = true;
        }
    }
    if (notify) triggerAsyncUpdate();
}

M35VocalEngineProcessor::~M35VocalEngineProcessor()
{
    {
        std::lock_guard lock (initialLoadMutex);
        initialLoadDestroying = true;
        initialLoadPending = false;
    }
    stopTimer();
    cancelPendingUpdate();

    // Invalidate the active decode and discard queued preset loads before
    // asking worker threads to stop. Never drain a backlog while the host is
    // unloading the plug-in.
    {
        std::lock_guard lock (loaderMutex);
        loadGeneration.fetch_add (1);
        loadQueue.clear();
        loaderStopping = true;
    }
    loaderCondition.notify_all();

    library.setRescanCallback (nullptr);
    library.shutdown();
    if (loaderThread.joinable()) loaderThread.join();

    cancelPendingUpdate();
    stopTimer();
    engine.allNotesOff();
}

juce::AudioProcessorValueTreeState::ParameterLayout M35VocalEngineProcessor::createParameterLayout()
{
    using Parameter = juce::RangedAudioParameter;
    std::vector<std::unique_ptr<Parameter>> parameters;
    auto addFloat = [&parameters] (const char* id, const char* name, float minimum, float maximum,
                                   float defaultValue, const char* unit = "")
    {
        parameters.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), juce::String (name),
            juce::NormalisableRange<float> (minimum, maximum), defaultValue, juce::String (unit)));
    };
    auto addBool = [&parameters] (const char* id, const char* name, bool defaultValue)
    {
        parameters.push_back (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID (id, 1), juce::String (name), defaultValue));
    };

    addFloat ("master_volume", "Master Volume", 0.0f, 4.0f, 1.0f);
    addFloat ("pitch_shift", "Pitch Shift", -48.0f, 48.0f, 0.0f, "st");
    addFloat ("time_stretch", "Time Stretch", 0.05f, 16.0f, 1.0f, "x");
    addFloat ("attack", "Attack", 0.0f, 5.0f, 0.01f, "s");
    addFloat ("decay", "Decay", 0.0f, 5.0f, 0.20f, "s");
    addFloat ("sustain", "Sustain", 0.0f, 1.0f, 0.80f);
    addFloat ("release", "Release", 0.0f, 8.0f, 0.35f, "s");

    addFloat ("reverb", "Reverb", 0.0f, 1.0f, 0.0f);
    addFloat ("delay", "Delay", 0.0f, 1.0f, 0.0f);
    addFloat ("chorus", "Chorus", 0.0f, 1.0f, 0.0f);
    addFloat ("phaser", "Phaser", 0.0f, 1.0f, 0.0f);
    addFloat ("flanger", "Flanger", 0.0f, 1.0f, 0.0f);
    addFloat ("distortion", "Distortion", 0.0f, 1.0f, 0.0f);
    addFloat ("eq_low", "Low EQ", -1.0f, 1.0f, 0.0f);
    addFloat ("eq_mid", "Mid EQ", -1.0f, 1.0f, 0.0f);
    addFloat ("eq_high", "High EQ", -1.0f, 1.0f, 0.0f);
    addFloat ("low_pass", "Low Pass", 0.0f, 1.0f, 0.0f);
    addFloat ("high_pass", "High Pass", 0.0f, 1.0f, 0.0f);
    addFloat ("compressor", "Compressor", 0.0f, 1.0f, 0.0f);

    addFloat ("root_note", "Root Note", 0.0f, 127.0f, 60.0f, "note");
    addFloat ("sample_volume", "Layer Volume", 0.0f, 4.0f, 1.0f);
    addFloat ("sample_pitch", "Layer Pitch", -48.0f, 48.0f, 0.0f, "st");
    addFloat ("sample_pan", "Layer Pan", -1.0f, 1.0f, 0.0f);
    addFloat ("start", "Start", 0.0f, 1.0f, 0.0f);
    addFloat ("end", "End", 0.0f, 1.0f, 1.0f);
    addFloat ("loop_beats", "Loop Beats", 0.001f, 64.0f, 1.0f, "beats");
    parameters.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID ("slice_count", 1), "Slice Count", 1, 128, 8));
    addBool ("reverse", "Reverse", false);
    addBool ("loop", "Loop", false);

    parameters.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("engine", 1), "Engine", juce::StringArray { "NOTES", "SLICES", "LOOPS" }, 0));
    parameters.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("playback", 1), "Playback", juce::StringArray { "ONE_SHOT", "LOOP", "GATED" }, 0));

    return { parameters.begin(), parameters.end() };
}

void M35VocalEngineProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // Do not start library work or post message-thread updates here. Some hosts
    // may call prepareToPlay from a real-time-sensitive thread.
    engine.prepare (sampleRate, samplesPerBlock);
}

void M35VocalEngineProcessor::releaseResources()
{
    engine.allNotesOff();
}

bool M35VocalEngineProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto output = layouts.getMainOutputChannelSet();
    return output == juce::AudioChannelSet::stereo() || output == juce::AudioChannelSet::mono();
}

m35::EngineParameters M35VocalEngineProcessor::readParameters() const
{
    auto value = [this] (const char* id)
    {
        if (const auto* raw = apvts.getRawParameterValue (id)) return raw->load();
        return 0.0f;
    };
    m35::EngineParameters result;
    result.engine = static_cast<m35::EngineMode> (juce::roundToInt (value ("engine")));
    result.playback = static_cast<m35::PlaybackMode> (juce::roundToInt (value ("playback")));
    result.masterVolume = value ("master_volume");
    result.pitchShift = value ("pitch_shift");
    result.timeStretch = value ("time_stretch");
    result.envelope = { value ("attack"), value ("decay"), value ("sustain"), value ("release") };
    result.effects.reverb = value ("reverb");
    result.effects.delay = value ("delay");
    result.effects.chorus = value ("chorus");
    result.effects.phaser = value ("phaser");
    result.effects.flanger = value ("flanger");
    result.effects.distortion = value ("distortion");
    result.effects.eq_low = value ("eq_low");
    result.effects.eq_mid = value ("eq_mid");
    result.effects.eq_high = value ("eq_high");
    result.effects.low_pass = value ("low_pass");
    result.effects.high_pass = value ("high_pass");
    result.effects.compressor = value ("compressor");
    result.selectedSample = selectedSample.load();
    result.rootNote = juce::roundToInt (value ("root_note"));
    result.sampleVolume = value ("sample_volume");
    result.samplePitch = value ("sample_pitch");
    result.samplePan = value ("sample_pan");
    result.start = value ("start");
    result.end = value ("end");
    result.reverse = value ("reverse") >= 0.5f;
    result.loop = value ("loop") >= 0.5f;
    result.loopBeats = value ("loop_beats");
    result.sliceCount = juce::roundToInt (value ("slice_count"));
    return result;
}

void M35VocalEngineProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        buffer.clear (channel, 0, buffer.getNumSamples());

    const auto parameters = readParameters();
    engine.setParameters (parameters);
    if (auto* playHead = getPlayHead())
    {
        if (const auto position = playHead->getPosition())
            if (const auto bpm = position->getBpm()) engine.setTempo (*bpm);
    }

    for (const auto metadata : midiMessages)
    {
        const auto message = metadata.getMessage();
        if (message.isNoteOff() || (message.isNoteOn() && message.getFloatVelocity() == 0.0f))
            engine.noteOff (message.getNoteNumber());
        else if (message.isNoteOn())
            engine.noteOn (message.getNoteNumber(), message.getFloatVelocity());
    }
    midiMessages.clear();

    const auto& fx = parameters.effects;
    const bool wetTailActive = fx.reverb > 0.0001f || fx.delay > 0.0001f
                            || fx.chorus > 0.0001f || fx.phaser > 0.0001f
                            || fx.flanger > 0.0001f;
    // With an empty channel rack there is no reason to run dozens of biquads,
    // delays and modulators per sample. Keep wet tails alive when one is active.
    if (engine.activeVoices() == 0 && ! wetTailActive) return;

    float* outputs[2] = { buffer.getNumChannels() > 0 ? buffer.getWritePointer (0) : nullptr,
                          buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr };
    engine.process (outputs, std::min (2, buffer.getNumChannels()), buffer.getNumSamples());
}

juce::AudioProcessorEditor* M35VocalEngineProcessor::createEditor()
{
    return new M35VocalEngineEditor (*this);
}

void M35VocalEngineProcessor::setParameter (const char* id, double value)
{
    // A preset can change more than twenty parameters at once. Sending a
    // synchronous host notification for every value can re-enter FL Studio's
    // VST3 wrapper while the editor is applying the preset and stall the host.
    // Match restoreParametersSilently(): update the live parameter value
    // without notifying the host. APVTS synchronizes its ValueTree on its timer,
    // getStateInformation serializes the live values, and the editor refreshes
    // its controls from the newly loaded preset.
    if (auto* parameter = apvts.getParameter (id))
    {
        const auto normalized = parameter->convertTo0to1 (static_cast<float> (value));
        if (std::abs (parameter->getValue() - normalized) <= 1.0e-6f) return;
        parameter->setValue (normalized);
    }
}

void M35VocalEngineProcessor::applyPresetToParameters (const m35::Preset& preset)
{
    setParameter ("master_volume", preset.master_volume);
    setParameter ("pitch_shift", preset.pitch_shift);
    setParameter ("time_stretch", preset.time_stretch);
    setParameter ("attack", preset.envelope.attack);
    setParameter ("decay", preset.envelope.decay);
    setParameter ("sustain", preset.envelope.sustain);
    setParameter ("release", preset.envelope.release);
    setParameter ("reverb", preset.effects.reverb);
    setParameter ("delay", preset.effects.delay);
    setParameter ("chorus", preset.effects.chorus);
    setParameter ("phaser", preset.effects.phaser);
    setParameter ("flanger", preset.effects.flanger);
    setParameter ("distortion", preset.effects.distortion);
    setParameter ("eq_low", preset.effects.eq_low);
    setParameter ("eq_mid", preset.effects.eq_mid);
    setParameter ("eq_high", preset.effects.eq_high);
    setParameter ("low_pass", preset.effects.low_pass);
    setParameter ("high_pass", preset.effects.high_pass);
    setParameter ("compressor", preset.effects.compressor);
    setParameter ("engine", static_cast<int> (preset.engine));
    setParameter ("playback", static_cast<int> (preset.playback));
    setParameter ("loop_beats", preset.loop_beats);
    setParameter ("slice_count", preset.slice_count);
    setSelectedSample (0);
}

m35::Preset M35VocalEngineProcessor::getCurrentPreset() const
{
    std::lock_guard lock (stateMutex);
    return currentPreset;
}

std::filesystem::path M35VocalEngineProcessor::getCurrentPresetPath() const
{
    std::lock_guard lock (stateMutex);
    return currentPresetPath;
}

juce::String M35VocalEngineProcessor::getLastError() const
{
    {
        std::lock_guard lock (stateMutex);
        if (! lastError.empty()) return juce::String (lastError);
    }
    const auto libraryError = library.lastError();
    return libraryError.empty() ? juce::String() : juce::String (libraryError);
}

std::vector<float> M35VocalEngineProcessor::getWaveformPeaks (int numberOfPeaks)
{
    return engine.getPeaks (numberOfPeaks);
}

void M35VocalEngineProcessor::setPresetChangedCallback (std::function<void (const m35::Preset&)> callback)
{
    {
        std::lock_guard lock (stateMutex);
        presetChangedCallback = std::move (callback);
    }
    // Do not synchronously call back into a newly constructed editor. The
    // editor schedules its first refresh after the host has returned.
}

void M35VocalEngineProcessor::notifyPresetChanged (const m35::Preset& preset)
{
    std::function<void (const m35::Preset&)> callback;
    {
        std::lock_guard lock (stateMutex);
        callback = presetChangedCallback;
    }
    if (callback) callback (preset);
}

void M35VocalEngineProcessor::setError (const juce::String& error)
{
    std::lock_guard lock (stateMutex);
    lastError = error.toStdString();
}

void M35VocalEngineProcessor::loadPresetFile (const std::filesystem::path& path)
{
    try { loadPresetData (library.loadPreset (path)); }
    catch (const std::exception& error) { setError (juce::String (error.what())); }
}

void M35VocalEngineProcessor::loadPresetData (const m35::Preset& preset, bool applyParameters)
{
    // An explicit preset selection supersedes the deferred first-run load.
    // The initial handler clears this flag before calling here, so this branch
    // is only taken for loads requested elsewhere.
    if (initialLoadPending.exchange (false))
    {
        initializing = false;
        stopTimer();
        cancelPendingUpdate();
    }

    {
        std::lock_guard lock (stateMutex);
        currentPreset = preset;
        currentPresetPath = preset.source_path;
        lastError.clear();
    }
    if (applyParameters) applyPresetToParameters (preset);
    requestRuntime (preset);
    notifyPresetChanged (preset);
}

m35::Preset M35VocalEngineProcessor::newPreset()
{
    m35::Preset preset;
    preset.name = "Untitled";
    preset.category = "Custom";
    preset.description = "New vocal preset";
    loadPresetData (preset);
    return preset;
}

std::filesystem::path M35VocalEngineProcessor::savePreset (const m35::Preset& preset,
                                                            const std::filesystem::path& destination)
{
    try
    {
        const auto selected = getSelectedSample();
        auto presetToSave = preset;
        synchronizePresetFromParameters (presetToSave);
        const auto path = library.savePreset (presetToSave, destination);
        loadPresetData (library.loadPreset (path));
        setSelectedSample (selected);
        notifyPresetChanged (getCurrentPreset());
        return path;
    }
    catch (const std::exception& error)
    {
        setError (juce::String (error.what()));
        return {};
    }
}

std::filesystem::path M35VocalEngineProcessor::duplicateCurrentPreset()
{
    try
    {
        auto path = getCurrentPresetPath();
        if (path.empty()) path = savePreset (getCurrentPreset());
        if (path.empty()) return {};
        const auto duplicated = library.duplicatePreset (path);
        loadPresetFile (duplicated);
        return duplicated;
    }
    catch (const std::exception& error)
    {
        setError (juce::String (error.what()));
        return {};
    }
}

bool M35VocalEngineProcessor::deleteCurrentPreset()
{
    const auto path = getCurrentPresetPath();
    if (path.empty()) return false;
    const auto result = library.deletePreset (path);
    if (result) newPreset();
    return result;
}

void M35VocalEngineProcessor::rescanLibrary()
{
    library.rescan();
}

bool M35VocalEngineProcessor::addLibraryRoot (const juce::String& path)
{
    if (path.isEmpty()) return false;
    const auto result = library.addRoot (std::filesystem::path (path.toStdString()));
    if (! result) setError ("Library folder does not exist");
    return result;
}

void M35VocalEngineProcessor::setSelectedSample (int index)
{
    const auto preset = getCurrentPreset();
    const auto count = static_cast<int> (preset.samples.size());
    index = count > 0 ? std::clamp (index, 0, count - 1) : 0;
    selectedSample = index;
    engine.setSelectedSample (index);
    if (index < count)
    {
        const auto& sample = preset.samples[static_cast<std::size_t> (index)];
        setParameter ("root_note", sample.root_note);
        setParameter ("sample_volume", sample.volume);
        setParameter ("sample_pitch", sample.pitch);
        setParameter ("sample_pan", sample.pan);
        setParameter ("start", sample.start);
        setParameter ("end", sample.end);
        setParameter ("reverse", sample.reverse ? 1.0 : 0.0);
        setParameter ("loop", sample.loop ? 1.0 : 0.0);
    }
}

void M35VocalEngineProcessor::requestRuntime (const m35::Preset& preset)
{
    LoadRequest request;
    request.generation = loadGeneration.fetch_add (1) + 1;
    request.preset = preset;

    bool workerAlreadyRunning = false;
    bool scheduleWorkerStart = false;
    {
        std::lock_guard lock (loaderMutex);
        if (loaderStopping) return;

        // A new selection supersedes queued presets that have not started.
        loadQueue.clear();
        loadQueue.push_back (std::move (request));

        workerAlreadyRunning = loaderThread.joinable();
        if (! workerAlreadyRunning)
        {
            loaderStartPending = true;
            scheduleWorkerStart = true;
        }
    }

    if (workerAlreadyRunning)
        loaderCondition.notify_one();
    else if (scheduleWorkerStart)
        triggerAsyncUpdate();
}

void M35VocalEngineProcessor::loaderLoop()
{
    while (true)
    {
        LoadRequest request;
        {
            std::unique_lock lock (loaderMutex);
            loaderCondition.wait (lock, [this] { return loaderStopping || ! loadQueue.empty(); });
            if (loaderStopping && loadQueue.empty()) return;
            request = std::move (loadQueue.front());
            loadQueue.pop_front();
        }
        if (request.generation != loadGeneration.load()) continue;

        auto runtime = std::make_shared<m35::Runtime>();
        runtime->preset = request.preset;
        std::string errors;
        auto appendError = [&errors] (const std::string& message)
        {
            if (! errors.empty()) errors += "\n";
            errors += message;
        };

        std::vector<std::filesystem::path> samplePaths;
        std::vector<bool> pathResolved;
        for (const auto& sample : request.preset.samples)
        {
            if (request.generation != loadGeneration.load()) break;
            try
            {
                samplePaths.push_back (library.resolveSample (request.preset, sample.file));
                pathResolved.push_back (true);
            }
            catch (const std::exception& error)
            {
                samplePaths.emplace_back();
                pathResolved.push_back (false);
                appendError (sample.file + ": " + error.what());
            }
            catch (...)
            {
                samplePaths.emplace_back();
                pathResolved.push_back (false);
                appendError (sample.file + ": unknown sample path error");
            }
        }

        // Bound decoded memory for a whole preset, not each layer independently.
        constexpr std::size_t maximumPresetAudioBytes = 64u * 1024u * 1024u;
        auto remainingPresetBytes = maximumPresetAudioBytes;

        for (std::size_t i = 0; i < samplePaths.size(); ++i)
        {
            if (request.generation != loadGeneration.load()) break;
            if (! pathResolved[i] || samplePaths[i].empty())
            {
                runtime->samples.push_back (nullptr);
                if (pathResolved[i]) appendError (request.preset.samples[i].file + ": empty sample path");
                continue;
            }
            try
            {
                auto decoded = readAudioFile (samplePaths[i], remainingPresetBytes,
                                              loadGeneration, request.generation);
                if (decoded.sample == nullptr) break;
                runtime->samples.push_back (std::move (decoded.sample));
                if (decoded.truncated)
                    appendError (samplePaths[i].string()
                                 + ": truncated to fit the 64 MiB preset memory limit");
            }
            catch (const std::exception& error)
            {
                runtime->samples.push_back (nullptr);
                appendError (samplePaths[i].string() + ": " + error.what());
            }
        }
        if (request.generation != loadGeneration.load()) continue;
        engine.setRuntime (runtime);
        setError (juce::String (errors));
    }
}

void M35VocalEngineProcessor::synchronizePresetFromParameters (m35::Preset& preset) const
{
    const auto parameters = readParameters();
    preset.engine = parameters.engine;
    preset.playback = parameters.playback;
    preset.master_volume = parameters.masterVolume;
    preset.pitch_shift = parameters.pitchShift;
    preset.time_stretch = parameters.timeStretch;
    preset.envelope = parameters.envelope;
    preset.effects = parameters.effects;
    preset.loop_beats = parameters.loopBeats;
    preset.slice_count = parameters.sliceCount;
    const auto selected = parameters.selectedSample;
    if (selected >= 0 && selected < static_cast<int> (preset.samples.size()))
    {
        auto& sample = preset.samples[static_cast<std::size_t> (selected)];
        sample.root_note = parameters.rootNote;
        sample.volume = parameters.sampleVolume;
        sample.pitch = parameters.samplePitch;
        sample.pan = parameters.samplePan;
        sample.start = parameters.start;
        sample.end = parameters.end;
        sample.reverse = parameters.reverse;
        sample.loop = parameters.loop;
    }
}

void M35VocalEngineProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto preset = getCurrentPreset();
    synchronizePresetFromParameters (preset);
    const auto path = getCurrentPresetPath();
    auto state = std::make_unique<juce::XmlElement> ("M35_VOCAL_ENGINE_STATE");
    const auto json = m35::stringifyJson (preset.toJson());
    state->setAttribute ("presetJson", juce::String::fromUTF8 (json.c_str()));
    state->setAttribute ("presetPath", juce::String (path.string()));
    state->setAttribute ("libraryRoot", juce::String (preset.library_root.string()));
    state->setAttribute ("selectedSample", selectedSample.load());
    // Serialize the live parameter values directly. Calling apvts.copyState()
    // here can flush ValueTree properties and re-enter the host in FL Studio.
    auto parameters = std::make_unique<juce::XmlElement> ("M35_PARAMETERS");
    for (auto* parameter : getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
        if (ranged == nullptr) continue;
        auto* child = parameters->createNewChildElement ("PARAM");
        child->setAttribute ("id", ranged->paramID);
        child->setAttribute ("value", ranged->convertFrom0to1 (ranged->getValue()));
    }
    state->addChildElement (parameters.release());
    copyXmlToBinary (*state, destData);
}

void M35VocalEngineProcessor::restoreParametersSilently (const juce::ValueTree& savedState)
{
    // AudioProcessorValueTreeState::replaceState() reconnects every child tree
    // and can call setValueNotifyingHost() for each changed parameter. FL Studio
    // can re-enter its VST3 wrapper from that callback while restoring a project.
    // Restore the values directly instead. APVTS will synchronize its tree on
    // its timer, while state serialization reads the live values directly.
    for (auto* parameter : getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);
        if (ranged == nullptr) continue;

        const auto saved = savedState.getChildWithProperty ("id", ranged->paramID);
        if (! saved.isValid()) continue;

        const auto defaultValue = ranged->convertFrom0to1 (ranged->getDefaultValue());
        const auto value = static_cast<float> (saved.getProperty ("value", defaultValue));
        const auto normalized = ranged->convertTo0to1 (value);
        if (std::abs (ranged->getValue() - normalized) > 1.0e-6f)
            ranged->setValue (normalized); // deliberately no host notification
    }
}

void M35VocalEngineProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto state = getXmlFromBinary (data, sizeInBytes);
    if (state == nullptr || ! state->hasTagName ("M35_VOCAL_ENGINE_STATE")) return;

    // A restored project takes precedence over the deferred first-run preset.
    initialLoadPending = false;
    initializing = false;
    stopTimer();
    cancelPendingUpdate();

    const auto savedStateType = apvts.state.getType();
    for (auto* child = state->getFirstChildElement(); child != nullptr; child = child->getNextElement())
    {
        auto candidate = juce::ValueTree::fromXml (*child);
        if (candidate.isValid() && candidate.hasType (savedStateType))
        {
            restoreParametersSilently (candidate);
            break;
        }
    }

    try
    {
        const auto json = state->getStringAttribute ("presetJson");
        if (json.isNotEmpty())
        {
            auto preset = m35::Preset::fromJson (m35::parseJson (json.toUTF8().getAddress()));
            preset.source_path = std::filesystem::path (state->getStringAttribute ("presetPath").toStdString());
            preset.library_root = std::filesystem::path (state->getStringAttribute ("libraryRoot").toStdString());
            const auto root = state->getStringAttribute ("libraryRoot");
            if (root.isNotEmpty() && libraryInitializationStarted.load())
            {
                const auto rootPath = std::filesystem::path (root.toStdString());
                library.runAsync ([this, rootPath] { library.addRoot (rootPath, false); });
            }
            const auto restoredSample = state->getIntAttribute ("selectedSample", 0);
            const auto sampleCount = static_cast<int> (preset.samples.size());
            selectedSample = sampleCount > 0 ? std::clamp (restoredSample, 0, sampleCount - 1) : 0;
            engine.setSelectedSample (selectedSample.load());
            loadPresetData (preset, false);
        }
    }
    catch (const std::exception& error) { setError (juce::String (error.what())); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new M35VocalEngineProcessor();
}
