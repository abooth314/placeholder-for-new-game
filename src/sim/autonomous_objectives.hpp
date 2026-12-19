#pragma once
#include "ai/combat_types.hpp"
#include "math/hyperbolic.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace curved {
enum class AutonomousKind : unsigned {
    Site, Flag, Stand, Pickup, Gate, Commander, Vehicle, Seat, Portal, Supply, Carrier, Cart, Exit
};

// A landmark's location is map knowledge. Its changing state requires a sighting.
enum class AutonomousKnowledge { Public, Local, Landmark };

struct AutonomousObject {
    std::uint64_t id = 0;
    AutonomousKind kind = AutonomousKind::Site;
    h3::Vec point{};
    int team = -1;
    AutonomousKnowledge knowledge = AutonomousKnowledge::Local;
    bool available = true, occupied = false, contested = false, carried = false, dropped = false,
         breached = false, interactable = false;
    float health = 1, progress = 0, seconds = 0;
    int variant = 0;
    std::uint64_t parent = 0;
    h3::Vec velocity{};
    double sight_range = 60;
    double use_radius = 4;
    std::optional<h3::Vec> approach{};
    // Observed rig capabilities describe a possible seat before boarding it.
    float move_speed = 0, weapon_range = 0;
    bool mobile = false, has_launcher = false;
};

// Keys live for one World. Spawned bodies supply their monotonically allocated
// within-world reference, fixed map sites supply their mode-owned index.
constexpr std::uint64_t autonomous_object_id(AutonomousKind kind, std::uint64_t local) {
    return (std::uint64_t{1} << 63) | (static_cast<std::uint64_t>(kind) << 48) |
           (local & 0x0000ffffffffffffULL);
}

struct AutonomousSighting {
    AutonomousObject object;
    std::uint64_t seen_tick = 0;
    bool state_known = false, visible = false;
};

// An explicit consultation signs a pilot up to announce its own intended
// public post. Counts are snapshots of other volunteers, with no actor
// handles or enemy positions delivered to the requesting policy.
struct PostReply {
    std::uint64_t post=0;
    unsigned claimed=0, ahead=0, arrived=0, same_role=0;
};
struct TeamReport {
    std::uint64_t request=0, delivered=0, announce=0, post=0;
    int faction=-1;
    float preference=0;
    bool arrived=false;
    unsigned peers=0, earlier=0;
    std::vector<PostReply> sites;
};
struct AutonomousScene {
    std::vector<AutonomousSighting> objects;
    std::vector<std::uint64_t> typed_actor_slots,typed_scene_slots;
    std::uint64_t refreshed = 0, body = 0, goal = 0, last_decision = 0;
    combat_ai::Credit goal_credit{};
    TeamReport team;
    bool used = false, last_use_accepted = false;
};

struct AutonomousObjectiveStats {
    std::uint64_t goal_changes = 0, use_requests = 0, uses_accepted = 0;
    std::uint64_t team_requests = 0, team_replies = 0, team_reports = 0;
};

// Public match HUD information, expressed for the observing faction.
struct AutonomousMatchContext {
    float team_score = 0, opposing_score = 0, seconds_left = 0, score_limit = 0;
    bool carrying = false;
    bool staging = false; // movement and facing only, before a match opens
    // A mode may expose its round phase separately from the damage toggle.
    std::optional<bool> active{};
};
} // namespace curved
