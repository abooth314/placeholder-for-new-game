#include "world/structure.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void near(double a, double b, double tolerance, const char *message) {
    require(std::abs(a - b) <= tolerance, message);
}
template <class F> void rejects(F operation, const char *message) {
    bool rejected = false;
    try {
        operation();
    } catch (const std::exception &) {
        rejected = true;
    }
    require(rejected, message);
}
bool includes(const std::vector<const WorldObject *> &list, const WorldObject *object) {
    return std::find(list.begin(), list.end(), object) != list.end();
}
h3::Vec surface_point(const WorldObject &o, const h3::Space &h, const WalkSurface &s, double x, double z) {
    const double y = s.center[1] + s.rise_x * (x - s.center[0]) + s.rise_z * (z - s.center[2]);
    return h.offset(o.position, x, y, z, o.yaw);
}
void same_vector(h3::Vec a, h3::Vec b, const char *message) {
    require(std::max({std::abs(a.t - b.t), std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)}) <
                2e-10,
            message);
}
void same_bounds(const GeometryBounds &a, const GeometryBounds &b) {
    require(a.bounded == b.bounded, "cached and fresh projected bounds have the same fallback policy");
    if (a.bounded) {
        near(a.min_x, b.min_x, 2e-12, "cached projected minimum x matches fresh geometry");
        near(a.max_x, b.max_x, 2e-12, "cached projected maximum x matches fresh geometry");
        near(a.min_z, b.min_z, 2e-12, "cached projected minimum z matches fresh geometry");
        near(a.max_z, b.max_z, 2e-12, "cached projected maximum z matches fresh geometry");
    }
}
// The comparison object discards all derived state. Every native consumer must
// agree after public geometry mutations, including same-size vector edits.
void same_geometry(WorldObject &o, const h3::Space &h) {
    auto fresh = o;
    fresh.geometry = {};
    prepare_object_geometry(o, h);
    prepare_object_geometry(fresh, h);
    const auto &frame = object_frame(o, h);
    const auto native = h.frame(o.position, o.yaw);
    same_vector(frame.east, native.east, "cached east frame matches native construction");
    same_vector(frame.up, native.up, "cached normal frame matches native construction");
    same_vector(frame.north, native.north, "cached north frame matches native construction");
    for (std::size_t i = 0; i < o.colliders.size(); ++i) {
        const auto &a = collider_geometry(o, h, i);
        const auto &b = collider_geometry(fresh, h, i);
        near(a.bound, b.bound, 1e-12, "cached collider extent follows current authored geometry");
        same_bounds(a.projected, b.projected);
    }
    for (double inset : {0.0, .12}) {
        for (std::size_t i = 0; i < o.walk_surfaces.size(); ++i) {
            const auto &surface = o.walk_surfaces[i];
            const auto &a = surface_geometry(o, h, i, inset);
            const auto &b = surface_geometry(fresh, h, i, inset);
            near(a.bound, b.bound, 1e-12, "cached surface extent follows current authored geometry");
            same_bounds(a.projected, b.projected);
            for (double fraction : {-.8, 0.0, .8}) {
                const auto planted =
                    surface_point(o, h, surface, surface.center[0] + fraction * surface.half[0],
                                  surface.center[2] - fraction * surface.half[2]);
                const auto desired = h.ground(planted);
                const auto warm = structure_support_samples(o, h, desired, inset);
                const auto cold = structure_support_samples(fresh, h, desired, inset);
                require(warm.size() == cold.size(), "cached supports retain the same stacked candidates");
                bool recovered = false;
                for (std::size_t j = 0; j < warm.size(); ++j) {
                    require(warm[j].surface == cold[j].surface, "cached support ordering is unchanged");
                    same_vector(warm[j].point, cold[j].point,
                                "cached support point equals a fresh native solve");
                    same_vector(warm[j].tangent_x, cold[j].tangent_x,
                                "cached ramp x derivative is unchanged");
                    same_vector(warm[j].tangent_z, cold[j].tangent_z,
                                "cached ramp z derivative is unchanged");
                    same_vector(warm[j].normal, cold[j].normal, "cached support normal is unchanged");
                    recovered |= warm[j].surface == i && h.dist(warm[j].point, planted) < 2e-6;
                }
                require(recovered, "cache preserves independently planted ramp and floor support points");
            }
        }
    }
    for (double x : {-3.0, -.3, .2, 1.8, 4.0})
        for (double y : {0.0, 1.8, 4.5}) {
            const auto p = h.offset(o.position, x, y, .2, o.yaw);
            require(object_overlap(o, h, p, .45, 1.8) == object_overlap(fresh, h, p, .45, 1.8),
                    "cached collision frame preserves full-body narrow-phase outcomes");
            same_vector(closest_body_point(o, h, p), closest_body_point(fresh, h, p),
                        "cached collision frame preserves closest physical body contact");
        }
}
void geometry_cache(double L) {
    h3::Space h(L);
    WorldObject o{};
    o.position = h.point(.65 * L, .41, 2);
    o.yaw = .63;
    o.radius = o.height = o.collision_bound = 20;
    o.colliders = {
        {{-1, 1, 0}, {.45, 1, .6}}, {{2, 1.5, 1}, {.4, 1.5, .4}, true}, {{0, 4, 0}, {3, 1, 2}, false, true}};
    o.walk_surfaces = {{{0, 2, 0}, {2, 0, 2}}, {{2, 3, 0}, {1, 0, 2}, .2, -.4}};
    prepare_object_geometry(o, h);
    require(o.geometry.frame_builds == 1 && o.geometry.surface_builds == o.walk_surfaces.size() &&
                o.geometry.collider_builds == o.colliders.size(),
            "preparation constructs each native frame and projected shape once");
    same_geometry(o, h);
    prepare_object_geometry(o, h);
    const auto frame_builds = o.geometry.frame_builds, surface_builds = o.geometry.surface_builds,
               collider_builds = o.geometry.collider_builds;
    const auto distant = h.offset(o.position, 20, 0, -15, o.yaw);
    for (int i = 0; i < 2000; ++i) {
        require(structure_supports(o, h, distant).empty(),
                "far support ray remains outside all authored footprints");
        object_overlap(o, h, distant, .45, 1.8);
    }
    require(o.geometry.frame_builds == frame_builds && o.geometry.surface_builds == surface_builds &&
                o.geometry.collider_builds == collider_builds,
            "repeated support and collision queries reuse all frame and projected geometry work");

    o.walk_surfaces[1].center[1] += .7;
    o.walk_surfaces[1].half[0] += .3;
    o.walk_surfaces[1].rise_z = .15;
    surface_geometry(o, h, 1);
    require(o.geometry.surface_builds == surface_builds + 1 && o.geometry.frame_builds == frame_builds,
            "same-size authored surface mutation invalidates only its own derived entry");
    same_geometry(o, h);
    o.colliders[0].center[0] -= .5;
    o.colliders[0].half[2] += .4;
    o.colliders[0].round = true;
    o.colliders[2].pitched = false;
    same_geometry(o, h);
    const auto copied_builds = o.geometry.surface_builds;
    auto copy = o;
    copy.walk_surfaces[0].center[1] += 1;
    prepare_object_geometry(copy, h);
    require(o.geometry.surface_builds == copied_builds && o.geometry.surfaces[0].source == o.walk_surfaces[0],
            "copied objects own independent derived caches");
    o.walk_surfaces.push_back({{0, 6, 0}, {2, 0, 2}, -.2, .1});
    std::swap(o.walk_surfaces.front(), o.walk_surfaces.back());
    o.colliders.erase(o.colliders.begin() + 1);
    same_geometry(o, h);
    o.walk_surfaces.erase(o.walk_surfaces.begin() + 1);
    same_geometry(o, h);

    const auto old_frames = o.geometry.frame_builds;
    o.position = h.point(.9 * L, -.27, 1.3);
    o.yaw = -1.2;
    o.scale = 1.4;
    same_geometry(o, h);
    require(o.geometry.frame_builds == old_frames + 1,
            "pose and scale mutation rebuild native frame and dependent projected geometry once");
    h3::Space other(L == 8 ? 48 : 8);
    same_geometry(o, other);
    same_geometry(o, h);
    require(o.geometry.frame_builds == old_frames + 3,
            "curvature participates in the key even when the hyperboloid pose is unchanged");
    o.walk_surfaces[0].rise_x = std::numeric_limits<double>::quiet_NaN();
    rejects([&] { structure_supports(o, h, o.position); },
            "cached support cannot hide an invalid mutated slope");
    o.walk_surfaces[0].rise_x = .1;
    o.colliders[0].half[0] = -1;
    rejects([&] { prepare_object_geometry(o, h); },
            "cached collider cannot hide negative mutated dimensions");
    o.colliders[0].half[0] = .5;
    same_geometry(o, h);
}
void supports(double L) {
    h3::Space h(L);
    WorldObject o{};
    o.position = h.point(L * .55, .8, 2);
    o.yaw = .73;
    o.walk_surfaces = {{{0, 1.5, 0}, {4, 0, 4}}, {{0, 5, 0}, {4, 0, 4}}, {{0, 3, 0}, {2, 0, 3}, .25, .5}};
    const auto known = surface_point(o, h, o.walk_surfaces[2], .3, .5);
    const auto desired = h.lift(h.ground(known), .2);
    const auto all = structure_support_samples(o, h, desired);
    require(all.size() == 3, "stacked floors and ramp all survive one normal-ray query");
    const auto frame = h.frame(o.position, o.yaw);
    bool found_ramp = false;
    double last_height = -1e9;
    for (const auto &sample : all) {
        require(h3::valid(sample.point), "support point remains authoritative unit hyperboloid");
        near(h.dist(h.ground(sample.point), h.ground(desired)), 0, 2e-8,
             "support solve preserves requested ground point");
        const auto &s = o.walk_surfaces[sample.surface];
        const auto v = h.log(o.position, sample.point);
        const double x = h3::dot(v, frame.east), y = h3::dot(v, frame.up), z = h3::dot(v, frame.north);
        near(y, s.center[1] + s.rise_x * (x - s.center[0]) + s.rise_z * (z - s.center[2]), 5e-7,
             "support satisfies authored physical tangent plane");
        require(h.height(sample.point) >= last_height, "stacked support candidates have stable height order");
        last_height = h.height(sample.point);
        for (const auto tangent : {sample.tangent_x, sample.tangent_z, sample.normal})
            near(h3::dot(sample.point, tangent), 0, 2e-9,
                 "support derivatives are tangent at returned point");
        near(h3::norm(sample.normal), 1, 2e-9, "support normal is a unit native vector");
        near(h3::dot(sample.normal, sample.tangent_x), 0, 2e-9, "normal perpendicular to ramp x derivative");
        near(h3::dot(sample.normal, sample.tangent_z), 0, 2e-9, "normal perpendicular to ramp z derivative");
        if (sample.surface == 2) {
            found_ramp = true;
            near(h.dist(sample.point, known), 0, 8e-7,
                 "curved support solve recovers independently planted point");
            constexpr double epsilon = 1e-4;
            const auto x_next = surface_point(o, h, s, x + epsilon, z);
            const auto z_next = surface_point(o, h, s, x, z + epsilon);
            require(h3::norm(h.log(sample.point, x_next) * (1 / epsilon) - sample.tangent_x) < .003 &&
                        h3::norm(h.log(sample.point, z_next) * (1 / epsilon) - sample.tangent_z) < .003,
                    "ramp derivatives agree with independent finite differences of native exp");
        }
    }
    require(found_ramp, "ramp remains distinct from stacked horizontal floors");
    const auto high_query = structure_supports(o, h, h.lift(h.ground(known), 10));
    require(high_query.size() == all.size(),
            "query height does not silently choose or teleport to another floor");
    for (std::size_t i = 0; i < all.size(); ++i)
        near(h.dist(high_query[i], all[i].point), 0, 1e-6,
             "floor candidates independent of previous query height");
    for (std::size_t id = 0; id < o.walk_surfaces.size(); ++id) {
        const auto &surface = o.walk_surfaces[id];
        for (double x_fraction : {-.999, 0.0, .999})
            for (double z_fraction : {-.999, 0.0, .999}) {
                const auto planted =
                    surface_point(o, h, surface, surface.center[0] + surface.half[0] * x_fraction,
                                  surface.center[2] + surface.half[2] * z_fraction);
                const auto candidates = structure_support_samples(o, h, h.ground(planted));
                const auto exact = std::find_if(candidates.begin(), candidates.end(),
                                                [&](const StructureSupport &s) { return s.surface == id; });
                require(exact != candidates.end() && h.dist(exact->point, planted) < 2e-6,
                        "cheap projected footprint bounds retain planted interior and edge support rays");
            }
    }

    WorldObject seam{};
    seam.position = h.point(L * .3, -.4, 1);
    seam.yaw = -.37;
    seam.walk_surfaces = {{{0, 1, 0}, {1.5, 0, 2}, 0, .5}, {{0, 2, 3}, {1.5, 0, 1}}};
    const auto join = surface_point(seam, h, seam.walk_surfaces[0], 0, 2);
    const auto joined = structure_support_samples(seam, h, h.ground(join));
    require(joined.size() == 2, "touching ramp and landing both retain their shared edge");
    near(h.dist(joined[0].point, joined[1].point), 0, 1e-6,
         "ramp-to-landing support is continuous without a vertical jump");
    const auto before = surface_point(seam, h, seam.walk_surfaces[0], 0, 2 - 1e-4);
    const auto after = surface_point(seam, h, seam.walk_surfaces[1], 0, 2 + 1e-4);
    const auto pre = structure_supports(seam, h, h.ground(before));
    const auto post = structure_supports(seam, h, h.ground(after));
    require(pre.size() == 1 && post.size() == 1 && h.dist(pre[0], post[0]) < .001,
            "center support crosses adjacent patches with continuous physical movement");
    require(structure_supports(seam, h, h.ground(join), .2).empty(),
            "optional inset shrinks each exposed patch and is not silently a union policy");
    const auto edge = surface_point(seam, h, seam.walk_surfaces[0], 1.45, 0);
    require(!structure_supports(seam, h, h.ground(edge)).empty() &&
                structure_supports(seam, h, h.ground(edge), .1).empty(),
            "configurable footprint inset rejects a footpoint near an exposed edge");
    const auto outside = surface_point(seam, h, seam.walk_surfaces[0], 2, 0);
    require(structure_supports(seam, h, h.ground(outside)).empty(),
            "normal ray outside all footprints does not invent an infinite floor");
    seam.enabled = false;
    require(structure_supports(seam, h, h.ground(join)).empty(),
            "disabled structure exposes no floor supports");
    seam.enabled = true;
    seam.walk_surfaces[0].rise_x = std::numeric_limits<double>::quiet_NaN();
    rejects([&] { structure_supports(seam, h, h.ground(join)); }, "nonfinite authored ramps reject");
    rejects([&] { structure_supports(o, h, desired, -.1); }, "negative support inset rejects");
    rejects([&] { structure_supports(o, h, {}); }, "invalid native support query point rejects");
}
void normal_ray_kernel(double L) {
    h3::Space h(L);
    // Independent construction: plant a point with the native exponential map,
    // then discard its normal height. The query must recover that point from
    // its ground ray and the authored log-plane alone, including boosted frames
    // and a generic-fallback case beyond the optimized coefficient domain.
    for (double boost : {0.0, .6, 2.8, 6.5})
        for (double elevation : {0.0, .4})
            for (double yaw : {-.71, 1.23})
                for (int plane = 0; plane < 4; ++plane) {
                    WorldObject object{};
                    object.position = h.point(boost * L, .83, elevation * L);
                    object.yaw = yaw;
                    WalkSurface surface{{.02 * L, plane == 0 ? 0 : .13 * L, -.03 * L},
                                        {.16 * L, 0, .19 * L},
                                        plane == 2 ? .38 : 0,
                                        plane == 3 ? -.42 : 0};
                    object.walk_surfaces.push_back(surface);
                    for (double x : {-.85, 0.0, .85})
                        for (double z : {-.85, 0.0, .85}) {
                            const auto planted =
                                surface_point(object, h, surface, surface.center[0] + x * surface.half[0],
                                              surface.center[2] + z * surface.half[2]);
                            const auto samples = structure_support_samples(object, h, h.ground(planted));
                            require(samples.size() == 1,
                                    "native normal ray retains independently planted support across boosts");
                            require(h.dist(samples.front().point, planted) < 2e-6 * L,
                                    "scalar support kernel recovers native exponential-map position");
                            near(h.dist(h.ground(samples.front().point), h.ground(planted)), 0, 2e-7 * L,
                                 "optimized support preserves native normal ray");
                            const auto frame = h.frame(object.position, yaw);
                            const auto log = h.log(object.position, samples.front().point);
                            const double px = h3::dot(log, frame.east), py = h3::dot(log, frame.up),
                                         pz = h3::dot(log, frame.north);
                            near(py,
                                 surface.center[1] + surface.rise_x * (px - surface.center[0]) +
                                     surface.rise_z * (pz - surface.center[2]),
                                 3e-7 * L, "independent generic log satisfies original authored plane");
                        }
                }
}
void support_admission_bounds(double L, h3::Geometry geometry) {
    h3::Space h(L, geometry);
    unsigned pruned = 0;
    auto same = [](h3::Vec a, h3::Vec b) { return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z; };
    const auto offsets = h.spherical() ? std::array{0.0, .63, 1.1} : std::array{0.0, 1.7, 6.5};
    for (double boost : offsets)
        for (double elevation : {-.3, .4}) {
            WorldObject object{};
            object.position = h.point(boost * L, .42, elevation * L);
            object.yaw = -.78;
            object.walk_surfaces = {{{0, 0, 0}, {.18 * L, 0, .22 * L}},
                                    {{0, .13 * L, 0}, {.18 * L, 0, .22 * L}},
                                    {{0, .27 * L, 0}, {.18 * L, 0, .22 * L}},
                                    {{.02 * L, .11 * L, 0}, {.18 * L, 0, .22 * L}, .35, -.2}};
            for (double x : {-.99999999, -.5, 0.0, .99999999})
                for (double z : {-.99999999, .2, .99999999}) {
                    const auto planted =
                        surface_point(object, h, object.walk_surfaces[0], .18 * L * x, .22 * L * z);
                    const auto desired = h.ground(planted);
                    const auto unrestricted = structure_supports(object, h, desired);
                    for (double shift : {0.0, .08, .2, 2.0})
                        for (double level : {-.5 * L, 0.0, .15 * L, .45 * L}) {
                            const auto previous = h.lift(h.ground(h.offset(desired, shift, 0, 0)), level);
                            const double d = h.dist(h.ground(previous), desired);
                            const SupportRiseRange admission{previous, -.4 - .96 * d, .27 + .96 * d};
                            const auto restricted = structure_supports(object, h, desired, 0, &admission);
                            const auto up = h.frame(previous).up;
                            for (const auto point : unrestricted) {
                                const double rise = h.dot(h.log(previous, point), up);
                                if (rise >= admission.minimum_rise && rise <= admission.maximum_rise)
                                    require(
                                        std::any_of(restricted.begin(), restricted.end(),
                                                    [&](auto q) { return same(q, point); }),
                                        "height pruning retains every originally admissible native support");
                            }
                            for (const auto point : restricted)
                                require(std::any_of(unrestricted.begin(), unrestricted.end(),
                                                    [&](auto q) { return same(q, point); }),
                                        "surviving floor solve keeps exactly the original native point");
                            pruned += static_cast<unsigned>(unrestricted.size() - restricted.size());
                        }
                    for (std::size_t i = 0; i < object.walk_surfaces.size(); ++i) {
                        const auto &geometry = surface_geometry(object, h, i);
                        if (geometry.height_bounded)
                            for (double sx : {-1.0, 0.0, 1.0})
                                for (double sz : {-1.0, 0.0, 1.0}) {
                                    const auto &floor = object.walk_surfaces[i];
                                    const auto point =
                                        surface_point(object, h, floor, floor.center[0] + sx * floor.half[0],
                                                      floor.center[2] + sz * floor.half[2]);
                                    require(h.height(point) >= geometry.minimum_height &&
                                                h.height(point) <= geometry.maximum_height,
                                            "signed normal-height bounds enclose independent patch points");
                                }
                    }
                }
        }
    require(pruned > 0, "walking-rise bounds avoid impossible stacked floor solves");
    WorldObject object{};
    object.position = h3::origin();
    object.walk_surfaces = {{{0, 0, 0}, {1, 0, 1}}};
    const SupportRiseRange reversed{h3::origin(), 1, -1}, invalid{{}, -1, 1};
    rejects([&] { structure_supports(object, h, h3::origin(), 0, &reversed); },
            "reversed support-rise bounds reject");
    rejects([&] { structure_supports(object, h, h3::origin(), 0, &invalid); },
            "invalid support-rise origin rejects");
}
void sight_intervals(double L) {
    MapRecipe recipe;
    recipe.id = "test:sight_intervals";
    recipe.name = "Structure sight bounds";
    recipe.radius = L * 2.7;
    recipe.relief = 0;
    recipe.rivers = 0;
    Terrain terrain(recipe, 73119, L, 17);
    const auto &h = terrain.space();
    WorldObject gate{};
    gate.collision_bound = 8;
    gate.colliders = {{{-2, 1.5, 0}, {.35, 1.5, .45}},
                      {{ 2, 1.5, 0}, {.35, 1.5, .45}},
                      {{ 0, 3.5, 0}, {2.4, .5, .42}}};
    gate.colliders[0].round = true;
    StructureIndex grid;
    unsigned contacts = 0;
    for (int pose = 0; pose < 8; ++pose) {
        gate.position = h.point(.12 * pose * L, pose * .38, -.08 * pose * L);
        gate.yaw = pose * .53;
        grid.rebuild(terrain, {&gate}, true);
        const auto point = [&](double x, double y, double z) {
            return h.offset(gate.position, x, y, z, gate.yaw);
        };
        if (pose == 0)
            require(grid.ray_candidates(point(0, 1, -3), point(0, 1, 3), sight_probe_reach).empty(),
                    "empty space inside a gate acquired a collider span");
        for (int row = 0; row < 12; ++row)
            for (int col = -8; col <= 8; ++col) {
                const auto eye = point(.4 * col, .4 * row, -3);
                const auto target = point(.3 * col, .33 * row + .5, 3);
                const auto spans = grid.ray_candidates(eye, target, sight_probe_reach);
                const auto delta = h.log(eye, target);
                const double dx = target.x / target.t - eye.x / eye.t;
                const double dz = target.z / target.t - eye.z / eye.t;
                for (int step = 1; step < 48; ++step) {
                    const auto p = h.exp(eye, delta * (step / 48.));
                    if (!placed_object_overlap(gate, h, p, sight_probe_radius, sight_probe_height, false, false))
                        continue;
                    ++contacts;
                    const double fraction = ((p.x / p.t - eye.x / eye.t) * dx +
                                             (p.z / p.t - eye.z / eye.t) * dz) / (dx * dx + dz * dz);
                    require(spans.size() == 1 && spans[0].object == &gate && spans[0].enter <= fraction &&
                            spans[0].exit >= fraction, "projected span dropped an actual sample");
                }
            }
    }
    require(contacts > 100, "insufficient physical sight contacts");
}
void index(double L) {
    MapRecipe recipe;
    recipe.id = "test:structure_index";
    recipe.name = "Structure index proof";
    recipe.radius = L * 2.7;
    recipe.relief = 0;
    recipe.rivers = 0;
    Terrain terrain(recipe, 73119, L, 17);
    const auto &h = terrain.space();
    std::vector<WorldObject> objects;
    objects.reserve(800);
    for (int iz = -15; iz <= 15; ++iz)
        for (int ix = -15; ix <= 15; ++ix) {
            const double kx = ix * .055, kz = iz * .055;
            if (kx * kx + kz * kz > .85 * .85)
                continue;
            WorldObject o{};
            o.position = h.lift(h.from_chart(kx, kz), 2);
            o.yaw = (objects.size() % 13) * .19;
            o.radius = 1;
            o.height = 2.1;
            o.collision_bound = 2.5;
            o.colliders = {{{0, 1.5, 0}, {.4, .6, .45}}};
            if (objects.size() % 53 == 0) {
                o.colliders.push_back({{0, 12, 0}, {.3, 4, .4}});
                o.collision_bound = 16.1;
            }
            o.pick_shapes = o.colliders;
            objects.push_back(o);
        }
    // Floors must be indexed even when no collider or legacy radius describes them.
    WorldObject floor{};
    floor.position = h.point(L * 1.6, .91, 1);
    floor.yaw = .8;
    floor.walk_surfaces = {{{0, 8, 0}, {6, 0, 6}, .2, -.1}};
    objects.push_back(floor);
    std::vector<const WorldObject *> pointers;
    for (const auto &o : objects)
        pointers.push_back(&o);
    pointers.push_back(&objects.front());
    StructureIndex grid(terrain, pointers);
    StructureIndex physical;
    physical.rebuild(terrain, pointers, true);
    require(grid.object_count() == objects.size() && grid.bucket_count() > 0,
            "static index stores each stable object once despite duplicate input pointers");
    require(physical.object_count() == objects.size(),
            "physical index retains every collider and support owner exactly once");
    std::size_t total_candidates = 0, physical_candidates = 0, queries = 0, exact_hits = 0;
    for (std::size_t id = 0; id + 1 < objects.size(); id += 7) {
        const auto p = h.offset(objects[id].position, .2, 0, .1, objects[id].yaw);
        constexpr double radius = .62, height = 1.8;
        const auto candidates = grid.query(p, radius + height);
        const auto physical_list = physical.query(p, radius + height);
        total_candidates += candidates.size();
        physical_candidates += physical_list.size();
        ++queries;
        for (const auto &o : objects)
            if (object_overlap(o, h, p, radius, height)) {
                ++exact_hits;
                require(includes(candidates, &o), "Klein index never misses a full-scan actor/body overlap");
                require(includes(physical_list, &o),
                        "tight physical index never misses a full-scan native actor/body overlap");
            }
        for (std::size_t i = 1; i < candidates.size(); ++i)
            require(candidates[i] != candidates[i - 1],
                    "queries deduplicate objects spanning several buckets");
    }
    require(exact_hits >= queries,
            "comparison includes positive physical overlaps rather than only empty scans");
    if (L >= 48)
        require(total_candidates < queries * objects.size() / 5,
                "local candidate work excludes at least 80 percent of distant objects in populated fixture");
    if (L >= 48)
        require(physical_candidates < total_candidates,
                "physical shape bounds reduce candidates despite conservative local-inflation padding");
    for (std::size_t id = 0; id + 1 < objects.size(); id += 29) {
        const auto p = h.offset(objects[id].position, 0, 1.5, 0, objects[id].yaw);
        require(includes(grid.query(p, 0), &objects[id]),
                "zero-radius point query retains containing structure");
        require(includes(physical.query(p, 0), &objects[id]),
                "physical point query retains containing collider without a query inflation radius");
        if (objects[id].colliders.size() > 1) {
            const auto elevated = h.offset(objects[id].position, 0, 15, 0, objects[id].yaw);
            require(includes(grid.query(elevated, .05), &objects[id]),
                    "index bounds include tall colliders despite small legacy horizontal radius");
            require(includes(physical.query(elevated, .05), &objects[id]),
                    "tight physical bounds retain elevated hits on tall thin colliders");
        }
    }
    const auto corner = surface_point(objects.back(), h, objects.back().walk_surfaces.front(), 5.8, -5.8);
    require(includes(grid.query(corner, 0), &objects.back()),
            "support footprint and ramp heights participate in static bounds");
    require(includes(physical.query(corner, 0), &objects.back()),
            "tight physical bounds retain support-only ramp corners");
    const auto entire = grid.query(h3::origin(), 1000000);
    require(entire.size() == objects.size(),
            "world-sized query stays finite and returns unique retained objects");
    require(physical.query(h3::origin(), 1000000).size() == objects.size(),
            "large physical query saturates chart bounds without overflowing exponential padding");
    objects.front().enabled = false;
    require(!includes(grid.query(objects.front().position, 1), &objects.front()),
            "lifecycle disable is immediately visible without rebuilding the spatial grid");
    require(!includes(physical.query(objects.front().position, 1), &objects.front()),
            "physical index observes lifecycle disable without rebuilding shape bounds");
    objects.front().enabled = true;
    require(includes(grid.query(objects.front().position, 1), &objects.front()),
            "re-enabled geometry reuses retained immutable index bounds");
    auto invalid = objects.front();
    invalid.colliders[0].half[0] = -1;
    rejects([&] { grid.rebuild(terrain, {&invalid}); }, "invalid rebuilt geometry rejects transactionally");
    require(grid.object_count() == objects.size() &&
                includes(grid.query(objects.front().position, 1), &objects.front()),
            "failed rebuild preserves previous complete static index");
    rejects([&] { grid.query({}, 1); }, "invalid H3 query point rejects");
    rejects([&] { grid.query(h3::origin(), -1); }, "negative broad-phase radius rejects");
    rejects([&] { grid.query(h3::origin(), std::numeric_limits<double>::infinity()); },
            "nonfinite broad-phase radius rejects");
    std::cout << "L=" << L << " objects=" << objects.size()
              << " average candidates=" << static_cast<double>(total_candidates) / queries
              << " physical candidates=" << static_cast<double>(physical_candidates) / queries << '\n';
    grid.clear();
    require(grid.object_count() == 0 && grid.bucket_count() == 0 && grid.query(h3::origin(), 1).empty(),
            "clearing static index releases all retained pointers and buckets");

    WorldObject trunk{};
    trunk.position = h.lift(h3::origin(), 2);
    trunk.yaw = .43;
    trunk.radius = 15;
    trunk.height = 20;
    trunk.collision_bound = 12.1;
    trunk.colliders = {{{0, 6, 0}, {.16, 6, .16}, true}};
    trunk.pick_shapes = {{{0, 11, 0}, {7, 5, 7}}};
    auto decorative = trunk;
    decorative.colliders.clear();
    StructureIndex trunks;
    trunks.rebuild(terrain, {&trunk, &decorative}, true);
    require(trunks.object_count() == 1 && includes(trunks.query(trunk.position, .62 + 1.8), &trunk),
            "physical mode drops visual-only objects and keeps real near-foot trunk contacts");
    const auto near_trunk = h.offset(trunk.position, .18, 0, 0, trunk.yaw);
    require(object_overlap(trunk, h, near_trunk, .04, 1.8) &&
                includes(trunks.query(near_trunk, .04 + 1.8), &trunk),
            "native expanded capsule contact is conserved by physical query padding");
    if (L >= 48) {
        const auto distant = h.offset(trunk.position, 6, 0, 0, trunk.yaw);
        require(
            trunks.query(distant, .62 + 1.8).empty(),
            "tall visual canopy and trunk height do not create six-metre horizontal collision candidates");
    }
    trunks.rebuild(terrain, {&trunk, &decorative});
    require(trunks.object_count() == 2,
            "default rebuild restores generic visual-inclusive behavior after physical mode");

    auto check_rebuilt_bounds = [&] {
        auto fresh = trunk;
        fresh.geometry = {};
        for (bool tight : {false, true}) {
            StructureIndex warm, cold;
            warm.rebuild(terrain, {&trunk}, tight);
            cold.rebuild(terrain, {&fresh}, tight);
            for (double x : {-15.0, -6.0, -.15, 0.0, .15, 6.0, 15.0})
                for (double y : {0.0, 6.0, 15.0}) {
                    const auto p = h.offset(trunk.position, x, y, .05, trunk.yaw);
                    for (double radius : {0.0, .5, 2.4})
                        require(warm.query(p, radius).empty() == cold.query(p, radius).empty(),
                                "rebuilt index bounds match fresh geometry after public mutations");
                    if (object_overlap(trunk, h, p, .5, 1.8))
                        require(includes(warm.query(p, .5 + 1.8), &trunk),
                                "rebuilt cached bounds retain actual mutated body contacts");
                }
        }
    };
    check_rebuilt_bounds();
    trunk.position = h.point(.75 * L, -.8, 1.1);
    trunk.yaw = -1.1;
    trunk.colliders[0].center = {1.2, 2.1, -.4};
    trunk.colliders[0].half = {.7, 2.1, .9};
    trunk.colliders[0].round = false;
    trunk.walk_surfaces = {{{1.2, 4.2, -.4}, {2, 0, 2}, .1, -.2}};
    check_rebuilt_bounds();
    trunk.radius = 24;
    trunk.height = 26;
    trunk.collision_bound = 25;
    trunk.pick_shapes[0].half = {12, 10, 12};
    check_rebuilt_bounds();
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2 || !std::filesystem::is_directory(argv[1]))
            throw std::runtime_error("Expected project root");
        for (double L : {8.0, 48.0, 160.0}) {
            geometry_cache(L);
            supports(L);
            normal_ray_kernel(L);
            support_admission_bounds(L, h3::Geometry::Hyperbolic);
            support_admission_bounds(L, h3::Geometry::Spherical);
            sight_intervals(L);
            index(L);
        }
        std::cout << "PASS structure (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL structure: " << e.what() << '\n';
        return 1;
    }
}
