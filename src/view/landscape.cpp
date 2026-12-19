#include "view/landscape.hpp"
#include "view/terrain_surfaces.hpp"
#include "world/objects.hpp"
#include <span>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <unordered_map>

namespace curved {
namespace {
constexpr std::size_t plant_limit = 2100;

struct GroundVertex {
    h3::Vec base, point;
    double height;
    double light = 0, incline = 0;
    unsigned faces = 0;
    std::optional<double> detail{};
};

struct Gate {
    h3::Vec base;
    h3::Frame frame;
};

double signed_distance(const h3::Space &h, double product) {
    return h.radius() * h.inverse_sine(h.spherical() ? std::clamp(product, -1., 1.) : product);
}

double normal_height(const h3::Space &h, double ratio) {
    return h.radius() * (h.flat() ? ratio : h.spherical() ? std::atan(ratio) : std::atanh(ratio));
}

double ground_weight(const h3::Space &h, h3::Vec sum) {
    return h.flat() ? sum.t : std::sqrt(std::abs(h.dot(sum, sum)));
}

double normal_ratio(const h3::Space &h, const GroundVertex &vertex) {
    return vertex.point.y / h.cosine(vertex.height / h.radius());
}

std::array<float, 3> gate_coordinates(const Terrain &terrain, std::span<const Gate> gates,
                                      h3::Vec point) {
    const auto &h = terrain.space();
    const double range = h.distance_limit(36 * terrain.recipe().keep_scale);
    double closest = range;
    const Gate *nearest = nullptr;
    for (const auto &gate : gates)
        if (const double distance = h.distance_key(gate.base, point); distance < closest) {
            closest = distance;
            nearest = &gate;
        }
    if (nearest) {
        const double x = signed_distance(h, h.dot(nearest->frame.east, h.flat() ? point - nearest->base : point));
        const double z = h.closest_along(nearest->base, nearest->frame.north, point);
        return {static_cast<float>(x), static_cast<float>(z), static_cast<float>(h.dist(nearest->base, point))};
    }
    return {72.f, 0.f, static_cast<float>(36 * terrain.recipe().keep_scale)};
}

double channel_distance(const Terrain &terrain, double u) {
    const int rivers = terrain.recipe().rivers;
    double distance = 1000.;
    for (int i = 0; i < rivers; ++i)
        distance = std::min(distance, std::abs(u - (i - (rivers - 1) * .5) * terrain.river_spacing()));
    return distance;
}

// Alternating the sign of adjacent offsets keeps the field continuous where
// the nearest crossing changes. Only the magnitude matters for the material.
double crossing_offset(const Terrain &terrain, h3::Vec base) {
    const auto &recipe = terrain.recipe();
    if (!recipe.rivers || (recipe.closed_ground && base.t < .28))
        return 12.;
    const double v = terrain.space().fermi(base)[1];
    const auto &crossings = terrain.crossings();
    const auto nearest = std::min_element(crossings.begin(), crossings.end(), [v](double a, double b) {
        return std::abs(v - a) < std::abs(v - b);
    });
    return std::clamp((v - *nearest) * ((nearest - crossings.begin()) % 2 ? -1. : 1.), -12., 12.);
}

bool beside_aperture(const Terrain &terrain, h3::Vec base) {
    return terrain.ground_hole(base, .70);
}

std::vector<Triangle> refine_ground(const Terrain &terrain, std::vector<GroundVertex> &vertices,
                                    const std::vector<Triangle> &original, bool shoreline = false) {
    const auto &recipe = terrain.recipe();
    const auto &h = terrain.space();
    const double min_span = h.distance_limit(.68 * std::max(.5, terrain.feature_scale()));
    std::vector<double> across(vertices.size());
    std::vector<double> above_water(shoreline ? vertices.size() : 0);
    std::vector<bool> aperture(vertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (recipe.rivers)
            across[i] = signed_distance(h, vertices[i].base.x);
        if (shoreline)
            above_water[i] = vertices[i].height - terrain.water_level_at(vertices[i].base);
        aperture[i] = beside_aperture(terrain, vertices[i].base);
    }
    std::unordered_map<std::uint64_t, int> midpoints;
    midpoints.reserve(original.size() * 2);
    auto split = [&](int a, int b) {
        // Retain the exact clipped edges and adjacent faces around the
        // entrances. These are real apertures into stacked supports.
        if (aperture[a] || aperture[b])
            return -1;
        // Adjacent faces share this decision, including a rejected split.
        // Resolve the edge before asking expensive authored terrain fields.
        const auto [first, last] = std::minmax(a, b);
        const auto key = (static_cast<std::uint64_t>(first) << 32) | static_cast<std::uint32_t>(last);
        const auto [it, inserted] = midpoints.try_emplace(key, -1);
        if (!inserted)
            return it->second;
        const auto pa = vertices[a].base, pb = vertices[b].base;
        double requested_span = 0.;
        std::optional<double> midpoint_detail;
        if (recipe.layout && recipe.layout->surface_detail) {
            const auto at = [&](h3::Vec p) {
                const auto q = h.fermi_ground(p);
                return recipe.layout->surface_detail(q[0], q[1]);
            };
            const auto detail = [&](int index) {
                auto &vertex = vertices[index];
                if (!vertex.detail) vertex.detail = at(vertex.base);
                return *vertex.detail;
            };
            const auto sum = pa + pb;
            const auto m = sum * (1. / ground_weight(h, sum));
            midpoint_detail = at(m);
            for (const double span : {detail(a), detail(b), *midpoint_detail})
                if (span > 0. && (requested_span == 0. || span < requested_span))
                    requested_span = span;
        }
        const bool authored_detail = requested_span > 0. && h.distance_key(pa, pb) > h.distance_limit(requested_span);
        if (shoreline) {
            const auto [low, high] = std::minmax(above_water[a], above_water[b]);
            if (!authored_detail && (low > .16 || high < -.16 || h.distance_key(pa, pb) <= min_span))
                return -1;
        }
        const auto [lo, hi] = std::minmax(across[a], across[b]);
        const bool bank = recipe.rivers && (!recipe.closed_ground || std::max(pa.t, pb.t) > .30) &&
                          channel_distance(terrain, (lo + hi) * .5) <= 6.0 * terrain.feature_scale() + (hi - lo) * .5;
        const auto sum = pa + pb;
        const double norm = ground_weight(h, sum);
        auto base = sum * (1 / norm);
        if (h.flat())
            base.t = 1;
        const double height = terrain.height(base);
        const double chord_height = normal_height(h, (normal_ratio(h, vertices[a]) +
                                                      normal_ratio(h, vertices[b])) / norm);
        if (shoreline || authored_detail || bank || std::abs(height - chord_height) > (recipe.crypt ? .073 : .12)) {
            it->second = static_cast<int>(vertices.size());
            vertices.push_back({base, h.lift(base, height), height});
            vertices.back().detail = midpoint_detail;
        }
        return it->second;
    };
    std::vector<Triangle> triangles;
    triangles.reserve(original.size());
    for (const auto &triangle : original) {
        auto n = triangle.nodes;
        std::array m{split(n[0], n[1]), split(n[1], n[2]), split(n[2], n[0])};
        const auto count = std::count_if(m.begin(), m.end(), [](int i) { return i >= 0; });
        if (count == 0) {
            triangles.push_back(triangle);
            continue;
        }
        if (count == 3) {
            triangles.push_back({{n[0], m[0], m[2]}});
            triangles.push_back({{m[0], n[1], m[1]}});
            triangles.push_back({{m[2], m[1], n[2]}});
            triangles.push_back({{m[0], m[1], m[2]}});
            continue;
        }
        while (m[0] < 0 || (count == 2 && m[1] < 0)) {
            std::rotate(n.begin(), n.begin() + 1, n.end());
            std::rotate(m.begin(), m.begin() + 1, m.end());
        }
        triangles.push_back({{n[0], m[0], n[2]}});
        if (count == 1) {
            triangles.push_back({{m[0], n[1], n[2]}});
        } else {
            triangles.push_back({{m[0], n[1], m[1]}});
            triangles.push_back({{m[0], m[1], n[2]}});
        }
    }
    return triangles;
}

void light_face(const h3::Space &h, const Triangle &triangle, std::vector<GroundVertex> &vertices) {
    const auto &a = vertices[triangle.nodes[0]];
    const auto f = h.frame(a.point);
    const auto v = h.log(a.point, vertices[triangle.nodes[1]].point);
    const auto w = h.log(a.point, vertices[triangle.nodes[2]].point);
    const double ax = h.dot(v, f.east), ay = h.dot(v, f.up), az = h.dot(v, f.north);
    const double bx = h.dot(w, f.east), by = h.dot(w, f.up), bz = h.dot(w, f.north);
    double x = ay * bz - az * by, y = az * bx - ax * bz, z = ax * by - ay * bx;
    const double len = std::hypot(x, y, z);
    if (len < 1e-8)
        return;
    const double sign = y >= 0 ? 1 / len : -1 / len;
    x *= sign;
    y *= sign;
    z *= sign;
    const double light = .70 + .30 * std::max(0., -.45 * x + .85 * y + .30 * z);
    for (const int id : triangle.nodes) {
        vertices[id].light += light;
        vertices[id].incline += 1 - y;
        ++vertices[id].faces;
    }
}

double random_unit(std::uint32_t value) {
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    value ^= value >> 16;
    return value / 4294967296.0;
}

bool near_sites(const Terrain &terrain, h3::Vec base) {
    const auto &h = terrain.space();
    auto near = [&](const auto &sites, double radius) {
        const double bound = h.distance_limit(radius);
        return std::any_of(sites.begin(), sites.end(), [&](const auto &site) {
            const std::optional<h3::Vec> point = site;
            return point && h.distance_key(*point, base) < bound;
        });
    };
    const double keep_bound = h.distance_limit(15 * terrain.recipe().keep_scale);
    for (int i = 0; i < static_cast<int>(terrain.homes().size()); ++i)
        if (h.distance_key(terrain.keep_base(i), base) < keep_bound)
            return true;
    for (std::size_t i = 0; i < terrain.building_sites().size(); ++i) {
        const double radius = terrain.recipe().buildings[i].pad_radius;
        if (h.distance_key(h.ground(terrain.building_sites()[i]), base) < h.distance_limit(radius))
            return true;
    }
    return near(terrain.structure_sites(), 7.5) || near(terrain.house_sites(), 7.5) ||
           near(terrain.frontier_sites(), 18.);
}

std::optional<Understory> plant_at(const Terrain &terrain, std::span<const Gate> gates,
                                  const std::vector<GroundVertex> &vertices, Triangle triangle, std::uint32_t seed,
                                  double ordinary_density) {
    const auto &h = terrain.space();
    const auto &recipe = terrain.recipe();
    const auto &a = vertices[triangle.nodes[0]], &b = vertices[triangle.nodes[1]], &c = vertices[triangle.nodes[2]];
    const double planting_height = terrain.flood_line() + .16;
    if (std::max({a.height, b.height, c.height}) < planting_height)
        return std::nullopt;
    const double chance = random_unit(seed);
    if (chance > .49)
        return std::nullopt;
    const double wa = .21 + .34 * random_unit(seed + 1), wb = .20 + (.60 - wa) * random_unit(seed + 2);
    const double wc = 1 - wa - wb;
    const auto blended_base = a.base * wa + b.base * wb + c.base * wc;
    const double ground_norm = ground_weight(h, blended_base);
    auto base = blended_base * (1 / ground_norm);
    if (h.flat())
        base.t = 1;
    const double origin_distance = h.distance_key(h3::origin(), base);
    const bool near_origin = origin_distance < h.distance_limit(56);
    const bool near_pole = recipe.closed_ground && origin_distance > -h.distance_limit(34);
    const auto gate = gate_coordinates(terrain, gates, base);
    const bool near_keep = gate[0] != 72.f;
    const double bank = recipe.closed_ground && base.t < .58 ? 1000. :
                        channel_distance(terrain, signed_distance(h, base.x)) / terrain.feature_scale();
    const bool river_edge = bank > 3.7 && bank < 6.7;
    const double patch = .5 + .5 * std::sin(1.19 + h.radius() * (.17 * base.x - .21 * base.z + .09 * base.t));
    const double density = river_edge ? .49 :
                           near_origin || near_pole || near_keep ? .14 + .32 * patch : ordinary_density;
    if (chance > density || near_sites(terrain, base) ||
        (recipe.closed_ground && origin_distance > -h.distance_limit(10)))
        return std::nullopt;
    const double diagonal = std::abs(signed_distance(h, std::min(std::abs(base.x + base.z),
                                                                std::abs(base.x - base.z)) / std::sqrt(2.)));
    const double crossing = std::abs(crossing_offset(terrain, base));
    const double scale = recipe.keep_scale;
    if (diagonal < 1.9 || crossing < 2.8 ||
        (std::abs(gate[0]) < 2.6 * scale && gate[1] > 0 && gate[1] < 25 * scale))
        return std::nullopt;
    if (recipe.crypt) {
        const auto [u, v, normal] = h.fermi(base);
        const bool barrow = std::abs(u) < 3.2 && std::abs(v) > 4 && std::abs(v) < 32;
        const bool mausoleum = u > 28 && u < 56 && std::abs(v) < 3.7;
        const bool grave_gate = std::abs(std::abs(u) - 22.) < 1.6 && u * v < 0 &&
                                std::abs(v) > 7 && std::abs(v) < 13;
        if (barrow || mausoleum || grave_gate)
            return std::nullopt;
    }
    // Intersect the actual native render triangle with the blended normal ray.
    // This keeps the roots seated even where a triangle chords the heightfield.
    const double normal = (wa * normal_ratio(h, a) + wb * normal_ratio(h, b) + wc * normal_ratio(h, c)) / ground_norm;
    const double height = normal_height(h, normal);
    if (height < planting_height || std::abs(height - terrain.height(base)) > .21 || !terrain.legal(base))
        return std::nullopt;
    const auto point = h.lift(base, height - .065);
    const double kind = random_unit(seed + 3);
    const std::string_view model = river_edge ? "core:bank_rushes" :
                                   recipe.crypt ? (kind < .27 ? "core:moor_heather" : "core:moor_sedge") :
                                   kind < .15 ? "core:heath_fern" :
                                   kind < .24 ? "core:low_scree" : "core:meadow_tuft";
    const double size = .68 + .60 * random_unit(seed + 4);
    return Understory{model, point, h.frame(point, 2 * std::numbers::pi * random_unit(seed + 5)), size};
}

void scatter_grass(const Terrain &terrain, std::span<const GroundVertex> vertices,
                   std::span<const Triangle> triangles, const TerrainMask *mask, Landscape &mesh) {
    const auto &h = terrain.space();
    const auto density = terrain.recipe().layout->grass_cover;
    constexpr double patch_span = 16.;
    const auto incline = [](const GroundVertex &v) { return v.faces ? v.incline / v.faces : 0.; };
    std::map<std::array<int, 2>, std::size_t> cells;
    for (std::size_t i = 0; i < triangles.size(); ++i) {
        const auto &nodes = triangles[i].nodes;
        const auto &a = vertices[nodes[0]], &b = vertices[nodes[1]], &c = vertices[nodes[2]];
        const auto u = h.log(a.point, b.point), v = h.log(a.point, c.point);
        const double uv = h.dot(u, v);
        const double area = .5 * std::sqrt(std::max(0., h.dot(u, u) * h.dot(v, v) - uv * uv));
        if (area < .24)
            continue;
        const auto middle = h.interpolate(a.base, h.interpolate(b.base, c.base, .5), 2. / 3.);
        const auto [east, north] = h.fermi_ground(middle);
        const double slope = (incline(a) + incline(b) + incline(c)) / 3.;
        const double hillside = std::clamp((.23 - slope) / .16, 0., 1.);
        const double cover = std::clamp(density(east, north, (a.height + b.height + c.height) / 3.), 0., 1.) * hillside;
        if (cover == 0. || terrain.ground_hole(middle, .4))
            continue;
        const auto key = terrain.seed() ^ (static_cast<std::uint32_t>(i) * 0x9e3779b9U);
        const auto count = static_cast<unsigned>(std::min(12., area * .58 * cover + random_unit(key)));
        for (unsigned tuft = 0; tuft < count; ++tuft) {
            const auto seed = key + (tuft + 1U) * 0x85ebca6bU;
            const double root = std::sqrt(random_unit(seed)), split = random_unit(seed + 1);
            const double wa = 1. - root, wb = root * (1. - split), wc = root * split;
            const auto blend = a.base * wa + b.base * wb + c.base * wc;
            const double norm = ground_weight(h, blend);
            auto base = blend * (1. / norm);
            if (h.flat())
                base.t = 1;
            const auto [x, z] = h.fermi_ground(base);
            const double normal = (wa * normal_ratio(h, a) + wb * normal_ratio(h, b) + wc * normal_ratio(h, c)) / norm;
            const double height = normal_height(h, normal);
            if (wa * incline(a) + wb * incline(b) + wc * incline(c) >= .23 ||
                density(x, z, height) <= 0. || terrain.flooded(base, height) || terrain.ground_hole(base, .18))
                continue;
            if (mask && !mask->texels.empty()) {
                const auto &map = mask->mapping;
                const int col = std::clamp(int((x - map[0]) * map[2] * mask->width), 0, mask->width - 1);
                const int row = std::clamp(int((z - map[1]) * map[3] * mask->height), 0, mask->height - 1);
                if (mask->texels[static_cast<std::size_t>(row) * mask->width + col][1] > 50)
                    continue;
            }
            const auto point = h.lift(base, height - .026);
            const double variant = random_unit(seed + 2);
            const std::string_view visual = variant < .72 ? "core:meadow_tuft" : "core:moor_sedge";
            const double size = .70 + .66 * random_unit(seed + 3);
            const std::array cell{int(std::floor(x / patch_span)), int(std::floor(z / patch_span))};
            const auto [it, added] = cells.try_emplace(cell, mesh.grass.size());
            if (added)
                mesh.grass.push_back({point, 0., {}});
            auto &patch = mesh.grass[it->second];
            patch.radius = std::max(patch.radius, h.dist(patch.center, point) + size);
            patch.tufts.push_back({visual, point, h.frame(point, 2. * std::numbers::pi * random_unit(seed + 4)), size});
        }
    }
}

void append_water(const Terrain &terrain, std::span<const GroundVertex> vertices,
                  std::span<const Triangle> triangles, Landscape &mesh) {
    const auto &h = terrain.space();
    const auto &layout = terrain.recipe().layout;
    if (layout && !layout->liquid_triangles.empty()) {
        mesh.water_start = mesh.points.size();
        for (const auto &face : layout->liquid_triangles) {
            for (std::size_t vertex = 0; vertex < face.bases.size(); ++vertex) {
                const auto base = face.bases[vertex];
                const double level = face.vertex_levels ? (*face.vertex_levels)[vertex] : face.level;
                const auto id = static_cast<std::uint32_t>(mesh.points.size());
                const double bed = terrain.height(base);
                mesh.points.push_back(h.lift(base, level));
                mesh.materials.push_back({
                    {static_cast<float>(base.x), static_cast<float>(base.z), static_cast<float>(base.t)},
                    {static_cast<float>(bed), 1.f, 0.f, static_cast<float>(std::max(0., level - bed))},
                    {72.f, 0.f, 72.f}});
                mesh.indices.push_back(id);
            }
        }
        return;
    }
    const auto footprint = layout ? layout->water_region : nullptr;
    const auto region_at = [&](h3::Vec base) {
        const auto [east, north] = h.fermi_ground(base);
        return footprint(east, north);
    };
    std::vector<double> regions(vertices.size(), 1.);
    std::vector<bool> submerged(vertices.size());
    std::vector<double> levels(vertices.size());
    const bool local_water = layout && layout->water_elevation;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (footprint)
            regions[i] = region_at(vertices[i].base);
        levels[i] = terrain.water_level_at(vertices[i].base);
        submerged[i] = regions[i] > 0. && vertices[i].height < (local_water ? levels[i] : terrain.flood_line());
    }

    mesh.water_start = mesh.points.size();
    constexpr auto no_water = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> water_points(vertices.size(), no_water);
    const auto add_point = [&](h3::Vec base, double level, GroundMaterial material) {
        const auto index = static_cast<std::uint32_t>(mesh.points.size());
        mesh.points.push_back(h.lift(base, level));
        material.surface[3] = static_cast<float>(level - material.surface[0]);
        mesh.materials.push_back(material);
        return index;
    };
    const auto original_point = [&](int id) {
        auto &index = water_points[id];
        if (index == no_water)
            index = add_point(vertices[id].base, levels[id], mesh.materials[id]);
        return index;
    };
    std::unordered_map<std::uint64_t, std::uint32_t> shore_points;
    const auto shore_point = [&](int inside_id, int outside_id) {
        const auto key = (static_cast<std::uint64_t>(inside_id) << 32) | static_cast<std::uint32_t>(outside_id);
        if (const auto found = shore_points.find(key); found != shore_points.end())
            return found->second;
        const auto start = vertices[inside_id].base;
        const auto tangent = h.log(start, vertices[outside_id].base);
        double low = 0., high = 1.;
        auto base = start;
        for (int step = 0; step < 12; ++step) {
            const double middle = (low + high) * .5;
            const auto candidate = h.exp(start, tangent * middle);
            if (region_at(candidate) == regions[inside_id]) {
                low = middle;
                base = candidate;
            } else {
                high = middle;
            }
        }
        auto material = mesh.materials[inside_id];
        material.ground = {static_cast<float>(base.x), static_cast<float>(base.z), static_cast<float>(base.t)};
        material.surface[0] = static_cast<float>(terrain.height(base));
        const auto index = add_point(base, levels[inside_id], material);
        shore_points.emplace(key, index);
        return index;
    };

    for (const auto &triangle : triangles) {
        const auto &nodes = triangle.nodes;
        for (std::size_t j = 0; j < nodes.size(); ++j) {
            const double region = regions[nodes[j]];
            if (!submerged[nodes[j]] ||
                std::any_of(nodes.begin(), nodes.begin() + j, [&](int id) {
                    return submerged[id] && regions[id] == region;
                }))
                continue;
            // The adjacent bed can be below this lake and still be dry or
            // belong to a different lake. End this surface at its footprint.
            std::array<std::uint32_t, 4> clipped;
            std::size_t count = 0;
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                const int a = nodes[i], b = nodes[(i + 1) % nodes.size()];
                const bool inside_a = regions[a] == region, inside_b = regions[b] == region;
                if (inside_a)
                    clipped[count++] = original_point(a);
                if (inside_a != inside_b)
                    clipped[count++] = inside_a ? shore_point(a, b) : shore_point(b, a);
            }
            for (std::size_t i = 1; i + 1 < count; ++i)
                mesh.indices.insert(mesh.indices.end(), {clipped[0], clipped[i], clipped[i + 1]});
        }
    }
}
} // namespace

Landscape make_landscape(const Terrain &terrain, const TerrainMask *mask) {
    const auto &h = terrain.space();
    Landscape mesh;
    std::vector<Gate> gates(terrain.homes().size());
    for (int i = 0; i < static_cast<int>(gates.size()); ++i) {
        const auto base = terrain.keep_base(i);
        gates[i] = {base, h.frame(base, terrain.keep_yaw(i))};
    }
    std::vector<GroundVertex> vertices;
    vertices.reserve(terrain.nodes().size());
    for (const auto &node : terrain.nodes())
        vertices.push_back({node.base, node.point, node.sample.height});
    const auto &layout = terrain.recipe().layout;
    auto triangles = layout && layout->suspended_land ? terrain.triangles() :
                                                       refine_ground(terrain, vertices, terrain.triangles());
    if (layout && layout->strip && !layout->suspended_land) {
        // Re-sample the actual bank in smaller pieces around the waterline.
        // This keeps the shore continuous without densifying the whole pass.
        const unsigned passes = layout->surface_detail ? layout->surface_detail_passes : 2;
        for (unsigned pass = 0; pass < passes; ++pass)
            triangles = refine_ground(terrain, vertices, triangles, true);
    }
    const double density = std::min(.04, 625. / triangles.size());
    mesh.indices.reserve(triangles.size() * 3);
    std::size_t admitted_plants = 0;
    for (std::size_t i = 0; i < triangles.size(); ++i) {
        const auto &triangle = triangles[i];
        light_face(h, triangle, vertices);
        if (!layout || layout->render_ground)
            for (const int id : triangle.nodes)
                mesh.indices.push_back(id);
        const auto seed = terrain.seed() ^ (static_cast<std::uint32_t>(i) * 0x9e3779b9U);
        const auto plant = terrain.recipe().layout ? std::nullopt : plant_at(terrain, gates, vertices, triangle, seed, density);
        if (plant) {
            ++admitted_plants;
            if (mesh.plants.size() < plant_limit) {
                mesh.plants.push_back(*plant);
            } else {
                // Ring order starts at the origin. Sample the complete map
                // so the foliage budget also covers far keeps and the pole.
                const auto slot = static_cast<std::size_t>(random_unit(seed + 6) * admitted_plants);
                if (slot < plant_limit)
                    mesh.plants[slot] = *plant;
            }
        }
    }
    if (terrain.recipe().layout && terrain.recipe().layout->grass_blades && terrain.recipe().layout->grass_cover)
        scatter_grass(terrain, vertices, triangles, mask, mesh);
    mesh.points.reserve(vertices.size());
    mesh.materials.reserve(vertices.size());
    for (const auto &v : vertices) {
        mesh.points.push_back(v.point);
        const float light = v.faces ? static_cast<float>(v.light / v.faces) : 1.f;
        const float incline = v.faces ? static_cast<float>(v.incline / v.faces) : 0.f;
        mesh.materials.push_back({
            {static_cast<float>(v.base.x), static_cast<float>(v.base.z), static_cast<float>(v.base.t)},
            {static_cast<float>(v.height), light, incline,
             static_cast<float>(terrain.recipe().layout ? terrain.trail(v.base) : crossing_offset(terrain, v.base))},
            gate_coordinates(terrain, gates, v.base)});
        if(layout && layout->surface_color) {
            const auto color=terrain.sample(v.base).color;
            const auto uv=h.fermi_ground(v.base);
            const double requested=layout->surface_color_weight?layout->surface_color_weight(uv[0],uv[1]):1.;
            const float weight=std::isfinite(requested)?static_cast<float>(std::clamp(requested,0.,1.)):0.f;
            mesh.materials.back().regional={color[0],color[1],color[2],weight};
        }
    }
    append_surface_grids(terrain, mesh, true);
    mesh.surface_index_count = mesh.indices.size();
    if (layout && layout->suspended_land) {
        // Fill the underside using the same clipped footprint, closing the
        // volume wherever the thickness goes to zero along the rim.
        std::vector<std::uint32_t> below(vertices.size(), UINT32_MAX);
        for (const auto &triangle : triangles) {
            for (int corner = 2; corner >= 0; --corner) {
                const int id = triangle.nodes[corner];
                if (below[id] == UINT32_MAX) {
                    const auto &v = vertices[id];
                    const auto [east, north] = h.fermi_ground(v.base);
                    const double height = v.height - layout->suspended_land->thickness(east, north);
                    below[id] = static_cast<std::uint32_t>(mesh.points.size());
                    mesh.points.push_back(h.lift(v.base, height));
                    auto material = mesh.materials[id];
                    material.surface = {static_cast<float>(height), .68f, 1.f, 0.f};
                    mesh.materials.push_back(material);
                }
                mesh.indices.push_back(below[id]);
            }
        }
    }
    append_surface_grids(terrain, mesh, false);
    for (const auto &face : terrain.excavation_faces())
        for (const auto point : face) {
            const auto base = h.ground(point);
            mesh.indices.push_back(static_cast<std::uint32_t>(mesh.points.size()));
            mesh.points.push_back(point);
            mesh.materials.push_back({
                {static_cast<float>(base.x), static_cast<float>(base.z), static_cast<float>(base.t)},
                {static_cast<float>(h.height(point)), .86f, 1.f, 0.f},
                gate_coordinates(terrain, gates, base)});
        }
    append_water(terrain, vertices, triangles, mesh);
    return mesh;
}

TerrainMask make_terrain_mask(const Terrain &terrain, int max_texture_size, const Catalog &catalog,
                              std::span<const PropPlacement> props) {
    const auto &layout = terrain.recipe().layout;
    if (!layout || !layout->strip || max_texture_size <= 0)
        return {};

    const auto &strip = *layout->strip;
    double east_min = std::numeric_limits<double>::infinity(), east_max = -east_min;
    for (const double north : strip.north) {
        const double center = strip.center(north);
        east_min = std::min(east_min, center + strip.east.front());
        east_max = std::max(east_max, center + strip.east.back());
    }
    const double north_min = strip.north.front(), north_span = strip.north.back() - north_min;
    const double east_span = east_max - east_min;
    constexpr double metres_per_texel = .65;
    const auto dimension = [&](double span) {
        return static_cast<int>(std::clamp(std::ceil(span / metres_per_texel), 1.,
                                          static_cast<double>(std::min(max_texture_size, 4096))));
    };
    TerrainMask mask;
    mask.width = dimension(east_span);
    mask.height = dimension(north_span);
    mask.mapping = {static_cast<float>(east_min), static_cast<float>(north_min),
                    static_cast<float>(1. / east_span), static_cast<float>(1. / north_span)};
    mask.texels.resize(static_cast<std::size_t>(mask.width) * mask.height);
    const double east_step = east_span / mask.width, north_step = north_span / mask.height;
    const auto coverage_byte = [](double value) {
        return static_cast<std::uint8_t>(std::lround(255. * std::clamp(value, 0., 1.)));
    };
    for (int row = 0; row < mask.height; ++row) {
        const double north = north_min + (row + .5) * north_step;
        const double center = strip.center(north);
        const auto offset = static_cast<std::size_t>(row) * mask.width;
        for (int col = 0; col < mask.width; ++col) {
            const double east = east_min + (col + .5) * east_step;
            if (east < center + strip.east.front() || east > center + strip.east.back())
                continue;
            const double trail = layout->trail(east, north);
            auto &texel = mask.texels[offset + col];
            texel[0] = coverage_byte(trail);
            if (layout->ground_cover) {
                const auto [cobbles, soil] = layout->ground_cover(east, north, trail);
                texel[2] = coverage_byte(cobbles);
                texel[3] = coverage_byte(soil);
            }
        }
    }
    const auto &h = terrain.space();
    for (const auto &prop : props) {
        const auto visual = catalog.visuals.find(prop.visual);
        if (!prop.enabled || visual == catalog.visuals.end())
            continue;
        for (const auto &part : visual->second.parts) {
            const auto [x, y, z] = part.center;
            const auto [sx, sy, sz] = part.size;
            const bool trunk = part.primitive == Primitive::Cone && sy > .9f && y < .15f &&
                               (part.finish == Finish::Bark || part.finish == Finish::Birch);
            const bool rock = part.finish == Finish::Mineral && y <= .14f && sx >= .45f &&
                              (part.primitive == Primitive::Canopy || part.primitive == Primitive::Ellipsoid);
            const bool footing = part.solid && part.primitive == Primitive::Box && sx >= .52f && sz >= .52f &&
                                 y - sy * .5f <= .12f;
            if (!trunk && !rock && !footing)
                continue;
            const auto at = h.offset(prop.position, x * prop.scale, y * prop.scale, z * prop.scale, prop.yaw);
            const auto [east, north, height] = h.fermi(at);
            const double bed = terrain.height(at);
            const double below = height - (trunk ? 0. : rock ? sy : sy * .5) * prop.scale;
            const double above = height + (trunk || rock ? sy : sy * .5) * prop.scale;
            if (bed < below - .28 || bed > above + .12 ||
                terrain.flooded(h.ground(at), bed))
                continue;
            const double normal_scale = h.cosine(bed / h.radius());
            const double stretch = h.cosine(east / h.radius());
            const double span_x = trunk ? sx * 2.3 + .95 : (rock ? sx : sx * .5) + .74;
            const double span_z = trunk ? span_x : (rock ? sz : sz * .5) + .74;
            const double rx = std::max(.92, span_x * prop.scale / normal_scale);
            const double rz = std::max(.92, span_z * prop.scale / normal_scale);
            const auto tip = h.fermi(h.offset(prop.position, (x + .5) * prop.scale, y * prop.scale,
                                              z * prop.scale, prop.yaw));
            const double angle = std::atan2((tip[1] - north) * stretch, tip[0] - east);
            const double c = std::cos(angle), s = std::sin(angle);
            const double east_extent = std::hypot(rx * c, rz * s);
            const double north_extent = std::hypot(rx * s, rz * c) / stretch;
            const auto col = [&](double u) { return static_cast<int>(std::floor((u - east_min) / east_step)); };
            const auto row = [&](double v) { return static_cast<int>(std::floor((v - north_min) / north_step)); };
            const int right = std::min(mask.width - 1, col(east + east_extent));
            const int top = std::min(mask.height - 1, row(north + north_extent));
            const double strength = trunk ? 245. : rock ? 210. : 185.;
            for (int j = std::max(0, row(north - north_extent)); j <= top; ++j) {
                const double dz = (north_min + (j + .5) * north_step - north) * stretch;
                for (int i = std::max(0, col(east - east_extent)); i <= right; ++i) {
                    const double dx = east_min + (i + .5) * east_step - east;
                    const double across = (dx * c + dz * s) / rx, along = (-dx * s + dz * c) / rz;
                    const double fade = std::max(0., 1. - across * across - along * along);
                    auto &shade = mask.texels[static_cast<std::size_t>(j) * mask.width + i][1];
                    shade = std::max(shade, static_cast<std::uint8_t>(strength * fade * fade));
                }
            }
        }
    }
    return mask;
}
} // namespace curved
