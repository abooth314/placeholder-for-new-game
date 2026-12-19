#pragma once
#include "modes/match_pickups.hpp"
#include "modes/policy_bridge.hpp"
#include "content/matches_content.hpp"
#include "modes/gulch/battlefield.hpp"
#include "sim/world.hpp"
#include "modes/objective_signals.hpp"

namespace curved::gulch {

using Tick = std::uint64_t;
inline constexpr std::size_t roster_size = 10;
inline constexpr std::array roles{"core:swordsman",  "core:archer",   "core:cleric",
                                  "core:oathkeeper", "core:arcanist", "core:infiltrator"};
inline constexpr int default_captures_to_win = 3, unlimited_captures = -1;
constexpr Tick seconds(unsigned value) {
    return static_cast<Tick>(value / limits::step);
}
inline constexpr Tick flag_return_time = seconds(15), flag_reset_time = seconds(12),
                      wave_time = seconds(30) + seconds(3) / 2;

enum class Phase { Deployment, Preparation, Battle, Complete };
enum class FlagState { Home, Carried, Dropped, Resetting };
enum class FlagAction { None, Take, Return, Drop };

struct Flag {
    FlagState state = FlagState::Home;
    Handle carrier{}, last_dropper{};
    h3::Vec point{};
    Tick ready_at = 0, pickup_at = 0;
    combat_ai::Credit carrier_credit{};
    std::array<combat_ai::Credit, roster_size> assist_credits{};
};

struct MatchStats {
    unsigned takes = 0, drops = 0, returns = 0, automatic_returns = 0, respawns = 0, pickups = 0;
    unsigned possession_transfers = 0;
    std::array<unsigned, team_count> takes_by_team{}, returns_by_team{}, pickups_by_team{};
};

class Match {
  public:
    Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters = {});
    ~Match();
    bool join(int team, std::size_t role);
    bool take_control(Handle body);
    void watch();
    void step();
    const ObjectiveSignals &objective_signals() const { return objective_signals_; }
    bool interact(Handle body, combat_ai::Credit decision = {});
    bool interact_object(Handle body, std::uint64_t id, combat_ai::Credit decision = {});
    bool set_captures(int team, int captures);
    bool set_captures_to_win(int captures);
    int captures_to_win() const {
        return captures_to_win_;
    }
    FlagAction flag_action(Handle body) const;
    const World &world() const {
        return world_;
    }
    World &world() {
        return world_;
    }
    Phase phase() const {
        return phase_;
    }
    Tick now() const {
        return world_.stats().ticks;
    }
    double countdown() const;
    double respawn_remaining() const;
    int player_team() const {
        return player_team_;
    }
    int winner() const {
        return winner_;
    }
    const std::string &policy_error() const { return policy_.error(); }
    const auto &flags() const {
        return flags_;
    }
    const auto &scores() const {
        return scores_;
    }
    const MatchStats &stats() const {
        return stats_;
    }
    bool supply_available(std::size_t i) const;
    std::array<double, 3> remaining_buffs() const;
    const std::string &message() const {
        return message_;
    }
    std::uint64_t notice() const {
        return notice_;
    }
    bool recent_message() const {
        return now() < message_until_;
    }

  private:
    friend class TrainingSetup;
    double tuning(std::string_view key, double fallback) const { return match_number(world_.catalog(), "gulch:timberline", key, fallback); }
    MatchTick tuning_ticks(std::string_view key, MatchTick fallback) const { return match_ticks(world_.catalog(), "gulch:timberline", key, fallback); }
    double tuning_table(std::string_view key, std::size_t index, double fallback) const { return match_table(world_.catalog(), "gulch:timberline", key, index, fallback); }
    struct Soldier {
        Handle body;
        std::size_t role = 0;
        Tick restore_at = 0, restore_until = 0;
        std::size_t yard_exit_leg = 0;
        Tick yard_retry_at = 0, orders_after = 0;
    };
    struct CarrierSighting {
        Handle carrier;
        h3::Vec point{};
        Tick expires = 0;
    };

    void start();
    void open_gates();
    void deploy_wave();
    bool deploy(int team, std::size_t slot, bool respawn);
    void update_orders();
    void observe_carrier(int team);
    void record_flag_assist(int team, RefId source, combat_ai::Credit credit);
    void observe_flag_assists(int team, const Actor &carrier);
    std::optional<h3::Vec> wave_route(int team, std::size_t slot, const Actor &actor);
    std::optional<h3::Vec> guard_return(int team, std::size_t slot, const Actor &actor);
    h3::Vec escort_goal(const Actor &escort, const Actor &carrier, h3::Vec footing, double side) const;
    void update_flags();
    void update_supplies();
    void observe_autonomous(Handle pilot, Handle body, std::vector<AutonomousObject> &objects) const;
    bool use_autonomous(Handle pilot, Handle body, std::uint64_t id, combat_ai::Credit decision);
    bool apply_flag_action(Handle, FlagAction, combat_ai::Credit);
    void set_flag_home(int owner);
    void drop_flag(int owner, h3::Vec point);
    void score(int team);
    void update_result();
    bool policy_event(const MatchProgramEvent &);
    void commit_result(int winner, bool complete);
    void announce(std::string text);
    bool on_foot(const Actor &actor) const;
    bool within(const Actor &actor, h3::Vec point, double radius) const;
    const Soldier *find_soldier(Handle body) const;
    void show(std::size_t prop, bool enabled);

    const Battlefield &field_;
    World world_;
    ObjectiveSignals objective_signals_;
    MatchPickups pickup_effects_;
    MatchPolicyBridge policy_;
    std::array<std::array<Soldier, roster_size>, team_count> soldiers_{};
    std::array<Flag, team_count> flags_{};
    std::array<CarrierSighting, team_count> carrier_sightings_{};
    std::array<int, team_count> scores_{};
    std::array<Tick, supplies.size()> supply_ready_{};
    Phase phase_ = Phase::Deployment;
    Tick gates_at_ = 0, wave_at_ = 0, orders_at_ = 0, message_until_ = 0;
    std::size_t player_slot_ = 0;
    int player_team_ = -1, winner_ = -1, captures_to_win_ = default_captures_to_win;
    bool combat_before_result_ = false;
    MatchStats stats_;
    std::string message_;
    std::uint64_t notice_ = 0;
};

} // namespace curved::gulch
