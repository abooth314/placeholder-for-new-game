#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace curved::gulch {
struct Battlefield;
struct ReferenceTree {
    std::uint32_t source_id;
    const char *visual;
    double west, north, yaw, scale, trunk_radius;
    bool stump;
    double source_ground_delta;
};
struct TreeDecision {
    std::uint32_t source_id;
    const char *reason;
    std::size_t prop_index;
};
std::span<const ReferenceTree> reference_tree_layout();
std::vector<TreeDecision> place_reference_trees(Battlefield &field);
} // namespace curved::gulch
