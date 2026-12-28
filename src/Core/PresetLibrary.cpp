#include "PresetLibrary.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

namespace m35
{
namespace
{

namespace fs = std::filesystem;

fs::path normalPath (const fs::path& path)
{
    std::error_code error;
    auto absolute = fs::absolute (path, error);
    if (error) absolute = path;
    auto canonical = fs::weakly_canonical (absolute, error);
    return (error ? absolute : canonical).lexically_normal();
}

bool pathStartsWith (const fs::path& path, const fs::path& prefix)
{
    auto pathIt = path.begin();
    auto prefixIt = prefix.begin();
    for (; prefixIt != prefix.end(); ++prefixIt, ++pathIt)
    {
        if (pathIt == path.end() || lowerCase (pathIt->string()) != lowerCase (prefixIt->string())) return false;
    }
    return true;
}

std::string pathKey (const fs::path& path)
{
    return lowerCase (normalPath (path).generic_string());
}

bool hasNkaExtension (const fs::path& path)
{
    return lowerCase (path.extension().string()) == ".nka";
}

bool hasAudioExtension (const fs::path& path)
{
    const auto extension = lowerCase (path.extension().string());
    return extension == ".wav" || extension == ".aif" || extension == ".aiff";
}

std::uint32_t stableHash (const std::string& value)
{
    std::uint32_t hash = 2166136261u;
    for (const auto c : value)
    {
        hash ^= static_cast<unsigned char> (c);
        hash *= 16777619u;
    }
    return hash;
}

fs::path uniquePath (fs::path path)
{
    if (! fs::exists (path)) return path;
    const auto extension = path.extension();
    const auto stem = path.stem().string();
    const auto parent = path.parent_path();
    for (int index = 2; index < 10000; ++index)
    {
        auto candidate = parent / (stem + " " + std::to_string (index) + extension.string());
        if (! fs::exists (candidate)) return candidate;
    }
    throw std::runtime_error ("Cannot allocate a unique preset filename");
}

std::string joinErrors (const std::vector<std::string>& errors)
{
    std::string result;
    for (const auto& error : errors)
    {
        if (! result.empty()) result += "\n";
        result += error;
    }
    return result;
}

} // namespace

std::string lowerCase (std::string value)
{
    std::transform (value.begin(), value.end(), value.begin(), [] (unsigned char c)
    {
        return static_cast<char> (std::tolower (c));
    });
    return value;
}

std::string safeFileName (const std::string& value)
{
    std::string result;
    result.reserve (value.size());
    for (const auto c : value)
    {
        const auto uc = static_cast<unsigned char> (c);
        if (uc < 32 || c == '/' || c == '\\' || c == ':' || c == '"' || c == '<'
            || c == '>' || c == '|' || c == '?' || c == '*') result.push_back ('_');
        else result.push_back (c);
    }
    while (! result.empty() && (result.front() == ' ' || result.front() == '.')) result.erase (result.begin());
    while (! result.empty() && result.back() == ' ') result.pop_back();
    if (result.empty() || result == "." || result == "..") result = "Untitled";
    return result;
}

fs::path PresetLibrary::defaultSettingsFile()
{
    if (const auto* overridePath = std::getenv ("M35_SETTINGS_FILE")) return fs::path (overridePath);
#ifdef _WIN32
    if (const auto* appData = std::getenv ("APPDATA")) return fs::path (appData) / "M35 Vocal Engine" / "libraries.json";
#else
    if (const auto* home = std::getenv ("HOME")) return fs::path (home) / ".m35_vocal_engine" / "libraries.json";
#endif
    return fs::current_path() / ".m35_vocal_engine" / "libraries.json";
}

PresetLibrary::PresetLibrary (fs::path settingsFile, bool asynchronous)
    : settingsFile_ (std::move (settingsFile)), asyncRescan_ (asynchronous)
{
    if (settingsFile_.empty()) settingsFile_ = defaultSettingsFile();
    loadSettings();

    const auto addInitialRoot = [this] (const fs::path& requestedRoot)
    {
        auto root = normalPath (requestedRoot);
        std::error_code error;
        if (! fs::is_directory (root, error)) return;
        if (lowerCase (root.filename().string()) == "presets") root = root.parent_path();
        if (std::find (roots_.begin(), roots_.end(), root) == roots_.end()) roots_.push_back (root);
    };

    const auto* environmentRoot = std::getenv ("M35_LIBRARY_ROOT");
    if (environmentRoot != nullptr && *environmentRoot != '\0')
    {
        addInitialRoot (environmentRoot);
    }
    else if (roots_.empty())
    {
        // Open the source-tree library automatically when possible. The
        // installer places the same assets in Program Files, which is the
        // first-run location used by the Windows plugin.
        const auto current = normalPath (fs::current_path());
        if (fs::is_directory (current / "Presets") && fs::is_directory (current / "Samples"))
            addInitialRoot (current);
#ifdef _WIN32
        for (const char* variable : { "ProgramFiles", "ProgramFiles(x86)" })
        {
            if (const auto* value = std::getenv (variable); value != nullptr && *value != '\0')
            {
                const auto installed = fs::path (value) / "M35 Vocal Engine";
                std::error_code error;
                if (fs::is_directory (installed / "Presets", error)
                    && fs::is_directory (installed / "Samples", error))
                    addInitialRoot (installed);
            }
        }
#endif
    }

    if (asyncRescan_.load())
        enableAsyncRescan();
    else
        rescan();
}

PresetLibrary::~PresetLibrary()
{
    shutdown();
}

void PresetLibrary::enableAsyncRescan()
{
    if (rescanThread_.joinable()) return;
    asyncRescan_ = true;
    {
        std::lock_guard lock (rescanMutex_);
        rescanStopping_ = false;
    }
    rescanThread_ = std::thread (&PresetLibrary::rescanLoop, this);
    rescanCondition_.notify_all();
}

void PresetLibrary::setRescanCallback (std::function<void()> callback)
{
    std::lock_guard lock (rescanMutex_);
    rescanCallback_ = std::move (callback);
}

void PresetLibrary::runAsync (std::function<void()> task,
                              std::function<void (const std::string&)> callback)
{
    if (! task) return;

    if (! asyncRescan_.load())
    {
        bool stopping = false;
        {
            std::lock_guard lock (rescanMutex_);
            stopping = rescanStopping_;
        }
        if (stopping)
        {
            if (callback) callback ("Library is shutting down");
            return;
        }
        executeAsyncTask ({ std::move (task), std::move (callback) });
        return;
    }

    bool accepted = false;
    {
        std::lock_guard lock (rescanMutex_);
        if (! rescanStopping_)
        {
            asyncTasks_.push_back ({ std::move (task), std::move (callback) });
            accepted = true;
        }
    }
    if (! accepted)
    {
        if (callback) callback ("Library is shutting down");
        return;
    }
    rescanCondition_.notify_one();
}

void PresetLibrary::executeAsyncTask (AsyncTaskItem item)
{
    std::string error;
    try
    {
        item.task();
    }
    catch (const std::exception& exception)
    {
        error = exception.what();
    }
    catch (...)
    {
        error = "Unknown library operation error";
    }

    if (! error.empty())
    {
        std::lock_guard lock (mutex_);
        lastError_ = error;
    }
    if (item.callback)
    {
        try { item.callback (error); }
        catch (...) { /* A UI callback must not terminate the worker. */ }
    }
}

void PresetLibrary::shutdown()
{
    std::deque<AsyncTaskItem> cancelled;
    {
        std::lock_guard lock (rescanMutex_);
        rescanStopping_ = true;
        rescanCallback_ = nullptr;
        cancelled.swap (asyncTasks_);
    }
    rescanCondition_.notify_all();
    // shutdown() is owned by the processor/message thread, never by a task
    // running on rescanThread_ itself.
    if (rescanThread_.joinable()) rescanThread_.join();

    // Do not leave clients waiting for a queued operation during teardown.
    // These callbacks run outside the worker lock and may safely post a UI
    // cancellation message; the editor uses SafePointer for this reason.
    for (auto& item : cancelled)
    {
        if (item.callback)
        {
            try { item.callback ("Library is shutting down"); }
            catch (...) { /* Ignore callbacks during destruction. */ }
        }
    }
}

void PresetLibrary::rescanLoop()
{
    while (true)
    {
        AsyncTaskItem item;
        auto scan = false;
        {
            std::unique_lock lock (rescanMutex_);
            rescanCondition_.wait (lock, [this]
            {
                return rescanStopping_ || rescanRequested_ || ! asyncTasks_.empty();
            });
            if (rescanStopping_) return;
            if (! asyncTasks_.empty())
            {
                item = std::move (asyncTasks_.front());
                asyncTasks_.pop_front();
            }
            else
            {
                rescanRequested_ = false;
                scan = true;
            }
        }

        if (item.task)
        {
            executeAsyncTask (std::move (item));
            continue;
        }
        if (! scan) continue;

        try
        {
            rescanAndStore (getRoots());
        }
        catch (const std::exception& error)
        {
            std::lock_guard lock (mutex_);
            lastError_ = error.what();
        }
        catch (...)
        {
            std::lock_guard lock (mutex_);
            lastError_ = "Unknown library scan error";
        }

        std::function<void()> callback;
        {
            std::lock_guard lock (rescanMutex_);
            callback = rescanCallback_;
        }
        if (callback)
        {
            try { callback(); }
            catch (...) { /* A UI callback must not terminate the worker. */ }
        }
    }
}

void PresetLibrary::loadSettings()
{
    std::error_code error;
    if (! fs::is_regular_file (settingsFile_, error)) return;
    try
    {
        std::ifstream stream (settingsFile_, std::ios::binary);
        std::stringstream buffer;
        buffer << stream.rdbuf();
        const auto json = parseJson (buffer.str());
        if (const auto* roots = json.find ("libraries"))
        {
            for (const auto& item : roots->asArray())
            {
                const auto path = normalPath (item.asString());
                if (fs::is_directory (path) && std::find (roots_.begin(), roots_.end(), path) == roots_.end())
                    roots_.push_back (path);
            }
        }
        if (const auto* favorites = json.find ("favorites"))
        {
            for (const auto& [path, value] : favorites->asObject()) favorites_[pathKey (path)] = value.asBool();
        }
    }
    catch (const std::exception& errorValue)
    {
        lastError_ = "Cannot read library settings: " + std::string (errorValue.what());
    }
}

void PresetLibrary::persistSettingsLocked() const
{
    Json::Array roots;
    for (const auto& root : roots_) roots.emplace_back (root.generic_string());
    Json::Object favorites;
    for (const auto& [path, value] : favorites_) favorites[path] = value;
    const auto json = Json::object ({ { "version", 1 }, { "libraries", std::move (roots) },
                                      { "favorites", std::move (favorites) } });
    std::error_code error;
    if (settingsFile_.has_parent_path()) fs::create_directories (settingsFile_.parent_path(), error);
    if (error) return;
    auto temporary = settingsFile_;
    temporary += ".tmp";
    {
        std::ofstream stream (temporary, std::ios::binary | std::ios::trunc);
        if (! stream) return;
        stream << stringifyJson (json);
    }
    fs::remove (settingsFile_, error);
    error.clear();
    fs::rename (temporary, settingsFile_, error);
    if (error) fs::remove (temporary);
}

std::vector<fs::path> PresetLibrary::getRoots() const
{
    std::lock_guard lock (mutex_);
    return roots_;
}

std::uint64_t PresetLibrary::getRevision() const
{
    std::lock_guard lock (mutex_);
    return revision_;
}

bool PresetLibrary::addRoot (const fs::path& requestedRoot, bool persist)
{
    auto root = normalPath (requestedRoot);
    std::error_code error;
    if (! fs::is_directory (root, error)) return false;
    if (lowerCase (root.filename().string()) == "presets") root = root.parent_path();
    {
        std::lock_guard lock (mutex_);
        if (std::find (roots_.begin(), roots_.end(), root) == roots_.end()) roots_.push_back (root);
        if (persist) persistSettingsLocked();
    }
    rescan();
    return true;
}

bool PresetLibrary::removeRoot (const fs::path& requestedRoot, bool persist)
{
    const auto root = normalPath (requestedRoot);
    {
        std::lock_guard lock (mutex_);
        const auto oldSize = roots_.size();
        roots_.erase (std::remove (roots_.begin(), roots_.end(), root), roots_.end());
        if (roots_.size() == oldSize) return false;
        if (persist) persistSettingsLocked();
    }
    rescan();
    return true;
}

void PresetLibrary::rescan()
{
    if (asyncRescan_.load())
    {
        {
            std::lock_guard lock (rescanMutex_);
            if (rescanStopping_) return;
            rescanRequested_ = true;
        }
        rescanCondition_.notify_one();
        return;
    }

    std::vector<fs::path> roots;
    {
        std::lock_guard lock (mutex_);
        roots = roots_;
    }
    rescanAndStore (roots);
}

void PresetLibrary::rescanAndStore (const std::vector<fs::path>& roots)
{
    scanning_ = true;
    struct ScanFlagReset
    {
        std::atomic<bool>& flag;
        ~ScanFlagReset() { flag = false; }
    } scanFlagReset { scanning_ };

    std::vector<LibraryEntry> found;
    std::vector<std::string> errors;
    std::set<std::string> seen;
    std::set<std::string> categoryNames { "Custom" };

    for (const auto& root : roots)
    {
        const auto scanRoot = fs::is_directory (root / "Presets") ? root / "Presets" : root;
        std::error_code error;
        if (! fs::is_directory (scanRoot, error)) continue;
        // Kontakt EXHALE presets all choose from the same Samples folder.
        // Enumerate that folder once per library root, not once per preset.
        std::vector<fs::path> kontaktSampleFiles;
        bool kontaktSamplesScanned = false;

        const auto presetsRoot = root / "Presets";
        std::error_code categoryError;
        if (fs::is_directory (presetsRoot, categoryError))
        {
            for (fs::directory_iterator it (presetsRoot, fs::directory_options::skip_permission_denied, categoryError), end;
                 it != end && ! categoryError; it.increment (categoryError))
            {
                if (it->is_directory()) categoryNames.insert (it->path().filename().string());
            }
        }

        try
        {
            for (fs::recursive_directory_iterator it (scanRoot, fs::directory_options::skip_permission_denied), end;
                 it != end; ++it)
            {
                const auto path = it->path();
                if (it->is_directory())
                {
                    const auto name = lowerCase (path.filename().string());
                    if (name == "samples" || name == ".git" || name == "__pycache__") it.disable_recursion_pending();
                    continue;
                }
                if (! it->is_regular_file()) continue;
                const auto extension = lowerCase (path.extension().string());
                if (extension == ".nki" || extension == ".nksn" || extension == ".ncw")
                {
                    errors.push_back (path.string() + ": unsupported proprietary format (not loaded)");
                    continue;
                }
                if (! hasNkaExtension (path)) continue;
                if (path.filename() == "--- SCAN ---.nka") continue;
                const auto key = pathKey (path);
                if (! seen.insert (key).second) continue;
                try
                {
                    auto preset = Preset::load (path);
                    preset.library_root = root;
                    if (preset.from_kontakt_nka && preset.samples.empty() && ! kontaktSamplesScanned)
                    {
                        kontaktSamplesScanned = true;
                        const auto samplesRoot = root / "Samples";
                        std::error_code samplesError;
                        if (fs::is_directory (samplesRoot, samplesError))
                        {
                            for (fs::recursive_directory_iterator sampleIt (
                                     samplesRoot, fs::directory_options::skip_permission_denied, samplesError), sampleEnd;
                                 sampleIt != sampleEnd && ! samplesError; sampleIt.increment (samplesError))
                            {
                                if (sampleIt->is_regular_file() && hasAudioExtension (sampleIt->path()))
                                    kontaktSampleFiles.push_back (sampleIt->path());
                            }
                        }
                        std::sort (kontaktSampleFiles.begin(), kontaktSampleFiles.end(),
                                   [] (const fs::path& a, const fs::path& b)
                                   {
                                       return a.generic_string() < b.generic_string();
                                   });
                    }
                    applyKontaktSamples (preset, root,
                                         preset.from_kontakt_nka ? &kontaktSampleFiles : nullptr);
                    LibraryEntry entry { preset, normalPath (path), preset.favorite };
                    std::lock_guard lock (mutex_);
                    if (const auto favorite = favorites_.find (key); favorite != favorites_.end())
                    {
                        entry.favorite = favorite->second;
                        entry.preset.favorite = favorite->second;
                    }
                    categoryNames.insert (entry.preset.category);
                    found.push_back (std::move (entry));
                }
                catch (const std::exception& errorValue)
                {
                    errors.push_back (path.string() + ": " + errorValue.what());
                }
            }
        }
        catch (const std::exception& errorValue)
        {
            errors.push_back (scanRoot.string() + ": " + errorValue.what());
        }
    }

    std::sort (found.begin(), found.end(), [] (const LibraryEntry& a, const LibraryEntry& b)
    {
        if (lowerCase (a.preset.category) != lowerCase (b.preset.category))
            return lowerCase (a.preset.category) < lowerCase (b.preset.category);
        return lowerCase (a.preset.name) < lowerCase (b.preset.name);
    });
    {
        std::lock_guard lock (mutex_);
        entries_ = std::move (found);
        categories_ = std::move (categoryNames);
        lastError_ = joinErrors (errors);
        ++revision_;
    }
}

std::vector<LibraryEntry> PresetLibrary::entries() const
{
    std::lock_guard lock (mutex_);
    return entries_;
}

std::vector<LibraryEntry> PresetLibrary::query (const std::string& search,
                                                 const std::string& category,
                                                 bool favoritesOnly,
                                                 std::size_t* totalEntries) const
{
    const auto needle = lowerCase (search);
    const auto wantedCategory = lowerCase (category);
    const auto source = entries();
    if (totalEntries != nullptr) *totalEntries = source.size();
    std::vector<LibraryEntry> result;
    for (const auto& entry : source)
    {
        if (favoritesOnly && ! entry.favorite) continue;
        if (! wantedCategory.empty() && wantedCategory != "all" && wantedCategory != "*"
            && lowerCase (entry.preset.category) != wantedCategory) continue;
        if (! needle.empty() && lowerCase (entry.preset.name).find (needle) == std::string::npos
            && lowerCase (entry.preset.description).find (needle) == std::string::npos) continue;
        result.push_back (entry);
    }
    return result;
}

std::vector<std::string> PresetLibrary::categories() const
{
    std::lock_guard lock (mutex_);
    return { categories_.begin(), categories_.end() };
}

fs::path PresetLibrary::rootForPath (const fs::path& path) const
{
    const auto normalized = normalPath (path);
    std::lock_guard lock (mutex_);
    fs::path best;
    for (const auto& root : roots_)
    {
        if (pathStartsWith (normalized, root) && root.string().size() >= best.string().size()) best = root;
    }
    return best;
}

Preset PresetLibrary::loadPreset (const fs::path& path) const
{
    auto preset = Preset::load (path);
    preset.library_root = rootForPath (path);
    applyKontaktSamples (preset, preset.library_root);
    std::lock_guard lock (mutex_);
    if (const auto favorite = favorites_.find (pathKey (path)); favorite != favorites_.end())
        preset.favorite = favorite->second;
    return preset;
}

fs::path PresetLibrary::resolveSample (const Preset& preset, const std::string& file) const
{
    const fs::path requested (file);
    if (requested.is_absolute()) return requested.lexically_normal();

    std::vector<fs::path> candidates;
    const auto sourceDirectory = preset.source_path.has_parent_path() ? preset.source_path.parent_path() : fs::current_path();
    const auto root = ! preset.library_root.empty() ? preset.library_root : rootForPath (preset.source_path);
    candidates.push_back (sourceDirectory / requested);
    if (! root.empty()) candidates.push_back (root / requested);
    candidates.push_back (sourceDirectory / "Samples" / requested);
    if (! root.empty()) candidates.push_back (root / "Samples" / requested);
    auto ancestor = sourceDirectory;
    for (int i = 0; i < 5 && ! ancestor.empty(); ++i, ancestor = ancestor.parent_path())
    {
        candidates.push_back (ancestor / requested);
        candidates.push_back (ancestor / "Samples" / requested);
    }
    for (const auto& candidate : candidates)
    {
        std::error_code error;
        if (fs::is_regular_file (candidate, error)) return normalPath (candidate);
    }
    return normalPath (candidates.front());
}

void PresetLibrary::applyKontaktSamples (Preset& preset, const fs::path& requestedRoot,
                                           const std::vector<fs::path>* cachedFiles) const
{
    if (! preset.from_kontakt_nka || ! preset.samples.empty()) return;

    auto root = ! requestedRoot.empty() ? normalPath (requestedRoot)
                                        : rootForPath (preset.source_path);
    if (root.empty()) root = normalPath (fs::current_path());
    const auto samplesRoot = root / "Samples";
    std::vector<fs::path> discoveredFiles;
    const std::vector<fs::path>* files = cachedFiles;
    if (files == nullptr)
    {
        std::error_code error;
        if (fs::is_directory (samplesRoot, error))
        {
            for (fs::recursive_directory_iterator it (samplesRoot,
                                                     fs::directory_options::skip_permission_denied,
                                                     error), end;
                 it != end && ! error; it.increment (error))
            {
                if (it->is_regular_file() && hasAudioExtension (it->path()))
                    discoveredFiles.push_back (it->path());
            }
        }
        std::sort (discoveredFiles.begin(), discoveredFiles.end(),
                   [] (const fs::path& a, const fs::path& b)
                   {
                       return a.generic_string() < b.generic_string();
                   });
        files = &discoveredFiles;
    }
    if (files->empty())
    {
        preset.description += " No local samples found.";
        return;
    }

    const auto samplePath = normalPath ((*files)[stableHash (preset.name) % files->size()]);
    const auto relative = samplePath.lexically_relative (root);
    const auto relativeString = relative.generic_string();
    const auto outside = relativeString == ".." || relativeString.rfind ("../", 0) == 0;

    SampleSpec sample;
    sample.file = ! relative.empty() && ! outside ? relativeString : samplePath.generic_string();
    sample.root_note = 60;
    sample.volume = 0.8f;
    sample.loop = preset.engine == EngineMode::Loops;
    preset.samples.push_back (sample);
}

void PresetLibrary::importSamples (Preset& preset, const fs::path& sourcePreset, const fs::path& root)
{
    const auto destinationDirectory = root / "Samples" / "Imported";
    for (auto& sample : preset.samples)
    {
        const auto source = resolveSample (preset, sample.file);
        std::error_code error;
        if (! fs::is_regular_file (source, error)) continue;
        fs::create_directories (destinationDirectory, error);
        if (error) continue;
        auto destination = uniquePath (destinationDirectory / safeFileName (source.filename().string()));
        fs::copy_file (source, destination, fs::copy_options::none, error);
        if (error) continue;
        sample.file = "Samples/Imported/" + destination.filename().string();
    }
    preset.source_path = normalPath (sourcePreset);
    preset.library_root = root;
}

fs::path PresetLibrary::savePreset (Preset preset, const fs::path& destination)
{
    const auto sourceRoot = ! preset.library_root.empty() ? normalPath (preset.library_root)
                                                          : rootForPath (preset.source_path);
    auto destinationRoot = destination.empty() ? fs::path {} : rootForPath (destination);
    auto root = ! sourceRoot.empty() ? sourceRoot : destinationRoot;
    if (root.empty())
    {
        std::lock_guard lock (mutex_);
        if (! roots_.empty()) root = roots_.front();
    }

    fs::path output = destination;
    if (output.empty())
    {
        if (! preset.source_path.empty()) output = preset.source_path;
        else
        {
            if (root.empty()) throw std::runtime_error ("Select a library before saving a preset");
            output = root / "Presets" / safeFileName (preset.category) / (safeFileName (preset.name) + ".nka");
        }
    }
    output = normalPath (output);
    destinationRoot = rootForPath (output);
    if (root.empty()) root = destinationRoot;

    const auto resolutionRoot = ! sourceRoot.empty() ? sourceRoot : root;
    const auto rootChanged = destinationRoot.empty()
                             || (! sourceRoot.empty() && pathKey (sourceRoot) != pathKey (destinationRoot));
    if (rootChanged)
    {
        // A preset moved to another library (or outside all registered
        // libraries) cannot keep root-relative sample paths unchanged.
        preset.library_root = resolutionRoot;
        for (auto& sample : preset.samples)
        {
            if (fs::path (sample.file).is_relative())
            {
                const auto resolved = resolveSample (preset, sample.file);
                std::error_code sampleError;
                if (fs::is_regular_file (resolved, sampleError)) sample.file = normalPath (resolved).generic_string();
            }
        }
    }
    preset.source_path = output;
    preset.library_root = destinationRoot;
    preset.save (output);
    rescan();
    return output;
}

fs::path PresetLibrary::importFile (const fs::path& source, const fs::path& requestedRoot,
                                    const std::string& category)
{
    if (! hasNkaExtension (source)) throw std::invalid_argument ("Only .nka presets can be imported");
    auto root = normalPath (requestedRoot);
    if (lowerCase (root.filename().string()) == "presets") root = root.parent_path();
    if (! fs::is_directory (root)) throw std::invalid_argument ("Import library does not exist");
    auto preset = loadPreset (source);
    if (! category.empty()) preset.category = safeFileName (category);
    if (preset.category.empty()) preset.category = "Custom";
    importSamples (preset, source, root);
    const auto destination = uniquePath (root / "Presets" / safeFileName (preset.category)
                                         / (safeFileName (preset.name) + ".nka"));
    preset.save (destination);
    rescan();
    return destination;
}

std::vector<fs::path> PresetLibrary::importFolder (const fs::path& source, const fs::path& root,
                                                    const std::string& category)
{
    if (! fs::is_directory (source)) throw std::invalid_argument ("Import folder does not exist");
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it (source, fs::directory_options::skip_permission_denied), end;
         it != end; ++it)
    {
        if (it->is_regular_file() && hasNkaExtension (it->path())) files.push_back (it->path());
    }
    std::vector<fs::path> imported;
    for (const auto& file : files)
    {
        try { imported.push_back (importFile (file, root, category)); }
        catch (const std::exception&) { /* Continue importing the remaining valid presets. */ }
    }
    if (imported.empty() && ! files.empty()) throw std::runtime_error ("No valid NKA presets were imported");
    return imported;
}

fs::path PresetLibrary::createCategory (const fs::path& requestedRoot, const std::string& category)
{
    auto root = normalPath (requestedRoot);
    if (lowerCase (root.filename().string()) == "presets") root = root.parent_path();
    const auto destination = root / "Presets" / safeFileName (category);
    std::error_code error;
    fs::create_directories (destination, error);
    if (error) throw std::runtime_error ("Cannot create category: " + error.message());
    rescan();
    return destination;
}

fs::path PresetLibrary::duplicatePreset (const fs::path& source)
{
    auto preset = loadPreset (source);
    preset.name = "Copy of " + preset.name;
    const auto destination = uniquePath (source.parent_path() / (safeFileName (preset.name) + ".nka"));
    preset.source_path = destination;
    preset.save (destination);
    rescan();
    return destination;
}

bool PresetLibrary::deletePreset (const fs::path& path)
{
    const auto normalized = normalPath (path);
    bool known = false;
    for (const auto& entry : entries()) known = known || normalPath (entry.path) == normalized;
    if (! known || ! hasNkaExtension (normalized)) return false;
    const auto root = rootForPath (normalized);
    if (root.empty() || ! pathStartsWith (normalized, root)) return false;
    std::error_code error;
    const auto result = fs::remove (normalized, error);
    if (! error && result) rescan();
    return result && ! error;
}

void PresetLibrary::setFavorite (const fs::path& path, bool favorite)
{
    const auto key = pathKey (path);
    {
        std::lock_guard lock (mutex_);
        favorites_[key] = favorite;
        for (auto& entry : entries_)
        {
            if (pathKey (entry.path) == key)
            {
                entry.favorite = favorite;
                entry.preset.favorite = favorite;
            }
        }
        persistSettingsLocked();
        ++revision_;
    }
}

std::string PresetLibrary::lastError() const
{
    std::lock_guard lock (mutex_);
    return lastError_;
}

} // namespace m35
