#pragma once
#include "ai/combat_observation.hpp"
#include "ai/combat_types.hpp"
#include "ai/typed_observation.hpp"
#include "math/hyperbolic.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace curved {
inline constexpr double local_probe_range = 24., route_probe_range = 120.;
inline bool probe_in_range(const h3::Space &space, h3::Vec origin, h3::Vec target, bool route) {
    return space.dist(space.ground(origin),space.ground(target)) <= (route ? route_probe_range : local_probe_range);
}
enum class ActorRole { Field, Npc, Animal };
enum class CombatDuty { None, Hold, Assault, Escort, Carry, Recover };

struct CombatGroundEffects {
    std::array<std::array<float, combat_ai::GroundEffectFeatures>, combat_ai::observed_ground_effects> rows{};
    unsigned count = 0;
    bool hostile_hazard = false;
};

struct CombatObjective {
    h3::Vec point{};
    CombatDuty duty = CombatDuty::None;
    bool contested = false;
    std::uint64_t deadline = 0;
    std::uint64_t channeler = 0, channel_finish = 0;
    int owner = -2; // -2 means the mode has no ownership state for this goal.
    float score = 0, opposing_score = 0;
    double dismount_radius = 0;
};

struct CombatRotation {
    unsigned site = 0;
    h3::Vec point{};
    double travel = 0, deadline = 0, age = 0;
    unsigned count = 0, reserve = 0, responders = 0, coverage = 0, local_healers = 0;
    bool contested = false, owned = false;
};
struct CombatTravelReward {
    h3::Vec goal{};
    bool active = false;
    std::uint64_t since = 0, mount_started = 0;
    double closest = 0, metres = 0, progress_paid = 0, mount_start_range = 0, mount_start_progress = 0;
    double mount_best_saving = 0, mount_paid = 0;
    double foot_speed = 0;
    combat_ai::Credit mount_credit{};
};

struct ObservedMotion {
    std::uint64_t ref=0,tick=0;
    // Vectors at the last visible point, expressed in its tangent space.
    h3::Vec mean{},last{};
    double speed=0,variability=0,since_turn=0,duration=0;
    unsigned samples=0;
};
struct CombatContactMemory {
    std::uint64_t ref = 0, first_seen = 0, last_seen = 0, sampled = 0;
    int faction = 0, relation = 0;
    unsigned reacquisitions = 0;
    h3::Vec point{}, velocity{}, facing{}, facing_right{};
    h3::Vec seen_point{}, previous_point{};
    std::uint64_t previous_seen = 0;
    float seen_health = 0, previous_health = 0;
    bool confirmed_dead = false;
    std::array<float, combat_ai::contact_features> values{};
    std::array<float, 64> physical_values{};
    combat_ai::TypedObjectFacts typed_physical{};
};

struct CombatSearchState {
    struct Inspection {
        std::uint64_t subject=0, tick=0;
        combat_ai::SenseKind kind=combat_ai::SenseKind::None;
    };
    // Only identities and times of replies. No stored private status.
    std::vector<Inspection> inspections;
    bool field_enabled = false;
    std::vector<ObservedMotion> motion;
    std::uint64_t field_requests = 0, field_candidate_checks = 0;
    std::uint64_t field_released=0;
    std::uint64_t last_probe_tick = 0;
    combat_ai::SenseKind last_probe = combat_ai::SenseKind::None;
    std::optional<combat_ai::SearchGeometry> geometry;
    combat_ai::SearchVolume requested;
    std::uint64_t sweep_tick = 0, decision_tick = 0, scan_serial = 0, observation_tick = 0;
    std::array<unsigned, 3> found{}, admitted{}, deferred{};
    // Current confirmed actors inside the executed footprint, before slot caps.
    std::array<unsigned, 3> area_count{};
    std::array<std::uint64_t, combat_ai::observed_contact_count> released{};
    bool pending = true;
};

struct CombatLook {
    double yaw = 0, pitch = 0;
    std::uint64_t changed = 0;
    combat_ai::Credit credit{};
    bool rate_controlled = false;
};

struct CombatTerrainReply {
    combat_ai::SenseRequest request;
    combat_ai::TerrainReply status = combat_ai::TerrainReply::None;
    std::uint64_t tick = 0;
    std::optional<h3::Vec> below, above;
    h3::Vec goal{};
    std::optional<bool> direct, visible;
    float cover = 0;
    double length = 0, travel_time = 0;
    std::array<std::optional<h3::Vec>, combat_ai::path_points> path;
    // Presentation diagnostics retain the actual solver vertices separately
    // from the five policy samples. They do not feed the model or replay hash.
    h3::Vec origin{};
    std::vector<h3::Vec> route;
    bool route_complete = true;
};
struct CombatRouteDrawing {
    std::vector<h3::Vec> points;
    bool complete = false;
};
struct CombatEffectsInspection {
    std::uint64_t target = 0, tick = 0;
    bool available = false; // Result at request time, never a live effects query.
};
} // namespace curved
