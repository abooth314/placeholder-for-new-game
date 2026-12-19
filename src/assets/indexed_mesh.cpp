#include "assets/indexed_mesh.hpp"
#include <array>
#include <bit>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace curved {
namespace {
static_assert(sizeof(Vertex) == 15 * sizeof(std::uint32_t));
using Key = std::array<std::uint32_t, 15>;
struct Hash {
    std::size_t operator()(const Key &key) const noexcept {
        std::uint64_t value = 14695981039346656037ULL;
        for (auto word : key) {
            value ^= word;
            value *= 1099511628211ULL;
        }
        return static_cast<std::size_t>(value);
    }
};
} // namespace

IndexedMesh index_mesh(std::span<const Vertex> vertices) {
    if (vertices.size() % 3 || vertices.size() > std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("An indexed mesh needs a bounded list of complete triangles");
    IndexedMesh result;
    result.vertices.reserve(vertices.size() / 2);
    result.indices.reserve(vertices.size());
    std::unordered_map<Key, std::uint32_t, Hash> seen;
    seen.reserve(vertices.size() / 2);
    for (const auto &vertex : vertices) {
        const auto [entry, inserted] = seen.try_emplace(std::bit_cast<Key>(vertex),
                                                       static_cast<std::uint32_t>(result.vertices.size()));
        if (inserted) result.vertices.push_back(vertex);
        result.indices.push_back(entry->second);
    }
    return result;
}
} // namespace curved
