#pragma once
#include "math/hyperbolic.hpp"
#include "world/sight_bounds.hpp"
#include <cstdint>
#include <vector>

namespace curved {
class StructureIndex;
class Terrain;

// Sparse symmetric table of visibility between 3D chart cells. Each answer
// applies to every native geodesic between the two volumes.
class SightTable {
  public:
    struct Result {
        SightCoverage terrain = SightCoverage::Unknown;
        SightCoverage structures = SightCoverage::Unknown;
        bool blocked() const {
            return terrain == SightCoverage::Blocked || structures == SightCoverage::Blocked;
        }
        bool clear() const {
            return terrain == SightCoverage::Clear && structures == SightCoverage::Clear;
        }
    };
    Result lookup(const h3::Space &, h3::Vec from, h3::Vec to, std::uint64_t revision) const;
    void queue(const h3::Space &, h3::Vec from, h3::Vec to, std::uint64_t revision);
    void compile(const Terrain &, const StructureIndex &, std::uint64_t revision, std::uint64_t tick);
    std::size_t compiled() const { return compiled_; }

  private:
    struct Flags {
        std::uint8_t terrain_clear = 0, terrain_blocked = 0;
        std::uint8_t structures_clear = 0, structures_blocked = 0, structures_checked = 0;
    };
    Result lookup(std::uint64_t key, std::uint64_t revision) const;
    bool queue(std::uint64_t key, std::uint64_t revision);
    std::vector<std::uint64_t> keys_;
    std::vector<Flags> flags_;
    std::vector<std::uint64_t> pending_;
    std::uint64_t structure_revision_ = 0;
    std::size_t compiled_ = 0;
};
} // namespace curved
