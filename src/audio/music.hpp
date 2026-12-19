#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace curved {
struct MusicLibrary;
inline constexpr std::string_view title_music_playlist = "title";

struct MusicStats {
    std::string track, title, error;
    std::string playlist;
    unsigned tracks = 0, changes = 0;
    std::uint32_t period_frames = 0, position_frames = 0;
    std::uint64_t rendered_frames = 0;
};

class MusicPlayer {
  public:
    explicit MusicPlayer(const std::filesystem::path &assets, std::shared_ptr<const MusicLibrary> library = {});
    explicit MusicPlayer(std::shared_ptr<const MusicLibrary> library);
    ~MusicPlayer();
    void select(std::string_view map);
    void mix(std::span<float> stereo, float volume);
    const MusicStats &stats() const;

  private:
    struct State;
    std::unique_ptr<State> state_;
};
} // namespace curved
