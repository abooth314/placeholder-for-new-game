#include "audio/score.hpp"
#include "content/audio_json.hpp"
#include "audio/synth.hpp"
#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include <numbers>
#include <set>
#include <stdexcept>

namespace curved {
namespace {
using Json = nlohmann::json;
constexpr unsigned voice_limit = 24;
double number(const Json &value, double min, double max, const char *name) {
    const double parsed = value.get<double>();
    if (!std::isfinite(parsed) || parsed < min || parsed > max)
        throw std::runtime_error(std::string("Invalid music ") + name);
    return parsed;
}
unsigned integer(const Json &value, unsigned min, unsigned max, const char *name) {
    if (!value.is_number_integer())
        throw std::runtime_error(std::string("Expected integer music ") + name);
    return static_cast<unsigned>(number(value, min, max, name));
}
std::string label(const Json &value, std::size_t limit) {
    auto result = value.get<std::string>();
    if (result.empty() || result.size() > limit)
        throw std::runtime_error("Invalid music name");
    return result;
}
void budget(const Json &rows, bool shape, std::size_t max) {
    if (!shape || rows.empty() || rows.size() > max)
        throw std::runtime_error("Music recipe has an invalid collection or exceeds its budget");
}
MusicInstrument instrument(const Json &row) {
    struct Waveform {
        std::string_view name;
        MusicWave wave;
        double default_decay = 0;
    };
    static constexpr Waveform waveforms[]{
        {"sine", MusicWave::Sine}, {"bell", MusicWave::Bell}, {"reed", MusicWave::Reed}, {"bow", MusicWave::Bow}, {"air", MusicWave::Air},
        {"pluck", MusicWave::Pluck, .7}, {"drum", MusicWave::Drum, .2}, {"shaker", MusicWave::Shaker, .08},
    };
    const auto wave = std::ranges::find(waveforms, row.at("wave").get<std::string>(), &Waveform::name);
    if (wave == std::end(waveforms))
        throw std::runtime_error("Unknown music waveform");
    const auto tremolo = row.value("tremolo", std::array<double, 2>{});
    return {wave->wave,
            static_cast<float>(std::max(1., audio_rate * number(row.at("attack"), 0, 12, "attack"))),
            static_cast<float>(std::max(1., audio_rate * number(row.at("release"), 0, 12, "release"))),
            static_cast<float>(number(row.value("decay", wave->default_decay), 0, 30, "decay")),
            static_cast<float>(number(tremolo[0], 0, 15, "tremolo rate") / audio_rate),
            static_cast<float>(number(tremolo[1], 0, 1, "tremolo depth"))};
}
MusicTrack load_track(const Json &row) {
    MusicTrack track;
    track.id = label(row.at("id"), 80);
    track.title = label(row.at("title"), 120);
    const double bpm = number(row.at("bpm"), 30, 240, "tempo");
    const unsigned steps = integer(row.at("loop_steps"), 1, 8192, "loop steps");
    const double step_frames = audio_rate * 60. / (bpm * integer(row.at("steps_per_beat"), 1, 16, "grid"));
    const double track_gain = number(row.at("gain"), 0, 1, "track gain");
    if (steps * step_frames > 240 * audio_rate)
        throw std::runtime_error("Music period exceeds four minutes");
    const auto frame = [&](unsigned step) { return static_cast<std::uint32_t>(std::lround(step * step_frames)); };
    track.frames = frame(steps);
    const auto &parts = row.at("instruments");
    budget(parts, parts.is_object(), 24);
    std::map<std::string, unsigned, std::less<>> instruments;
    for (const auto &[id, recipe] : parts.items()) {
        instruments.emplace(label(id, 40), static_cast<unsigned>(track.instruments.size()));
        track.instruments.push_back(instrument(recipe));
    }

    const auto &notes = row.at("notes");
    budget(notes, notes.is_array(), 4096);
    std::vector<std::pair<std::uint32_t, int>> edges;
    for (const auto &item : notes) {
        if (!item.is_array() || item.size() != 6)
            throw std::runtime_error("Expected six fields in a music note");
        const unsigned start = integer(item[0], 0, steps - 1, "note start");
        const auto part = instruments.find(item[1].get<std::string>());
        if (part == instruments.end())
            throw std::runtime_error("Music note references a missing instrument");
        const double key = integer(item[2], 24, 96, "MIDI key");
        const unsigned end = start + integer(item[3], 1, steps - start, "note length");
        const double gain = track_gain * number(item[4], 0, 1, "note gain");
        const double pan = (number(item[5], -1, 1, "pan") + 1.) * std::numbers::pi / 4.;
        track.notes.push_back({frame(start), frame(end), part->second,
                               440. * std::exp2((key - 69) / 12.) / audio_rate,
                               {static_cast<float>(gain * std::cos(pan)), static_cast<float>(gain * std::sin(pan))}});
        edges.emplace_back(frame(start), 1);
        edges.emplace_back(frame(end), -1);
    }
    std::ranges::sort(edges);
    int sounding = 0;
    for (const auto &[at, change] : edges) {
        (void)at;
        sounding += change;
        if (sounding > static_cast<int>(voice_limit))
            throw std::runtime_error("Music score exceeds 24 simultaneous notes");
    }
    std::ranges::stable_sort(track.notes, {}, &MusicNote::start);
    return track;
}
} // namespace

void merge_music_score(MusicLibrary &library, std::string_view text, bool replace) {
    const auto root = parse_audio_json(text);
    if (root.at("schema") != 1)
        throw std::runtime_error("Unsupported music recipe schema");
    const auto &tracks = root.at("tracks");
    const auto &maps = root.at("playlists");
    budget(tracks, tracks.is_array(), 24);
    if (!maps.is_object() || maps.size() > 32)
        throw std::runtime_error("Invalid music playlist budget");
    std::set<std::string> seen;
    for (const auto &recipe : tracks) {
        auto track = load_track(recipe);
        if (!seen.insert(track.id).second || (!replace && library.tracks.contains(track.id)))
            throw std::runtime_error("Duplicate music track ID without replace permission: " + track.id);
        const auto id = track.id;
        library.tracks.insert_or_assign(id, std::move(track));
    }
    for (const auto &[map, entries] : maps.items()) {
        budget(entries, entries.is_array(), 24);
        const auto id = label(map, 80);
        if (!replace && library.playlists.contains(id))
            throw std::runtime_error("Duplicate music playlist without replace permission: " + id);
        MusicPlaylist playlist;
        for (const auto &entry : entries) {
            const auto track_id = label(entry, 80);
            if (std::ranges::find(playlist, track_id) != playlist.end())
                throw std::runtime_error("Music playlist repeats a track ID");
            playlist.push_back(track_id);
        }
        library.playlists.insert_or_assign(id, std::move(playlist));
    }
    if (library.tracks.size() > 96 || library.playlists.size() > 128)
        throw std::runtime_error("Selected music library exceeds its budget");
}
void validate_music_library(const MusicLibrary &library) {
    for (const auto &[id, playlist] : library.playlists)
        for (const auto &track : playlist)
            if (!library.tracks.contains(track))
                throw std::runtime_error("Music playlist " + id + " references unknown track " + track);
}
} // namespace curved
