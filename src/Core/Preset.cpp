#include "Preset.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace m35
{
namespace
{

std::string lower (std::string value)
{
    std::transform (value.begin(), value.end(), value.begin(), [] (unsigned char c)
    {
        return static_cast<char> (std::tolower (c));
    });
    return value;
}

std::string trim (std::string value)
{
    const auto notSpace = [] (unsigned char c) { return ! std::isspace (c); };
    const auto first = std::find_if (value.begin(), value.end(), notSpace);
    const auto last = std::find_if (value.rbegin(), value.rend(), notSpace).base();
    if (first >= last) return {};
    return std::string (first, last);
}

const Json* member (const Json& object, const char* key)
{
    return object.find (key);
}

std::string stringMember (const Json& object, const char* key, const std::string& fallback = {})
{
    if (const auto* value = member (object, key)) return value->asString();
    return fallback;
}

double numberMember (const Json& object, const char* key, double fallback)
{
    if (const auto* value = member (object, key)) return value->asNumber();
    return fallback;
}

int intMember (const Json& object, const char* key, int fallback)
{
    if (const auto* value = member (object, key)) return value->asInt();
    return fallback;
}

bool boolMember (const Json& object, const char* key, bool fallback = false)
{
    if (const auto* value = member (object, key)) return value->asBool();
    return fallback;
}

Json effectsToJson (const Effects& effects)
{
    return Json::object ({
        { "reverb", effects.reverb }, { "delay", effects.delay },
        { "chorus", effects.chorus }, { "phaser", effects.phaser },
        { "flanger", effects.flanger }, { "distortion", effects.distortion },
        { "eq_low", effects.eq_low }, { "eq_mid", effects.eq_mid },
        { "eq_high", effects.eq_high }, { "low_pass", effects.low_pass },
        { "high_pass", effects.high_pass }, { "compressor", effects.compressor }
    });
}

Effects effectsFromJson (const Json& json)
{
    Effects result;
    if (const auto* value = member (json, "reverb")) result.reverb = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "delay")) result.delay = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "chorus")) result.chorus = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "phaser")) result.phaser = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "flanger")) result.flanger = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "distortion")) result.distortion = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "eq_low")) result.eq_low = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "eq_mid")) result.eq_mid = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "eq_high")) result.eq_high = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "low_pass")) result.low_pass = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "high_pass")) result.high_pass = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "compressor")) result.compressor = static_cast<float> (value->asNumber());
    return result;
}

Json envelopeToJson (const Envelope& envelope)
{
    return Json::object ({
        { "attack", envelope.attack }, { "decay", envelope.decay },
        { "sustain", envelope.sustain }, { "release", envelope.release }
    });
}

Envelope envelopeFromJson (const Json& json)
{
    Envelope result;
    if (const auto* value = member (json, "attack")) result.attack = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "decay")) result.decay = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "sustain")) result.sustain = static_cast<float> (value->asNumber());
    if (const auto* value = member (json, "release")) result.release = static_cast<float> (value->asNumber());
    return result;
}

std::filesystem::path withNkaExtension (std::filesystem::path path)
{
    if (path.extension().empty()) path.replace_extension (".nka");
    if (lower (path.extension().string()) != ".nka")
        throw std::invalid_argument ("Preset destination must use the .nka extension");
    return path;
}

EngineMode kontaktMode (int category)
{
    const auto mask = static_cast<unsigned int> (category) & 0xF0000000u;
    if (mask == 0x10000000u) return EngineMode::Notes;
    if (mask == 0x20000000u) return EngineMode::Slices;
    if (mask == 0x40000000u) return EngineMode::Loops;
    throw std::invalid_argument ("Unknown Kontakt EXHALE category mask");
}

std::string kontaktCategory (const std::string& name, EngineMode mode)
{
    if (name.rfind ("AMB ", 0) == 0) return "EXHALE Ambient";
    if (name.rfind ("IND ", 0) == 0) return "EXHALE Indie";
    switch (mode)
    {
        case EngineMode::Notes: return "EXHALE Notes";
        case EngineMode::Slices: return "EXHALE Slices";
        case EngineMode::Loops: return "EXHALE Loops";
    }
    return "EXHALE Notes";
}

Preset kontaktPresetFromText (const std::string& text, const std::filesystem::path& path)
{
    if (path.filename() == "--- SCAN ---.nka")
        throw std::invalid_argument ("Kontakt scan control is not a playable preset");

    std::istringstream input (text);
    std::string line;
    if (! std::getline (input, line) || trim (line) != "%presets__buffer")
        throw std::invalid_argument ("Not a Kontakt EXHALE preset array");

    std::vector<int> values;
    while (std::getline (input, line))
    {
        line = trim (line);
        if (line.empty()) continue;
        int value = 0;
        const auto parsed = std::from_chars (line.data(), line.data() + line.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != line.data() + line.size())
            throw std::invalid_argument ("Non-integer value in Kontakt EXHALE array");
        values.push_back (value);
    }
    // EXHALE preset buffers have a fixed 3000-entry layout. Restricting the
    // importer to that layout avoids misreading unrelated Kontakt arrays.
    if (values.size() != 3000)
        throw std::invalid_argument ("Unsupported Kontakt EXHALE array size");

    Preset result;
    result.name = path.stem().string();
    if (result.name.empty()) result.name = "Untitled";
    result.engine = kontaktMode (values[4]);
    result.category = kontaktCategory (result.name, result.engine);
    result.playback = result.engine == EngineMode::Loops ? PlaybackMode::Loop
                                                           : PlaybackMode::OneShot;
    result.description = "Approximate import of Kontakt EXHALE NKA; original audio requires samples";
    result.from_kontakt_nka = true;
    result.master_volume = 0.8f;
    result.loop_beats = result.engine == EngineMode::Loops ? 2.0f : 1.0f;

    if (result.engine == EngineMode::Slices)
    {
        const int notes[] = { 60, 62, 64, 65, 67, 69, 71, 72 };
        for (int index = 0; index < 8; ++index)
        {
            SliceSpec slice;
            slice.note = notes[index];
            slice.sample_index = 0;
            slice.root_note = notes[index];
            slice.start = static_cast<float> (index) / 8.0f;
            slice.end = static_cast<float> (index + 1) / 8.0f;
            result.slices.push_back (slice);
            result.midi_mapping[notes[index]] = index;
        }
    }
    result.validate();
    return result;
}

} // namespace

EngineMode engineFromString (const std::string& value)
{
    const auto normalized = lower (value);
    if (normalized == "notes") return EngineMode::Notes;
    if (normalized == "slices") return EngineMode::Slices;
    if (normalized == "loops") return EngineMode::Loops;
    throw std::invalid_argument ("Unknown M35 engine mode: " + value);
}

std::string engineToString (EngineMode value)
{
    switch (value)
    {
        case EngineMode::Notes: return "NOTES";
        case EngineMode::Slices: return "SLICES";
        case EngineMode::Loops: return "LOOPS";
    }
    return "NOTES";
}

PlaybackMode playbackFromString (const std::string& value)
{
    const auto normalized = lower (value);
    if (normalized == "one_shot" || normalized == "oneshot") return PlaybackMode::OneShot;
    if (normalized == "loop") return PlaybackMode::Loop;
    if (normalized == "gated") return PlaybackMode::Gated;
    throw std::invalid_argument ("Unknown M35 playback mode: " + value);
}

std::string playbackToString (PlaybackMode value)
{
    switch (value)
    {
        case PlaybackMode::OneShot: return "ONE_SHOT";
        case PlaybackMode::Loop: return "LOOP";
        case PlaybackMode::Gated: return "GATED";
    }
    return "ONE_SHOT";
}

Json Preset::toJson() const
{
    Json::Array sampleArray;
    for (const auto& sample : samples)
    {
        sampleArray.emplace_back (Json::object ({
            { "file", sample.file }, { "root_note", sample.root_note },
            { "volume", sample.volume }, { "pitch", sample.pitch }, { "pan", sample.pan },
            { "start", sample.start }, { "end", sample.end },
            { "reverse", sample.reverse }, { "loop", sample.loop }
        }));
    }

    Json::Array sliceArray;
    for (const auto& slice : slices)
    {
        sliceArray.emplace_back (Json::object ({
            { "note", slice.note }, { "sample_index", slice.sample_index },
            { "root_note", slice.root_note }, { "start", slice.start }, { "end", slice.end }
        }));
    }

    Json::Object mapping;
    for (const auto& [note, index] : midi_mapping) mapping[std::to_string (note)] = index;

    return Json::object ({
        { "format", format }, { "version", version }, { "name", name },
        { "category", category }, { "author", author }, { "description", description },
        { "engine", engineToString (engine) }, { "playback", playbackToString (playback) },
        { "samples", std::move (sampleArray) }, { "slices", std::move (sliceArray) },
        { "midi_mapping", std::move (mapping) }, { "effects", effectsToJson (effects) },
        { "envelope", envelopeToJson (envelope) }, { "master_volume", master_volume },
        { "pitch_shift", pitch_shift }, { "time_stretch", time_stretch },
        { "loop_beats", loop_beats }, { "slice_count", slice_count }, { "favorite", favorite }
    });
}

Preset Preset::fromJson (const Json& json)
{
    if (! json.isObject()) throw std::invalid_argument ("NKA root must be a JSON object");
    Preset result;
    result.format = stringMember (json, "format", "M35_NKA");
    result.version = intMember (json, "version", 1);
    result.name = stringMember (json, "name", "Untitled");
    result.category = stringMember (json, "category", "Custom");
    result.author = stringMember (json, "author", "M35");
    result.description = stringMember (json, "description");
    result.engine = engineFromString (stringMember (json, "engine", "NOTES"));
    result.playback = playbackFromString (stringMember (json, "playback", "ONE_SHOT"));
    result.master_volume = static_cast<float> (numberMember (json, "master_volume", 1.0));
    result.pitch_shift = static_cast<float> (numberMember (json, "pitch_shift", 0.0));
    result.time_stretch = static_cast<float> (numberMember (json, "time_stretch", 1.0));
    result.loop_beats = static_cast<float> (numberMember (json, "loop_beats", 1.0));
    result.slice_count = intMember (json, "slice_count", 8);
    result.favorite = boolMember (json, "favorite", false);

    if (const auto* value = member (json, "samples"))
    {
        for (const auto& item : value->asArray())
        {
            SampleSpec sample;
            sample.file = stringMember (item, "file");
            sample.root_note = intMember (item, "root_note", 60);
            sample.volume = static_cast<float> (numberMember (item, "volume", 1.0));
            sample.pitch = static_cast<float> (numberMember (item, "pitch", 0.0));
            sample.pan = static_cast<float> (numberMember (item, "pan", 0.0));
            sample.start = static_cast<float> (numberMember (item, "start", 0.0));
            sample.end = static_cast<float> (numberMember (item, "end", 1.0));
            sample.reverse = boolMember (item, "reverse", false);
            sample.loop = boolMember (item, "loop", false);
            result.samples.push_back (std::move (sample));
        }
    }

    if (const auto* value = member (json, "slices"))
    {
        for (const auto& item : value->asArray())
        {
            SliceSpec slice;
            slice.note = intMember (item, "note", 60);
            slice.sample_index = intMember (item, "sample_index", 0);
            slice.root_note = intMember (item, "root_note", 60);
            slice.start = static_cast<float> (numberMember (item, "start", 0.0));
            slice.end = static_cast<float> (numberMember (item, "end", 1.0));
            result.slices.push_back (slice);
        }
    }

    if (const auto* value = member (json, "midi_mapping"))
    {
        for (const auto& [note, index] : value->asObject())
        {
            try { result.midi_mapping[std::stoi (note)] = index.asInt(); }
            catch (const std::exception&) { throw std::invalid_argument ("Invalid MIDI mapping key: " + note); }
        }
    }

    if (const auto* value = member (json, "effects")) result.effects = effectsFromJson (*value);
    if (const auto* value = member (json, "envelope")) result.envelope = envelopeFromJson (*value);
    result.validate();
    return result;
}

Preset Preset::load (const std::filesystem::path& path)
{
    std::ifstream stream (path, std::ios::binary);
    if (! stream) throw std::runtime_error ("Cannot open preset: " + path.string());
    stream.seekg (0, std::ios::end);
    const auto size = stream.tellg();
    if (size < 0 || size > 16 * 1024 * 1024) throw std::runtime_error ("Preset is empty or too large");
    stream.seekg (0, std::ios::beg);
    std::string text (static_cast<std::size_t> (size), '\0');
    if (size > 0 && ! stream.read (text.data(), size)) throw std::runtime_error ("Cannot read preset");
    const auto firstLineEnd = text.find ('\n');
    const auto firstLine = trim (text.substr (0, firstLineEnd));
    Preset result;
    if (firstLine == "%presets__buffer")
        result = kontaktPresetFromText (text, path);
    else
        result = fromJson (parseJson (text));
    result.source_path = std::filesystem::absolute (path).lexically_normal();
    return result;
}

void Preset::save (const std::filesystem::path& requestedPath) const
{
    validate();
    const auto path = withNkaExtension (requestedPath);
    std::error_code error;
    if (path.has_parent_path()) std::filesystem::create_directories (path.parent_path(), error);
    if (error) throw std::runtime_error ("Cannot create preset directory: " + error.message());

    auto temporary = path;
    temporary += ".tmp";
    {
        std::ofstream stream (temporary, std::ios::binary | std::ios::trunc);
        if (! stream) throw std::runtime_error ("Cannot write preset: " + temporary.string());
        stream << stringifyJson (toJson());
        stream.flush();
        if (! stream) throw std::runtime_error ("Cannot flush preset");
    }

    auto backup = path;
    backup += ".bak";
    const auto hadExisting = std::filesystem::exists (path, error);
    error.clear();
    std::filesystem::remove (backup, error);
    error.clear();
    if (hadExisting)
    {
        std::filesystem::rename (path, backup, error);
        if (error)
        {
            std::filesystem::remove (temporary);
            throw std::runtime_error ("Cannot back up preset: " + error.message());
        }
    }
    std::filesystem::rename (temporary, path, error);
    if (error)
    {
        const auto replaceError = error.message();
        if (hadExisting)
        {
            std::error_code restoreError;
            std::filesystem::rename (backup, path, restoreError);
        }
        std::filesystem::remove (temporary);
        throw std::runtime_error ("Cannot replace preset: " + replaceError);
    }
    std::filesystem::remove (backup, error);
}

void Preset::validate() const
{
    if (format != "M35_NKA") throw std::invalid_argument ("Invalid NKA format identifier");
    if (version != 1) throw std::invalid_argument ("Unsupported NKA version");
    if (name.empty()) throw std::invalid_argument ("Preset name cannot be empty");
    if (category.empty()) throw std::invalid_argument ("Preset category cannot be empty");
    if (slice_count < 1 || slice_count > 128) throw std::invalid_argument ("slice_count must be between 1 and 128");
    if (! std::isfinite (loop_beats) || loop_beats < 0.001f || loop_beats > 64.0f)
        throw std::invalid_argument ("loop_beats must be in [0.001, 64]");
    if (! std::isfinite (time_stretch) || time_stretch < 0.05f || time_stretch > 16.0f)
        throw std::invalid_argument ("time_stretch must be in [0.05, 16]");
    if (! std::isfinite (master_volume) || ! std::isfinite (pitch_shift)
        || master_volume < 0.0f || master_volume > 4.0f || std::abs (pitch_shift) > 48.0f)
        throw std::invalid_argument ("Master volume or pitch shift is out of range");
    const auto unitEffect = [] (float value) { return std::isfinite (value) && value >= 0.0f && value <= 1.0f; };
    const auto validEq = [] (float value) { return std::isfinite (value) && std::abs (value) <= 1.0f; };
    if (! unitEffect (effects.reverb) || ! unitEffect (effects.delay) || ! unitEffect (effects.chorus)
        || ! unitEffect (effects.phaser) || ! unitEffect (effects.flanger) || ! unitEffect (effects.distortion)
        || ! unitEffect (effects.low_pass) || ! unitEffect (effects.high_pass) || ! unitEffect (effects.compressor)
        || ! validEq (effects.eq_low) || ! validEq (effects.eq_mid) || ! validEq (effects.eq_high))
        throw std::invalid_argument ("Effect values are out of range");
    if (! std::isfinite (envelope.attack) || ! std::isfinite (envelope.decay)
        || ! std::isfinite (envelope.sustain) || ! std::isfinite (envelope.release)
        || envelope.attack < 0.0f || envelope.attack > 5.0f
        || envelope.decay < 0.0f || envelope.decay > 5.0f
        || envelope.release < 0.0f || envelope.release > 8.0f
        || envelope.sustain < 0.0f || envelope.sustain > 1.0f)
        throw std::invalid_argument ("Invalid ADSR values");
    for (const auto& sample : samples)
    {
        if (sample.file.empty()) throw std::invalid_argument ("Sample file cannot be empty");
        if (sample.root_note < 0 || sample.root_note > 127) throw std::invalid_argument ("Invalid sample root note");
        if (! std::isfinite (sample.volume) || ! std::isfinite (sample.pitch) || ! std::isfinite (sample.pan)
            || sample.volume < 0.0f || sample.volume > 4.0f || std::abs (sample.pitch) > 48.0f
            || sample.pan < -1.0f || sample.pan > 1.0f)
            throw std::invalid_argument ("Invalid sample volume, pitch or pan");
        if (! std::isfinite (sample.start) || ! std::isfinite (sample.end)
            || sample.start < 0.0f || sample.end > 1.0f || sample.start >= sample.end)
            throw std::invalid_argument ("Invalid sample start/end range");
    }
    for (const auto& slice : slices)
    {
        if (slice.note < 0 || slice.note > 127 || slice.root_note < 0 || slice.root_note > 127
            || slice.sample_index < 0 || ! std::isfinite (slice.start) || ! std::isfinite (slice.end)
            || slice.start < 0.0f || slice.end > 1.0f || slice.start >= slice.end)
            throw std::invalid_argument ("Invalid slice mapping");
    }
    for (const auto& [note, index] : midi_mapping)
        if (note < 0 || note > 127 || index < 0) throw std::invalid_argument ("Invalid MIDI mapping");
}

} // namespace m35
