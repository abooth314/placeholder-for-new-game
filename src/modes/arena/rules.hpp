#pragma once
#include <string_view>

namespace curved {
inline constexpr std::string_view arena_session_id = "arena:combat";
inline constexpr std::string_view arena_elimination_alias = "arena:elimination";
inline constexpr std::string_view arena_graveyard_id = "arena:graveyard", arena_globe_id = "arena:globe";
inline constexpr std::string_view arena_waypost_id = "arena:waypost";

struct ArenaRules {
    static constexpr int unlimited = -1;
    static constexpr int max_team_size = 64, max_round_seconds = 3600, max_lives = 99, max_rounds = 99;
    static constexpr int max_respawn_seconds = 60, max_score_limit = 10000, max_event_points = 100;

    int fighters_per_team = 16;
    int round_seconds = unlimited;
    int lives_per_fighter = unlimited;
    int round_limit = unlimited;
    int respawn_seconds = 5;
    int score_limit = unlimited;
    int kill_points = 1, death_points = 0;
    bool survival_wins = true;
    bool randomize_team_spawns = false;
    int control_points = 0; // Points per held control site every two seconds; zero disables objectives.

    static ArenaRules elimination() { return {.round_seconds = 300, .lives_per_fighter = 1}; }
    static ArenaRules domination() {
        return {.fighters_per_team = 12, .round_seconds = 600,
                .score_limit = 150, .kill_points = 0, .control_points = 1};
    }
    bool operator==(const ArenaRules &) const = default;
    bool has_round_end() const {
        return round_seconds != unlimited || lives_per_fighter != unlimited || score_limit != unlimited;
    }
    bool in_range() const {
        const auto limit = [](int value, int maximum) {
            return value == unlimited || (value >= 1 && value <= maximum);
        };
        return fighters_per_team >= 1 && fighters_per_team <= max_team_size &&
               limit(round_seconds, max_round_seconds) && limit(lives_per_fighter, max_lives) &&
               limit(round_limit, max_rounds) && limit(score_limit, max_score_limit) &&
               respawn_seconds >= 0 && respawn_seconds <= max_respawn_seconds &&
               kill_points >= -max_event_points && kill_points <= max_event_points &&
               death_points >= -max_event_points && death_points <= max_event_points &&
               control_points >= 0 && control_points <= max_event_points;
    }
    std::string_view launch_issue() const {
        if (!in_range())
            return "One or more rules are outside their allowed range.";
        if (round_limit != unlimited && !has_round_end())
            return "Set a time limit, a life limit, or a score to win so the rounds can end.";
        if (score_limit != unlimited && kill_points <= 0 && death_points <= 0 && control_points <= 0)
            return "A score to win needs positive points for kills, deaths, or held posts.";
        return {};
    }
};
} // namespace curved
