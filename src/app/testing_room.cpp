#include "app/testing_room.hpp"
#include "sim/world.hpp"
#include <array>
#include <cmath>
#include <stdexcept>

namespace curved {
namespace {
constexpr double damage_lane = 12;
constexpr double heal_east = -6.5, heal_north = 4;
constexpr double deployment_north = -17.1;
constexpr double entrance_north = -6;
constexpr double drop_east = 15, drop_north = 7.5;
constexpr double range_boundary = 36;
}
MapRecipe testing_room_recipe(std::size_t factions) {
    MapRecipe room;
    room.id = testing_room_id;
    room.name = "Testing Room";
    room.description = "Practice combat, try a class and test movement and fall damage.";
    room.radius = 58;
    room.relief = 0;
    room.grass = {.22f, .29f, .31f};
    room.road_color = {.29f, .34f, .38f};
    room.ambient_light = 1.12;
    room.layout = TerrainLayout{.height = [](double, double) { return 4.; },
                                .trail = [](double, double) { return 1.; }, .grass_blades = false};
    room.layout->homes.assign(factions, {0., deployment_north});
    return room;
}

void author_testing_room(Catalog &catalog, const Terrain &terrain) {
    const auto box = [](std::array<float, 3> center, std::array<float, 3> size, std::array<float, 3> color,
                        bool solid = false, bool walkable = false) {
        PartRecipe part{};
        part.primitive = Primitive::Box;
        part.center = center;
        part.size = size;
        part.color = color;
        part.solid = solid;
        part.walkable = walkable;
        part.material = AcousticMaterial::Stone;
        return part;
    };
    const std::array<float, 3> stone{.28f, .36f, .43f}, trim{.35f, .67f, .68f}, line{.31f, .47f, .50f};
    auto &floor = catalog.visuals["core:testing_grid"];
    floor.id = "core:testing_grid";
    for (int i = -9; i <= 9; ++i) {
        const float coordinate = i * 4.f;
        floor.parts.push_back(box({coordinate, .075f, 0}, {.045f, .012f, 72}, i == 0 ? trim : line));
        floor.parts.push_back(box({0, .075f, coordinate}, {72, .012f, .045f}, i == 0 ? trim : line));
    }
    auto &wall = catalog.visuals["core:testing_wall"];
    wall.id = "core:testing_wall";
    wall.parts = {box({0, 1.25f, 0}, {8, 2.5f, .5f}, stone, true, true),
                  box({0, 2.46f, -.29f}, {8, .08f, .06f}, trim)};
    auto &boundary = catalog.visuals["core:testing_boundary"];
    boundary.id = "core:testing_boundary";
    boundary.parts = {box({0, .75f, 0}, {33, 1.5f, .42f}, stone, true, true),
                      box({0, 1.52f, 0}, {33, .08f, .48f}, trim)};
    for (int i = -3; i <= 3; ++i)
        boundary.parts.push_back(box({5.f * i, 1.05f, 0}, {.42f, 2.1f, .6f}, stone, true, true));
    auto &marker = catalog.visuals["core:testing_markers"];
    marker.id = "core:testing_markers";
    marker.parts = {box({0, .087f, 0}, {2.35f, .025f, 2.35f}, {.61f, .30f, .23f})};
    auto &immune_marker = catalog.visuals["core:testing_immune_marker"];
    immune_marker = marker;
    immune_marker.id = "core:testing_immune_marker";
    immune_marker.parts.front().color = {.73f, .63f, .33f};
    auto &heal_marker = catalog.visuals["core:testing_heal_marker"];
    heal_marker.id = "core:testing_heal_marker";
    heal_marker.parts = {box({0, .087f, 0}, {2.35f, .025f, 2.35f}, {.19f, .44f, .40f}),
                         box({0, .102f, 0}, {1.45f, .012f, .25f}, {.54f, .82f, .69f}),
                         box({0, .102f, 0}, {.25f, .013f, 1.45f}, {.54f, .82f, .69f})};
    auto &course = catalog.visuals["core:testing_steps"];
    course.id = "core:testing_steps";
    for (int i = 0; i < 4; ++i) {
        const float y = .65f * (i + 1);
        course.parts.push_back(box({3.f * i, y / 2, 0}, {3, y, 3.8f}, stone, true, true));
        course.parts.push_back(box({3.f * i, y + .012f, -1.7f}, {2.8f, .025f, .12f}, trim));
    }
    auto &tower = catalog.visuals["core:testing_drop"];
    tower.id = "core:testing_drop";
    const auto &space = terrain.space();
    const auto origin = terrain.surface(space.from_fermi(drop_east, drop_north));
    const auto frame = space.frame(origin);
    for (int i = 0; i < 3; ++i) {
        const float x = 6.f * i, top = 4.f + 4.f * i, run = top * 2.f;
        const float start = 2.48f, length = run + .65f, z = start + length * .5f;
        const auto toe = terrain.surface(space.offset(origin, x, 0, start + run));
        const double ground = space.dot(space.log(origin, toe), frame.up);
        const double slope_z = (ground - top) / run;
        const float middle = static_cast<float>(top + slope_z * length * .5);
        tower.parts.push_back(box({x, top * .5f, 0}, {5, top, 5}, stone, true, true));
        tower.parts.push_back(box({x, top + .015f, -1.8f}, {4.7f, .03f, .16f}, trim));
        auto slope = box({x, middle - .13f, z}, {2.8f, .26f, length}, {.36f, .44f, .51f});
        slope.rise_z.fill(static_cast<float>(slope_z));
        tower.parts.push_back(slope);
        tower.surfaces.push_back({.center = {x, middle, z},
                                  .size = {slope.size[0], 0.f, length}, .rise_z = slope_z,
                                  .material = AcousticMaterial::Stairs});
    }
}

std::vector<PropPlacement> testing_room_props(const Terrain &terrain) {
    const auto &space = terrain.space();
    std::vector<PropPlacement> props;
    auto add = [&](const char *id, const char *name, double x, double z, double yaw = 0, double scale = 1) {
        props.push_back({id, name, terrain.surface(space.from_fermi(x, z)), yaw, scale});
    };
    add("core:testing_grid", "Practice grid", 0, 0);
    add("core:testing_steps", "Jump course", 10, 1);
    add("core:testing_drop", "4 m / 8 m / 12 m drop platforms", drop_east, drop_north);
    add("core:testing_wall", "Projectile cover", -18, 10, -.45);
    add("core:house", "Doorway, furniture and roof", -22, -13, .45);
    add("core:testing_markers", "Damage target lane", -4, damage_lane);
    add("core:testing_immune_marker", "Immune target lane", 0, damage_lane);
    add("core:testing_markers", "Damage target lane", 4, damage_lane);
    add("core:testing_heal_marker", "Friendly heal target", heal_east, heal_north);
    for (const double side : {-1., 1.})
        for (const double half : {-16., 16.}) {
            add("core:testing_boundary", "Range boundary", side * range_boundary, half, 1.57079632679);
            add("core:testing_boundary", "Range boundary", half, side * range_boundary);
        }
    return props;
}

void populate_testing_room(World &world) {
    if (world.faction_count() < 2)
        throw std::runtime_error("The Testing Room needs two factions.");
    world.reinforce_rate = 0;
    world.ai = false;
    world.combat = true;
    world.set_relation(0, 1, -1, true);
    const auto &terrain = world.terrain();
    const auto &space = terrain.space();
    const auto on_floor = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    const auto entrance = on_floor(0, entrance_north);
    const auto place_dummy = [&](const char *base, int faction, double x, double z) {
        const auto p = on_floor(x, z);
        const auto axes = space.frame(p);
        const auto direction = space.log(p, entrance);
        const double yaw = std::atan2(space.dot(direction, axes.east), space.dot(direction, axes.north));
        return world.spawn(base, faction, p, yaw);
    };
    for (const double x : {-4., 0., 4.}) {
        const bool immune = x == 0;
        const auto target = place_dummy(immune ? "core:immune_target" : "core:practice_target", 1, x, damage_lane);
        if (!target || !(immune ? world.set_god(target, true) : world.set_immortal(target, true)))
            throw std::runtime_error("Could not place a Testing Room target.");
    }
    const auto player = world.spawn("core:swordsman", 0, entrance, 0.);
    const auto patient = place_dummy("core:heal_target", 0, heal_east, heal_north);
    if (!player || !world.possess(player) || !patient || !world.set_immortal(patient, true) ||
        !world.set_actor_value(patient, Value::HealthCurrent, 1))
        throw std::runtime_error("Could not deploy into the Testing Room.");
}
} // namespace curved
