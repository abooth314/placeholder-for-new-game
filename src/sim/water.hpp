#pragma once
#include "math/hyperbolic.hpp"
#include <cstdint>

namespace curved::water {
struct Rules {
    double swim_ratio = .675, backward_ratio = .7, wade_ratio = .75;
    double swim_enter_fraction = .65, swim_leave_fraction = .50;
    double freeboard = .12, surface_capture = .30, mouth_hysteresis = .04;
    double max_current = 6, nonswimmer_sink_speed = .8;
    // Resurfacing restores ten seconds of breath per simulation second.
    double breath_seconds = 180, breath_recovery = 10;
    double low_breath_fraction = .25, critical_breath_fraction = .10;
    double damage_interval = 1, drowning_fraction_per_tick = .10;
    bool fatigue_enabled = false;
    double fatigue_seconds = 60, fatigue_recovery = 10, fatigue_fraction_per_tick = .10;
    double minimum_safe_depth = 2, entry_braking = 180, bottom_clearance = .35;
};
struct Body {
    double height = 1.8, mouth_height = 1.55, radius = .35;
};
struct Capabilities {
    bool can_swim = true, water_breathing = false, water_walking = false;
    // Unmounted on-foot speed. Land sprint/mount bonuses are deliberately separate.
    double run_speed = 7, swim_multiplier = 1;
};
struct Column {
    bool present = false;
    std::uint32_t region = 0;
    double surface = 0, bed = 0; // Native normal heights, in metres.
    bool fatigue_region = false;
};
enum class Mode { Dry, Wade, Surface, Submerged, WaterWalk, Struggling };
const char *name(Mode mode);
void validate(const Rules &rules, const Body &body = {}, const Capabilities &caps = {});

struct Immersion {
    double feet_depth = 0, mouth_depth = 0, water_depth = 0;
    bool feet_wet = false, mouth_wet = false;
};
Immersion measure(const Column &column, double feet_height, const Body &body,
                  bool mouth_was_wet, const Rules &rules = {});
struct Intent {
    double forward = 0, right = 0, vertical = 0, yaw = 0, pitch = 0;
    bool sprint = false;
};
struct Motion {
    Mode mode = Mode::Dry;
    h3::Vec velocity{}; // Physical tangent vector AT the supplied native position.
    double propulsion_speed = 0;
    bool sprint_ignored = false;
    bool release_water_walk = false;
};
// A proposal only: the owning simulation must sweep this velocity against its
// full capsule/solids/supports and re-sample water after each accepted substep.
Motion propose_motion(const h3::Space &space, h3::Vec feet, const Column &column,
                      const Body &body, const Capabilities &caps, const Intent &intent,
                      Mode previous, h3::Vec current, double dt, const Rules &rules = {});

struct Exposure {
    bool mouth_wet = false, breathable_pocket = false, fatigue_region = false, alive = true;
};
struct Breath {
    double remaining = 180, fatigue_remaining = 60;
    double drowning_clock = 0, fatigue_clock = 0;
    bool was_holding = false;
};
struct State {
    Mode mode = Mode::Dry;
    Breath breath;
    bool mouth_wet = false;
    double speed_factor = 1, damage_at = -100;
    std::uint64_t ascend_until = 0;
    bool swimming() const { return mode == Mode::Surface || mode == Mode::Submerged || mode == Mode::Struggling; }
};
// One polar observation: radius .5 dry, 1 wet/surface, 1.5 mouth submerged;
// phase 0 empty .. pi/2 full. Storage components are real then imaginary.
std::array<float, 2> polar_observation(const State &state, const Rules &rules = {});
Breath full_breath(const Rules &rules = {});
enum class BreathPhase { Full, Holding, Low, Critical, Drowning, Recovering, Exempt };
const char *name(BreathPhase phase);
struct BreathResult {
    BreathPhase phase = BreathPhase::Full;
    unsigned drowning_ticks = 0, fatigue_ticks = 0;
    double damage_max_health_fraction = 0;
    bool low_warning = false, critical_warning = false, gasp = false;
};
// Time belongs to the fixed simulation clock, never wall time or rendering.
BreathResult advance_breath(Breath &state, const Exposure &exposure,
                           const Capabilities &caps, double dt, const Rules &rules = {});

enum class EntryKind { NoEntry, Caught, Shallow, Obstructed, Unknown, WaterWalkImpact };
const char *name(EntryKind kind);
struct EntryQuery {
    bool crossed_surface_descending = false, water_present = false;
    bool clearance_known = false, solid_hit_first = false, water_walking = false;
    bool contiguous_water = true;
    double downward_speed = 0, water_depth = 0;
    // FULL BODY sweep clearance along the actual plunge lane, including a
    // horizontal component. A depth sample alone cannot prove a safe landing.
    double clear_descent = 0;
};
struct EntryResult {
    EntryKind kind = EntryKind::NoEntry;
    bool cancel_fall = false;
    double required_depth = 0, plunge_distance = 0, downward_speed = 0;
};
// Call at the earliest swept water-surface crossing, before a later floor hit.
// Caught consumes only that fall; there is no persistent damage-immunity flag.
EntryResult resolve_entry(const EntryQuery &query, const Rules &rules = {});
} // namespace curved::water
