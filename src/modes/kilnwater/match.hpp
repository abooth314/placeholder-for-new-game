#pragma once
#include "modes/match_pickups.hpp"
#include "modes/policy_bridge.hpp"

#include "modes/kilnwater/battlefield.hpp"
#include "sim/world.hpp"
#include "content/matches_content.hpp"

namespace curved::kilnwater {

using Tick = std::uint64_t;
constexpr Tick seconds(unsigned value) { return static_cast<Tick>(value / limits::step + .5); }
inline constexpr unsigned fighters = 40, guards = 4, roster_size = fighters + guards;
inline constexpr unsigned kills_per_rank = 10, max_rank = 14;
inline constexpr std::array roles{"core:swordsman", "core:archer", "core:cleric", "core:oathkeeper",
                                  "core:arcanist", "core:infiltrator"};

enum class Phase { Deployment, Staging, Battle, Complete };
enum class Decision { None, Cap, Clock, Script };

struct Rules {
    unsigned target = 150;
    Tick staging = seconds(10), clock = seconds(30 * 60), wave = seconds(24);
    bool field_supplies = false;
};

inline Rules prepared_rules(const Catalog &catalog, Rules requested = {}) {
    const Rules defaults{};
    if (requested.target == defaults.target) requested.target = static_cast<unsigned>(match_number(catalog, "kilnwater:narrows", "target", requested.target));
    if (requested.staging == defaults.staging) requested.staging = match_ticks(catalog, "kilnwater:narrows", "staging", requested.staging);
    if (requested.clock == defaults.clock) requested.clock = match_ticks(catalog, "kilnwater:narrows", "clock", requested.clock);
    if (requested.wave == defaults.wave) requested.wave = match_ticks(catalog, "kilnwater:narrows", "wave", requested.wave);
    if (requested.field_supplies == defaults.field_supplies) requested.field_supplies = match_number(catalog, "kilnwater:narrows", "field_supplies", requested.field_supplies) != 0;
    return requested;
}

struct MatchEvents {
    bool gates = false, score = false, rank = false, respawn = false, result = false, supply = false;
};

struct MatchStats {
    std::array<unsigned, teams> fighter_kills{}, guard_kills{};
    unsigned deaths = 0, rank_credits = 0, rank_advances = 0, waves = 0, respawns = 0, guard_returns = 0,
             player_returns = 0, pickup_player = 0, pickup_bot = 0;
};

class Match {
  public:
    Match(const Catalog &catalog, const Battlefield &field, Rules rules = {}, SpawnRosters rosters = {});
    void step();
    bool join(int team, std::size_t role);
    bool possess(Handle actor);
    void watch();
    bool set_field_supplies(bool enabled);

    const World &world() const { return world_; }
    World &world() { return world_; }
    Phase phase() const { return phase_; }
    Decision decision() const { return decision_; }
    const Rules &rules() const { return rules_; }
    int winner() const { return winner_; }
    const std::string &policy_error() const { return policy_.error(); }
    int player_team() const { return player_team_; }
    bool awaiting_wave() const { return player_team_ >= 0 && !world_.inspect(world_.possessed()) && phase_ == Phase::Battle; }
    unsigned honorable_kills(Handle actor) const;
    unsigned rank(Handle actor) const;
    Tick now() const { return world_.stats().ticks; }
    double opens_in() const;
    double match_time() const;
    double wave_in() const;
    bool supply_ready(std::size_t index) const;
    const auto &score() const { return score_; }
    const MatchStats &stats() const { return stats_; }
    const MatchEvents &events() const { return events_; }
    Handle body(int team, unsigned slot) const { return roster_.at(team).at(slot).body; }

  private:
    double tuning(std::string_view key, double fallback) const { return match_number(world_.catalog(), "kilnwater:narrows", key, fallback); }
    MatchTick tuning_ticks(std::string_view key, MatchTick fallback) const { return match_ticks(world_.catalog(), "kilnwater:narrows", key, fallback); }
    double tuning_table(std::string_view key, std::size_t index, double fallback) const { return match_table(world_.catalog(), "kilnwater:narrows", key, index, fallback); }
    struct Tag { RefId ref = 0; Tick until = 0; };
    struct Slot {
        Handle body;
        std::size_t role = 0;
        unsigned honorable = 0, route_leg = 0;
        Tick available_at = 0;
        std::array<Tag, fighters> tags{};
    };
    struct Casualty { int team; unsigned slot; int opponent; };

    std::optional<unsigned> slot_index(Handle actor, int team) const;
    bool deploy(int team, unsigned index, bool replacement);
    void start();
    void release_gates();
    void set_prop(std::size_t index, bool enabled);
    void record_damage(const ActorDamage &hit);
    void settle_deaths();
    void award_participation(int team, const Slot &victim);
    void finish(Decision reason, int winner);
    void commit_finish(Decision reason, int winner);
    bool policy_event(const MatchProgramEvent &);
    void reinforce();
    void issue_orders();
    void update_supplies();

    const Battlefield &field_;
    Rules rules_;
    World world_;
    MatchPickups pickup_effects_;
    MatchPolicyBridge policy_;
    std::array<std::array<Slot, roster_size>, teams> roster_{};
    std::array<Casualty, teams * roster_size> casualties_{};
    std::size_t casualty_count_ = 0;
    std::array<unsigned, teams> score_{};
    std::array<Tick, supply_sites.size()> supply_at_{};
    Tick opens_at_ = 0, ends_at_ = 0, next_wave_ = 0;
    Phase phase_ = Phase::Deployment;
    Decision decision_ = Decision::None;
    int winner_ = -1, player_team_ = -1;
    unsigned player_slot_ = 0;
    MatchEvents events_{};
    MatchStats stats_{};
};

} // namespace curved::kilnwater
