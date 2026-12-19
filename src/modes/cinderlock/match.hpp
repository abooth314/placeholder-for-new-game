#pragma once
#include "modes/match_pickups.hpp"
#include "modes/policy_bridge.hpp"
#include "modes/cinderlock/battlefield.hpp"
#include "modes/cinderlock/rules.hpp"
#include "sim/world.hpp"

namespace curved::cinderlock {

inline constexpr std::array roles{"core:swordsman",  "core:archer",   "core:cleric",
                                  "core:oathkeeper", "core:arcanist", "core:infiltrator"};

enum class Phase { Deployment, Preparation, Battle, Complete };
enum class Signal {
    Start,
    Arrival,
    Owned,
    Delivery,
    ShutterClose,
    PointsStart,
    PointsTurn,
    PointsCancel,
    Supply,
    NearWin,
    Result
};

struct Notice {
    Signal signal;
    h3::Vec point;
    int team = -1;
};

struct Cart {
    bool active = false;
    int branch = -1;
    Tick start = 0, ready = 0;
    double distance = 0.;
    RailPose pose{}, previous{};
    Control control;
    std::array<std::array<Handle, roster_size>, team_count> inside{};
};

struct Points {
    unsigned branch = 0;
    Handle operator_body{};
    h3::Vec origin{};
    Tick ends = 0, cooldown = 0, damage_clock = 0;
};

struct MatchStats {
    std::array<unsigned, cart_count> departures{}, arrivals{}, owned_arrivals{};
    std::array<unsigned, 5> berth_arrivals{};
    std::array<unsigned, team_count> bot_escorts{}, escapes{}, respawns{};
    std::array<unsigned, switch_count> throws{};
    std::array<unsigned, pickup_sites.size()> pickups{};
    unsigned death_swings = 0, player_respawns = 0, slag_hits = 0;
};

class Match {
  public:
    const char *depot_name(std::size_t i) const { return match_label(world_.catalog(), "cinderlock:works", "depot_" + std::to_string(i), depot_names[i]).data(); }
    const char *line_name(std::size_t i) const { return match_label(world_.catalog(), "cinderlock:works", "line_" + std::to_string(i), line_names[i]).data(); }
    const char *switch_name(std::size_t i) const { return match_label(world_.catalog(), "cinderlock:works", "switch_" + std::to_string(i), switch_names[i]).data(); }

    Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters = {});
    World &world() {
        return world_;
    }
    const World &world() const {
        return world_;
    }
    Tick now() const {
        return world_.stats().ticks;
    }
    Phase phase() const {
        return phase_;
    }
    const auto &carts() const {
        return carts_;
    }
    const auto &points() const {
        return points_;
    }
    const RuntimeRules &rules() const { return rules_; }
    const Score &score() const {
        return score_;
    }
    const std::string &policy_error() const { return policy_.error(); }
    const MatchStats &stats() const {
        return stats_;
    }
    std::span<const Notice> notices() const {
        return notices_;
    }
    const std::string &message() const {
        return message_;
    }
    bool recent_message() const {
        return now() < announce_until_;
    }
    int player_team() const {
        return player_team_;
    }
    bool fallen() const;
    bool released() const {
        return player_released_;
    }
    double gate_countdown() const;
    double wave_countdown() const;
    double pickup_cooldown(std::size_t pickup) const;
    bool pickup_ready(std::size_t pickup) const;
    double shutter_remaining(std::size_t berth) const;
    bool in_control(const Actor &actor, const Cart &cart) const;
    std::optional<std::size_t> local_points(Handle body) const;
    unsigned destination(std::size_t line) const;
    bool join(int team, std::size_t role);
    bool take_control(Handle body);
    void watch();
    bool release_to_hall();
    bool interact(Handle body);
    void step();

  private:
    struct Soldier {
        Handle body;
        std::size_t role = 0;
        Tick restore = 0, restore_end = 0, retry = 0;
        bool exiting = true, escorted = false;
    };

    using Roster = std::array<Soldier, roster_size>;
    bool deploy(std::size_t team, std::size_t slot);
    void start();
    void open_gates();
    void respawn();
    void set_visible(std::size_t prop, bool enabled);
    void announce(Signal signal, h3::Vec point, int team = -1, std::string message = {});
    const Soldier *soldier(Handle body) const;
    bool can_reach(const Actor &actor, h3::Vec point, double metres) const;
    bool can_throw(const Actor &actor, std::size_t fork) const;
    h3::Vec objective_goal(const Actor &actor, std::size_t slot, const Cart &cart) const;
    void update_orders();
    void update_points();
    void update_pickups();
    void update_hazards();
    void update_carts();
    void advance_cart(std::size_t line);
    void update_control(Cart &cart, std::size_t line);
    bool policy_event(const MatchProgramEvent &, const std::array<int, 2> &awards = {});
    void commit_result(int);

    const Battlefield &field_;
    RuntimeRules rules_;
    World world_;
    MatchPickups pickup_effects_;
    MatchPolicyBridge policy_;
    std::array<Roster, team_count> rosters_{};
    std::array<Cart, cart_count> carts_{};
    std::array<Points, switch_count> points_{};
    std::array<Tick, pickup_sites.size()> supply_ready_{};
    std::array<Tick, 5> shutters_close_{};
    std::array<bool, team_count> warned_{};
    Phase phase_ = Phase::Deployment;
    Score score_;
    Tick gates_at_ = 0, wave_at_ = 0, orders_at_ = 0, score_at_ = 0, announce_until_ = 0, player_fell_ = 0;
    int player_team_ = -1;
    std::size_t player_slot_ = 0;
    bool player_released_ = false;
    MatchStats stats_;
    std::vector<Notice> notices_;
    std::string message_;
};

} // namespace curved::cinderlock
