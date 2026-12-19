#pragma once
#include "ai/autonomous_policy.hpp"
#include "sim/weapon.hpp"

namespace curved::combat_ai::field {
// A weapon's configured range can be nonzero on an unarmed body. Keep the
// observed nominal reach for tracking but identify an actionable threat to
// the planner using only this contact's measured capabilities.
inline float attack_reach(float measured,unsigned capabilities) {
    constexpr auto attacks=unsigned(Capability::Melee)|unsigned(Capability::Projectile)|
        unsigned(Capability::Heal)|unsigned(Capability::Siege)|unsigned(Capability::Judgment)|
        unsigned(Capability::Rune);
    return (capabilities&attacks)?measured:0.f;
}
// AutoDrawing is elapsed time in ANY weapon phase. Recovery and follow-through
// cannot be treated as interruptible preparations.
inline bool preparing_attack(const std::array<float,autonomous_object_values> &row) {
    const auto phase=row[AutoStateBegin+2];
    return row[AutoWindupLeft]>0 || (row[AutoDrawing]>.05f &&
        (phase==float(WeaponPhase::Draw) || phase==float(WeaponPhase::Load) ||
         phase==float(WeaponPhase::Charge)));
}
} // namespace curved::combat_ai::field
