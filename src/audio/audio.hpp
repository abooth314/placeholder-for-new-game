#pragma once
#include "audio/bank.hpp"
#include "audio/music.hpp"
#include "audio/synth.hpp"
#include "content/audio_content.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include <memory>
#include <span>
namespace curved {
struct AudioRequest {
    std::string_view cue;
    h3::Vec point{};
    float gain = 1, delay = 0, offset = 0, duration = 0, range = 0, priority = 0, rate = 1;
    bool ambience = false;
    AudioAudience audience = AudioAudience::Automatic;
    float minimum_distance = 0;
};
struct AudioEmitter {
    std::string_view cue;
    h3::Vec point;
    std::uint64_t source;
    float gain = 1, range = 18, priority = 2, rate = 1;
    bool ambience = true, centered = false;
};
struct AudioStats {
    bool device = false;
    unsigned voices = 0, peak_voices = 0, cues = 0, active_sources = 0;
    std::uint64_t played = 0, dropped = 0, samples = 0;
    std::size_t cached_bytes = 0;
    std::string error, driver;
    MusicStats music;
};
class Audio {
  public:
    explicit Audio(const std::filesystem::path &assets);
    Audio(const Catalog &catalog, const std::filesystem::path &assets, std::shared_ptr<const AudioBank> bank = {},
          const std::filesystem::path &soundscape = {});
    ~Audio();
    void emit(AudioRequest request);
    void emit_bound(std::string_view binding, h3::Vec point = {}, bool alternate = false,
                    bool own_team = true, float gain = 1, float rate = 1);
    void emit_mode(std::string_view mode, std::size_t event, h3::Vec point = {}, bool alternate = false,
                   bool own_team = true);
    std::optional<AudioEmitter> bound_emitter(std::string_view binding, h3::Vec point, std::uint64_t source,
                                             float gain = 1, float rate = 1) const;
    void phase(std::string_view phase);
    void events(std::span<const BattleEvent> events);
    void sounds(std::span<const WorldSound> sounds);
    void clear_world();
    void suspend(bool suspended);
    void pump(const World &world, const Camera &listener, std::span<const AudioEmitter> emitters,
              unsigned fixed_frames = 0);
    void pump_title(unsigned fixed_frames = 0);
    void capture(bool enabled);
    void write_capture(const std::filesystem::path &directory) const;
    const AudioStats &stats() const;
    float master = .45f, effects = .7f, ambience = .16f, music = .55f;
    bool muted = false;

  private:
    Audio(const std::filesystem::path &assets, const Catalog *catalog, std::shared_ptr<const AudioBank> bank,
          const std::filesystem::path &soundscape);
    void pump(std::string_view playlist, const World *world, const Camera &listener,
              std::span<const AudioEmitter> emitters, unsigned fixed_frames);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved
