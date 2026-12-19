#include "weapon_fixture.hpp"
#include "guardian_fixture.hpp"
#include "content/catalog.hpp"
#include "content/lua_policy.hpp"
#include "math/hyperbolic.hpp"
#include "sim/values.hpp"
#include "sim/world.hpp"
#include "world/spatial.hpp"
#include "world/terrain.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>
#include <type_traits>

using namespace curved;
namespace fs = std::filesystem;
static int assertions = 0;
static void require(bool v, const char *message) {
    ++assertions;
    if (!v)
        throw std::runtime_error(message);
}
static void near(double a, double b, double tolerance, const char *message) {
    require(std::abs(a - b) < tolerance, message);
}
template <class F> static void rejects(F f, const char *message) {
    bool threw = false;
    try {
        f();
    } catch (const std::exception &) {
        threw = true;
    }
    require(threw, message);
}
static Catalog content(const fs::path &root) {
    return load_catalog(root / "assets", root / "user");
}
static void spherical_geometry() {
    for (double L : {8., 48., 96.}) {
        const h3::Space h(L, h3::Geometry::Spherical);
        const auto origin = h3::origin();
        const auto base = h.point(.53 * L, .4);
        const auto point = h.lift(base, .3 * L);
        near(h.dist(origin, point), L * std::acos(std::cos(.53) * std::cos(.3)), 1e-9,
             "spherical right triangle obeys the cosine law");
        near(h.dist(base, h.ground(point)), 0, 1e-9, "spherical normal lift preserves the ground ray");
        near(h.height(point), .3 * L, 1e-9, "spherical height is a physical normal distance");
        const auto [x, y, z] = h.fermi(point);
        near(h.dist(h.from_fermi(x, y, z), point), 0, 1e-9, "spherical Fermi coordinates round-trip");
        const auto [cx, cz] = h.chart(point);
        near(h.dist(h.from_chart(cx, cz), base), 0, 1e-9, "spherical chart preserves stacked floors");
        const auto frame = h.frame(point);
        near(h.norm(h.up(point) - frame.up), 0, 1e-12, "normal-only axis matches the spherical frame");
        for (auto axis : {frame.east, frame.up, frame.north}) {
            near(h.dot(point, axis), 0, 1e-12, "spherical frame axis is tangent");
            near(h.norm(axis), 1, 1e-12, "spherical frame axis is unit length");
            for (double distance : {1e-8, .02 * L, .6 * L}) {
                const auto endpoint = h.exp(point, axis * distance);
                near(h.dist(point, endpoint), distance, 1e-10, "great-circle travel is measured in metres");
                near(h.norm(h.log(point, endpoint) - axis * distance), 0, 1e-9,
                     "spherical logarithm recovers physical tangent");
                const auto carried = h.transport(point, endpoint, axis);
                near(h.dot(endpoint, carried), 0, 1e-12, "spherical transport remains tangent");
                near(h.norm(carried), 1, 1e-12, "spherical transport preserves norm");
            }
        }
        // A ball above the ground expands under normal projection. Every
        // projected boundary point must be retained by the bucket query.
        for (double altitude : {-.94, 0., .94}) {
            const auto center = h.lift(base, altitude * L);
            const auto axes = h.frame(center);
            const auto [min_x, max_x, min_z, max_z] = h.chart_window(center, .1 * L);
            for (int i = 0; i < 64; ++i) {
                const double angle = i * std::numbers::pi / 32;
                const auto radial = axes.east * std::cos(angle) + axes.north * std::sin(angle);
                const auto p = h.exp(center, (radial * std::cos(.4) + axes.up * std::sin(.4)) * (.1 * L));
                const auto [px, pz] = h.chart(p);
                require(px >= min_x && px <= max_x && pz >= min_z && pz <= max_z,
                        "spherical ball bounds survive ground projection at altitude");
            }
        }
        require(h.chart_window(h.lift(base, 1.5 * L), .1 * L) == std::array{-1., 1., -1., 1.},
                "spherical window spans every bucket when the ball reaches a pole");
        const auto antipode = origin * -1;
        near(h.dist(origin, antipode), std::numbers::pi * L, 1e-10, "antipodal distance is half a great circle");
        rejects([&] { h.log(origin, antipode); }, "ambiguous spherical logarithm rejects the antipode");
    }
}
static void hyperbolic_interpolation() {
    const h3::Space space(48);
    const auto at = [&](double radial) { return space.from_fermi(radial * space.radius(), 0); };
    // An axis through the origin has signed distance L * asinh(x). The
    // opposite-side pair spans more than one permitted exponential step.
    for (const auto [start, end] : {std::array{-11.75, 11.99}, std::array{10., 11.99},
                                    std::array{11.99, 11.990001}}) {
        const auto from = at(start), to = at(end);
        for (double f : {0., 1e-12, .25, .5, .75, std::nextafter(1., 0.), 1.}) {
            const auto point = space.interpolate(from, to, f);
            require(space.valid(point), "all samples between valid H3 endpoints remain in the numerical domain");
            near(std::asinh(point.x), std::lerp(start, end, f), 2e-12, "H3 interpolation follows signed physical distance");
            near(point.y, 0., 1e-12, "radial interpolation stays on the geodesic");
            near(point.z, 0., 1e-12, "radial interpolation stays on the geodesic");
            const auto reverse = space.interpolate(to, from, 1 - f);
            near(std::asinh(point.x), std::asinh(reverse.x), 2e-12, "reversing endpoints traces the same geodesic");
        }
    }
    // Validity tolerates a small residual in stored points. At the strict
    // time limit, reconstructing t from such a point can round past the bound.
    const h3::Vec edge{std::nextafter(std::cosh(12.), 0.), std::sinh(12.) * (1 + 1e-9), 0., 0.};
    require(space.valid(edge), "edge fixture satisfies the stored point tolerance");
    const auto inside = space.interpolate(edge, edge, .5);
    require(space.valid(inside), "interior samples respect the open time bound even with endpoint residuals");
    near(std::asinh(inside.x), 12., 2e-12, "boundary repair retains the location and direction");
    const auto first = space.interpolate(edge, h3::origin(), 0.);
    const auto last = space.interpolate(h3::origin(), edge, 1.);
    require(first.t == edge.t && first.x == edge.x && last.t == edge.t && last.x == edge.x,
            "interpolation returns the exact stored endpoints");
    rejects([&] { space.interpolate(edge, {}, 0.); }, "both endpoints must still be valid at fraction zero");
    rejects([&] { space.interpolate({}, edge, 1.); }, "both endpoints must still be valid at fraction one");
    rejects([&] { space.interpolate(edge, edge, 1.01); }, "interpolation rejects extrapolation");
    rejects([&] { space.interpolate(edge, edge, std::numeric_limits<double>::quiet_NaN()); },
            "interpolation rejects nonfinite fractions");
    rejects([&] { space.exp(h3::origin(), {0., 13 * space.radius(), 0., 0.}); },
            "unconstrained exponential steps still have a numerical limit");
}
static void geometry() {
    for (double L : {8.0, 48.0, 160.0, 1024.0, 4256.116363636364, 8192.0}) {
        h3::Space h(L);
        const auto o = h3::origin();
        for (double r : {1e-8, .03, 12.0, L * 5}) {
            auto p = h.point(r, .7);
            near(h.dist(o, p), r, 2e-7, "known radial distance");
            near(h3::dot(p, p), -1, 2e-10, "unit hyperboloid");
            auto v = h.log(o, p);
            near(h3::norm(v), r, 2e-7, "log magnitude in metres");
            near(h.dist(h.exp(o, v), p), 0, 1e-6, "exp/log inverse");
            auto q = h.interpolate(o, p, .37);
            near(h.dist(o, q), r * .37, 2e-7, "geodesic interpolation has physical fraction");
        }
        auto a = h.point(L * .7, 0, 3), b = h.point(L * .9, std::numbers::pi / 2, 0);
        // Independent hyperbolic right-triangle cosine law, including normal lift.
        const double known = L * std::acosh(std::cosh(.7) * std::cosh(.9) * std::cosh(3 / L));
        near(h.dist(a, b), known, 1e-8, "right triangle cosine law");
        auto f = h.frame(a, .31);
        for (auto v : {f.east, f.up, f.north}) {
            near(h3::dot(a, v), 0, 1e-10, "frame tangent");
            near(h3::norm(v), 1, 1e-10, "frame unit");
            auto w = h.transport(a, b, v);
            near(h3::dot(b, w), 0, 1e-9, "transport tangent");
            near(h3::norm(w), 1, 1e-9, "transport norm");
            auto back = h.transport(b, a, w);
            near(h3::norm(back - v), 0, 1e-7, "transport reversible");
        }
        near(h3::dot(f.east, f.north), 0, 1e-10, "frame orthogonal");
        near(h.dist(h.isometry(a, a, b), b), 0, 1e-7, "isometry maps origin pair");
        auto q = h.point(12, -.8, 2);
        near(h.dist(h.isometry(q, a, b), h.isometry(a, a, b)), h.dist(q, a), 1e-7,
             "isometry preserves distances");
        auto k = h.chart(a);
        near(h.dist(h.ground(a), h.from_chart(k[0], k[1])), 0, 1e-8, "Klein round trip");
        near(h.height(h.lift(o, 9)), 9, 1e-10, "normal height");
        rejects([&] { h.from_chart(1, 0); }, "chart boundary rejected");
        rejects([&] { h.dist(o, {0, 0, 0, 0}); }, "invalid point rejected");
        rejects([&] { h.exp(o, {0, std::numeric_limits<double>::infinity(), 0, 0}); }, "nonfinite rejected");
        for (double radius : {0., .01, .75, 3.5, 5.})
            for (double elevation : {-1.2, -.2, 0., .3, 1.2})
                for (double azimuth : {-.8, .3, 2.7})
                    for (double yaw : {-.35, 0., 1.8}) {
                        const auto point = h.point(radius * L, azimuth, elevation * L);
                        const auto ground = h.ground(point);
                        const auto actual = h.frame(point, yaw);
                        const auto east = h.transport(ground, point, h.transport(o, ground, {0, 1, 0, 0}));
                        const auto north = h.transport(ground, point, h.transport(o, ground, {0, 0, 0, 1}));
                        const auto up = h.transport(ground, point, {0, 0, 1, 0});
                        const std::array expected{east * std::cos(yaw) - north * std::sin(yaw), up,
                                                  east * std::sin(yaw) + north * std::cos(yaw)};
                        const std::array axes{actual.east, actual.up, actual.north};
                        for (std::size_t axis = 0; axis < axes.size(); ++axis) {
                            near(axes[axis].t, expected[axis].t, 2e-10 * (1 + std::abs(expected[axis].t)),
                                 "frame matches independent generic transport time component");
                            near(axes[axis].x, expected[axis].x, 2e-10 * (1 + std::abs(expected[axis].x)),
                                 "frame matches independent generic transport east component");
                            near(axes[axis].y, expected[axis].y, 2e-10 * (1 + std::abs(expected[axis].y)),
                                 "frame matches independent generic transport normal component");
                            near(axes[axis].z, expected[axis].z, 2e-10 * (1 + std::abs(expected[axis].z)),
                                 "frame matches independent generic transport north component");
                            near(h3::norm(axes[axis]), 1, 2e-8, "optimized frame retains physical unit norm");
                            near(h3::dot(point, axes[axis]), 0, 2e-8 * (1 + point.t),
                                 "optimized frame remains tangent across height and curvature");
                        }
                        near(h3::dot(actual.east, actual.north), 0, 2e-8,
                             "optimized frame keeps ground axes orthogonal");
                    }
        rejects([&] { h.frame(a, std::numeric_limits<double>::quiet_NaN()); },
                "nonfinite frame yaw rejected");
        for (double boost : {0.0, .7, 3.5})
            for (double elevation : {-.3, 0.0, .4})
                for (double yaw : {-.81, .33}) {
                    const auto point = h.point(boost * L, .62, elevation * L);
                    const auto frame = h.frame(point, yaw);
                    const auto direction = h3::unit(frame.east * .3 + frame.up * .4 + frame.north * .8);
                    for (double distance : {1e-8, .001, .23, 1.5 * L}) {
                        const auto expected = direction * distance;
                        const auto endpoint = h.exp(point, expected);
                        const auto recovered = h.log(point, endpoint);
                        require(h3::norm(recovered - expected) < 2e-7 * (1 + distance),
                                "half-chord log recovers known physical tangent across boosts and scales");
                        near(h3::dot(point, recovered), 0, 2e-7 * (1 + distance),
                             "half-chord log remains native tangent after coefficient reuse");
                        near(h.dist(point, endpoint), distance, 2e-7 * (1 + distance),
                             "native exponential retains independently specified physical distance");
                    }
                }
    }
    rejects([] { h3::Space h(0); }, "invalid curvature rejected");
    hyperbolic_interpolation();
    spherical_geometry();
    const h3::Space flat(0, h3::Geometry::Flat);
    const auto a = flat.from_fermi(109, -52, 12);
    const auto b = flat.from_fermi(112, -48, 12);
    const auto tangent = flat.log(a, b);
    require(flat.flat() && flat.curvature() == 0 && tangent.t == 0, "flat space has zero curvature and Cartesian tangents");
    near(flat.dist(a, b), 5, 1e-12, "flat distance obeys Pythagoras away from the origin");
    near(flat.dist(flat.exp(a, tangent), b), 0, 1e-12, "flat exponential inverts logarithm in physical metres");
    near(flat.dist(flat.interpolate(a, b, .5), flat.from_fermi(110.5, -50, 12)), 0, 1e-12,
         "flat geodesics are straight");
    near(flat.norm(flat.transport(a, b, tangent) - tangent), 0, 1e-12, "flat transport preserves heading");
    require(flat.distance_key(a, b) > flat.distance_limit(4.99) && flat.distance_key(a, b) < flat.distance_limit(5.01),
            "flat range tests use displacement even far from the origin");
    const auto chart = flat.chart(a);
    near(flat.dist(flat.ground(a), flat.from_chart(chart[0], chart[1])), 0, 1e-12,
         "flat chart round-trips ground positions");
}
static void terrain(const fs::path &root) {
    auto c = content(root);
    for (auto &recipe : c.maps) {
        Terrain t(recipe, 8147);
        auto &h = t.space();
        int bridges = 0, water = 0, cliffs = 0;
        for (auto &n : t.nodes()) {
            bridges += n.sample.bridge;
            water += n.sample.water;
            cliffs += !n.sample.walkable && !n.sample.water;
        }
        require(recipe.rivers == 0 || bridges > 20, "crossing map has bridge nodes");
        require(recipe.rivers == 0 || water > 100, "crossing map has blocked water");
        require(cliffs > 0, "blocked slopes/boundary exist");
        for (int i = 0; i < static_cast<int>(default_faction_count); ++i) {
            auto route = t.path(t.homes()[i], t.homes()[(i + 1) % default_faction_count]);
            require(route.size() > 2, "fortresses connected");
            require(t.route_length(route) + 1e-7 >=
                        h.dist(t.nodes()[route.front()].point, t.nodes()[route.back()].point),
                    "surface route no shorter than ambient geodesic");
            auto p = t.nodes()[route[0]].point;
            for (std::size_t j = 1; j < route.size(); ++j) {
                auto goal = t.nodes()[route[j]].point;
                int count = 0;
                while (h.dist(p, goal) > .002 && count++ < 200) {
                    auto next = t.advance(p, goal, .24);
                    if (next.travelled <= 1e-7) {
                        std::cerr.precision(17);
                        const auto kp = h.chart(p), kg = h.chart(goal);
                        const auto sp = t.sample(p), sg = t.sample(goal);
                        std::cerr << "Terrain stall map=" << recipe.id << " faction=" << i
                                  << " edge=" << route[j - 1] << "->" << route[j] << " step=" << count
                                  << " remaining=" << h.dist(p, goal) << " pK=(" << kp[0] << ',' << kp[1]
                                  << ") goalK=(" << kg[0] << ',' << kg[1] << ") pHeight=" << sp.height
                                  << " pLegal=" << sp.walkable << " pWater=" << sp.water
                                  << " goalHeight=" << sg.height << " goalLegal=" << sg.walkable << '\n';
                        for (int probe = 0; probe <= 100; ++probe) {
                            const auto point = h.interpolate(h.ground(p), h.ground(goal), probe / 100.0);
                            const auto sample = t.sample(point);
                            if (!sample.walkable) {
                                const auto k = h.chart(point);
                                const auto frame = h.frame(point);
                                const double east = (t.sample(h.exp(point, frame.east * .15)).height -
                                                     t.sample(h.exp(point, frame.east * -.15)).height) /
                                                    .3;
                                const double north = (t.sample(h.exp(point, frame.north * .15)).height -
                                                      t.sample(h.exp(point, frame.north * -.15)).height) /
                                                     .3;
                                std::cerr << "First blocked remainder fraction=" << probe / 100.0 << " K=("
                                          << k[0] << ',' << k[1] << ") height=" << sample.height
                                          << " water=" << sample.water << " bridge=" << sample.bridge
                                          << " inducedSlope="
                                          << std::hypot(east, north) / h.cosine(sample.height / h.radius())
                                          << '\n';
                                break;
                            }
                        }
                    }
                    require(next.travelled > 1e-7, "legal route never stalls");
                    require(t.legal(next.point), "movement never enters blocked water/cliff");
                    require(next.travelled <= .24001, "surface speed bound");
                    near(h.height(next.point), t.sample(h.ground(next.point)).height, 1e-8,
                         "movement grounded");
                    p = next.point;
                }
                require(h.dist(p, goal) < .002, "edge arrival");
            }
        }
        if (recipe.rivers) {
            const auto forbidden = h.spherical() ? h.from_fermi(0, 12) : h.from_chart(0, .2);
            require(!t.legal(forbidden), "river away from bridges blocked");
        }
    }
}
static void values() {
    ActorValues a(100, 3), b(100, 3);
    a.damage(35);
    near(b.health(), 100, 1e-9, "instances independent");
    require(a.add({"kit", Value::MoveSpeed, .5, 1.2, 0}), "equipment modifier added");
    require(a.add({"spell", Value::MoveSpeed, .5, .8, 10}), "spell added");
    near(a.effective(Value::MoveSpeed), 3.84, 1e-9, "additive then multiplicative");
    a.remove("kit");
    near(a.effective(Value::MoveSpeed), 2.8, 1e-9, "removal preserves other contributor");
    a.add({"kit", Value::MoveSpeed, .5, 1.2, 0});
    a.expire(10);
    near(a.effective(Value::MoveSpeed), 4.2, 1e-9, "expiry preserves permanent contributor");
    a.remove("kit");
    a.set_base(Value::MaxHealth, 50);
    near(a.health(), 50, 1e-9, "lower max clamps current");
    a.set_base(Value::MaxHealth, 150);
    near(a.health(), 50, 1e-9, "increased max does not heal");
    a.set_base(Value::MoveSpeed, 5);
    near(a.health(), 50, 1e-9, "unrelated edit does not heal");
    a.damage(500);
    a.heal(50);
    near(a.health(), 0, 1e-9, "healing does not revive");
    require(!a.add({"bad", Value::MoveSpeed, 0, std::numeric_limits<double>::quiet_NaN(), 0}),
            "invalid modifier rejected");
    near(a.effective(Value::HealthCurrent), a.health(), 1e-9, "read-only health resolves to lifecycle owner");
    require(!a.set_base(Value::HealthCurrent, 99), "read-only value rejects base writes");

    ActorValueSetup setup;
    setup.initial_pools[static_cast<unsigned>(Pool::Health)] = 54;
    setup.initial_pools[static_cast<unsigned>(Pool::Mana)] = 32;
    setup.initial_pools[static_cast<unsigned>(Pool::Stamina)] = 20;
    setup.initial_morale = .75;
    ActorValues seeded(100, 3, 90, 4, 100, 19, 6.3, setup);
    require(seeded.health() == 54 && seeded.mana() == 32 && seeded.stamina() == 20 && seeded.morale == .75,
            "authored initial values set current points independently of capacity");
    require(!seeded.set_base(Value::MaxEnergy, 50) && !seeded.set_pool(Value::EnergyCurrent, 10),
            "value writes cannot create an unauthored ability pool");
}
static void catalog_tests(const fs::path &root) {
    auto c = content(root);
    require(c.units.contains("core:swordsman") && !c.units.contains("wardens:lantern_warden") &&
                !c.units.contains("wardens:road_vanguard"), "shipped melee roster retains the swordsman");
    const auto &catapult = c.units.at("core:catapult");
    require(!catapult.discover && !catapult.menu && !catapult.reinforce && catapult.spawn &&
                c.attacks.contains(catapult.attack) && c.visuals.contains(catapult.pose_art),
            "the catapult is reserved for explicit native fixtures and authored uses");
    require(c.packs.size() == 2 && c.behaviors.contains("wardens:guardian_policy"), "explicit enabled mod loaded");
    const auto fixture = root / "out/tests/invalid_content";
    fs::create_directories(fixture / "mods/broken");
    std::ofstream(fixture / "enabled-mods.json") << R"({"schema":1,"enabled":["broken"]})";
    std::ofstream(fixture / "mods/broken/pack.json")
        << R"({"schema":1,"api":1,"id":"broken","dependencies":["core"],"files":["defs.json"]})";
    std::ofstream(fixture / "mods/broken/defs.json")
        << R"({"schema":1,"units":[{"id":"broken:oops","name":"Bad","attack":"missing:attack","appearance":"core:soldier","capabilities":["move","melee"]}]})";
    rejects([&] { c = load_catalog(root / "assets", fixture); }, "invalid candidate rejected");
    try {
        load_catalog(root / "assets", fixture);
    } catch (const std::exception &error) {
        const std::string message = error.what();
        require(message.find("defs.json") != std::string::npos &&
                    message.find("broken:oops") != std::string::npos,
                "cross-reference errors identify owning file and definition");
    }
    require(c.behaviors.contains("wardens:guardian_policy"), "invalid load leaves published catalog intact");
    std::ofstream(fixture / "mods/broken/defs.json") << R"({"schema":1,"schema":2})";
    rejects([&] { load_catalog(root / "assets", fixture); }, "duplicate JSON key rejected");
    std::ofstream(fixture / "mods/broken/pack.json")
        << R"({"schema":1,"api":1,"id":"broken","dependencies":["core"],"files":["../escape.json"]})";
    rejects([&] { load_catalog(root / "assets", fixture); }, "path escape rejected");
    std::ifstream builtin(root / "assets/core/definitions.json");
    nlohmann::json original;
    builtin >> original;
    const auto &units = original.at("units");
    const auto swordsman = std::find_if(units.begin(), units.end(), [](const auto &definition) {
        return definition.at("id") == "core:swordsman";
    });
    require(swordsman != units.end(), "core swordsman definition exists");
    auto unit = *swordsman;
    unit["health"] = 217;
    unit["initial_values"]["health.current"] = 186;
    auto faction = original["factions"][0];
    faction["short"] = "Reforged";
    auto map = original["maps"][0];
    map["name"] = "Reforged March";
    auto preset = original["presets"][0];
    preset["name"] = "Modded armistice";
    for (int i = 0; i < static_cast<int>(default_faction_count); ++i)
        for (int j = 0; j < static_cast<int>(default_faction_count); ++j)
            preset["relations"][i][j] = i == j ? 1 : 0;
    auto scenario = original["scenario"];
    scenario["starting_per_faction"] = 8;
    scenario["relations"] = preset["relations"];
    nlohmann::json replacement = {{"schema", 1},   {"units", {unit}},     {"factions", {faction}},
                                  {"maps", {map}}, {"presets", {preset}}, {"scenario", scenario}};
    std::ofstream(fixture / "mods/broken/defs.json") << replacement.dump();
    std::ofstream(fixture / "mods/broken/pack.json")
        << R"({"schema":1,"api":1,"id":"broken","dependencies":["core"],"replace":true,"files":["defs.json"]})";
    auto replaced = load_catalog(root / "assets", fixture);
    require(replaced.units.at("core:swordsman").health == 217 &&
                replaced.units.at("core:swordsman").value_setup.initial_pools[static_cast<unsigned>(Pool::Health)] == 186 &&
                replaced.factions[0].short_name == "Reforged",
            "whole-record unit/faction replacements preserve stable identities");
    require(replaced.maps[0].name == "Reforged March" && replaced.presets[0].name == "Modded armistice",
            "map/preset replacement preserves record order");
    require(replaced.scenario.starting_per_faction == 8, "scenario replaced as one complete record");
    std::ofstream(fixture / "mods/broken/pack.json")
        << R"({"schema":1,"api":1,"id":"broken","dependencies":["core"],"replace":false,"files":["defs.json"]})";
    rejects([&] { load_catalog(root / "assets", fixture); },
            "all replacement categories require explicit permission");

    std::ofstream(fixture / "mods/broken/pack.json") << R"({"schema":1,"api":1,"id":"broken",
        "dependencies":["core"],"files":["defs.json"],"sessions":[{"id":"broken:duel","name":"Test Duel",
        "description":"Two factions on an authored map.","map":"broken:meadow","scenario":"broken:duel"}]})";
    map["id"] = "broken:meadow";
    map["home_sites"] = {{30, 25}, {-30, -25}};
    nlohmann::json custom = {{"schema", 1}, {"maps", {map}},
                             {"factions", {{{"id", "broken:teal"}, {"name", "Teal"}, {"short", "Teal"},
                                            {"color", {.2, .6, .7}}}}},
                             {"scenarios", {{{"id", "broken:duel"}, {"factions", {"broken:teal", "core:ashen"}},
                                              {"relations", {{1, -1}, {0, 1}}}, {"deployment_script", "setup.lua"}}}}};
    std::ofstream(fixture / "mods/broken/defs.json") << custom.dump();
    std::ofstream(fixture / "mods/broken/setup.lua") << "return function(factions) return {[factions[1]]=2,[factions[2]]=3} end";
    const auto sessions = discover_sessions(root / "assets", fixture, {});
    require(sessions.back().id == "broken:duel" && sessions.back().map == "broken:meadow",
            "a pack contributes a menu entry without native registration");
    const auto duel = load_catalog(root / "assets", fixture, {}, sessions.back().scenario, sessions.back().map);
    require(duel.factions.size() == 2 && duel.factions[0].id == "broken:teal" && duel.presets.empty(),
            "a scenario selects and orders only its authored factions and compatible presets");
    const auto &duel_map = duel.maps.back();
    const Terrain terrain(duel_map, 8147);
    require(terrain.homes().size() == 2 &&
                terrain.space().dist(terrain.keep_base(0), terrain.space().from_fermi(30, 25)) < .001,
            "an authored home becomes a native point");
    const auto world = std::make_unique<World>(duel, terrain);
    require(world->factions()[0].alive == 2 && world->factions()[1].alive == 3 && world->relation(1, 0) == 0 &&
                !world->spawn("core:swordsman", 2),
            "the Lua plan populates the active factions through native spawn checks");
    std::ofstream(fixture / "mods/broken/setup.lua") << "return function() return {['foreign:team']=3} end";
    rejects([&] { load_catalog(root / "assets", fixture, {}, "broken:duel"); },
            "deployment rejects a faction outside the active roster");
}
static void lua_tests(const fs::path &root) {
    auto c = content(root);
    LuaPolicy p(c.behaviors.at("wardens:guardian_policy"));
    PolicyContext ctx{
        11, 100, 100, false, {{12, 9, 30, 78, true, false, true}, {13, 5, 100, 100, false, true, false}}};
    auto d = p.plan(ctx);
    require(d.intent == PolicyIntent::Guard && d.target == 12, "Lua chooses injured allied support");
    ctx.nearby[0].health = 78;
    require(p.plan(ctx).intent == PolicyIntent::Advance, "Lua returns to advance when support healthy");
    ctx.ignore_injured = true;
    require(p.plan(ctx).intent == PolicyIntent::Flank, "authored exception changes decision");
    LuaPolicy runaway({"test:runaway", "return function() while true do end end", "test"});
    rejects([&] { runaway.plan(ctx); }, "runtime instruction budget enforced");
    rejects([&] { LuaPolicy p2({"test:loop", "while true do end", "test"}); },
            "load-time instruction budget enforced");
    LuaPolicy memory({"test:memory", "return function() local a=string.rep('x',4000000) end", "test"});
    rejects([&] { memory.plan(ctx); }, "memory budget enforced without host crash");
    LuaPolicy forbidden({"test:forbidden", "return function() os.execute('bad') end", "test"});
    rejects([&] { forbidden.plan(ctx); }, "OS unavailable");
    require(p.memory_bytes() < 2 * 1024 * 1024, "policy within memory budget");
}
static void identity(const fs::path &root) {
    static_assert(!std::is_move_constructible_v<World>);
    auto c = content(root);
    Terrain t(c.maps[0], 8147);
    auto w = std::make_unique<World>(c, t, false);
    w->reinforce_rate = 0;
    auto a = w->spawn("core:swordsman", 0, t.surface(h3::origin())),
         b = w->spawn("core:swordsman", 0, t.surface(h3::origin()));
    require(a.ref != b.ref, "independent RefIds share BaseId");
    w->damage_actor(a, 25);
    near(w->inspect(b)->values.health(), 115, 1e-9, "live instance values independent");
    w->damage_actor(a, 1000);
    require(!w->inspect(a) && !w->resolve(a.ref), "dead actor immediately not addressable");
    w->step();
    auto new_actor = w->spawn("core:swordsman", 0, t.surface(h3::origin()));
    require(new_actor.ref != a.ref && new_actor.generation != a.generation,
            "slot reuse increments generation and independent RefId");
    require(!w->set_value(a, Value::MoveSpeed, 12), "stale mutation rejected");
    auto other = std::make_unique<World>(c, t, false);
    require(!other->inspect(new_actor), "foreign epoch rejected");
}
static void spatial() {
    h3::Space h(32);
    Entities e(912);
    for (int i = 0; i < 200; ++i)
        e.create("test:unit", i % 4, h.point((i * 37) % 100, i * 2.399963, (i % 7 - 3) * 3), 100, 3);
    SpatialIndex index;
    index.rebuild(e, h);
    for (int i = 0; i < 30; ++i) {
        auto p = h.point(i * 2.1, i * .7, 5);
        const double range = 3 + i % 24;
        const auto candidates = index.query(p, range, h);
        for (auto handle : e.live())
            if (h.dist(p, e.get(handle)->position) <= range)
                require(std::find(candidates.begin(), candidates.end(), handle) != candidates.end(),
                        "conservative chart candidates cover every intrinsic neighbor");
    }
    for (double L : {8.0, 32.0, 160.0}) {
        h3::Space curved(L);
        for (double radial : {0.0, L * 1.3})
            for (double yaw : {0.0, .83, 2.4}) {
                const auto feet = curved.point(radial, -.61, 2);
                const auto adjacent = curved.offset(feet, 1.1, 0, 0, yaw);
                const auto clear = curved.offset(feet, 1.24, 0, 0, yaw);
                require(bodies_overlap(curved, feet, .58, 1.9, adjacent, .58, 1.9),
                        "physical capsule contact survives curvature, translation and rotated local axes");
                require(!bodies_overlap(curved, feet, .58, 1.9, clear, .58, 1.9),
                        "separated flat native capsules remain clear in rotated curved frames");
                const auto stair_neighbor = curved.offset(feet, 0, 1.2, 0);
                require(curved.dist(feet, stair_neighbor) > 1.16 &&
                            bodies_overlap(curved, feet, .58, 1.9, stair_neighbor, .58, 1.9),
                        "torso overlap on stairs is detected even when feet-distance test would miss it");
                const auto upper_floor = curved.offset(feet, 0, 3.6, 0);
                require(!bodies_overlap(curved, feet, .58, 1.9, upper_floor, .58, 1.9),
                        "actors on vertically separated storeys do not block each other");
                require(bodies_overlap(curved, feet, 1.2, 2.7, curved.offset(feet, .3, 2, .2, yaw), .58, 1.9),
                        "different native body heights and radii share real capsule-axis admission");
            }
        struct Contact {
            double x, y, z, radius_a, height_a, radius_b, height_b;
            bool overlaps;
        };
        const std::array contacts{
            Contact{1.1, 0, 0, .58, 1.9, .58, 1.9, true},  Contact{1.17, 0, 0, .58, 1.9, .58, 1.9, false},
            Contact{0, 1.8, 0, .58, 1.9, .58, 1.9, true},  Contact{0, 1.91, 0, .58, 1.9, .58, 1.9, false},
            Contact{.9, 1.4, 0, .58, 1.9, .58, 1.9, true}, Contact{.9, 1.5, 0, .58, 1.9, .58, 1.9, false},
            Contact{0, 3.6, 0, .58, 1.9, .58, 1.9, false}, Contact{5, 0, 0, .58, 1.9, .58, 1.9, false},
            Contact{0, 5.9, 0, .2, 6, .2, 6, true},        Contact{0, 6.01, 0, .2, 6, .2, 6, false},
            Contact{0, 1.1, 0, .58, .6, .58, .6, true},    Contact{0, 1.17, 0, .58, .6, .58, .6, false},
            Contact{0, 6.005, 0, 3.01, 6, 3, 6, true},     Contact{0, 6.02, 0, 3.01, 6, 3, 6, false}};
        for (double radial : {0., L * 1.3, L * 5})
            for (double height : {-L * .2, 0., L * .7}) {
                const auto a = curved.point(radial, .93, height);
                for (const auto &contact : contacts) {
                    const auto b = curved.offset(a, contact.x, contact.y, contact.z);
                    require(bodies_overlap(curved, a, contact.radius_a, contact.height_a, b, contact.radius_b,
                                           contact.height_b) == contact.overlaps,
                            "capsule broad rejection preserves known contacts, storeys and extreme aspect "
                            "ratios");
                }
            }
    }
    rejects([&] { bodies_overlap(h, h3::origin(), -.1, 1.9, h3::origin(), .58, 1.9); },
            "negative capsule dimensions reject");
    rejects([&] { bodies_overlap(h, h3::origin(), .58, 1.9, {}, .58, 1.9); },
            "capsule overlap rejects invalid native points");
    rejects(
        [&] {
            bodies_overlap(h, h3::origin(), .58, 1.9, h3::origin(), std::numeric_limits<double>::infinity(),
                           1.9);
        },
        "capsule overlap rejects nonfinite dimensions");
}
static void combat_tests(const fs::path &root) {
    auto c = content(root);
    Terrain t(c.maps[0], 8147);
    const auto p = t.surface(h3::origin());
    auto &h = t.space();
    for (auto base : {"core:swordsman", "core:archer", "core:cleric", "core:catapult"}) {
        auto w = std::make_unique<World>(c, t, false);
        w->reinforce_rate = 0;
        w->ai = false;
        auto a = w->spawn(base, 0, p);
        w->possess(a);
        w->combat = false;
        for (int i = 0; i < 20; ++i)
            w->step();
        const bool heal = std::string(base) == "core:cleric";
        const double distance = std::string(base) == "core:swordsman" ? 1.8 : 12;
        auto b = w->spawn("core:archer", heal ? 0 : 1, t.surface(h.offset(p, distance, 0, 0)));
        if (heal)
            w->damage_actor(b, 50);
        w->replan();
        w->combat = true;
        const double before = w->inspect(b)->values.health();
        require(w->use_primary(a, b), "primary native capability executes");
        for (int tick = 0; tick < 24 && w->inspect(a)->attack_flash <= 0; ++tick)
            w->step();
        require(w->inspect(a)->attack_flash > 0 && w->inspect(a)->flash == 0,
                "successful native attack publishes a separate animation signal");
        w->damage_actor(a, 1);
        require(w->inspect(a)->flash > 0 && w->inspect(a)->attack_flash == .3,
                "hit feedback does not replace weapon animation timing");
        for (int i = 0; i < 100; ++i)
            w->step();
        if (heal)
            require(w->inspect(b) && w->inspect(b)->values.health() > before,
                    "healing consumer restored health");
        else
            require(!w->inspect(b) || w->inspect(b)->values.health() < before,
                    "melee/projectile/siege consumer damaged target");
        if (std::string(base) == "core:archer" || std::string(base) == "core:catapult")
            require(w->stats().shots > 0 && w->stats().hits > 0, "projectile flight and impact exercised");
    }
    auto w = std::make_unique<World>(c, t, false);
    w->reinforce_rate = 0;
    auto fortress = w->fortresses()[1].handle;
    require(w->damage_fortress(fortress, 10000, 0), "fortress damage uses enemy eligibility");
    require(w->fortresses()[1].ruined, "fortress fell");
    for (int i = 0; i < 962; ++i)
        w->step();
    require(!w->fortresses()[1].ruined && w->stats().rebuilds == 1, "bounded native rebuild lifecycle");
}
static void diplomacy(const fs::path &root) {
    auto c = content(root);
    Terrain t(c.maps[0], 8147);
    auto w = std::make_unique<World>(c, t, false);
    w->reinforce_rate = 0;
    const auto p = t.surface(h3::origin());
    auto a = w->spawn("core:archer", 0, p);
    w->possess(a);
    w->combat = false;
    for (int i = 0; i < 20; ++i)
        w->step();
    auto b = w->spawn("core:swordsman", 1, t.surface(t.space().offset(p, 14, 0, 0)));
    w->replan();
    w->combat = true;
    require(test::launch(*w, a, b), "projectile in flight before diplomacy edit");
    const auto hp = w->inspect(b)->values.health();
    w->set_relation(0, 1, 0);
    require(w->relation(1, 0) == -1, "asymmetric outgoing diplomacy preserved");
    require(!w->inspect(a)->target, "invalid existing target cleared immediately");
    for (int i = 0; i < 100; ++i)
        w->step();
    near(w->inspect(b)->values.health(), hp, 1e-9, "in-flight projectile respects changed diplomacy");
    w->set_relation(0, 1, 1);
    require(w->relation(0, 1) == 1 && w->relation(1, 0) == -1, "asymmetric ally allowed");
    w->set_relation(2, 3, 1, true);
    require(w->relation(3, 2) == 1, "mirrored changes explicit");
    require(!w->set_relation(0, 0, -1), "own faction always allied");
}
static void tactics(const fs::path &root) {
    auto c = content(root);
    Terrain t(c.maps[0], 8147);
    auto w = std::make_unique<World>(c, t, false);
    // This group checks the retained legacy planner used by older learned
    // controllers. Ordinary factory-installed Lua has separate bot_policies tests.
    w->set_actor_control_source({});
    w->reinforce_rate = 0;
    w->combat = false;
    const auto p = t.surface(h3::origin());
    auto &h = t.space();
    for (int i = 0; i < 2; ++i)
        w->spawn("core:swordsman", 0, p);
    for (int i = 0; i < 12; ++i)
        w->spawn("core:swordsman", 1, t.surface(h.offset(p, 10, 0, 0)));
    w->replan();
    auto state = [&]() {
        for (auto &s : w->squads())
            if (s.faction == 0)
                return s.state;
        return ActorState::Player;
    };
    require(state() == ActorState::Retreating, "outnumbered company retreats");
    w->set_relation(0, 2, 1);
    std::vector<Handle> allies;
    for (int i = 0; i < 18; ++i)
        allies.push_back(w->spawn("core:swordsman", 2, t.surface(h.offset(p, -7, 0, 0))));
    w->replan();
    require(state() != ActorState::Retreating, "nearby allied force changes tactical decision");
    for (auto ally : allies)
        w->damage_actor(ally, 1000);
    w->replan();
    require(state() == ActorState::Retreating, "removing allied support reverses decision");
    auto lua_catalog = c;
    test::add_guardian(lua_catalog);
    auto lua_world = std::make_unique<World>(lua_catalog, t, false);
    lua_world->set_actor_control_source({}); // Explicit legacy intent-binding fixture.
    lua_world->reinforce_rate = 0;
    auto ward = lua_world->spawn(test::guardian_base, 0, p);
    auto patient = lua_world->spawn("core:cleric", 0, t.surface(h.offset(p, 7, 0, 0)));
    lua_world->damage_actor(patient, 35);
    for (int i = 0; i < 14; ++i)
        lua_world->step();
    require(lua_world->inspect(ward) && lua_world->inspect(ward)->guard == patient,
            "enabled mod behavior changes real actor intent");
    lua_world->set_relation(0, 1, 1);
    require(lua_world->stats().lua_calls > 0 && lua_world->stats().lua_errors == 0,
            "native world executes bounded Lua policy");
}
static void possession(const fs::path &root) {
    auto c = content(root);
    test::add_guardian(c);
    Terrain t(c.maps[0], 8147);
    auto w = std::make_unique<World>(c, t, false);
    w->reinforce_rate = 0;
    w->combat = false;
    auto a = w->spawn(test::guardian_base, 0, t.surface(h3::origin()));
    w->damage_actor(a, 20);
    w->add_modifier(a, {"spell:haste", Value::MoveSpeed, 1, 1.2, 300});
    const auto hp = w->inspect(a)->values.health();
    const auto speed = w->inspect(a)->values.effective(Value::MoveSpeed);
    require(w->possess(a), "can possess compatible live unit");
    const auto before = w->inspect(a)->position;
    w->player_intent({1, 0, false, false, {}});
    for (int i = 0; i < 30; ++i)
        w->step();
    require(t.space().dist(before, w->inspect(a)->position) > speed * .94,
            "possessed movement uses effective actor speed");
    near(w->inspect(a)->values.velocity, speed, .03, "inspected actual velocity matches movement limit");
    near(w->inspect(a)->values.health(), hp, 1e-9, "controller transfer preserves health");
    w->release();
    require(w->inspect(a)->controller == Controller::SquadAI && w->inspect(a)->handle == a,
            "release returns same instance to AI");
    require(w->inspect(a)->values.modifiers().size() == 2,
            "equipment and spell preserved through possession");
    w->possess(a);
    w->damage_actor(a, 10000);
    w->step();
    require(!w->possessed() && !w->inspect(a), "death safely releases possession");
}
static void replay(const fs::path &root) {
    auto c = content(root);
    test::add_guardian(c);
    Terrain t(c.maps[0], 8147);
    {
        auto flags = std::make_unique<World>(c, t, false);
        const auto actor = flags->spawn("core:swordsman", 0);
        require(actor && flags->ai_enabled(actor), "replay flag fixture starts with an autonomous actor");
        const auto original = flags->digest();
        require(flags->set_ai(actor, false) && flags->digest() != original,
                "disabling an actor's AI changes the replay fingerprint immediately");
        require(flags->set_ai(actor, true) && flags->digest() == original,
                "restoring an idle actor's AI restores the previous fingerprint");
        auto before = flags->digest();
        flags->ai = false;
        require(flags->digest() != before, "the global AI gate changes the replay fingerprint");
        before = flags->digest();
        flags->combat = false;
        require(flags->digest() != before, "the combat gate changes the replay fingerprint");
        before = flags->digest();
        flags->combat_miss_penalty = false;
        require(flags->digest() != before, "the learning penalty gate changes the replay fingerprint");
        before = flags->digest();
        flags->reinforce_rate = 0;
        require(flags->digest() != before, "the reinforcement rate changes the replay fingerprint");
        before = flags->digest();
        flags->set_team_spawn_paused(0, true);
        require(flags->digest() != before, "pausing a team's deployment changes the replay fingerprint");
        before = flags->digest();
        flags->set_population_per_team(flags->population_limit / flags->faction_count());
        require(flags->digest() != before, "per-team and combined limits remain distinguishable at the same total");
        before = flags->digest();
        require(flags->set_god(actor, true) && flags->digest() != before,
                "actor damage protection changes the replay fingerprint");
        before = flags->digest();
        require(flags->set_immortal(actor, true) && flags->digest() != before,
                "actor survival protection changes the replay fingerprint");
        before = flags->digest();
        require(flags->possess(actor) && flags->digest() != before,
                "transferring an actor to the player changes the replay fingerprint");
        auto matching = std::make_unique<World>(c, t, false);
        const auto other_actor = matching->spawn("core:swordsman", 0);
        matching->ai = matching->combat = matching->combat_miss_penalty = false;
        matching->reinforce_rate = 0;
        matching->set_team_spawn_paused(0, true);
        matching->set_population_per_team(matching->population_limit / matching->faction_count());
        require(other_actor && matching->set_god(other_actor, true) && matching->set_immortal(other_actor, true) &&
                    matching->possess(other_actor) && matching->digest() == flags->digest(),
                "matching control states compare equally across separate world epochs");
    }
    auto a = std::make_unique<World>(c, t), b = std::make_unique<World>(c, t);
    for (int i = 0; i < 180; ++i) {
        a->step();
        b->step();
        require(a->digest() == b->digest(), "same-build seeded fixed-step replay agrees across world epochs");
    }
    require(a->stats().peak_actors >= 64, "populated battle exercised");
    require(a->stats().lua_calls > 0, "content-selected Lua policies ran in populated battle");
    for (auto handle : a->actors())
        require(t.legal(a->inspect(handle)->position), "all populated actors on legal surface");
}
static void arena_rounds(const Catalog &catalog, const Terrain &terrain) {
    SpawnRosters rosters;
    rosters.fill(std::vector<std::string>{});
    rosters[0] = rosters[1] = std::vector<std::string>{"core:swordsman"};
    SpawnPauses pauses{};
    pauses[1] = true;
    {
        auto regular = std::make_unique<World>(catalog, terrain, true, 15, std::nullopt, false, rosters, 3,
                                               std::nullopt, pauses);
        require(regular->factions()[0].alive == 3 && regular->factions()[1].alive == 0,
                "paused regular Arena team skips its opening deployment");
        regular->combat = false;
        regular->reinforce_rate = 3;
        const auto advance = [&](int steps) {
            for (int i = 0; i < steps; ++i)
                regular->step();
        };
        advance(90);
        require(regular->factions()[1].alive == 0, "paused team cannot reinforce");
        regular->set_team_spawn_paused(1, false);
        advance(90);
        require(regular->factions()[1].alive == 3 &&
                    regular->spawn_class_allowed(1, "core:swordsman") && !regular->spawn_class_allowed(1, "core:archer"),
                "unpausing restores the team's selected classes");
        regular->set_team_spawn_paused(1, true);
        require(regular->factions()[1].alive == 3, "pausing leaves current fighters in play");
    }
    auto world = std::make_unique<World>(catalog, terrain, true, 15, std::nullopt, false, rosters, 3,
                                       ArenaRules{.fighters_per_team = 3, .round_seconds = 10, .lives_per_fighter = 1});
    world->ai = world->combat = false;
    world->set_fast_forward(true);
    const auto &round = *world->arena_match();
    require(ArenaRules::elimination().round_seconds == 300 && round.ready() && round.round() == 1 &&
                round.seconds_left(0) == 10 && world->population() == 6,
            "elimination starts with configured time and exact team sizes");
    const auto advance = [&](int ticks) {
        for (int i = 0; i < ticks; ++i)
            world->step();
    };
    const auto defeat = [&](int team, int source) {
        for (const auto body : world->actors())
            if (const auto *actor = world->inspect(body); actor && actor->faction == team)
                require(world->damage_actor(body, actor->values.health(), source), "apply a lethal Arena hit");
    };
    const auto opening = world->actors();
    const auto player = world->start_player("core:swordsman", 0);
    require(player && world->population() == 6 && world->kill(player), "player takes an existing slot");
    advance(180);
    require(!world->player_respawning() && !world->possessed() && world->factions()[0].alive == 2 &&
                world->factions()[0].spawned == 3 && !world->spawn_reinforcement("core:swordsman", 0),
            "eliminated fighters stay out for the round");
    world->set_team_spawn_paused(1, true);
    require(world->factions()[1].alive == 3, "pause leaves the current elimination lineup intact");
    defeat(1, 0);
    advance(1);
    require(round.round() == 2 && round.wins(0) == 1 && round.last_winner() == 0 &&
                round.last_end() == ArenaMatch::End::Elimination && !round.ready() &&
                world->factions()[1].alive == 0 && !world->inspect(opening.back()) && world->corpses().empty(),
            "elimination awards a win and rebuilds the next lineup without stale bodies");
    advance(300);
    require(round.round() == 2 && round.wins(0) == 1, "one enabled team cannot accumulate rounds or wins");
    world->set_team_spawn_paused(1, false);
    advance(1);
    require(round.ready() && world->population() == 6, "unpausing starts the waiting round");
    const auto bodies = world->actors();
    const auto victim = std::ranges::find_if(bodies, [&](Handle body) { return world->inspect(body)->faction == 1; });
    require(victim != bodies.end() && world->damage_actor(*victim, world->inspect(*victim)->values.health(), 0),
            "Arena records a kill while both teams remain");
    advance(299);
    require(round.round() == 2 && round.seconds_left(world->stats().ticks) == 1, "round runs to its exact deadline");
    advance(1);
    require(round.round() == 3 && round.wins(0) == 2 && round.last_end() == ArenaMatch::End::TimeLimit &&
                world->population() == 6 && world->factions()[0].kills == 0,
            "unique kill leader wins at timeout and round kills reset");
    advance(300);
    require(round.round() == 4 && round.draws() == 1 && round.last_winner() == -1,
            "tied timeout records a draw and restarts in fast-forward");
    defeat(0, -1);
    defeat(1, -1);
    advance(1);
    require(round.round() == 5 && round.draws() == 2 && round.last_winner() == -1,
            "simultaneous full elimination is a draw");
}

static void arena_custom_rules(const Catalog &catalog, const Terrain &terrain) {
    SpawnPauses pauses;
    pauses.fill(true);
    pauses[0] = pauses[1] = false;
    SpawnRosters rosters;
    rosters[0] = rosters[1] = std::vector<std::string>{"core:swordsman"};
    const auto make = [&](ArenaRules rules) {
        auto world = std::make_unique<World>(catalog, terrain, true, 10, std::nullopt, false, rosters,
                                             std::nullopt, rules, pauses);
        world->ai = world->combat = false;
        world->set_fast_forward(true);
        return world;
    };
    const auto defeat = [](World &world, int team, int source = -1) {
        for (const auto body : world.actors())
            if (const auto *actor = world.inspect(body); actor && actor->faction == team)
                require(world.damage_actor(body, actor->values.health(), source), "defeat an Arena fighter");
    };
    {
        auto world = make({.fighters_per_team = 1, .lives_per_fighter = 2, .round_limit = 2, .respawn_seconds = 1,
                           .kill_points = 0, .death_points = 2, .survival_wins = false});
        const auto &match = *world->arena_match();
        const auto body = world->start_player("core:swordsman", 1);
        require(body && match.seconds_left(0) == -1 && match.player_lives() == 2, "unlimited time and two lives");
        for (unsigned round = 1; round <= 2; ++round) {
            const auto previous = world->possessed();
            defeat(*world, 1, 0);
            for (int tick = 0; tick < 29; ++tick)
                world->step();
            require(match.round() == round && match.score(1) == 2 && match.score(0) == 0 &&
                    world->player_respawning() && !world->possessed() && match.player_lives() == 1 &&
                    !world->start_player("core:swordsman", 0), "pending lives keep the team in the round and lock its slot");
            world->step();
            require(world->possessed() && world->possessed() != previous && match.player_lives() == 1,
                    "a fresh native body takes the same player's slot at the exact respawn tick");
            defeat(*world, 1, 0);
            world->step();
            require(match.last_winner() == 1 && match.last_end() == ArenaMatch::End::Elimination && match.wins(1) == round,
                    "score can award an elimination round to the team that ran out of lives");
        }
        const auto final_tick = world->stats().ticks;
        world->step();
        require(match.complete() && match.round() == 2 && match.match_winner() == 1 && match.score(1) == 4 &&
                world->stats().ticks == final_tick && !world->possessed(), "finite series retains its final result");
    }
    {
        auto world = make({.fighters_per_team = 1, .round_limit = 1, .score_limit = 3,
                           .kill_points = -1, .death_points = 3});
        defeat(*world, 1, 0);
        world->step();
        const auto &match = *world->arena_match();
        require(match.complete() && match.match_winner() == 1 && match.last_end() == ArenaMatch::End::ScoreLimit &&
                match.score(0) == -1 && match.score(1) == 3 && world->factions()[0].kills == 1,
                "signed score events can end a round before any respawn and leave raw kills readable");
    }
    {
        auto world = make({.fighters_per_team = 1, .respawn_seconds = 0});
        defeat(*world, 0);
        defeat(*world, 1);
        world->step();
        const auto &match = *world->arena_match();
        require(match.ready() && match.round() == 1 && world->population() == 2 &&
                world->factions()[0].spawned == 2 && world->factions()[1].spawned == 2,
                "unlimited lives survive simultaneous environmental deaths and respawn on the next tick");
    }
}

static void arena_waypost(const fs::path &root) {
    const auto catalog = load_catalog(root / "assets", {}, root / "assets/arena", {}, std::string(arena_waypost_id));
    const Terrain terrain(catalog.maps.front(), 8147);
    require(terrain.recipe().id == arena_waypost_id && terrain.recipe().arena_controls.size() == 3 &&
                terrain.playable_radius() > 2.3 * 40., "Waypost is a medium Arena with three authored controls");
    SpawnPauses pauses{};
    for (unsigned team = 2; team < catalog.factions.size(); ++team)
        pauses[team] = true;
    SpawnRosters rosters{};
    for (auto &roster : rosters)
        roster = std::vector<std::string>{"core:swordsman"};
    auto rules = ArenaRules::domination();
    rules.fighters_per_team = 1;
    rules.round_seconds = ArenaRules::unlimited;
    rules.round_limit = ArenaRules::unlimited;
    rules.score_limit = ArenaRules::unlimited;
    const auto make = [&](ArenaRules selected) {
        return std::make_unique<World>(catalog, terrain, false, 10, std::nullopt, false,
                                      rosters, std::nullopt, selected, pauses);
    };
    auto world = make(rules);
    world->ai = world->combat = false;
    const auto &match = *world->arena_match();
    require(match.ready() && match.controls().size() == 3, "Domination starts with native capture controls");
    const auto &space = terrain.space();
    for (const auto &control : match.controls())
        require(terrain.legal(control.point), "each control center has legal support");
    for (unsigned i = 0; i < match.controls().size(); ++i) {
        const auto from = match.controls()[i].point;
        const auto to = match.controls()[(i + 1) % match.controls().size()].point;
        const auto path = terrain.path(terrain.nearest(from), terrain.nearest(to));
        require(!path.empty() && terrain.route_length(path) > 55. && terrain.route_length(path) < 150.,
                "each post pair has a compact native route long enough to benefit from riding");
        std::cout << "Waypost route " << i << ": " << terrain.route_length(path) << " surface m\n";
    }
    std::array<Handle, 2> bodies{};
    for (const auto body : world->actors())
        if (const auto *actor = world->inspect(body); actor && actor->faction < 2)
            bodies[actor->faction] = body;
    for (const auto body : bodies)
        if (world->inspect(body)->mount.traveling())
            require(world->use_mount(body), "quiet capture fixture cancels opening scripted mounts");
    const auto &control = match.controls().front();
    const auto advance = [&](unsigned ticks) { for (unsigned i = 0; i < ticks; ++i) world->step(); };
    require(world->teleport(bodies[0], control.point) && world->use_mount(bodies[0]),
            "a normal fighter can mount inside an unsecured capture yard");
    advance(limits::mount_cast_ticks + 30);
    require(world->inspect(bodies[0])->mount.riding() && control.owner == -1 && control.progress == 0,
            "mounting and riding never advance capture");
    require(world->use_mount(bodies[0]), "the native mount command dismounts at the objective");
    advance(90);
    if (!(control.owner == -1 && control.attacker == 0 && control.progress >= 89)) {
        const auto *actor = world->inspect(bodies[0]);
        std::cerr << "Waypost capture debug owner " << control.owner << " attacker " << control.attacker
                  << " progress " << control.progress << " distance " << space.dist(actor->position, control.point)
                  << " mount " << static_cast<unsigned>(actor->mount.phase) << " airborne " << actor->airborne
                  << " stealth " << actor->sneaking << " disabled " << actor->action_disabled(world->time()) << '\n';
    }
    require(control.owner == -1 && control.attacker == 0 && control.progress >= 89,
            "on-foot presence makes timed capture progress");
    require(world->teleport(bodies[1], terrain.surface(space.offset(control.point, 2, 0, 0))),
            "a second team can contest the yard");
    world->step();
    require(control.contested && control.owner == -1 && control.progress == 0,
            "hostile on-foot presence interrupts capture without awarding either team");
    require(world->teleport(bodies[1], terrain.keep_position(1)), "the contesting fighter can leave");
    advance(181);
    require(control.owner == 0 && control.captures == 1 && control.attacker == -1,
            "six uncontested seconds secure the post");
    const auto score = match.score(0);
    advance(60);
    require(match.score(0) == score + 1, "held posts award one native team point every two seconds");
    require(world->teleport(bodies[0], terrain.keep_position(0)) &&
                world->teleport(bodies[1], control.point), "the opposing team can assault a held post");
    world->step();
    const auto paused_score = match.score(0);
    advance(60);
    require(control.contested && control.attacker == 1 && match.score(0) == paused_score,
            "an ongoing assault suspends the previous owner's resource scoring");
    advance(121);
    require(control.owner == 1 && control.captures == 2, "a completed assault changes banner ownership");

    auto finite_rules = rules;
    finite_rules.score_limit = 1;
    finite_rules.round_limit = 2;
    auto finite = make(finite_rules);
    finite->ai = finite->combat = false;
    for (const auto body : finite->actors())
        if (finite->inspect(body)->faction == 0)
            require(finite->teleport(body, finite->arena_match()->controls().front().point), "stage a scoring round");
    for (unsigned i = 0; i < 250 && finite->arena_match()->round() == 1; ++i)
        finite->step();
    require(finite->arena_match()->round() == 2 && finite->arena_match()->wins(0) == 1 &&
                finite->arena_match()->last_end() == ArenaMatch::End::ScoreLimit &&
                finite->arena_match()->score(0) == 0 &&
                std::ranges::all_of(finite->arena_match()->controls(), [](const auto &site) {
                    return site.owner == -1 && site.progress == 0 && site.captures == 0;
                }), "objective scores end rounds and reset ownership, progress, scores, and banners");
    auto bad_catalog = catalog;
    auto bad_map = terrain.recipe();
    bad_map.arena_controls.clear();
    const Terrain no_controls(bad_map, 8147);
    rejects([&] { World invalid(bad_catalog, no_controls, false, 10, std::nullopt, false,
                                rosters, std::nullopt, rules, pauses); },
            "held-post scoring cannot start on a map without objectives");

    auto scripted_rules = rules;
    scripted_rules.fighters_per_team = 4;
    auto scripted = make(scripted_rules);
    scripted->combat = false;
    bool saw_cast = false, saw_ride = false;
    for (unsigned i = 0; i < 1500; ++i) {
        scripted->step();
        for (const auto body : scripted->actors())
            if (const auto *actor = scripted->inspect(body)) {
                saw_cast |= actor->mount.casting();
                saw_ride |= actor->mount.riding();
            }
    }
    const auto captured = std::ranges::count_if(scripted->arena_match()->controls(), [](const auto &site) {
        return site.captures > 0;
    });
    if (!saw_cast || !saw_ride || !captured) {
        std::cerr << "Scripted waypost debug cast " << saw_cast << " ride " << saw_ride << " captured " << captured << '\n';
        for (const auto &site : scripted->arena_match()->controls())
            std::cerr << "site owner " << site.owner << " progress " << site.progress << " contested " << site.contested << '\n';
        for (const auto body : scripted->actors()) {
            const auto *a = scripted->inspect(body); const auto report = scripted->actor_control_report(body);
            double distance = 1e9;
            for (const auto &site : scripted->arena_match()->controls()) distance = std::min(distance, terrain.space().dist(a->position, site.point));
            const auto *input = scripted->actor_controls(body);
            std::cerr << a->base << " mount " << int(a->mount.phase) << " moving " << a->moving << " failed " << a->path_failed
                << " nearest " << distance << " reason " << (report ? report->reason : "none")
                << " dismount " << (input && input->dismount) << " mount_request " << (input && input->mount) << '\n';
        }
    }
    require(saw_cast && saw_ride && captured > 0, "scripted bots can cast, ride, dismount, and capture native objectives");
    std::cout << "Waypost scripted capture sites " << captured << ", path failures " << scripted->stats().path_failures << '\n';
}

static void arena(const fs::path &root) {
    const auto assets = root / "assets";
    const std::array packs{assets / "arena"};
    const auto sessions = discover_sessions(assets, root / "user", packs);
    const auto entry = std::ranges::find(sessions, "arena:combat", &SessionDef::id);
    require(entry != sessions.end() && entry->native_rules.empty() && entry->bundled_pack == packs.front(),
            "Combat Arena is a bundled sandbox session");
    require(entry->name == "Arena" && std::ranges::count(sessions, entry->map, &SessionDef::map) == 1,
            "the battlefield list has one Arena entry");
    const auto catalog = load_catalog(assets, root / "user", entry->bundled_pack, entry->scenario, entry->map);
    const Terrain terrain(catalog.maps.front(), 8147);
    near(terrain.playable_radius(), 40, 1e-6, "arena uses a compact ground disk");
    World world(catalog, terrain);
    require(world.faction_count() == default_faction_count && std::ranges::all_of(world.factions(), [&](const auto &team) {
                return team.alive == static_cast<unsigned>(catalog.scenario.starting_per_faction);
            }), "arena starts with all sandbox factions populated");
    require(world.outposts().empty() && std::ranges::none_of(world.fortresses(), [](const auto &keep) {
                return keep.handle || keep.body.handle;
            }), "arena has no capturable outposts or keeps");
    require(world.objects().size() == 3 && std::ranges::all_of(world.objects(), [](const auto &object) {
                return object.faction == -1 && !object.colliders.empty();
            }), "only the three authored cover sites have colliders");

    const auto wall = std::ranges::find(world.objects(), "arena:stone_barricade", &WorldObject::base);
    require(wall != world.objects().end(), "arena has a stone barricade");
    const auto eye = [&](double east, double north) {
        return terrain.space().offset(wall->position, east, 1.55, north, wall->yaw);
    };
    require(terrain.line_of_sight(eye(-2.65, -4), eye(-2.65, 2)) &&
                 !world.visible_at(eye(-2.65, -4), eye(-2.65, 2)) &&
                 world.visible_at(eye(5.5, -4), eye(5.5, 2)),
            "the barricade blocks a shot with room to see around it");
    {
        auto walk = std::make_unique<World>(catalog, terrain, false);
        walk->reinforce_rate = 0;
        const auto goal = terrain.surface(eye(-2.65, 2));
        const auto runner = walk->spawn("core:swordsman", 0, terrain.surface(eye(-2.65, -4)));
        require(runner && walk->move_to(runner, goal), "native navigation admits a route around the barricade");
        for (int tick = 0; tick < 240 && walk->inspect(runner)->moving; ++tick)
            walk->step();
        require(terrain.space().dist(walk->inspect(runner)->position, goal) < .4,
                "a soldier follows the route around the barricade");
    }

    double first_damage = 0, first_melee = 0;
    while (world.time() < 15) {
        world.step();
        if (first_damage == 0 && std::ranges::any_of(world.combat_texts(), [](const auto &text) {
                return text.kind == CombatTextKind::Damage;
            }))
            first_damage = world.time();
        if (first_melee == 0 && world.stats().blade_contacts > 0)
            first_melee = world.time();
    }
    require(first_damage > 0 && first_damage <= 4, "arena bots land a hostile hit within four seconds");
    if (!first_melee || first_melee > 8) {
        unsigned shown = 0;
        std::cerr << "Arena policy debug hits " << world.stats().hits << " paths " << world.stats().paths
            << " failed paths " << world.stats().path_failures << '\n';
        for (const auto body : world.actors()) if (const auto report = world.actor_control_report(body); report && shown++ < 8)
            std::cerr << world.inspect(body)->base << " " << report->reason << " failures " << report->failures << " " << report->error << '\n';
    }
    require(first_melee > 0 && first_melee <= 8, "arena bots make melee contact within eight seconds");
    require(world.stats().hits > 0 && std::ranges::any_of(world.factions(), [&](const auto &team) {
                return team.spawned > static_cast<unsigned>(catalog.scenario.starting_per_faction);
            }), "ranged combat and native reinforcements continue after contact");
    std::cout << "Arena first damage " << first_damage << " s, first melee contact " << first_melee
              << " s, path failures after 15 s " << world.stats().path_failures << '\n';

    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const auto player = world.start_player("core:swordsman", 0);
    require(player && !world.player_deployment(), "player deploys from open ground");
    require(world.kill(player), "arena player can die normally");
    for (int tick = 0; tick < 160; ++tick)
        world.step();
    const auto *respawned = world.inspect(world.possessed());
    require(respawned && respawned->faction == 0 && respawned->base == "core:swordsman" &&
                          respawned->handle != player,
            "arena respawn restores the player's class and faction");
    arena_rounds(catalog, terrain);
    arena_custom_rules(catalog, terrain);
    arena_waypost(root);
}
static void bridge_world(const fs::path &root) {
    auto c = content(root);
    Terrain t(c.maps[1], 8147);
    auto w = std::make_unique<World>(c, t, false);
    w->reinforce_rate = 0;
    w->combat = false;
    auto handle = w->spawn("core:swordsman", 0, t.nodes()[t.homes()[0]].point);
    require(w->possess(handle), "bridge traversal uses a possessed native body");
    auto &h = t.space();
    const auto goal = w->fortresses()[1].position;
    require(w->move_to(handle, goal), "bridge traversal uses the structure-aware native navigation owner");
    int bridges = 0, steps = 0;
    while (h.dist(w->inspect(handle)->position, goal) > .4 && steps++ < 3000) {
        w->step();
        const auto p = w->inspect(handle)->position;
        const auto sample = t.sample(p);
        require(sample.walkable && !sample.water && h.height(p) >= .35,
                "native body stays above blocked water on legal terrain");
        require(w->inspect(handle)->values.velocity <=
                    w->inspect(handle)->values.effective(Value::MoveSpeed) + .01,
                "native bridge movement obeys effective limit");
        bridges += sample.bridge;
    }
    require(h.dist(w->inspect(handle)->position, goal) <= .4,
            "native body reaches castle through legal bridge and gate routes");
    require(bridges > 10, "native actor actually traversed bridge interiors");
    require(w->stats().path_failures == 0, "no disconnected navigation goals");
}
static void budgets(const fs::path &root) {
    auto c = content(root);
    Terrain t(c.maps[0], 8147);
    auto w = std::make_unique<World>(c, t, false, 40);
    w->reinforce_rate = 0;
    const auto p = t.surface(h3::origin());
    for (int i = 0; i < 40; ++i)
        require(static_cast<bool>(w->spawn("core:swordsman", i % 4, p)), "fill requested actor limit");
    require(!w->spawn("core:swordsman", 0, p), "actor overflow rejected");
    const auto before = w->digest();
    require(w->spawn_detachment("core:archer", 0, 8).empty(),
            "detachment rejected atomically when budget insufficient");
    require(w->digest() == before && w->actors().size() == 40, "failed detachment changes no gameplay state");
    const auto casualty = w->actors().front();
    require(w->kill(casualty), "stage a casualty between steps at the population cap");
    const auto replacements = w->spawn_detachment("core:archer", 0, 1);
    require(replacements.size() == 1 && w->actors().size() == 40 && !w->inspect(casualty) &&
                w->inspect(replacements.front()),
            "detachment can use a casualty's slot before the next tick without reviving its handle");
    for (auto handle : w->actors())
        w->damage_actor(handle, 1000);
    w->step();
    require(w->actors().empty() && !w->possessed(), "cleanup reclaims all actors and control");
    auto reinforcements = std::make_unique<World>(c, t, false, 40);
    reinforcements->damage_fortress(reinforcements->fortresses()[1].handle, 10000, 0);
    for (int i = 0; i < 90; ++i)
        reinforcements->step();
    require(reinforcements->fortresses()[1].ruined && reinforcements->factions()[0].spawned > 0 &&
                reinforcements->factions()[1].spawned > 0,
            "native reinforcements recover at a fallback site while the fortress is ruined");
}
int main(int argc, char **argv) {
    try {
        if (argc != 3)
            throw std::runtime_error("Expected test name and project root");
        const std::string test = argv[1];
        const fs::path root = argv[2];
        if (test == "geometry")
            geometry();
        else if (test == "terrain")
            terrain(root);
        else if (test == "values")
            values();
        else if (test == "content")
            catalog_tests(root);
        else if (test == "lua")
            lua_tests(root);
        else if (test == "identity")
            identity(root);
        else if (test == "spatial")
            spatial();
        else if (test == "combat")
            combat_tests(root);
        else if (test == "diplomacy")
            diplomacy(root);
        else if (test == "tactics")
            tactics(root);
        else if (test == "arena")
            arena(root);
        else if (test == "possession")
            possession(root);
        else if (test == "replay")
            replay(root);
        else if (test == "bridge_world")
            bridge_world(root);
        else if (test == "budgets")
            budgets(root);
        else
            throw std::runtime_error("Unknown test case");
        std::cout << "PASS " << test << " (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << " (after " << assertions << " assertions)\n";
        return 1;
    }
}
