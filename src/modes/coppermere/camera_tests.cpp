#include "modes/coppermere/match.hpp"
#include "view/actor_spectator.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace curved;
using namespace curved::coppermere;

void check(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

void camera_and_map(const Catalog &catalog, const Battlefield &field) {
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    const auto a = terrain.overview_coordinates(Location{-365, 259, 0}.native(space));
    const auto b = terrain.overview_coordinates(Location{367, -244, 0}.native(space));
    const auto map = [&](h3::Vec point) {
        const auto p = terrain.overview_coordinates(point);
        return std::array{(p[0] - a[0]) / (b[0] - a[0]), (p[1] - a[1]) / (b[1] - a[1])};
    };
    const auto stables = map(field.objectives[stable].flag);
    const auto blacksmith = map(field.objectives[forge].flag);
    const auto farm_map = map(field.objectives[farm].flag);
    const auto lumber = map(field.objectives[mill].flag);
    const auto gold = map(field.objectives[mine].flag);
    const auto watch = map(field.starts[0].gate);
    const auto company = map(field.starts[1].gate);
    check(watch[0] < stables[0] && watch[1] < stables[1] &&
              company[0] > farm_map[0] && company[1] > farm_map[1] &&
              stables[0] < blacksmith[0] && gold[0] > blacksmith[0] &&
              lumber[0] < blacksmith[0] && farm_map[0] > blacksmith[0] &&
              stables[1] < blacksmith[1] && gold[1] < blacksmith[1] &&
              lumber[1] > blacksmith[1] && farm_map[1] > blacksmith[1],
          "The source-backed factions and five objectives changed order on the battle map");

    CameraRig overview;
    overview.reflected_chart = true;
    overview.focus(field.surface(0., 4.), 374.);
    overview.yaw = std::numbers::pi;
    overview.pitch = std::numbers::pi / 2 - .015;
    overview.far_distance = 1100.;
    const auto view = overview.view(space, 1.6);
    const auto project = [&](h3::Vec p) { return CameraRig::project(p, view, 1440, 900); };
    check(project(field.objectives[stable].flag).x < project(field.objectives[mine].flag).x &&
              project(field.objectives[mill].flag).x < project(field.objectives[farm].flag).x &&
              project(field.objectives[stable].flag).y < project(field.objectives[mill].flag).y &&
              project(field.objectives[mine].flag).y < project(field.objectives[farm].flag).y,
          "The north-up native 3D view disagrees with source-backed map order");

    CameraRig approach;
    approach.reflected_chart = true;
    approach.target = space.offset(field.objectives[farm].flag, 0., CameraRig::eye_height, 0.);
    approach.first_person = true;
    approach.yaw = field.heading(approach.target, field.objectives[forge].flag) + std::numbers::pi;
    approach.pitch = 0.;
    approach.far_distance = 1100.;
    const auto eye = approach.view(space, 1.6);
    const auto forge_view = CameraRig::project(field.objectives[forge].flag, eye, 1440, 900);
    const auto bridge_view = CameraRig::project(crossings[1].center.native(space), eye, 1440, 900);
    check(forge_view.visible && bridge_view.visible && bridge_view.x < forge_view.x,
          "The Company-side Blacksmith bridge is not left of the forge from Farm");
    auto old_rig = approach;
    old_rig.reflected_chart = false;
    const auto old_eye = old_rig.view(space, 1.6);
    check(CameraRig::project(crossings[1].center.native(space), old_eye, 1440, 900).x >
              CameraRig::project(field.objectives[forge].flag, old_eye, 1440, 900).x,
          "The regression fixture no longer reproduces the old mirrored bridge");

    // This is the same forward sample used by draw_player_marker.
    const auto map_facing = [&](const CameraRig &rig) {
        const auto center = map(rig.target);
        const auto ahead = map(space.offset(rig.target, 0., 0., 2., rig.yaw + std::numbers::pi));
        return std::array{ahead[0] - center[0], ahead[1] - center[1]};
    };
    approach.yaw = std::numbers::pi;
    const auto north = map_facing(approach);
    auto right = approach, left = approach;
    right.orbit(20, 0);
    left.orbit(-20, 0);
    const auto clockwise = map_facing(right), anticlockwise = map_facing(left);
    check(north[1] < 0 && north[0] * clockwise[1] - north[1] * clockwise[0] > 0 &&
              north[0] * anticlockwise[1] - north[1] * anticlockwise[0] < 0,
          "Camera turns and the player marker rotate in opposite directions");

    World world(catalog, terrain, false, 1, std::span(field.props), false);
    world.ai = world.combat = false;
    const auto start = field.starts[1].point(terrain, 0., -18.);
    const auto body = world.spawn(roles[0], 1, start);
    check(body && world.teleport(body, start) && world.possess(body), "Could not stage the movement probe");
    approach.target = start;
    approach.yaw = std::numbers::pi;
    const auto movement_view = approach.view(space, 1.6);
    for (int tick = 0; tick < 20; ++tick) {
        const auto *actor = world.inspect(body);
        const double yaw = approach.yaw_at(space, actor->position);
        world.player_intent({.east = CameraRig::movement_east(yaw, 1., 0., approach.reflected_chart),
                             .north = CameraRig::movement_north(yaw, 1., 0., approach.reflected_chart),
                             .facing_yaw = yaw + std::numbers::pi, .facing = true});
        world.step();
    }
    const auto displacement = space.log(start, world.inspect(body)->position);
    check(space.dot(displacement, movement_view.right) > .1,
          "The controlled character did not physically strafe toward screen right");
    const auto *actor_before = world.inspect(body);
    approach.target = actor_before->position;
    approach.yaw = actor_before->yaw - std::numbers::pi;
    const auto marker_direction = [&](const Actor &actor) {
        const auto center = map(actor.position);
        const auto tip = map(space.offset(actor.position, 0., 0., 2., actor.yaw));
        return std::array{tip[0] - center[0], tip[1] - center[1]};
    };
    const auto old_marker = marker_direction(*actor_before);
    approach.orbit(20, 0);
    world.player_intent({.facing_yaw = approach.yaw + std::numbers::pi, .facing = true});
    world.step();
    const auto new_marker = marker_direction(*world.inspect(body));
    check(old_marker[0] * new_marker[1] - old_marker[1] * new_marker[0] > 0,
          "The controlled character's actual minimap marker did not turn clockwise with right look");
    approach.orbit(-40, 0);
    world.player_intent({.facing_yaw = approach.yaw + std::numbers::pi, .facing = true});
    world.step();
    const auto left_marker = marker_direction(*world.inspect(body));
    check(new_marker[0] * left_marker[1] - new_marker[1] * left_marker[0] < 0,
          "The controlled character's actual minimap marker did not turn anticlockwise with left look");

    const auto &bridge = crossings[1];
    const auto center = bridge.center.native(space);
    const double end = bridge.half_span() + 2.;
    const auto from = terrain.surface(space.offset(center, 0, 0, -end, bridge.yaw));
    const auto goal = terrain.surface(space.offset(center, 0, 0, end, bridge.yaw));
    const auto support = world.walking_surface(from, from, .55);
    check(support && world.teleport(body, *support), "Could not stage the Company-side bridge traversal");
    bool used_deck = false;
    for (Tick tick = 0; tick < seconds(16); ++tick) {
        const auto at = world.inspect(body)->position;
        const auto facing = field.heading(at, goal);
        const auto yaw = facing + std::numbers::pi;
        world.player_intent({.east = CameraRig::movement_east(yaw, 0., 1., approach.reflected_chart),
                             .north = CameraRig::movement_north(yaw, 0., 1., approach.reflected_chart),
                             .facing_yaw = facing, .facing = true});
        world.step();
        const auto next = world.inspect(body)->position;
        const auto local = space.log(center, next);
        const auto axes = space.frame(center, bridge.yaw);
        used_deck |= std::abs(space.dot(local, axes.east)) < bridge.half_width() &&
                     std::abs(space.dot(local, axes.north)) < 3. &&
                     space.height(next) > bridge.center.height + bridge.scale;
        if (used_deck && !world.inspect(body)->airborne && space.dist(next, goal) < 2.)
            break;
    }
    const auto *after_bridge = world.inspect(body);
    if (!used_deck || after_bridge->airborne || space.dist(after_bridge->position, goal) >= 2.) {
        const auto actual = space.fermi(after_bridge->position), destination = space.fermi(goal);
        std::cerr << "Bridge traversal: used_deck=" << used_deck << " airborne=" << after_bridge->airborne
                  << " error=" << space.dist(after_bridge->position, goal) << " actual=" << actual[0] << ','
                  << actual[1] << ',' << actual[2] << " goal=" << destination[0] << ',' << destination[1]
                  << ',' << destination[2] << " water_mode=" << int(after_bridge->water.mode) << '\n';
    }
    check(used_deck && !after_bridge->airborne && space.dist(after_bridge->position, goal) < 2.,
          "Camera-relative forward input did not cross the Company-side bridge");
    world.release();
    for (const bool first_person : {false, true}) {
        const auto spectator = spectator_view(world, body, approach, first_person, 1.6);
        check(spectator && spectator->camera.reflected_chart,
              "A spectator view lost the battlefield's chart orientation");
    }
    check(spectator_listener(world, body, movement_view).reflected_chart,
          "The spectator listener lost the battlefield's chart orientation");
    std::cout << "Company bridge pixel offset from Blacksmith: " << bridge_view.x - forge_view.x
              << "; physical right-strafe displacement: " << space.dot(displacement, movement_view.right)
              << " m; Company-side bridge crossed with camera-relative input\n";
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Pass the project directory");
        const auto root = std::filesystem::path(argv[1]);
        const auto catalog = load_catalog(root / "assets", {}, root / "src/modes/coppermere/content", "coppermere:field");
        LandscapeEvaluation scope(catalog.landscape_content);
        const Battlefield field(catalog, false);
        camera_and_map(catalog, field);
        std::cout << "Coppermere map, camera, movement and spectator checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
