#pragma once
#include "assets/mesh.hpp"
#include <cstdint>
#include <span>

namespace curved {
struct IndexedMesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};
// Only byte-identical attributes share an index. Triangle order, hard normals,
// material/opacity boundaries, motion and procedural coordinates remain exact.
IndexedMesh index_mesh(std::span<const Vertex> vertices);
} // namespace curved
