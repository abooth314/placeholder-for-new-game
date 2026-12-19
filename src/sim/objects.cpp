#include "sim/world.hpp"
#include "sim/geometry_query_memo.hpp"
#include "sim/terrain_sight.hpp"
#include "sim/route_ground.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <queue>
#include <stdexcept>
#include <utility>
namespace curved {
void World::create_objects(std::optional<std::span<const PropPlacement>> placements, bool populate) {
    const auto &h = terrain_.space();
    struct AnimalPlacement {
        const char *base;
        h3::Vec site;
        double yaw;
    };
    std::vector<AnimalPlacement> animals;
    auto make = [&](std::string base, std::string name, h3::Vec position, double yaw, double scale,
                    int faction, Handle handle) {
        WorldObject object{handle, std::move(base), std::move(name), position, yaw, scale, 0, 0, faction, {},
                           {}};
        const auto &recipe = catalog_.visuals.at(object.base);
        object.colliders = recipe_colliders(recipe, scale);
        object.walk_surfaces = recipe_walk_surfaces(recipe, scale);
        const auto extent = collider_extent(object.colliders);
        if (!extent)
            throw std::invalid_argument("World placement exceeds finite collision bounds");
        object.collision_bound = *extent;
        for (const auto &part : recipe.parts) {
            Collider shape{};
            for (int i = 0; i < 3; ++i) {
                shape.center[i] = part.center[i] * scale;
                shape.half[i] = part.size[i] * scale * .5;
            }
            if (part.primitive == Primitive::Box) {
                const double bottom = -shape.half[1] - std::abs(part.rise_x[0]) * shape.half[0] -
                                      std::abs(part.rise_z[0]) * shape.half[2];
                const double top = shape.half[1] + std::abs(part.rise_x[1]) * shape.half[0] +
                                   std::abs(part.rise_z[1]) * shape.half[2];
                shape.center[1] += (top + bottom) * .5;
                shape.half[1] = (top - bottom) * .5;
            } else if (part.primitive == Primitive::Beacon) {
                const double width = std::hypot(part.center[0], part.center[2]) + std::max(part.size[0], part.size[2]);
                object.radius = std::max(object.radius, width * scale);
                object.height = std::max(object.height, (part.center[1] + part.size[1]) * scale);
                continue;
            } else if (part.primitive == Primitive::Cone) {
                shape.round = true;
                shape.half[0] = shape.half[2] = std::max(part.size[0], part.size[2]) * scale;
                shape.center[1] += shape.half[1];
            } else if (part.primitive == Primitive::Ellipsoid || part.primitive == Primitive::Canopy ||
                       part.primitive == Primitive::Gourd) {
                for (auto &v : shape.half)
                    v *= part.primitive == Primitive::Canopy ? 2.5 : 2;
            } else if (part.primitive == Primitive::Roof || part.primitive == Primitive::Flame)
                shape.center[1] += shape.half[1];
            else if (part.primitive == Primitive::Triangle) {
                for (int i = 0; i < 3; ++i) {
                    const auto [lo, hi] = std::minmax({part.center[i], part.end[i], part.tip[i]});
                    shape.center[i] = (lo + hi) * .5 * scale;
                    shape.half[i] = ((hi - lo) * .5 + .01) * scale;
                }
            } else if (part.primitive == Primitive::Beam || part.primitive == Primitive::Leaf) {
                const auto margin = part.primitive == Primitive::Leaf
                                        ? std::max(part.size[0], part.size[1] + part.size[2]) : part.size[0];
                for (int i = 0; i < 3; ++i) {
                    shape.center[i] = (part.center[i] + part.end[i]) * .5 * scale;
                    shape.half[i] = (std::abs(part.end[i] - part.center[i]) * .5 + margin) * scale;
                }
            }
            object.pick_shapes.push_back(shape);
            if (part.primitive == Primitive::Triangle) {
                object.radius = std::max(object.radius, std::hypot(std::abs(shape.center[0]) + shape.half[0],
                                                                  std::abs(shape.center[2]) + shape.half[2]));
                object.height = std::max(object.height, std::abs(shape.center[1]) + shape.half[1]);
                continue;
            }
            // Conservative visual bound, not a hit shape.
            const double bound = std::hypot(part.center[0], part.center[2]) +
                                 std::max({part.size[0], part.size[1], part.size[2]});
            object.radius = std::max(object.radius, bound * scale);
            object.height = std::max(object.height, (part.center[1] + part.size[1]) * scale);
        }
        return object;
    };
    const auto &layout = terrain_.recipe();
    const auto &keep_cellar = layout.keep_cellar;
    const double feature_scale = terrain_.feature_scale();
    for (auto &fort : fortresses_) {
        fort.yaw = terrain_.keep_yaw(fort.faction);
        if (placements || !layout.generate_scenery) {
            // Open deployment sites still anchor reinforcement and retreat.
            fort.ruined = true;
            if (!layout.generate_scenery)
                fort.handle = {};
            continue;
        }
        fort.body = make(keep_cellar ? keep_cellar->keep_visual : "core:castle",
                         catalog_.factions[fort.faction].name + " castle", fort.position,
                         fort.yaw, layout.keep_scale, fort.faction, fort.handle);
    }
    auto add = [&](const std::string &base, const std::string &name, h3::Vec p, double yaw, double scale,
                   int faction = -1) {
        if (!catalog_.visuals.contains(base))
            return;
        Handle id{(static_cast<RefId>(entities_.epoch()) << 32) | 0x90000000U | objects_.size(), 1,
                  entities_.epoch()};
        objects_.push_back(make(base, name, p, yaw, scale, faction, id));
    };
    const auto build_index = [&] {
        for (const auto &object : objects_)
            scene_objects_.push_back(&object);
        for (const auto &fort : fortresses_)
            if (fort.body.handle)
                scene_objects_.push_back(&fort.body);
        structures_.rebuild(terrain_, scene_objects_, true);
        for (const auto *object : scene_objects_) {
            const auto &volumes = catalog_.visuals.at(object->base).interiors;
            if (volumes.empty())
                continue;
            double farthest = 0;
            for (const auto &volume : volumes) {
                double squared = 0;
                for (unsigned i = 0; i < 3; ++i) {
                    const double extent = std::abs(volume.center[i]) + volume.size[i] * .5;
                    squared += extent * extent;
                }
                farthest = std::max(farthest, std::sqrt(squared));
            }
            indoor_placements_.push_back({object, volumes, h.distance_limit(farthest * object->scale + .01)});
        }
    };
    std::vector<PropPlacement> authored_placements;
    if (!placements && !layout.landscape_placements.empty()) {
        authored_placements.reserve(layout.landscape_placements.size());
        for (const auto &p : layout.landscape_placements) {
            auto point = h.from_fermi(p.site[0],p.site[1],p.site[2]);
            if (p.snap_to_ground) point = terrain_.surface(point);
            authored_placements.push_back({p.visual,p.name,point,p.yaw,p.scale,p.faction,p.enabled});
        }
        placements = std::span<const PropPlacement>(authored_placements);
    }
    if (placements) {
        objects_.reserve(placements->size());
        for (const auto &prop : *placements) {
            if (!catalog_.visuals.contains(prop.visual) || !terrain_.valid_position(prop.position) ||
                !std::isfinite(prop.yaw) || !(prop.scale > 0 && prop.scale <= 32) || (prop.faction != -1 && !valid_faction(prop.faction)))
                throw std::invalid_argument("Invalid placed prop: " + prop.name);
            add(prop.visual, prop.name, prop.position, prop.yaw, prop.scale, prop.faction);
            auto &object = objects_.back();
            object.enabled = prop.enabled;
            object.kinematic = prop.kinematic;
            if (prop.ground_effect.type != GroundEffectType::None) {
                if (!std::isfinite(prop.ground_effect.trigger_radius) || prop.ground_effect.trigger_radius < 0)
                    throw std::invalid_argument("Invalid ground effect radius: " + prop.name);
                ground_effect_props_.push_back(objects_.size() - 1);
                object.ground_effect = prop.ground_effect;
                if (object.enabled)
                    object.ground_effect_instance = next_ground_effect_id_++;
            }
        }
        build_index();
        return;
    }
    const auto add_buildings = [&] {
        for (std::size_t i = 0; i < layout.buildings.size(); ++i) {
            const auto &building = layout.buildings[i];
            add(building.visual, building.name, terrain_.building_sites()[i], building.yaw, 1);
        }
    };
    if (!layout.generate_scenery) {
        add_buildings();
        build_index();
        return;
    }
    std::uint32_t seed = terrain_.seed() ^ 0xb5297a4dU;
    std::vector<std::string> trees;
    for (const auto &[id, recipe] : catalog_.visuals)
        if (id.starts_with("core:tree"))
            trees.push_back(id);
    auto random = [&]() {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return seed / 4294967296.0;
    };
    const bool expanded = layout.area_scale > 1;
    const bool has_building_sites = !layout.buildings.empty() || keep_cellar.has_value();
    std::size_t selected_trees = 0;
    auto plant = [&](h3::Vec base, const SurfaceSample &sample, double density) {
        if (!sample.walkable || sample.road || sample.bridge)
            return;
        const auto point = h.lift(base, sample.height);
        if (h.dist(h3::origin(), point) < 18 * feature_scale ||
            (layout.closed_ground && h.dist({-1, 0, 0, 0}, point) < 12 * feature_scale))
            return;
        bool home = false;
        for (const auto &fort : fortresses_)
            home |= h.dist(fort.position, point) < 19 * fort.body.scale;
        for (const auto &site : terrain_.structure_sites())
            home |= site && h.dist(*site, base) < 12;
        for (const auto &site : terrain_.house_sites())
            home |= site && h.dist(*site, base) < 9;
        for (const auto site : terrain_.frontier_sites())
            home |= h.dist(site, base) < 20;
        // The barrow and its two burial grounds are composed as clearings;
        // trees frame these places instead of scattering over their paths.
        if (terrain_.recipe().crypt) {
            home |= h.dist(h3::origin(), base) < 32;
            const auto &last = terrain_.crypt_passages().back();
            home |= h.dist(h.ground(h.offset(last.position, 0, 0, 11, last.yaw)), base) < 12;
        }
        if (!home && !trees.empty() && random() < density) {
            const auto &tree = terrain_.recipe().crypt && catalog_.visuals.contains("core:spooky_tree")
                                   ? std::string("core:spooky_tree")
                                   : trees[static_cast<std::size_t>(random() * trees.size()) % trees.size()];
            // Reserve the original draw and slot even when a building occupies this site.
            const auto place_tree = [&](double yaw, double scale) {
                ++selected_trees;
                for (std::size_t i = 0; i < layout.buildings.size(); ++i)
                    if (h.dist(h.ground(terrain_.building_sites()[i]), base) < layout.buildings[i].pad_radius + 3)
                        return;
                const auto ground = has_building_sites ? terrain_.sample(base) : sample;
                if (ground.walkable && !ground.road && !ground.bridge)
                    add(tree, "Tree", h.lift(base, ground.height), yaw, scale * feature_scale);
            };
            place_tree(random() * 2 * std::numbers::pi, .75 + random() * .6);
        }
    };
    // Aperture mesh vertices have no authored terrain scatter samples.
    const auto sample_count = terrain_.scenery_node_count();
    auto plant_at_node = [&](const NavNode &node, double density) {
        plant(node.base, has_building_sites ? terrain_.scenery_sample(node.base) : node.sample, density);
    };
    if (expanded) {
        // Keep the inner forest scatter independent of the larger mesh.
        const int grid = terrain_.grid_size();
        const double reference = layout.radius * feature_scale;
        const double inner_radius = feature_scale < 1 ? std::min(reference, .74 * h.radius()) : reference;
        const double extent = h.chart_extent(inner_radius);
        unsigned node = 0;
        for (int z = 0; z < grid && selected_trees < 150; ++z)
            for (int x = 0; x < grid && selected_trees < 150; ++x) {
                const double u = extent * (2. * x / (grid - 1) - 1), v = extent * (2. * z / (grid - 1) - 1);
                if (u * u + v * v <= extent * extent && node++ % 7 == 0) {
                    const auto p = h.from_chart(u, v);
                    plant(p, terrain_.scenery_sample(p), .48);
                }
            }
        const double density = std::min(.48, 2250. / sample_count);
        for (std::size_t i = 0; i < sample_count && selected_trees < 410; i += 7) {
            const auto &n = terrain_.nodes()[i];
            if (h.dist(h3::origin(), n.base) > reference + 1)
                plant_at_node(n, density);
        }
    } else {
        for (std::size_t i = 0; i < sample_count && selected_trees < 150; i += 7) {
            const auto &n = terrain_.nodes()[i];
            plant_at_node(n, .48);
        }
    }
    for (const auto &fort : fortresses_) {
        const auto ruin = terrain_.surface(h.offset(fort.position, (keep_cellar ? 2.35 : -3.8) * fort.body.scale, 0,
                                                     3.3 * fort.body.scale, fort.yaw));
        if (terrain_.legal(ruin))
            add("core:stepping_ruin", "Courtyard stepping ruin", ruin, fort.yaw + std::numbers::pi * .5, 1,
                fort.faction);
        for (int j = 0; j < 3; ++j) {
            const auto &base = terrain_.house_sites()[fort.faction * 3 + j];
            if (!base)
                continue;
            const auto p = terrain_.scenery_position(*base);
            if (terrain_.legal(p))
                add("core:house", "Village house", p, fort.yaw, 1);
        }
        const auto horse = terrain_.surface(h.offset(fort.position, 12 * fort.body.scale, 0, 4, fort.yaw));
        if (terrain_.legal(horse))
            animals.push_back({"core:mount", horse, fort.yaw});
        for (int side : {-1, 1}) {
            const auto &base = terrain_.structure_sites()[fort.faction * 2 + (side > 0)];
            if (!base)
                continue;
            const auto site = terrain_.scenery_position(*base);
            if (terrain_.legal(site) && terrain_.component(terrain_.nearest(site)) ==
                                            terrain_.component(terrain_.homes()[fort.faction]))
                add(side < 0 ? "core:watchtower" : "core:wayhouse", side < 0 ? "Watchtower" : "Wayhouse",
                    site, fort.yaw, 1);
        }
    }
    for (std::size_t i = 0; i < terrain_.frontier_sites().size(); ++i) {
        const auto site = terrain_.frontier_sites()[i];
        add(i % 2 ? "core:caravan_lodge" : "core:frontier_hall", i % 2 ? "Caravan Lodge" : "Frontier Hall",
            terrain_.scenery_position(site), std::atan2(-site.x, -site.z), 1);
    }
    if (terrain_.has_beacon())
        add("core:watchtower", "Antipode beacon", terrain_.scenery_position({-1, 0, 0, 0}), 0, 1.35);
    for (int river = 0; river < terrain_.recipe().rivers; ++river)
        for (double v : terrain_.crossings()) {
            const double u = (river - (layout.rivers - 1) * .5) * terrain_.river_spacing();
            const auto p = terrain_.surface(h.from_fermi(u, v));
            if (terrain_.recipe().closed_ground && !terrain_.sample(p).bridge)
                continue;
            const auto next = terrain_.surface(h.from_fermi(u + .5 * feature_scale, v));
            const auto tangent = h.log(p, next);
            const auto f = h.frame(p);
            add("core:bridge", "Bridge", p, std::atan2(h.dot(tangent, f.east), h.dot(tangent, f.north)),
                1);
        }
    if (terrain_.recipe().crypt) {
        const auto crypt = terrain_.crypt_floor();
        constexpr std::array jack_styles{"core:spooky_jack", "core:spooky_jack_fangs", "core:spooky_jack_scowl"};
        const auto remote = terrain_.crypt_remote_floor();
        for (const auto &room : terrain_.crypt_passages()) {
            switch (room.room) {
            case CryptRoom::Barrow:
                add("core:barrow_crypt", "Lantern barrow", room.position, room.yaw, 1);
                break;
            case CryptRoom::Chamber:
                add("core:remote_crypt", "Distant mausoleum", room.position, room.yaw, 1);
                break;
            case CryptRoom::Branch:
                add("core:crypt_branch", "Buried passage", room.position, room.yaw, 1);
                break;
            case CryptRoom::Ramp:
                add("core:crypt_ramp", "Crypt entrance", room.position, room.yaw, 1);
                break;
            }
        }
        const auto at = [&](double u, double v) {
            return terrain_.surface(h.offset(h.point(std::abs(u), u >= 0 ? 0 : std::numbers::pi), 0, 0, v));
        };
        const auto decorate = [&](const std::string &model, const char *name, h3::Vec p, double yaw, double size) {
            add(model, name, p, yaw, size);
        };
        decorate("core:crypt_mausoleum_portal", "Mausoleum gateway", at(44.8, 0), std::numbers::pi * .5, 1);
        // A pair of small fenced cemeteries reads as deliberate places, with
        // clear paths between rows, rather than random loose gravestones.
        for (int side : {-1, 1}) {
            const double cu = side * 22., cv = -side * 16.;
            for (int row = 0; row < 3; ++row)
                for (int column = 0; column < 5; ++column) {
                    const double u = cu + (column - 2) * 1.6 + (row % 2 ? .20 : -.12),
                                 v = cv + (row - 1) * 2.0;
                    decorate((row + column) % 4 ? "core:spooky_grave" : "core:spooky_grave_cross",
                        "Gravestone", at(u, v), side * .08 + (column - 2) * .025,
                        .82 + .06 * ((row + column) % 4));
                }
            for (double x : {-2.65, 2.65})
                for (double z : {-4.5, 4.5})
                    decorate("core:spooky_fence", "Cemetery fence", at(cu + x, cv + z), 0, 1.26);
            for (double z : {-2.25, 2.25})
                for (double x : {-4.9, 4.9})
                    decorate("core:spooky_fence", "Cemetery fence", at(cu + x, cv + z),
                        std::numbers::pi * .5, 1.24);
            // Pumpkins are clustered by cemetery openings, while the glowing
            // ones also supply individually flickering warm light recipes.
            for (int j = 0; j < 5; ++j) {
                const double u = cu + (j - 2) * .72, v = cv - side * (5.6 + (j % 2) * .65);
                decorate(j % 3 ? "core:spooky_pumpkin" : jack_styles[(j + (side > 0)) % jack_styles.size()],
                    "Pumpkin", at(u, v),
                    side < 0 ? 0 : std::numbers::pi, .65 + .12 * (j % 3));
            }
            for (int j : {-1, 1})
                decorate("core:spooky_spire", "Crooked cemetery lantern", at(cu + j * 6.1, cv - side * 5.4),
                    j * .35, j < 0 ? .88 : 1.05);
        }
        for (int end : {-1, 1})
            for (int side : {-1, 1})
                for (int j = 0; j < 4; ++j) {
                    const double u = side * (3.0 + .72 * (j % 2)), v = end * (8.7 + .9 * (j / 2));
                    decorate(j == 0 || j == 3 ? jack_styles[(j / 3 + (side > 0) + (end > 0)) % jack_styles.size()] :
                                               "core:spooky_pumpkin", "Pumpkin",
                        at(u, v), end < 0 ? std::numbers::pi : 0, .65 + .10 * j);
                }
        for (int side : {-1, 1})
            for (int j = 0; j < 3; ++j)
                decorate(j == 1 ? jack_styles[side > 0 ? 1 : 2] : "core:spooky_pumpkin", "Pumpkin",
                    at(43.5 + .7 * (j % 2), side * (2.1 + .6 * (j / 2))),
                    std::numbers::pi * .5, .65 + .1 * j);
        for (int side : {-1, 1}) {
            decorate("core:spooky_spire", "Mausoleum lantern", at(45.1, side * 3.0), side * .3,
                side < 0 ? 1.12 : .92);
            decorate("core:spooky_spire", "Barrow lantern", at(side * 4.8, side * 15.3), side * .55,
                side < 0 ? 1.05 : .9);
        }
        for (int i = 0; i < 10; ++i) {
            const double u = (i % 5 - 2) * 3.8, v = (i < 5 ? -1 : 1) * (9.5 + (i % 3) * 3.0);
            animals.push_back({"core:bat", h.offset(at(u, v), 0, 2.8 + (i % 4) * .85, 0), i * .6});
        }
        for (int i = 0; i < 8; ++i) {
            const double u = i < 4 ? (i % 2 ? .75 : -.75) : (i % 2 ? 20. : -20.);
            const double v = i < 4 ? (i / 2 ? 2.7 : -2.7) : (i % 3 - 1) * 2.0;
            const auto p = i < 4 ? h.offset(crypt, u, .012, v) : at(u, v);
            animals.push_back({"core:spider", p, i * .8});
        }
        for (double z : {-2.0, 2.0})
            animals.push_back({"core:spider", h.offset(remote, 0, .01, z), z});
    }
    if (keep_cellar)
        for (const auto &fort : fortresses_)
            add(keep_cellar->cellar_visual, "Castle cellar", fort.position, fort.yaw, fort.body.scale, fort.faction);
    add_buildings();
    if (keep_cellar && !keep_cellar->ruin_visual.empty())
        for (auto &fort : fortresses_) {
            fort.ruin_prop = objects_.size();
            add(keep_cellar->ruin_visual, fort.body.name + " ruins", fort.position, fort.yaw, fort.body.scale,
                fort.faction);
            objects_.back().enabled = false;
        }
    build_index();
    if (populate)
        for (const auto &[base, site, yaw] : animals)
            add_animal(base, site, yaw);
}
const Fortress *World::find_fortress(Handle handle) const {
    if ((handle.ref & 0xf0000000U) != 0x80000000U)
        return nullptr;
    const auto index = static_cast<std::uint32_t>(handle.ref) & 0x0fffffffU;
    if (index < fortresses_.size() && fortresses_[index].handle == handle && fortresses_[index].body.handle)
        return &fortresses_[index];
    return nullptr;
}

Fortress *World::find_fortress(Handle handle) {
    return const_cast<Fortress *>(std::as_const(*this).find_fortress(handle));
}

const ActorValues *World::object_values(Handle handle) const {
    if (const auto *actor = inspect(handle))
        return &actor->values;
    const auto *fortress = find_fortress(handle);
    return fortress ? &fortress->values : nullptr;
}

ActorValues *World::editable_values(Handle handle) {
    if (auto *actor = entities_.get(handle))
        return &actor->values;
    auto *fortress = find_fortress(handle);
    return fortress && !fortress->ruined ? &fortress->values : nullptr;
}

void World::step_fortresses() {
    for (auto &fortress : fortresses_) {
        if (!fortress.body.handle)
            continue;
        auto &values = fortress.values;
        values.expire(stats_.ticks);
        if (!fortress.ruined) {
            const double recovery = fortress.max_health() * values.effective(Value::HealthRegen) * limits::step;
            if (recovery > 0 && stats_.ticks > fortress.health_regen_after)
                values.heal(recovery);
            else if (recovery < 0 && !fortress.god && fortress.health() > 1)
                values.damage(std::min(-recovery, fortress.health() - 1));
            continue;
        }
        if (time() < fortress.rebuild_at)
            continue;
        const bool occupied = std::ranges::any_of(entities_.live(), [&](Handle handle) {
            const auto *actor = inspect(handle);
            if (!actor)
                return false;
            const double radius = catalog_.units.at(actor->base).radius;
            return placed_object_overlap(fortress.body, terrain_.space(), actor->position, radius,
                                         std::max(1.9, radius * 2), false, false);
        });
        if (occupied) {
            fortress.rebuild_at = time() + 1;
            continue;
        }
        values.refill_health_for_rebuild();
        set_fortress_ruined(fortress, false);
        ++stats_.rebuilds;
        feedback("core:heal", fortress.position, Feedback::Heal, fortress.faction, "keep-rebuild");
    }
}

void World::set_fortress_ruined(Fortress &fortress, bool ruined) {
    fortress.ruined = ruined;
    fortress.body.enabled = !ruined;
    if (fortress.ruin_prop) {
        auto &ruin = objects_[*fortress.ruin_prop];
        ruin.enabled = ruined;
        if (ruined && !ruin.walk_surfaces.empty())
            navigation_.clear(); // Existing graphs have no nodes for the newly enabled rubble tops.
    }
    invalidate_navigation();
}
bool World::set_prop_enabled(Handle handle, bool enabled) {
    const auto *object = static_object(handle);
    if (!object || ((handle.ref >> 28) & 0xf) != 9)
        return false;
    const auto index = static_cast<std::uint32_t>(handle.ref) & 0x0fffffffU;
    if (std::any_of(fortresses_.begin(), fortresses_.end(), [index](const auto &fort) {
            return fort.ruin_prop == index;
        }))
        return false;
    auto &prop = objects_[index];
    if (prop.enabled != enabled) {
        prop.enabled = enabled;
        if (prop.ground_effect.type != GroundEffectType::None)
            prop.ground_effect_instance = enabled ? next_ground_effect_id_++ : 0;
        if (enabled && (!prop.walk_surfaces.empty() || !catalog_.visuals.at(prop.base).route_points.empty()))
            navigation_.clear(); // Newly enabled floors and authored turns were absent from the graph.
        if (!prop.colliders.empty() || !prop.walk_surfaces.empty())
            invalidate_navigation();
        else if (!catalog_.visuals.at(prop.base).interiors.empty())
            ++geometry_revision_; // Enclosure changes even for a visual-only room.
    }
    return true;
}
bool World::set_prop_faction(Handle handle, int faction) {
    if ((faction != -1 && !valid_faction(faction)) || ((handle.ref >> 28) & 0xf) != 9 ||
        !static_object(handle))
        return false;
    objects_[static_cast<std::uint32_t>(handle.ref) & 0x0fffffffU].faction = faction;
    return true;
}
const WorldObject *World::static_object(Handle handle) const {
    const auto index = static_cast<std::uint32_t>(handle.ref) & 0x0fffffffU;
    switch (static_cast<std::uint32_t>(handle.ref) & 0xf0000000U) {
    case 0x80000000U:
        if (const auto *fortress = find_fortress(handle))
            return &fortress->body;
        break;
    case 0x90000000U:
        if (index < objects_.size() && objects_[index].handle == handle)
            return &objects_[index];
        break;
    }
    return nullptr;
}
std::optional<ObjectInfo> World::object(Handle handle) const {
    if (const auto *a = inspect(handle)) {
        const auto &def = catalog_.units.at(a->base);
        return ObjectInfo{handle,
                          ObjectKind::Actor,
                          a->base,
                          def.name,
                          a->position,
                          a->yaw,
                          def.radius,
                          def.animal ? def.animal->body_center[1] + def.animal->body_radii[1] :
                          def.has(Capability::Siege) ? 2.7 : 1.9,
                          a->faction,
                          a->values.health(),
                          a->values.effective(Value::MaxHealth)};
    }
    if (const auto *f = find_fortress(handle))
        return ObjectInfo{handle, ObjectKind::Fortress, f->body.base, f->body.name, f->position,
                          f->yaw, f->body.radius, f->body.height, f->faction, f->health(), f->max_health()};
    for (const auto &o : objects_)
        if (o.handle == handle)
            return ObjectInfo{handle,   ObjectKind::Prop, o.base,    o.name, o.position, o.yaw,
                              o.radius, o.height, o.faction, o.health, o.max_health};
    return {};
}
Handle World::resolve_object(RefId ref) const {
    if (const auto handle = resolve(ref))
        return handle;
    for (const auto &f : fortresses_)
        if (f.body.handle && f.handle.ref == ref)
            return f.handle;
    for (const auto &o : objects_)
        if (o.handle.ref == ref)
            return o.handle;
    return {};
}
bool World::static_clear(h3::Vec p, double radius, double height, Handle ignore,
                         const std::vector<const WorldObject *> *candidates, bool allow_step) const {
    if (height < 0)
        height = std::max(1.9, radius * 2);
    if (height > 1.2 && !allow_step && !terrain_.body_clear(p, height))
        return false;
    ScopedNativeTiming timer(stats_.cpu.static_collision);
    const auto &h = terrain_.space();
    const bool shared = candidates != nullptr;
    const auto window = shared ? structures_.query_window(p, radius + height) : StructureIndex::QueryWindow{};
    std::vector<const WorldObject *> owned;
    if (!candidates) {
        owned = structures_.query(p, radius + height);
        candidates = &owned;
    }
    const double step = allow_step && height > 1.2 ? body_step_clearance(radius) : 0;
    const bool body = height > 1.2;
    std::optional<h3::Vec> feet;
    bool clear = true;
    for (const auto *object : *candidates) {
        if (shared && !structures_.may_overlap(*object, window))
            continue;
        ++queries_.structure_candidates;
        if (!clear || !object->enabled || object->handle == ignore || object->colliders.empty())
            continue;
        if (h.spherical()) {
            // A contact lies within the object's native collider extent plus
            // capsule reach. The four-space chord is a lower bound on that arc.
            const auto delta = p - object->position;
            const double reach = (object->collision_bound + radius + height + .001) / h.radius();
            if (h.dot(delta, delta) > reach * reach)
                continue;
        }
        ++queries_.structure_narrow;
        if (!feet)
            feet = step > 0 ? h.exp(p, h.up(p) * step) : p;
        if (placed_object_overlap(*object, h, *feet, radius, height - step, body, body && !allow_step))
            clear = false;
    }
    return clear;
}
bool World::position_clear(h3::Vec p, double radius, Handle except) const {
    if (!terrain_.valid_position(p) || !supported(p, radius) || !static_clear(p, radius))
        return false;
    const auto &h = terrain_.space();
    for (auto handle : spatial_.query(p, radius + 6.1, h))
        if (handle != except)
            if (const auto *other = inspect(handle); other && other->solid_body)
                if (const double r = catalog_.units.at(other->base).radius;
                    bodies_overlap(h, p, radius + .015, std::max(1.9, radius * 2), other->position, r,
                                   std::max(1.9, r * 2)))
                    return false;
    return true;
}
bool World::static_segment(h3::Vec from, h3::Vec to, double radius) const {
    ScopedNativeTiming timer(stats_.cpu.static_segments);
    // Different actors repeatedly sweep the same doorways and flag stands.
    // Direction matters for steps and drops. Only reuse the static answer,
    // after the caller has charged the normal deterministic sweep budget.
    using Segments = GeometryQueryMemo<bool, 9, 8192>;
    thread_local Segments memo("CURVED_DISABLE_SEGMENT_CACHE");
    const Segments::Key key{
        std::bit_cast<std::uint64_t>(from.t), std::bit_cast<std::uint64_t>(from.x),
        std::bit_cast<std::uint64_t>(from.y), std::bit_cast<std::uint64_t>(from.z),
        std::bit_cast<std::uint64_t>(to.t), std::bit_cast<std::uint64_t>(to.x),
        std::bit_cast<std::uint64_t>(to.y), std::bit_cast<std::uint64_t>(to.z),
        std::bit_cast<std::uint64_t>(radius)};
    bool reused = true;
    const bool admitted = memo.get(epoch(), geometry_revision_, key, [&] {
        reused = false;
        return trace_static_segment(from, to, radius);
    });
    stats_.cpu.static_segment_cache_hits += reused;
    return admitted;
}
bool World::trace_static_segment(h3::Vec from, h3::Vec to, double radius) const {
    const auto &h = terrain_.space();
    const double distance = h.dist(from, to);
    const auto ground_from = h.ground(from), ground_to = h.ground(to);
    const double ground_distance = h.dist(ground_from, ground_to);
    if (h.spherical() && ground_distance >= (std::numbers::pi - 1e-6) * h.radius())
        return false;
    const auto ground_direction = h.log(ground_from, ground_to);
    // In H3, ground projection contracts distances. On the sphere, a ground
    // window cannot enclose arbitrary lifted body probes, so query those probes locally.
    std::vector<const WorldObject *> candidates;
    if (!h.spherical())
        candidates = structures_.query(h.exp(ground_from, ground_direction * .5),
                                       ground_distance * .5 + radius + std::max(1.9, radius * 2));
    const auto *shared = h.spherical() ? nullptr : &candidates;
    bool floors = false;
    for (const auto *object : structures_.query(h.interpolate(from, to, .5), distance * .5 + .2))
        floors |= !object->walk_surfaces.empty();
    if (!floors && h.dist(from, terrain_.surface(from)) < .04 && h.dist(to, terrain_.surface(to)) < .04) {
        if (!terrain_.segment_legal(from, to) || !route_ground_gaps(terrain_, from, to))
            return false;
        if (shared && shared->empty())
            return true;
        const int samples = std::max(1, static_cast<int>(std::ceil(distance / .35)));
        for (int i = 0; i <= samples; ++i)
            if (!static_clear(
                    terrain_.surface(h.exp(ground_from, ground_direction * (static_cast<double>(i) / samples))),
                    radius, -1, {}, shared))
                return false;
        return true;
    }
    const int count = std::max(1, static_cast<int>(std::ceil(ground_distance / .2)));
    auto previous = from;
    if (!static_clear(from, radius, -1, {}, shared))
        return false;
    for (int i = 1; i <= count; ++i) {
        const auto desired = h.exp(ground_from, ground_direction * (static_cast<double>(i) / count));
        bool static_verified = false;
        const auto support = walking_surface(desired, previous, radius, &static_verified, shared);
        if (!support || (!static_verified && !static_clear(*support, radius, -1, {}, shared)))
            return false;
        previous = *support;
    }
    return h.dist(previous, to) < .05;
}
double World::camera_clearance(h3::Vec from, h3::Vec to) const {
    const auto &h = terrain_.space();
    const double distance = h.dist(from, to);
    if (distance < .01)
        return distance;
    const auto nearby = structures_.query(h.interpolate(from, to, .5), distance * .5 + .25);
    const auto direction = h.log(from, to) * (1 / distance);
    for (double length = .25; length < distance; length += .15) {
        const auto p = h.exp(from, direction * length);
        if (terrain_.solid_at(p, .16))
            return std::max(.25, length - .25);
        for (const auto *object : nearby)
            if (placed_object_overlap(*object, h, p, .18, .3, false, false))
                return std::max(.25, length - .25);
    }
    return distance;
}
bool World::indoors(h3::Vec feet) const {
    // Copied bot observations, riding and presentation ask about the same
    // exact points repeatedly. Enclosure depends only on native geometry.
    // A moving/disabled structure advances the owning geometry revision.
    thread_local GeometryQueryMemo<bool, 4, 2048> memo("CURVED_DISABLE_INDOOR_CACHE");
    const GeometryQueryMemo<bool, 4, 2048>::Key key{
        std::bit_cast<std::uint64_t>(feet.t), std::bit_cast<std::uint64_t>(feet.x),
        std::bit_cast<std::uint64_t>(feet.y), std::bit_cast<std::uint64_t>(feet.z)};
    return memo.get(epoch(), geometry_revision_, key, [&] {
        const auto &space = terrain_.space();
        // Sample above the contact plane so exact floor points and seams agree.
        const auto point = space.offset(feet, 0, .14, 0);
        if (terrain_.enclosed(point))
            return true;
        for (const auto &placement : indoor_placements_) {
            const auto &object = *placement.object;
            if (!object.enabled || space.distance_key(object.position, point) > placement.distance_limit)
                continue;
            const auto &frame = object_frame(object, space);
            const auto v = space.log(object.position, point) * (1. / object.scale);
            const std::array local{space.dot(v, frame.east), space.dot(v, frame.up), space.dot(v, frame.north)};
            for (const auto &volume : placement.volumes)
                if (std::abs(local[0] - volume.center[0]) <= volume.size[0] * .5 &&
                    std::abs(local[1] - volume.center[1]) <= volume.size[1] * .5 &&
                    std::abs(local[2] - volume.center[2]) <= volume.size[2] * .5)
                    return true;
        }
        return false;
    });
}
bool World::precipitation_blocked(h3::Vec point, double ceiling) const {
    const auto &h = terrain_.space();
    if (terrain_.terrain_overhead(point))
        return true;
    const auto base = h.ground(point);
    const double height = h.height(point);
    constexpr double probe_radius = .025, spacing = .18;
    // A normal ray stays at a single projected chart location. Search the
    // nearby physical footprints and probe only the heights their solids span.
    for (const auto *object : structures_.query(point, probe_radius)) {
        if (object->colliders.empty())
            continue;
        const double origin = h.height(object->position);
        const double low = std::max(height, origin - object->collision_bound - spacing);
        const double high = std::min(ceiling, origin + object->collision_bound);
        if (high < low)
            continue;
        const int samples = std::max(1, static_cast<int>(std::ceil((high - low) / spacing)));
        for (int i = 0; i <= samples; ++i) {
            const auto at = h.lift(base, std::lerp(low, high, static_cast<double>(i) / samples));
            if (placed_object_overlap(*object, h, at, probe_radius, spacing + .04, false, false))
                return true;
        }
    }
    return false;
}
bool World::line_of_sight(h3::Vec from, h3::Vec to, Handle ignore) const {
    // Repeated observers often ask about unchanged endpoints. Only terrain is
    // retained: current structure/ignored-object admission still runs below.
    if (!terrain_sight(terrain_, from, to, epoch(), geometry_revision_))
        return false;
    return structure_line_of_sight(from, to, ignore);
}
bool World::structure_line_of_sight(h3::Vec from, h3::Vec to, Handle ignore) const {
    // Visibility/concealment admission remains with the live observer. This
    // trace contains only static geometry, so unchanged native endpoints and
    // an unchanged ignored identity can reuse its exact clear/blocked result.
    using SightMemo = GeometryQueryMemo<bool, 11, 8192>;
    thread_local SightMemo memo("CURVED_DISABLE_STRUCTURE_SIGHT_CACHE");
    const SightMemo::Key key{
        std::bit_cast<std::uint64_t>(from.t), std::bit_cast<std::uint64_t>(from.x),
        std::bit_cast<std::uint64_t>(from.y), std::bit_cast<std::uint64_t>(from.z),
        std::bit_cast<std::uint64_t>(to.t), std::bit_cast<std::uint64_t>(to.x),
        std::bit_cast<std::uint64_t>(to.y), std::bit_cast<std::uint64_t>(to.z),
        ignore.ref, ignore.generation, ignore.epoch};
    return memo.get(epoch(), geometry_revision_, key, [&] {
        const auto &h = terrain_.space();
        const double distance = h.dist(from, to);
        const auto direction = h.log(from, to);
        constexpr double radius = sight_probe_radius, height = sight_probe_height, probe_reach = sight_probe_reach;
        const int count = std::max(1, static_cast<int>(std::ceil(distance / sight_structure_spacing)));
        const double angle = distance / h.radius();
        const auto precise = [](h3::Vec point) {
            return point.t < 256 && std::abs(h3::dot(point, point) + 1) <= 2e-13 * (1 + point.t * point.t);
        };
        if (count > 8 && (h.flat() || (h.hyperbolic() && angle < 8 && precise(from) && precise(to)))) {
            const auto candidates = structures_.ray_candidates(from, to, probe_reach);
            if (candidates.empty())
                return true;
            const double sine = std::sinh(angle), cosine = std::cosh(angle);
            const auto sample_index = [&](double projected) {
                if (h.flat() || projected <= 0 || projected >= 1)
                    return projected * count;
                // Invert the Klein ratio of the two standard sinh interpolation
                // weights to recover the native arc-length fraction.
                const double a = (1 - projected) * to.t, b = projected * from.t;
                return std::atanh(b * sine / (a + b * cosine)) * count / angle;
            };
            struct RaySample {
                int index = 0;
                h3::Vec point{};
            };
            // Overlapping structure spans probe the same native ray samples.
            // Retain a bounded set for this ray while visiting objects in order.
            std::array<RaySample, 128> samples{};
            for (const auto &[object, enter, exit] : candidates) {
                if (object->handle == ignore)
                    continue;
                // Round outward to retain samples on projected and numeric edges.
                const int first = std::max(1, static_cast<int>(std::floor(sample_index(enter))));
                const int end = std::min(count, static_cast<int>(std::ceil(sample_index(exit))) + 1);
                for (int i = first; i < end; ++i) {
                    auto &sample = samples[static_cast<std::size_t>(i) % samples.size()];
                    if (sample.index != i) {
                        sample.point = h.exp(from, direction * (static_cast<double>(i) / count));
                        sample.index = i;
                    }
                    ++queries_.structure_candidates;
                    ++queries_.structure_narrow;
                    if (placed_object_overlap(*object, h, sample.point, radius, height, false, false))
                        return false;
                }
            }
            return true;
        }
        const auto candidates = structures_.query(h.exp(from, direction * .5), distance * .5 + probe_reach);
        if (candidates.empty())
            return true;
        const auto clear_samples = [&](int first, int end, const std::vector<const WorldObject *> &objects) {
            for (int i = first; i < end; ++i)
                if (!static_clear(h.exp(from, direction * (static_cast<double>(i) / count)), radius, height, ignore, &objects))
                    return false;
            return true;
        };
        constexpr int samples_per_slice = 16;
        if (count <= samples_per_slice + 1)
            return clear_samples(1, count, candidates);
        // A sphere around the slice midpoint contains every original sample's
        // collision probe. Empty slices have no structure work to resolve.
        std::vector<const WorldObject *> nearby;
        nearby.reserve(candidates.size());
        for (int first = 1; first < count; first += samples_per_slice) {
            const int end = std::min(count, first + samples_per_slice);
            const double middle = .5 * (first + end - 1) / count;
            const double reach = .5 * (end - 1 - first) * distance / count + probe_reach + .00001;
            const auto window = structures_.query_window(h.exp(from, direction * middle), reach);
            nearby.clear();
            for (const auto *object : candidates)
                if (object->handle != ignore && !object->colliders.empty() && structures_.may_overlap(*object, window))
                    nearby.push_back(object);
            if (!nearby.empty() && !clear_samples(first, end, nearby))
                return false;
        }
        return true;
    });
}
} // namespace curved
