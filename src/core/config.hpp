#pragma once
#include <cstddef>
#include <numbers>

namespace curved {
inline constexpr std::size_t default_faction_count = 5, max_factions = 12;
constexpr double faction_angle(int faction, std::size_t count = default_faction_count) {
    return 2 * std::numbers::pi * (.125 + static_cast<double>(faction) / count);
}
} // namespace curved
