#pragma once

#include "Json.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace m35
{

enum class EngineMode
{
    Notes,
    Slices,
    Loops
};

enum class PlaybackMode
{
    OneShot,
    Loop,
    Gated
};

EngineMode engineFromString (const std::string& value);
std::string engineToString (EngineMode value);
PlaybackMode playbackFromString (const std::string& value);
std::string playbackToString (PlaybackMode value);

struct Envelope
{
    float attack = 0.01f;
    float decay = 0.20f;
    float sustain = 0.80f;
    float release = 0.35f;
};

struct Effects
{
    float reverb = 0.0f;
    float delay = 0.0f;
    float chorus = 0.0f;
    float phaser = 0.0f;
    float flanger = 0.0f;
    float distortion = 0.0f;
    float eq_low = 0.0f;
    float eq_mid = 0.0f;
    float eq_high = 0.0f;
    // Filter amounts are 0 (bypass) to 1 (maximum filtering).
    float low_pass = 0.0f;
    float high_pass = 0.0f;
    float compressor = 0.0f;
};

struct SampleSpec
{
    std::string file;
    int root_note = 60;
    float volume = 1.0f;
    float pitch = 0.0f;
    float pan = 0.0f;
    float start = 0.0f;
    float end = 1.0f;
    bool reverse = false;
    bool loop = false;
};

struct SliceSpec
{
    int note = 60;
    int sample_index = 0;
    int root_note = 60;
    float start = 0.0f;
    float end = 1.0f;
};

struct Preset
{
    std::string format = "M35_NKA";
    int version = 1;
    std::string name = "Untitled";
    std::string category = "Custom";
    std::string author = "M35";
    std::string description;
    EngineMode engine = EngineMode::Notes;
    PlaybackMode playback = PlaybackMode::OneShot;
    std::vector<SampleSpec> samples;
    std::vector<SliceSpec> slices;
    // MIDI note -> index in slices (or sample index when slices are implicit).
    std::map<int, int> midi_mapping;
    Effects effects;
    Envelope envelope;
    float master_volume = 1.0f;
    float pitch_shift = 0.0f;
    float time_stretch = 1.0f;
    float loop_beats = 1.0f;
    int slice_count = 8;
    bool favorite = false;

    // Runtime locations and import state are deliberately not written into
    // the portable JSON. Kontakt EXHALE arrays are imported as approximations;
    // the library assigns local samples because the NKA contains no waveform.
    std::filesystem::path source_path;
    std::filesystem::path library_root;
    bool from_kontakt_nka = false;

    Json toJson() const;
    static Preset fromJson (const Json& json);
    static Preset load (const std::filesystem::path& path);
    void save (const std::filesystem::path& path) const;
    void validate() const;
};

} // namespace m35
