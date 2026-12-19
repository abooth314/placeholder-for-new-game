#include "sim/world.hpp"
#include "view/actor_gesture.hpp"
#include "view/actor_rig.hpp"
#include "view/camera.hpp"
#include "view/combat_art.hpp"
#include "view/motion.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <utility>
#include <vector>
using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void near(double actual, double expected, double tolerance, const char *message) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}
double angular_difference(double a, double b) {
    return std::atan2(std::sin(a - b), std::cos(a - b));
}
MotionPose native(const World &world, Handle handle) {
    const auto *actor = world.inspect(handle);
    require(actor != nullptr, "motion fixture retains a live native body");
    return {actor->position, actor->yaw, actor->walk};
}
std::unique_ptr<World> quiet(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = world->combat = false;
    world->reinforce_rate = 0;
    return world;
}
Handle stand(World &world, h3::Vec point) {
    const auto body = world.spawn("core:swordsman", 0, point);
    require(body && world.teleport(body, point) && world.possess(body),
            "motion fixture uses validated native spawn, placement and possession");
    return body;
}
void step(World &world, MotionHistory &history) {
    history.begin_step(world);
    world.step();
    history.end_step(world);
}
void same_pose(const h3::Space &space, const MotionPose &a, const MotionPose &b, const char *message) {
    require(space.dist(a.position, b.position) < 2e-8 && std::abs(angular_difference(a.yaw, b.yaw)) < 2e-10 &&
                std::abs(a.walk - b.walk) < 2e-10,
            message);
}
void cadence(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    MotionHistory history;
    const auto &space = terrain.space();
    const auto body = stand(*world, terrain.surface(h3::origin()));
    same_pose(space, *history.pose(*world, body, .5), native(*world, body),
              "missing render history falls back to current native pose");
    world->player_intent({.8, .6, false, false, {}});
    const auto before = native(*world, body);
    step(*world, history);
    const auto after = native(*world, body);
    require(space.dist(before.position, after.position) > .01,
            "interpolation fixture contains actual native physical movement");
    same_pose(space, *history.pose(*world, body, 0), before,
              "alpha zero uses captured previous native endpoint");
    same_pose(space, *history.pose(*world, body, 1), after,
              "alpha one uses current native endpoint for pause");
    const auto middle = *history.pose(*world, body, .5);
    require(h3::valid(middle.position), "observed midpoint remains an authoritative hyperboloid point");
    const double length = space.dist(before.position, after.position);
    near(space.dist(before.position, middle.position), length * .5, 2e-8,
         "observed midpoint is halfway along the physical native geodesic");
    near(space.dist(middle.position, after.position), length * .5, 2e-8,
         "physical midpoint has equal remaining geodesic distance");
    near(middle.walk, (before.walk + after.walk) * .5, 2e-10,
         "observed stride phase interpolates actual native travelled phase");
    const auto frame = space.frame(middle.position);
    auto first =
        space.transport(before.position, middle.position, space.frame(before.position, before.yaw).north);
    auto last =
        space.transport(after.position, middle.position, space.frame(after.position, after.yaw).north);
    first = h3::unit(first - frame.up * h3::dot(first, frame.up));
    last = h3::unit(last - frame.up * h3::dot(last, frame.up));
    const auto bisector = h3::unit(first + last);
    near(h3::dot(space.frame(middle.position, middle.yaw).north, bisector), 1, 2e-10,
         "midpoint facing bisects transported endpoint facings in the observed physical tangent plane");
    const auto digest = world->digest();
    const auto native_ticks = world->stats().ticks;
    double checksum = 0;
    const auto started = std::chrono::steady_clock::now();
    constexpr int draws = 20000;
    for (int draw = 0; draw < draws; ++draw) {
        const auto pose = history.pose(*world, body, (draw % 400) / 400.0);
        require(pose.has_value(), "repeated render queries preserve live identity");
        checksum += pose->position.t + pose->yaw + pose->walk;
    }
    const double elapsed =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count();
    require(std::isfinite(checksum) && world->digest() == digest && world->stats().ticks == native_ticks,
            "repeated draws cannot mutate World digest or advance the native clock");
    std::cout << "L=" << space.radius() << " moving pose queries=" << draws << " mean_us=" << elapsed / draws
              << '\n';
    same_pose(space, *history.pose(*world, body, -1), before,
              "negative interpolation alpha clamps to previous pose");
    same_pose(space, *history.pose(*world, body, 2), after, "large interpolation alpha uses current pose");
    same_pose(space, *history.pose(*world, body, std::numeric_limits<double>::quiet_NaN()), after,
              "invalid observer alpha safely selects current native pose");

    MotionHistory smooth;
    double accumulator = 0;
    auto previous = native(*world, body).position;
    const auto initial_tick = world->stats().ticks;
    unsigned changing_draws = 0;
    for (int draw = 0; draw < 120; ++draw) {
        accumulator += 1.0 / 400;
        while (accumulator >= limits::step) {
            step(*world, smooth);
            accumulator -= limits::step;
        }
        const auto observed = *smooth.pose(*world, body, accumulator / limits::step);
        const double travel = space.dist(previous, observed.position);
        require(travel <= world->inspect(body)->values.effective(Value::MoveSpeed) / 400 + .001,
                "400 Hz observations spread native movement across render frames without tick-sized jumps");
        changing_draws += travel > 1e-6;
        previous = observed.position;
    }
    require(world->stats().ticks - initial_tick >= 8 && world->stats().ticks - initial_tick <= 9 &&
                changing_draws > 90,
            "render cadence adds smooth samples while physics remains at its native 30 Hz cadence");
}
void lifecycle(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    MotionHistory history;
    const auto body = stand(*world, terrain.surface(h3::origin()));
    world->player_intent({.8, .6, false, false, {}});
    step(*world, history);
    const auto destination = terrain.surface(space.from_fermi(-5, -5));
    require(world->teleport(body, destination), "native teleport changes actual observed live position");
    same_pose(space, *history.pose(*world, body, 0), native(*world, body),
              "paused external teleport renders immediately instead of replaying stale history");
    world->player_intent({});
    step(*world, history);
    same_pose(space, *history.pose(*world, body, .5), native(*world, body),
              "next native step does not interpolate across the external teleport");
    history.begin_step(*world);
    world->step();
    require(world->teleport(body, terrain.surface(space.from_fermi(5, -5))),
            "fixture introduces a large validated discontinuity during a capture bracket");
    history.end_step(*world);
    same_pose(space, *history.pose(*world, body, .2), native(*world, body),
              "large position discontinuity has no invented render path");
    auto stale = body;
    ++stale.generation;
    require(!history.pose(*world, stale, .5), "render history cannot revive a stale generation");
    const auto added = world->spawn("core:swordsman", 0, terrain.surface(space.from_fermi(0, -5)));
    require(added && history.pose(*world, added, .1),
            "new native spawn is immediately visible without prior history");
    same_pose(space, *history.pose(*world, added, .1), native(*world, added),
              "missing new identity uses its exact current native pose");
    require(world->kill(body) && !history.pose(*world, body, 0),
            "dead native identity disappears immediately before the next history capture");
    step(*world, history);
    require(history.size() == world->actors().size(), "completed capture prunes dead lifetime records");
    auto replacement = quiet(catalog, terrain);
    const auto fresh = stand(*replacement, terrain.surface(h3::origin()));
    same_pose(space, *history.pose(*replacement, fresh, 0), native(*replacement, fresh),
              "map/world epoch replacement immediately falls back to its own native pose");
    require(!history.pose(*replacement, added, .5), "old-world handle cannot cross an epoch boundary");
    step(*replacement, history);
    require(history.size() == 1, "new world capture releases every prior-world record");
    replacement->player_intent({.8, .6, false, false, {}});
    replacement->step();
    same_pose(space, *history.pose(*replacement, fresh, 0), native(*replacement, fresh),
              "an uncaptured native step cannot replay a previously completed motion interval");
    history.end_step(*replacement);
    same_pose(space, *history.pose(*replacement, fresh, .5), native(*replacement, fresh),
              "unpaired end capture is a current-pose reset");
    history.clear();
    require(history.size() == 0, "explicit map reset clears observer history");
}
void yaw_wrap(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto body = stand(*world, terrain.surface(h3::origin()));
    PlayerIntent intent;
    intent.facing = true;
    intent.facing_yaw = std::numbers::pi - .01;
    world->player_intent(intent);
    for (int tick = 0; tick < 35; ++tick)
        world->step();
    require(world->teleport(body, world->inspect(body)->position),
            "native facing transport normalizes the initial yaw");
    const auto before = native(*world, body);
    require(before.yaw > 3, "yaw-wrap fixture starts on the positive pi side");
    MotionHistory history;
    history.begin_step(*world);
    intent.facing_yaw = -std::numbers::pi + .08;
    world->player_intent(intent);
    world->step();
    history.end_step(*world);
    const auto after = native(*world, body), observed = *history.pose(*world, body, .5);
    require(after.yaw < -3 && std::cos(observed.yaw) < -.99,
            "yaw interpolation crosses pi along the short arc instead of rotating through zero");
    near(std::abs(angular_difference(observed.yaw, before.yaw)),
         std::abs(angular_difference(after.yaw, before.yaw)) * .5, 2e-10,
         "wrapped midpoint divides the native angular turn evenly");
    history.begin_step(*world);
    world->step();
    require(world->relocate_actor(body, space.offset(native(*world, body).position, .3, 0, 0)),
            "a small direct coordinate edit creates a position discontinuity");
    history.end_step(*world);
    same_pose(space, *history.pose(*world, body, .25), native(*world, body),
              "a small teleport between samples uses the new native pose immediately");
}
void bounded(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    world->population_limit = limits::actors;
    const auto &space = terrain.space();
    std::vector<Handle> handles;
    for (int y = -14; y <= 14 && handles.size() < limits::actors; ++y)
        for (int x = -14; x <= 14 && handles.size() < limits::actors; ++x) {
            const auto point = terrain.surface(space.from_fermi(x * 1.9, y * 1.9));
            if (terrain.legal(point))
                if (const auto handle = world->spawn("core:swordsman", 0, point))
                    handles.push_back(handle);
        }
    require(handles.size() == limits::actors, "bounded fixture fills the actual native actor capacity");
    MotionHistory history;
    history.begin_step(*world);
    history.end_step(*world);
    require(history.size() == limits::actors, "observer storage is bounded by native live capacity");
    require(world->kill_all() == limits::actors, "bounded fixture invalidates all native lifetime handles");
    history.begin_step(*world);
    require(history.size() == 0,
            "before-step pruning releases all dead records before admitting replacements");
    const auto replacement = world->spawn("core:swordsman", 0, terrain.surface(h3::origin()));
    require(replacement && replacement != handles.front(),
            "reused native storage receives a distinct lifetime identity");
    history.end_step(*world);
    require(history.size() == 1 && history.pose(*world, replacement, .5) &&
                !history.pose(*world, handles.front(), .5),
            "slot reuse admits only the new identity without retaining dead render records");
}

void supported_boots(const Catalog &catalog) {
    auto recipe = catalog.maps[0];
    recipe.relief = 0;
    recipe.rolling_hills = false;
    const Terrain terrain(recipe, 8147, 48);
    const auto &h = terrain.space();
    World world(catalog, terrain, false);
    const auto &keep = world.fortresses().front().body;
    const auto &ramp = keep.walk_surfaces.front();
    const auto stair = h.offset(keep.position, ramp.center[0], ramp.center[1], ramp.center[2], keep.yaw);
    const auto feet = world.walking_surface(stair, stair, .58);
    require(feet && world.acoustic_footing(*feet).material == AcousticMaterial::Stairs,
            "pose fixture stands on the castle's authored ramp");
    const auto body = stand(world, *feet);
    const auto *actor = world.inspect(body);
    const auto &unit = catalog.units.at(actor->base);
    const auto &attack = catalog.attacks.at(unit.attack);
    const auto motion = actor_motion_now(world, *actor, WeaponStyle::Blade);
    const RigFrame root{h, actor->position, h.frame(actor->position, actor->yaw)};
    const auto pose = actor_rig_pose(root, *actor, unit, attack, motion, world.time());
    for (const auto bone : {Bone::RightBoot, Bone::LeftBoot}) {
        const auto &boot = pose.skeleton[bone];
        const auto support = world.acoustic_footing(boot.position);
        require(support.object == &keep && support.material == AcousticMaterial::Stairs,
                "each sole samples the same native stair support as the body");
        const auto normal = h.transport(support.point, boot.position, support.normal);
        const double alignment = h.dot(boot.frame.up, normal);
        std::cout << "Castle tread sole normal alignment: " << alignment << '\n';
        require(alignment > .998 && h.dist(boot.position, support.point) < .025,
                "posed sole stays on and follows the incline of the stair support");
    }

    const auto end = [&](bool upper) {
        const double dz = std::copysign(ramp.half[2] - .10, ramp.rise_z) * (upper ? 1 : -1);
        return h.offset(keep.position, ramp.center[0], ramp.center[1] + ramp.rise_z * dz, ramp.center[2] + dz,
                        keep.yaw);
    };
    const auto bottom = end(false), top = end(true);
    require(world.teleport(body, bottom), "the runner starts at the foot of the real staircase");
    world.ai = world.combat = false;
    MotionHistory history;
    unsigned samples = 0;
    double lowest_sole = 0;
    for (const auto target : {top, bottom}) {
        for (int tick = 0; tick < 110; ++tick) {
            const auto from = native(world, body).position;
            if (h.dist(from, target) <= .20)
                break;
            const auto direction = h.log(from, target);
            const auto frame = h.frame(from);
            const double x = h.dot(direction, frame.east), z = h.dot(direction, frame.north);
            const double length = std::hypot(x, z);
            world.player_intent({.east = x / length, .north = z / length, .facing_yaw = std::atan2(x, z),
                                 .facing = true, .sprint = true});
            step(world, history);
            const auto *runner = world.inspect(body);
            require(runner != nullptr, "the stair runner remains alive");
            for (const double alpha : {.5, 1.}) {
                const auto observed = *history.pose(world, body, alpha);
                const auto stride = history.art(world, *runner, WeaponStyle::Blade, observed.position, alpha);
                const RigFrame basis{h, observed.position, h.frame(observed.position, observed.yaw)};
                const auto running = actor_rig_pose(basis, *runner, unit, attack, stride, world.time());
                for (const auto bone : {Bone::RightBoot, Bone::LeftBoot}) {
                    const auto sole = running.skeleton[bone].position;
                    for (const auto &support : structure_support_samples(keep, h, sole))
                        if (support.surface == 0 && std::abs(h.height(support.point) - h.height(runner->position)) < .92) {
                            lowest_sole = std::min(lowest_sole, h.height(sole) - h.height(support.point));
                            ++samples;
                        }
                }
            }
        }
        require(h.dist(native(world, body).position, target) <= .20,
                "the possessed runner reaches each end of the staircase");
    }
    std::cout << "Running stair sole minimum over " << samples << " samples: " << lowest_sole << " m\n";
    require(samples >= 80 && lowest_sole >= -.05, "moving and interpolated boots remain above the stair incline");
}

void supported_wheels(const Catalog &catalog) {
    MapRecipe recipe;
    recipe.radius = 26;
    recipe.layout = TerrainLayout{
        .height = [](double, double z) { return std::abs(z) >= 4.55 ? 3.85 : -.6; },
        .trail = [](double, double) { return 0.; }};
    const Terrain terrain(recipe, 1, 104, 41);
    const auto &h = terrain.space();
    const auto deck = h.from_fermi(0, 0, 3.935);
    const std::array placed{PropPlacement{"valley:bridge_deck", "Wheel pose witness", deck}};
    World world(catalog, terrain, false, 2, std::span(placed), false);
    const auto entry = h.from_fermi(0, -4.8, 3.935);
    const auto feet = world.walking_surface(entry, entry, 1.2);
    require(feet && world.acoustic_footing(*feet).material == AcousticMaterial::Bridge,
            "siege pose fixture places the chassis at a native deck entry");
    const auto body = world.spawn("core:catapult", 0, *feet);
    require(static_cast<bool>(body), "the catapult fits the bridge");
    const auto &actor = *world.inspect(body);
    const auto &unit = catalog.units.at(actor.base);
    const auto &attack = catalog.attacks.at(unit.attack);
    const auto motion = actor_motion_now(world, actor, WeaponStyle::Siege);
    const RigFrame root{h, actor.position, h.frame(actor.position, actor.yaw)};
    const auto pose = actor_rig_pose(root, actor, unit, attack, motion, world.time());
    unsigned over_channel = 0;
    for (const auto &wheel : pose.wheels) {
        const auto at = h.lift(h.ground(wheel.position), h.height(actor.position));
        const auto support = world.acoustic_footing(at);
        if (terrain.sample(at).water) {
            ++over_channel;
            require(support.material == AcousticMaterial::Bridge &&
                        std::abs(h.height(wheel.position) - .494 - h.height(support.point)) < .025,
                    "the wheel follows the deck over the channel at the bank transition");
        }
    }
    require(over_channel == 2, "two leading wheels are already over water");

    auto loading = actor;
    loading.weapon.phase = WeaponPhase::Load;
    const auto eye = root.at(0, CameraRig::eye_height, 0);
    const RigFrame view{h, eye, root.at(eye)};
    for (const double fraction : {0., .25, .5, .75, 1.}) {
        loading.weapon.elapsed = fraction * siege_load_time;
        const auto load = actor_motion_now(world, loading, WeaponStyle::Siege);
        const auto posed = actor_rig_pose(view, loading, unit, attack, load, world.time(), true);
        const auto pieces = posed.held();
        const auto winch = std::find_if(pieces.begin(), pieces.end(),
                                       [](const HeldPiece &piece) { return piece.visual == "core:rig_winch"; });
        require(winch != pieces.end(), "the eye rig renders the winding mechanism");
        const auto &hand = posed.skeleton[Bone::RightHand];
        for (const auto axis : {hand.frame.east, hand.frame.up, hand.frame.north})
            near(h.dot(hand.position, axis), 0., 1e-9, "the cranking wrist frame is tangent at the palm");
        near(h.dist(hand.position, winch->pose.point(h, {.336, .25, 0})), 0., .002,
             "the winding hand stays at the middle of the authored handle");
    }
}

void held_bow(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    world->combat = true;
    const auto &h = terrain.space();
    const auto body = world->spawn("core:archer", 0, terrain.surface(h3::origin()));
    require(world->possess(body), "bow pose witness possesses a native archer");
    MotionHistory history;
    for (int i = 0; i < 20; ++i)
        step(*world, history);
    world->player_intent({.primary = true, .facing_yaw = .31, .facing = true});
    for (int i = 0; i < 24; ++i)
        step(*world, history);
    const auto &actor = *world->inspect(body);
    const auto &unit = catalog.units.at(actor.base);
    const auto &attack = catalog.attacks.at(unit.attack);
    const auto motion = history.art(*world, actor, WeaponStyle::Bow, actor.position, .5);
    require(motion.action.arrow && motion.action.bow_pull > .99, "native weapon clock reaches a loaded full draw");
    CameraRig camera;
    camera.focus(h.offset(actor.position, 0, 1.65, 0));
    camera.yaw = actor.yaw + std::numbers::pi;
    camera.toggle_first_person();
    auto eye = camera.view(h, 1.6);
    eye.fov = 1.08;
    for (bool first_person : {false, true}) {
        const RigFrame root{h, first_person ? eye.position : actor.position,
                            first_person ? h3::Frame{eye.right * -1, eye.up, eye.forward}
                                         : h.frame(actor.position, actor.yaw)};
        const auto pose = actor_rig_pose(root, actor, unit, attack, motion, world->time(), first_person);
        auto interrupted = motion;
        interrupted.action.gesture = {AbilityKind::ConcussiveShot, 0, 1};
        interrupted.action.gesture_time = .52;
        const auto during_draw = actor_rig_pose(root, actor, unit, attack, interrupted, world->time(), first_person);
        for (const auto bone : {Bone::RightHand, Bone::LeftHand})
            require(h.dist(pose.skeleton[bone].position, during_draw.skeleton[bone].position) < 1e-7,
                    "a queued gesture does not displace the native drawn bow or nock");
        const auto held = pose.held();
        const auto find = [&](std::string_view id) {
            return std::find_if(held.begin(), held.end(), [&](const HeldPiece &piece) { return piece.visual == id; });
        };
        const auto arrow = find("core:rig_arrow"), bow = find("core:rig_bow_riser");
        require(arrow != held.end() && bow != held.end(), "loaded bow rig publishes both arrow and riser");
        const auto shelf = bow->pose.point(h, {-.028, .0085, 0});
        const auto tail = arrow->pose.point(h, {0, 0, -.35}), tip = arrow->pose.point(h, {0, 0, .42});
        const double error = h.dist(tail, shelf) + h.dist(shelf, tip) - h.dist(tail, tip);
        const auto wrist = pose.skeleton[Bone::RightHand].position;
        require(error < 2e-5 && h.dist(tail, wrist) < .065,
                "draw hand holds the arrow nock and the shaft runs through the authored shelf");
        // Wrist proximity alone still permits a visible gap at the string.
        const auto nock = pose.skeleton[Bone::RightHand].local(h, tail);
        const auto &parts = catalog.visuals.at(unit.pose_art).parts;
        require(std::any_of(parts.begin(), parts.end(), [&](const auto &part) {
                    if (part.joint != ArtJoint::Hand || part.primitive != Primitive::Ellipsoid)
                        return false;
                    double radius2 = 0;
                    for (int i = 0; i < 3; ++i) {
                        const double d = (nock[i] - part.center[i]) / part.size[i];
                        radius2 += d * d;
                    }
                    return radius2 < .72;
                }),
                "the actual glove recipe surrounds the nock at full draw in both views");
        unsigned strings = 0;
        for (const auto &piece : held)
            if (piece.visual == "core:rig_string") {
                ++strings;
                require(h.dist(piece.pose.point(h, {0, 0, 1}), tail) < .002,
                        "both strings terminate on the same arrow nock");
            }
        require(strings == 2, "the held bow publishes both string segments");
        if (first_person) {
            for (const auto bone : {Bone::RightHand, Bone::LeftHand}) {
                const auto projected = CameraRig::project(pose.skeleton[bone].position, eye, 1440, 900);
                require(projected.visible && projected.x > 72 && projected.x < 1368 &&
                            projected.y > 42 && projected.y < 848,
                        "both gripping hands remain inside the full-draw eye frame");
            }
        } else {
            const auto shoulder = pose.skeleton[Bone::RightUpperArm].position;
            const auto front = pose.skeleton[Bone::LeftUpperArm].position;
            const auto elbow = pose.skeleton[Bone::RightForearm].position;
            require(h.dot(h.log(shoulder, front), root.at(shoulder).north) > .25 &&
                        h.dot(h.log(wrist, elbow), root.at(wrist).north) < -.08,
                    "the braced bow shoulder leads and the drawing elbow pulls behind the nock");
        }
    }
    world->player_intent({.facing_yaw = .31, .facing = true});
    step(*world, history);
    require(world->stats().shots == 1 &&
                !history.art(*world, actor, WeaponStyle::Bow, actor.position, 1).action.arrow,
            "release hands the shaft from the bow pose to one native projectile");
    step(*world, history);
    const auto released = history.art(*world, actor, WeaponStyle::Bow, actor.position, 1);
    require(released.action.weapon.phase == WeaponPhase::Recover && released.action.weapon.elapsed > 0.,
            "bow release reaches the native recoil interval");
    for (bool first : {false, true}) {
        const RigFrame root{h, first ? eye.position : actor.position,
                            first ? h3::Frame{eye.right * -1, eye.up, eye.forward} : h.frame(actor.position, actor.yaw)};
        // Isolate the impulse from the concurrent return to the ready grip.
        auto still = released;
        still.action.weapon.elapsed = 0.;
        const auto before = actor_rig_pose(root, actor, unit, attack, still, world->time(), first);
        const auto after = actor_rig_pose(root, actor, unit, attack, released, world->time(), first);
        const auto frozen = actor_rig_pose(root, actor, unit, attack, released, world->time(), first);
        const auto hand = after.skeleton[Bone::LeftHand].position;
        const double recoil = h.dist(before.skeleton[Bone::LeftHand].position, hand);
        require(recoil > .009 && recoil < .075 && h.dist(frozen.skeleton[Bone::LeftHand].position, hand) < 1e-6,
                "released bow recoils a few centimetres and freezes while paused");
        require(std::none_of(after.held().begin(), after.held().end(),
                             [](const HeldPiece &piece) { return piece.visual == "core:rig_arrow"; }),
                "recoil does not reattach the fired shaft");
    }
}

void staff_sockets(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &h = terrain.space();
    for (const auto *base : {"core:cleric", "core:arcanist"}) {
        const auto body = world->spawn(base, 0, terrain.surface(h3::origin()));
        require(body && world->possess(body), "native caster equips the staff");
        const auto &unit = catalog.units.at(base);
        const auto &attack = catalog.attacks.at(unit.attack);
        const auto style = weapon_style(unit, attack);
        const bool healing = style == WeaponStyle::Staff;
        const LocalPoint socket{0, healing ? staff_crystal_height : focus_crystal_height,
                               healing ? 0 : focus_crystal_forward};
        for (const double elevation : {-.42, 0., .39}) {
            world->player_intent({.facing_yaw = .55, .facing = true, .facing_pitch = elevation});
            world->step();
            const auto &actor = *world->inspect(body);
            const auto motion = actor_motion_now(*world, actor, style);
            const auto staff = observed_staff(h, actor.position, actor.yaw, actor, motion.action, healing);
            CameraRig rig;
            rig.focus(h.offset(actor.position, 0, CameraRig::eye_height, 0));
            rig.toggle_first_person();
            rig.yaw = h.transport_yaw(actor.position, rig.target, actor.yaw) + std::numbers::pi;
            rig.pitch = elevation;
            const auto view = rig.view(h, 1.5);
            const RigFrame eye{h, view.position, {view.right * -1, view.up, view.forward}};
            const RigFrame root{h, actor.position, h.frame(actor.position, actor.yaw)};
            for (const bool first : {false, true}) {
                const auto pose = actor_rig_pose(first ? eye : root, actor, unit, attack, motion, world->time(),
                                                 first, first ? &staff : nullptr);
                const auto held = pose.held();
                const auto gear = std::find_if(held.begin(), held.end(), [](const auto &piece) {
                    return piece.mount == Bone::RightHand;
                });
                const auto wrist = pose.skeleton[Bone::RightHand].position;
                require(gear != held.end() && h.dist(wrist, staff.grip) < 1e-5 &&
                            h.dist(gear->pose.point(h, socket), staff.tip) < 1e-5,
                        "both staff poses bind the wrist and crystal to the native casting mount");
                if (first)
                    for (const auto point : {wrist, staff.tip}) {
                        const auto pixel = CameraRig::project(point, view, 960, 640);
                        require(pixel.visible && pixel.x > 24 && pixel.x < 936 && pixel.y > 24 && pixel.y < 616,
                                "the first-person wrist and crystal fit inside the world lens");
                    }
            }
        }
        world->kill(body);
        world->step();
    }
}

void ability_gestures(const Catalog &catalog, const Terrain &terrain) {
    using K = AbilityKind;
    struct Case { K kind; const char *base; };
    constexpr std::array cases{
        Case{K::ShieldBash, "core:swordsman"}, Case{K::Intervene, "core:swordsman"},
        Case{K::RallyingCry, "core:swordsman"}, Case{K::Camouflage, "core:archer"},
        Case{K::ConcussiveShot, "core:archer"}, Case{K::Disengage, "core:archer"},
        Case{K::Sap, "core:infiltrator"}, Case{K::WoundPoison, "core:infiltrator"},
        Case{K::Shadowstep, "core:infiltrator"}, Case{K::Consecration, "core:oathkeeper"},
        Case{K::BlessingOfSacrifice, "core:oathkeeper"}, Case{K::WordOfGlory, "core:oathkeeper"},
        Case{K::Renew, "core:cleric"}, Case{K::PrayerOfMending, "core:cleric"},
        Case{K::Purify, "core:cleric"}, Case{K::Blink, "core:arcanist"},
        Case{K::FrostNova, "core:arcanist"}, Case{K::DetonateRune, "core:arcanist"},
        Case{K::Sneak, "core:infiltrator"}, Case{K::Vanish, "core:infiltrator"},
        Case{K::Ward, "core:cleric"}, Case{K::Judgment, "core:oathkeeper"},
        Case{K::RunePlace, "core:arcanist"}, Case{K::Radiance, "core:cleric"},
    };
    const auto &h = terrain.space();
    std::vector<GesturePose> profiles;
    for (const auto &test : cases) {
        auto world = quiet(catalog, terrain);
        const auto body = world->spawn(test.base, 0, terrain.surface(h3::origin()));
        require(static_cast<bool>(body), "gesture fixture spawns the authored combat role");
        const auto actor = *world->inspect(body);
        const auto &unit = catalog.units.at(actor.base);
        const auto &attack = catalog.attacks.at(unit.attack);
        const auto style = weapon_style(unit, attack);
        auto neutral = actor_motion_now(*world, actor, style);
        auto gesture = neutral;
        gesture.action.gesture = {test.kind, 0, 1};
        gesture.action.gesture_time = .52;
        profiles.push_back(sample_gesture(gesture.action.gesture, gesture.action.gesture_time, catalog.visuals_content.get()));
        const auto eye_position = h.offset(actor.position, 0, CameraRig::eye_height, 0, actor.yaw);
        const RigFrame body_root{h, actor.position, h.frame(actor.position, actor.yaw)};
        const RigFrame eye_root{h, eye_position, h.frame(eye_position, actor.yaw)};
        const auto staff = unit.staff_cast
                               ? std::optional{observed_staff(h, actor.position, actor.yaw, actor, neutral.action,
                                                              style == WeaponStyle::Staff)}
                               : std::nullopt;
        for (const bool eye : {false, true}) {
            const auto &root = eye ? eye_root : body_root;
            const auto pose = [&](const ActorMotion &motion) {
                // Like the renderer, select the staff socket from the action
                // being drawn: Recover retains the released aim, which need
                // not match the neutral body's yaw or facing pitch.
                const auto mount = unit.staff_cast
                                       ? std::optional{observed_staff(h, actor.position, actor.yaw, actor, motion.action,
                                                                      style == WeaponStyle::Staff)}
                                       : std::nullopt;
                return actor_rig_pose(root, actor, unit, attack, motion, 0, eye,
                                      eye && mount ? &*mount : nullptr, actor.position);
            };
            const auto rest = pose(neutral), cast = pose(gesture);
            const double moved = h.dist(rest.skeleton[Bone::RightHand].position, cast.skeleton[Bone::RightHand].position) +
                                 h.dist(rest.skeleton[Bone::LeftHand].position, cast.skeleton[Bone::LeftHand].position);
            require(moved > .01, "each cast moves a hand in both observed views");
            auto expired = gesture;
            expired.action.gesture_time = 1;
            const auto returned = pose(expired);
            for (const auto bone : {Bone::RightHand, Bone::LeftHand}) {
                require(h.dist(rest.skeleton[bone].position, returned.skeleton[bone].position) < 1e-7,
                        "the accepted gesture returns to the existing idle pose after expiry");
                const auto &hand = cast.skeleton[bone];
                require(h.valid(hand.position), "cast hand stays on the native space");
                for (const auto axis : {hand.frame.east, hand.frame.up, hand.frame.north}) {
                    near(h.dot(hand.position, axis), 0, 2e-7, "cast wrist basis stays tangent");
                    near(h.norm(axis), 1, 2e-7, "cast wrist basis stays normalized");
                }
            }
            if (unit.has(Capability::Shield)) {
                const auto shield = [](const ActorRigPose &rig) {
                    const auto held = rig.held();
                    return std::find_if(held.begin(), held.end(), [](const HeldPiece &piece) {
                        return piece.mount == Bone::LeftHand;
                    });
                };
                const auto old_shield = shield(rest), cast_shield = shield(cast);
                require(old_shield != rest.held().end() && cast_shield != cast.held().end(),
                        "shield gesture retains the native held shield");
                require(h.dist(old_shield->pose.position, cast_shield->pose.position) < 1e-7 &&
                            h.dist(old_shield->pose.point(h, {.2, .1, 0}),
                                   cast_shield->pose.point(h, {.2, .1, 0})) < 1e-7,
                        "passive shield interception remains aligned during a gesture");
            }
            if (staff) {
                const auto held = cast.held();
                const auto gear = std::find_if(held.begin(), held.end(), [](const HeldPiece &piece) {
                    return piece.mount == Bone::RightHand;
                });
                const bool healing = style == WeaponStyle::Staff;
                const LocalPoint socket{0, healing ? staff_crystal_height : focus_crystal_height,
                                       healing ? 0 : focus_crystal_forward};
                require(gear != held.end() && h.dist(gear->pose.point(h, socket), staff->tip) < 1e-5,
                        "gesturing leaves the staff crystal on its native launch socket");
                if (test.kind == K::Radiance) {
                    auto release = gesture;
                    release.action.weapon.phase = WeaponPhase::Recover;
                    release.action.weapon.elapsed = .08;
                    release.action.weapon.yaw = actor.yaw + .24;
                    release.action.weapon.pitch = .17;
                    const auto released_staff = observed_staff(h, actor.position, actor.yaw, actor, release.action, true);
                    auto plain_release = release;
                    plain_release.action.gesture = {};
                    const auto casting = pose(release), plain = pose(plain_release);
                    const auto items = casting.held();
                    const auto crystal = std::find_if(items.begin(), items.end(), [](const HeldPiece &piece) {
                        return piece.mount == Bone::RightHand;
                    });
                    require(crystal != items.end() &&
                                h.dist(crystal->pose.point(h, socket), released_staff.tip) < 1e-5 &&
                                h.dist(casting.skeleton[Bone::RightHand].position, released_staff.grip) < 1e-5,
                            "radiance recovery keeps the grip and crystal on the released native staff");
                    require(h.dist(casting.skeleton[Bone::LeftHand].position,
                                   plain.skeleton[Bone::LeftHand].position) > .01,
                            "radiance animates the free hand during recovery");
                }
            }
        }
    }
    const auto separation = [](const GesturePose &a, const GesturePose &b) {
        double result = std::abs(a.twist - b.twist) + std::abs(a.pitch - b.pitch) + std::abs(a.bank - b.bank);
        for (const auto pair : {std::pair{a.right, b.right}, std::pair{a.left, b.left}})
            for (int i = 0; i < 3; ++i)
                result += std::abs(pair.first.offset[i] - pair.second.offset[i]) +
                          std::abs(pair.first.rotation[i] - pair.second.rotation[i]);
        return result;
    };
    for (std::size_t i = 0; i < profiles.size(); ++i)
        for (std::size_t j = i + 1; j < profiles.size(); ++j)
            require(separation(profiles[i], profiles[j]) > .001, "each accepted ability has a distinct gesture profile");

    // New casts published at the end of a fixed step do not leak backwards
    // into the earlier observed interpolation samples.
    auto world = quiet(catalog, terrain);
    const auto body = world->spawn("core:swordsman", 0, terrain.surface(h3::origin()));
    auto actor = *world->inspect(body);
    ActorTrack track;
    track.reset(*world, actor, WeaponStyle::Blade);
    world->step();
    actor.ability_gesture = {K::ShieldBash, world->time(), world->time() + .5};
    track.advance(*world, actor, WeaponStyle::Blade, actor.position);
    require(track.sample(h, actor.position, actor.position, actor.position, .5).action.gesture.kind == K::None &&
                track.sample(h, actor.position, actor.position, actor.position, 1).action.gesture.kind == K::ShieldBash,
            "gesture publication respects the fixed-step interpolation boundary");
}

void stride_and_guard(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &h = terrain.space();
    const auto body = world->spawn("core:swordsman", 0, terrain.surface(h3::origin()));
    auto actor = *world->inspect(body);
    const auto &unit = catalog.units.at(actor.base);
    const auto &attack = catalog.attacks.at(unit.attack);
    const RigFrame root{h, actor.position, h.frame(actor.position, actor.yaw)};
    auto motion = actor_motion_now(*world, actor, WeaponStyle::Blade);
    motion.hips_yaw = actor.yaw;
    motion.pace = 1.;
    for (int lifted : {0, 1}) {
        for (int i : {0, 1})
            motion.boots[i] = {root.at(i ? .17 : -.17, i == lifted ? .149 : 0., i == lifted ? .28 : -.18),
                               actor.yaw};
        const auto pose = actor_rig_pose(root, actor, unit, attack, motion, 0.);
        const auto &hip = pose.skeleton[Bone::Pelvis];
        const double load = h.dot(h.log(root.origin, hip.position), root.axes.east) * (lifted ? -1 : 1);
        require(load > .025 && load < .065, "a raised sole transfers the pelvis toward the opposing leg");
        const auto foot = lifted ? Bone::RightBoot : Bone::LeftBoot;
        require(h.dist(pose.skeleton[foot].position, motion.boots[1 - lifted].sole) < 1e-6,
                "weight transfer leaves the planted boot on its native support");
        const auto chest = pose.skeleton[Bone::Torso];
        const double twist = h.dot(root.at(chest.position).east, chest.frame.north);
        require(twist * (lifted ? 1 : -1) > .06, "shoulder line counters the leading foot");
    }
    motion = actor_motion_now(*world, actor, WeaponStyle::Blade);
    actor.guard_raise = motion.action.guard = 1.;
    require(combat_art::strike_window(motion.action.weapon, .30) == 0.,
            "a raised guard stays opaque at the sightline");
    const auto eye = root.at(0, CameraRig::eye_height, 0);
    for (const double recoil : {0., guard_impact_time}) {
        actor.shield_recoil_until = recoil;
        const auto shield = shield_pose(h, actor, actor.position, actor.yaw, 0.);
        for (const bool mirror : {false, true}) {
            auto axes = root.at(eye);
            if (mirror)
                axes.east = axes.east * -1.;
            const auto pose = actor_rig_pose({h, eye, axes}, actor, unit, attack, motion, 0., true, nullptr, actor.position);
            const auto held = pose.held();
            const auto guard = std::find_if(held.begin(), held.end(), [](const HeldPiece &p) {
                return p.mount == Bone::LeftHand && !p.segment;
            });
            require(guard != held.end() && h.dist(guard->pose.position, shield.center) < 1e-6 &&
                        h.dot(guard->pose.frame.north, shield.frame.north) > .99999 &&
                        h.dot(guard->pose.frame.up, shield.frame.up) > .99999,
                    "fully braced eye shield reaches the native plane before and after block recoil");
        }
    }
}

void gesture_blade_alignment(const Catalog &catalog, const Terrain &terrain) {
    const auto &h = terrain.space();
    for (const auto *base : {"core:swordsman", "core:infiltrator", "core:oathkeeper"}) {
        auto world = quiet(catalog, terrain);
        const auto body = world->spawn(base, 0, terrain.surface(h3::origin()));
        const auto actor = *world->inspect(body);
        const auto &unit = catalog.units.at(base);
        const auto &attack = catalog.attacks.at(unit.attack);
        const auto eye_position = h.offset(actor.position, 0, CameraRig::eye_height, 0, actor.yaw);
        const RigFrame body_root{h, actor.position, h.frame(actor.position, actor.yaw)};
        const RigFrame eye_root{h, eye_position, h.frame(eye_position, actor.yaw)};
        for (const bool left : {false, true}) {
            if (left && unit.offhand_visual.empty())
                continue;
            auto motion = actor_motion_now(*world, actor, WeaponStyle::Blade);
            auto &action = motion.action.weapon;
            action.phase = WeaponPhase::Blade;
            action.left_hand = left;
            action.thrust = attack.melee_action == MeleeAction::Thrust;
            action.overhead = attack.melee_action == MeleeAction::Overhead;
            action.yaw = actor.yaw;
            action.pitch = .08;
            action.ready_at = .9;
            action.elapsed = (blade_windup(action) + blade_follow(action)) * .5;
            require(combat_art::strike_window(action, 0.) == 0. &&
                        combat_art::strike_window(action, blade_crossing(action)) == 1. &&
                        combat_art::strike_window(action, blade_follow(action) + .17) == 0.,
                    "the foreground sightline opens at crossing and closes in recovery");
            motion.action.gesture = {AbilityKind::Vanish, 0, 1};
            motion.action.gesture_time = .52;
            const auto native = native_blade(h, actor.position, action.yaw, action.pitch, action.elapsed,
                                             action, attack.reach(actor.values), left, motion.crouch);
            for (const bool eye : {false, true}) {
                const auto rig = actor_rig_pose(eye ? eye_root : body_root, actor, unit, attack, motion, 0,
                                                eye, nullptr, actor.position);
                const auto held = rig.held();
                const auto mount = left ? Bone::LeftHand : Bone::RightHand;
                const auto blade = std::find_if(held.begin(), held.end(), [&](const HeldPiece &piece) {
                    return piece.mount == mount && piece.segment;
                });
                require(blade != held.end(), "live native strike retains its held blade");
                require(h.dist(blade->pose.point(h, {0, 0, 0}), native.grip) < 1e-6 &&
                            h.dist(blade->pose.point(h, {0, 0, 1}), native.tip) < 1e-6,
                        "gesture never displaces a live blade in either view");
            }
            if (!action.thrust) {
                const double reach = attack.reach(actor.values);
                action.contact = BladeContact::Shield;
                action.contact_at = action.elapsed;
                action.elapsed += .023;
                int emitted = 0;
                h3::Vec head{};
                double intensity = 0.;
                const auto sample = [&](h3::Vec from, h3::Vec to, double fade) {
                    require((!emitted || h.dist(head, from) < 1e-6) && fade > intensity && fade <= 1.,
                            "blade exposure forms a connected arc with a fading tail");
                    head = to;
                    intensity = fade;
                    ++emitted;
                };
                combat_art::blade_trail(h, actor.position, action, reach, motion.crouch, 6, sample);
                const auto expected = h.interpolate(native.grip, native.tip, action.overhead ? .89 : .945);
                require(emitted == 6 && intensity < 1. && h.dist(head, expected) < 1e-6,
                        "sweep stops on the native edge at the shield, even during recoil");
                action.elapsed += .05;
                combat_art::blade_trail(h, actor.position, action, reach, motion.crouch, 6, sample);
                require(emitted == 6, "sweep expires after the exposure interval");
            }
        }
    }
}

void seated_transitions(const Terrain &terrain) {
    const auto &h = terrain.space();
    Actor actor;
    actor.position = terrain.surface(h3::origin());
    const RigFrame root{h, actor.position, h.frame(actor.position)};
    const auto seat = root.at(0, .53, -.64);
    actor.activity = BuildingUse{{seat, 0, PostActivity::Sit}, -1, ActivityPhase::Enter};
    const auto frame = [&](double time) { return actor_activity_rig(root, actor, time)->skeleton; };
    const auto lowering = frame(.36);
    const auto sitting = frame(activity_duration(PostActivity::Sit, ActivityPhase::Enter));
    near(h.dist(sitting[Bone::Pelvis].position, seat), 0, 1e-6, "the seated pelvis meets the seat");
    for (auto boot : {Bone::LeftBoot, Bone::RightBoot})
        near(h.height(sitting[boot].position) - h.height(root.origin), .014, .005, "seated boots stay planted");

    actor.activity->phase = ActivityPhase::Leave;
    const auto braced = frame(.62 * .25);
    const auto upright = frame(.62);
    const auto departure_half = frame(.62 * (.19 + .81 / 2));
    require(h.dist(braced[Bone::Pelvis].position, seat) > .18, "standing begins by shifting weight forward");
    require(h.dist(lowering[Bone::RightHand].position, departure_half[Bone::RightHand].position) > .025,
            "the rising hand braces differently from the lowering hand at the same pose weight");
    near(h.dist(upright[Bone::Pelvis].position, root.at(0, .92, 0)), 0, 1e-6, "standing returns to the feet");
}

void activity_gestures(const Terrain &terrain) {
    const auto &h = terrain.space();
    Actor actor;
    actor.position = terrain.surface(h3::origin());
    const RigFrame root{h, actor.position, h.frame(actor.position)};
    const auto pose = [&](PostActivity activity, double time) {
        actor.activity = BuildingUse{{root.origin, 0, activity}};
        return *actor_activity_rig(root, actor, time);
    };
    const auto has_prop = [](const ActorRigPose &rig, std::string_view id) {
        return std::any_of(rig.held().begin(), rig.held().end(), [&](const auto &piece) { return piece.visual == id; });
    };
    const auto hand_motion = [&](const ActorRigPose &earlier, const ActorRigPose &later, Bone hand) {
        return h.dist(earlier.skeleton[hand].position, later.skeleton[hand].position);
    };
    const auto reading = pose(PostActivity::Read, .9), turning = pose(PostActivity::Read, 3.2);
    require(!has_prop(reading, "core:amenity_ledger_page") && has_prop(turning, "core:amenity_ledger_page") &&
            hand_motion(reading, turning, Bone::LeftHand) > .2, "the free hand crosses the ledger and turns a page");
    const auto raised = pose(PostActivity::Smith, 2.79), struck = pose(PostActivity::Smith, 3.12);
    require(has_prop(raised, "core:amenity_mallet") && has_prop(struck, "core:amenity_mallet") &&
            h.height(raised.skeleton[Bone::RightHand].position) - h.height(struck.skeleton[Bone::RightHand].position) > .35,
            "the smith winds up and follows through with the hammer");
    require(hand_motion(pose(PostActivity::TendFire, .2), pose(PostActivity::TendFire, 1.5), Bone::RightHand) > .29,
            "the hearth poker reaches forward during the push");
    const auto palms_up = pose(PostActivity::Pray, 1.03), bowed = pose(PostActivity::Pray, 3.91);
    require(hand_motion(palms_up, bowed, Bone::LeftHand) > .2 &&
            h.height(palms_up.skeleton[Bone::Head].position) > h.height(bowed.skeleton[Bone::Head].position) + .07,
            "prayer opens the hands and bows the head in separate beats");
    require(has_prop(pose(PostActivity::Stock, 1.95), "core:amenity_parcel") &&
            !has_prop(pose(PostActivity::Stock, 4.12), "core:amenity_parcel"), "stocking picks up and sets down the parcel");
}

void prepared_equipment(const Catalog &catalog, const Terrain &terrain) {
    const auto &h = terrain.space();
    for (const bool arrow : {false, true}) {
        auto world = quiet(catalog, terrain);
        const auto body = world->spawn(arrow ? "core:archer" : "core:infiltrator", 0,
                                       terrain.surface(h3::origin()));
        require(static_cast<bool>(body), "prepared equipment fixture spawns its native role");
        auto actor = *world->inspect(body);
        const auto &unit = catalog.units.at(actor.base);
        const auto &attack = catalog.attacks.at(unit.attack);
        const auto style = weapon_style(unit, attack);
        if (arrow) {
            actor.primed_arrow = &catalog.abilities.at("core:concussive_shot");
            actor.primed_arrow_until = 1;
            actor.weapon.phase = WeaponPhase::Draw;
            actor.weapon.elapsed = bow_draw_time;
        } else {
            actor.primed_poison = &catalog.abilities.at("core:wound_poison");
            actor.primed_poison_until = 1;
        }
        const auto motion = actor_motion_now(*world, actor, style);
        const auto eye_position = h.offset(actor.position, 0, CameraRig::eye_height, 0, actor.yaw);
        const RigFrame body_root{h, actor.position, h.frame(actor.position, actor.yaw)};
        const RigFrame eye_root{h, eye_position, h.frame(eye_position, actor.yaw)};
        for (const bool eye : {false, true}) {
            const auto &root = eye ? eye_root : body_root;
            const auto rig = [&](double time) {
                return actor_rig_pose(root, actor, unit, attack, motion, time, eye, nullptr, actor.position);
            };
            const auto active = rig(.5), expired = rig(1);
            unsigned markers = 0;
            for (const auto &marker : active.held()) {
                if (marker.visual != "core:healing_wisp")
                    continue;
                ++markers;
                require(marker.tint.has_value(), "prepared weapon marker has its ability-specific color");
                const auto pieces = active.held();
                const auto weapon = std::find_if(pieces.begin(), pieces.end(), [&](const HeldPiece &piece) {
                    return arrow ? piece.visual == "core:rig_arrow"
                                 : piece.segment && piece.mount == marker.mount;
                });
                require(weapon != pieces.end() &&
                            h.dist(marker.pose.position, weapon->pose.point(h, {0, 0, arrow ? .37 : .60})) < 1e-6,
                        "prepared color remains anchored to the native held weapon");
            }
            require(markers == (arrow ? 1u : 2u), "the drawn arrow or both ready blades show the prepared effect");
            require(std::none_of(expired.held().begin(), expired.held().end(), [](const HeldPiece &piece) {
                        return piece.visual == "core:healing_wisp";
                    }),
                    "prepared equipment marker expires with the native state");
            actor.ability_gesture = {arrow ? AbilityKind::ConcussiveShot : AbilityKind::WoundPoison, .6, 1.1};
            const auto before = rig(.5);
            require(std::none_of(before.held().begin(), before.held().end(), [](const HeldPiece &piece) {
                        return piece.visual == "core:healing_wisp";
                    }),
                    "a newly published preparation does not appear before its simulation time");
            actor.ability_gesture = {};
        }
    }
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        auto catalog = load_catalog(root / "assets", root / "user");
        supported_boots(catalog);
        supported_wheels(load_catalog(root / "assets", {}, root / "assets" / "valley"));
        // The observer fixture keeps native terrain and body admission while
        // removing unrelated authored walls from the small-curvature worlds.
        for (auto &[id, visual] : catalog.visuals) {
            (void)id;
            visual.surfaces.clear();
            for (auto &part : visual.parts)
                part.solid = part.walkable = false;
        }
        for (double L : {8.0, 48.0, 160.0}) {
            auto recipe = catalog.maps[0];
            recipe.radius = std::min(70.0, L * 2.7);
            recipe.area_scale = 1;
            recipe.keep_ring_fraction = 0;
            recipe.keep_scale = 1;
            recipe.relief = 0;
            recipe.rivers = 0;
            recipe.keep_cellar.reset();
            recipe.buildings.clear();
            Terrain terrain(recipe, 8147, L, 17);
            cadence(catalog, terrain);
            lifecycle(catalog, terrain);
            yaw_wrap(catalog, terrain);
            stride_and_guard(catalog, terrain);
            if (L == 48) {
                bounded(catalog, terrain);
                held_bow(catalog, terrain);
                staff_sockets(catalog, terrain);
                ability_gestures(catalog, terrain);
                gesture_blade_alignment(catalog, terrain);
                seated_transitions(terrain);
                activity_gestures(terrain);
                prepared_equipment(catalog, terrain);
            }
        }
        std::cout << "PASS motion (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL motion: " << e.what() << '\n';
        return 1;
    }
}
