#include "ai.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved::water::ai {
namespace {
float unit(double value) { return static_cast<float>(std::clamp(value, 0., 1.)); }
float signed_unit(double value) { return static_cast<float>(std::clamp(value, -1., 1.)); }
bool swimming(Mode m) { return m == Mode::Surface || m == Mode::Submerged || m == Mode::Struggling; }
void air_check(const AirRoute &a) {
    if (!std::isfinite(a.seconds) || a.seconds < 0 || !std::isfinite(a.age) || a.age < 0 ||
        !std::isfinite(a.first_step_vertical) || std::abs(a.first_step_vertical) > 1)
        throw std::invalid_argument("invalid known-air route");
}
} // namespace
std::array<float, Features> encode_own(const h3::Space &space, const OwnObservation &o, const Rules &r) {
    validate(r, {}, o.capabilities);
    air_check(o.air);
    if (!space.valid(o.feet) || !h3::finite(o.current) || !std::isfinite(o.yaw) ||
        !std::isfinite(o.breath.remaining) || !std::isfinite(o.breath.fatigue_remaining) ||
        !std::isfinite(o.immersion.feet_depth) || !std::isfinite(o.immersion.mouth_depth) ||
        !std::isfinite(o.immersion.water_depth))
        throw std::invalid_argument("invalid water observation");
    const auto f = space.frame(o.feet, o.yaw);
    const auto current = space.project(o.feet, o.current);
    const bool holding = o.exposure.mouth_wet && !o.exposure.breathable_pocket && !o.capabilities.water_breathing;
    std::array<float, Features> out{};
    out[Swimming] = swimming(o.mode);
    out[MouthWet] = o.exposure.mouth_wet;
    out[BreathFraction] = unit(o.breath.remaining / r.breath_seconds);
    out[WaterBreathing] = o.capabilities.water_breathing;
    out[CanSwim] = o.capabilities.can_swim;
    out[WaterWalking] = o.mode == Mode::WaterWalk;
    out[FeetDepth] = signed_unit(o.immersion.feet_depth / 20);
    out[MouthDepth] = signed_unit(o.immersion.mouth_depth / 20);
    out[WaterDepth] = unit(o.immersion.water_depth / 20);
    out[SpeedRatio] = unit(r.swim_ratio * o.capabilities.swim_multiplier / 4);
    out[CurrentRight] = signed_unit(space.dot(current, f.east) / 6);
    out[CurrentUp] = signed_unit(space.dot(current, f.up) / 6);
    out[CurrentForward] = signed_unit(space.dot(current, f.north) / 6);
    out[AirRouteKnown] = o.air.verified;
    if (o.air.verified) {
        out[AirRouteSeconds] = unit(o.air.seconds / 180);
        out[BreathMargin] = signed_unit((o.breath.remaining - o.air.seconds) / 180);
        out[AirRouteAge] = unit(o.air.age / 10);
    }
    out[FatigueFraction] = unit(o.breath.fatigue_remaining / r.fatigue_seconds);
    out[FatigueRegion] = r.fatigue_enabled && o.exposure.fatigue_region;
    out[HoldingBreath] = holding;
    return out;
}
std::array<float, 4> encode_contact(const PublicContact &c) {
    if (!c.visible) return {};
    return {1, static_cast<float>(c.swimming), static_cast<float>(c.mouth_submerged), static_cast<float>(c.water_walking)};
}
RouteAssessment assess_route(std::span<const Leg> legs, const Capabilities &caps,
                             Breath breath, double reserve, const Rules &r) {
    validate(r, {}, caps);
    if (!std::isfinite(reserve) || reserve < 0) throw std::invalid_argument("invalid air reserve");
    // Validate the initial state even for an empty route.
    advance_breath(breath, {}, caps, 0, r);
    RouteAssessment out;
    out.minimum_breath = breath.remaining;
    for (const auto &leg : legs) {
        if (!std::isfinite(leg.intrinsic_metres) || leg.intrinsic_metres < 0 ||
            !std::isfinite(leg.current_along) || !std::isfinite(leg.current_across) || leg.current_across < 0)
            throw std::invalid_argument("invalid water route leg");
        if (!leg.geometry_verified) {
            out.known = out.traversable = out.breath_safe = false;
            break;
        }
        if (leg.swimming && !caps.can_swim) {
            out.traversable = out.breath_safe = false;
            break;
        }
        double speed = caps.run_speed;
        if (leg.swimming) {
            const double swim = caps.run_speed * r.swim_ratio * caps.swim_multiplier;
            // Maintaining the route requires cancelling the cross current.
            speed = leg.current_across >= swim ? 0 :
                std::sqrt(swim * swim - leg.current_across * leg.current_across) + leg.current_along;
        }
        if (speed <= .001 && leg.intrinsic_metres > 0) {
            out.traversable = out.breath_safe = false;
            break;
        }
        double seconds = leg.intrinsic_metres == 0 ? 0 : leg.intrinsic_metres / speed;
        out.travel_seconds += seconds;
        const bool holds = leg.mouth_submerged && !leg.breathable_pocket && !caps.water_breathing;
        if (holds) out.underwater_seconds += seconds;
        const Exposure ex{leg.mouth_submerged, leg.breathable_pocket, leg.fatigue_region};
        // The domain timer accepts bounded batches. Long routes remain bounded
        // by input leg count and elapsed duration, without one loop per tick.
        if (seconds > 3600) {
            out.traversable = out.breath_safe = false;
            break;
        }
        const auto result = advance_breath(breath, ex, caps, seconds, r);
        out.minimum_breath = std::min(out.minimum_breath, breath.remaining);
        out.damage_max_health_fraction += result.damage_max_health_fraction;
        if ((holds && breath.remaining < reserve) || result.damage_max_health_fraction > 0)
            out.breath_safe = false;
    }
    out.remaining_breath = breath.remaining;
    out.remaining_fatigue = breath.fatigue_remaining;
    return out;
}
Advice air_advice(const OwnObservation &o, double reserve, const Rules &r) {
    validate(r, {}, o.capabilities);
    air_check(o.air);
    if (!std::isfinite(reserve) || reserve < 0 || !std::isfinite(o.breath.remaining))
        throw std::invalid_argument("invalid air advice");
    if (!o.exposure.mouth_wet || o.exposure.breathable_pocket || o.capabilities.water_breathing) return {};
    Advice out;
    out.urgency = std::clamp(1 - o.breath.remaining / (r.breath_seconds * r.low_breath_fraction), 0., 1.);
    if (o.air.verified && o.breath.remaining < o.air.seconds + reserve) out.urgency = 1;
    out.seek_known_air = out.urgency > 0 && o.air.verified;
    // Unknown roof/route does not imply that straight upward is clear.
    out.suggested_vertical = out.seek_known_air && o.capabilities.can_swim ? o.air.first_step_vertical * out.urgency : 0;
    return out;
}
double environmental_reward(const BreathResult &r) {
    return -r.damage_max_health_fraction;
}
} // namespace curved::water::ai
