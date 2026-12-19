#include "content/catalog.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}

void ashen_keep_rebuild(World &world) {
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    const auto &terrain = world.terrain();
    const auto &h = terrain.space();
    const auto &factions = world.catalog().factions;
    const auto red = std::find_if(factions.begin(), factions.end(), [](const auto &faction) {
        return faction.id == "core:ashen";
    });
    require(red != factions.end(), "Hollow Moor has the Ashen Court keep");
    const auto &keep = world.fortresses()[static_cast<std::size_t>(red - factions.begin())];
    const auto local = [&](double x, double y, double z) {
        const double scale = keep.body.scale;
        return h.offset(keep.position, x * scale, y * scale, z * scale, keep.yaw);
    };
    const auto wall = local(-6, 0, 9);
    const auto outside = local(-6, 1.2, 11.2), inside = local(-6, 1.2, 7);
    const auto breach = local(-9, 0, -.25);
    const auto cellar = local(.65, -3.66, -6.05);
    const auto upper = local(0, 3.6, -3.7);
    const auto gate = local(0, 0, 8.6);
    const auto rubble_top = local(-9, .34, -1.66);
    constexpr double radius = .58;
    const auto wall_blocks = [&] {
        return !world.position_clear(wall, radius) && !world.visible_at(outside, inside) &&
               world.camera_clearance(outside, inside) < h.dist(outside, inside) - .5;
    };
    require(wall_blocks() && !world.position_clear(breach, radius) && world.position_clear(gate, radius) &&
                world.supported(upper, radius) && world.supported(cellar, radius),
            "intact keep has walls, an open gate, upper floor and supported cellar");
    const auto battlement = local(-8.84, 5.6, 4.2);
    const auto actor = world.spawn("core:swordsman", 0, battlement);
    require(actor && world.teleport(actor, battlement) && world.possess(actor),
            "infantry starts on the intact battlement above the surviving wall");

    require(world.damage_fortress(keep.handle, keep.health(), 0) && keep.ruined && keep.health() == 0,
            "hostile native damage ruins the Ashen Court keep");
    const double rebuild_at = keep.rebuild_at;
    require(keep.ruin_prop && !world.set_prop_enabled(world.objects()[*keep.ruin_prop].handle, false),
            "the keep lifecycle owns its ruin geometry");
    require(wall_blocks() && world.position_clear(breach, radius) && world.position_clear(gate, radius) &&
                !world.supported(upper, radius) && world.supported(cellar, radius),
            "ruin retains native wall cover and cellar support and opens a real breach");
    const auto footing = world.authored_footing(rubble_top);
    require(footing && footing->material == AcousticMaterial::Rubble && world.supported(rubble_top, radius),
            "a loose masonry block supplies its own native support");

    for (int tick = 0; tick < 90; ++tick)
        world.step();
    const auto *landed = world.inspect(actor);
    require(landed && !landed->airborne && world.supported(landed->position, radius) &&
                h.height(landed->position) - terrain.height(landed->position) > 1,
            "the falling actor lands on the surviving masonry below the battlement");
    require(world.teleport(actor, breach), "infantry can occupy the ruined wall's breach");
    while (world.time() < rebuild_at)
        world.step();
    require(keep.ruined && world.stats().rebuilds == 0 && wall_blocks() && world.inspect(actor) &&
                h.dist(world.inspect(actor)->position, breach) < .02,
            "the keep stays solid as a ruin past the timer while an actor would intersect the rebuilt wall");
    require(world.teleport(actor, terrain.surface(h3::origin())), "infantry clears the rebuild footprint");
    for (int tick = 0; tick < 31 && keep.ruined; ++tick)
        world.step();
    const auto rebuilt = world.object(keep.handle);
    require(rebuilt && rebuilt->health == keep.max_health() && !keep.ruined && world.stats().rebuilds == 1 &&
                wall_blocks() && !world.position_clear(breach, radius) && world.position_clear(gate, radius) &&
                world.supported(upper, radius) && world.supported(cellar, radius) &&
                !world.supported(rubble_top, radius),
            "rebuild restores the same keep, its full walls and floors and removes the temporary rubble");
}

void crossing(const Catalog &catalog, const Terrain &terrain, int direction) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = false;
    world->combat = false;
    world->reinforce_rate = 0;
    const auto &space = terrain.space();
    const auto beginning = terrain.surface(space.from_fermi(0, -direction * 21.));
    const auto goal = terrain.surface(space.from_fermi(0, direction * 21.));
    require(world->position_clear(beginning, .58) && world->position_clear(goal, .58),
            "both sloped crypt approaches admit a real infantry capsule");
    const auto body = world->spawn("core:swordsman", 0, beginning);
    require(body && world->teleport(body, beginning) && world->possess(body),
            "infantry starts on the actual supported entrance");
    require(world->move_to(body, goal), "native navigation admits a route between crypt entrances");
    unsigned underground_ticks = 0;
    for (int tick = 0; tick < 700 && space.dist(world->inspect(body)->position, goal) > .32; ++tick) {
        world->step();
        const auto *actor = world->inspect(body);
        require(actor && !actor->airborne, "crypt traversal stays on native support without teleporting");
        underground_ticks += terrain.underground(space.offset(actor->position, 0, 1.5, 0));
    }
    if (space.dist(world->inspect(body)->position, goal) >= .32) {
        const auto p = world->inspect(body)->position;
        std::cerr << "stalled at Fermi " << space.radius() * std::asinh(space.ground(p).x) << ','
                  << space.radius() * std::atanh(space.ground(p).z / space.ground(p).t)
                  << " height " << space.height(p) << '\n';
    }
    require(space.dist(world->inspect(body)->position, goal) < .32,
            "infantry physically walks through and reaches the opposite entrance");
    require(underground_ticks > 15, "the admitted route actually goes beneath the crypt roof");
}
void ai_uses_passage(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->reinforce_rate = 0;
    const auto &space = terrain.space();
    const auto ramp = std::find_if(world->objects().begin(), world->objects().end(), [&](const auto &object) {
        const auto p = space.fermi(object.position);
        return object.base == "core:crypt_ramp" && std::abs(p[0]) < 1 && p[1] < 0;
    });
    require(ramp != world->objects().end(), "the AI fixture finds the native entry ramp");
    const auto outside = space.offset(ramp->position, 0, 6. / 13., 2, ramp->yaw);
    const auto inside = terrain.crypt_floor();
    const auto seeker = world->spawn("core:swordsman", 0, outside);
    const auto target = world->spawn("core:swordsman", 1, inside);
    require(seeker && target && world->set_ai(target, false) && world->set_god(target, true),
            "AI passage fixture has an autonomous seeker and a stationary opponent");
    require(world->set_relation(0, 1, -1), "the native tactical relation permits pursuit");
    require(world->visible_at(space.offset(outside, 0, 1.5, 0), space.offset(inside, 0, 1.5, 0)),
            "the AI fixture presents a visible opponent through the doorway");
    bool entered = false;
    for (int tick = 0; tick < 450 && !entered; ++tick) {
        world->step();
        const auto *actor = world->inspect(seeker);
        require(actor, "the unpossessed infantry remains alive during autonomous pursuit");
        entered = terrain.underground(space.offset(actor->position, 0, 1.5, 0));
    }
    require(entered, "unpossessed AI independently routes beneath the roof toward a valid objective");
}
void overground_crossing(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    const auto &h = terrain.space();
    const auto from = terrain.surface(h.from_fermi(-7, 0));
    const auto to = terrain.surface(h.from_fermi(7, 0));
    const auto actor = world->spawn("core:swordsman", 0, from);
    require(actor && world->teleport(actor, from) && world->possess(actor) && world->move_to(actor, to),
            "surface route across the intact roof admits a native actor");
    unsigned roof_ticks = 0;
    for (int tick = 0; tick < 300 && h.dist(world->inspect(actor)->position, to) > .32; ++tick) {
        world->step();
        const auto p = world->inspect(actor)->position;
        if (std::abs(h.fermi(p)[0]) < 1.0) {
            ++roof_ticks;
            require(std::abs(h.height(p) - terrain.height(p)) < .05,
                    "the upper actor remains on real terrain above the chamber");
        }
    }
    require(h.dist(world->inspect(actor)->position, to) < .32 && roof_ticks > 0,
            "an actor walks across the same ground projection above the passage");
}
void underground_physics(const Catalog &catalog, const Terrain &terrain) {
    const auto &h = terrain.space();
    const auto floor = terrain.crypt_floor();
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    const auto left_eye = h.offset(floor, 0, 1.5, -4);
    const auto right_eye = h.offset(floor, 0, 1.5, 4);
    require(world->visible_at(left_eye, right_eye) && world->camera_clearance(left_eye, right_eye) > 7,
            "native visibility and camera rays travel through the carved air volume");
    require(!world->visible_at(left_eye, h.offset(terrain.surface(h3::origin()), 0, 1.5, 0)),
            "earth between the cave and upper surface still blocks line of sight");
    const auto jumper = world->spawn("core:swordsman", 0, floor);
    require(jumper && world->possess(jumper) && world->jump(jumper),
            "a supported character can start the native jump below the surface");
    bool airborne = false, landed = false;
    double maximum = h.height(floor);
    for (int tick = 0; tick < 180; ++tick) {
        world->step();
        const auto *actor = world->inspect(jumper);
        require(actor, "the cave jump keeps the actor alive");
        maximum = std::max(maximum, h.height(actor->position));
        airborne |= actor->airborne;
        if (airborne && !actor->airborne) {
            landed = true;
            break;
        }
    }
    require(airborne && landed && maximum - h.height(floor) < 1.0 &&
                h.dist(world->inspect(jumper)->position, floor) < .08,
            "the low ceiling stops a jump and the actor lands back on the lower floor");
}
void underground_projectile(const Catalog &catalog, const Terrain &terrain) {
    const auto &h = terrain.space();
    const auto floor = terrain.crypt_floor();
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = false;
    world->reinforce_rate = 0;
    const auto shooter = world->spawn("core:archer", 0, h.offset(floor, 0, 0, -4));
    const auto target = world->spawn("core:arcanist", 1, h.offset(floor, 0, 0, 4));
    require(shooter && target && world->set_relation(0, 1, -1),
            "underground projectile fixture starts two actual opposing actors");
    for (int tick = 0; tick < 20; ++tick)
        world->step();
    const double before = world->inspect(target)->values.health();
    require(world->use_primary(shooter, target), "native archer can fire down the lower corridor");
    for (int tick = 0; tick < 150 && world->inspect(target)->values.health() == before; ++tick)
        world->step();
    require(world->inspect(target) && world->inspect(target)->values.health() < before,
            "a real projectile travels through the cave air and damages its target");
}
void underground_blades(const Catalog &catalog, const Terrain &terrain) {
    const auto &h = terrain.space();
    const auto floor = terrain.crypt_floor();
    const auto start = h.offset(floor, 0, 0, -4);
    const auto end = h.offset(floor, 0, 0, -1.7);
    for (bool thrust : {false, true}) {
        auto world = std::make_unique<World>(catalog, terrain, false);
        world->ai = false;
        world->reinforce_rate = 0;
        const auto sword = world->spawn("core:swordsman", 0, start);
        const auto target = world->spawn("core:archer", 1, end);
        require(sword && target && world->teleport(sword, start) && world->teleport(target, end) &&
                    world->possess(sword) && world->set_relation(0, 1, -1),
                "crypt duel admits two infantry on the real lower floor");
        PlayerIntent aim;
        aim.facing = true;
        world->player_intent(aim);
        for (int tick = 0; tick < 20; ++tick)
            world->step();
        require(terrain.underground(h.offset(world->inspect(sword)->position, 0, 1.5, 0)) &&
                    terrain.underground(h.offset(world->inspect(target)->position, 0, 1.5, 0)),
                "both duelists remain beneath the crypt roof before the attack");
        const double health = world->inspect(target)->values.health();
        auto swing = aim;
        swing.primary = true;
        swing.sprint = thrust;
        swing.north = thrust ? 1 : 0;
        world->player_intent(swing);
        world->step();
        world->player_intent(aim);
        bool scrape = false;
        for (int tick = 0; tick < 14; ++tick) {
            world->step();
            scrape |= std::any_of(world->events().begin(), world->events().end(),
                                  [](const BattleEvent &event) { return event.kind == Feedback::Scrape; });
        }
        const auto *actor = world->inspect(sword);
        const double after = world->inspect(target)->values.health();
        const bool resolved = thrust ? world->stats().thrusts == 1 && after < health && !scrape
                                    : after == health && scrape;
        if (!resolved) {
            const auto a = h.fermi(actor->position), b = h.fermi(world->inspect(target)->position);
            std::cerr << "crypt thrust=" << thrust << " admitted=" << world->stats().thrusts
                      << " scrape=" << scrape << " contact=" << static_cast<int>(actor->weapon.contact)
                      << " moved=" << h.dist(start, actor->position) << " health=" << after
                      << " sword=" << a[0] << ',' << a[1] << ',' << a[2]
                      << " target=" << b[0] << ',' << b[1] << ',' << b[2] << '\n';
        }
        require(resolved, "a wide slash catches the crypt wall while the narrow step-in thrust reaches the same target");
    }
}
void branch_route(const Catalog &catalog, const Terrain &terrain, int side) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    const auto &h = terrain.space();
    const auto floor = terrain.crypt_floor();
    const auto actor = world->spawn("core:swordsman", 0, floor);
    require(actor && world->possess(actor), "branch route starts a real body in the central chamber");
    auto travel = [&](h3::Vec destination, const char *label) {
        if (!world->move_to(actor, destination)) {
            std::cerr << "branch order failed: " << label << '\n';
            throw std::runtime_error("branch destination has no native route");
        }
        for (int tick = 0; tick < 500 && h.dist(world->inspect(actor)->position, destination) > .32; ++tick) {
            world->step();
            require(!world->inspect(actor)->airborne, "branch movement stays on a real native support");
        }
        if (h.dist(world->inspect(actor)->position, destination) >= .32) {
            const auto p = h.fermi(world->inspect(actor)->position);
            std::cerr << "branch stalled " << label << " at " << p[0] << ',' << p[1] << ',' << p[2] << '\n';
            throw std::runtime_error("branch route failed to execute");
        }
    };
    travel(h.offset(floor, 0, 0, side * 3.6), "junction");
    const auto branch = std::find_if(world->objects().begin(), world->objects().end(), [&](const auto &object) {
        return object.base == "core:crypt_branch" && object.position.z * side > 0;
    });
    require(branch != world->objects().end(), "each branch has a continuous physical shell");
    for (double z : {-12., -5., 0., 5., 12., 14.}) {
        const auto middle = h.offset(branch->position, 0, 0, z, branch->yaw);
        require(world->position_clear(middle, .58, actor) && !world->position_clear(middle, 1.2, actor),
                "a branch admits infantry while its native walls and ceiling exclude siege");
        require(world->position_clear(terrain.surface(middle), .58, actor),
                "walkable upper terrain remains clear over the entire branch");
        travel(middle, "branch floor");
        require(terrain.underground(h.offset(world->inspect(actor)->position, 0, 1.5, 0)),
                "the branch route remains inside a roofed underground volume");
    }
    travel(terrain.crypt_remote_floor(), "distant chamber");
    const auto remote_eye = h.offset(terrain.crypt_remote_floor(), 0, 1.5, 0);
    const auto upper_eye = h.offset(terrain.surface(terrain.crypt_remote_floor()), 0, 1.5, 0);
    require(terrain.underground(remote_eye) && !world->visible_at(remote_eye, upper_eye),
            "distant chamber has separate air and an opaque surface overhead");
    travel(terrain.surface(h.point(46.8, 0)), "distant surface exit");
}
void ai_branch_pursuit(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->reinforce_rate = 0;
    const auto &h = terrain.space();
    const auto branch = std::find_if(world->objects().begin(), world->objects().end(), [&](const auto &object) {
        return object.base == "core:crypt_branch" && object.position.z > 0;
    });
    require(branch != world->objects().end(), "AI pursuit finds the positive-side branch");
    const auto beginning = h.offset(branch->position, 0, 0, -13, branch->yaw);
    const auto finish = h.offset(branch->position, 0, 0, 12, branch->yaw);
    const auto seeker = world->spawn("core:swordsman", 0, beginning);
    const auto target = world->spawn("core:swordsman", 1, finish);
    require(seeker && target && world->set_ai(target, false) && world->set_god(target, true) &&
                world->set_relation(0, 1, -1),
            "branch AI has a real stationary hostile and retains autonomous control");
    require(world->visible_at(h.offset(beginning, 0, 1.5, 0), h.offset(finish, 0, 1.5, 0)),
            "branch pursuit gives AI a genuinely visible enemy");
    bool advanced = false;
    for (int tick = 0; tick < 450 && !advanced; ++tick) {
        world->step();
        const auto *actor = world->inspect(seeker);
        require(actor && !actor->airborne, "autonomous branch traversal remains on native support");
        advanced = h.dist(beginning, actor->position) > 8 &&
                   terrain.underground(h.offset(actor->position, 0, 1.5, 0));
    }
    require(advanced, "unpossessed AI autonomously advances along an underground branch");
}

void masonry_and_lights(const World &world) {
    const auto &h = world.terrain().space();
    const auto local = [&](const WorldObject &object, double x, double y, double z) {
        return h.offset(object.position, x * object.scale, y * object.scale, z * object.scale, object.yaw);
    };
    const auto solid = [&](const WorldObject &object, double x, double y, double z) {
        return object_overlap(object, h, local(object, x, y, z), .002, 0);
    };
    const auto &keep = world.fortresses().front().body;
    for (double z : {.32, 1.46, 3.47, 5.15, 6.86})
        require(solid(keep, 8.42, .045, z), "side stair masonry reaches the wall");
    for (double x = -4.6; x <= 4.6; x += .1) {
        require(world.supported(local(keep, x, 3.6, -5.93), .02), "rear gallery paving underlaps the rear wall");
        require(world.supported(local(keep, x, 5.6, -6.44), .02), "rear wall walk meets the great hall masonry");
    }
    for (double z = -5.84; z <= -2.35; z += .1)
        for (double x : {-4.71, 4.71})
            require(world.supported(local(keep, x, 3.6, z), .02), "hall paving reaches both side walls");
    for (double z = -5.3; z <= 5.3; z += .15)
        for (double x : {-8.78, 8.78}) {
            require(world.supported(local(keep, x, 5.6, z), .02), "wall walk has continuous paving on both sides");
            require(solid(keep, std::copysign(9.49, x), 5.95, z), "outer parapet follows the wall walk");
        }

    struct FloorJoint { const char *model; double x, y, z; };
    constexpr FloorJoint floor_joints[]{
        {"core:frontier_hall", 7.99, 3.15, -8.1},
        {"core:caravan_lodge", -7.99, 3.15, -8.1},
        {"core:hearth_inn", -6.85, 3.76, -7.76},
        {"core:watchtower", 4.73, 3.60, -.4},
        {"core:wayhouse", 0, 3.60, -3.74},
    };
    for (const auto &[model, x, y, z] : floor_joints) {
        const auto object = std::ranges::find(world.objects(), model, &WorldObject::base);
        require(object != world.objects().end(), "Hollow Moor contains the building under audit");
        if (!world.supported(local(*object, x, y, z), .02)) {
            std::cerr << model << " floor seam at " << x << ',' << y << ',' << z << '\n';
            throw std::runtime_error("upper floor is open beside its wall or landing");
        }
        ++assertions;
    }

    unsigned lights = 0;
    for (const auto &object : world.objects()) {
        if (object.base == "core:crypt_branch")
            for (double z = -13.4; z <= 13.4; z += .1) {
                require(world.supported(local(object, 0, 0, z), .58), "branch floor support runs through the old joints");
                for (double x : {-1.24, 1.24}) {
                    require(solid(object, x, .06, z), "side masonry joins the floor");
                    require(solid(object, x, 2.31, z), "side masonry joins the ceiling");
                }
                require(solid(object, 0, 2.31, z), "branch ceiling spans every old module seam");
            }
        if (object.base != "core:crypt_branch" && object.base != "core:barrow_crypt" && object.base != "core:remote_crypt")
            continue;
        const auto &recipe = world.catalog().visuals.at(object.base);
        for (const auto &light : recipe.lights) {
            const auto [x, y, z] = light.center;
            require(solid(object, std::copysign(1.17, x), y - .36, z), "each crypt fixture is backed by real masonry");
            const auto cup = std::ranges::find_if(recipe.parts, [&](const auto &part) {
                return part.primitive == Primitive::Box && std::abs(part.center[0] - x) < .03 &&
                       std::abs(part.center[2] - z) < .03 && std::abs(part.center[1] - 1.71) < .03;
            });
            require(cup != recipe.parts.end(), "each crypt flame has a cup in the same local frame");
            ++lights;
        }
    }
    require(lights == 15, "the barrow, both tunnels and mausoleum retain their fixtures");
}

void compact_crypt(const Catalog &catalog, MapRecipe recipe) {
    recipe.geometry = h3::Geometry::Spherical;
    recipe.closed_ground = true;
    for (double radius : {20., 28., 36.}) {
        recipe.curvature_radius = radius;
        const Terrain terrain(recipe, 8147, 48, 41);
        const auto &h = terrain.space();
        World world(catalog, terrain, false);
        world.ai = world.combat = false;
        world.reinforce_rate = 0;
        const auto clear = [&](h3::Vec position, const char *room) {
            if (!world.position_clear(position, .58)) {
                const auto f = h.fermi(position);
                std::cerr << "L=" << radius << ' ' << room << " at " << f[0] << ',' << f[1] << ',' << f[2] << '\n';
                throw std::runtime_error("compact globe has an obstructed or unsupported crypt route");
            }
            ++assertions;
        };
        for (const auto &room : terrain.crypt_passages()) {
            if (room.room == CryptRoom::Ramp) {
                for (double z = .26; z <= 13; z += .25)
                    clear(h.offset(room.position, 0, 3 * z / 13, z, room.yaw), "ramp");
                clear(terrain.surface(h.offset(room.position, 0, 0, 15., room.yaw)), "approach");
            } else {
                const double half = room.room == CryptRoom::Branch ? 14.5 : room.room == CryptRoom::Barrow ? 5.7 : 4.1;
                for (double z = -half; z <= half; z += .25)
                    clear(h.offset(room.position, 0, 0, z, room.yaw), "covered floor");
            }
        }
        if (radius == 20) {
            const auto start = terrain.crypt_floor();
            const auto goal = terrain.surface(h.point(46.7, 0));
            const auto body = world.spawn("core:swordsman", 0, start);
            require(body && world.teleport(body, start) && world.possess(body) && world.move_to(body, goal),
                    "the smallest globe admits a native route from the barrow to the mausoleum exit");
            for (int tick = 0; tick < 650 && h.dist(world.inspect(body)->position, goal) > .35; ++tick) {
                world.step();
                require(!world.inspect(body)->airborne, "every transition on the compact route keeps its footing");
            }
            require(h.dist(world.inspect(body)->position, goal) < .35, "infantry reaches the distant exit on the 20 m sphere");
        }
    }
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2 && argc != 3)
            throw std::runtime_error("Expected project root and optional curvature radius");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        const auto found = std::find_if(catalog.maps.begin(), catalog.maps.end(),
                                        [](const auto &map) { return map.id == "core:hollow_moor"; });
        require(found != catalog.maps.end(), "the spooky map is published in the native content pack");
        require(found->crypt && found->rolling_hills && found->fog_density > 0 &&
                    found->ambient_light < 1 && found->underground_light < found->ambient_light,
                "map atmosphere and crypt use validated recipe fields");
        const double curvature = argc == 3 ? std::stod(argv[2]) : 48.;
        const Terrain terrain(*found, 8147, curvature);
        const auto &space = terrain.space();
        for (int i = 0; i < static_cast<int>(default_faction_count); ++i) {
            require(std::abs(space.dist(h3::origin(), terrain.keep_base(i)) -
                             terrain.playable_radius() * found->keep_ring_fraction) < 1e-6,
                    "keep pads use the expanded map's authored ring");
            require(terrain.component(terrain.homes()[i]) == terrain.component(terrain.homes()[0]),
                    "all keep approaches remain on the same terrain component");
        }
        auto world = std::make_unique<World>(catalog, terrain, false);
        const auto center = terrain.crypt_floor();
        const auto upper = terrain.surface(h3::origin());
        require(space.height(upper) - space.height(center) > 2.9 && terrain.legal(upper),
                "intact terrain and a distinct lower floor share the chamber projection");
        require(terrain.underground(space.offset(center, 0, 1.5, 0)), "the passage is classified below its roof");
        require(!terrain.underground(space.offset(upper, 0, 1.5, 0)), "the roof exterior remains outdoors");
        require(!terrain.solid_at(space.offset(center, 0, 1.5, 0)) &&
                    terrain.solid_at(space.lift(h3::origin(), 3.6)) &&
                    !terrain.solid_at(space.offset(upper, 0, .2, 0)),
                "air, roof earth and outdoor air have distinct native volume verdicts");
        require(terrain.ground_hole(space.from_fermi(0, 12)) &&
                    terrain.ground_hole(space.from_fermi(0, -12)) &&
                    terrain.ground_hole(space.from_fermi(37, 0)) &&
                    !terrain.ground_hole(h3::origin()),
                "the two original entrances and distant exit remove the original terrain surface");
        unsigned hole_triangles = 0;
        for (const auto &triangle : terrain.triangles()) {
            const auto a = space.fermi(terrain.nodes()[triangle.nodes[0]].base);
            const auto b = space.fermi(terrain.nodes()[triangle.nodes[1]].base);
            const auto c = space.fermi(terrain.nodes()[triangle.nodes[2]].base);
            hole_triangles += terrain.ground_hole(space.from_fermi((a[0] + b[0] + c[0]) / 3,
                                                                  (a[1] + b[1] + c[1]) / 3));
        }
        require(hole_triangles == 0, "the rendered terrain mesh has real holes at both entrances");
        require(world->position_clear(center, .58), "a person fits through the physical passage");
        require(world->position_clear(upper, .58), "a person can stand on the intact surface overhead");
        require(!world->position_clear(center, 1.2), "a catapult cannot fit through the physical passage");
        for (const auto &fort : world->fortresses())
            require(space.dist(space.ground(fort.position), terrain.keep_base(fort.faction)) < 1e-6,
                    "castle and terrain pad share the same native base");
        require(std::count_if(world->objects().begin(), world->objects().end(),
                              [](const auto &o) { return o.base == "core:barrow_crypt"; }) == 1,
                "the map owns one solid, two-ended barrow");
        require(std::count_if(world->objects().begin(), world->objects().end(),
                              [](const auto &o) { return o.base == "core:spooky_grave" ||
                                                         o.base == "core:spooky_grave_cross"; }) >= 20,
                "cemeteries contain authored groups of gravestones");
        masonry_and_lights(*world);
        ashen_keep_rebuild(*world);
        crossing(catalog, terrain, 1);
        crossing(catalog, terrain, -1);
        overground_crossing(catalog, terrain);
        ai_uses_passage(catalog, terrain);
        underground_physics(catalog, terrain);
        underground_projectile(catalog, terrain);
        underground_blades(catalog, terrain);
        branch_route(catalog, terrain, -1);
        branch_route(catalog, terrain, 1);
        ai_branch_pursuit(catalog, terrain);
        compact_crypt(catalog, *found);
        std::cout << "PASS spooky map (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL spooky map: " << e.what() << '\n';
        return 1;
    }
}
