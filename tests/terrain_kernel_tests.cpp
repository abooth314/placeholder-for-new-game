#include "content/catalog.hpp"
#include "world/terrain.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
using namespace curved;
namespace {
unsigned assertions = 0, comparisons = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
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
// Frozen pre-extraction field, including its presentation work and recursive
// slope probes. This is a differential oracle, never a live recipe consumer.
// noinline preserves the old cross-TU height()->field(false) benchmark boundary.
struct Reference {
    const Terrain &terrain;
    std::array<h3::Vec, default_faction_count> homes;
    explicit Reference(const Terrain &t) : terrain(t) {
        const auto &space = terrain.space();
        for (std::size_t team = 0; team < default_faction_count; ++team)
            homes[team] = space.point(std::min(46.2, terrain.recipe().radius * .66),
                                      faction_angle(static_cast<int>(team)));
    }
    [[gnu::noinline]] SurfaceSample field(h3::Vec b, bool slopes) const {
        const auto &space = terrain.space();
        const auto &recipe = terrain.recipe();
        const double phase = (terrain.seed() % 10007) * .000628;
        b = space.ground(b);
        const double L = space.radius();
        const double u = L * std::asinh(b.x), v = L * std::atanh(std::clamp(b.z / b.t, -.999999, .999999));
        const double radial = space.dist(h3::origin(), b);
        const double hill =
            recipe.relief * (.55 + .24 * std::sin(u * .09 + phase) * std::cos(v * .07 - phase) +
                             .18 * std::cos((u + v) * .12));
        double h = 2.0 + hill;
        const double ridge = 11 * std::exp(-((u - 13) * (u - 13) + (v - 16) * (v - 16)) / 15.0);
        h += ridge;
        const double land_height = h;
        double bank = 1000;
        for (int i = 0; i < recipe.rivers; ++i)
            bank = std::min(bank, std::abs(u - (i - (recipe.rivers - 1) * .5) * 20));
        bool wet = bank < 2.7;
        const double crossing = std::min({std::abs(v), std::abs(v - 23), std::abs(v + 23)});
        bool bridge = wet && crossing < 3.3;
        if (bank < 5.2) {
            const double f = std::clamp((bank - 2.7) / 2.5, 0.0, 1.0);
            h = std::lerp(-1.15, h, f * f * (3 - 2 * f));
        }
        if (bank < 7.5 && crossing < 5.8) {
            const double ramp = std::clamp((bank - 3.0) / 4.5, 0.0, 1.0);
            const double lateral = std::clamp((crossing - 3.3) / 2.5, 0.0, 1.0);
            const double blend = 1 - lateral * lateral * (3 - 2 * lateral);
            const double approach = std::lerp(2.45, land_height, ramp * ramp * (3 - 2 * ramp));
            h = std::lerp(h, approach, blend);
        }
        bool pad_land = false;
        for (const auto home : homes) {
            const double dx = b.x / b.t - home.x / home.t, dz = b.z / b.t - home.z / home.t;
            if (dx * dx + dz * dz > (18 / L) * (18 / L))
                continue;
            const double distance = space.dist(b, home);
            if (distance < 18) {
                const double t = std::clamp((distance - 12) / 6, 0.0, 1.0);
                h = std::lerp(4.0, h, t * t * (3 - 2 * t));
                pad_land |= distance <= 12;
            }
        }
        for (const auto &maybe_site : terrain.structure_sites()) {
            const auto site = maybe_site.value();
            const double dx = b.x / b.t - site.x / site.t, dz = b.z / b.t - site.z / site.t;
            if (dx * dx + dz * dz > (10 / L) * (10 / L))
                continue;
            const double distance = space.dist(b, site);
            if (distance < 10) {
                const double t = std::clamp((distance - 7) / 3, 0.0, 1.0);
                h = std::lerp(4.0, h, t * t * (3 - 2 * t));
                pad_land |= distance <= 7;
            }
        }
        if (pad_land) {
            h = 4;
            wet = false;
            bridge = false;
        }
        if (h >= .35) {
            if (!bridge)
                wet = false;
        } else {
            wet = true;
            bridge = false;
        }
        const bool road = std::abs(L * std::asinh((b.x - b.z) / std::sqrt(2.0))) < 1.4 ||
                          std::abs(L * std::asinh((b.x + b.z) / std::sqrt(2.0))) < 1.4 ||
                          (recipe.rivers && crossing < 2.4);
        const bool submerged = h < .35;
        bool walk = radial < recipe.radius - .8 && !submerged;
        if (slopes && walk) {
            const auto f = space.frame(b);
            const double eps = .15;
            const double dx = (field(space.exp(b, f.east * eps), false).height -
                               field(space.exp(b, f.east * (-eps)), false).height) /
                              (2 * eps);
            const double dz = (field(space.exp(b, f.north * eps), false).height -
                               field(space.exp(b, f.north * (-eps)), false).height) /
                              (2 * eps);
            walk = std::hypot(dx, dz) / std::cosh(h / L) < .95;
        }
        auto color = recipe.grass;
        const float shade = static_cast<float>(.92 + .09 * std::sin(u * .7 + v * .3) + h * .008);
        for (auto &c : color)
            c *= shade;
        if (road && !wet)
            color = {.56f, .44f, .28f};
        if (wet)
            color = bridge ? std::array<float, 3>{.57f, .53f, .43f} : recipe.water;
        if (!walk && !wet && radial < recipe.radius - .8)
            color = {.49f, .49f, .43f};
        return {h, walk, submerged, bridge, road, color};
    }
};
void compare(const Terrain &terrain, const Reference &reference, h3::Vec p) {
    const auto expected = reference.field(p, true), actual = terrain.sample(p);
    ++comparisons;
    if (actual.height != expected.height || actual.walkable != expected.walkable ||
        actual.color != expected.color) {
        const auto fermi = terrain.space().fermi(p);
        std::cerr.precision(17);
        std::cerr << "Terrain parity map=" << terrain.recipe().id << " seed=" << terrain.seed()
                  << " L=" << terrain.space().radius() << " XYZ=" << fermi[0] << ',' << fermi[1] << ','
                  << fermi[2] << " height=" << actual.height << " expected=" << expected.height
                  << " legal=" << actual.walkable << " expected=" << expected.walkable << '\n';
    }
    require(actual.height == expected.height && terrain.height(p) == expected.height,
            "canonical elevation is bit-identical to frozen original field height");
    require(actual.walkable == expected.walkable && terrain.legal(p) == expected.walkable,
            "height-only finite differences preserve exact original traversal admission");
    require(actual.water == expected.water && actual.bridge == expected.bridge &&
                actual.road == expected.road,
            "flooding, bridge and road metadata match the original visual recipe");
    require(actual.color == expected.color,
            "full terrain material/color remains bit-identical after extraction");
    require(std::abs(terrain.space().height(terrain.surface(p)) - expected.height) < 2e-8,
            "native surface embedding consumes the same canonical elevation");
    if (comparisons % 23 == 0) {
        const auto lifted = terrain.space().lift(terrain.space().ground(p), 1.7);
        require(terrain.height(lifted) == reference.field(lifted, false).height,
                "height-only input still validates and projects an elevated authoritative point");
        require(terrain.legal(lifted) == reference.field(lifted, true).walkable,
                "legal input retains original ground-projection behavior away from the surface");
    }
}
void differential(const Terrain &terrain) {
    const auto &space = terrain.space();
    const Reference reference(terrain);
    const auto before = comparisons;
    const double extent = std::min(.96, terrain.extent() * 1.08);
    for (int y = -22; y <= 22; ++y)
        for (int x = -22; x <= 22; ++x) {
            const double kx = extent * x / 22, kz = extent * y / 22;
            if (kx * kx + kz * kz < .98 * .98)
                compare(terrain, reference, space.from_chart(kx, kz));
        }
    auto pad = [&](h3::Vec center, double inner, double outer) {
        for (double distance : {0.0, inner - .150001, inner - .15, inner - .149999, inner - 1e-7, inner,
                                inner + 1e-7, outer - 1e-7, outer, outer + 1e-7})
            for (int angle = 0; angle < 8; ++angle) {
                const double a = angle * std::numbers::pi / 4;
                compare(terrain, reference,
                        space.offset(center, distance * std::cos(a), 0, distance * std::sin(a)));
            }
    };
    for (const auto home : reference.homes)
        pad(home, 12, 18);
    for (const auto &site : terrain.structure_sites())
        pad(site.value(), 7, 10);
    for (double u = 7; u <= 19; u += .6)
        for (double v = 10; v <= 22; v += .6)
            compare(terrain, reference, space.from_fermi(u, v));
    for (int river = 0; river < terrain.recipe().rivers; ++river)
        for (double side : {-1.0, 1.0})
            for (double bank :
                 {2.6999999, 2.7, 2.7000001, 3.0, 5.1999999, 5.2, 5.2000001, 7.4999999, 7.5, 7.5000001})
                for (double crossing : {-23.0, 0.0, 23.0})
                    for (double edge : {-5.8000001, -5.8, -3.3000001, -3.3, -2.4, 0.0, 2.4, 3.3, 3.3000001,
                                        5.8, 5.8000001}) {
                        const double u = (river - (terrain.recipe().rivers - 1) * .5) * 20 + side * bank;
                        compare(terrain, reference, space.from_fermi(u, crossing + edge));
                    }
    for (double offset : {-.8000001, -.8, -.7999999, -1e-7, 0.0, 1e-7, 1.0})
        for (int angle = 0; angle < 32; ++angle)
            compare(terrain, reference,
                    space.point(terrain.recipe().radius + offset, angle * std::numbers::pi / 16));
    rejects([&] { terrain.height({}); }, "inner-pad early elevation never skips native point validation");
    rejects([&] { terrain.legal({}); }, "height-only legality still rejects invalid hyperboloid points");
    rejects([&] { terrain.sample({std::numeric_limits<double>::quiet_NaN(), 0, 0, 0}); },
            "presentation continues to reject nonfinite geometry");
    std::cout << terrain.recipe().id << " L=" << space.radius() << " seed=" << terrain.seed()
              << " exact comparisons=" << comparisons - before << '\n';
}
void benchmark(const Terrain &terrain) {
    const Reference reference(terrain);
    std::vector<h3::Vec> points(reference.homes.begin(), reference.homes.end());
    for (const auto &site : terrain.structure_sites())
        points.push_back(site.value());
    for (int i = 0; i < 25; ++i)
        points.push_back(terrain.space().from_fermi((i % 5 - 2) * 8.0, (i / 5 - 2) * 8.0));
    constexpr int queries = 30000;
    auto timed = [&](auto query) {
        double checksum = 0;
        const auto started = std::chrono::steady_clock::now();
        for (int i = 0; i < queries; ++i)
            checksum += query(points[i % points.size()]);
        const double elapsed =
            std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count();
        return std::pair{elapsed / queries, checksum};
    };
    const auto old_height = timed([&](h3::Vec p) { return reference.field(p, false).height; });
    const auto new_height = timed([&](h3::Vec p) { return terrain.height(p); });
    const auto old_legal = timed([&](h3::Vec p) { return reference.field(p, true).walkable; });
    const auto new_legal = timed([&](h3::Vec p) { return terrain.legal(p); });
    require(old_height.second == new_height.second && old_legal.second == new_legal.second,
            "isolated hot-query workload preserves native height/legal checksums");
    std::cout << "Terrain kernel mixed pad/field benchmark queries=" << queries
              << " old_height_us=" << old_height.first << " height_us=" << new_height.first
              << " old_legal_us=" << old_legal.first << " legal_us=" << new_legal.first << '\n';
}

void sight_parity(const Terrain &terrain) {
    const auto &space = terrain.space();
    unsigned clear = 0, blocked = 0;
    auto compare_sight = [&](h3::Vec from, h3::Vec to) {
        const auto direction = space.log(from, to);
        const int count = std::max(2, static_cast<int>(std::ceil(space.dist(from, to) / .7)));
        bool expected = true;
        for (int i = 1; i < count && expected; ++i)
            expected = !terrain.solid_at(space.exp(from, direction * (static_cast<double>(i) / count)), .05);
        clear += expected;
        blocked += !expected;
        require(terrain.line_of_sight(from, to) == expected, "terrain sight bounds preserve every native sample verdict");
    };
    for (int z = -8; z <= 8; ++z)
        for (int x = -8; x <= 8; ++x) {
            const auto base = space.from_fermi(x * 4., z * 4.);
            const auto target = space.from_fermi((z + 3) * 2.85, (x - 3) * -3.5);
            for (double height : {-.6, .051, 1.23, 1.55, 10.})
                compare_sight(space.offset(terrain.surface(base), 0, height, 0),
                              space.offset(terrain.surface(target), 0, height, 0));
        }
    require(clear && blocked, "terrain sight parity covers both clear and blocked rays");
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        for (const auto &recipe : catalog.maps)
            if (recipe.geometry == h3::Geometry::Hyperbolic)
                sight_parity(Terrain(recipe, 8147));
        for (double L : {8.0, 48.0, 160.0})
            for (std::uint32_t seed : {0U, 8147U, 73119U})
                for (auto recipe : catalog.maps) {
                    if (recipe.crypt || recipe.geometry == h3::Geometry::Spherical)
                        continue; // This reference models the original hyperbolic height field.
                    recipe.area_scale = 1; // Compare to the original lattice and elevation recipe.
                    recipe.keep_scale = 1;
                    recipe.rolling_hills = false;
                    recipe.water_level.reset();
                    recipe.keep_ring_fraction = 0;
                    recipe.keep_cellar.reset();
                    recipe.buildings.clear();
                    recipe.radius = std::min(recipe.radius, 2.7 * L);
                    Terrain terrain(recipe, seed, L, 17);
                    differential(terrain);
                    if (L == 48 && seed == 8147 && recipe.rivers > 0)
                        benchmark(terrain);
                }
        std::cout << "PASS terrain kernel (" << assertions << " assertions, " << comparisons
                  << " native points)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL terrain kernel: " << e.what() << '\n';
        return 1;
    }
}
