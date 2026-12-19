#pragma once
#include <array>
#include <string_view>

namespace curved {
enum class AbilitySlot : unsigned { RightBumper, LeftBumper, BothBumpers, Count };
inline constexpr unsigned extra_ability_slots = static_cast<unsigned>(AbilitySlot::Count);
inline constexpr std::array<std::string_view, extra_ability_slots> ability_slot_names{
    "right_bumper", "left_bumper", "both_bumpers"};
} // namespace curved
