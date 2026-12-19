#pragma once
#include "math/hyperbolic.hpp"
#include "sim/entities.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
class World;
class Terrain;
struct Catalog;
struct MapRecipe;
struct PropPlacement;
namespace combat_ai {
struct Choice;
struct Profile;
struct Sample;
}

inline constexpr std::string_view ai_test_cell_id = "core:aitest";
inline constexpr double ai_test_max_speed = 20.;
enum class DrillTargets { Mixed, Stationary, Moving };
enum class DrillSkill { Aim, Tracking, Facing, Judgment, Ambush, Radiance };
enum class DrillSetup { Level, Behind, Above, Below, Mixed };
inline constexpr std::array drill_setups{DrillSetup::Level, DrillSetup::Behind, DrillSetup::Above, DrillSetup::Below};
enum class DrillDistractions { Off, Contacts, LiveFire, ClassAbilities, MirrorDuels };
inline constexpr std::array drill_distraction_levels{DrillDistractions::Off, DrillDistractions::Contacts,
                                                     DrillDistractions::LiveFire, DrillDistractions::ClassAbilities,
                                                     DrillDistractions::MirrorDuels};

struct CombatDrillOptions {
    std::vector<std::string> classes{"core:archer", "core:arcanist", "core:swordsman", "core:infiltrator",
                                     "core:oathkeeper", "core:cleric"};
    unsigned copies = 2;
    std::uint32_t seed = 17431;
    DrillTargets targets = DrillTargets::Mixed;
    DrillSetup setup = DrillSetup::Mixed;
    DrillDistractions distractions = DrillDistractions::Off;
    bool shaped = true;
    // Explicit curriculum only. Values align with classes, independently of
    // actor slots. Ordinary player Test Cell options retain their behavior.
    std::vector<unsigned> lesson_levels;
    bool supervised_demonstration = false;
    // Tool-only physical siege qualification. Ordinary Test Cell stays unchanged.
    bool experimental_siege = false;
    // Let the interactive setup selector override curriculum placement.
    bool interactive_setup = false;
    // One spectator lane with a fixed firing position and a distant runner.
    bool firing_line = false;
};

MapRecipe combat_drill_recipe(std::size_t factions, const CombatDrillOptions &options);
std::vector<PropPlacement> combat_drill_props(const Terrain &, const CombatDrillOptions &);
void author_combat_drill(Catalog &catalog);
const char *drill_skill_name(DrillSkill skill);
const char *drill_setup_name(DrillSetup setup);
const char *drill_distractions_name(DrillDistractions distractions);

class CombatDrill {
  public:
    struct Results {
        std::uint64_t rounds = 0;
        std::uint64_t attempts = 0, hits = 0, decisions = 0, aligned = 0, moving_decisions = 0;
        std::uint64_t rounds_with_hit = 0, first_hit_ticks = 0, turns_rewarded = 0;
        std::uint64_t heals = 0, rounds_with_heal = 0, first_heal_ticks = 0;
        double effective_healing = 0;
        std::uint64_t moving_hits = 0, rounds_with_moving_hit = 0;
        std::uint64_t resolved_projectiles = 0, projectile_hits = 0;
        std::uint64_t acquisitions = 0, acquisition_ticks = 0, targets_seen = 0;
        std::uint64_t aligned_first_hits = 0, alignment_to_hit_ticks = 0;
        std::uint64_t primary_choices = 0, release_choices = 0, secondary_choices = 0;
        std::uint64_t judgments = 0, sneaks = 0, openings = 0, vanishes = 0;
        std::uint64_t friendly_contact_decisions = 0, multiple_hostile_decisions = 0, projectile_threat_decisions = 0;
        std::uint64_t first_side_wins = 0, second_side_wins = 0, duel_draws = 0;
        std::uint64_t autonomous_commands = 0, pitch_limit_decisions = 0, native_receipts = 0, accepted_weapon_receipts = 0;
        std::array<double,4> control_sum{}, control_squared{};
        double pitch_sum = 0, pitch_squared = 0;

        Results &operator+=(const Results &other);
    };
    struct Patrol {
        Handle actor;
        std::array<h3::Vec, 2> ends{};
        unsigned destination = 0;
    };
    struct TargetRoute {
        struct Leg {
            h3::Vec destination;
            double speed;
            std::uint64_t start_tick, stop_tick;
        };
        std::array<Leg, 6> legs{};
        std::size_t next_leg = 0;
    };
    struct AbilityResults {
        std::uint64_t rounds = 0, opportunities = 0, choices = 0, casts = 0, outcomes = 0;
    };
    struct AbilitySnapshot {
        h3::Vec position{};
        double distance = 0, health = 0, stamina = 0, enemy_health = 0;
        double ally_health = 0, ally_stamina = 0, ally_absorption = 0;
    };
    struct AbilityRound {
        const AbilityDef *definition = nullptr;
        unsigned slot = 0;
        Handle patient{}, second_patient{};
        double next_attack = 0, attack_interval = 0, last_cast = -1, renew_tick = 0;
        bool verified = false;
        GroundEffectId observed_rune = 0;
        AbilitySnapshot previous{}, before_cast{};
        combat_ai::Credit selected_credit{}, cast_credit{};
    };
    struct AimTiming {
        std::optional<std::uint64_t> first_sight, first_alignment;
        std::uint64_t turn_allowance = 0;
        bool hit = false;
    };
    struct Lane {
        using BySetup = std::array<Results, drill_setups.size()>;
        std::string base;
        DrillSkill skill;
        Handle trainee{}, target{};
        DrillSetup setup = DrillSetup::Level;
        DrillDistractions distractions = DrillDistractions::Off;
        double initial_bearing = 0, elevation = 0;
        std::array<BySetup, drill_distraction_levels.size()> independent{}, demonstrations{};
        bool hit_this_round = false, moving_hit_this_round = false, opened_this_round = false;
        bool curriculum = false;
        bool healed_this_round = false;
        std::array<AimTiming, 2> aim_timing{};
        float projectile_accuracy = .5f;
        std::optional<TargetRoute> target_route{};
        Patrol ally{}, other_enemy{};
        std::array<AbilityResults, extra_ability_slots> abilities{};
        AbilityRound ability{};
        Results round_baseline{};
        AbilityResults ability_baseline{};

        Results &current(bool demonstration) {
            return (demonstration ? demonstrations : independent)[static_cast<unsigned>(distractions)][static_cast<unsigned>(setup)];
        }
        const Results &score() const {
            return independent[static_cast<unsigned>(distractions)][static_cast<unsigned>(setup)];
        }
        bool scores_target(Handle actor, RefId source) const {
            if (distractions == DrillDistractions::MirrorDuels)
                return actor == (source == trainee.ref ? target : trainee);
            return actor == target || ((distractions == DrillDistractions::LiveFire ||
                (curriculum && distractions==DrillDistractions::Contacts)) && actor == other_enemy.actor);
        }
        AimTiming &timing(RefId source) { return aim_timing[source == trainee.ref ? 0 : 1]; }
        Results totals(DrillSetup setup) const;
        Results totals() const;
    };
    struct RoundLane {
        std::string base, ability;
        DrillSkill skill;
        DrillSetup setup;
        double initial_bearing = 0, elevation = 0;
        Results before{}, after{};
        AbilityResults ability_before{}, ability_after{};
    };
    struct CompletedRound {
        unsigned round = 0;
        std::uint64_t start_tick = 0, end_tick = 0;
        bool demonstration = false;
        DrillDistractions distractions = DrillDistractions::Off;
        std::vector<RoundLane> lanes;
    };

    CombatDrill(World &world, CombatDrillOptions options);
    void step(World &world);
    const std::vector<Lane> &lanes() const { return lanes_; }
    const std::optional<CompletedRound> &last_completed_round() const { return completed_round_; }
    unsigned round() const { return round_; }
    std::uint32_t seed() const { return options_.seed; }
    bool shaped() const { return options_.shaped; }
    bool demonstrating() const { return demonstrating_; }
    DrillSetup setup() const { return options_.setup; }
    void set_setup(DrillSetup setup) { options_.setup = setup; }
    DrillDistractions distractions() const { return options_.distractions; }
    DrillDistractions active_distractions() const { return active_distractions_; }
    bool full_combat() const {
        return active_distractions_ == DrillDistractions::LiveFire || active_distractions_ == DrillDistractions::ClassAbilities ||
               active_distractions_ == DrillDistractions::MirrorDuels;
    }
    void set_distractions(DrillDistractions distractions) { options_.distractions = distractions; }

    bool allows_contact(RefId trainee, Handle contact) const;
    void sample(const World &, const Actor &, const combat_ai::Profile &, combat_ai::Sample &);
    void observe_choice(World &, const Actor &, const combat_ai::Choice &, double old_yaw, double old_pitch);
    void attempt(World &, const Actor &, combat_ai::Credit);
    void hit(World &, combat_ai::Credit, Handle target, bool projectile);
    void healed(World &, combat_ai::Credit, Handle target, double effective);
    bool scores_projectile_target(RefId source, Handle target) const;
    void projectile_resolved(RefId source, bool hit);
    void judgment(const Actor &caster, Handle target);
    void enter_sneak(const Actor &actor, bool vanished);
    void sneak_opening(const Actor &actor, Handle target);
    float miss_scale(RefId source) const;

  private:
    void reset(World &world);
    Lane *lane(RefId trainee);
    const Lane *lane(RefId trainee) const;
    void stage_target_route(World &, Lane &);
    void stage_distractions(World &, Lane &, h3::Vec center, h3::Vec post, double direction, double range);
    void stage_class_ability(World &, Lane &, h3::Vec post, std::size_t lane_index);
    void step_class_ability(World &, Lane &);
    void score_class_outcome(World &, Lane &);

    CombatDrillOptions options_;
    std::mt19937 random_;
    std::mt19937 distraction_random_;
    std::mt19937 movement_random_;
    std::array<DrillSetup, drill_setups.size()> mixed_setups_ = drill_setups;
    std::vector<Lane> lanes_;
    std::optional<CompletedRound> completed_round_;
    std::uint64_t round_started_ = 0, next_round_ = 0;
    unsigned round_ = 0;
    bool demonstrating_ = false;
    DrillDistractions active_distractions_ = DrillDistractions::Off;
};
} // namespace curved
