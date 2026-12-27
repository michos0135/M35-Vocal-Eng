#pragma once

#include "Preset.hpp"

#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace m35
{

struct LibraryEntry
{
    Preset preset;
    std::filesystem::path path;
    bool favorite = false;
};

class PresetLibrary final
{
public:
    explicit PresetLibrary (std::filesystem::path settingsFile = {});

    static std::filesystem::path defaultSettingsFile();

    std::vector<std::filesystem::path> getRoots() const;
    bool addRoot (const std::filesystem::path& root, bool persist = true);
    bool removeRoot (const std::filesystem::path& root, bool persist = true);
    void rescan();

    std::vector<LibraryEntry> entries() const;
    std::vector<LibraryEntry> query (const std::string& search = {},
                                     const std::string& category = {},
                                     bool favoritesOnly = false) const;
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
    std::map<std::string, bool> favorites_;
    std::string lastError_;

    void loadSettings();
    void persistSettingsLocked() const;
    std::filesystem::path rootForPath (const std::filesystem::path& path) const;
    void rescanAndStore (const std::vector<std::filesystem::path>& roots);
    void importSamples (Preset& preset, const std::filesystem::path& sourcePreset,
                        const std::filesystem::path& root);
};

std::string lowerCase (std::string value);
std::string safeFileName (const std::string& value);

} // namespace m35
