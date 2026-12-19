#include "audio/music.hpp"
#include "audio/score.hpp"
#include "audio/synth.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace curved {
namespace {
constexpr unsigned voice_limit = 24, table_size = 2048;
constexpr double tau = 2 * std::numbers::pi;
constexpr float transition_step = 1.f / (audio_rate / 3);
constexpr float level_step = 1.f / (audio_rate / 30);

using Wave = MusicWave;
using Instrument = MusicInstrument;
using Note = MusicNote;
using Track = MusicTrack;
using Playlist = MusicPlaylist;

const std::array<float, table_size + 1> &sine_table() {
    static const auto values = [] {
        std::array<float, table_size + 1> result{};
        for (unsigned i = 0; i < table_size; ++i)
            result[i] = static_cast<float>(std::sin(tau * i / table_size));
        return result;
    }();
    return values;
}
float sine(double phase) {
    const double scaled = (phase - std::floor(phase)) * table_size;
    const auto index = static_cast<unsigned>(scaled);
    const auto &wave = sine_table();
    return std::lerp(wave[index], wave[index + 1], static_cast<float>(scaled - index));
}
struct Voice {
    const Note *note = nullptr;
    const Instrument *part = nullptr;
    double phase = 0;
    float envelope = 1, damping = 1, strike = 1, wind = 0, low = 0;
    std::uint32_t seed = 1;

    float noise() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed / 2147483648.f - 1.f;
    }

    float sample(std::uint32_t frame) {
        const float elapsed = static_cast<float>(frame - note->start);
        const float remaining = static_cast<float>(note->end - 1 - frame);
        const float fade = std::min({1.f, elapsed / part->attack, remaining / part->release});
        const float flutter = part->tremolo_depth ?
            1.f - .5f * part->tremolo_depth * (1.f - sine(elapsed * part->tremolo_rate)) : 1.f;
        double step = note->step;
        const float base = part->wave == Wave::Shaker ? 0 : sine(phase);
        float signal = base;
        switch (part->wave) {
        case Wave::Bell: signal = .67f * base + .22f * sine(2.76 * phase) + .11f * sine(4.08 * phase); break;
        case Wave::Reed: signal = .73f * base + .2f * sine(3 * phase) + .07f * sine(5 * phase); break;
        case Wave::Bow:
            signal = .51f * base + .25f * sine(1.004 * phase) + .17f * sine(2 * phase) + .07f * sine(3 * phase);
            break;
        case Wave::Air:
            wind += static_cast<float>(std::min(.25, note->step * 10)) * (noise() - wind);
            signal = .2f * base + .8f * wind;
            break;
        case Wave::Pluck: {
            // The string body outlasts the brighter bridge partials.
            static const float bridge_decay = std::exp(-1.f / (.058f * audio_rate));
            signal = .6f * base + .19f * sine(2.001 * phase) + .09f * sine(3.006 * phase) +
                     strike * (.084f * sine(4.014 * phase) + .036f * sine(6.03 * phase));
            strike *= bridge_decay;
            break;
        }
        case Wave::Drum: {
            static const float head_decay = std::exp(-1.f / (.032f * audio_rate));
            wind += .19f * (noise() - wind);
            signal = .69f * base + strike * (.17f * sine(1.59 * phase) + .08f * sine(2.14 * phase) + .12f * wind);
            step *= 1. + .72 * strike;
            strike *= head_decay;
            break;
        }
        case Wave::Shaker: {
            const float grain = noise();
            const float cutoff = static_cast<float>(std::clamp(note->step * 28, .16, .59));
            wind += cutoff * (grain - wind);
            low += .075f * (grain - low);
            signal = .87f * (wind - low) * (.82f + .18f * sine(.17 * phase));
            break;
        }
        case Wave::Sine: break;
        }
        phase += step;
        const float value = fade * flutter * signal * envelope;
        envelope *= damping;
        return value;
    }
};
} // namespace

struct MusicPlayer::State {
    std::shared_ptr<const MusicLibrary> library;
    std::string map;
    const Playlist *playlist = nullptr, *requested = nullptr;
    const Track *track = nullptr;
    MusicStats stats;
    std::size_t current_track = 0, next_note = 0;
    std::array<Voice, voice_limit> voices{};
    unsigned sounding = 0;
    float scene_gain = 0, level = 0;

    void start(std::size_t index) {
        track = playlist ? &library->tracks.at((*playlist)[index]) : nullptr;
        current_track = index;
        next_note = sounding = stats.position_frames = 0;
        stats.tracks = playlist ? static_cast<unsigned>(playlist->size()) : 0;
        stats.track = track ? track->id : "";
        stats.title = track ? track->title : "";
        stats.period_frames = track ? track->frames : 0;
        if (track)
            ++stats.changes;
    }
};

MusicPlayer::MusicPlayer(const std::filesystem::path &assets, std::shared_ptr<const MusicLibrary> prepared)
    : state_(std::make_unique<State>()) {
    if (prepared) {
        state_->library = std::move(prepared);
        return;
    }
    try {
        auto library = std::make_shared<MusicLibrary>();
        auto file = assets / "core/audio/music.json";
        if (!std::filesystem::exists(file))
            file = assets / "audio/music.json";
        if (std::filesystem::exists(file)) {
            if (std::filesystem::file_size(file) > 512 * 1024)
                throw std::runtime_error("Music recipes exceed 512 KiB");
            std::ifstream stream(file, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(stream)), {});
            merge_music_score(*library, text, false);
            validate_music_library(*library);
        }
        state_->library = std::move(library);
    } catch (const std::exception &error) {
        state_->stats.error = error.what();
        state_->library = std::make_shared<const MusicLibrary>();
    }
}
MusicPlayer::MusicPlayer(std::shared_ptr<const MusicLibrary> library) : state_(std::make_unique<State>()) {
    state_->library = library ? std::move(library) : std::make_shared<const MusicLibrary>();
}
MusicPlayer::~MusicPlayer() = default;
void MusicPlayer::select(std::string_view map) {
    auto &s = *state_;
    if (s.map == map)
        return;
    s.map = map;
    s.stats.playlist = map;
    const auto it = s.library->playlists.find(map);
    s.requested = it == s.library->playlists.end() ? nullptr : &it->second;
    if (!s.playlist) {
        s.playlist = s.requested;
        s.start(0);
    }
}
void MusicPlayer::mix(std::span<float> stereo, float volume) {
    auto &s = *state_;
    volume = std::clamp(volume, 0.f, 1.f);
    for (std::size_t i = 0; s.track && i + 1 < stereo.size(); i += 2) {
        const auto &track = *s.track;
        const auto frame = s.stats.position_frames;
        while (s.next_note < track.notes.size() && track.notes[s.next_note].start == frame) {
            const auto &note = track.notes[s.next_note++];
            const auto &part = track.instruments[note.instrument];
            auto &voice = s.voices[s.sounding++];
            voice = {&note, &part};
            voice.damping = part.decay > 0 ? std::exp(-1.f / (part.decay * audio_rate)) : 1.f;
            voice.seed = (static_cast<std::uint32_t>(s.next_note) * 0x9e3779b9u) | 1u;
        }
        s.scene_gain = std::clamp(s.scene_gain + (s.playlist == s.requested ? transition_step : -transition_step),
                                  0.f, 1.f);
        s.level += std::clamp(volume - s.level, -level_step, level_step);
        constexpr float edge_frames = audio_rate * .45f;
        const float level = s.level * s.scene_gain *
            std::min({1.f, frame / edge_frames, (track.frames - 1 - frame) / edge_frames});
        for (unsigned v = 0; v < s.sounding;) {
            auto &voice = s.voices[v];
            const float wave = voice.sample(frame) * level;
            stereo[i] += wave * voice.note->gain[0];
            stereo[i + 1] += wave * voice.note->gain[1];
            if (frame + 1 == voice.note->end)
                voice = s.voices[--s.sounding];
            else
                ++v;
        }
        ++s.stats.rendered_frames;
        if (s.playlist != s.requested && s.scene_gain == 0) {
            s.playlist = s.requested;
            s.start(0);
        } else if (++s.stats.position_frames == track.frames) {
            s.start((s.current_track + 1) % s.playlist->size());
        }
    }
}
const MusicStats &MusicPlayer::stats() const { return state_->stats; }
} // namespace curved
