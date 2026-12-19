#pragma once
#include <cstddef>
namespace curved::limits {
inline constexpr std::size_t actors = 384, projectiles = 128, effects = 256, events = 128, squads = 64;
inline constexpr std::size_t animals = 32;
inline constexpr std::size_t squad_members = 12, observations = 24, lua_plans_per_tick = 16;
inline constexpr std::size_t corpses = 96, runes = 96;
inline constexpr std::size_t combat_texts = 96;
inline constexpr unsigned route_starts_per_tick = 8, route_edges_per_tick = 14000, route_sweep_work_per_tick = 220;
inline constexpr double step = 1.0 / 30;
inline constexpr unsigned combat_grace_ticks = 150; // Five seconds of simulation time.
inline constexpr unsigned combat_commitment_ticks = 30;
inline constexpr double projectile_threat_seconds = .85;
inline constexpr unsigned health_regen_delay_ticks = 150; // Five seconds at 30 Hz.
inline constexpr unsigned mount_cast_ticks = 90, indoor_dismount_ticks = 90, dazed_ticks = 120;
inline constexpr double mount_speed_factor = 2, dazed_speed_factor = .5;
inline constexpr double body_gravity = 14, terminal_fall_speed = 30;
inline constexpr double safe_fall_height = 8, fall_damage_scale = .18;
inline constexpr unsigned max_catchup = 12;
} // namespace curved::limits
