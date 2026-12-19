#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
using namespace curved;
using Point = std::array<double, 3>;

void require(bool result, const std::string &message) {
    if (!result)
        throw std::runtime_error(message);
}

h3::Vec local(const h3::Space &space, const WorldObject &object, const Point &p) {
    return space.offset(object.position, p[0] * object.scale, p[1] * object.scale, p[2] * object.scale, object.yaw);
}

void traverse(World &world, const WorldObject &object, Handle actor, h3::Vec destination, const char *leg) {
    const auto &space = world.terrain().space();
    for (int step = 0; step < 430; ++step) {
        const auto *body = world.inspect(actor);
        require(body != nullptr, std::string(leg) + " lost the actor");
        const auto p = body->position;
        if (space.dist(p, destination) < .16) {
            require(!body->airborne && world.supported(p, .58), std::string(leg) + " reached unsupported feet");
            world.player_intent({});
            return;
        }
        const auto frame = space.frame(p);
        const auto direction = space.log(p, destination);
        const double x = space.dot(direction, frame.east), z = space.dot(direction, frame.north);
        const double length = std::hypot(x, z);
        if (length < 1e-7)
            break;
        const double metres = body->values.effective(Value::MoveSpeed) * limits::step;
        world.player_intent({x / length, z / length, false, false, {}});
        world.step();
        if (const auto *next = world.inspect(actor); next && space.dist(p, next->position) > metres + .012) {
            const auto f = space.frame(object.position, object.yaw);
            const auto at = [&](h3::Vec point) {
                const auto v = space.log(object.position, point);
                return std::array{space.dot(v, f.east), space.dot(v, f.up), space.dot(v, f.north)};
            };
            const auto from = at(p), to = at(next->position);
            std::cerr << leg << " step " << step << " moved " << space.dist(p, next->position) << " vs " << metres
                      << " from " << from[0] << "," << from[1] << "," << from[2]
                      << " to " << to[0] << "," << to[1] << "," << to[2] << " airborne "
                      << next->airborne << " vertical " << next->vertical_speed << " contact " << next->contact_support << '\n';
        }
        require(world.inspect(actor) && space.dist(p, world.inspect(actor)->position) <= metres + .012,
                std::string(leg) + " exceeded the native walking budget");
    }
    const auto p = world.inspect(actor)->position;
    const auto frame = space.frame(object.position, object.yaw);
    const auto v = space.log(object.position, p);
    std::cerr << object.base << ' ' << leg << " stopped at local (" << space.dot(v, frame.east) / object.scale
              << ", " << space.dot(v, frame.up) / object.scale << ", "
              << space.dot(v, frame.north) / object.scale << ") distance " << space.dist(p, destination) << '\n';
    throw std::runtime_error(std::string(leg) + " did not reach the destination");
}

void cavity(const Terrain &terrain, const WorldObject &object, const Point &entry, const Point &room,
            const Point &outside) {
    const auto &space = terrain.space();
    const auto shaft = local(space, object, entry);
    const auto inner = local(space, object, room);
    require(terrain.ground_hole(shaft) && !terrain.legal(shaft), object.base + " grade must open at the stairs");
    require(!terrain.solid_at(inner, .08) && terrain.underground(inner), object.base + " cellar must be actual air");
    require(terrain.solid_at(local(space, object, outside), .08), object.base + " exterior earth must remain solid");
    auto underneath = room;
    underneath[1] = -4.9;
    require(terrain.solid_at(local(space, object, underneath), .08),
            object.base + " excavation needs a bounded bottom");
}

const WorldObject &building(const World &world, std::string_view base) {
    const auto &objects = world.objects();
    const auto object = std::find_if(objects.begin(), objects.end(), [&](const WorldObject &o) { return o.base == base; });
    require(object != objects.end(), std::string(base) + " is missing from the shipped map");
    return *object;
}

Handle enter(World &world, h3::Vec start, const char *label) {
    const auto actor = world.spawn("core:swordsman", 0, start);
    require(actor && world.teleport(actor, start) && world.possess(actor), label);
    return actor;
}

void leave(World &world, Handle actor) {
    world.release();
    world.kill(actor);
}

void keep(World &world) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto &object = building(world, "core:castle_cellar");
    const auto &layout = terrain.recipe();
    require(layout.keep_cellar && world.fortresses().front().body.base == layout.keep_cellar->keep_visual &&
            std::count_if(world.objects().begin(), world.objects().end(), [&](const WorldObject &o) {
                return o.base == layout.keep_cellar->cellar_visual;
            }) == default_faction_count, "each shipped keep needs a persistent cellar");
    const auto at = [&](Point p) { return local(space, object, p); };
    cavity(terrain, object, {-4.95, 0, 1}, {0, -2.31, -6.05}, {6.3, -2.31, -5.7});
    const auto start = at({-4.95, 0, 6.91});
    require(!terrain.ground_hole(at({-.5, 0, -6.1})), "covered cellar leaves the courtyard intact");
    const auto gate = terrain.surface(at({0, 0, 11.5}));
    const auto actor = enter(world, gate, "keep gate needs a clear approach");
    traverse(world, object, actor, at({0, 0, 6.91}), "keep front gate");
    traverse(world, object, actor, start, "keep cellar stair approach");
    traverse(world, object, actor, at({-4.95, -3.66, -4.47}), "keep cellar descent");
    traverse(world, object, actor, at({.65, -3.66, -6.05}), "keep storage room");
    traverse(world, object, actor, at({1.93, -3.66, -7.19}), "keep cellar equipment racks");
    traverse(world, object, actor, at({.65, -3.66, -6.05}), "keep storage aisle");
    traverse(world, object, actor, at({-4.95, -3.66, -4.47}), "keep stair foot");
    traverse(world, object, actor, start, "keep cellar return");
    traverse(world, object, actor, at({-4.95, -3.66, -4.47}), "keep descent before ruin");
    require(world.kill(world.fortresses().front().handle), "keep must be ruinable above the cellar");
    world.step();
    require(world.inspect(actor) && !world.inspect(actor)->airborne &&
                world.supported(world.inspect(actor)->position, .58),
            "ruined keep must retain cellar support");
    traverse(world, object, actor, start, "keep cellar return after ruin");
    leave(world, actor);
    std::cout << "PASS keep native excavation, cellar entry and return, and persistent foundation after ruin\n";
}

void inn(World &world) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto &object = building(world, "core:hearth_inn");
    const auto at = [&](Point p) { return local(space, object, p); };
    const auto outside = [&](Point p) { return terrain.surface(at(p)); };
    constexpr double grade = .12, lower = -3.56, upper = 3.76;
    cavity(terrain, object, {5.24, 0, 1}, {0, -2.15, -5.72}, {8.2, -2.15, -5.72});
    const auto start = outside({0, 0, 10.80});
    const auto actor = enter(world, start, "inn needs a clear front approach");
    const auto leg = [&](Point goal, const char *name) { traverse(world, object, actor, at(goal), name); };
    leg({0, grade, 5.68}, "inn common room entry");
    leg({.04, grade, -5.02}, "inn fireside");
    leg({0, grade, 5.68}, "inn foyer from the hearth");
    leg({5.24, grade, 5.57}, "inn cellar stair head");
    leg({5.24, lower, -4.55}, "inn cellar descent");
    leg({-.35, lower, -5.82}, "inn cask room");
    leg({5.24, lower, -4.55}, "inn cellar stair foot");
    leg({5.24, grade, 5.57}, "inn cellar return");
    leg({-5.155, grade, 5.30}, "inn guest stair approach");
    leg({-5.155, upper, -4.13}, "inn stair to the upper landing");
    leg({-4.53, upper, -4.13}, "inn west guest door approach");
    leg({-4.53, upper, -5.83}, "inn west guest room");
    leg({-4.53, upper, -4.13}, "inn west guest room return");
    leg({4.53, upper, -4.13}, "inn upper hallway");
    leg({4.53, upper, -5.83}, "inn east guest room");
    leg({4.53, upper, -4.13}, "inn east guest room return");
    leg({-5.155, upper, -4.13}, "inn upper landing return");
    leg({-5.155, grade, 5.30}, "inn guest stair descent");
    leg({0, grade, 5.62}, "inn foyer return");
    traverse(world, object, actor, outside({8.8, 0, 5.62}), "inn side exit");
    const auto roof_start = at({-3.212, 9.116, 4.9});
    const auto roof_finish = at({3.212, 9.116, 4.9});
    const auto above_roof = space.lift(space.ground(roof_start), space.height(roof_start) + 1.25);
    require(world.relocate_actor(actor, above_roof), "inn roof drop needs a valid start");
    for (int tick = 0; tick < 60; ++tick)
        world.step();
    require(world.inspect(actor) && !world.inspect(actor)->airborne &&
                space.dist(world.inspect(actor)->position, roof_start) < .021,
            "inn roof must catch the descending actor");
    require(object_overlap(object, space, at({-3.212, 8.996, 4.9}), .045, .09),
            "inn pitched roof must stop projectile contact");
    traverse(world, object, actor, roof_finish, "inn roof ridge crossing");
    leave(world, actor);
    std::cout << "PASS inn front door, open hearth, cellar, both upstairs rooms, side exit and standable roof\n";
}
void other_buildings(World &world) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    for (const auto id : {"core:river_forge", "core:road_shrine"}) {
        const auto &object = building(world, id);
        const bool forge = object.base == "core:river_forge";
        const auto at = [&](Point point) { return local(space, object, point); };
        const auto actor = enter(world, terrain.surface(at({0, 0, 8.6})), "building entrance approach");
        traverse(world, object, actor, at({0, forge ? .065 : .05, 1}), "building main entrance");
        if (!forge)
            traverse(world, object, actor, at({0, .05, 3.2}), "shrine side exit approach");
        const auto exit = forge ? at({0, 0, -7.1}) : at({6.5, 0, 3.2});
        traverse(world, object, actor, terrain.surface(exit), "building second exit");
        leave(world, actor);
    }
}

void stairs(World &world) {
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto &tower = building(world, "core:watchtower");
    for (double offset = -4.; offset <= 4.; offset += .15)
        for (const Point p : {Point{offset, 3.29, -4.61}, Point{offset, 3.29, 4.61},
                              Point{-4.61, 3.29, offset}, Point{4.61, 3.29, offset}})
            require(object_overlap(tower, space, local(space, tower, p), .006, .012),
                    "watchtower first floor has continuous masonry beneath its rim");
    require(!object_overlap(tower, space, local(space, tower, {-3.20, 7.48, 4.69}), .58, 1.45, true),
            "the top lookout opening must clear even decorative geometry");
    for (const double x : {-3.65, 3.65})
        require(object_body_overlap(tower, space, local(space, tower, {x, 3.60, -5.00}), .14, 1.9),
                "first watchtower landing retains its solid rear return");
    require(object_body_overlap(tower, space, local(space, tower, {-2.14, 7.2, 6.55}), .14, 1.9),
            "lookout landing retains the solid rail along the exposed edge");

    const auto &wayhouse = building(world, "core:wayhouse");
    const auto at = [&](Point point) { return local(space, wayhouse, point); };
    for (double z = -3.8; z <= 3.8; z += .15)
        require(object_overlap(wayhouse, space, at({5.88, 3.31, z}), .006, .012),
                "Wayhouse side masonry meets the loft without a strip of open air");
    require(object_overlap(wayhouse, space, at({0, 3.31, 4}), .006, .012),
            "Wayhouse lintel closes against its facade band");
    const auto climber = enter(world, at({7.50, .325, 4.35}), "Wayhouse lower stair");
    for (const Point point : {Point{7.50, 3.60, -2.80}, Point{6.97, 3.60, -2.60},
                              Point{6.06, 3.60, -2.09}, Point{6.06, 3.597, -1.70},
                              Point{4.68, 3.60, -1.70}})
        traverse(world, wayhouse, climber, at(point), "Wayhouse stairs through loft sill");
    require(object_body_overlap(wayhouse, space, at({6.10, 3.60, -4.38}), .13, 1.9),
            "Wayhouse rear rail closes at the wall");
    leave(world, climber);

    for (const auto id : {"core:frontier_hall", "core:caravan_lodge"}) {
        const auto &hall = building(world, id);
        const auto upstairs = [&](Point p) { return local(space, hall, p); };
        for (const Point p : {Point{0, 3.34, -10.8}, Point{-8.3, 3.34, -2.5}, Point{8.3, 3.34, -2.5}})
            require(object_overlap(hall, space, upstairs(p), .006, .012),
                    "waystation gallery meets masonry at the rear and side door heads");
        for (double x : {-7.82, 7.82})
            require(object_body_overlap(hall, space, upstairs({x, 3.15, -1.25}), .14, 1.9),
                    "the exposed balcony edge between stair and wall has a solid guard");
        for (const double x : {-5.95, 5.95}) {
            const auto point = [&](double dx, double y, double z) { return local(space, hall, {x + dx, y, z}); };
            for (const double side : {-1., 1.})
                require(object_body_overlap(hall, space, point(side * 1.365, 1.635, 3.6), .10, 1.9),
                        "each waystation flight needs a solid rail on each side");
            const auto actor = enter(world, point(0, .12, 8.95), "waystation stair foot");
            traverse(world, hall, actor, point(0, 3.15, -1.88), "railed waystation stair to balcony");
            leave(world, actor);
        }
    }
    std::cout << "PASS open lookout, Wayhouse sill, and four rails in each waystation\n";
}

void amenity_layout(const Catalog &catalog, World &world) {
    const auto &h = world.terrain().space();
    const auto &stations = world.amenities();
    const auto check = [&](const WorldObject &building) {
        const auto &visual = catalog.visuals.at(building.base);
        for (const auto &post : visual.outpost ? visual.outpost->posts : visual.amenities) {
            if (!usable_activity(post.activity))
                continue;
            const auto pose = local(h, building, {post.pose[0], post.pose[1], post.pose[2]});
            require(std::any_of(stations.begin(), stations.end(), [&](const auto &station) {
                return station.building == &building && post.activity == station.pose.activity &&
                       h.dist(station.pose.position, pose) < .01 &&
                       world.supported(station.approach, .57);
            }), building.base + " needs supported footing for amenity at " +
                std::to_string(post.approach[0]) + ", " + std::to_string(post.approach[1]) + ", " +
                std::to_string(post.approach[2]));
        }
    };
    for (const auto &building : world.objects())
        if (building.enabled)
            check(building);
    for (const auto &keep : world.fortresses())
        if (keep.body.enabled)
            check(keep.body);

    if (stations.empty())
        return;
    const auto player = world.spawn("core:swordsman", 0);
    require(player && world.possess(player), "possess a player for furniture interactions");
    for (const auto &station : stations) {
        const auto label = station.building->base + " activity " + std::to_string(static_cast<int>(station.pose.activity));
        require(world.teleport(player, station.approach), label + " fits a player body");
        require(world.nearby_amenity(player) == &station, label + " offers the nearby interaction");
        require(world.interact_amenity(player), label + " admits the player to its station");
        require(world.inspect(player)->activity->phase == ActivityPhase::Enter && station.occupant == player,
                "using a station reserves it and starts the entry");
        world.step();
        require(world.inspect(player)->activity && !world.inspect(player)->airborne,
                "activity leaves the player on supported feet");
        require(world.interact_amenity(player) && world.inspect(player)->activity->phase == ActivityPhase::Leave,
                "pressing use during entry starts a departure");
    }
    const auto seat = std::find_if(stations.begin(), stations.end(), [](const auto &station) {
        return station.building->base == "core:castle_cellar_upper" && station.pose.activity == PostActivity::Sit;
    });
    if (seat != stations.end()) {
        const auto beside = h.offset(seat->approach, 0, 0, .92, seat->pose.yaw);
        const auto footing = world.walking_surface(beside, seat->approach, .6);
        require(footing && world.teleport(player, *footing), "stage a player on the floor beside the seat");
        require(world.nearby_amenity(player) == &*seat, "seated interaction is available from nearby footing");
        require(world.interact_amenity(player) && world.inspect(player)->activity->phase == ActivityPhase::Approach,
                "use walks the player into a nearby seat");
        for (int tick = 0; tick < 76 && world.inspect(player)->activity &&
             world.inspect(player)->activity->phase != ActivityPhase::Active; ++tick)
            world.step();
        require(world.inspect(player)->activity && world.inspect(player)->activity->phase == ActivityPhase::Active &&
                    seat->occupant == player, "the player arrives and finishes sitting");
        require(world.interact_amenity(player), "activate again to stand up");
        require(world.inspect(player)->activity->phase == ActivityPhase::Leave && seat->occupant == player,
                "the seat is still reserved while rising");
        for (int tick = 0; tick < 25; ++tick)
            world.step();
        require(!world.inspect(player)->activity && !seat->occupant, "standing finishes and frees the seat");
        require(world.interact_amenity(player), "the player can use the seat a second time");
        world.player_intent({0, 1});
        world.step();
        require(!world.inspect(player)->activity && !seat->occupant, "movement immediately interrupts the activity");
        world.player_intent({});
    }
    world.release();
    require(world.withdraw_actor(player), "clear the player fixture");
    std::cout << "PASS " << stations.size() << " supported and usable furnishing stations\n";
}

void threatened_garrison(const Catalog &catalog) {
    auto fixture = catalog;
    auto &posts = fixture.visuals.at("core:watchtower").outpost->posts;
    std::erase_if(posts, [](const auto &post) { return post.activity != PostActivity::Sit; });
    auto recipe = catalog.maps[0];
    recipe.radius = 90;
    recipe.area_scale = 1;
    recipe.keep_ring_fraction = .58;
    recipe.keep_cellar.reset();
    recipe.buildings.clear();
    recipe.layout.reset();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    recipe.rivers = 0;
    const Terrain terrain(recipe, 8147, 48, 43);
    const auto &h = terrain.space();
    const auto at = [&](double east, double north) { return terrain.surface(h.from_fermi(east, north)); };
    const std::array props{PropPlacement{"core:watchtower", "Test lookout", at(0, 0)}};
    World world(fixture, terrain, false, 80, props);
    // This mechanical fixture exercises the legacy garrison planner, which
    // ordinary content-owned scripted actors deliberately bypass.
    world.set_actor_control_source({});
    world.reinforce_rate = 0;
    require(world.set_ai(world.spawn("core:swordsman", 0, at(-49, -18)), false) &&
            world.set_ai(world.spawn("core:swordsman", 0, at(48, -18)), false), "stage two other companies");
    const auto guard = world.spawn("core:swordsman", 0, at(-1.4, 7.2));
    require(static_cast<bool>(guard), "spawn an autonomous garrison guard");
    for (int tick = 0; tick < 2400 &&
         (!world.inspect(guard)->activity || world.inspect(guard)->activity->phase != ActivityPhase::Active); ++tick)
        world.step();
    const auto *seated = world.inspect(guard);
    if (!seated->activity)
        std::cerr << "Watchtower owner " << world.outposts().front().owner << ", guard duty " << seated->duty.post
                  << ", path failures " << world.stats().path_failures << '\n';
    require(seated->activity && seated->activity->pose.activity == PostActivity::Sit,
            "an autonomous garrison guard reaches the watchtower bench and sits");
    const auto &seat = world.amenities()[seated->activity->amenity];
    require(seat.occupant == guard, "the guard reserves the same seat the player uses");
    const auto enemy = world.spawn("core:swordsman", 1, local(h, *seat.building, {0, 0, 1.65}));
    require(enemy && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true) &&
                world.sees_actor(*seated, *world.inspect(enemy)) &&
                h.dist(seated->position, world.inspect(enemy)->position) > 3.2,
            "stage a visible threat outside melee range");
    world.step();
    const auto *alert = world.inspect(guard);
    require(!alert->activity && !seat.occupant && alert->duty.alerted_until > world.time(),
            "a sighted threat immediately frees both guard and seat");
    for (int tick = 0; tick < 16; ++tick)
        world.step();
    require(!world.inspect(guard)->activity && world.inspect(guard)->target == enemy,
            "the guard can engage the threat without waiting for a stand-up animation");
    std::cout << "PASS garrison leaves seating on sighting an enemy\n";
}

void occupation(const Catalog &catalog) {
    auto recipe = catalog.maps[0];
    recipe.radius = 90;
    recipe.area_scale = 1;
    recipe.keep_ring_fraction = .58;
    recipe.keep_cellar.reset();
    recipe.buildings.clear();
    recipe.layout.reset();
    recipe.relief = 0;
    recipe.rolling_hills = false;
    recipe.rivers = 0;
    const Terrain terrain(recipe, 8147, 48, 43);
    const auto &h = terrain.space();
    const auto at = [&](double east, double north) { return terrain.surface(h.from_fermi(east, north)); };
    const std::array props{PropPlacement{"core:watchtower", "Test lookout", at(0, 0)}};
    World world(catalog, terrain, false, 80, props);
    world.set_actor_control_source({}); // Explicit legacy outpost/duty fixture.
    world.ai = world.combat = false;
    world.reinforce_rate = 0;
    if (world.outposts().size() != 1) {
        std::cerr << "watchtower recipe=" << static_cast<bool>(catalog.visuals.at("core:watchtower").outpost)
                  << " objects=" << world.objects().size() << " sites=" << world.outposts().size() << '\n';
        for (double z : {7.3, 8., 9.}) {
            const auto p = at(0, z);
            const auto &node = terrain.nodes()[terrain.nearest(p)];
            std::cerr << z << " legal=" << terrain.legal(p) << " clear=" << world.position_clear(p, .63)
                      << " segment=" << terrain.segment_legal(p, node.point) << '\n';
        }
    }
    require(world.outposts().size() == 1, "a real watchtower registers as an outpost");
    const auto &site = world.outposts().front();
    const auto deploy = site.building->handle;
    require(!world.can_deploy(0, deploy), "an unoccupied structure cannot deploy");
    const auto spawn = [&](const char *base, int team, double east, double north) {
        auto actor = world.spawn(base, team, at(east, north));
        require(static_cast<bool>(actor), "outpost fixture spawns a clear body");
        return actor;
    };
    const auto stage_company = [&](int team) {
        require(world.set_ai(spawn("core:swordsman", team, -49, -18), false) &&
                world.set_ai(spawn("core:swordsman", team, 48, -18), false), "stage two other companies");
    };
    stage_company(0);
    const auto archer = spawn("core:archer", 0, 5.8, 5.6);
    const auto guard = spawn("core:swordsman", 0, -1.4, 7.2);
    const auto catapult = spawn("core:catapult", 0, -4.2, 5.6);
    const auto initial_height = h.height(world.inspect(archer)->position);
    world.ai = true;
    double high = initial_height;
    const auto lookout = std::find_if(site.posts.begin(), site.posts.end(), [](const auto &post) {
        return post.pose.activity == PostActivity::Lookout;
    });
    require(lookout != site.posts.end(), "the lookout has a supported destination");
    bool reached = false;
    for (int tick = 0; tick < 900 && !reached; ++tick) {
        world.step();
        const auto position = world.inspect(archer)->position;
        high = std::max(high, h.height(position));
        reached = h.dist(position, lookout->approach) < .45;
        require(world.inspect(catapult)->duty.post < 0, "siege remains on outdoor duty");
    }
    require(site.owner == 0 && site.garrison == world.inspect(archer)->squad && world.can_deploy(0, deploy),
            "infantry hold and occupy the unopposed structure");
    std::cout << "Autonomous lookout gained " << high - initial_height << " m\n";
    if (high - initial_height <= 6.5) {
        for (const auto &post : site.posts)
            std::cerr << "post kind=" << static_cast<int>(post.pose.activity) << " height="
                      << h.height(post.approach) - h.height(site.building->position) << '\n';
        const auto &actor = *world.inspect(archer);
        const auto p = h.fermi(actor.position), goal = h.fermi(actor.move_goal);
        std::cerr << "archer duty=" << actor.duty.post << " failed=" << actor.path_failed << " moving=" << actor.moving
                  << " routes=" << world.stats().route_completions << " failures=" << world.stats().path_failures
                  << " at=" << p[0] << ',' << p[1] << ',' << p[2] << " goal=" << goal[0] << ',' << goal[1] << ',' << goal[2] << '\n';
        for (const auto &failure : world.path_failure_details())
            if (failure.actor == archer.ref)
                std::cerr << failure.reason << " reached " << failure.search.reached_nodes << '/' << failure.search.graph_nodes << '\n';
    }
    require(reached && high - initial_height > 6.5 && world.stats().route_completions > 0,
            "the garrison archer routes up both watchtower stair flights");
    const auto company = site.garrison;
    require(world.kill(guard), "the garrison can take a casualty");
    world.step();
    const auto replacement = world.spawn_reinforcement("core:swordsman", 0);
    require(replacement && world.inspect(replacement)->squad == company &&
                h.dist(world.inspect(replacement)->position, site.building->position) <= site.radius,
            "a surviving garrison receives its replacements at the safe outpost");
    require(world.set_relation(0, 2, 1) && !world.can_deploy(2, deploy) &&
                world.set_relation(2, 0, 1) && world.can_deploy(2, deploy),
            "shared deployment needs reciprocal alliance");
    const auto player = world.start_player("core:cleric", 0);
    require(player && h.dist(world.inspect(player)->position, site.building->position) <= site.radius,
            "a besieged castle diverts a player to its safe outpost");
    world.end_player_session();
    stage_company(1);
    require(world.set_relation(1, 0, -1, true), "configure a hostile raid");
    const auto raider = spawn("core:swordsman", 1, 0, 55);
    const auto has_raid = [&] {
        return std::any_of(world.squads().begin(), world.squads().end(), [&](const auto &s) {
            return s.id == world.inspect(raider)->squad && s.outpost >= 0;
        });
    };
    for (int tick = 0; tick < 80 && !has_raid(); ++tick)
        world.step();
    require(has_raid(), "an enemy company chooses a raid against an occupied site");
    bool placed = false;
    for (double x : {2.6, -2.6, 0.})
        if (world.teleport(raider, at(x, 9.05))) {
            placed = true;
            break;
        }
    require(placed, "the advancing hostile enters a clear perimeter position");
    require(world.set_actor_value(raider, Value::MoveSpeed, 0), "the raid holds its reached perimeter position");
    require(!world.can_deploy(0, deploy), "an advancing hostile immediately disables deployment");
    world.step();
    require(site.under_attack && site.owner == 0, "a defended outpost stays owned while contested");
    const auto guard_eye = h.offset(world.inspect(replacement)->position, 0, 1.23, 0);
    require(world.damage_actor(replacement, 1, 1), "the raid hits an assigned guard");
    for (auto ally : {archer, catapult}) {
        const auto *actor = world.inspect(ally);
        const bool witness = h.dist(actor->position, world.inspect(replacement)->position) <= 14 &&
                             world.visible_at(h.offset(actor->position, 0, 1.55, 0), guard_eye);
        require((actor->duty.alerted_until > world.time()) == witness,
                "the raid alerts nearby guards that can see the attacked company member");
    }
    require(world.kill(replacement) && world.kill(archer) && world.kill(catapult) && world.kill(player),
            "remove the incumbent garrison and nearby friendly deployment");
    for (int tick = 0; tick < 180 && site.owner != 1; ++tick)
        world.step();
    if (site.owner != 1)
        std::cerr << "raid owner=" << site.owner << " assigned=" << has_raid() << " perimeter distance="
                  << h.dist(world.inspect(raider)->position, site.building->position) << '\n';
    require(site.owner == 1 && !world.can_deploy(0, deploy), "the raid claims the site after the last defenders fall");
    const auto fallback = world.start_player("core:cleric", 0);
    require(fallback && h.dist(world.inspect(fallback)->position, site.building->position) > site.radius &&
                h.dist(world.inspect(fallback)->position, world.fortresses()[0].position) > 9.5,
            "a faction that loses the outpost falls back to castle exterior staging");
    std::cout << "PASS occupation, relief, allied deployment, siege redirection and hostile takeover\n";
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2 && argc != 3)
            throw std::runtime_error("Expected the project root");
        const std::filesystem::path root(argv[1]);
        const auto catalog = load_catalog(root / "assets", root / "user");
        if (argc == 3 && std::string_view(argv[2]) == "occupation") {
            occupation(catalog);
            return 0;
        }
        const bool only_amenities = argc == 3 && std::string_view(argv[2]) == "amenities";
        for (const auto &map : catalog.maps) {
            const Terrain terrain(map, 8147, 30);
            World world(catalog, terrain, false);
            world.ai = world.combat = false;
            world.reinforce_rate = 0;
            std::cout << map.name << '\n';
            amenity_layout(catalog, world);
            if (only_amenities)
                continue;
            keep(world);
            inn(world);
            other_buildings(world);
            if (map.id == "core:green_march" || map.id == "core:sunward_basin")
                stairs(world);
        }
        threatened_garrison(catalog);
        if (!only_amenities)
            occupation(catalog);
    } catch (const std::exception &error) {
        std::cerr << "FAIL building routes: " << error.what() << '\n';
        return 1;
    }
}
