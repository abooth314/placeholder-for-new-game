#pragma once
#include <cstdint>

namespace curved {
using GroundEffectId = std::uint64_t;
enum class GroundEffectType : unsigned { None = 0, Rune = 1, Swiftness = 2, Renewal = 3, Fury = 4, Consecration = 5 };

struct GroundEffectTag {
    GroundEffectType type = GroundEffectType::None;
    double trigger_radius = 0;
};
} // namespace curved
