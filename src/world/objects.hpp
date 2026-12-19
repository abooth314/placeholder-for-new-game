#pragma once
#include "content/catalog.hpp"
#include "core/ground_effect.hpp"
#include "sim/entities.hpp"
#include <algorithm>
#include <optional>
namespace curved {
enum class ObjectKind { Actor, Fortress, Prop };
struct ObjectInfo {
    Handle handle;
    ObjectKind kind;
    std::string base, name;
    h3::Vec position;
    double yaw = 0, radius = 0, height = 0;
    int faction = -1;
    double health = 0, max_health = 0;
};
struct Collider {
    // Authored physical tangent-space bounds. Box and vertical cylinder.
    std::array<double, 3> center, half;
    bool round = false;
    bool pitched = false;
    AcousticMaterial material = AcousticMaterial::Stone;
    bool walkable_roof = false;
    bool stair_landing = false; // Solid box whose top joins an authored stair.
    int stair_ramp = -1; // Index into the authored walk surfaces for a tread box.
    bool operator==(const Collider &) const = default;
};
struct WalkSurface {
    // A zero-thickness support plane in the object's physical log frame.
    // y=center[1]+rise_x*(x-center[0])+rise_z*(z-center[2]).
    // half[0]/half[2] bound its footprint; half[1] does not add thickness.
    std::array<double, 3> center{}, half{};
    double rise_x = 0, rise_z = 0;
    AcousticMaterial material = AcousticMaterial::Stone;
    bool operator==(const WalkSurface &) const = default;
};
struct GeometryBounds {
    double min_x = 0, max_x = 0, min_z = 0, max_z = 0;
    bool bounded = false;
    double min_y = 0, max_y = 0;
    double min_t = 0, max_t = 0;
};
struct SurfaceGeometry {
    WalkSurface source{};
    double inset = 0, bound = 0, tolerance = 0;
    double minimum_height = 0, maximum_height = 0, height_stretch = 0;
    GeometryBounds projected;
    bool valid = false, height_bounded = false;
};
struct ColliderGeometry {
    Collider source{};
    double bound = 0;
    GeometryBounds projected;
    bool valid = false;
};
struct ObjectGeometry {
    h3::Vec position{};
    double yaw = 0, scale = 0, curvature = 0, normal_height = 0;
    h3::Frame frame{};
    h3::Geometry metric = h3::Geometry::Hyperbolic;
    bool valid = false;
    std::vector<SurfaceGeometry> surfaces;
    std::vector<ColliderGeometry> colliders;
    // Derived-work receipts change only on a cache miss, never gameplay state.
    std::uint64_t frame_builds = 0, surface_builds = 0, collider_builds = 0;
};
struct PropPlacement {
    std::string visual, name;
    h3::Vec position;
    double yaw = 0, scale = 1;
    int faction = -1;
    bool enabled = true;
    GroundEffectTag ground_effect{};
    bool kinematic = false;
};
struct WorldObject {
    Handle handle;
    std::string base, name;
    h3::Vec position;
    double yaw = 0, scale = 1, radius = 0, height = 0;
    int faction = -1;
    std::vector<Collider> colliders;
    std::vector<Collider> pick_shapes;
    double collision_bound = 0;
    std::vector<WalkSurface> walk_surfaces{};
    bool enabled = true;
    // Value-owned so copied test/authored objects never share mutable cache state.
    mutable ObjectGeometry geometry{};
    GroundEffectTag ground_effect{};
    GroundEffectId ground_effect_instance = 0;
    bool kinematic = false, damageable = false;
    double health = 0, max_health = 0;
};
const h3::Frame &object_frame(const WorldObject &object, const h3::Space &space);
const SurfaceGeometry &surface_geometry(const WorldObject &object, const h3::Space &space,
                                        std::size_t surface, double inset = 0);
const ColliderGeometry &collider_geometry(const WorldObject &object, const h3::Space &space,
                                          std::size_t collider);
void prepare_object_geometry(const WorldObject &object, const h3::Space &space);
std::vector<Collider> recipe_colliders(const VisualRecipe &recipe, double scale);
std::vector<WalkSurface> recipe_walk_surfaces(const VisualRecipe &recipe, double scale);
std::optional<double> collider_extent(const std::vector<Collider> &shapes);
h3::Vec closest_body_point(const WorldObject &object, const h3::Space &space, h3::Vec from);
bool object_overlap(const WorldObject &object, const h3::Space &space, h3::Vec feet, double radius,
                    double height, bool picking = false, AcousticMaterial *material = nullptr);
bool object_body_overlap(const WorldObject &object, const h3::Space &space, h3::Vec feet, double radius,
                         double height, bool airborne = false);
// World placements retain collision_bound from their immutable solid shape set.
bool placed_object_overlap(const WorldObject &object, const h3::Space &space, h3::Vec feet, double radius,
                           double height, bool body, bool airborne);
inline double body_step_clearance(double radius) {
    // Retain the small-body policy exactly. Large vehicle capsules need
    // proportionate lower-body clearance while straddling a grade; support
    // admission still owns the unchanged physical step/rise limit.
    return std::min(.65, radius * .5 + .04) + std::max(0., radius - 1.3) * .5;
}
h3::Vec light_position(const WorldObject &object, const h3::Space &space, const VisualRecipe::Light &light);
} // namespace curved
