#pragma once
#include <array>
#include <chrono>
#include <cstdint>

namespace curved {
struct NativeTiming {
    std::uint64_t calls = 0;
    double microseconds = 0;
    bool enabled = false;
};
struct NativeCpuProfile {
    NativeTiming planning, routing, graph_build, connectors, search;
    NativeTiming bot_observe, bot_invoke, bot_push, bot_validate;
    NativeTiming bot_self, bot_contacts, bot_contact_sight, bot_objects, bot_projectiles;
    NativeTiming static_segments, static_collision, body_collision;
    NativeTiming support_queries, support_admission, support_validation;
    NativeTiming movement, terrain_movement, structure_movement, combat;
    NativeTiming adaptive_combat, combat_contacts, combat_contact_sight, combat_environment, combat_learner;
    NativeTiming terrain_route_advice;
    NativeTiming combat_sight_prepare, combat_sight_submit, combat_sight_read;
    std::uint64_t body_pairs = 0, terrain_nodes_reused = 0, terrain_edges_reused = 0;
    std::uint64_t static_segment_cache_hits = 0;
    std::uint64_t actor_support_hits = 0, actor_support_misses = 0;
    std::uint64_t combat_sight_cache_hits = 0, terrain_route_cache_hits = 0;
    bool enabled = false;
    void set_enabled(bool value) {
        enabled = value;
        for (auto *slice : std::array{&planning, &routing, &graph_build, &connectors, &search,
                                      &bot_observe, &bot_invoke, &bot_push, &bot_validate,
                                      &bot_self, &bot_contacts, &bot_contact_sight, &bot_objects, &bot_projectiles,
                                      &static_segments, &static_collision, &body_collision,
                                      &support_queries, &support_admission, &support_validation,
                                      &movement, &terrain_movement, &structure_movement, &combat,
                                      &adaptive_combat, &combat_contacts, &combat_contact_sight,
                                      &combat_environment, &combat_learner, &combat_sight_prepare, &combat_sight_submit,
                                      &combat_sight_read, &terrain_route_advice})
            slice->enabled = value;
    }
};
// Observer-only cumulative CPU slices. Nested slices intentionally overlap;
// counts and time never select gameplay outcomes or enter the replay digest.
class ScopedNativeTiming {
  public:
    explicit ScopedNativeTiming(NativeTiming &timing)
        : timing_(timing), enabled_(timing.enabled) {
        ++timing_.calls;
        if (enabled_)
            started_ = std::chrono::steady_clock::now();
    }
    ~ScopedNativeTiming() {
        if (enabled_)
            timing_.microseconds +=
                std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started_).count();
    }
    ScopedNativeTiming(const ScopedNativeTiming &) = delete;
    ScopedNativeTiming &operator=(const ScopedNativeTiming &) = delete;

  private:
    NativeTiming &timing_;
    std::chrono::steady_clock::time_point started_{};
    bool enabled_;
};
} // namespace curved
