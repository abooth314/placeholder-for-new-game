#pragma once
#include "content/catalog.hpp"
#include <vector>
namespace curved {
struct Vertex {
    float x, y, z, nx, ny, nz, r, g, b, tint, motion, finish, opacity;
    float u = 0, v = 0;
};
enum class MeshDetail { Full, Reduced, Coarse };
// Tessellation only: all recipe parts, materials and primitive outlines remain.
constexpr float mesh_triangle_edge(MeshDetail detail) {
    return detail == MeshDetail::Full ? 3.2f : detail == MeshDetail::Reduced ? 6.4f : 12.8f;
}
std::vector<Vertex> evaluate_mesh(const VisualRecipe &recipe, MeshDetail detail = MeshDetail::Full);
} // namespace curved
