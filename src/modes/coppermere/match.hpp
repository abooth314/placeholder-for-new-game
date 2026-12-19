#pragma once
#include "modes/match_pickups.hpp"
#include "content/matches_content.hpp"
#include "modes/coppermere/battlefield.hpp"
#include "modes/coppermere/rules.hpp"
#include "sim/world.hpp"
#include "modes/pack_match.hpp"

namespace curved::coppermere {

inline constexpr std::size_t roster_size = 15;
inline constexpr std::array roles{"core:swordsman",  "core:archer",   "core:cleric",
                                  "core:oathkeeper", "core:arcanist", "core:infiltrator"};
inline constexpr double flag_reach = 5 * .9144;
inline constexpr std::array chat_objectives{"stables", "blacksmith", "farm", "lumber_mill", "gold_mine"};

enum class Phase { Deployment, Preparation, Battle, Complete };
enum class Cue { Gates, Countdown, Objective, Defense, Capture, NearVictory, Pickup, Victory };

struct Notice {
    std::string message;
    int team;
    Tick time;
    Cue cue;
    std::uint64_t sequence;
};

struct Tally {
    unsigned assaults = 0, defenses = 0, deaths = 0, pickups = 0;
};

struct Supply {
    Pickup type = Pickup::Swiftness;
    Tick ready_at = 0;
    bool available = false;
};

struct RouteOptions {
    route_field::Compute *compute = nullptr;
    bool verify = false;
    bool enabled = true;
};

class Match {
  public:
    Match(const Catalog &catalog, const Battlefield &field, bool holiday = false, SpawnRosters rosters = {},
          RouteOptions routes = {});
    void set_bonus_weekend(bool enabled);
    bool join(int team, std::size_t role);
    void watch();
    bool take_control(Handle actor);
    void step();
    bool interact();
    // Player and autonomous actors use the same native reach and channel admission.
    bool request_channel(Handle actor, std::size_t site);
    void cancel_interaction();
    void player_intent(PlayerIntent intent);
    void player_jump();
    ChatSendResult player_chat(std::string_view text);
    unsigned incoming(int team, std::size_t site) const;
    unsigned relief_orders() const { return relief_orders_; }
    unsigned incoming_calls() const { return incoming_calls_; }
    std::optional<std::size_t> nearby_flag() const;
    std::optional<std::size_t> flag_in_reach() const;
    std::string_view flag_interaction_hint() const;
    std::optional<std::size_t> channel_site() const;
    double channel_fraction() const;
    double countdown() const;
    double respawn_remaining() const;
    h3::Vec resurrection_site(int team, h3::Vec death) const;
    std::optional<h3::Vec> waiting_at() const;
    std::array<double, pickup_count> remaining_buffs() const;
    MatchHudView objective_view() const;
    const Tally *player_tally() const;
    int player_team() const {
        return player_team_;
    }
    Phase phase() const {
        return phase_;
    }
    Tick now() const {
        return world_.stats().ticks;
    }
    const Rules &rules() const {
        return rules_;
    }
    const World &world() const {
        return world_;
    }
    World &world() {
        return world_;
    }
    const auto &notices() const {
        return notices_;
    }
    const auto &supplies() const {
        return supplies_;
    }

  private:
    double tuning(std::string_view key, double fallback) const { return match_number(world_.catalog(), "coppermere:field", key, fallback); }
    MatchTick tuning_ticks(std::string_view key, MatchTick fallback) const { return match_ticks(world_.catalog(), "coppermere:field", key, fallback); }
    double tuning_table(std::string_view key, std::size_t index, double fallback) const { return match_table(world_.catalog(), "coppermere:field", key, index, fallback); }
    struct Channel {
        std::size_t site;
        Tick finish;
        h3::Vec start;
        unsigned revision;
        bool paused_ai;
        combat_ai::Credit credit;
    };
    struct Soldier {
        Handle body;
        h3::Vec last;
        std::size_t role = 0, order = 0;
        Tally tally;
        std::optional<Channel> channel;
        Tick renew_at = 0, renew_until = 0;
        bool wading = false;
        std::optional<std::size_t> relief_site;
        Tick relief_until = 0;
        Tick relief_arrive_by = 0;
        combat_ai::Credit relief_credit{};
        bool relief_arrived = false;
        struct Sighting {
            Handle body;
            h3::Vec point;
            Tick tick = 0;
        };
        std::array<Sighting, roster_size> sightings{};
    };

    void start();
    void open_gates();
    void advance_muster();
    bool within_flag(const Actor &actor, std::size_t site) const;
    void cancel_channel(Soldier &soldier);
    void advance_channels();
    void advance_orders();
    void advance_scouting();
    void assign_relief(std::size_t team);
    void plan_combat_relief(std::size_t team);
    double relief_distance(h3::Vec from, std::size_t site);
    void refresh_combat_objectives();
    void reward_relief(int team, std::size_t site, float value);
    bool can_defend(std::size_t team, std::size_t site) const;
    bool report_incoming(Handle reporter, std::size_t site, unsigned count);
    void advance_supplies();
    void fill_supply(std::size_t site);
    void update_wading();
    void record_deaths();
    void respawn_wave();
    bool deploy(Soldier &soldier, int team, h3::Vec point, std::optional<double> yaw = {});
    Soldier *soldier(Handle actor);
    const Soldier *player() const;
    void show_site(std::size_t site);
    void announce_change(std::size_t site, int team, Change change, const Actor *actor = nullptr);
    void notice(std::string message, Cue cue, int team = -1);

    const Battlefield &field_;
    World world_;
    MatchPickups pickup_effects_;
    Rules rules_;
    std::array<std::array<Soldier, roster_size>, team_count> rosters_{};
    std::array<combat_ai::Credit, site_count> assault_credits_{};
    std::array<Supply, site_count> supplies_{};
    std::array<std::vector<double>, site_count> relief_distances_;
    std::array<bool, team_count> warned_{};
    struct Warning {
        unsigned count = 0;
        Tick expires = 0, next_call = 0;
        Tick last_seen = 0;
        Tick changed_at = 0;
    };
    std::array<std::array<Warning, site_count>, team_count> warnings_{};
    unsigned relief_orders_ = 0, incoming_calls_ = 0;
    std::array<bool, team_count> adaptive_relief_{};
    std::deque<Notice> notices_;
    Phase phase_ = Phase::Deployment;
    Tick gates_at_ = 0, next_wave_ = 0, next_orders_ = 0;
    int player_team_ = -1;
    std::size_t player_slot_ = 0;
    std::uint32_t supply_seed_ = 782903U;
    std::uint64_t notice_sequence_ = 0;
};

} // namespace curved::coppermere
