#pragma once
#include "sim/entities.hpp"

namespace curved {
inline constexpr double ward_time = 6., ward_recovery = 4., ward_recast = 8.;
inline double ward_mana_cost(const AttackDef &attack) { return std::max(6., attack.mana_cost * 1.25); }
inline bool ward_capable(const UnitDef &unit, const AttackDef &attack) {
    return attack.mode == AttackMode::Heal && unit.mana > 0 && !unit.has(Capability::Shield) &&
           !unit.has(Capability::Rune) && !unit.has(Capability::Sneak) && !unit.has(Capability::Judgment);
}
inline constexpr double aegis_health = 52, aegis_time = 4., aegis_recovery = 2.6, aegis_reach = 3.5, aegis_mana = 24;
inline constexpr double judgment_range = 10., judgment_mana = 18., judgment_cooldown = 7., judgment_damage = 16.;
inline constexpr double judgment_slow = .65;
inline constexpr std::uint64_t judgment_slow_ticks = 90;
inline constexpr char judgment_modifier[] = "core:judgment";
inline constexpr double sneak_speed = .75, sneak_crouch = .28, sneak_opening_multiplier = 3.;
inline constexpr unsigned arrow_shield_memory_ticks = 9;

enum class StealthExposure { Hidden, Searching, NearDetection, Spotted };
struct DetectionThreat {
    Handle observer;
    StealthExposure exposure = StealthExposure::Hidden;
    unsigned spotters = 0;
};
} // namespace curved
