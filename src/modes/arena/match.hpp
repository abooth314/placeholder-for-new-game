#pragma once
#include "core/spawn_roster.hpp"
#include "modes/arena/rules.hpp"
#include "sim/entities.hpp"
#include <random>
#include <unordered_map>

namespace curved {
class World;

class ArenaMatch {
  public:
    enum class End { None, Elimination, TimeLimit, ScoreLimit };
    struct Result {
        struct Team {
            std::int64_t score = 0;
            unsigned alive = 0, kills = 0, losses = 0;
        };
        std::uint64_t round = 0, tick = 0;
        int winner = -1;
        End end = End::None;
        std::array<Team, max_factions> teams{};
    };
    struct Control {
        std::string name;
        Handle building;
        h3::Vec point{};
        double radius = 7;
        std::uint64_t duration = 180, progress = 0;
        int owner = -1, attacker = -1;
        bool contested = false;
        unsigned captures = 0;
        std::vector<combat_ai::Credit> contributors;
    };

    ArenaMatch(ArenaRules rules, std::uint32_t spawn_seed) : rules_(rules), spawn_random_(spawn_seed) {}
    const ArenaRules &rules() const { return rules_; }
    std::uint64_t round() const { return round_; }
    std::uint64_t draws() const { return draws_; }
    std::uint64_t wins(int team) const { return wins_[team]; }
    std::int64_t score(int team) const { return scores_[team]; }
    bool playing(int team) const { return playing_[team]; }
    const Result &last_result() const { return last_result_; }
    int last_winner() const { return last_result_.winner; }
    End last_end() const { return last_result_.end; }
    std::string_view last_end_name() const;
    int match_winner() const { return match_winner_; }
    bool ready() const { return ready_; }
    bool placement_failed() const { return placement_failed_; }
    bool complete() const { return complete_; }
    int seconds_left(std::uint64_t tick) const;
    int player_lives() const;
    bool can_possess(Handle body) const;
    const std::vector<Control> &controls() const { return controls_; }

  private:
    friend class World;
    struct Fighter {
        Handle body;
        std::string base;
        int team, lives_left;
        std::uint64_t respawn_tick = 0;
        combat_ai::Credit credit{};
        bool contributed = false;
        unsigned objective = ~0U;
        std::uint64_t ordered_until = 0;
    };

    const Fighter *fighter(Handle body) const;
    Fighter *fighter(RefId ref);
    bool lineup_changed() const { return pending_rosters_ || pending_pauses_; }
    void assign_spawn_sites(std::size_t count);
    void begin(World &world);
    void respawn(World &world);
    void advance(World &world);
    void note_contribution(World &world, combat_ai::Credit credit);
    void note_death(World &world, Handle body, int source);
    void reward_result(World &world, int winner);
    void begin_objectives(World &world);
    void plan_objectives(World &world);
    void advance_objectives(World &world);

    ArenaRules rules_;
    std::mt19937 spawn_random_;
    std::array<int, max_factions> spawn_sites_{};
    std::uint64_t spawn_round_ = 0;
    std::uint64_t round_ = 1, draws_ = 0, deadline_ = 0;
    std::array<std::uint64_t, max_factions> wins_{};
    std::array<std::int64_t, max_factions> scores_{};
    std::array<bool, max_factions> playing_{};
    int match_winner_ = -1;
    Result last_result_;
    bool ready_ = false, placement_failed_ = false, complete_ = false;
    std::optional<SpawnRosters> pending_rosters_;
    std::optional<SpawnPauses> pending_pauses_;
    std::optional<std::size_t> player_slot_;
    std::vector<Fighter> fighters_;
    std::unordered_map<RefId, std::size_t> slots_;
    std::vector<Control> controls_;
    std::uint64_t next_orders_ = 0, next_control_score_ = 0;
};
} // namespace curved
