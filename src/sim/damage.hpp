#pragma once
#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace curved {
enum class DamageType { Normal, Blade, Pierce, Siege, Arcane };
enum class ArmorType { Unarmored, Light, Medium, Heavy, Fortified };

inline constexpr std::array<std::string_view, 5> damage_types{"normal", "blade", "pierce", "siege", "arcane"};
inline constexpr std::array<std::string_view, 5> armor_types{"unarmored", "light", "medium", "heavy", "fortified"};

template <typename Type, std::size_t N>
constexpr std::optional<Type> combat_type(std::string_view name, const std::array<std::string_view, N> &names) {
    for (std::size_t i = 0; i < N; ++i)
        if (name == names[i])
            return static_cast<Type>(i);
    return {};
}
constexpr double damage_factor(DamageType attack, ArmorType armor) {
    // Damage types compose with the attack primitive. Columns follow armor_types.
    constexpr double table[damage_types.size()][armor_types.size()] = {
        {1, 1, 1, 1, 1},
        {1.10, 1.00, 1.25, .85, .55},
        {1.25, 1.35, .80, .75, .55},
        {1.00, .85, .90, 1.15, 1.75},
        {1.00, 1.00, .90, 1.30, .60}};
    return table[static_cast<std::size_t>(attack)][static_cast<std::size_t>(armor)];
}
inline constexpr std::array<const char *, 5> armor_impact_sounds{
    "core:hit_flesh", "core:hit_leather", "core:hit_mail", "core:hit_plate", "core:hit_fortified"};
} // namespace curved
