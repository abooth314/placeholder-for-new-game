#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace curved {
class World;
class CombatSession;
struct Settings;

struct ArenaRestart {
    std::string id;
    std::array<int, 2> teams;
};

// Only active in Arena. Owns the profile's status channel and optional round scheduling.
class ArenaSession {
  public:
    using ConfigureCombat = std::function<void(std::optional<std::array<int, 2>> learn_teams)>;

    void open(const std::filesystem::path &profile, std::string_view mode = {}, std::string_view name = {});
    std::optional<ArenaRestart> poll(const World &world, const Settings &settings, const CombatSession &combat,
                                     std::string_view state);
    void publish(const World &world, const Settings &settings, const CombatSession &combat, std::string_view state);
    void acknowledge(std::string id, bool success, std::string message);
    std::optional<std::string> start_alternating(const World &world);
    void stop_alternating();
    bool cancel_alternation(std::string message);
    std::string alternation_status() const;
    bool alternating() const { return alternation_.has_value(); }
    void step(World &world, const Settings &settings, CombatSession &combat, const ConfigureCombat &configure);

  private:
    using Clock = std::chrono::steady_clock;
    struct Alternation {
        std::array<int, 2> teams;
        std::uint64_t start_tick = 0, self_play_ticks = 0, round = 0, round_tick = 0, model_updates = 0;
        bool scripted = false, stopping = false;
    };

    std::string_view alternation_state() const;
    std::string_view alternation_message() const;
    bool write_comparison(const World &world, const Settings &settings) const;

    std::filesystem::path profile_;
    std::string session_id_, last_request_, result_, mode_, mode_name_;
    bool accepted_ = false;
    std::uint32_t pid_ = 0, epoch_ = 0;
    std::uint64_t update_baseline_ = 0;
    Clock::time_point next_poll_{}, match_started_{};
    std::optional<Alternation> alternation_;
    std::filesystem::path comparison_csv_;
    unsigned comparison_number_ = 0;
    std::string alternation_message_;
};
} // namespace curved
