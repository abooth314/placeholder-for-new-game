#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
enum class MusicWave { Sine, Bell, Reed, Bow, Air, Pluck, Drum, Shaker };
struct MusicInstrument {
    MusicWave wave;
    float attack, release, decay, tremolo_rate, tremolo_depth;
};
struct MusicNote {
    std::uint32_t start, end;
    unsigned instrument;
    double step;
    std::array<float, 2> gain;
};
struct MusicTrack {
    std::string id, title;
    std::uint32_t frames = 0;
    std::vector<MusicInstrument> instruments;
    std::vector<MusicNote> notes;
};
using MusicPlaylist = std::vector<std::string>;
struct MusicLibrary {
    std::map<std::string, MusicTrack, std::less<>> tracks;
    std::map<std::string, MusicPlaylist, std::less<>> playlists;
};
void merge_music_score(MusicLibrary &, std::string_view text, bool replace);
void validate_music_library(const MusicLibrary &);
} // namespace curved
