#pragma once
#include "water.hpp"
#include <array>
#include <span>

namespace curved::water::ai {
// Standalone schema. Do not append to a live checkpoint without a versioned
// CPU/GPU/replay migration. Unknown observations always have an explicit mask.
inline constexpr unsigned schema_version = 1;
enum Feature : unsigned {
    Swimming, MouthWet, BreathFraction, WaterBreathing, CanSwim, WaterWalking,
    FeetDepth, MouthDepth, WaterDepth, SpeedRatio, CurrentRight, CurrentUp, CurrentForward,
    AirRouteKnown, AirRouteSeconds, BreathMargin, FatigueFraction, FatigueRegion,
    AirRouteAge, HoldingBreath, Features
};
inline constexpr std::array<const char *, Features> feature_names{
    "swimming", "mouth_wet", "breath_fraction", "water_breathing", "can_swim", "water_walking",
    "feet_depth_20m", "mouth_depth_20m", "water_depth_20m", "swim_speed_ratio_4x",
    "current_right_6mps", "current_up_6mps", "current_forward_6mps",
    "air_route_known", "air_route_time_180s", "breath_margin_180s", "fatigue_fraction",
    "fatigue_region", "air_route_age_10s", "holding_breath"};
struct AirRoute {
    bool verified = false;
    double seconds = 0, age = 0;
    double first_step_vertical = 0; // Actual verified route direction; roofs may require a lateral exit.
};
struct OwnObservation {
    Mode mode = Mode::Dry;
    Immersion immersion;
    Breath breath;
    Capabilities capabilities;
    Exposure exposure;
    h3::Vec feet = h3::origin(), current{};
    double yaw = 0;
    AirRoute air;
};
std::array<float, Features> encode_own(const h3::Space &space, const OwnObservation &obs,
                                      const Rules &rules = {});
struct PublicContact {
    bool visible = false, swimming = false, mouth_submerged = false, water_walking = false;
};
// No enemy breath, route, capabilities, or hidden depth is disclosed.
std::array<float, 4> encode_contact(const PublicContact &contact);

struct Leg {
    double intrinsic_metres = 0;
    bool swimming = false, mouth_submerged = false, breathable_pocket = false;
    bool fatigue_region = false, geometry_verified = true;
    // Components along/across a verified route's local physical direction.
    double current_along = 0, current_across = 0;
};
struct RouteAssessment {
    bool known = true, traversable = true, breath_safe = true;
    double travel_seconds = 0, underwater_seconds = 0;
    double remaining_breath = 0, minimum_breath = 0, remaining_fatigue = 0;
    double damage_max_health_fraction = 0;
};
RouteAssessment assess_route(std::span<const Leg> legs, const Capabilities &caps,
                             Breath initial, double reserve_seconds = 5, const Rules &rules = {});
struct Advice {
    double urgency = 0, suggested_vertical = 0;
    bool seek_known_air = false;
};
// Optional scripted policy advice; never changes commands, masks learned
// actions, selects a hidden route, or overrides a human/learned controller.
Advice air_advice(const OwnObservation &obs, double reserve_seconds = 5, const Rules &rules = {});
double environmental_reward(const BreathResult &result);
} // namespace curved::water::ai
