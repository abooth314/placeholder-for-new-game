#pragma once
#include "core/combat_effect.hpp"
#include "core/class_ability.hpp"
#include "sim/combat_context.hpp"
#include "math/hyperbolic.hpp"
#include "sim/damage.hpp"
#include "sim/garrison.hpp"
#include "sim/limits.hpp"
#include "sim/values.hpp"
#include "sim/water.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace curved {
struct AbilityDef;
using RefId = std::uint64_t;
struct Handle {
    RefId ref = 0;
    std::uint32_t generation = 0, epoch = 0;
    explicit operator bool() const {
        return ref != 0;
    }
    bool operator==(const Handle &) const = default;
};

// The learned identity belongs to the pilot. Native sensors and commands belong
// to its live controlled body, which can be an occupied vehicle or station.
struct CombatControlBody {
    Handle pilot{}, body{};
    explicit operator bool() const { return bool(pilot) && bool(body); }
};
struct MovementPropulsion {
    double base_on_foot = 0, forward = 0, side = 0, air = 0;
    h3::Vec measured{}, platform{};
    bool platform_present = false;
};
struct AutonomousPhysicalOutcome {
    std::uint64_t command_tick = 0, measured_tick = 0;
    double look_yaw = 0, look_pitch = 0, move_forward = 0, move_right = 0;
    double yaw = 0, pitch = 0, forward = 0, right = 0, up = 0;
    std::uint32_t weapon = 0, triggers = 0, accepted_triggers = 0;
    std::uint32_t semantic_requests = 0, accepted_semantic_requests = 0;
    std::uint64_t focus = 0, goal = 0;
    bool command_accepted = false, weapon_accepted = false;
};
enum class Controller { SquadAI, Player };
struct MountDef;
struct RidingMotion;
enum class MountPhase { Foot, Cast, Ride, Dismount };
struct MountState {
    const MountDef *design = nullptr;
    const RidingMotion *motion = nullptr;
    MountPhase phase = MountPhase::Foot;
    std::uint64_t since = 0, indoor_until = 0;
    double gait = 0;
    double travel_yaw = 0, previous_travel_yaw = 0;
    double special_at = -1;
    h3::Vec start{};
    bool neural = false;

    bool riding() const { return phase == MountPhase::Ride; }
    bool casting() const { return phase == MountPhase::Cast; }
    bool traveling() const { return casting() || riding(); }
};
enum class WeaponPhase { Idle, Blade, Draw, Load, Charge, Recover };
enum class BladeContact { None, Body, Shield, Solid };
struct WeaponAction {
    WeaponPhase phase = WeaponPhase::Idle;
    double elapsed = 0, yaw = 0, pitch = 0;
    h3::Vec previous{};
    Handle target;
    bool aimed = false, manual_release = false, reverse = false, sounded = false, thrust = false;
    double ready_at = 0, contact_at = 0;
    BladeContact contact = BladeContact::None;
    bool overhead = false, sneak_attack = false;
    bool keep_only = false, left_hand = false;
    combat_ai::Credit learning_credit{};
    bool policy_aimed = false, quick_cast = false;
};
struct AegisState {
    std::array<Handle, 2> allies{};
    double health = 0, until = 0, ready_at = 0;
    bool latched = false;
    combat_ai::Credit learning_credit{};
};
enum class Awareness { Unaware, Suspicious, Alert };
struct AwarenessContact {
    Handle target;
    h3::Vec last_known;
    double suspicion = 0, expires_at = 0, seen_at = -1;
    Awareness state = Awareness::Unaware;
    double stimulated_at = -1;
};
enum class ActorState {
    Gathering,
    Advancing,
    Holding,
    Retreating,
    Melee,
    Firing,
    Healing,
    Bombarding,
    Guarding,
    Flanking,
    Scouting,
    Player,
    Searching
};
const char *state_name(ActorState state);
struct TacticalOrder {
    enum class Combat { Native, Adaptive }; // Whether the order admits local combat movement.
    h3::Vec destination;
    double leash;
    double contact_range;
    bool hold_position = false;
    Combat combat = Combat::Native;
    std::optional<h3::Vec> look_at;
    bool limit_contact_at_goal = false;
    double contact_limit(const h3::Space &space, h3::Vec at) const {
        return contact_range > 0 && (limit_contact_at_goal || space.dist(at, destination) > 6.)
                   ? contact_range : 0.;
    }
};
struct GarrisonDuty {
    Handle site;
    int post = -1;
    unsigned patrol_leg = 0;
    double change_at = 0, alerted_until = 0;
    h3::Vec alert_point{};
    std::optional<double> post_yaw;
};
struct CombatState {
    std::uint64_t since = 0;
    std::uint64_t until = 0; // The first idle tick, initialized to the spawn tick.

    bool active(std::uint64_t tick) const { return tick < until; }
    double seconds(std::uint64_t tick) const { return active(tick) ? (tick - since) * limits::step : 0.; }
    double idle_seconds(std::uint64_t tick) const { return (std::max(tick, until) - until) * limits::step; }
    void engage(std::uint64_t tick, std::uint64_t deadline) {
        if (!active(tick))
            since = tick;
        until = std::max(until, deadline);
    }
};

struct Actor {
    Handle handle;
    std::string base;
    int faction = 0;
    std::uint32_t squad = 0;
    Controller controller = Controller::SquadAI;
    ActorRole role = ActorRole::Field;
    bool solid_body = true;
    Handle vehicle{};
    Handle driver{};
    bool boardable = false;
    bool vehicle_launcher = false;
    Handle attached_to{};
    std::array<double,3> attachment_offset{};
    double attachment_yaw = 0;
    ActorValues values;
    CombatState combat_state;
    MountState mount;
    water::State water;
    WeaponAction weapon;
    double guard_raise = 0, guard_until = 0;
    double guard_window_until = 0, guard_broken_until = 0, shield_recoil_until = 0;
    std::uint64_t arrow_shield_hit_tick = 0;
    bool guard_timing_armed = true;
    bool alternate_swing = false;
    double stagger_until = 0, secondary_ready_at = 0;
    std::array<double, extra_ability_slots> ability_ready_at{};
    std::array<double, extra_ability_slots> ability_cooldown_duration{};
    AbilityGesture ability_gesture;
    const AbilityDef *primed_arrow = nullptr, *primed_poison = nullptr;
    double primed_arrow_until = 0, primed_poison_until = 0;
    double camouflage_until = 0, camouflage_quiet_until = 0, intervene_until = 0, sap_until = 0;
    unsigned camouflage_slot = 0;
    RefId judged_by = 0;
    bool action_disabled(double now) const { return stagger_until > now || sap_until > now; }
    double ward_until = 0, ward_health = 0, ward_recast_at = 0;
    std::vector<CombatEffect> buffs, debuffs;
    double movement_speed() const {
        const bool dazed = std::ranges::any_of(debuffs, [](const auto &effect) { return effect.id == dazed_effect; });
        return values.movement_speed(mount.riding() && !water.swimming() ? limits::mount_speed_factor : 1.,
                                     dazed ? limits::dazed_speed_factor : 1.) * water.speed_factor;
    }
    int ward_faction = -1;
    RefId ward_source = 0;
    combat_ai::Credit ward_credit{};
    bool ward_active(double now) const { return ward_until > now && ward_health > 0; }
    std::optional<AegisState> aegis;
    bool sneaking = false;
    double sneak_ready_at = 0, sneak_changed_at = -1, noise_until = 0, noise_range = 0;
    h3::Vec noise_point{};
    Handle sneak_finish_target;
    std::uint64_t sneak_finish_before = 0, sneak_cover_until = 0;
    bool sneak_vanish_ready = false;
    std::vector<AwarenessContact> awareness;
    std::uint64_t chat_ready_at = 0;
    h3::Vec hurt_from{};
    double hurt_until = 0;
    ArmorType armor = ArmorType::Unarmored;
    h3::Vec position, move_goal, velocity_tangent{};
    h3::Vec platform_velocity{};
    std::uint64_t platform_velocity_tick = 0;
    double yaw = 0, cooldown = 0, walk = 0, flash = 0, attack_flash = 0;
    ActorState state = ActorState::Gathering;
    Handle target, guard;
    bool moving = false, manual_intent = false;
    bool ai = true, god = false, immortal = false;
    double mana_delay = 0, facing_yaw = 0, facing_pitch = 0;
    double stamina_delay = 0;
    std::uint64_t health_regen_after = 0;
    bool sprinting = false;
    bool airborne = false, stepping_off = false, contact_support = false;
    bool launched = false, landing_harness = false;
    double vertical_speed = 0;
    h3::Vec air_velocity{};
    std::optional<h3::Vec> step_target;
    h3::Vec step_origin{};
    unsigned stair_stall = 0;
    bool step_backtrack = false;
    int navigation_component = -1;
    bool facing_requested = false;
    std::uint64_t think_at = 0, path_at = 0;
    std::optional<h3::Vec> path_request;
    std::optional<h3::Vec> queued_goal;
    std::optional<TacticalOrder> tactical_order;
    bool combat_ai_suspended = false;
    CombatObjective combat_objective;
    CombatRotation combat_rotation;
    unsigned combat_rotation_request = 0;
    std::uint64_t combat_rotation_tick = 0;
    std::uint64_t combat_rotation_reconsider = 0;
    combat_ai::Credit combat_rotation_credit{};
    combat_ai::Credit combat_objective_credit{};
    CombatTravelReward combat_travel;
    std::optional<h3::Vec> combat_mount_retry;
    std::optional<CombatLook> combat_look;
    AutonomousPhysicalOutcome autonomous_outcome;
    std::uint64_t autonomous_choice_tick = 0;
    std::array<double, 2> autonomous_motion{}; // forward, right after explicit route arbitration
    std::optional<CombatTerrainReply> combat_terrain;
    std::optional<CombatEffectsInspection> combat_effects_inspection;
    double combat_rune_hold_until = 0;
    std::vector<CombatContactMemory> combat_contacts;
    CombatSearchState combat_search;
    // Exact, most recent cover segments for the standing and four candidate positions.
    h3::Vec combat_cover_origin{};
    std::array<h3::Vec, 5> combat_cover_points{};
    std::array<float, 5> combat_cover_values{};
    std::uint64_t combat_cover_revision = 0;
    bool combat_cover_crouched = false;
    // Only static support is reusable. Orders and nearby bodies are live.
    struct CombatStepCache {
        struct Probe {
            double side, forward;
            std::optional<h3::Vec> floor;
        };
        h3::Vec position{};
        double yaw = 0;
        std::uint64_t geometry_revision = 0;
        std::array<Probe, 10> probes{};
        std::size_t used = 0;
    };
    mutable CombatStepCache combat_step_cache;
    GarrisonDuty duty{};
    std::optional<BuildingUse> activity;
    Handle queued_pursuit, ignored_target;
    std::uint64_t ignore_target_until = 0;
    bool route_queued = false, awaiting_route = false;
    bool path_failed = false;
    std::uint64_t blocked_at = 0;
    std::uint64_t traffic_until = 0;
    h3::Vec traffic_goal{};
    std::vector<int> route;
    std::size_t waypoint = 0;
    // Native support proof only; exact position and static-geometry revision
    // must still match. This derived cache is excluded from the replay digest.
    h3::Vec support_position{};
    std::uint64_t support_revision = 0;
    bool support_known = false, support_verdict = false;
    std::uint32_t position_revision = 0;
};
class Entities {
  public:
    explicit Entities(std::uint32_t epoch, h3::Space space = h3::Space{});
    Handle create(std::string base, int faction, h3::Vec position, double health, double speed,
                  ActorRole role = ActorRole::Field, std::uint64_t spawn_tick = 0);
    Actor *get(Handle handle);
    const Actor *get(Handle handle) const;
    Handle resolve(RefId ref) const;
    bool destroy(Handle handle);
    std::size_t size() const {
        return refs_.size();
    }
    std::size_t population() const { return size() - animal_count_; }
    std::vector<Handle> live() const;
    std::uint32_t epoch() const {
        return epoch_;
    }

  private:
    struct Slot {
        std::uint32_t generation = 1;
        std::optional<Actor> actor;
    };
    // Fixed for the world's lifetime so handle lookup and actor addresses stay stable.
    std::vector<Slot> slots_;
    std::map<RefId, std::size_t> refs_;
    h3::Space space_;
    std::size_t animal_count_ = 0;
    std::uint32_t epoch_, next_ = 1;
};
} // namespace curved
