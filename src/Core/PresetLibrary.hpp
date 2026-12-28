#pragma once

#include "Preset.hpp"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace m35
{

// Lightweight browser index. It keeps text metadata only; full preset/sample
// data is read by loadPreset() after explicit selection.
struct LibraryEntry
{
    std::string name;
    std::string category;
    std::filesystem::path path;
    bool favorite = false;
    std::string searchText;
};

class PresetLibrary final
{
public:
    explicit PresetLibrary (std::filesystem::path settingsFile = {}, bool asynchronous = false,
                            bool deferInitialization = false);
    ~PresetLibrary();

    // Performs settings and root discovery on the library worker. Plugin
    // instances defer this until after the host has completed construction.
    void initialize (const std::filesystem::path& preferredRoot = {});

    // Plugin instances use asynchronous rescans so disk I/O never blocks the
    // host scanner or the editor message thread. Core users keep synchronous
    // behavior by default.
    void enableAsyncRescan();
    void setRescanCallback (std::function<void()> callback);

    // Runs filesystem/library work serially on the asynchronous worker. The
    // callback is invoked by that worker, never while the worker lock is held;
    // GUI clients should marshal it to their message thread with callAsync().
    // Synchronous core libraries execute the task and callback inline.
    void runAsync (std::function<void()> task,
                   std::function<void (const std::string&)> callback = {});
    void shutdown();

    static std::filesystem::path defaultSettingsFile();

    std::vector<std::filesystem::path> getRoots() const;
    // Changes whenever a rescan publishes a new snapshot. The editor uses this
    // to refresh its list after asynchronous disk work completes.
    std::uint64_t getRevision() const;
    bool isScanning() const { return scanning_.load(); }
    bool addRoot (const std::filesystem::path& root, bool persist = true);
    bool removeRoot (const std::filesystem::path& root, bool persist = true);
    void rescan();

    std::vector<LibraryEntry> entries() const;
    // When totalEntries is supplied, it describes the same snapshot as the
    // returned filtered entries, even if a rescan publishes immediately after.
    std::vector<LibraryEntry> query (const std::string& search = {},
                                     const std::string& category = {},
                                     bool favoritesOnly = false,
                                     std::size_t* totalEntries = nullptr) const;
    std::vector<std::string> categories() const;

    Preset loadPreset (const std::filesystem::path& path) const;
    std::filesystem::path resolveSample (const Preset& preset, const std::string& file) const;

    std::filesystem::path savePreset (Preset preset,
                                      const std::filesystem::path& destination = {});
    std::filesystem::path importFile (const std::filesystem::path& source,
                                      const std::filesystem::path& root,
                                      const std::string& category = "Custom");
    std::vector<std::filesystem::path> importFolder (const std::filesystem::path& source,
                                                      const std::filesystem::path& root,
                                                      const std::string& category = {});
    std::filesystem::path createCategory (const std::filesystem::path& root,
                                          const std::string& category);
    std::filesystem::path duplicatePreset (const std::filesystem::path& source);
    bool deletePreset (const std::filesystem::path& path);
    void setFavorite (const std::filesystem::path& path, bool favorite);

    std::string lastError() const;

private:
    mutable std::mutex mutex_;
    std::filesystem::path settingsFile_;
    std::vector<std::filesystem::path> roots_;
    std::vector<LibraryEntry> entries_;
    std::uint64_t revision_ = 0;
    std::atomic<bool> scanning_ { false };
    std::map<std::string, bool> favorites_;
    std::string lastError_;
    std::set<std::string> categories_ { "Custom" };

    mutable std::mutex sampleFilesMutex_;
    mutable std::map<std::string, std::vector<std::filesystem::path>> sampleFilesCache_;

    std::atomic<bool> asyncRescan_ { false };
    std::atomic<bool> initializationStarted_ { false };
    std::thread rescanThread_;
    std::mutex rescanMutex_;
    std::condition_variable rescanCondition_;
    bool rescanRequested_ = false;
    std::atomic<bool> rescanStopping_ { false };
    std::function<void()> rescanCallback_;

    struct AsyncTaskItem
    {
        std::function<void()> task;
        std::function<void (const std::string&)> callback;
    };
    std::deque<AsyncTaskItem> asyncTasks_;

    void rescanLoop();
    void executeAsyncTask (AsyncTaskItem item);
    void loadSettings();
    void persistSettingsLocked() const;
    std::filesystem::path rootForPath (const std::filesystem::path& path) const;
    std::vector<std::filesystem::path> audioFilesForRoot (const std::filesystem::path& root) const;
    void rescanAndStore (const std::vector<std::filesystem::path>& roots);
    void importSamples (Preset& preset, const std::filesystem::path& sourcePreset,
                        const std::filesystem::path& root);
    void applyKontaktSamples (Preset& preset, const std::filesystem::path& root,
                              const std::vector<std::filesystem::path>* cachedFiles = nullptr) const;
};

std::string lowerCase (std::string value);
std::string safeFileName (const std::string& value);

} // namespace m35
