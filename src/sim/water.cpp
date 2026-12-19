#include "water.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::water {
namespace {
bool positive(double v) { return std::isfinite(v) && v > 0; }
bool nonnegative(double v) { return std::isfinite(v) && v >= 0; }
void time_check(double dt) {
    if (!nonnegative(dt) || dt > 3600) throw std::invalid_argument("water dt outside [0,3600]");
}
void column_check(const Column &c) {
    if (c.present && (!std::isfinite(c.surface) || !std::isfinite(c.bed) || c.bed > c.surface || !c.region))
        throw std::invalid_argument("invalid water column");
}
unsigned drain(double &remaining, double &clock, double dt, double interval) {
    const double held = std::min(dt, remaining);
    remaining = std::max(0., remaining - dt);
    const double overdue = dt - held;
    clock += overdue;
    const auto ticks = static_cast<unsigned>(std::floor((clock + 1e-9) / interval));
    clock = std::max(0., clock - ticks * interval);
    return ticks;
}
} // namespace
void validate(const Rules &r, const Body &b, const Capabilities &c) {
    if (!positive(r.swim_ratio) || !positive(r.backward_ratio) || r.backward_ratio > 1 ||
        !positive(r.wade_ratio) || r.wade_ratio > 1 || !positive(r.swim_enter_fraction) ||
        r.swim_enter_fraction >= 1 || !positive(r.swim_leave_fraction) ||
        r.swim_leave_fraction >= r.swim_enter_fraction || !nonnegative(r.freeboard) ||
        !nonnegative(r.surface_capture) || !nonnegative(r.mouth_hysteresis) ||
        !nonnegative(r.max_current) || !nonnegative(r.nonswimmer_sink_speed) ||
        !positive(r.breath_seconds) || !positive(r.breath_recovery) ||
        !positive(r.low_breath_fraction) || r.low_breath_fraction >= 1 ||
        !positive(r.critical_breath_fraction) || r.critical_breath_fraction >= r.low_breath_fraction ||
        !positive(r.damage_interval) || r.damage_interval < .01 ||
        !nonnegative(r.drowning_fraction_per_tick) || !positive(r.fatigue_seconds) ||
        !positive(r.fatigue_recovery) || !nonnegative(r.fatigue_fraction_per_tick) ||
        !positive(r.minimum_safe_depth) || !positive(r.entry_braking) ||
        !nonnegative(r.bottom_clearance) || !positive(b.height) ||
        !positive(b.mouth_height) || b.mouth_height > b.height || !positive(b.radius) ||
        r.freeboard >= b.mouth_height || !positive(c.run_speed) || !positive(c.swim_multiplier))
        throw std::invalid_argument("invalid water rules, body, or capabilities");
}
const char *name(Mode m) {
    switch (m) {
    case Mode::Dry: return "On land";
    case Mode::Wade: return "Wading";
    case Mode::Surface: return "Surface swimming";
    case Mode::Submerged: return "Underwater swimming";
    case Mode::WaterWalk: return "Water walking";
    case Mode::Struggling: return "Cannot swim";
    }
    return "Unknown";
}
Immersion measure(const Column &c, double feet, const Body &b, bool was_wet, const Rules &r) {
    validate(r, b);
    column_check(c);
    if (!std::isfinite(feet)) throw std::invalid_argument("nonfinite feet height");
    Immersion out;
    if (!c.present || c.surface <= c.bed) return out;
    out.water_depth = c.surface - c.bed;
    out.feet_depth = c.surface - feet;
    out.mouth_depth = out.feet_depth - b.mouth_height;
    out.feet_wet = feet >= c.bed - .001 && out.feet_depth > 0;
    // A roofed/dry cavity below the bed is not part of this water volume.
    const double mouth = feet + b.mouth_height;
    out.mouth_wet = mouth >= c.bed &&
        out.mouth_depth > (was_wet ? -r.mouth_hysteresis : r.mouth_hysteresis);
    return out;
}
Motion propose_motion(const h3::Space &s, h3::Vec p, const Column &c, const Body &b,
                      const Capabilities &caps, const Intent &in, Mode previous,
                      h3::Vec current, double dt, const Rules &r) {
    validate(r, b, caps);
    time_check(dt);
    if (dt > .1) throw std::invalid_argument("movement needs substeps <= 0.1 seconds");
    if (!s.valid(p) || !h3::finite(current) || !std::isfinite(in.forward) ||
        !std::isfinite(in.right) || !std::isfinite(in.vertical) ||
        !std::isfinite(in.yaw) || !std::isfinite(in.pitch))
        throw std::invalid_argument("nonfinite water movement input");
    const auto immersion = measure(c, s.height(p), b, false, r);
    Motion out;
    const auto frame = s.frame(p, in.yaw);
    const double f = std::clamp(in.forward, -1., 1.), right = std::clamp(in.right, -1., 1.);
    const double vertical = std::clamp(in.vertical, -1., 1.);
    const double pitch = std::clamp(in.pitch, -1.45, 1.45);
    const bool diving = vertical < -.01 || f * std::sin(pitch) < -.01;
    out.release_water_walk = caps.water_walking && diving;
    const bool was_swimming = previous == Mode::Surface || previous == Mode::Submerged || previous == Mode::Struggling;
    const double threshold = b.height * (was_swimming ? r.swim_leave_fraction : r.swim_enter_fraction);
    if (caps.water_walking && c.present && immersion.water_depth > 0 &&
        s.height(p) >= c.surface - .08 && s.height(p) <= c.surface + .08 && !diving) {
        out.mode = Mode::WaterWalk;
    } else if (immersion.feet_wet &&
               (immersion.feet_depth >= threshold || s.height(p) > c.bed + .001)) {
        // Wading requires a floor. A swimmer can surface above the leave
        // threshold while the nearest support is still metres below.
        out.mode = !caps.can_swim ? Mode::Struggling :
            immersion.mouth_depth <= r.surface_capture && !diving ? Mode::Surface : Mode::Submerged;
    } else if (immersion.feet_wet) {
        out.mode = Mode::Wade;
    }
    const bool swimming = out.mode == Mode::Surface || out.mode == Mode::Submerged || out.mode == Mode::Struggling;
    double ratio = 1;
    if (out.mode == Mode::Wade)
        ratio = 1 - (1 - r.wade_ratio) * std::clamp(immersion.feet_depth / (b.height * r.swim_enter_fraction), 0., 1.);
    if (swimming) ratio = r.swim_ratio * caps.swim_multiplier * (f < 0 ? r.backward_ratio : 1);
    out.propulsion_speed = caps.run_speed * ratio;
    out.sprint_ignored = in.sprint && (swimming || out.mode == Mode::Wade);
    auto direction = frame.north * f + frame.east * right;
    if (swimming) direction = frame.north * (f * std::cos(pitch)) + frame.east * right +
                              frame.up * (f * std::sin(pitch) + vertical);
    const double magnitude = s.norm(direction);
    if (magnitude > 1) direction = direction * (1 / magnitude);
    out.velocity = direction * out.propulsion_speed;
    if (swimming) {
        current = s.project(p, current);
        const double speed = s.norm(current);
        if (speed > r.max_current) current = current * (r.max_current / speed);
        if (out.mode == Mode::Struggling) {
            out.propulsion_speed = 0;
            out.velocity = frame.up * -r.nonswimmer_sink_speed;
        }
        out.velocity = out.velocity + current;
        if (out.mode == Mode::Surface && dt > 0) {
            const double target = c.surface - b.mouth_height + r.freeboard;
            const double wanted = std::clamp((target - s.height(p)) / dt, -out.propulsion_speed, out.propulsion_speed);
            out.velocity = out.velocity + frame.up * (wanted - s.dot(out.velocity, frame.up));
        }
    }
    return out;
}
Breath full_breath(const Rules &r) {
    validate(r);
    return {r.breath_seconds, r.fatigue_seconds};
}
std::array<float, 2> polar_observation(const State &s, const Rules &r) {
    const double radius = s.mouth_wet ? 1.5 : s.mode == Mode::Dry ? .5 : 1.;
    const double angle = std::clamp(s.breath.remaining / r.breath_seconds, 0., 1.) * std::acos(-1.) * .5;
    return {static_cast<float>(radius * std::cos(angle)), static_cast<float>(radius * std::sin(angle))};
}
const char *name(BreathPhase p) {
    switch (p) {
    case BreathPhase::Full: return "Full breath";
    case BreathPhase::Holding: return "Holding breath";
    case BreathPhase::Low: return "Low breath";
    case BreathPhase::Critical: return "Critical breath";
    case BreathPhase::Drowning: return "Drowning";
    case BreathPhase::Recovering: return "Recovering breath";
    case BreathPhase::Exempt: return "Water breathing";
    }
    return "Unknown";
}
BreathResult advance_breath(Breath &st, const Exposure &ex, const Capabilities &caps, double dt, const Rules &r) {
    validate(r, {}, caps);
    time_check(dt);
    if (!nonnegative(st.remaining) || st.remaining > r.breath_seconds ||
        !nonnegative(st.fatigue_remaining) || st.fatigue_remaining > r.fatigue_seconds ||
        !nonnegative(st.drowning_clock) || st.drowning_clock >= r.damage_interval ||
        !nonnegative(st.fatigue_clock) || st.fatigue_clock >= r.damage_interval)
        throw std::invalid_argument("invalid breath state");
    BreathResult out;
    if (!ex.alive || dt == 0) return out;
    const bool holding = ex.mouth_wet && !ex.breathable_pocket && !caps.water_breathing;
    const double old = st.remaining / r.breath_seconds;
    if (holding) {
        out.drowning_ticks = drain(st.remaining, st.drowning_clock, dt, r.damage_interval);
        const double fraction = st.remaining / r.breath_seconds;
        out.phase = st.remaining == 0 ? BreathPhase::Drowning :
            fraction <= r.critical_breath_fraction ? BreathPhase::Critical :
            fraction <= r.low_breath_fraction ? BreathPhase::Low : BreathPhase::Holding;
        out.low_warning = old > r.low_breath_fraction && fraction <= r.low_breath_fraction;
        out.critical_warning = old > r.critical_breath_fraction && fraction <= r.critical_breath_fraction;
    } else {
        out.gasp = st.was_holding && old <= r.low_breath_fraction;
        st.remaining = std::min(r.breath_seconds, st.remaining + dt * r.breath_recovery);
        st.drowning_clock = 0;
        out.phase = caps.water_breathing ? BreathPhase::Exempt :
            st.remaining < r.breath_seconds ? BreathPhase::Recovering : BreathPhase::Full;
    }
    if (r.fatigue_enabled && ex.fatigue_region)
        out.fatigue_ticks = drain(st.fatigue_remaining, st.fatigue_clock, dt, r.damage_interval);
    else {
        st.fatigue_remaining = std::min(r.fatigue_seconds, st.fatigue_remaining + dt * r.fatigue_recovery);
        st.fatigue_clock = 0;
    }
    st.was_holding = holding;
    out.damage_max_health_fraction = out.drowning_ticks * r.drowning_fraction_per_tick +
                                     out.fatigue_ticks * r.fatigue_fraction_per_tick;
    return out;
}
const char *name(EntryKind k) {
    switch (k) {
    case EntryKind::NoEntry: return "No water entry";
    case EntryKind::Caught: return "Deep water caught the fall";
    case EntryKind::Shallow: return "Too shallow: fall remains active";
    case EntryKind::Obstructed: return "Obstructed plunge: fall remains active";
    case EntryKind::Unknown: return "Unverified water: fall remains active";
    case EntryKind::WaterWalkImpact: return "Water walking: ordinary surface impact";
    }
    return "Unknown";
}
EntryResult resolve_entry(const EntryQuery &q, const Rules &r) {
    validate(r);
    if (!nonnegative(q.downward_speed) || !nonnegative(q.water_depth) || !nonnegative(q.clear_descent))
        throw std::invalid_argument("invalid water entry");
    EntryResult out;
    out.downward_speed = q.downward_speed;
    if (!q.crossed_surface_descending || !q.water_present || q.downward_speed == 0) return out;
    out.plunge_distance = q.downward_speed * q.downward_speed / (2 * r.entry_braking);
    out.required_depth = std::max(r.minimum_safe_depth, out.plunge_distance + r.bottom_clearance);
    if (q.water_walking) out.kind = EntryKind::WaterWalkImpact;
    else if (q.solid_hit_first || !q.contiguous_water) out.kind = EntryKind::Obstructed;
    else if (!q.clearance_known) out.kind = EntryKind::Unknown;
    else if (q.water_depth + 1e-8 < out.required_depth) out.kind = EntryKind::Shallow;
    else if (q.clear_descent + 1e-8 < out.required_depth) out.kind = EntryKind::Obstructed;
    else {
        out.kind = EntryKind::Caught;
        out.cancel_fall = true;
        out.downward_speed = 0;
    }
    return out;
}
} // namespace curved::water
