#include "content/bot_profiles.hpp"
#include "app/training_episode.hpp"
#include "app/training_objective_curriculum.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <array>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved {
namespace {
namespace ai = combat_ai;
namespace environment = autonomous_eval;
using Json = nlohmann::json;
constexpr unsigned drill_seconds = 90, combat_seconds = 120, objective_seconds = 180;

struct BorrowedLearnerWorld {
    std::unique_ptr<World> value;
    ~BorrowedLearnerWorld() { if (value) value->attach_combat_ai(nullptr); }
};
struct LearningCounters {
    std::array<std::uint64_t, ai::classes> decisions{};
    std::uint64_t updates = 0, rewards = 0;
    explicit LearningCounters(const ai::Learner &learner)
        : decisions(learner.stats().decisions), updates(learner.training_updates()), rewards(learner.stats().objective_rewards) {}
};

Json common_metrics(const TrainingEpisodeSpec &spec, const World &world, const ai::Learner &learner,
                    const LearningCounters &initial, bool finished) {
    Json scores = Json::array(), kills = Json::array(), losses = Json::array(), healing = Json::array();
    for (unsigned team = 0; team < 2; ++team) {
        const auto &stats = world.factions()[team];
        scores.push_back(world.arena_match() ? world.arena_match()->score(team) : 0);
        kills.push_back(stats.kills); losses.push_back(stats.losses); healing.push_back(stats.healing);
    }
    Json decisions = Json::array();
    for (unsigned model = 0; model < ai::classes; ++model)
        decisions.push_back(learner.stats().decisions[model] - initial.decisions[model]);
    Json report{{"lesson", training_lesson_name(spec.lesson)}, {"seed", spec.seed}, {"side", spec.side % 2},
        {"difficulty", spec.difficulty}, {"cycle", spec.cycle}, {"simulation_seconds", world.time()},
        {"finished", finished}, {"frozen", frozen_training_lesson(spec.lesson)},
        {"match_complete", world.arena_match() && world.arena_match()->complete()},
        {"team_scores", scores}, {"team_kills", kills}, {"team_losses", losses}, {"team_healing", healing},
        {"captures", std::array<unsigned, 2>{}}, {"best_capture_progress", std::array<double, 2>{}},
        {"decisions_by_class", decisions}, {"training_updates", learner.training_updates() - initial.updates},
        {"objective_rewards", learner.stats().objective_rewards - initial.rewards},
        {"map", world.terrain().recipe().id}, {"combat_script_error", world.combat_content_error()}};
    return report;
}

Catalog drill_catalog(const std::filesystem::path &assets) {
    auto catalog = load_catalog(assets, {}, assets / "testingroom");
    author_combat_drill(catalog);
    return catalog;
}
CombatDrillOptions drill_options(const TrainingEpisodeSpec &spec, const ai::Profiles &profiles, const Catalog &catalog) {
    CombatDrillOptions options;
    options.classes.clear();
    // Native isolated lanes support humanoid melee, bow, focus and staff kits.
    // Siege is exercised by the complete seven-class Arena roster instead.
    for (const auto &profile : profiles) {
        const auto &unit = catalog.units.at(profile.base);
        if (!unit.has(Capability::Siege)) options.classes.push_back(profile.base);
    }
    options.copies = 1; options.seed = spec.seed; options.shaped = false;
    const bool moving = spec.lesson == TrainingLesson::MovingCombat;
    options.targets = moving ? DrillTargets::Moving : DrillTargets::Stationary;
    options.setup = spec.difficulty ? DrillSetup::Mixed : DrillSetup::Level;
    options.distractions = moving && spec.difficulty ? DrillDistractions::Contacts : DrillDistractions::Off;
    return options;
}
Terrain drill_terrain(const Catalog &catalog, const CombatDrillOptions &options) {
    auto recipe = combat_drill_recipe(catalog.factions.size(), options);
    const double radius = recipe.curvature_radius;
    return Terrain(std::move(recipe), options.seed, radius);
}

class DrillTrainingEpisode final : public TrainingEpisode {
  public:
    DrillTrainingEpisode(const std::filesystem::path &assets, const TrainingEpisodeSpec &spec, ai::Learner &learner)
        : spec_(spec), learner_(learner), initial_(learner), catalog_(drill_catalog(assets)),
          profiles_(bot_learning_profiles(catalog_)), options_(drill_options(spec, profiles_, catalog_)),
          terrain_(drill_terrain(catalog_, options_)), props_(combat_drill_props(terrain_, options_)),
          world_{std::make_unique<World>(catalog_, terrain_, false, 64, std::span<const PropPlacement>{props_}, false)} {
        ai::FactionModes modes{}; modes[0] = ai::Mode::Learn;
        world().attach_combat_ai(&learner_, modes);
        world().start_combat_drill(options_);
    }
    World &world() override { return *world_.value; }
    void step() override { if (!finished()) world().step(); }
    bool finished() const override { return world_.value->stats().ticks >= drill_seconds * 30; }
    Json metrics() const override {
        const auto &world = *world_.value;
        auto report = common_metrics(spec_, world, learner_, initial_, finished());
        report["duration_seconds"] = drill_seconds;
        report["learner_sides"] = {0};
        report["shaped"] = false;
        report["moving_targets"] = options_.targets == DrillTargets::Moving;
        std::uint64_t rounds = 0, attempts = 0, hits = 0;
        report["per_class"] = Json::object();
        for (const auto &lane : world.combat_drill()->lanes()) {
            const auto results = lane.totals();
            rounds += results.rounds; attempts += results.attempts; hits += results.hits;
            report["per_class"][lane.base] = {{"rounds", results.rounds}, {"attempts", results.attempts},
                {"hits", results.hits}, {"rounds_with_hit", results.rounds_with_hit},
                {"projectile_hits", results.projectile_hits}, {"moving_hits", results.moving_hits},
                {"decisions", results.decisions}};
        }
        report["drill_round"] = world.combat_drill()->round();
        report["rounds"] = rounds; report["attempts"] = attempts; report["hits"] = hits;
        return report;
    }
  private:
    TrainingEpisodeSpec spec_;
    ai::Learner &learner_;
    LearningCounters initial_;
    Catalog catalog_;
    ai::Profiles profiles_;
    CombatDrillOptions options_;
    Terrain terrain_;
    std::vector<PropPlacement> props_;
    BorrowedLearnerWorld world_;
};

bool objective_lesson(TrainingLesson lesson) {
    return lesson == TrainingLesson::WaypostNear || lesson == TrainingLesson::WaypostOpen || lesson == TrainingLesson::FrozenWaypost;
}
std::string_view arena_map(const TrainingEpisodeSpec &spec) {
    if (objective_lesson(spec.lesson)) return arena_waypost_id;
    if (spec.lesson == TrainingLesson::SelfPlay && spec.cycle % 2) return arena_globe_id;
    return arena_session_id;
}
Catalog arena_catalog(const std::filesystem::path &assets, const TrainingEpisodeSpec &spec) {
    auto catalog = load_catalog(assets, {}, assets / "arena", {}, std::string(arena_map(spec)));
    // Arena's opening roster uses its reinforcement-admitted pool. Native AI
    // profiles include siege kits that ordinary authored reinforcement omits.
    // This isolated scenario admits those profiles without altering their
    // movement, command capabilities, combat definitions or live deployments.
    for (const auto &profile : bot_learning_profiles(catalog)) {
        auto &unit = catalog.units.at(profile.base);
        if (!unit.spawn) throw std::runtime_error("Training profile cannot spawn: " + profile.base);
        unit.reinforce = true;
    }
    return catalog;
}
ArenaRules arena_rules(const TrainingEpisodeSpec &spec) {
    auto rules = objective_lesson(spec.lesson) ? ArenaRules::domination() : ArenaRules{};
    rules.fighters_per_team = static_cast<int>(ai::classes);
    rules.round_seconds = objective_lesson(spec.lesson) ? objective_seconds : combat_seconds;
    rules.round_limit = 1; rules.randomize_team_spawns = true;
    return rules;
}
SpawnPauses two_teams(const Catalog &catalog) {
    SpawnPauses pauses{};
    for (unsigned team = 2; team < catalog.factions.size(); ++team) pauses[team] = true;
    return pauses;
}
SpawnRosters all_profiles(const ai::Profiles &profiles, const Catalog &catalog) {
    std::vector<std::string> classes;
    for (const auto &profile : profiles) {
        const auto &unit = catalog.units.at(profile.base);
        if (!unit.spawn || !unit.reinforce) throw std::runtime_error("Training profile is not Arena-spawn eligible: " + profile.base);
        classes.push_back(profile.base);
    }
    SpawnRosters rosters{};
    rosters[0] = classes; rosters[1] = classes;
    return rosters;
}

class ArenaTrainingEpisode final : public TrainingEpisode {
  public:
    ArenaTrainingEpisode(const std::filesystem::path &assets, const TrainingEpisodeSpec &spec, ai::Learner &learner)
        : spec_(spec), learner_(learner), initial_(learner),
          catalog_(arena_catalog(assets, spec)),
          profiles_(bot_learning_profiles(catalog_)), terrain_(catalog_.maps.front(), spec.seed),
          rules_(arena_rules(spec)), curriculum_(spec.lesson == TrainingLesson::WaypostNear
              ? std::min(spec.difficulty, environment::normal_stage - 1) : environment::normal_stage, spec.seed),
          world_{std::make_unique<World>(catalog_, terrain_, false, 2 * ai::classes, std::nullopt, false,
              all_profiles(profiles_, catalog_), std::nullopt, rules_, two_teams(catalog_), spec.seed)} {
        if (!world().arena_match() || !world().arena_match()->ready())
            throw std::runtime_error("Could not place the complete native training roster");
        ai::FactionModes modes{};
        modes[spec.side % 2] = frozen_training_lesson(spec.lesson) ? ai::Mode::Frozen : ai::Mode::Learn;
        if (spec.lesson == TrainingLesson::SelfPlay) modes[1 - spec.side % 2] = ai::Mode::Learn;
        world().attach_combat_ai(&learner_, modes);
        if (spec.lesson == TrainingLesson::TeamCombat) stage_support_opportunity();
        curriculum_.place_new_bodies(world(), &learner_);
        events_.observe(*world().arena_match());
    }
    World &world() override { return *world_.value; }
    void step() override {
        if (finished()) return;
        world().step();
        events_.observe(*world().arena_match());
        if (!world().arena_match()->complete()) curriculum_.place_new_bodies(world(), &learner_);
    }
    bool finished() const override {
        const auto *match = world_.value->arena_match();
        return !match || match->complete() || world_.value->stats().ticks >= unsigned(rules_.round_seconds) * 30;
    }
    Json metrics() const override {
        const auto &world = *world_.value;
        auto report = common_metrics(spec_, world, learner_, initial_, finished());
        report["duration_seconds"] = rules_.round_seconds;
        report["learner_sides"] = spec_.lesson == TrainingLesson::SelfPlay ? Json{0, 1} : Json{spec_.side % 2};
        report["captures"] = {events_.captures[0], events_.captures[1]};
        report["best_capture_progress"] = {events_.best_progress[0], events_.best_progress[1]};
        report["curriculum_stage"] = curriculum_.stage(); report["curriculum_radius"] = curriculum_.radius();
        report["curriculum_placements"] = curriculum_.placements();
        report["placement_min_m"] = curriculum_.minimum_radius(); report["placement_max_m"] = curriculum_.maximum_radius();
        report["roster"] = Json::array();
        report["profile_roster_admission"] = true;
        for (const auto &profile : profiles_) report["roster"].push_back(profile.base);
        report["per_class"] = Json::object();
        for (unsigned model = 0; model < profiles_.size(); ++model)
            report["per_class"][profiles_[model].base] = {{"decisions", learner_.stats().decisions[model] - initial_.decisions[model]}};
        const auto *match = world.arena_match();
        report["winner"] = match->complete() ? match->last_winner() : -1;
        report["end_reason"] = match->last_end_name();
        report["support_opportunities"] = support_patient_ ? 1 : 0;
        report["support_patient"] = support_patient_.ref;
        report["support_healer"] = support_healer_.ref;
        report["support_patient_health_start"] = support_health_;
        report["support_team_healing"] = world.factions()[spec_.side % 2].healing;
        return report;
    }
  private:
    void stage_support_opportunity() {
        const auto &space = terrain_.space();
        const auto bodies = world().actors();
        for (const auto healer_id : bodies) {
            const auto *healer = world().inspect(healer_id);
            if (!healer || healer->faction != int(spec_.side % 2)) continue;
            const auto &kit = catalog_.units.at(healer->base);
            const auto &attack = catalog_.attacks.at(kit.attack);
            if (!kit.has(Capability::Heal) || attack.mode != AttackMode::Heal ||
                healer->values.health() < .99 * healer->values.effective(Value::MaxHealth) ||
                healer->values.mana() < attack.mana_cost) continue;
            for (const auto patient_id : bodies) {
                const auto *patient = world().inspect(patient_id);
                if (!patient || patient_id == healer_id || patient->faction != healer->faction ||
                    catalog_.units.at(patient->base).mechanical ||
                    patient->values.health() < .99 * patient->values.effective(Value::MaxHealth) ||
                    space.dist(healer->position, patient->position) > attack.reach(healer->values) ||
                    !world().visible_at(space.offset(healer->position, 0, 1.4, 0), space.offset(patient->position, 0, 1.1, 0))) continue;
                // A reset condition creates an actual injured ally. It never
                // names a policy target or sends a heal, look or action input.
                if (world().damage_actor(patient_id, .35 * patient->values.effective(Value::MaxHealth))) {
                    support_healer_ = healer_id; support_patient_ = patient_id;
                    support_health_ = world().inspect(patient_id)->values.health();
                    return;
                }
            }
        }
    }
    TrainingEpisodeSpec spec_;
    ai::Learner &learner_;
    LearningCounters initial_;
    Catalog catalog_;
    ai::Profiles profiles_;
    Terrain terrain_;
    ArenaRules rules_;
    environment::ObjectiveCurriculum curriculum_;
    environment::ObjectiveEvents events_;
    Handle support_patient_{}, support_healer_{};
    double support_health_ = 0;
    BorrowedLearnerWorld world_;
};
}

std::string_view training_lesson_name(TrainingLesson lesson) {
    constexpr std::array names{"Foundations", "Moving combat", "Team combat", "Self-play", "Waypost near", "Waypost open",
        "Gulch flags", "Gulch open", "Saltwake Glaive", "Saltwake cannon", "Saltwake open",
        "Frozen combat", "Frozen Waypost", "Frozen Gulch", "Frozen Saltwake",
        "Combat foundations", "Navigation and recovery", "Useful riding", "Water and breath"};
    const auto index = static_cast<unsigned>(lesson);
    return index < names.size() ? names[index] : "Unknown lesson";
}

std::unique_ptr<TrainingEpisode> make_training_episode(const std::filesystem::path &assets,
        const TrainingEpisodeSpec &spec, combat_ai::Learner &learner) {
    switch (spec.lesson) {
    case TrainingLesson::SkillCombat: case TrainingLesson::SkillNavigation:
    case TrainingLesson::SkillRiding: case TrainingLesson::SkillWater:
        return make_skill_training_episode(assets,spec,learner);
    case TrainingLesson::Foundations: case TrainingLesson::MovingCombat:
        return std::make_unique<DrillTrainingEpisode>(assets, spec, learner);
    case TrainingLesson::TeamCombat: case TrainingLesson::SelfPlay: case TrainingLesson::WaypostNear:
    case TrainingLesson::WaypostOpen: case TrainingLesson::FrozenCombat: case TrainingLesson::FrozenWaypost:
        return std::make_unique<ArenaTrainingEpisode>(assets, spec, learner);
    case TrainingLesson::GulchFlags: case TrainingLesson::GulchOpen: case TrainingLesson::FrozenGulch:
        return make_gulch_training_episode(assets, spec, learner);
    case TrainingLesson::SaltwakeGlaive: case TrainingLesson::SaltwakeCannon: case TrainingLesson::SaltwakeOpen:
    case TrainingLesson::FrozenSaltwake:
#ifdef CURVED_HAS_SALTWAKE
        return make_saltwake_training_episode(assets, spec, learner);
#else
        throw std::runtime_error("Saltwake training is not included in this build");
#endif
    }
    throw std::invalid_argument("Unknown native training lesson");
}
} // namespace curved
