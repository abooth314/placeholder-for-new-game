#include "assets/mesh.hpp"
#include "assets/indexed_mesh.hpp"
#include "view/mesh_lod.hpp"
#include "view/terrain_visibility.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

namespace {
using namespace curved;
using Point = std::array<double, 3>;
void check(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
}
Point point(const Vertex &v) { return {v.x, v.y, v.z}; }
Point subtract(Point a, Point b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point cross(Point a, Point b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double dot(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
using Material = std::array<float, 6>;
std::map<Material, double> areas(const std::vector<Vertex> &mesh) {
    std::map<Material, double> result;
    for (std::size_t i = 0; i < mesh.size(); i += 3) {
        const auto &v = mesh[i];
        const auto n = cross(subtract(point(mesh[i + 1]), point(v)), subtract(point(mesh[i + 2]), point(v)));
        result[{v.r, v.g, v.b, v.tint, v.finish, v.opacity}] += .5 * std::sqrt(dot(n, n));
    }
    return result;
}
bool ray_hits(const std::vector<Vertex> &mesh, Point origin) {
    constexpr Point direction{0, 0, -1};
    for (std::size_t i = 0; i < mesh.size(); i += 3) {
        const auto a = point(mesh[i]);
        const auto e1 = subtract(point(mesh[i + 1]), a), e2 = subtract(point(mesh[i + 2]), a);
        const auto p = cross(direction, e2);
        const double det = dot(e1, p);
        if (std::abs(det) < 1e-10) continue;
        const auto t = subtract(origin, a);
        const double u = dot(t, p) / det;
        const auto q = cross(t, e1);
        const double v = dot(direction, q) / det, distance = dot(e2, q) / det;
        if (u >= -1e-9 && v >= -1e-9 && u + v <= 1. + 1e-9 && distance >= 0.) return true;
    }
    return false;
}
void geometry() {
    VisualRecipe recipe;
    recipe.id = "test:doorway";
    recipe.parts = {
        {Primitive::Box, {-6, 3, 0}, {8, 6, .6f}, {.5f, .4f, .3f}},
        {Primitive::Box, {6, 3, 0}, {8, 6, .6f}, {.5f, .4f, .3f}},
        {Primitive::Box, {0, 5, 0}, {4, 2, .6f}, {.5f, .4f, .3f}},
        {Primitive::Roof, {0, 6, 0}, {24, 7, 14}, {.3f, .4f, .5f}}
    };
    recipe.parts.back().lining_color = std::array{.2f, .15f, .1f};
    recipe.parts.front().finish = Finish::Masonry;
    recipe.parts[1].opacity = .6f;
    const auto original = evaluate_mesh(recipe), full = evaluate_mesh(recipe, MeshDetail::Full);
    check(original.size() == full.size() && std::memcmp(original.data(), full.data(), full.size() * sizeof(Vertex)) == 0,
          "Default evaluation must retain the full-detail mesh bytes");
    const auto full_areas = areas(full);
    std::size_t previous = full.size();
    for (const auto detail : {MeshDetail::Full, MeshDetail::Reduced, MeshDetail::Coarse}) {
        const auto mesh = evaluate_mesh(recipe, detail);
        check(!mesh.empty() && mesh.size() % 3 == 0 && mesh.size() <= previous,
              "Mesh tiers must retain complete triangles and reduce work monotonically");
        if (detail != MeshDetail::Full) check(mesh.size() < previous, "Large scenery must have real coarser meshes");
        previous = mesh.size();
        const auto reduced_areas = areas(mesh);
        const auto indexed = index_mesh(mesh);
        check(indexed.indices.size() == mesh.size() && indexed.vertices.size() < mesh.size(),
              "Indexed scenery must share vertices without changing the triangle stream");
        for (std::size_t i = 0; i < mesh.size(); ++i)
            check(indexed.indices[i] < indexed.vertices.size() &&
                      std::memcmp(&mesh[i], &indexed.vertices[indexed.indices[i]], sizeof(Vertex)) == 0,
                  "Expanding every index must reproduce every original vertex attribute byte");
        check(reduced_areas.size() == full_areas.size(), "Every material and opacity must survive LOD");
        for (const auto &[material, area] : full_areas)
            check(std::abs(reduced_areas.at(material) - area) < 2e-4 * std::max(1., area),
                  "Tessellation must preserve the area of every authored material");
        check(!ray_hits(mesh, {0, 1, 5}) && ray_hits(mesh, {4, 1, 5}),
              "A doorway must stay open while its adjoining walls remain present at every tier");
        for (const auto &v : mesh)
            check(std::isfinite(v.x + v.y + v.z + v.nx + v.ny + v.nz), "LOD vertices and normals must be finite");
        std::cout << "Doorway tier " << static_cast<unsigned>(detail) << ": " << mesh.size() / 3 << " triangles\n";
    }
}
void attribute_seams() {
    const Vertex a{0, 0, 0, 0, 1, 0, .5f, .4f, .3f, 0, 0, 0, 1};
    const Vertex b{1, 0, 0, 0, 1, 0, .5f, .4f, .3f, 0, 0, 0, 1};
    const Vertex c{1, 0, 1, 0, 1, 0, .5f, .4f, .3f, 0, 0, 0, 1};
    const Vertex d{0, 0, 1, 0, 1, 0, .5f, .4f, .3f, 0, 0, 0, 1};
    const std::vector<Vertex> quad{a, b, c, a, c, d};
    check(index_mesh(quad).vertices.size() == 4, "A planar quad must reuse its shared corner work");
    for (const auto attribute : {&Vertex::nx, &Vertex::r, &Vertex::tint, &Vertex::motion,
                                 &Vertex::finish, &Vertex::opacity, &Vertex::u, &Vertex::v}) {
        auto seam = quad;
        seam[3].*attribute += .125f;
        const auto indexed = index_mesh(seam);
        check(indexed.indices[0] != indexed.indices[3] && indexed.vertices.size() == 5,
              "Sharing must preserve normal, material, opacity, motion and UV seams");
    }
    check(index_mesh({}).indices.empty(), "An empty mesh must need no index resources");
}
void selection() {
    Camera camera;
    camera.space = h3::Space(48);
    const MeshLodView high(camera, 900, Detail::High), half(camera, 450, Detail::High);
    const std::array<double, 4> center{std::cosh(2.), 0, 0, std::sinh(2.)};
    const auto error = high.pixel_error(center, 4, 6.4);
    check(error > 0 && std::abs(half.pixel_error(center, 4, 6.4) * 2 - error) < 1e-12,
          "LOD error must scale with actual scene resolution");
    camera.fov *= .5;
    check(MeshLodView(camera, 900, Detail::High).pixel_error(center, 4, 6.4) > error * 1.9,
          "Zooming in must restore additional detail");
    check(high.pixel_error(center, 4, 12.8) > error * 3.99,
          "Curved projection error must grow quadratically with edge length");
    double previous = std::numeric_limits<double>::infinity();
    for (double distance : {20., 40., 80., 160., 320.}) {
        const double r = distance / 48.;
        const auto current = high.pixel_error({std::cosh(r), 0, 0, std::sinh(r)}, 4, 6.4);
        check(current < previous, "Distant scenery must require less tessellation");
        previous = current;
    }
    check(std::isinf(high.pixel_error({1., 0, 0, .01}, 4, 6.4)),
          "An intersected near plane must keep the full mesh");
    check(std::isinf(high.pixel_error({std::cosh(.25 / 48), 0, 0, std::sinh(.25 / 48)}, .1, .1)),
          "A native sphere crossing the .2 metre clip plane must retain full detail");
    check(std::isinf(high.pixel_error(center, std::numeric_limits<double>::quiet_NaN(), 6.4)),
          "Invalid bounds must fail toward full detail");
    camera.space = h3::Space(48, h3::Geometry::Spherical);
    check(std::isinf(MeshLodView(camera, 900, Detail::Low).pixel_error(center, 4, 6.4)),
          "Closed-sphere projection must retain its qualified full geometry");
    check(high.select({0, .6, 2}, 0) == 1 && high.select({0, .95, 2}, 1) == 1 &&
          high.select({0, .95, 2}, 0) == 0 && high.select({0, 1.1, 2}, 1) == 0,
          "LOD hysteresis must resist oscillation and refine when its error grows");
    camera.space = h3::Space(48);
    check(MeshLodView(camera, 900, Detail::Low).select({0, 1.1, 2}, 0) == 2,
          "The scenery quality setting must affect the screen-space budget");
}
void terrain_view_identity() {
    const h3::Space space(48);
    CameraRig rig;
    rig.focus(space.from_fermi(3, -2, 2), 24);
    const auto camera = rig.view(space, 1.6);
    const TerrainClip original(camera);
    check(original == TerrainClip(camera), "A stationary lens must retain the same terrain admission planes");
    auto changed = camera;
    changed.fov *= .8;
    check(original != TerrainClip(changed), "Zoom must invalidate retained terrain ranges");
    changed = camera;
    changed.aspect = 1.2;
    check(original != TerrainClip(changed), "Viewport aspect must invalidate retained terrain ranges");
    changed = camera;
    changed.projection_offset[0] = .12;
    check(original != TerrainClip(changed), "A shifted lens must invalidate retained terrain ranges");
    changed = camera;
    changed.far_distance *= .5;
    check(original != TerrainClip(changed), "Far clipping must invalidate retained terrain ranges");
    rig.yaw += .1;
    check(original != TerrainClip(rig.view(space, 1.6)), "Native camera motion must invalidate retained terrain ranges");
}
} // namespace

int main() {
    try {
        geometry();
        attribute_seams();
        selection();
        terrain_view_identity();
        std::cout << "Mesh LOD geometry, apertures, material coverage, projection and hysteresis passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
