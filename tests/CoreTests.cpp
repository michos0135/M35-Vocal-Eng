#include "Core/AudioEngine.hpp"
#include "Core/PresetLibrary.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace
{

void require (bool condition, const std::string& message)
{
    if (! condition) throw std::runtime_error (message);
}

m35::Preset makePreset (const std::string& name = "Test")
{
    m35::Preset preset;
    preset.name = name;
    preset.category = "Ambient";
    preset.description = "A test preset with \\ escapes and Unicode: ♪";
    preset.engine = m35::EngineMode::Notes;
    preset.samples.emplace_back (m35::SampleSpec { "Samples/Vocal/test.wav", 60, 0.8f, 2.0f, -0.2f, 0.0f, 1.0f, false, false });
    preset.effects.reverb = 0.45f;
    preset.effects.delay = 0.2f;
    preset.envelope = { 0.0f, 0.0f, 1.0f, 0.01f };
    preset.midi_mapping[62] = 1;
    preset.slices.emplace_back (m35::SliceSpec { 62, 0, 62, 0.5f, 0.75f });
    return preset;
}

std::shared_ptr<m35::SampleData> makeSample (bool stereo = false)
{
    auto sample = std::make_shared<m35::SampleData>();
    sample->sampleRate = 44100.0;
    sample->channels = stereo ? 2 : 1;
    sample->left.resize (44100);
    if (stereo) sample->right.resize (44100);
    for (std::size_t i = 0; i < sample->left.size(); ++i)
    {
        sample->left[i] = 0.5f;
        if (stereo) sample->right[i] = -0.25f;
    }
    return sample;
}

std::shared_ptr<m35::Runtime> makeRuntime (m35::EngineMode mode = m35::EngineMode::Notes,
                                           bool stereo = false)
{
    auto runtime = std::make_shared<m35::Runtime>();
    runtime->preset = makePreset();
    runtime->preset.engine = mode;
    runtime->samples.push_back (makeSample (stereo));
    return runtime;
}

m35::EngineParameters makeParameters (m35::EngineMode mode = m35::EngineMode::Notes)
{
    m35::EngineParameters parameters;
    parameters.engine = mode;
    parameters.envelope = { 0.0f, 0.0f, 1.0f, 0.01f };
    parameters.selectedSample = 0;
    parameters.rootNote = 60;
    parameters.sampleVolume = 1.0f;
    parameters.samplePitch = 0.0f;
    parameters.start = 0.0f;
    parameters.end = 1.0f;
    parameters.sliceCount = 4;
    return parameters;
}

std::vector<float> render (m35::AudioEngine& engine, int count, bool stereo = false)
{
    std::vector<float> left (static_cast<std::size_t> (count), 0.0f);
    std::vector<float> right (static_cast<std::size_t> (count), 0.0f);
    float* outputs[2] = { left.data(), right.data() };
    engine.process (outputs, stereo ? 2 : 1, count);
    return left;
}

void testJsonAndPreset (const fs::path& temporary)
{
    const auto json = m35::parseJson (R"({"name":"A\nB","number":-1.25e2,"ok":true,"unicode":"\u266a"})");
    require (json.find ("name")->asString() == "A\nB", "JSON string parsing");
    require (json.find ("number")->asNumber() == -125.0, "JSON number parsing");
    require (json.find ("unicode")->asString() == "♪", "JSON unicode parsing");
    const auto roundTrip = m35::parseJson (m35::stringifyJson (json));
    require (roundTrip.find ("ok")->asBool(), "JSON boolean round-trip");

    auto preset = makePreset();
    const auto encoded = m35::stringifyJson (preset.toJson());
    const auto decoded = m35::Preset::fromJson (m35::parseJson (encoded));
    require (decoded.name == preset.name && decoded.samples.size() == 1, "NKA round-trip");
    require (decoded.midi_mapping.at (62) == 1 && decoded.slices.size() == 1, "NKA mapping round-trip");
    require (std::abs (decoded.effects.reverb - 0.45f) < 0.0001f, "NKA effects round-trip");

    const auto path = temporary / "Presets" / "Ambient" / "Test.nka";
    preset.save (path);
    const auto loaded = m35::Preset::load (path);
    require (loaded.name == "Test" && loaded.description.find ("Unicode") != std::string::npos, "NKA file I/O");

    bool nonFiniteJsonRejected = false;
    try { (void) m35::stringifyJson (m35::Json (std::numeric_limits<double>::infinity())); }
    catch (const std::exception&) { nonFiniteJsonRejected = true; }
    require (nonFiniteJsonRejected, "JSON rejects non-finite numbers");
    auto invalidPreset = makePreset();
    invalidPreset.master_volume = std::numeric_limits<float>::quiet_NaN();
    bool nonFinitePresetRejected = false;
    try { invalidPreset.validate(); }
    catch (const std::exception&) { nonFinitePresetRejected = true; }
    require (nonFinitePresetRejected, "NKA rejects non-finite numeric fields");
}

void testLibrary (const fs::path& temporary)
{
    const auto root = temporary / "Library";
    fs::create_directories (root / "Presets" / "Ambient");
    fs::create_directories (root / "Samples" / "Vocal");
    std::ofstream (root / "Samples" / "Vocal" / "test.wav") << "test";
    auto preset = makePreset();
    preset.save (root / "Presets" / "Ambient" / "Test.nka");

    m35::PresetLibrary library (temporary / "settings.json");
    require (library.addRoot (root), "Add library root");
    require (library.entries().size() == 1, "Library scan");
    require (library.query ("test", "Ambient").size() == 1, "Library search/filter");
    require (library.query ("Unicode").size() == 1, "Browser search includes preset descriptions");
    require (library.query ("A test preset").size() == 1, "Browser search includes full descriptive text");
    std::ofstream (root / "Presets" / "Ambient" / "Legacy.nki") << "not supported";
    library.rescan();
    require (library.lastError().find ("unsupported proprietary format") != std::string::npos,
             "Proprietary formats are identified separately");
    fs::remove (root / "Presets" / "Ambient" / "Legacy.nki");
    library.rescan();
    const auto indexedEntry = library.entries().front();
    require (! indexedEntry.name.empty() && indexedEntry.category == "Ambient",
             "Browser index stores only lightweight preset labels");
    const auto selectedPreset = library.loadPreset (indexedEntry.path);
    require (library.resolveSample (selectedPreset, "Samples/Vocal/test.wav")
             == fs::weakly_canonical (root / "Samples" / "Vocal" / "test.wav"), "Relative sample resolution");
    library.setFavorite (root / "Presets" / "Ambient" / "Test.nka", true);
    require (library.query ("", "", true).size() == 1, "Favorite filter");

    const auto imported = library.importFile (root / "Presets" / "Ambient" / "Test.nka", root, "Custom");
    require (fs::is_regular_file (imported), "Import preset");
    require (library.entries().size() == 2, "Rescan after import");
    const auto duplicate = library.duplicatePreset (imported);
    require (fs::is_regular_file (duplicate), "Duplicate preset");
    require (library.createCategory (root, "Vocal Chops").filename() == "Vocal Chops", "Create category");
    require (library.deletePreset (duplicate), "Delete preset");
    require (! fs::exists (duplicate), "Deleted file is absent");

    const auto external = temporary / "External";
    fs::create_directories (external);
    preset.save (external / "Loose.nka");
    require (library.addRoot (external), "Add external loose preset library");
    require (library.deletePreset (external / "Loose.nka"), "Delete known external preset");

    const auto outside = temporary / "Outside";
    fs::create_directories (outside);
    const auto savedOutside = library.savePreset (preset, outside / "Saved.nka");
    const auto savedPreset = library.loadPreset (savedOutside);
    require (fs::path (savedPreset.samples.front().file).is_absolute(), "Save As outside library keeps sample paths resolvable");
    require (fs::is_regular_file (library.resolveSample (savedPreset, savedPreset.samples.front().file)),
             "Save As sample exists");

    const auto sourceForCrossRoot = library.loadPreset (root / "Presets" / "Ambient" / "Test.nka");
    const auto crossRoot = library.savePreset (sourceForCrossRoot, external / "CrossRoot.nka");
    const auto crossRootPreset = library.loadPreset (crossRoot);
    require (fs::path (crossRootPreset.samples.front().file).is_absolute(), "Save As between libraries keeps sample paths resolvable");
    require (fs::is_regular_file (library.resolveSample (crossRootPreset, crossRootPreset.samples.front().file)),
             "Cross-root sample exists");

    const auto isolatedSource = temporary / "IsolatedSource";
    fs::create_directories (isolatedSource / "Samples" / "Vocal");
    std::ofstream (isolatedSource / "Samples" / "Vocal" / "test.wav") << "test";
    auto isolatedPreset = makePreset();
    isolatedPreset.source_path = isolatedSource / "Presets" / "Test.nka";
    isolatedPreset.save (isolatedPreset.source_path);
    m35::PresetLibrary isolatedLibrary (temporary / "isolated-settings.json");
    const auto isolatedOutput = isolatedLibrary.savePreset (isolatedPreset, temporary / "IsolatedOutside" / "Saved.nka");
    const auto isolatedLoaded = isolatedLibrary.loadPreset (isolatedOutput);
    require (fs::path (isolatedLoaded.samples.front().file).is_absolute(), "Save As without a registered root keeps sample paths resolvable");
    require (fs::is_regular_file (isolatedLoaded.samples.front().file), "Unregistered-root sample exists");
}

void writeKontaktFixture (const fs::path& path, int category)
{
    std::ofstream stream (path);
    stream << "%presets__buffer\n";
    for (int index = 0; index < 3000; ++index)
    {
        int value = -9999;
        if (index == 0) value = 1859351459;
        else if (index == 1) value = 114;
        else if (index == 2) value = index + 1;
        else if (index == 3) value = 1;
        else if (index == 4) value = category;
        stream << value << '\n';
    }
}

void testKontaktNka (const fs::path& temporary)
{
    const auto root = temporary / "KontaktLibrary";
    fs::create_directories (root / "Presets" / "EXHALE");
    fs::create_directories (root / "Samples" / "Vocal");
    std::ofstream (root / "Samples" / "Vocal" / "Test.wav") << "test";
    std::ofstream (root / "Samples" / "Vocal" / "Loop.wav") << "loop";
    std::ofstream (root / "Samples" / "Vocal" / "Slice.wav") << "slice";
    writeKontaktFixture (root / "Presets" / "EXHALE" / "001. Test.nka", 0x10000000);
    writeKontaktFixture (root / "Presets" / "EXHALE" / "002. Loop.nka", 0x40000000);
    writeKontaktFixture (root / "Presets" / "EXHALE" / "003. Slice.nka", 0x20000000);
    writeKontaktFixture (root / "Presets" / "EXHALE" / "--- SCAN ---.nka", 0x10000000);

    const auto notes = m35::Preset::load (root / "Presets" / "EXHALE" / "001. Test.nka");
    require (notes.from_kontakt_nka && notes.engine == m35::EngineMode::Notes
             && notes.samples.empty(), "Kontakt NKA metadata is read without inventing waveform data");
    const auto loops = m35::Preset::load (root / "Presets" / "EXHALE" / "002. Loop.nka");
    require (loops.engine == m35::EngineMode::Loops && loops.playback == m35::PlaybackMode::Loop,
             "Kontakt LOOPS mode is preserved");
    const auto slices = m35::Preset::load (root / "Presets" / "EXHALE" / "003. Slice.nka");
    require (slices.engine == m35::EngineMode::Slices && slices.slices.size() == 8
             && slices.midi_mapping.at (62) == 1, "Kontakt SLICES mapping is created");

    m35::PresetLibrary library (temporary / "kontakt-settings.json");
    require (library.addRoot (root), "Add Kontakt NKA library");
    const auto entries = library.entries();
    require (entries.size() == 3, "Kontakt scan control is excluded from the preset list");
    std::vector<std::string> matchedAudioFiles;
    for (const auto& entry : entries)
    {
        require (! entry.name.empty() && entry.category == "EXHALE",
                 "Kontakt index contains labels only");
        const auto loaded = library.loadPreset (entry.path);
        require (loaded.from_kontakt_nka && loaded.samples.size() == 1,
                 "Kontakt import receives one local audio layer");
        const auto resolved = library.resolveSample (loaded, loaded.samples.front().file);
        require (fs::is_regular_file (resolved), "Kontakt sample path resolves");
        matchedAudioFiles.push_back (resolved.filename().string());
    }
    std::sort (matchedAudioFiles.begin(), matchedAudioFiles.end());
    require (matchedAudioFiles == std::vector<std::string> { "Loop.wav", "Slice.wav", "Test.wav" },
             "Different Kontakt presets are not all assigned the first audio file");
    require (library.query ("kontakt").size() == 3,
             "Browser search finds native Kontakt presets by indexed metadata");

    const auto externalPresetRoot = temporary / "KontaktExternal";
    fs::create_directories (externalPresetRoot);
    writeKontaktFixture (externalPresetRoot / "001. Test.nka", 0x10000000);
    const auto importedPath = library.importFile (
        externalPresetRoot / "001. Test.nka", root, "Imported");
    const auto importedPreset = library.loadPreset (importedPath);
    require (! importedPreset.from_kontakt_nka && importedPreset.samples.size() == 1,
             "Import NKA converts an external Kontakt preset into an M35 preset with a destination sample");
    const auto importedSample = library.resolveSample (importedPreset, importedPreset.samples.front().file);
    require (fs::is_regular_file (importedSample)
             && importedSample.parent_path().filename() == "Imported"
             && importedSample.filename() == "Test.wav",
             "External Kontakt NKA imports from the destination library's audio pool");
}

void testAsyncLibrary (const fs::path& temporary)
{
    const auto root = temporary / "AsyncLibrary";
    fs::create_directories (root / "Presets" / "Ambient");
    auto preset = makePreset ("Async");
    preset.save (root / "Presets" / "Ambient" / "Async.nka");

    std::mutex callbackMutex;
    std::condition_variable callbackCondition;
    m35::PresetLibrary library (temporary / "async-settings.json", true);
    library.setRescanCallback ([&callbackCondition] { callbackCondition.notify_all(); });
    require (library.addRoot (root), "Add asynchronous library root");
    {
        std::unique_lock lock (callbackMutex);
        const auto completed = callbackCondition.wait_for (lock, std::chrono::seconds (5), [&library]
        {
            return library.entries().size() == 1 && library.query ("Async").size() == 1;
        });
        require (completed, "Asynchronous library scan publishes presets");
    }
    const auto publishedRevision = library.getRevision();
    require (publishedRevision > 0, "Library revision changes after an asynchronous scan");
    library.setFavorite (root / "Presets" / "Ambient" / "Async.nka", true);
    require (library.getRevision() > publishedRevision, "Favorite changes publish a new library revision");
    library.shutdown();

    // Plugin construction must not synchronously load saved paths/settings.
    // The deferred mode performs that work only after an explicit worker task.
    m35::PresetLibrary deferredLibrary (temporary / "async-settings.json", true, true);
    require (deferredLibrary.getRoots().empty(),
             "Deferred library constructor does not read saved roots on the host thread");
    std::mutex deferredMutex;
    std::condition_variable deferredCondition;
    bool deferredScanCompleted = false;
    deferredLibrary.setRescanCallback ([&]
    {
        std::lock_guard lock (deferredMutex);
        deferredScanCompleted = true;
        deferredCondition.notify_all();
    });
    deferredLibrary.enableAsyncRescan();
    deferredLibrary.runAsync ([&deferredLibrary] { deferredLibrary.initialize(); });
    {
        std::unique_lock lock (deferredMutex);
        require (deferredCondition.wait_for (lock, std::chrono::seconds (5), [&]
        {
            return deferredScanCompleted
                && deferredLibrary.entries().size() == 1
                && deferredLibrary.query ("Async").size() == 1;
        }), "Deferred library initialization loads roots and scans on its worker");
    }
    deferredLibrary.shutdown();
}

void testAsyncLibraryOperations (const fs::path& temporary)
{
    const auto root = temporary / "AsyncOperations";
    fs::create_directories (root);

    std::mutex callbackMutex;
    std::condition_variable callbackCondition;
    int callbackCount = 0;
    std::string callbackError;
    m35::PresetLibrary library (temporary / "async-operations-settings.json", true);
    auto callback = [&callbackMutex, &callbackCondition, &callbackCount, &callbackError]
                    (const std::string& error)
    {
        std::lock_guard lock (callbackMutex);
        if (! error.empty()) callbackError = error;
        ++callbackCount;
        callbackCondition.notify_all();
    };

    for (int index = 0; index < 4; ++index)
    {
        library.runAsync ([&library, root, index]
        {
            library.createCategory (root, "Task" + std::to_string (index));
        }, callback);
    }
    {
        std::unique_lock lock (callbackMutex);
        require (callbackCondition.wait_for (lock, std::chrono::seconds (5), [&callbackCount]
        {
            return callbackCount == 4;
        }), "Asynchronous library tasks complete");
    }
    for (int index = 0; index < 4; ++index)
        require (fs::is_directory (root / "Presets" / ("Task" + std::to_string (index))),
                 "Asynchronous library task performed filesystem work");

    library.runAsync ([]() -> void { throw std::runtime_error ("queued failure"); }, callback);
    {
        std::unique_lock lock (callbackMutex);
        require (callbackCondition.wait_for (lock, std::chrono::seconds (5), [&callbackCount, &callbackError]
        {
            return callbackCount == 5 && callbackError == "queued failure";
        }), "Asynchronous library task reports exceptions to its callback");
    }

    library.shutdown();
    auto rejected = false;
    library.runAsync ([] {}, [&rejected] (const std::string& error)
    {
        rejected = error.find ("shutting down") != std::string::npos;
    });
    require (rejected, "Tasks submitted after shutdown are rejected");

    m35::PresetLibrary synchronousLibrary (temporary / "synchronous-shutdown-settings.json");
    synchronousLibrary.shutdown();
    auto synchronousRejected = false;
    synchronousLibrary.runAsync ([] {}, [&synchronousRejected] (const std::string& error)
    {
        synchronousRejected = error.find ("shutting down") != std::string::npos;
    });
    require (synchronousRejected, "Synchronous libraries also reject tasks after shutdown");
}

void testDemoAssets (const fs::path& temporary)
{
#ifdef M35_SOURCE_DIR
    m35::PresetLibrary library (temporary / "demo-settings.json");
    require (library.addRoot (M35_SOURCE_DIR), "Open bundled library");
    const auto entries = library.entries();
    require (entries.size() >= 703, "Bundled converted presets are discovered");
    require (std::none_of (entries.begin(), entries.end(), [] (const m35::LibraryEntry& entry)
    {
        return entry.name == "--- SCAN ---";
    }), "EXHALE scan control is not exposed as a playable preset");

    // Prove that scanning found the full catalog without deserializing it,
    // then deserialize one explicitly selected preset.
    const auto selected = library.loadPreset (entries.front().path);
    require (selected.description.find ("Approximate M35 conversion") != std::string::npos,
             "Selected converted preset contains its full metadata");
    for (const auto& sample : selected.samples)
    {
        const auto path = library.resolveSample (selected, sample.file);
        require (fs::is_regular_file (path), "Selected preset sample path: " + path.string());
    }
#else
    (void) temporary;
#endif
}

void testAudio()
{
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        engine.setRuntime (makeRuntime());
        engine.setParameters (makeParameters());
        engine.noteOn (60, 1.0f);
        const auto output = render (engine, 256);
        require (std::any_of (output.begin(), output.end(), [] (float x) { return std::abs (x) > 0.001f; }),
                 "NOTES engine produces audio");
        require (engine.activeVoices() > 0, "Voice remains active");
        engine.noteOff (60);
        render (engine, 2000);
        require (engine.activeVoices() == 0, "Release completes");
    }
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        engine.setRuntime (makeRuntime (m35::EngineMode::Slices));
        engine.setParameters (makeParameters (m35::EngineMode::Slices));
        engine.noteOn (62, 1.0f);
        const auto output = render (engine, 128);
        require (std::any_of (output.begin(), output.end(), [] (float x) { return x != 0.0f; }),
                 "SLICES engine produces audio");
    }
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        engine.setRuntime (makeRuntime (m35::EngineMode::Loops));
        auto parameters = makeParameters (m35::EngineMode::Loops);
        parameters.loop = true;
        engine.setParameters (parameters);
        engine.setTempo (120.0);
        engine.noteOn (60, 1.0f);
        render (engine, 4096);
        require (engine.activeVoices() > 0, "LOOPS engine keeps looping");
    }
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        engine.setRuntime (makeRuntime (m35::EngineMode::Notes, true));
        engine.setParameters (makeParameters());
        engine.noteOn (60, 1.0f);
        std::vector<float> left (128), right (128);
        float* outputs[2] = { left.data(), right.data() };
        engine.process (outputs, 2, 128);
        require (left[0] > 0.0f && right[0] < 0.0f, "Stereo sample channels are preserved");
    }
    {
        m35::AudioEngine dryEngine, eqEngine;
        dryEngine.prepare (44100.0, 512);
        eqEngine.prepare (44100.0, 512);
        auto runtime = makeRuntime();
        auto sample = makeSample();
        for (std::size_t i = 0; i < sample->left.size(); ++i)
            sample->left[i] = 0.5f * static_cast<float> (std::sin (6.28318530717958647 * 1000.0 * static_cast<double> (i) / 44100.0));
        runtime->samples.front() = sample;
        dryEngine.setRuntime (runtime);
        eqEngine.setRuntime (runtime);
        auto dryParameters = makeParameters();
        dryParameters.samplePan = -1.0f;
        auto eqParameters = dryParameters;
        eqParameters.effects.eq_mid = 1.0f;
        dryEngine.setParameters (dryParameters);
        eqEngine.setParameters (eqParameters);
        dryEngine.noteOn (60, 1.0f);
        eqEngine.noteOn (60, 1.0f);
        const auto dry = render (dryEngine, 4096, true);
        const auto boosted = render (eqEngine, 4096, true);
        const auto energy = [] (const std::vector<float>& values)
        {
            double result = 0.0;
            for (std::size_t i = 256; i < values.size(); ++i) result += values[i] * values[i];
            return result;
        };
        require (energy (boosted) > energy (dry) * 2.0, "MID EQ processes the 1 kHz band");
    }
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        auto runtime = makeRuntime();
        auto sample = makeSample();
        sample->sampleRate = 88200.0;
        for (std::size_t i = 0; i < sample->left.size(); ++i) sample->left[i] = static_cast<float> (i) * 0.001f;
        runtime->samples.front() = sample;
        engine.setRuntime (runtime);
        auto parameters = makeParameters();
        parameters.samplePan = -1.0f;
        engine.setParameters (parameters);
        engine.noteOn (60, 1.0f);
        const auto output = render (engine, 3, true);
        require (std::abs (output[1] - 0.0005f) < 0.0001f, "Sample rate conversion preserves source timing");
    }
    {
        m35::AudioEngine normalEngine, pitchedEngine;
        normalEngine.prepare (44100.0, 512);
        pitchedEngine.prepare (44100.0, 512);
        auto runtime = makeRuntime();
        auto sample = makeSample();
        for (std::size_t i = 0; i < sample->left.size(); ++i)
            sample->left[i] = 0.5f * static_cast<float> (std::sin (6.28318530717958647 * 220.0 * static_cast<double> (i) / 44100.0));
        runtime->samples.front() = sample;
        normalEngine.setRuntime (runtime);
        pitchedEngine.setRuntime (runtime);
        auto normalParameters = makeParameters();
        normalParameters.samplePan = -1.0f;
        normalParameters.timeStretch = 2.0f;
        auto pitchedParameters = normalParameters;
        pitchedParameters.samplePitch = 12.0f;
        normalEngine.setParameters (normalParameters);
        pitchedEngine.setParameters (pitchedParameters);
        normalEngine.noteOn (60, 1.0f);
        pitchedEngine.noteOn (60, 1.0f);
        const auto normal = render (normalEngine, 2048, true);
        const auto pitched = render (pitchedEngine, 2048, true);
        auto different = false;
        for (std::size_t i = 0; i < normal.size(); ++i)
            different = different || std::abs (normal[i] - pitched[i]) > 0.0001f;
        require (different, "Pitch remains active during granular time-stretch");
    }
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        auto runtime = makeRuntime();
        runtime->samples.front().reset();
        engine.setRuntime (runtime);
        engine.setParameters (makeParameters());
        const auto peaks = engine.getPeaks (16);
        require (peaks.size() == 16, "Missing decoded samples produce empty waveform peaks");
        require (std::all_of (peaks.begin(), peaks.end(),
                              [] (float value) { return value == 0.0f; }), "Missing sample peaks are silent");
    }
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        auto runtime = makeRuntime();
        auto sample = makeSample();
        sample->peaks = m35::computeWaveformPeaks (*sample, 32);
        runtime->samples.front() = sample;
        engine.setRuntime (runtime);
        const auto peaks = engine.getPeaks (16);
        require (peaks.size() == 16, "Cached waveform peaks have the requested size");
        require (std::all_of (peaks.begin(), peaks.end(), [] (float value) { return value == 0.5f; }),
                 "Cached waveform peaks preserve sample values");
    }
    {
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);
        engine.setRuntime (makeRuntime());
        auto parameters = makeParameters();
        parameters.timeStretch = 2.0f;
        engine.setParameters (parameters);
        engine.noteOn (60, 1.0f);
        const auto output = render (engine, 512);
        require (std::any_of (output.begin(), output.end(), [] (float x) { return x != 0.0f; }),
                 "Granular time-stretch produces audio");
    }
    {
        // Retired buffers must survive until audio acknowledges the new runtime,
        // then be reclaimed by the non-real-time control thread.
        std::atomic<bool> destroyed { false };
        std::atomic<bool> wrongThread { false };
        const auto ownerThread = std::this_thread::get_id();
        m35::AudioEngine engine;
        engine.prepare (44100.0, 512);

        auto oldRuntime = makeRuntime();
        auto seed = makeSample();
        auto* tracked = new m35::SampleData (*seed);
        seed.reset();
        oldRuntime->samples.front() = std::shared_ptr<const m35::SampleData>(
            tracked, [&] (const m35::SampleData* sample)
            {
                wrongThread.store (std::this_thread::get_id() != ownerThread);
                destroyed.store (true);
                delete sample;
            });

        engine.setRuntime (oldRuntime);
        oldRuntime.reset();
        engine.setParameters (makeParameters());
        engine.noteOn (60, 1.0f);
        render (engine, 64);
        require (engine.activeVoices() > 0, "Initial runtime starts a voice");

        auto nextRuntime = makeRuntime();
        engine.setRuntime (nextRuntime);
        nextRuntime.reset();
        require (! destroyed.load(), "Old buffer stays alive until the audio thread acknowledges the swap");

        render (engine, 64);
        require (engine.activeVoices() == 0, "Swapping runtime clears voices");

        auto finalRuntime = makeRuntime();
        engine.setRuntime (finalRuntime);
        finalRuntime.reset();
        require (destroyed.load(), "Old buffer is reclaimed after audio acknowledgement");
        require (! wrongThread.load(), "Old buffer is not destroyed on audio thread");

        engine.noteOn (60, 1.0f);
        const auto output = render (engine, 128);
        require (std::any_of (output.begin(), output.end(), [] (float value) { return value != 0.0f; }),
                 "New runtime plays after the swap");
    }
}

} // namespace

int main()
{
    const auto uniqueSuffix = std::to_string (std::chrono::high_resolution_clock::now().time_since_epoch().count())
                              + "-" + std::to_string (std::rand());
    const auto temporary = fs::temp_directory_path() / ("m35-core-tests-" + uniqueSuffix);
    fs::create_directories (temporary);
    const auto previousDirectory = fs::current_path();
    fs::current_path (temporary);
    try
    {
        testJsonAndPreset (temporary);
        testLibrary (temporary);
        testKontaktNka (temporary);
        testAsyncLibrary (temporary);
        testAsyncLibraryOperations (temporary);
        testDemoAssets (temporary);
        testAudio();
        fs::current_path (previousDirectory);
        fs::remove_all (temporary);
        std::cout << "M35 core tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "M35 core test failure: " << error.what() << '\n';
        fs::current_path (previousDirectory);
        fs::remove_all (temporary);
        return 1;
    }
}
