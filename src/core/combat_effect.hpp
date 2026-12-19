#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace curved {
using CombatEffectId = std::uint32_t;
inline constexpr unsigned combat_effect_data_values = 2;
inline constexpr CombatEffectId ward_effect = 1, aegis_effect = 2, judgment_effect = 3, healing_absorb_effect = 4;
inline constexpr CombatEffectId sneak_effect = 5, vanish_effect = 6, summoned_effect = 7;
inline constexpr CombatEffectId renew_effect = 8, mending_effect = 9, sacrifice_effect = 10;
inline constexpr CombatEffectId sap_effect = 11, frost_nova_effect = 12, concussive_effect = 13, glory_effect = 14;
inline constexpr CombatEffectId dazed_effect = 15;
inline constexpr CombatEffectId first_custom_effect = 256;

struct CombatEffect {
    CombatEffectId id = 0;
    std::uint64_t expires = 0; // Simulation tick. Zero is permanent.
    unsigned stacks = 1;
    std::array<double, combat_effect_data_values> data{};
    std::uint64_t source = 0; // Actor reference. Zero is an unsourced effect.
    // Immutable catalog identity. Numeric observation IDs and the two observed
    // values retain their existing meaning; scheduler state is not model input.
    std::string_view definition_id{}, ability_id{};
    std::uint64_t next_pulse = 0;
    double modifier_factor = -1; // Optional authored multiplier override, outside the model layout.

    bool active(std::uint64_t tick) const {
        return id != 0 && (expires == 0 || expires > tick);
    }
};

inline constexpr CombatEffectId generated_effect_bit = 0x80000000U;
} // namespace curved
