#include "content/catalog.hpp"
#include "sim/world.hpp"
#include "view/landscape.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

namespace {
using namespace curved;

void require(bool okay, const char *message) {
    if (!okay)
        throw std::runtime_error(message);
}

double determinant(h3::Vec a, h3::Vec b, h3::Vec c) {
    return a.t * (b.x * c.z - b.z * c.x) - a.x * (b.t * c.z - b.z * c.t) + a.z * (b.t * c.x - b.x * c.t);
}

class SurfaceProbe {
  public:
    SurfaceProbe(const h3::Space &space, const Landscape &landscape) : space_(space), landscape_(landscape) {
        for (std::size_t i = 0; i < landscape.water_start; ++i) {
            const auto point = landscape.points[i];
            const auto height = space.height(point);
            bases_.push_back(space.ground(point));
            ratios_.push_back(point.y / space.cosine(height / space.radius()));
        }
    }
    std::optional<double> height(h3::Vec base) const {
        const double nearby = space_.distance_limit(5.8);
        for (std::size_t i = 0; i < landscape_.indices.size(); i += 3) {
            const auto a = landscape_.indices[i], b = landscape_.indices[i + 1],
                       c = landscape_.indices[i + 2];
            if (a >= landscape_.water_start)
                break;
            const auto p = bases_[a], q = bases_[b], r = bases_[c];
            if (-space_.dot(p, base) > nearby)
                continue;
            const double det = determinant(p, q, r);
            if (std::abs(det) < 1e-13)
                continue;
            const double u = determinant(base, q, r) / det, v = determinant(p, base, r) / det,
                         w = determinant(p, q, base) / det;
            if (std::min({u, v, w}) >= -1e-7) {
                const double normal = u * ratios_[a] + v * ratios_[b] + w * ratios_[c];
                return space_.radius() * (space_.spherical() ? std::atan(normal) : std::atanh(normal));
            }
        }
        return std::nullopt;
    }

  private:
    const h3::Space &space_;
    const Landscape &landscape_;
    std::vector<h3::Vec> bases_;
    std::vector<double> ratios_;
};

void verify_mesh(const Terrain &terrain, const Landscape &landscape) {
    const auto &h = terrain.space();
    require(landscape.points.size() == landscape.materials.size() && landscape.indices.size() % 3 == 0,
            "indexed terrain attributes align");
    for (const auto index : landscape.indices)
        require(index < landscape.points.size(), "each triangle references a native terrain vertex");

    std::map<std::pair<unsigned, unsigned>, unsigned> edge_uses;
    std::size_t land_vertices = 0, water_vertices = 0;
    for (std::size_t i = 0; i < landscape.indices.size(); i += 3) {
        const std::array triangle{landscape.indices[i], landscape.indices[i + 1], landscape.indices[i + 2]};
        const bool water = triangle[0] >= landscape.water_start;
        for (int corner = 0; corner < 3; ++corner) {
            const auto index = triangle[corner];
            require((index >= landscape.water_start) == water, "the water material is uniform across a face");
            const auto &point = landscape.points[index];
            require(h.valid(point), "rendered vertices are valid in the active metric");
            if (water) {
                require(std::abs(h.height(point) - terrain.water_level()) < 1e-6,
                        "water stays on its native normal surface");
                ++water_vertices;
            } else {
                ++land_vertices;
                ++edge_uses[std::minmax(index, triangle[(corner + 1) % 3])];
            }
        }
    }
    if (terrain.recipe().rivers)
        require(water_vertices > 0, "river fixtures produce visible water faces");
    require(land_vertices >= 3 * terrain.triangles().size(),
            "refinement retains the original ground coverage");
    std::size_t stray_edges = 0;
    for (const auto &[edge, count] : edge_uses) {
        require(count <= 2, "a ground edge is never shared by more than two faces");
        if (count == 1) {
            const auto a = h.ground(landscape.points[edge.first]);
            const auto b = h.ground(landscape.points[edge.second]);
            if (terrain.ground_hole(a, .06) && terrain.ground_hole(b, .06) &&
                terrain.ground_hole(h.interpolate(a, b, .5), .06))
                continue;
            const auto rim = terrain.playable_radius() - .08;
            if (terrain.recipe().closed_ground || h.dist(h3::origin(), a) <= rim ||
                h.dist(h3::origin(), b) <= rim)
                ++stray_edges;
        }
    }
    std::cout << terrain.recipe().name << " unpaired edges away from openings and rim: " << stray_edges
              << '\n';
    require(stray_edges == 0, "terrain has no unpaired land edges away from real openings and the map rim");
}

double verify_tree_roots(const Catalog &catalog, const Terrain &terrain, const Landscape &landscape) {
    const auto &h = terrain.space();
    const SurfaceProbe probe(h, landscape);
    if (terrain.recipe().crypt) {
        for (const auto point : {h.from_fermi(0, -11), h.from_fermi(0, 11), h.from_fermi(38, 0)})
            require(!probe.height(point), "the three actual barrow openings remain open");
        require(probe.height(h.from_fermi(12, 0)).has_value(), "the buried chamber retains its upper ground");
    }
    const World world(catalog, terrain, false);
    double largest_gap = 0;
    unsigned checked = 0;
    for (const auto &object : world.objects()) {
        if (!object.base.starts_with("core:tree") && object.base != "core:spooky_tree")
            continue;
        const auto visible = probe.height(h.ground(object.position));
        require(visible.has_value(), "a tree has rendered ground below its native anchor");
        const auto gap = h.height(object.position) - *visible;
        largest_gap = std::max(largest_gap, gap);
        require(gap < .64 * object.scale,
                "a grounded collar reaches the displayed terrain under its solid trunk");
        ++checked;
    }
    require(checked > 30, "the probe examined a representative stand of existing trees");
    return largest_gap;
}

void verify_plants(const Catalog &catalog, const Terrain &terrain, const Landscape &landscape) {
    require(landscape.plants.size() > 100 && landscape.plants.size() <= 2100,
            "representative maps retain a bounded understory");
    const auto &h = terrain.space();
    if (terrain.recipe().closed_ground) {
        const h3::Vec pole{-1, 0, 0, 0};
        require(std::any_of(landscape.plants.begin(), landscape.plants.end(),
                            [&](const Understory &plant) {
                                return -h.dot(pole, plant.point) < h.distance_limit(38);
                            }),
                "the global foliage budget reaches the opposite pole");
    }
    for (const auto &plant : landscape.plants) {
        require(h.valid(plant.point) && terrain.legal(plant.point),
                "understory is rooted on legal native land");
        require(!terrain.ground_hole(plant.point) && !terrain.sample(plant.point).road,
                "understory leaves apertures and inherited tracks clear");
        require(std::abs(h.height(plant.point) - terrain.height(plant.point)) < .28,
                "the mesh foot remains close to the authoritative surface");
        const auto &parts = catalog.visuals.at(std::string(plant.model)).parts;
        require(std::none_of(parts.begin(), parts.end(), [](const PartRecipe &part) { return part.solid; }),
                "small understory clumps have no solid shape");
    }
}

void verify_floodplain(const Terrain &terrain) {
    if (!terrain.recipe().water_level)
        return;
    const auto &h = terrain.space();
    const auto channel = terrain.sample(h.from_fermi(0, 11));
    const auto west = h.from_fermi(-8, 0), east = h.from_fermi(8, 0);
    const auto deck = terrain.sample(h3::origin());
    require(channel.water && !channel.walkable && terrain.water_level() - channel.height < .6,
            "the raised waterline covers a shallow channel that still blocks ground travel");
    require(deck.bridge && deck.walkable && deck.height - terrain.water_level() > .30 &&
                terrain.segment_legal(west, east),
            "the complete bridge crossing stays dry and continuously walkable");
    double previous = channel.height, steepest = 0;
    for (int i = 1; i <= 32; ++i) {
        const double height = terrain.height(h.from_fermi(i * .25, 11));
        steepest = std::max(steepest, std::abs(height - previous) / .25);
        previous = height;
    }
    std::cout << "Shore rise " << steepest << " m/m at L=" << h.radius() << " m\n";
    require(steepest < .43 && terrain.legal(h.from_fermi(7, 11)),
            "the lower banks grade into legal, readable dry footing");
}

void verify_regional_palette() {
    MapRecipe recipe;
    recipe.id = "test:regional_palette";
    recipe.name = "Regional palette";
    recipe.radius = 42.;
    recipe.water_level = 2.;
    recipe.layout = TerrainLayout{.homes = {{{-8, -16}, {8, 16}, {-8, 16}, {8, -16}, {0, 0}}},
                                  .height = [](double, double) { return 4.; },
                                  .trail = [](double, double) { return 0.; },
                                  .strip = FermiStrip{[](double) { return 0.; },
                                                      {-16, -8, 0, 8, 16},
                                                      {-32, -24, -16, -8, 0, 8, 16, 24, 32}}};
    const Terrain plain(recipe, 8147);
    const auto before = make_landscape(plain);
    recipe.layout->surface_color = [](double east, double, double, bool, bool, std::array<float, 3>) {
        return east < 0 ? std::array{.2f, .3f, .1f} : std::array{.8f, .85f, .9f};
    };
    const Terrain colored(recipe, 8147);
    const auto after = make_landscape(colored);
    require(before.indices == after.indices && before.points.size() == after.points.size(),
            "regional palette does not change terrain topology");
    for (std::size_t i = 0; i < before.points.size(); ++i) {
        require(plain.space().dist(before.points[i], after.points[i]) < 1.e-6,
                "regional palette leaves native support geometry unchanged");
        require(before.materials[i].regional[3] == 0 && after.materials[i].regional[3] == 1,
                "only an authored palette enables the detailed ground color binding");
        const auto expected = colored.sample(colored.space().ground(after.points[i])).color;
        for (std::size_t k = 0; k < 3; ++k)
            require(std::abs(after.materials[i].regional[k] - expected[k]) < 1.e-6,
                    "3D ground and atlas consume the same authoritative regional color");
    }
    recipe.layout->surface_color_weight = [](double east, double) {
        return std::clamp((east + 8.) / 16., 0., 1.);
    };
    const Terrain blended(recipe, 8147);
    const auto partial = make_landscape(blended);
    require(partial.indices == before.indices && partial.points.size() == before.points.size(),
            "regional palette strength does not change terrain topology");
    bool zero = false, middle = false, full = false;
    for (std::size_t i = 0; i < partial.points.size(); ++i) {
        const auto point = blended.space().ground(partial.points[i]);
        const auto coordinates = blended.space().fermi_ground(point);
        const auto expected = std::clamp((coordinates[0] + 8.) / 16., 0., 1.);
        const auto actual = partial.materials[i].regional[3];
        require(std::abs(actual - expected) < 1.e-5,
                "regional palette strength follows the authored Fermi mask");
        zero |= actual == 0; middle |= actual > 0 && actual < 1; full |= actual == 1;
    }
    require(zero && middle && full, "regional palette supports absent, partial and full blending");
}

void verify_authored_trail_mask() {
    MapRecipe recipe;
    recipe.id = "test:authored_trail";
    recipe.name = "Authored trail fixture";
    recipe.radius = 42.;
    recipe.layout = TerrainLayout{
        .homes = {{{-8, -16}, {8, 16}, {-8, 16}, {8, -16}, {0, 0}}},
        .height = [](double, double) { return 1.; },
        .trail =
            [](double east, double north) {
                const double center = 2.9 + 1.25 * std::sin(.23 * north);
                return std::clamp((1.01 - std::abs(east - center)) / .55, 0., 1.);
            },
        .strip =
            FermiStrip{[](double) { return 0.; }, {-16, -8, 0, 8, 16}, {-32, -24, -16, -8, 0, 8, 16, 24, 32}},
        .ground_cover =
            [](double east, double north, double trail) {
                return std::array{trail * .8, std::max(0., 1. - std::hypot(east - 6., north - 10.) / 4.)};
            }};
    const Terrain terrain(recipe, 8147);
    require(std::none_of(terrain.nodes().begin(), terrain.nodes().end(),
                         [](const NavNode &node) { return node.sample.road; }),
            "the winding trail passes between the terrain vertices");
    Catalog catalog;
    VisualRecipe tree;
    tree.id = "test:tree";
    tree.parts.push_back({.primitive = Primitive::Cone,
                          .center = {0, -.5f, 0},
                          .size = {.4f, 4, .2f},
                          .color = {.3f, .2f, .1f},
                          .finish = Finish::Bark});
    catalog.visuals.emplace(tree.id, tree);
    const auto &space = terrain.space();
    const std::array props{
        PropPlacement{tree.id, "Rooted tree", space.from_fermi(-5, 0, 1), 0, 1},
        PropPlacement{tree.id, "Raised tree", space.from_fermi(-5, 8, 4), 0, 1},
        PropPlacement{tree.id, "Disabled tree", space.from_fermi(-5, -8, 1), 0, 1, -1, false}};
    const auto mask = make_terrain_mask(terrain, 64, catalog, props);
    require(mask.width > 1 && mask.width <= 64 && mask.height == 64 &&
                mask.texels.size() == static_cast<std::size_t>(mask.width) * mask.height,
            "the authored trail mask stays within the available texture size");
    std::uint8_t contact = 0;
    for (int row = 0; row < mask.height; ++row) {
        std::uint8_t darkest = 0;
        const double north = mask.mapping[1] + (row + .5) / mask.height / mask.mapping[3];
        for (int col = 0; col < mask.width; ++col) {
            const double east = mask.mapping[0] + (col + .5) / mask.width / mask.mapping[2];
            const auto [trail, shade, cobbles, soil] =
                mask.texels[static_cast<std::size_t>(row) * mask.width + col];
            const double trail_weight = recipe.layout->trail(east, north);
            require(std::abs(trail / 255. - trail_weight) < .003,
                    "each texture sample matches the authored coverage in its native chart");
            const auto [cobble_weight, soil_weight] = recipe.layout->ground_cover(east, north, trail_weight);
            require(std::abs(cobbles / 255. - cobble_weight) < .003 &&
                        std::abs(soil / 255. - soil_weight) < .003,
                    "authored cover is sampled independently of trails and contact shade");
            require(!shade || std::hypot(east + 5., north) < 1.9,
                    "only the grounded enabled prop shades the terrain at its footing");
            contact = std::max(contact, shade);
            darkest = std::max(darkest, trail);
        }
        require(darkest > 230, "the texture preserves the trail through every row of the coarse grid");
    }
    require(contact > 160, "the ground texture picks up a rooted tree's contact shade");
}

void verify_authored_water_footprint() {
    MapRecipe recipe;
    recipe.name = "Authored stepped shorelines fixture";
    recipe.radius = 42.;
    recipe.rivers = 1;
    recipe.water_level = 2.18;
    constexpr double lip = .65;
    constexpr double pool = 2.65, pool_level = -2.4;
    recipe.layout = TerrainLayout{
        .height =
            [](double east, double) {
                return 2.1 - (east < lip  ? std::min(1.7, 1.6 * (lip - east))
                              : east < 9. ? std::min(7., 4. * (east - lip))
                                          : std::max(0., 7. - 1.8 * (east - 9.)));
            },
        .trail = [](double, double) { return 0.; },
        .strip = FermiStrip{[](double) { return 0.; }, {-16, -8, 0, 8, 16}, {-24, -16, -8, 0, 8, 16, 24}},
        .shallow_depth = [](double east, double) { return east < lip ? 2. : 0.; },
        .water_region = [](double east, double) { return east < lip    ? 1.
                                                         : east > pool ? 2.
                                                                       : 0.; },
        .water_elevation = [](double east, double) { return east > pool ? pool_level : 2.18; }};
    const Terrain terrain(recipe, 8147);
    const auto &h = terrain.space();
    const auto crest = terrain.sample(h.from_fermi(lip - .02, 0));
    const auto fall = terrain.sample(h.from_fermi(lip + .06, 0));
    const auto lower = terrain.sample(h.from_fermi(pool + .06, 0));
    require(crest.water && !fall.water && crest.height < terrain.water_level() && fall.height < crest.height,
            "the lip separates the lake from a dry cliff below the same datum");
    require(lower.water && lower.height < pool_level, "the separate pool floods at its own elevation");

    const auto mesh = make_landscape(terrain);
    std::size_t lake_shore = 0, pool_shore = 0;
    for (std::size_t i = mesh.water_start; i < mesh.points.size(); ++i) {
        const auto [east, north] = h.fermi_ground(h.ground(mesh.points[i]));
        require(east <= lip + 1e-8 || east >= pool - 1e-8, "rendered water stays outside the dry divide");
        const double level = east < pool - 1e-8 ? terrain.water_level() : pool_level;
        require(std::abs(h.height(mesh.points[i]) - level) < 1e-6,
                "clipped vertices remain at the native water level");
        const auto &surface = mesh.materials[i].surface;
        require(std::abs(surface[3] - (level - surface[0])) < 1e-6,
                "the shader receives depth below the local water surface");
        if (std::abs(east - lip) < .004)
            ++lake_shore;
        if (std::abs(east - pool) < .004)
            ++pool_shore;
    }
    require(lake_shore > 6 && pool_shore > 6, "both surfaces reach their clipped shorelines");
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const auto a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        if (a >= mesh.water_start) {
            const double level = h.height(mesh.points[a]);
            require(std::abs(h.height(mesh.points[b]) - level) < 1e-6 &&
                        std::abs(h.height(mesh.points[c]) - level) < 1e-6,
                    "a water face cannot join two surfaces across a dry divide");
        }
    }
}

void verify_explicit_liquid_fragment() {
    MapRecipe recipe;
    recipe.name = "Subcell liquid fragment fixture";
    recipe.radius = 42.;
    recipe.rivers = 1;
    recipe.water_level = -3.;
    recipe.layout = TerrainLayout{
        .height = [](double, double) { return -4.; },
        .trail = [](double, double) { return 0.; },
        .strip = FermiStrip{[](double) { return 0.; }, {-16, -8, 0, 8, 16}, {-16, -8, 0, 8, 16}},
        .shallow_depth = [](double, double) { return 2.; },
        .water_region =
            [](double east, double north) {
                return east >= 2. && north >= 2. && east + north <= 4.2 ? 1. : 0.;
            },
        .water_elevation = [](double, double) { return -3.; }};
    const h3::Space space(48.);
    recipe.layout->liquid_triangles.push_back(
        {{space.from_fermi(2., 2.), space.from_fermi(2.2, 2.), space.from_fermi(2., 2.2)}, -3.});
    const Terrain terrain(recipe, 8147);
    const auto mesh = make_landscape(terrain);
    require(mesh.points.size() - mesh.water_start == 3,
            "an explicit liquid fragment survives when the terrain lattice misses its interior");
    for (std::size_t i = mesh.water_start; i < mesh.points.size(); ++i) {
        require(std::abs(terrain.space().height(mesh.points[i]) + 3.) < 1e-7,
                "an explicit fragment retains its negative native surface elevation");
        require(std::abs(mesh.materials[i].surface[3] - 1.) < 1e-6,
                "an explicit fragment reports the same full bed depth to the shader");
    }
    require(terrain.sample(space.from_fermi(2.04, 2.04)).water &&
                !terrain.sample(space.from_fermi(2.3, 2.3)).water,
            "explicit render geometry does not replace simulation water membership");

    auto &face = recipe.layout->liquid_triangles.front();
    face.vertex_levels = std::array{-3., -2.9, -2.8};
    const Terrain sloping(recipe, 8147);
    const auto sloped_mesh = make_landscape(sloping);
    for (std::size_t i = 0; i < 3; ++i) {
        const auto vertex = sloped_mesh.water_start + i;
        require(std::abs(sloping.space().height(sloped_mesh.points[vertex]) - (*face.vertex_levels)[i]) <
                    1e-7,
                "explicit sloping liquid retains each vertex's native normal elevation");
        require(std::abs(sloped_mesh.materials[vertex].surface[3] - ((*face.vertex_levels)[i] + 4.)) < 1e-6,
                "sloping liquid reports each vertex's actual bed depth to the shader");
    }
    (*face.vertex_levels)[1] = std::numeric_limits<double>::quiet_NaN();
    bool invalid_rejected = false;
    try {
        const Terrain invalid(recipe, 8147);
    } catch (const std::invalid_argument &) {
        invalid_rejected = true;
    }
    require(invalid_rejected, "non-finite liquid vertex elevations are rejected before publication");
}
void verify_authored_ground_footprint() {
    MapRecipe recipe;
    recipe.radius = 60.;
    recipe.curvature_radius = 128.;
    recipe.generate_scenery = false;
    TerrainLayout layout{.homes = {{-12., -12.}, {12., 12.}},
                         .height = [](double, double) { return 1.; },
                         .trail = [](double, double) { return 0.; },
                         .strip = FermiStrip{[](double) { return 0.; },
                                             {-30., -24., -18., -12., -6., 0., 6., 12., 18., 24., 30.},
                                             {-30., -24., -18., -12., -6., 0., 6., 12., 18., 24., 30.}},
                         .grass_blades = false,
                         .ground_rim =
                             [](double e, double n) {
                                 return std::min({26. - std::abs(e), 26. - std::abs(n),
                                                  std::max(std::abs(e) - 4., std::abs(n) - 4.)});
                             }};
    recipe.layout = layout;
    const Terrain terrain(recipe, 8147);
    const auto mesh = make_landscape(terrain);
    const SurfaceProbe probe(terrain.space(), mesh);
    const auto at = [&](double e, double n) { return terrain.space().from_fermi(e, n); };
    require(terrain.ground_hole(at(0., 0.)) && !terrain.legal(at(0., 0.)),
            "authored interior void has no native ground support");
    require(!probe.height(at(0., 0.)) && !probe.height(at(28., 0.)),
            "rendered footprint leaves the interior hole and exterior empty");
    require(probe.height(at(12., 0.)).has_value() && terrain.legal(at(12., 0.)),
            "clipped ground retains its native admitted surface");
    require(mesh.surface_index_count == mesh.indices.size(),
            "ground-only footprint does not manufacture an underside");
}

void verify_parametric_surface_grids() {
    MapRecipe recipe;
    recipe.name = "Native surface grid fixture";
    recipe.radius = 24.;
    recipe.rivers = 0;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{
        .homes = {{-5., -3.}, {5., 3.}},
        .height = [](double e, double) { return 2.4 + .02 * e; },
        .trail = [](double, double) { return 0.; },
        .strip = FermiStrip{[](double) { return 0.; }, {-12., -6., 0., 6., 12.}, {-12., -6., 0., 6., 12.}},
        .grass_blades = false};
    const Terrain original(recipe, 8147, 256.);
    constexpr std::array<std::uint16_t, 4> follow{32768,32768,32768,32768};
    constexpr std::array<std::uint16_t, 4> wall{400,400,400,65535};
    constexpr std::array<std::uint8_t, 4> paint{};
    constexpr std::array<std::uint8_t, 1> full{3}, half{4};
    constexpr std::array palette{TerrainSurfacePaint{{.3f,.2f,.3f},TerrainSurfaceFinish::Rock}};
    recipe.layout->surface_grids = {
        {TerrainSurfaceAxis::Height,2,2,-8.,-8.,16.,16.,19.,.01,follow,full,paint,palette,true,true},
        {TerrainSurfaceAxis::East,2,2,-8.,2.,16.,6.,0.,.01,wall,half,paint,palette,false,false}};
    recipe.layout->render_ground = false;
    const Terrain observed(recipe, 8147, 256.);
    require(original.nodes().size() == observed.nodes().size(), "surface grids do not create navigation samples");
    for (std::size_t i=0;i<original.nodes().size();++i) {
        const auto &a=original.nodes()[i], &b=observed.nodes()[i];
        require(a.point.t==b.point.t && a.point.x==b.point.x && a.point.y==b.point.y && a.point.z==b.point.z &&
                    a.sample.walkable==b.sample.walkable && a.edges.size()==b.edges.size(),
                "surface grids preserve physical height, admission and navigation");
    }
    const auto mesh=make_landscape(observed);
    require(mesh.surface_index_count==6 && mesh.indices.size()==9,
            "fixed patterns retain one ground quad and one non-ground triangle without bridging missing samples");
    const auto &h=observed.space();
    for (std::size_t i=0;i<mesh.surface_index_count;++i) {
        const auto point=mesh.points[mesh.indices[i]];
        require(std::abs(h.height(point)-observed.height(point))<1e-9,
                "ground-following skins use the authoritative off-grid height rather than their encoded depth");
    }
    for (std::size_t i=mesh.surface_index_count;i<mesh.indices.size();++i) {
        const auto q=h.fermi(mesh.points[mesh.indices[i]]);
        require(std::abs(q[0]-4.)<1e-8,"side charts reconstruct native Fermi points at the measured east coordinate");
    }
    require(mesh.points.size()==mesh.materials.size(),"procedural grid attributes remain aligned");
    recipe.layout->surface_grids[0].columns=0;
    bool rejected=false;
    try { const Terrain invalid(recipe,8147,256.); } catch (const std::invalid_argument &) { rejected=true; }
    require(rejected,"malformed procedural grids fail at the domain boundary");
}

void verify_observer_refinement_budget() {
    std::size_t detail_queries = 0;
    MapRecipe recipe;
    recipe.name = "Observer sharp-fold fixture";
    recipe.radius = 24.;
    recipe.rivers = 0;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{
        .homes = {{-5., -3.}, {-5., 3.}},
        .height = [](double east, double) { return .1 + 2. * std::min(1.5, std::abs(east - .37)); },
        .trail = [](double, double) { return 0.; },
        .strip = FermiStrip{[](double) { return 0.; }, {-8., -4., 0., 4., 8.}, {-6., -3., 0., 3., 6.}},
        .grass_blades = false,
        .surface_detail = [&](double east, double) {
            ++detail_queries;
            return std::abs(east - .37) < 1.2 ? .08 : 0.;
        },
        .surface_detail_passes = 1};
    const Terrain coarse(recipe, 8147, 256.);
    recipe.layout->surface_detail_passes = 7;
    const Terrain fine(recipe, 8147, 256.);
    require(!coarse.nodes().empty() &&
                std::any_of(coarse.nodes().begin(), coarse.nodes().end(), [](const auto &node) {
                    return node.sample.walkable && !node.edges.empty();
                }),
            "sharp-fold fixture retains admitted connected navigation samples");
    require(coarse.nodes().size() == fine.nodes().size(), "observer budget does not add navigation nodes");
    for (std::size_t i = 0; i < coarse.nodes().size(); ++i) {
        const auto &a = coarse.nodes()[i], &b = fine.nodes()[i];
        require(a.point.t == b.point.t && a.point.x == b.point.x && a.point.y == b.point.y && a.point.z == b.point.z &&
                    a.sample.height == b.sample.height && a.sample.walkable == b.sample.walkable &&
                    a.sample.water == b.sample.water && a.edges.size() == b.edges.size(),
                "observer budget preserves authoritative heights, admission and navigation samples");
        for (std::size_t edge = 0; edge < a.edges.size(); ++edge)
            require(a.edges[edge].node == b.edges[edge].node && a.edges[edge].length == b.edges[edge].length,
                    "observer budget preserves the native navigation graph");
    }
    const auto coarse_mesh = make_landscape(coarse);
    detail_queries = 0;
    const auto fine_mesh = make_landscape(fine);
    std::cout << "Sharp-fold detail queries " << detail_queries << " for "
              << fine_mesh.surface_index_count / 3 << " faces\n";
    require(detail_queries <= fine_mesh.surface_index_count * 2,
            "seven-pass observer refinement bounds repeated authored detail queries");
    const auto at = coarse.space().from_fermi(.37, 1.13);
    const auto coarse_height = SurfaceProbe(coarse.space(), coarse_mesh).height(at);
    const auto fine_height = SurfaceProbe(fine.space(), fine_mesh).height(at);
    require(coarse_height && fine_height, "both observer approximations cover the sharp fold");
    const double exact = coarse.height(at);
    require(exact == fine.height(at), "observer budget preserves the exact off-grid terrain height");
    const double old_error = std::abs(*coarse_height - exact), new_error = std::abs(*fine_height - exact);
    std::cout << "Observer sharp-fold error " << old_error << " -> " << new_error << " m\n";
    require(old_error > .15 && new_error < .06 && new_error < old_error * .25 &&
                fine_mesh.surface_index_count > coarse_mesh.surface_index_count,
            "bounded observer refinement improves an actual rendered sharp feature");
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected source root");
        const auto root = std::filesystem::path(argv[1]);
        verify_regional_palette();
        verify_authored_trail_mask();
        verify_authored_water_footprint();
        verify_explicit_liquid_fragment();
        verify_authored_ground_footprint();
        verify_parametric_surface_grids();
        verify_observer_refinement_budget();
        const auto catalog = load_catalog(root / "assets", root / "user");
        for (const auto [index, radius] : {std::pair{0, 48.}, {1, 30.}, {1, 48.}, {2, 48.}, {3, 96.}}) {
            const Terrain terrain(catalog.maps.at(index), 8147, radius);
            const auto landscape = make_landscape(terrain);
            verify_mesh(terrain, landscape);
            verify_plants(catalog, terrain, landscape);
            verify_floodplain(terrain);
            const auto gap = verify_tree_roots(catalog, terrain, landscape);
            std::cout << terrain.recipe().name << " at L=" << terrain.space().radius()
                      << " m: " << landscape.indices.size() / 3 << " faces, " << landscape.plants.size()
                      << " understory patches, largest trunk-to-mesh offset " << gap << " m\n";
        }
        auto closed_moor = catalog.maps.at(2);
        closed_moor.geometry = h3::Geometry::Spherical;
        closed_moor.closed_ground = true;
        closed_moor.curvature_radius = 96.;
        const Terrain terrain(closed_moor, 8147);
        const auto landscape = make_landscape(terrain);
        verify_mesh(terrain, landscape);
        const SurfaceProbe probe(terrain.space(), landscape);
        for (const auto coordinates : {std::array{0., -11.}, std::array{0., 11.}, std::array{38., 0.}})
            require(!probe.height(terrain.space().from_fermi(coordinates[0], coordinates[1])),
                    "all Hollow Moor entrances also remain open on the closed sphere");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
