#pragma once
#include "app/training_episode.hpp"
#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include <array>
#include <cmath>
#include <nlohmann/json.hpp>

namespace curved::training_detail {
using Json = nlohmann::json;

inline combat_ai::FactionModes modes(const TrainingEpisodeSpec &spec) {
    combat_ai::FactionModes result{};
    result[spec.side % 2] = frozen_training_lesson(spec.lesson) ? combat_ai::Mode::Frozen : combat_ai::Mode::Learn;
    return result;
}

// These are observed actor-seconds and native accepted locomotion metres.
// No distance from administrative episode placement is included.
struct NativeTelemetry {
    std::uint64_t start_tick = 0, initial_updates = 0, initial_rewards = 0, initial_shots = 0, initial_hits = 0;
    std::array<std::uint64_t, combat_ai::classes> initial_decisions{};
    std::array<unsigned, 2> initial_kills{}, initial_losses{};
    std::array<double, 2> initial_healing{}, best_capture_progress{};
    std::array<double, 2> mounted_seconds{}, mounted_metres{}, swimming_seconds{}, swimming_metres{},
        wading_seconds{}, wading_metres{}, struggling_seconds{}, vehicle_seconds{}, vehicle_metres{},
        covered_seconds{}, covered_metres{}, underpass_seconds{}, underpass_metres{};
    std::optional<h3::Vec> underpass;
    double upper_deck_height = 0;

    NativeTelemetry(const World &world, const combat_ai::Learner &learner)
        : start_tick(world.stats().ticks), initial_updates(learner.training_updates()),
          initial_rewards(learner.stats().objective_rewards), initial_shots(world.stats().shots),
          initial_hits(world.stats().hits), initial_decisions(learner.stats().decisions) {
        for (unsigned team = 0; team < 2; ++team) {
            initial_kills[team] = world.factions()[team].kills;
            initial_losses[team] = world.factions()[team].losses;
            initial_healing[team] = world.factions()[team].healing;
        }
    }
    void observe(const World &world) {
        LandscapeEvaluation landscape(world.terrain().recipe().layout
            ? world.terrain().recipe().layout->landscape_content : nullptr);
        const auto &space = world.terrain().space();
        for (const auto handle : world.actors()) {
            const auto *pilot = world.inspect(handle);
            if (!pilot || pilot->role != ActorRole::Field || pilot->faction < 0 || pilot->faction >= 2) continue;
            const auto *body = pilot->vehicle ? world.inspect(pilot->vehicle) : pilot;
            if (!body) continue;
            const unsigned team = static_cast<unsigned>(pilot->faction);
            const double velocity = space.norm(body->velocity_tangent);
            const double metres = std::isfinite(velocity) ? velocity * limits::step : 0.;
            if (body->mount.riding()) { mounted_seconds[team] += limits::step; mounted_metres[team] += metres; }
            if (body->water.mode == water::Mode::Surface || body->water.mode == water::Mode::Submerged) {
                swimming_seconds[team] += limits::step; swimming_metres[team] += metres;
            }
            if (body->water.mode == water::Mode::Wade) { wading_seconds[team] += limits::step; wading_metres[team] += metres; }
            if (body->water.mode == water::Mode::Struggling) struggling_seconds[team] += limits::step;
            if (pilot->vehicle) { vehicle_seconds[team] += limits::step; vehicle_metres[team] += metres; }
            const auto eye = space.offset(body->position, 0, 1.4, 0);
            if (world.terrain().underground(eye)) { covered_seconds[team] += limits::step; covered_metres[team] += metres; }
            if (underpass && space.distance_key(body->position, *underpass) <= space.distance_limit(12.) &&
                space.height(body->position) < upper_deck_height - 1. && world.terrain().terrain_overhead(eye)) {
                underpass_seconds[team] += limits::step; underpass_metres[team] += metres;
            }
        }
    }
    Json common(const TrainingEpisodeSpec &spec, const World &world, const combat_ai::Learner &learner,
                bool finished) const {
        std::array<unsigned, 2> kills{}, losses{};
        std::array<double, 2> healing{};
        std::array<std::uint64_t, combat_ai::classes> decisions{};
        for (unsigned team = 0; team < 2; ++team) {
            kills[team] = world.factions()[team].kills - initial_kills[team];
            losses[team] = world.factions()[team].losses - initial_losses[team];
            healing[team] = world.factions()[team].healing - initial_healing[team];
        }
        for (unsigned role = 0; role < decisions.size(); ++role)
            decisions[role] = learner.stats().decisions[role] - initial_decisions[role];
        return { {"lesson", training_lesson_name(spec.lesson)}, {"seed", spec.seed}, {"side", spec.side % 2},
            {"difficulty", spec.difficulty}, {"cycle", spec.cycle},
            {"simulation_seconds", (world.stats().ticks - start_tick) * limits::step},
            {"native_world_seconds", world.time()}, {"finished", finished},
            {"frozen", frozen_training_lesson(spec.lesson)}, {"team_kills", kills}, {"team_losses", losses},
            {"team_healing", healing}, {"best_capture_progress", best_capture_progress},
            {"decisions_by_class", decisions}, {"training_updates", learner.training_updates() - initial_updates},
            {"objective_rewards", learner.stats().objective_rewards - initial_rewards},
            {"shots", world.stats().shots - initial_shots}, {"hits", world.stats().hits - initial_hits},
            {"mounted_seconds", mounted_seconds}, {"mounted_metres", mounted_metres},
            {"swimming_seconds", swimming_seconds}, {"swimming_metres", swimming_metres},
            {"wading_seconds", wading_seconds}, {"wading_metres", wading_metres},
            {"struggling_seconds", struggling_seconds}, {"vehicle_seconds", vehicle_seconds},
            {"vehicle_metres", vehicle_metres}, {"covered_seconds", covered_seconds}, {"covered_metres", covered_metres},
            {"underpass_seconds", underpass_seconds}, {"underpass_metres", underpass_metres},
            {"exposure_units", "actor_seconds_and_native_metres"}, {"map", world.terrain().recipe().id},
            {"learner_sides", {spec.side % 2}}, {"combat_script_error", world.combat_content_error()} };
    }
};
} // namespace curved::training_detail
