#pragma once
#include "core/ground_effect.hpp"
#include "sim/entities.hpp"
#include <cstddef>

namespace curved {
inline constexpr double rune_mana = 24, rune_range = 16, rune_arm_time = .7, rune_lifetime = 75;
inline constexpr double rune_trigger_radius = 3., rune_blast_radius = 4.;
inline constexpr double combat_rune_hold_time = 3.;

struct RuneSite {
    h3::Vec position;
    Handle support{};
    std::size_t patch = 0;
};

struct RunePreview {
    std::optional<h3::Vec> hit;
    std::optional<RuneSite> footing;
    bool fits = false;
};

struct GroundRune {
    RuneSite site;
    RefId caster;
    int faction;
    double arms_at, expires_at, damage;
    combat_ai::Credit learning_credit{};
    GroundEffectId instance = 0;
};
} // namespace curved
