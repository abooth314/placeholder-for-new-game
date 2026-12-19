#include "sim/world.hpp"
#include "sim/actor_controls.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>

using namespace curved;

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void traverse(World &world, Handle actor, h3::Vec goal, bool longitude_seam) {
    const auto &space = world.terrain().space();
    require(world.move_to(actor, goal), "AI body admits a cross-seam route");
    bool crossed = false;
    for (int tick = 0; tick < 1100; ++tick) {
        const auto *body = world.inspect(actor);
        require(body && body->controller == Controller::SquadAI, "traversal retains a native AI actor");
        const auto previous = body->position;
        const auto before = space.frame(previous, body->yaw).north;
        world.step();
        body = world.inspect(actor);
        require(body && space.valid(body->position), "AI keeps a valid spherical position while crossing");
        require(!body->airborne, "AI remains grounded over the closed terrain");
        const auto after = space.frame(body->position, body->yaw).north;
        require(space.dot(space.transport(previous, body->position, before), after) > .32,
                "AI facing stays continuous in its transported frame");
        crossed |= previous.t < 0 && body->position.t < 0 &&
                   (longitude_seam ? (previous.z < 0) != (body->position.z < 0)
                                   : (previous.x < 0) != (body->position.x < 0));
        if (space.dist(body->position, goal) < .36) {
            require(crossed, "arrival went through the tested spherical seam");
            return;
        }
    }
    throw std::runtime_error("AI failed to arrive across the spherical seam");
}

void routes(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const double radius = space.radius();
    require(std::abs(terrain.playable_radius() - std::numbers::pi * radius) < 1e-9,
            "closed spherical mesh reaches the antipode");
    require(std::abs(terrain.ground_area() - 4 * std::numbers::pi * radius * radius) < 1e-6,
            "closed spherical reference area is that of the whole sphere");
    const auto pole = terrain.surface({-1, 0, 0, 0});
    const auto nearest = terrain.nearest(pole);
    require(space.dist(pole, terrain.nodes()[nearest].point) < .01,
            "opposite pole is a connected native sample");
    World world(catalog, terrain, false, 200);
    world.combat = false;
    world.reinforce_rate = 0;
    const auto from = terrain.surface(space.point(2.60 * radius, .23));
    const auto to = terrain.surface(space.point(2.60 * radius, -.23));
    const auto coordinates = space.fermi(from);
    require(space.dist(from, space.from_fermi(coordinates[0], coordinates[1], coordinates[2])) < 1e-8,
            "console chart round-trips far-hemisphere positions");
    const auto actor = world.spawn("core:swordsman", 0, from);
    require(static_cast<bool>(actor), "AI starts on the far hemisphere");
    traverse(world, actor, to, true);
    const auto north = terrain.surface(space.point((std::numbers::pi - .13) * radius, .09));
    const auto south = terrain.surface(space.point((std::numbers::pi - .13) * radius, std::numbers::pi + .09));
    require(world.teleport(actor, north), "AI can be placed beside the antipode");
    traverse(world, actor, south, false);
    std::cout << "AI crossed the longitude seam and routed past the antipode\n";
}

void held_player_heading(Catalog catalog, const Terrain &terrain) {
    // Leave the antipode clear to exercise the coordinate change itself.
    catalog.visuals.erase("core:watchtower");
    const auto &space = terrain.space();
    World world(catalog, terrain, false);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const h3::Vec pole{-1, 0, 0, 0};
    const auto start = terrain.surface(space.point(std::numbers::pi * space.radius() - 2.6, .71));
    const auto actor = world.spawn("core:swordsman", 0, start);
    require(actor && world.possess(actor), "player starts near the spherical frame switch");
    const auto before = space.ground(world.inspect(actor)->position);
    const auto forward = space.unit(space.log(before, pole));
    const auto frame = space.frame(before);
    PlayerIntent intent;
    intent.east = space.dot(forward, frame.east);
    intent.north = space.dot(forward, frame.north);
    intent.facing_yaw = std::atan2(intent.east, intent.north);
    intent.facing = true;
    world.player_intent(intent);
    for (int tick = 0; tick < 55; ++tick) {
        const auto previous = space.ground(world.inspect(actor)->position);
        world.step();
        const auto *body = world.inspect(actor);
        require(body && !body->airborne, "held forward remains grounded over the pole");
        const auto now = space.ground(body->position);
        const auto expected = space.transport(before, previous, forward);
        require(space.dot(space.unit(space.log(previous, now)), expected) > .999,
                "one held player input continues forward across every spherical frame");
        require(space.dot(space.frame(now, body->facing_yaw).north, space.transport(before, now, forward)) > .999,
                "held aim stays in the same physical direction as movement");
    }
    require(world.inspect(actor)->position.x < -.02, "player walks through the far pole and out the other side");
    std::cout << "Held player movement and aim crossed both far-pole frame changes\n";
}

void acquire_across_seams(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const double L = space.radius();
    const auto engage = [&](h3::Vec from, h3::Vec to, bool scripted) {
        World world(catalog, terrain, false);
        if (!scripted)
            world.set_actor_control_source({}); // Explicit native target-acquisition fixture.
        world.reinforce_rate = 0;
        const auto a = world.spawn("core:swordsman", 0, terrain.surface(from));
        const auto b = world.spawn("core:swordsman", 1, terrain.surface(to));
        require(a && b && world.set_relation(0, 1, -1, true), "seam engagement admits two opposing AI bodies");
        bool acquired = false;
        const auto contacted = [&] {
            return world.stats().blade_contacts > 0 || (scripted && world.stats().shield_blocks > 0);
        };
        for (int tick = 0; tick < 260 && !contacted(); ++tick) {
            world.step();
            const auto *one = world.inspect(a);
            const auto *two = world.inspect(b);
            acquired |= (one && one->target == b) || (two && two->target == a);
        }
        if (scripted) {
            for (auto pilot : {a, b}) {
                const auto report = world.actor_control_report(pilot);
                if (!acquired || !contacted()) {
                    const auto *body = world.inspect(pilot);
                    const auto *opponent = world.inspect(pilot == a ? b : a);
                    const auto *command = world.actor_controls(pilot);
                    std::cerr << "Spherical script: " << (report ? report->reason : "missing report")
                              << "; " << (report ? report->error : "")
                              << "; distance=" << (body && opponent ? space.dist(body->position, opponent->position) : -1)
                              << " yaw=" << (body ? body->yaw : 0) << " pitch=" << (body ? body->facing_pitch : 0)
                              << " primary=" << (command && command->primary) << " guard=" << (command && command->guard)
                              << " phase=" << (body ? static_cast<int>(body->weapon.phase) : -1)
                              << " melee=" << world.stats().melee << " blocks=" << world.stats().shield_blocks << '\n';
                }
                require(world.externally_controlled(pilot) && report && report->plans > 0 && report->failures == 0,
                        "installed spherical pilots execute their copied-value policies without failures");
            }
        }
        require(acquired && contacted(),
                "autonomous targeting and melee contact reach opponents across the seam");
        std::cout << (scripted ? "Scripted" : "Native") << " seam: " << world.stats().blade_contacts
                  << " body contacts, " << world.stats().shield_blocks << " physical shield blocks\n";
    };
    const double equator = std::numbers::pi * L * .5;
    for (bool scripted : {false, true}) {
        engage(space.point(2.60 * L, .09), space.point(2.60 * L, -.09), scripted);
        engage(space.point(equator - 3.2, .14), space.point(equator + 3.2, .14), scripted);
    }
    std::cout << "Native and scripted AI fought across the longitude wrap and the hemisphere index boundary\n";
}

void bases(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    World world(catalog, terrain, false, 200);
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const auto &keep = world.fortresses().front();
    for (int index = 0; index < 40; ++index) {
        const double x = (index % 8 - 3.5) * 1.75;
        const double z = 1.8 + (index / 8) * 1.85;
        const auto point = terrain.surface(space.offset(keep.position, x, 0, z, keep.yaw));
        const auto actor = world.spawn("core:swordsman", 0, point);
        require(actor && space.dist(world.inspect(actor)->position, keep.position) < 15,
                "fortress courtyard fits forty independently separated actors");
    }
    const auto &ruin = world.fortresses()[1];
    require(world.damage_fortress(ruin.handle, ruin.health(), 0), "one weak faction starts with a ruined keep");
    world.reinforce_rate = 3;
    for (int i = 0; i < 105; ++i)
        world.step();
    require(world.factions()[0].alive == 40 && world.fortresses()[1].ruined,
            "full-strength side stays capped while the ruined keep remains ruined");
    for (unsigned i = 1; i < default_faction_count; ++i)
        require(world.factions()[i].alive >= 8, "low-strength factions recover in the same reinforcement windows");
    std::cout << "Fortress admits forty bodies and weaker factions recover, including the ruined keep\n";
}

void house(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    World world(catalog, terrain, false);
    world.combat = false;
    world.reinforce_rate = 0;
    const auto home = std::find_if(world.objects().begin(), world.objects().end(), [](const WorldObject &o) {
        return o.base == "core:house";
    });
    require(home != world.objects().end(), "closed battlefield places a functional village house");
    const auto outside = terrain.surface(space.offset(home->position, 0, 0, 6.5, home->yaw));
    const auto inside = space.offset(home->position, 0, .11, .9, home->yaw);
    const auto actor = world.spawn("core:swordsman", 0, outside);
    require(actor && world.move_to(actor, inside), "native house doorway admits an interior destination");
    for (int i = 0; i < 240 && space.dist(world.inspect(actor)->position, inside) > .36; ++i)
        world.step();
    if (space.dist(world.inspect(actor)->position, inside) > .36) {
        const auto &body = *world.inspect(actor);
        const auto relative = space.log(home->position, body.position);
        const auto frame = space.frame(home->position, home->yaw);
        std::cerr << "House arrival remaining=" << space.dist(body.position, inside)
                  << " local=" << space.dot(relative, frame.east) << ',' << space.dot(relative, frame.up) << ','
                  << space.dot(relative, frame.north) << " moving=" << body.moving
                  << " failed=" << body.path_failed << " route=" << body.route.size() << '\n';
    }
    require(space.dist(world.inspect(actor)->position, inside) <= .36, "AI body walks through the house door");
    require(std::any_of(catalog.visuals.at(home->base).parts.begin(), catalog.visuals.at(home->base).parts.end(),
                        [](const PartRecipe &p) { return p.opacity < .5f; }),
            "house has authored translucent glazing");
}

std::size_t foundations(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const World world(catalog, terrain, false);
    std::size_t checked = 0, houses = 0;
    const auto audit = [&](const WorldObject &object) {
        constexpr std::array<std::string_view, 6> floor_recipes = {
            "core:castle", "core:watchtower", "core:wayhouse", "core:frontier_hall", "core:caravan_lodge", "core:house"};
        const bool floor = std::find(floor_recipes.begin(), floor_recipes.end(), object.base) != floor_recipes.end();
        const bool portal = object.base == "core:crypt_mausoleum_portal";
        if (!floor && !portal)
            return;
        houses += object.base == "core:house";
        const auto &parts = catalog.visuals.at(object.base).parts;
        unsigned found = 0;
        for (const auto &part : parts) {
            const double half = part.size[1] * .5;
            const double top = part.center[1] + half, bottom = part.center[1] - half;
            if (part.primitive != Primitive::Box || !part.solid ||
                (floor ? !part.walkable || top > .16 : bottom >= -.05))
                continue;
            require(bottom < -.4, "load-bearing foundation has a buried foot");
            ++found;
            ++checked;
            const auto sample = [&](double x, double y, double z) {
                return space.offset(object.position, x * object.scale, y * object.scale, z * object.scale, object.yaw);
            };
            for (double x : {-1., -.5, 0., .5, 1.})
                for (double z : {-1., -.5, 0., .5, 1.}) {
                    const auto foot = sample(part.center[0] + x * part.size[0] * .5, bottom,
                                             part.center[2] + z * part.size[2] * .5);
                    if (!terrain.solid_at(foot, -.10))
                        std::cerr << terrain.recipe().id << ' ' << object.name << " at L=" << space.radius()
                                  << " leaves footing above ground at [" << x << ',' << z << "]\n";
                    require(terrain.solid_at(foot, -.10), "foundation footprint reaches into the actual terrain volume");
                }
            if (floor)
                require(world.supported(sample(part.center[0], top, part.center[2]), .58),
                        "deepening the underside preserves exact walkable floor support");
        }
        require(found >= (portal ? 2U : 1U), "building exposes its buried structural parts");
    };
    for (const auto &keep : world.fortresses())
        audit(keep.body);
    for (const auto &object : world.objects())
        audit(object);
    require(houses > 0, "each battlefield has grounded village houses");
    return checked;
}
void compact_buildings(const Catalog &catalog, MapRecipe recipe, double radius) {
    recipe.geometry = h3::Geometry::Spherical;
    recipe.curvature_radius = radius;
    recipe.closed_ground = true;
    const Terrain terrain(recipe, 8147, 48, 33);
    const auto &h = terrain.space();
    const World world(catalog, terrain, false);
    const auto local = [&](const WorldObject &object, double x, double y, double z) {
        return h.offset(object.position, x * object.scale, y * object.scale, z * object.scale, object.yaw);
    };
    for (const auto &keep : world.fortresses()) {
        require(keep.body.scale == recipe.keep_scale, "the keep uses its full authored scale on the compact globe");
        const auto threshold = local(keep.body, 0, 0, 8.95);
        if (!world.position_clear(threshold, .58))
            std::cerr << recipe.id << " L=" << radius << " blocked " << keep.body.name << " gate\n";
        require(world.position_clear(threshold, .58), "every full-size keep gate admits a player capsule");
        require(h.dist(local(keep.body, -2.6, 0, 9), local(keep.body, 2.6, 0, 9)) > .90 * 5.2 * recipe.keep_scale,
                "native curvature leaves the authored keep gateway close to its physical width");
    }
    for (const auto &building : recipe.buildings) {
        const auto site = std::ranges::find(world.objects(), building.visual, &WorldObject::base);
        require(site != world.objects().end() && site->scale == 1, "each neutral landmark keeps its full authored scale");
    }
    for (const auto &object : world.objects()) {
        if (object.base != "core:house" && object.base != "core:watchtower" && object.base != "core:wayhouse" &&
            object.base != "core:frontier_hall" && object.base != "core:caravan_lodge" && object.base != "core:bridge")
            continue;
        require(object.scale == (object.name == "Antipode beacon" ? 1.35 : 1),
                "repeated buildings and bridge decks retain their physical dimensions");
    }
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root(argv[1]);
        const auto catalog = load_catalog(root / "assets", root / "user");
        auto recipe = catalog.maps.front();
        recipe.geometry = h3::Geometry::Spherical;
        recipe.curvature_radius = 80;
        recipe.closed_ground = true;
        const Terrain terrain(recipe, 8147, 48, 41);
        routes(catalog, terrain);
        held_player_heading(catalog, terrain);
        acquire_across_seams(catalog, terrain);
        bases(catalog, terrain);
        house(catalog, terrain);
        std::size_t buried = foundations(catalog, terrain);
        std::size_t flat_buried = 0;
        for (std::size_t map = 0; map < catalog.maps.size(); ++map) {
            auto layout = catalog.maps[map];
            layout.geometry = h3::Geometry::Hyperbolic;
            layout.closed_ground = false;
            buried += foundations(catalog, Terrain(layout, 8147, 30, 41));
            layout.geometry = h3::Geometry::Flat;
            const Terrain disk(layout, 8147, 0, 41);
            require(disk.space().curvature() == 0 &&
                        std::abs(disk.ground_area() - layout.area_scale * std::numbers::pi * layout.radius * layout.radius) < 1e-6,
                    "flat sandbox layout uses the exact Euclidean disk area");
            flat_buried += foundations(catalog, disk);
            if (map == 0)
                house(catalog, disk);
            if (map == 0)
                continue;
            layout.geometry = h3::Geometry::Spherical;
            layout.curvature_radius = 80;
            layout.closed_ground = true;
            buried += foundations(catalog, Terrain(layout, 8147, 48, 41));
        }
        std::cout << "Checked " << buried << " curved and " << flat_buried << " flat foundation parts across the sandbox maps\n";
        for (const auto &layout : catalog.maps)
            for (double small_radius : {20., 40.})
                compact_buildings(catalog, layout, small_radius);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL closed world: " << error.what() << '\n';
        return 1;
    }
}
