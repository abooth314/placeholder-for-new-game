#pragma once
#include "world/objects.hpp"
#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace curved {
// A broad phase for fixed objects and a bounded set of moving platforms. Pointees must stay at stable addresses
// until the next rebuild. enabled may change without rebuilding; disabled entries
// are filtered during query and support sampling.
class StructureIndex {
  public:
    explicit StructureIndex(double cell_metres = 6);
    StructureIndex(const Terrain &terrain, const std::vector<const WorldObject *> &objects,
                   double cell_metres = 6);
    // physical_only ignores visual/pick bounds and objects without a collider or
    // support. Tight projected shape bounds retain thin trunks and stacked floors.
    void rebuild(const Terrain &terrain, const std::vector<const WorldObject *> &objects,
                 bool physical_only = false);
    void clear();
    // Conservative candidates for an ambient metric ball. A capsule specified by
    // its feet must include its height in radius, or use an enclosing body sphere.
    // Work depends on visited buckets/candidates, never on all retained objects.
    std::vector<const WorldObject *> query(h3::Vec point, double radius) const;
    struct QueryWindow {
        double min_x = 0, max_x = 0, min_z = 0, max_z = 0;
        double min_t = -1, max_t = 1;
    };
    // The identical per-point projected test, without bucket collection or
    // allocation, for filtering an already conservative candidate set.
    QueryWindow query_window(h3::Vec point, double radius) const;
    bool may_overlap(const WorldObject &object, const QueryWindow &window) const;
    struct RayCandidate {
        const WorldObject *object;
        double enter, exit; // Fractions on the projected Klein segment.
    };
    // H3 only. The projected geodesic is straight and its fractions bound
    // the part where the expanded structure can touch a sight probe.
    std::vector<RayCandidate> ray_candidates(h3::Vec from, h3::Vec to, double radius) const;
    std::vector<QueryWindow> sight_bounds(double radius) const;
    SightCoverage sight_coverage(const SightVolume &from, const SightVolume &to) const;
    std::size_t object_count() const {
        return objects_.size();
    }
    std::size_t bucket_count() const {
        return buckets_.size();
    }

  private:
    struct Bounds {
        const WorldObject *object;
        double min_x, max_x, min_z, max_z;
        double min_t = -1, max_t = 1;
    };
    double expanded_radius(double radius) const;
    Bounds current_bounds(const Bounds &retained) const;
    std::vector<std::size_t> bucket_candidates(const QueryWindow &window) const;
    h3::Space space_;
    double cell_metres_, cell_ = .125;
    double max_log_extent_ = 0;
    bool physical_only_ = false;
    std::vector<Bounds> objects_;
    std::vector<std::size_t> kinematic_;
    std::unordered_map<const WorldObject *, std::size_t> object_ids_;
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> buckets_;
};

struct StructureSupport {
    h3::Vec point;
    // Physical parameter derivatives d(point)/d(local x,z), represented as
    // native tangent vectors at point. Their lengths include ramp/curvature scale.
    h3::Vec tangent_x, tangent_z, normal;
    std::size_t surface = 0;
};
struct SupportRiseRange {
    h3::Vec previous;
    double minimum_rise = 0, maximum_rise = 0;
};
// Return every authored floor/ramp intersecting the desired normal ray, ordered
// by normal height. The caller owns step, slope, headroom and lifecycle admission.
// inset=0 preserves continuity across touching ramp/landing patches. A positive
// inset shrinks each patch separately and is appropriate only for exposed edges.
std::vector<StructureSupport> structure_support_samples(const WorldObject &object, const h3::Space &space,
                                                        h3::Vec desired, double inset = 0);
std::vector<h3::Vec> structure_supports(const WorldObject &object, const h3::Space &space, h3::Vec desired,
                                        double inset = 0, const SupportRiseRange *admission = nullptr);
} // namespace curved
