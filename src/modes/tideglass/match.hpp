#pragma once
#include "modes/match_pickups.hpp"
#include "content/matches_content.hpp"
#include "modes/tideglass/battlefield.hpp"
#include "modes/tideglass/rules.hpp"
#include "sim/world.hpp"
#include "modes/pack_match.hpp"
#include <deque>

namespace curved::tideglass {

inline constexpr std::size_t roster_size = 8;
inline constexpr std::array roles{"core:swordsman", "core:archer", "core:cleric",
                                  "core:oathkeeper", "core:arcanist", "core:infiltrator"};

enum class Phase { Deployment, Preparation, Battle, Complete };
enum class Cue { Muster, Gates, Contest, Secured, Interrupted, Pickup, Result };

struct Notice {
    std::string text;
    Cue cue;
    Tick tick;
    int team = -1;
    std::optional<h3::Vec> location;
};
struct MatchStats {
    unsigned claims = 0, assaults = 0, defenses = 0, secured = 0, interrupted = 0;
    unsigned bot_channels = 0, waves = 0, respawns = 0, recoveries = 0;
    std::array<unsigned, site_count> pickups{};
    std::array<unsigned, team_count> last_awards{};
};

class Match {
  public:
    Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters = {});

    void watch();
    bool join(int team, std::size_t role);
    bool take_control(Handle actor);
    void step();
    bool request_channel(Handle actor, std::size_t site);
    bool interact();
    void cancel_interaction();
    void player_intent(PlayerIntent intent);
    bool player_jump();
    bool player_mount();
    double countdown() const;
    Tick battle_remaining() const;
    double respawn_remaining() const;
    std::optional<h3::Vec> waiting_at() const;
    h3::Vec resurrection_site(int team, h3::Vec death) const;
    std::optional<std::size_t> nearby_post() const;
    std::optional<std::size_t> channel_site() const;
    double channel_fraction() const;
    std::array<double, site_count> remaining_buffs() const;
    MatchHudView objective_view() const;
    bool pickup_available(std::size_t site) const;
    const World &world() const { return world_; }
    World &world() { return world_; }
    Tick now() const { return world_.stats().ticks; }
    int player_team() const { return player_team_; }
    Phase phase() const { return phase_; }
    const auto &rules() const { return rules_; }
    const auto &notices() const { return notices_; }
    std::uint64_t notice_sequence() const { return notice_sequence_; }
    const auto &stats() const { return stats_; }

  private:
    double tuning(std::string_view key, double fallback) const { return match_number(world_.catalog(), "tideglass:reach", key, fallback); }
    MatchTick tuning_ticks(std::string_view key, MatchTick fallback) const { return match_ticks(world_.catalog(), "tideglass:reach", key, fallback); }
    double tuning_table(std::string_view key, std::size_t index, double fallback) const { return match_table(world_.catalog(), "tideglass:reach", key, index, fallback); }
    struct Channel {
        h3::Vec origin;
        std::size_t site;
        Tick finish;
        unsigned revision;
        bool resume_ai;
    };
    struct Soldier {
        Handle body{};
        h3::Vec last{};
        std::size_t role = 0;
        std::optional<Channel> channel;
        Tick renewal_at = 0, renewal_until = 0;
        bool ship_muster = false;
        std::size_t ship_exit_stage = 0;
    };
    struct Pickup {
        Tick available_at = 0;
        bool available = false;
    };

    void begin();
    void install_scripted_observations();
    std::array<h3::Vec, 12> landing_exit_route() const;
    void release_gates();
    void mark(std::size_t post);
    void enable(std::size_t object, bool enabled);
    void announce(std::string text, Cue cue, int team = -1, std::optional<h3::Vec> location = {});
    void announce_change(std::size_t site, int team, Change change);
    bool within_post(const Actor &actor, std::size_t site) const;
    void end_channel(Soldier &soldier, bool interrupted = false);
    void update_channels();
    void update_orders();
    void update_pickups();
    void record_deaths_and_recovery();
    void wave();
    bool deploy(Soldier &soldier, int team, h3::Vec point, double yaw);
    Soldier *entry(Handle actor);
    const Soldier *player() const;

    const Battlefield &field_;
    World world_;
    MatchPickups pickup_effects_;
    Rules rules_;
    std::array<std::array<Soldier, roster_size>, team_count> teams_{};
    std::array<Pickup, site_count> pickups_{};
    std::deque<Notice> notices_;
    MatchStats stats_{};
    Tick gates_at_ = 0, wave_at_ = 0, orders_at_ = 0;
    std::uint64_t notice_sequence_ = 0;
    Phase phase_ = Phase::Deployment;
    int player_team_ = -1;
    std::size_t player_slot_ = 0;
};

} // namespace curved::tideglass
