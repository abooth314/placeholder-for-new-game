#include "weapon_fixture.hpp"
#include "sim/world.hpp"
#include "world/structure.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>

using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void require_case(bool condition, const std::string &name, const char *message) {
    require(condition, (name + ": " + message).c_str());
}
std::unique_ptr<World> quiet(const Catalog &catalog, const Terrain &terrain, bool combat = false) {
    auto world = std::make_unique<World>(catalog, terrain, false);
    world->ai = false;
    world->reinforce_rate = 0;
    world->combat = combat;
    return world;
}
MapRecipe recorded_layout(MapRecipe recipe) {
    recipe.radius = 90;
    recipe.area_scale = 4;
    recipe.keep_scale = 1;
    recipe.keep_ring_fraction = 0;
    recipe.rolling_hills = false;
    recipe.water_level.reset(); // The captured native coordinates use the original channel grades.
    recipe.keep_cellar.reset();
    recipe.buildings.clear();
    return recipe;
}
h3::Vec local(const WorldObject &object, const h3::Space &space, double x, double y, double z) {
    return space.offset(object.position, x * object.scale, y * object.scale, z * object.scale, object.yaw);
}
void sight_parity(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const auto world = quiet(catalog, terrain);
    unsigned blocked = 0, clear = 0;
    for (const auto &keep : world->fortresses()) {
        const auto &body = keep.body;
        if (!body.enabled)
            continue;
        for (double side : {-19., -11., -4., 0., 4., 11., 19.})
            for (double height : {.2, 1.4, 2.1, 5.3, 11., 20.})
                for (double angle : {0., 1.2, 2.5}) {
                    const auto from = space.offset(body.position, side, height, -31., body.yaw + angle);
                    const auto to = space.offset(body.position, -side * .65, height - .18, 27., body.yaw + angle);
                    if (!terrain.line_of_sight(from, to))
                        continue;
                    const auto direction = space.log(from, to);
                    const int count = std::max(1, static_cast<int>(std::ceil(space.dist(from, to) / .25)));
                    bool expected = true;
                    for (int i = 1; i < count && expected; ++i) {
                        const auto point = space.exp(from, direction * (static_cast<double>(i) / count));
                        const auto hits = [&](const WorldObject &object) {
                            return object.enabled && object_overlap(object, space, point, .035, .07);
                        };
                        expected = std::none_of(world->objects().begin(), world->objects().end(), hits) &&
                                   std::none_of(world->fortresses().begin(), world->fortresses().end(),
                                                [&](const auto &fort) { return hits(fort.body); });
                    }
                    blocked += !expected;
                    clear += expected;
                    require(world->visible_at(from, to) == expected, "clipped structure sight matches exhaustive native probes");
                }
    }
    require(blocked && clear, "structure sight parity crosses both cover and clear air");
}
h3::Vec ramp_end(const WorldObject &object, const h3::Space &space, const WalkSurface &ramp, bool upper) {
    const double direction = (ramp.rise_z < 0 ? -1 : 1) * (upper ? 1 : -1);
    const double z = ramp.center[2] + direction * (ramp.half[2] - .08);
    const double y = ramp.center[1] + ramp.rise_z * (z - ramp.center[2]);
    return space.offset(object.position, ramp.center[0], y, z, object.yaw);
}
void bounded_step(World &world, Handle body, const h3::Space &space) {
    const auto before = world.inspect(body);
    require(before != nullptr, "walking fixture retains a live native body");
    const auto point = before->position;
    const double budget = before->values.effective(Value::MoveSpeed) * limits::step;
    world.step();
    const auto after = world.inspect(body);
    require(after && space.dist(point, after->position) <= budget + .001,
            "native floor movement never jumps farther than its physical per-tick budget");
    require(after->values.velocity <= after->values.effective(Value::MoveSpeed) + .031,
            "native floor velocity remains within actor movement envelope");
}
bool walk_player(World &world, Handle body, const h3::Space &space, h3::Vec goal, int maximum = 700) {
    for (int step = 0; step < maximum; ++step) {
        const auto actor = world.inspect(body);
        if (!actor)
            return false;
        if (space.dist(actor->position, goal) < .18) {
            world.player_intent({});
            return true;
        }
        const auto v = space.log(actor->position, goal);
        const auto f = space.frame(actor->position);
        const double east = space.dot(v, f.east), north = space.dot(v, f.north), length = std::hypot(east, north);
        if (length < 1e-7)
            return false;
        world.player_intent({east / length, north / length, false, false, {}});
        bounded_step(world, body, space);
    }
    world.player_intent({});
    return false;
}
bool walk_command(World &world, Handle body, const h3::Space &space, h3::Vec goal, int maximum = 1400) {
    world.player_intent({});
    if (!world.move_to(body, goal)) {
        std::cerr<<"Command route admission failed at tick "<<world.stats().ticks<<'\n';
        return false;
    }
    for (int step = 0; step < maximum; ++step) {
        const auto actor = world.inspect(body);
        if (!actor)
            return false;
        if (space.dist(actor->position, goal) < .55)
            return true;
        bounded_step(world, body, space);
    }
    if(const auto *a=world.inspect(body)) {
        const auto p=space.fermi(a->position),q=space.fermi(goal);
        std::cerr<<"Command travel stopped at "<<p[0]<<","<<p[1]<<","<<p[2]<<" goal "<<q[0]<<","<<q[1]<<","<<q[2]
            <<" airborne "<<a->airborne<<" moving "<<a->moving<<" route "<<a->waypoint<<"/"<<a->route.size()<<" step "<<bool(a->step_target)<<'\n';
    }
    return false;
}
void castle_walk(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto &castle = world->fortresses()[0].body;
    const auto &layout = terrain.recipe();
    require(castle.base == (layout.keep_cellar ? layout.keep_cellar->keep_visual : "core:castle") &&
                castle.walk_surfaces.size() > 2,
            "castle traversal uses the actual authored native structure");
    const auto &ramps = catalog.visuals.at(castle.base).surfaces;
    require(ramps.size() >= 2 && castle.walk_surfaces[0].rise_z != 0 && castle.walk_surfaces[1].rise_z != 0,
            "castle exposes both continuous authored stair flights");
    const auto lower = ramp_end(castle, space, castle.walk_surfaces[0], false);
    const auto first_top = ramp_end(castle, space, castle.walk_surfaces[0], true);
    const auto battlement_top = ramp_end(castle, space, castle.walk_surfaces[1], true);
    auto body = world->spawn("core:swordsman", 0, lower);
    require(body && world->teleport(body, lower) && world->possess(body),
            "native actor can stand at the exact lower authored castle stair");
    const auto initial = world->inspect(body)->position;
    require(walk_player(*world, body, space, first_top), "possessed movement climbs castle main stair");
    require(space.height(world->inspect(body)->position) - space.height(initial) > 3,
            "castle stair produces real authoritative height gain");
    require(walk_player(*world, body, space, local(castle, space, 6.5, 3.6, 0)),
            "main stair joins the upper porch continuously");
    require(walk_player(*world, body, space, local(castle, space, 0, 3.6, -1)),
            "upper porch connects to hall entrance");
    const auto hall = local(castle, space, 0, 3.6, -3.7);
    require(walk_player(*world, body, space, hall), "possessed actor enters actual upper hall through door");
    require(world->supported(world->inspect(body)->position, .58), "upper hall supplies real native support");
    require(walk_player(*world, body, space, local(castle, space, 0, 3.6, -1)) &&
                walk_player(*world, body, space, local(castle, space, 7.4, 3.6, -1)),
            "hall and porch connect to battlement stair foot");
    const auto climb = [&](h3::Vec point, const char *label) {
        if (walk_player(*world, body, space, point))
            return;
        const auto position = world->inspect(body)->position;
        const auto &axes = object_frame(castle, space);
        const auto offset = space.log(castle.position, position) * (1 / castle.scale);
        std::cerr << label << " stopped at " << space.dot(offset, axes.east) << ", " << space.dot(offset, axes.up)
                  << ", " << space.dot(offset, axes.north) << '\n';
        const auto near = space.interpolate(position, point, .12);
        std::cerr << "  clear landing " << world->position_clear(point, .58)
                  << ", support ahead " << world->walking_surface(near, position, .58).has_value() << '\n';
        for (const auto &object : world->objects())
            if (object.enabled && object_body_overlap(object, space, space.offset(near, 0, .27, 0), .58, 1.63))
                std::cerr << "near obstruction " << object.name << " " << object.base << '\n';
        for (const auto &fort : world->fortresses())
            if (object_body_overlap(fort.body, space, space.offset(near, 0, .27, 0), .58, 1.63))
                std::cerr << "near obstruction " << fort.body.name << '\n';
        require(false, label);
    };
    climb(battlement_top, "second native stair flight reaches the top tread");
    climb(local(castle, space, 6.63, 5.6, -5.7), "top tread joins the battlement landing");
    require(space.height(world->inspect(body)->position) - space.height(initial) > 4.8,
            "battlement remains on a distinct elevated floor");
    constexpr std::array wall_walk{
        std::array{8.67, -5.7}, std::array{8.67, 6.58}, std::array{-7.63, 6.58},
        std::array{-7.63, -7.34}, std::array{6.64, -7.34}, std::array{6.64, -5.61},
    };
    for (const auto &[x, z] : wall_walk) {
        const auto name = "wall walk at " + std::to_string(x) + ", " + std::to_string(z);
        climb(local(castle, space, x, 5.6, z), name.c_str());
        require_case(!world->inspect(body)->airborne, name, "the walkway stays supported through its turns");
    }
    require(walk_command(*world, body, space, lower),
            "shared native move_to finds a continuous return route down both stair flights");
    require(walk_command(*world, body, space, hall),
            "shared native move_to reaches upper hall without controller-specific floor state");
    const auto west = local(castle, space, -7.63, 5.6, 1.0);
    require(walk_command(*world, body, space, west) && !world->inspect(body)->airborne,
            "shared native move_to connects the upper hall to the far side of the wall walk");
    std::cout << "castle stairs, hall and full wall walk passed, including shared routes\n";
}
void watchtower_walk(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto found = std::find_if(world->objects().begin(), world->objects().end(),
                                    [](const WorldObject &o) { return o.base == "core:watchtower"; });
    require(found != world->objects().end(), "seeded scene contains an additional watchtower reference");
    const auto &tower = *found;
    require(tower.walk_surfaces.size() > 2 && tower.walk_surfaces[0].rise_z < 0 &&
                tower.walk_surfaces[1].rise_z > 0,
            "watchtower uses authored opposite-direction stair flights");
    const auto lower = ramp_end(tower, space, tower.walk_surfaces[0], false);
    const auto first_top = ramp_end(tower, space, tower.walk_surfaces[0], true);
    const auto second_top = ramp_end(tower, space, tower.walk_surfaces[1], true);
    auto body = world->spawn("core:swordsman", 0, lower);
    require(body && world->teleport(body, lower) && world->possess(body),
            "native actor admits watchtower lower stair endpoint");
    const double initial = space.height(world->inspect(body)->position);
    require(walk_player(*world, body, space, first_top) &&
                walk_player(*world, body, space, local(tower, space, 6.2, 3.6, -3.2)),
            "watchtower first flight joins projecting landing");
    require(walk_player(*world, body, space, local(tower, space, 0, 3.6, -3.4)) &&
                walk_player(*world, body, space, local(tower, space, -6.2, 3.6, -3.2)),
            "watchtower middle deck connects both stair landings around physical posts");
    auto upper_leg = [&](h3::Vec goal, const char *name) {
        if (walk_player(*world, body, space, goal))
            return true;
        if (const auto *actor = world->inspect(body)) {
            const auto frame = space.frame(tower.position, tower.yaw);
            const auto point = space.log(tower.position, actor->position);
            const auto destination = space.log(tower.position, goal);
            const auto toward = space.log(actor->position, goal);
            const auto native_frame = space.frame(actor->position);
            const double east = h3::dot(toward, native_frame.east);
            const double north = h3::dot(toward, native_frame.north);
            const double norm = std::max(1e-8, std::hypot(east, north));
            const auto desired = space.exp(actor->position, native_frame.east * (.08 * east / norm) +
                                                                native_frame.north * (.08 * north / norm));
            const auto probe = world->walking_surface(desired, actor->position, .6);
            const auto authored = structure_supports(tower, space, desired);
            const auto nearest =
                std::min_element(authored.begin(), authored.end(), [&](h3::Vec a, h3::Vec b) {
                    return space.dist(a, actor->position) < space.dist(b, actor->position);
                });
            const h3::Vec *collision_probe = probe                       ? &*probe
                                             : nearest == authored.end() ? nullptr
                                                                         : &*nearest;
            std::cerr << "watchtower failed leg " << name << " at local (" << h3::dot(point, frame.east)
                      << ',' << h3::dot(point, frame.up) << ',' << h3::dot(point, frame.north) << ") goal ("
                      << h3::dot(destination, frame.east) << ',' << h3::dot(destination, frame.up) << ','
                      << h3::dot(destination, frame.north)
                      << ") supported=" << world->supported(actor->position, .6)
                      << " probeSupport=" << static_cast<bool>(probe)
                      << " probeClear=" << (probe && world->position_clear(*probe, .6, body))
                      << " authoredSupports=" << authored.size() << " blocking tower collider indices:";
            if (collision_probe)
                for (std::size_t i = 0; i < tower.colliders.size(); ++i) {
                    auto isolated = tower;
                    isolated.colliders = {tower.colliders[i]};
                    if (object_overlap(isolated, space, space.offset(*collision_probe, 0, .34, 0), .6, 1.46))
                        std::cerr << ' ' << i;
                }
            std::cerr << '\n';
        }
        return false;
    };
    require(upper_leg(second_top, "second flight") &&
                upper_leg(local(tower, space, -6.2, 7.2, 4.4), "upper landing") &&
                upper_leg(local(tower, space, -3.20, 7.2, 5.1), "balcony corner") &&
                upper_leg(local(tower, space, -3.20, 7.2, 3.75), "upper deck opening"),
            "watchtower second flight and balcony enter top deck through real opening");
    require(space.height(world->inspect(body)->position) - initial > 6.6,
            "watchtower actor actually occupies the upper storey");
    std::cout << "watchtower flights and elevated deck passed\n";
}
void wall_arrow(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain, true);
    const auto &space = terrain.space();
    const auto &archer = catalog.units.at("core:archer");
    const auto &swordsman = catalog.units.at("core:swordsman");
    const auto fort = std::find_if(world->fortresses().begin(), world->fortresses().end(), [&](const auto &f) {
        const auto at = [&](double z) { return terrain.surface(local(f.body, space, 3.6, 0, z)); };
        return world->position_clear(at(16), archer.radius) && world->position_clear(at(10.8), swordsman.radius) &&
               world->position_clear(at(7), swordsman.radius);
    });
    require(fort != world->fortresses().end(), "at least one castle has a clear firing lane and dodge destination");
    const auto &castle = fort->body;
    auto ground = [&](double x, double z) { return terrain.surface(local(castle, space, x, 0, z)); };
    const auto bow = world->spawn("core:archer", 0, ground(3.6, 16));
    const auto target = world->spawn("core:swordsman", 1, ground(3.6, 10.8));
    require(bow && target && world->teleport(bow, ground(3.6, 16)) &&
                world->teleport(target, ground(3.6, 10.8)) && world->possess(bow),
            "physical wall-shot fixture admits clear archer and target in front of wall");
    require(world->set_relation(0, 1, -1), "physical wall shot uses normal native faction eligibility");
    for (int step = 0; step < 20; ++step)
        world->step();
    const double health = world->inspect(target)->values.health();
    require(test::launch(*world, bow, target),
            "native arrow launches toward a visible actor before its dodge");
    require(world->teleport(target, ground(3.6, 7)),
            "target moves behind a solid wall after launch, preserving projectile history");
    const auto before = world->queries().projectile_structure_narrow;
    for (int step = 0; step < 100 && !world->projectiles().empty(); ++step)
        world->step();
    require(world->inspect(target) && world->inspect(target)->values.health() == health &&
                world->stats().hits == 0,
            "physical castle wall prevents a live arrow damaging actor behind it");
    require(!world->remnants().empty() && world->queries().projectile_structure_narrow > before,
            "wall contact is observed by real narrow phase and leaves a native arrow remnant");
    const double radius = catalog.attacks.at(archer.attack).projectile_radius;
    require(std::any_of(world->events().begin(), world->events().end(), [&](const BattleEvent &event) {
                return event.cue == "arrow-hit-stone" && object_overlap(castle, space, event.position, radius, 2 * radius);
            }),
            "the native arrow impact is on the stone castle wall");
    const auto &lodged = world->remnants().back();
    require(lodged.attachment && lodged.attachment->owner == castle.handle &&
                lodged.attachment->part == ArrowPart::Structure && !lodged.fall_speed,
            "the shaft retains its attachment to the struck wall");
    const double wall_height = space.height(lodged.position);
    const auto impact = lodged.position;
    require(world->kill(castle.handle), "wall fixture removes the keep through its normal ruined lifecycle");
    world->step();
    const auto &falling = world->remnants().back();
    if (fort->ruin_prop && object_overlap(world->objects()[*fort->ruin_prop], space, impact, radius, 2 * radius)) {
        require(falling.attachment && falling.attachment->owner == world->objects()[*fort->ruin_prop].handle &&
                    !falling.fall_speed,
                "a shaft leaving the destroyed wall can strike the solid rubble immediately");
    } else
        require(!falling.attachment && falling.fall_speed && *falling.fall_speed > 0 &&
                    space.height(falling.position) < wall_height,
                "a shaft above the ruins loses the destroyed wall and starts to fall");
    std::cout << "wall collision protected target and retained impact remnant\n";
}
void projectile_cover(const Catalog &catalog, const Terrain &terrain) {
    const std::array<const char *, 3> roles{"core:archer", "core:catapult", "core:arcanist"};
    for (const std::string role : roles) {
        auto world = quiet(catalog, terrain, true);
        const auto &space = terrain.space();
        const auto &castle = world->fortresses()[0].body;
        const auto &unit = catalog.units.at(role);
        const auto &attack = catalog.attacks.at(unit.attack);
        auto ground = [&](double x, double z) { return terrain.surface(local(castle, space, x, 0, z)); };
        const auto source_point = ground(3.6, unit.has(Capability::Siege) ? 21 : 16);
        const double wall_margin = 1.55 / castle.scale;
        const auto visible_point = ground(3.6, 9 + wall_margin);
        const auto protected_point = ground(3.6, 9 - wall_margin);
        const auto source = world->spawn(role, 0, source_point);
        const auto target = world->spawn("core:swordsman", 1, visible_point);
        require_case(source && target && world->teleport(source, source_point) &&
                         world->teleport(target, visible_point) && world->possess(source),
                     role, "real projectile fixture admits authored shooter and visible enemy");
        require_case(world->set_relation(0, 1, -1), role, "projectile fixture uses native enemy relation");
        for (int step = 0; step < 20; ++step)
            world->step();
        const double health = world->inspect(target)->values.health();
        const double mana = world->inspect(source)->values.mana();
        require_case(test::launch(*world, source, target) && world->projectiles().size() == 1, role,
                     "actual attack capability launches one native projectile");
        const auto launched = world->projectiles().back();
        require_case(launched.visual == attack.projectile_visual &&
                         std::abs(launched.radius - attack.projectile_radius) < 1e-10 &&
                         launched.magical == attack.magical && launched.siege == unit.has(Capability::Siege),
                     role,
                     "native projectile publishes its authored appearance and physical collision radius");
        require_case(std::abs(world->inspect(source)->values.mana() - (mana - attack.mana_cost)) < 1e-8, role,
                     "admitted cast pays its actual native mana cost exactly once");
        require_case(world->teleport(target, protected_point), role,
                     "target dodges behind the solid wall after launch");
        const auto before = world->queries().projectile_structure_narrow;
        std::optional<ProjectileRemnant> impact;
        std::optional<h3::Vec> stone_impact;
        for (int step = 0; step < 150 && !world->projectiles().empty(); ++step) {
            world->step();
            if (!world->remnants().empty())
                impact = world->remnants().back();
            if (unit.has(Capability::Siege) && world->stats().rolling_stones) {
                for (const auto &event : world->events())
                    if (event.kind == Feedback::Stone)
                        stone_impact = event.position;
                break;
            }
        }
        require_case(unit.has(Capability::Siege) ? stone_impact.has_value()
                                               : world->projectiles().empty() && impact.has_value(),
                     role, "physical projectile contact leaves native impact state");
        require_case(world->inspect(target) && world->inspect(target)->values.health() == health &&
                         world->stats().hits == 0,
                     role, "castle cover prevents a dodged projectile or splash damaging the protected body");
        if (unit.has(Capability::Siege)) {
            require_case(world->projectiles().front().visual == attack.projectile_visual &&
                             world->projectiles().front().stone.has_value(),
                         role, "physical stone preserves its authored appearance on impact");
            // A stone may land at its original aim before reaching the wall. The
            // victim remains inside splash range, so zero damage tests cover/LOS.
            const double exposure =
                space.dist(*stone_impact, space.offset(world->inspect(target)->position, 0, .9, 0));
            require_case(attack.splash > 0 && exposure < attack.splash, role,
                         "protected target is close enough to be exposed to the real stone splash");
        } else {
            require_case(impact->visual == attack.projectile_visual && impact->magical == attack.magical,
                         role, "impact remnant preserves the real projectile kind for presentation");
            const auto contact =
                attack.magical ? impact->position : space.exp(impact->position, impact->direction * .48);
            require_case(world->queries().projectile_structure_narrow > before &&
                             object_overlap(castle, space, contact, launched.radius, launched.radius * 2),
                         role, "native narrow phase reports an impact against actual solid castle geometry");
        }
        std::cout << role << " physical cover and impact kind passed\n";
    }
}
void elevated_projectiles(const Catalog &catalog, const Terrain &terrain) {
    const std::array<const char *, 3> roles{"core:archer", "core:catapult", "core:arcanist"};
    for (const std::string role : roles) {
        auto world = quiet(catalog, terrain, true);
        const auto &space = terrain.space();
        const auto &castle = world->fortresses()[0].body;
        const auto &unit = catalog.units.at(role);
        const auto &attack = catalog.attacks.at(unit.attack);
        const double lateral = unit.has(Capability::Siege) ? 2.8 / castle.scale : 3.;
        const auto source_point = local(castle, space, -lateral, 3.6, -4.2);
        const auto target_point = local(castle, space, lateral, 3.6, -4.2);
        const auto source = world->spawn(role, 0);
        const auto target = world->spawn("core:archer", 1); // Isolate body contact from shield interception.
        require_case(source && target && world->teleport(source, source_point) &&
                         world->teleport(target, target_point) && world->possess(source),
                     role, "both native bodies occupy the real upper hall floor");
        require_case(world->set_relation(0, 1, -1), role, "upper-floor target uses normal enemy eligibility");
        for (int step = 0; step < 20; ++step)
            world->step();
        require_case(space.dist(world->inspect(source)->position, source_point) < .03 &&
                         space.dist(world->inspect(target)->position, target_point) < .03,
                     role, "stationary upper-floor actors retain authoritative support before firing");
        const double health = world->inspect(target)->values.health();
        const double mana = world->inspect(source)->values.mana();
        if (unit.has(Capability::Siege)) {
            require_case(!world->use_primary(source, target) && world->stats().shots == 0 &&
                             world->inspect(source)->values.mana() == mana,
                         role, "upper-floor short aim respects the authored siege minimum");
            continue;
        }
        require_case(test::launch(*world, source, target) && world->projectiles().size() == 1, role,
                     "upper-floor native actor launches through its actual projectile capability");
        const auto launched = world->projectiles().back();
        const auto aimed = space.offset(world->inspect(target)->position, 0, unit.has(Capability::Siege) ? .15 : 1.0, 0);
        if (launched.trajectory == Trajectory::Geodesic) {
            const double t = space.dist(launched.launch, aimed) / h3::norm(launched.flight);
            require_case(t <= 1 && space.dist(space.exp(launched.launch, launched.flight * t), aimed) < .02,
                         role, "straight flight passes through the actual elevated aim point");
        } else {
            const double t = space.dist(launched.from_base, space.ground(aimed)) / space.norm(launched.flight);
            const double height = std::lerp(launched.from_height, launched.to_height, t) +
                                  4 * launched.arc * t * (1 - t);
            require_case(t <= 1 && std::abs(height - space.height(aimed)) < .02,
                         role, "stationary aim stays on the upper floor");
        }
        const double paid_mana = world->inspect(source)->values.mana();
        require_case(std::abs(paid_mana - (mana - attack.mana_cost)) < 1e-8, role,
                     "elevated successful cast charges only the authored native mana cost");
        const auto shots = world->stats().shots;
        require_case(!world->use_primary(source, target) && world->stats().shots == shots &&
                         world->inspect(source)->values.mana() == paid_mana,
                     role, "cooldown retry cannot create another projectile or spend more mana");
        for (int step = 0; step < 150 && !world->projectiles().empty(); ++step)
            world->step();
        require_case(world->projectiles().empty() && world->inspect(target) &&
                         world->inspect(target)->values.health() < health && world->stats().hits > 0 &&
                         world->stats().shots == 1,
                     role, "actual upper-floor projectile reaches and damages the stationary native body");
        require_case(space.dist(world->inspect(source)->position, source_point) < .03 &&
                         space.dist(world->inspect(target)->position, target_point) < .03,
                     role, "projectile resolution preserves both elevated actor positions");
        std::cout << role << " elevated aim, hit and resource accounting passed\n";
    }
}
void elevated_healing(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain, true);
    const auto &space = terrain.space();
    const auto &castle = world->fortresses()[0].body;
    const auto source_point = local(castle, space, -3, 3.6, -4.2);
    const auto patient_point = local(castle, space, 3, 3.6, -4.2);
    const auto healer = world->spawn("core:cleric", 0);
    const auto patient = world->spawn("core:swordsman", 0);
    require(healer && patient && world->teleport(healer, source_point) &&
                world->teleport(patient, patient_point) && world->possess(healer),
            "native healing fixture places caster and ally on the real upper floor");
    for (int step = 0; step < 20; ++step)
        world->step();
    require(world->damage_actor(patient, 30), "healing fixture injures an eligible living ally");
    const auto &attack = catalog.attacks.at(catalog.units.at("core:cleric").attack);
    const double before = world->inspect(patient)->values.health();
    const double mana = world->inspect(healer)->values.mana();
    const auto links = world->healing_links().size();
    require(world->use_primary(healer, patient) && world->inspect(patient)->values.health() > before &&
                world->stats().heals == 1 && world->healing_links().size() == links + 1,
            "successful native healing publishes health gain and exactly one source-target link");
    const auto &link = world->healing_links().back();
    const auto &caster = *world->inspect(healer);
    const auto emitter = staff_cast_pose(space, caster.position, caster.yaw, staff_pitch(caster, caster.weapon), true);
    const auto recipient = space.offset(world->inspect(patient)->position, 0, .9, 0);
    require(h3::valid(link.from) && h3::valid(link.to) && link.life > 0 && link.age == 0 &&
                space.dist(link.from, emitter.tip) < 1e-5 && space.dist(link.to, recipient) < 1e-5,
            "healing presentation link connects the elevated caster's native crystal to the recipient's chest");
    const double paid = world->inspect(healer)->values.mana();
    require(std::abs(paid - (mana - attack.mana_cost)) < 1e-8,
            "successful healing pays the native caster mana cost once");
    const double healed = world->inspect(patient)->values.health();
    require(healed < world->inspect(patient)->values.effective(Value::MaxHealth),
            "cooldown rejection is tested while the patient still needs healing");
    require(!world->use_primary(healer, patient) && world->healing_links().size() == links + 1 &&
                world->stats().heals == 1 && world->inspect(patient)->values.health() == healed &&
                world->inspect(healer)->values.mana() == paid,
            "cooldown rejection adds no healing link, health or mana charge");
    require(world->restore_value(patient, Value::HealthCurrent, 1000),
            "native fixture fills the patient through validated health restoration");
    for (int step = 0; step < static_cast<int>(std::ceil(attack.cooldown / limits::step)) + 2; ++step)
        world->step();
    require(world->inspect(healer)->cooldown == 0 && world->healing_links().empty(),
            "healing cooldown and temporary presentation link expire independently");
    const double full_mana = world->inspect(healer)->values.mana();
    const double full_health = world->inspect(patient)->values.health();
    require(!world->use_primary(healer, patient) && world->healing_links().empty() &&
                world->stats().heals == 1 && world->inspect(patient)->values.health() == full_health &&
                world->inspect(healer)->values.mana() == full_mana,
            "a ready cast on a full-health patient adds no effect, link or resource charge");
    std::cout << "elevated healing, native links and rejected cast accounting passed\n";
}
void generated_goal_admission(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain, false, 160, std::nullopt, false);
    world->reinforce_rate = 0;
    world->combat = false;
    require(world->set_preset("core:peace"), "formation fixture uses native noncombat diplomacy");
    const auto &space = terrain.space();
    const auto &castle = world->fortresses()[0].body;
    std::vector<Handle> actors;
    for (int i = 0; i < 5; ++i) {
        const auto body = world->spawn("core:cleric", 0, local(castle, space, 0, 0, 4));
        require(static_cast<bool>(body), "formation fixture deploys a real native company");
        actors.push_back(body);
    }
    for (int step = 0; step < 20; ++step)
        world->step();
    unsigned repaired = 0;
    for (const auto body : actors) {
        const auto *actor = world->inspect(body);
        require(actor && actor->path_request, "native AI publishes a real formation route request");
        const double radius = catalog.units.at(actor->base).radius;
        require(world->supported(actor->move_goal, radius) &&
                    world->position_clear(actor->move_goal, radius, body),
                "admitted native formation destinations have support and body clearance");
        if (object_overlap(castle, space, space.offset(*actor->path_request, 0, radius * .5 + .04, 0), radius,
                           1.8 - radius * .5 - .04)) {
            require(space.dist(*actor->path_request, actor->move_goal) > .1 &&
                        space.dist(*actor->path_request, actor->move_goal) <= 5.1,
                    "blocked generated formation endpoint is repaired locally rather than ignored");
            require(std::abs((space.height(actor->move_goal) - terrain.height(actor->move_goal)) -
                             (space.height(*actor->path_request) - terrain.height(*actor->path_request))) <
                        .3,
                    "formation repair preserves the intended ground or elevated storey");
            ++repaired;
        }
    }
    require(repaired > 0, "fixture actually exercises native offsets landing inside solid castle walls");
    require(world->stats().path_failures == 0,
            "repairable formation goals do not become repeated failed graph searches");
    std::cout << "locally admitted blocked formation requests=" << repaired << '\n';
}
void caster_ridge(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain, true);
    const auto &space = terrain.space();
    const h3::Vec beginning{1.1342516279791437, .4008227219081739, .09254157140259223,
                            .34249665507534455};
    const auto healer = world->spawn("core:cleric", 0, beginning);
    require(healer && world->teleport(healer, beginning),
            "ridge chase starts at the actual cold-profile healer coordinate");
    const auto &attack = catalog.attacks.at(catalog.units.at("core:cleric").attack);
    const int home = world->inspect(healer)->navigation_component;
    std::optional<h3::Vec> patient_point;
    for (const auto &node : terrain.nodes()) {
        const double distance = space.dist(beginning, node.point);
        if (distance <= attack.range + 1 || distance > 29 || !node.sample.walkable ||
            terrain.component(terrain.nearest(node.point)) != home ||
            !world->position_clear(node.point, .58))
            continue;
        const auto approach = terrain.surface(
            space.interpolate(node.point, beginning, attack.range * .7 / distance));
        const int connector = terrain.nearest(approach);
        if (terrain.legal(approach) &&
            !terrain.segment_legal(approach, terrain.nodes()[connector].point)) {
            patient_point = node.point;
            break;
        }
    }
    require(patient_point.has_value(),
            "real connected patient produces a legal but isolated preferred healing ridge point");
    const auto patient = world->spawn("core:swordsman", 0, *patient_point);
    require(patient && world->teleport(patient, *patient_point) && world->set_ai(patient, false) &&
                world->damage_actor(patient, 50),
            "ridge chase uses a real injured stationary native ally");
    world->ai = true;
    for (int step = 0; step < 650 && world->stats().heals == 0; ++step)
        bounded_step(*world, healer, space);
    require(world->stats().heals > 0,
            "healer routes around the isolated preferred point and actually reaches native cast range");
    require(world->stats().path_failures == 0,
            "an isolated generated range offset does not create a failed native route");
    std::cout << "native ridge chase healed after " << world->stats().ticks << " ticks\n";
}
void river_heavy(const Catalog &catalog) {
    Terrain terrain(recorded_layout(catalog.maps.at(1)), 8147);
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const h3::Vec beginning{1.518650667496168, -.31438375682971514, .08423337555293968,
                            -1.0956128156292937};
    const h3::Vec goal{1.3940931213514907, -.37638816726974583, .07501521204442499,
                       -.8923005639921975};
    const auto body = world->spawn("core:catapult", 3, beginning);
    require(body && world->teleport(body, beginning) && world->possess(body),
            "heavy river fixture restores the exact recorded native catapult pose");
    const bool admitted = world->move_to(body, goal);
    if (!admitted) {
        const auto &failure = world->path_failure_details().back();
        std::cout << "heavy river reason=" << failure.reason << " reached="
                  << failure.search.reached_nodes << '/' << failure.search.graph_nodes << '\n';
        const auto fort = std::min_element(world->fortresses().begin(), world->fortresses().end(),
                                           [&](const auto &a, const auto &b) {
                                               return space.dist(a.position, beginning) <
                                                      space.dist(b.position, beginning);
                                           });
        const auto &frame = object_frame(fort->body, space);
        auto describe = [&](const char *label, h3::Vec point) {
            const auto v = space.log(fort->position, point);
            std::cout << label << " local=" << h3::dot(v, frame.east) << ',' << h3::dot(v, frame.up)
                      << ',' << h3::dot(v, frame.north) << '\n';
        };
        describe("source", beginning);
        describe("goal", goal);
        for (const auto point : failure.search.closest_reached)
            describe("closest", point);
        bool control = true;
        for (const auto offset : {std::array<double, 2>{-6.6, 7.1}, {0, 7.1}, {0, 12.}}) {
            const auto nominal = local(fort->body, space, offset[0], 0, offset[1]);
            const auto destination = world->walking_surface(nominal, nominal, 1.2);
            const bool passed = destination && walk_player(*world, body, space, *destination, 650);
            std::cout << "heavy physical leg=" << offset[0] << ',' << offset[1] << " passed=" << passed
                      << '\n';
            if (!passed) {
                describe("blocked", world->inspect(body)->position);
                control = false;
                break;
            }
        }
        std::cout << "heavy exits physically=" << control << " outside route="
                  << world->move_to(body, goal) << '\n';
        for (const auto &object : world->objects())
            if (space.dist(object.position, goal) < 15) {
                std::cout << "nearby " << object.base << ' ';
                describe("object", object.position);
            }
        for (const auto offset : {std::array<double, 2>{0., 15.}, {-13., 15.}, {-13., 7.1}}) {
            const auto destination = terrain.surface(local(fort->body, space, offset[0], 0, offset[1]));
            const bool passed = walk_player(*world, body, space, destination, 650);
            std::cout << "heavy outer physical leg=" << offset[0] << ',' << offset[1]
                      << " passed=" << passed << '\n';
            if (!passed) {
                describe("outer blocked", world->inspect(body)->position);
                const auto p = world->inspect(body)->position;
                const auto v = space.log(p, destination);
                const auto ahead = space.exp(p, v * (.2 / h3::norm(v)));
                std::cout << "ahead terrainlegal=" << terrain.legal(ahead)
                          << " bodyclear=" << world->position_clear(terrain.surface(ahead), 1.2, body)
                          << " walking=" << world->walking_surface(ahead, p, 1.2).has_value() << '\n';
                break;
            }
        }
        std::cout << "heavy goal physical=" << walk_player(*world, body, space, goal, 650) << '\n';
        describe("final", world->inspect(body)->position);
        const WorldObject *bridge = nullptr;
        for (const auto &object : world->objects())
            if (object.base == "core:bridge" &&
                (!bridge || space.dist(object.position, goal) < space.dist(bridge->position, goal)))
                bridge = &object;
        if (bridge) {
            const auto start = terrain.surface(local(*bridge, space, 0, 0, -5));
            const auto finish = terrain.surface(local(*bridge, space, 0, 0, 5));
            const bool placed = world->teleport(body, start);
            std::cout << "heavy bridge placed=" << placed;
            if (placed) {
                std::cout << " sampled-cross=" << world->move_to(body, finish)
                          << " physical-cross=" << walk_player(*world, body, space, finish, 650);
            }
            std::cout << '\n';
        }
        for (double direction : {-1., 1.}) {
            require(world->teleport(body, goal), "heavy pocket control restores exact destination");
            for (double z : {7.1, 0., -7., -12., 12., 17.}) {
                if ((z - 7.1) * direction < -.01)
                    continue;
                const auto destination = terrain.surface(local(fort->body, space, -11.1, 0, z));
                const bool passed = walk_player(*world, body, space, destination, 650);
                std::cout << "heavy pocket exit direction=" << direction << " z=" << z
                          << " passed=" << passed << '\n';
                if (!passed) {
                    describe("pocket blocked", world->inspect(body)->position);
                    break;
                }
            }
        }
    }
    require(admitted, "native graph admits the actual physically reachable heavy river route");
    require(walk_command(*world, body, space, goal, 1400),
            "the sampled heavy river route executes within native body and movement rules");
    require(world->stats().path_failures == 0, "the real heavy river route retains zero failures");
}
void unreachable_route(const Catalog &catalog, const Terrain &terrain) {
    auto enclosed = catalog;
    const auto &layout = terrain.recipe();
    auto &recipe = enclosed.visuals.at(layout.keep_cellar ? layout.keep_cellar->keep_visual : "core:castle");
    for (float z : {-9.f, 9.f}) {
        PartRecipe gate{};
        gate.primitive = Primitive::Box;
        gate.center = {0, 2.8f, z};
        gate.size = {5.2f, 5.6f, 1};
        gate.color = {.5f, .5f, .5f};
        gate.solid = true;
        recipe.parts.push_back(gate);
    }
    auto world = quiet(enclosed, terrain);
    const auto &space = terrain.space();
    const auto &castle = world->fortresses()[0].body;
    const auto inside = local(castle, space, 0, 0, 4);
    const auto body = world->spawn("core:swordsman", 0, inside);
    require(body && world->teleport(body, inside),
            "sealed-gate fixture starts on admitted courtyard support");
    const auto blocked = local(castle, space, 0, 0, 9);
    require(!world->move_to(body, blocked) && !world->inspect(body)->moving,
            "explicit movement rejects a solid destination without repairing or changing its floor");
    const auto outside = terrain.surface(local(castle, space, 0, 0, 15));
    require(world->supported(outside, .58) && world->position_clear(outside, .58, body),
            "unreachable fixture destination is valid clear supported ground beyond the sealed gates");
    const auto failures = world->stats().path_failures;
    const auto searches = world->stats().paths;
    require(!world->move_to(body, outside) && !world->inspect(body)->moving &&
                world->stats().paths == searches + 1 && world->stats().path_failures == failures + 1,
            "a genuinely disconnected walking route still rejects and records its failed search");
    std::cout << "sealed-gate route retained genuine failure accounting\n";
}
void populated_navigation(const Catalog &catalog, const Terrain &terrain) {
    auto world = std::make_unique<World>(catalog, terrain);
    world->reinforce_rate = 0;
    world->combat = false;
    const auto &space = terrain.space();
    std::vector<std::pair<Handle, h3::Vec>> initial;
    for (const auto body : world->actors())
        initial.push_back({body, world->inspect(body)->position});
    require(initial.size() >= default_faction_count * 16,
            "navigation load fixture uses the populated shipped five-faction armies");
    for (int step = 0; step < 240; ++step)
        world->step();
    unsigned progressed = 0;
    for (const auto &[body, origin] : initial)
        if (const auto *actor = world->inspect(body); actor && space.dist(origin, actor->position) > 5)
            ++progressed;
    std::cout << "populated AI route searches=" << world->stats().paths
              << " failures=" << world->stats().path_failures
              << " structure narrow=" << world->queries().structure_narrow << " progressed=" << progressed
              << '/' << initial.size() << '\n';
    require(progressed >= initial.size() / 2,
            "ordinary native AI armies actually advance instead of stopping at invalid formation goals");
    require(world->stats().path_failures < default_faction_count * 4,
            "shipped formation admission avoids the repeated blocked-goal failure storm");
    require(world->queries().structure_narrow < 600000,
            "eight seconds of formation navigation stays below the previous million-query regression");
    require(world->stats().cpu.terrain_nodes_reused > 0 && world->stats().cpu.terrain_edges_reused > 0,
            "native army navigation reuses certified open terrain while structure routes stay validated");
}
void populated_spawn_levels(const Catalog &catalog) {
    std::vector<std::string> units;
    for (const auto &[id, unit] : catalog.units)
        if (unit.spawn && unit.reinforce && unit.weight > 0)
            units.push_back(id);
    require(!units.empty(), "population floor fixture uses actual authored reinforcement roles");
    for (std::size_t map = 0; map < std::min<std::size_t>(2, catalog.maps.size()); ++map) {
        Terrain terrain(catalog.maps[map], 8147);
        auto world = std::make_unique<World>(catalog, terrain, true, 240);
        world->reinforce_rate = 0;
        for (int faction = 0; faction < static_cast<int>(default_faction_count); ++faction)
            for (unsigned i = world->factions()[faction].alive; i < 240 / default_faction_count; ++i)
                require(static_cast<bool>(world->spawn(units[i % units.size()], faction)),
                        "native population can still fill all 240 slots on both actual maps");
        require(world->population() == 240, "same-level spawn admission retains requested army capacity");
        for (const auto handle : world->actors()) {
            const auto *actor = world->inspect(handle);
            if (actor->role == ActorRole::Animal)
                continue;
            const double level = terrain.space().height(actor->position) - terrain.height(actor->position);
            require(std::abs(level) < .3 &&
                        world->supported(actor->position, catalog.units.at(actor->base).radius),
                    "implicit army deployment starts on real ground support, never a jump-only platform");
            const int connector = terrain.nearest(actor->position);
            require(terrain.component(connector) == terrain.component(terrain.homes()[actor->faction]) &&
                        terrain.segment_legal(actor->position, terrain.nodes()[connector].point),
                    "every deployed ground body has a real native connector to its home terrain graph");
        }
        std::cout << catalog.maps[map].id << " admitted 240 supported ground-storey army bodies\n";
    }
}
void spawn_connectors(const Catalog &catalog, const Terrain &terrain) {
    const auto &space = terrain.space();
    const auto peak = terrain.surface(space.from_fermi(13, 16, 0));
    const int home = terrain.component(terrain.homes()[0]);
    const int nearest = terrain.nearest(peak, home);
    require(terrain.legal(peak) && terrain.component(nearest) == home,
            "ridge fixture is legal ground whose nearest connected node belongs to the home graph");
    require(!terrain.segment_legal(peak, terrain.nodes()[nearest].point),
            "the nearest-node label does not make the isolated legal ridge peak physically connected");
    auto world = quiet(catalog, terrain);
    const auto body = world->spawn("core:swordsman", 0, peak);
    require(static_cast<bool>(body), "spawn admission still finds a real body near an isolated legal point");
    const auto placed = world->inspect(body)->position;
    const int admitted = terrain.nearest(placed);
    require(terrain.component(admitted) == home &&
                terrain.segment_legal(placed, terrain.nodes()[admitted].point),
            "ground-storey spawn admission places the body on an actual connected native approach");
    const auto upper = local(world->fortresses()[0].body, space, 0, 3.6, -3.2);
    const auto elevated = world->spawn("core:swordsman", 0, upper);
    require(elevated && space.dist(world->inspect(elevated)->position, upper) < 1e-5 &&
                world->supported(world->inspect(elevated)->position, .58),
            "an explicit supported upper-floor spawn retains its requested storey and native location");
    std::cout
        << "isolated ridge placement repaired by native ground connector; explicit upper floor retained\n";
}
void courtyard_connectors(const Catalog &catalog, const Terrain &terrain) {
    const std::array<std::array<double, 2>, 4> starts = {
        {{-1.9644, -.8933}, {6.2827, -1.8814}, {2.8929, -7.889}, {-6.662, -5.536}}};
    for (const auto &start : starts) {
        auto world = quiet(catalog, terrain);
        const auto &space = terrain.space();
        const auto &castle = world->fortresses()[0].body;
        const auto inside = local(castle, space, start[0], 0, start[1]);
        const auto body = world->spawn("core:swordsman", 0, inside);
        require(body && world->teleport(body, inside) && world->possess(body),
                "regression actor occupies the actual narrow-courtyard failure coordinate");
        const auto outside = terrain.surface(local(castle, space, 0, 0, 16));
        require(walk_command(*world, body, space, outside),
                "native multi-connector route exits a courtyard pocket through the real gate");
        require(world->stats().path_failures == 0,
                "a nearest isolated graph connector does not make a reachable courtyard fail");
    }
    std::cout << "physical courtyard pockets reached the exterior through shared native routing\n";
}
void cross_fort_connectors(const Catalog &catalog, const Terrain &terrain) {
    // Actual failed admissions from the filled 240-actor native profile. These
    // include both leaving a narrow rear courtyard and entering another keep.
    const std::array<std::array<h3::Vec, 2>, 2> routes = {
        std::array<h3::Vec, 2>{
            h3::Vec{1.7131334974744399, -.6836900195366479, .08471140871660007, 1.2083949332019865},
            h3::Vec{1.4847129641884587, .6052557619230808, .08342981744595282, .9116345288815718}},
        std::array<h3::Vec, 2>{
            h3::Vec{1.5075729592543214, -.11985773634600376, .08356342662040667, -1.1186722058960346},
            h3::Vec{1.3746661492245948, -.8877430676601491, .08546814277649781, -.30710660073606355}}};
    for (std::size_t route_id = 0; route_id < routes.size(); ++route_id) {
        const auto &route = routes[route_id];
        auto world = quiet(catalog, terrain);
        const auto &space = terrain.space();
        const auto body = world->spawn("core:swordsman", 0, route[0]);
        require(body && world->teleport(body, route[0]) && world->possess(body),
                "cross-fort regression retains the real supported 240-actor profile coordinate");
        // The second old destination sits inside the masonry that closes
        // the east stair gap. Use the adjoining courtyard on that same route.
        const auto goal = route_id == 1 ? local(world->fortresses()[2].body, space, 4.52, 0, 7.15) : route[1];
        const auto admitted = world->move_to(body, goal);
        if (!admitted && !world->path_failure_details().empty()) {
            const auto &failure = world->path_failure_details().back();
            const auto goal_fort = std::min_element(
                world->fortresses().begin(), world->fortresses().end(), [&](const auto &a, const auto &b) {
                    return space.dist(a.position, goal) < space.dist(b.position, goal);
                });
            std::cout << "cross-fort " << route_id << " rejection=" << failure.reason
                      << " reached=" << failure.search.reached_nodes << '/' << failure.search.graph_nodes
                      << '\n';
            auto describe = [&](const char *label, h3::Vec point) {
                const WorldObject *nearest = nullptr;
                double distance = 1e9;
                auto consider = [&](const WorldObject &object) {
                    const auto d = space.dist(object.position, point);
                    if (d < distance) {
                        nearest = &object;
                        distance = d;
                    }
                };
                for (const auto &fort : world->fortresses())
                    consider(fort.body);
                for (const auto &object : world->objects())
                    consider(object);
                const auto v = space.log(nearest->position, point);
                const auto &frame = object_frame(*nearest, space);
                std::cout << label << ' ' << nearest->name << " local=" << h3::dot(v, frame.east) << ','
                          << h3::dot(v, frame.up) << ',' << h3::dot(v, frame.north);
                const auto fixed = space.log(goal_fort->position, point);
                const auto &fixed_frame = object_frame(goal_fort->body, space);
                std::cout << " goal-fort=" << h3::dot(fixed, fixed_frame.east) << ','
                          << h3::dot(fixed, fixed_frame.up) << ',' << h3::dot(fixed, fixed_frame.north)
                          << '\n';
            };
            describe("from", route[0]);
            describe("goal", goal);
            for (const auto p : failure.search.starts)
                describe("start connector", p);
            for (const auto p : failure.search.finishes)
                describe("finish connector", p);
            for (const auto p : failure.search.closest_reached)
                describe("closest reachable", p);
            for (const std::array<double, 2> offset :
                 {std::array<double, 2>{0, 7.7}, {6.5, 7.4}, {6.5, 7.7}, {7.7, 7.7}}) {
                const auto probe = local(goal_fort->body, space, offset[0], 0, offset[1]);
                const bool clear = world->supported(probe, .58) && world->teleport(body, probe);
                const bool reaches = clear && world->move_to(body, goal);
                std::cout << "probe " << offset[0] << ',' << offset[1] << " supported/clear=" << clear
                          << " admitted=" << reaches << " route=" << world->inspect(body)->route.size()
                          << '\n';
            }
        }
        require(admitted, "native graph portals admit a real route between two separate castle interiors");
        require(walk_command(*world, body, space, goal),
                "a native cross-fort command traverses both castle gates and actually reaches its goal");
        require(world->stats().path_failures == 0,
                "a cross-fort connector does not classify a reachable destination as a closed island");
    }
}
void moved_keeps(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto beginning = local(world->fortresses()[0].body, space, -6.6, 0, -5.5);
    const auto goal = local(world->fortresses()[1].body, space, 6.2, 0, -1.8);
    const auto body = world->spawn("core:swordsman", 0, beginning);
    require(body && world->teleport(body, beginning) && world->possess(body) && space.dist(beginning, goal) > 105,
            "new keep fixture uses actual interiors separated across the expanded map");
    require(walk_command(*world, body, space, goal, 2200) && world->stats().path_failures == 0,
            "relocated keeps still admit and execute a native route through both gates");
}
void wayhouse_connector(const Catalog &catalog, const Terrain &terrain, bool require_route) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const h3::Vec beginning{1.7771967695603095, .8169171764440663, .0696996860088199, 1.2191048512480482};
    const h3::Vec goal{1.5629173650304078, .6057959058135937, .08387605542744235, 1.033773097801937};
    const WorldObject *house = nullptr;
    double distance = 1e9;
    for (const auto &object : world->objects())
        if (object.base == "core:wayhouse" && space.dist(object.position, goal) < distance) {
            distance = space.dist(object.position, goal);
            house = &object;
        }
    require(house != nullptr, "large-body route fixture retains its actual authored Wayhouse");
    const auto body = world->spawn("core:catapult", 0, beginning);
    require(body && world->teleport(body, beginning) && world->possess(body),
            "large-body route fixture starts at the real supported 240-actor failure coordinate");
    const auto outside = terrain.surface(local(*house, space, 0, 0, 6));
    const auto inside = local(*house, space, 0, 0, 2.1);
    require(world->teleport(body, outside), "large body can stand on native ground outside the doorway");
    require(walk_player(*world, body, space, inside, 500),
            "the authored three-metre doorway actually admits a 2.4-metre body through native movement");
    require(walk_player(*world, body, space, goal, 500),
            "the large body can physically turn from the doorway to the real interior goal");
    std::cout << "Wayhouse physical large-body doorway and interior route passed\n";
    if (require_route) {
        require(world->teleport(body, beginning), "large route fixture restores its original outside start");
        require(walk_command(*world, body, space, goal),
                "the native graph admits and executes the physically proved large-body Wayhouse route");
        require(world->stats().path_failures == 0,
                "a narrow doorway's sparse terrain samples do not strand an actually fitting body");
    }
}
void crowd_bypass(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    world->ai = true;
    const auto &space = terrain.space();
    const auto body = world->spawn("core:swordsman", 0, terrain.surface(h3::origin()));
    require(static_cast<bool>(body), "crowd fixture creates an ordinary native AI mover");
    for (int step = 0; step < 60 && world->inspect(body)->values.velocity <= .1; ++step)
        world->step();
    const auto *actor = world->inspect(body);
    require(actor && actor->values.velocity > .1 && h3::norm(actor->velocity_tangent) > .1,
            "crowd fixture captures an actual native AI approach direction");
    const auto origin = actor->position;
    const auto delta = actor->velocity_tangent * (1.215 / h3::norm(actor->velocity_tangent));
    const auto obstacle_position = terrain.surface(space.exp(origin, delta));
    const auto obstacle = world->spawn("core:swordsman", 0, obstacle_position);
    require(obstacle && world->teleport(obstacle, obstacle_position) && world->set_ai(obstacle, false),
            "a separate native body holds the near-contact position ahead of the moving army member");
    double moved = 0;
    for (int step = 0; step < 180; ++step) {
        bounded_step(*world, body, space);
        const auto *moving = world->inspect(body);
        const auto *standing = world->inspect(obstacle);
        require(moving && standing &&
                    !bodies_overlap(space, moving->position, .58, 1.9, standing->position, .58, 1.9),
                "native avoidance never solves a body queue by overlapping capsules");
        moved = space.dist(origin, moving->position);
    }
    std::cout << "near-contact native AI progress=" << moved << " m\n";
    require(moved > 4,
            "a moving native army member can leave a near-contact queue and pass a stationary body");
}
void bridge_control(const Catalog &catalog) {
    Terrain terrain(recorded_layout(catalog.maps.at(1)), 8147);
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const h3::Vec beginning{1.1764075745445948, .4212368640246382, .048639149716207516, .451805842090902};
    const WorldObject *bridge = nullptr;
    double distance = 1e9;
    for (const auto &object : world->objects())
        if (object.base == "core:bridge" && space.dist(object.position, beginning) < distance) {
            distance = space.dist(object.position, beginning);
            bridge = &object;
        }
    require(bridge != nullptr, "map1 rail fixture retains its actual native bridge");
    const auto body = world->spawn("core:swordsman", 0, beginning);
    require(body && world->teleport(body, beginning) && world->possess(body),
            "map1 rail fixture starts at the actual supported 240-actor failure coordinate");
    bool passed = false;
    for (double direction : {-1., 1.}) {
        require(world->teleport(body, beginning), "bridge control restores the actual side-strip point");
        const auto end = terrain.surface(local(*bridge, space, 3.96, 0, direction * 3.85));
        const auto around = terrain.surface(local(*bridge, space, 0, 0, direction * 3.85));
        const auto deck = terrain.surface(bridge->position);
        if (terrain.legal(end) && terrain.legal(around) && walk_player(*world, body, space, end, 350) &&
            walk_player(*world, body, space, around, 350) && walk_player(*world, body, space, deck, 350)) {
            passed = true;
            break;
        }
    }
    require(passed, "native physical walking can leave the rail side-strip around a real bridge end");
    std::cout << "map1 physical bridge rail bypass passed\n";
}
constexpr char fast_infantry[] = "fixture:fast_infantry";
Catalog route_test_catalog(const Catalog &catalog) {
    auto result = catalog;
    auto body_def = catalog.units.at("core:swordsman");
    body_def.id = fast_infantry;
    body_def.radius = .6;
    body_def.speed = 4.2;
    result.units.emplace(fast_infantry, std::move(body_def));
    return result;
}
void interrupted_step(const Catalog &catalog, const Terrain &terrain) {
    const h3::Vec beginning{1.7606912019660375, 1.0132925893080784, .08342981744595282, 1.0326234079735335};
    const auto fixture = route_test_catalog(catalog);
    const auto &body_def = fixture.units.at(fast_infantry);
    for (int destruction : {0, 1, 2, 3}) {
        auto world = quiet(fixture, terrain);
        const auto &space = terrain.space();
        const auto &fort = world->fortresses()[0];
        const auto frame = object_frame(fort.body, space);
        const auto start_local = space.log(fort.position, beginning);
        const auto inside = local(fort.body, space, h3::dot(start_local, frame.east), 0, -8.6);
        const auto body = world->spawn(body_def.id, 0, beginning);
        require(body && world->teleport(body, beginning) && world->possess(body),
                "edge-entry starts at the exact last supported position from the native240 replay");
        const auto f = space.frame(beginning);
        auto direction = space.log(beginning, inside);
        direction = direction - f.up * h3::dot(direction, f.up);
        direction = direction * (1 / h3::norm(direction));
        const double gap = body_def.radius + catalog.units.at("core:swordsman").radius + .01 + .10;
        const auto blocked_point = terrain.surface(space.exp(beginning, direction * gap));
        const auto blocker = world->spawn("core:swordsman", 0, blocked_point);
        require(static_cast<bool>(blocker), "another real capsule temporarily blocks completion of the step");
        world->player_intent({h3::dot(direction, f.east), h3::dot(direction, f.north), false, false, {}});
        bounded_step(*world, body, space);
        auto actor = world->inspect(body);
        const double gap_above_ground = space.height(actor->position) - terrain.height(actor->position);
        std::cout << "interrupted foundation prefix height=" << gap_above_ground << '\n';
        require(!actor->airborne && !world->supported(actor->position, .6) && actor->step_target &&
                    gap_above_ground > .001 && gap_above_ground < .06,
                "a body-truncated centimetre-scale prefix retains its exact supported raised target");
        world->player_intent({});
        if (destruction == 3) {
            for (int step = 0; step < 24; ++step)
                bounded_step(*world, body, space);
            actor = world->inspect(body);
            require(world->stats().stair_recoveries == 1 && !actor->step_target &&
                        !actor->airborne && world->supported(actor->position, .6),
                    "a persistently occupied step releases the body onto valid support");
        } else if (destruction == 1) {
            require(world->damage_fortress(fort.handle, 100000, -1),
                    "transition fixture removes its native destination floor through real fortress damage");
            require(!world->inspect(body)->step_target,
                    "geometry invalidation clears a transition to a destroyed support");
            for (int step = 0; step < 20; ++step)
                world->step();
            actor = world->inspect(body);
            require(actor && !actor->airborne && world->supported(actor->position, .6) &&
                        std::abs(space.height(actor->position) - terrain.height(actor->position)) < 1e-5,
                    "a destroyed transition floor lets the body settle on real terrain without hovering");
        } else {
            if (destruction == 2) {
                require(world->damage_fortress(world->fortresses()[1].handle, 100000, -1),
                        "an unrelated castle changes its native geometry during the interrupted step");
                require(world->inspect(body)->step_target.has_value(),
                        "unrelated geometry invalidation preserves a target that still passes full native "
                        "checks");
            }
            for (int step = 0; step < 4; ++step) {
                bounded_step(*world, body, space);
                require(world->inspect(body)->step_target.has_value(),
                        "temporary capsule obstruction retains the bounded transition intent");
            }
            require(world->kill(blocker),
                    "the temporary body obstruction can leave through native lifetime rules");
            for (int step = 0; step < 12 && world->inspect(body)->step_target; ++step)
                bounded_step(*world, body, space);
            actor = world->inspect(body);
            require(actor && !actor->step_target && !actor->airborne && world->supported(actor->position, .6),
                    "the interrupted body physically completes its original step once the queue opens");
            require(world->stats().path_failures == 0,
                    "an unsupported transition prefix is not reported as a failed surface route");
        }
    }
}
void small_drop(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto &fort = world->fortresses()[0];
    const auto beginning = local(fort.body, space, 0, 0, -8.8);
    const auto outside = terrain.surface(local(fort.body, space, 0, 0, -12));
    const auto body = world->spawn("core:catapult", 0, beginning);
    require(body && world->teleport(body, beginning) && world->possess(body),
            "small-drop fixture starts the real slow body on the native foundation behind its gate");
    require(world->move_to(body, outside), "the sampled native route admits the small foundation descent");
    const bool reached = walk_command(*world, body, space, outside, 300);
    if (!reached) {
        const auto *actor = world->inspect(body);
        const auto v = space.log(fort.position, actor->position);
        const auto frame = object_frame(fort.body, space);
        std::cout << "small-drop local=" << h3::dot(v, frame.east) << ',' << h3::dot(v, frame.up) << ','
                  << h3::dot(v, frame.north)
                  << " terrain-gap=" << space.height(actor->position) - terrain.height(actor->position)
                  << " step=" << actor->step_target.has_value() << '\n';
    }
    require(reached, "a slow native body can step down a small foundation edge within its physical budget");
    require(world->supported(world->inspect(body)->position, 1.2),
            "the small descent ends on actual native Terrain support");
}
void map_one_connectors(const Catalog &catalog) {
    Terrain terrain(recorded_layout(catalog.maps.at(1)), 8147);
    const auto route_catalog = route_test_catalog(catalog);
    struct Case {
        double radius;
        h3::Vec from, goal;
    };
    const std::array<Case, 3> cases = {
        Case{.6,
             {1.715748043414327, -.17818140704516597, .08466779859868162, -1.3801717641453002},
             {1.5367434051543791, 1.0016604788247783, .08367800400967644, -.5926673350969737}},
        Case{.58,
             {1.1764075745445948, .4212368640246382, .048639149716207516, .451805842090902},
             {1.1184321559819528, .19858485529815198, .08730972710967541, .45147708062833597}},
        Case{.58,
             {1.4462951085415698, -1.0228922246213428, .08360604197513412, -.19614042812669727},
             {1.5024018992494006, -.3813882059130272, .08342981744595282, -1.051091798474131}}};
    for (std::size_t index = 0; index < cases.size(); ++index) {
        const auto &fixture = cases[index];
        auto world = quiet(route_catalog, terrain);
        const auto base = std::find_if(route_catalog.units.begin(), route_catalog.units.end(), [&](const auto &entry) {
            return std::abs(entry.second.radius - fixture.radius) < 1e-8 &&
                   entry.second.has(Capability::Move);
        });
        require(base != route_catalog.units.end(), "map1 route uses a native actor with the recorded body radius");
        const auto body = world->spawn(base->first, 0, fixture.from);
        require(body && world->teleport(body, fixture.from) && world->possess(body),
                "map1 route restores a real supported native profile coordinate");
        const bool admitted = world->move_to(body, fixture.goal);
        if (!admitted && !world->path_failure_details().empty()) {
            const auto &failure = world->path_failure_details().back();
            std::cout << "map1 case=" << index << " reason=" << failure.reason
                      << " reached=" << failure.search.reached_nodes << '/' << failure.search.graph_nodes
                      << '\n';
            const auto fort = std::min_element(world->fortresses().begin(), world->fortresses().end(),
                                               [&](const auto &a, const auto &b) {
                                                   return terrain.space().dist(a.position, fixture.from) <
                                                          terrain.space().dist(b.position, fixture.from);
                                               });
            const auto &space = terrain.space();
            const auto &frame = object_frame(fort->body, space);
            auto describe = [&](const char *label, h3::Vec point) {
                const auto v = space.log(fort->position, point);
                std::cout << label << " local=" << h3::dot(v, frame.east) << ',' << h3::dot(v, frame.up)
                          << ',' << h3::dot(v, frame.north) << '\n';
            };
            describe("source", fixture.from);
            describe("goal", fixture.goal);
            for (const auto p : failure.search.starts)
                describe("start connector", p);
            for (const auto p : failure.search.finishes)
                describe("finish connector", p);
            for (const auto p : failure.search.closest_reached)
                describe("closest reached", p);
            if (index == 0) {
                const auto outside = terrain.surface(local(fort->body, space, 0, 0, -12));
                const bool physically_exits = walk_player(*world, body, space, outside, 500);
                std::cout << "map1 rear gate manual exit=" << physically_exits << '\n';
                require(physically_exits, "a native body can physically walk through the sampled rear gate");
                std::cout << "map1 outside route=" << world->move_to(body, fixture.goal) << '\n';
            }
        }
        require(admitted, "native map1 portals admit the actual army route from the recorded failure");
        require(walk_command(*world, body, terrain.space(), fixture.goal),
                "the admitted map1 route actually executes through its physical bridge/castle approaches");
        require(world->stats().path_failures == 0,
                "the real map1 portal route does not strand a body in an isolated sampled island");
    }
}
void candidate_reuse(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    std::vector<const WorldObject *> all;
    for (const auto &object : world->objects())
        all.push_back(&object);
    for (const auto &fort : world->fortresses())
        all.push_back(&fort.body);
    StructureIndex index;
    index.rebuild(terrain, all, true);
    for (double distance : {0., 15., 30., 46., 60.})
        for (double angle : {0., .7, 1.5, 2.4, 3.2, 4.1, 5., 5.8})
            for (double radius : {0., .3, 2.5, 8.}) {
                const auto point = space.point(distance, angle, 4);
                const auto query = index.query(point, radius);
                const auto window = index.query_window(point, radius);
                for (const auto *object : all)
                    require(index.may_overlap(*object, window) ==
                                (std::find(query.begin(), query.end(), object) != query.end()),
                            "cached window membership exactly matches bucket query membership");
            }
    unsigned compared = 0;
    for (const auto &fort : world->fortresses())
        for (double radius : {.58, 1.2})
            for (double height : {0., 3.6, 5.6})
                for (double x : {-9., -7.7, -4., 0., 4., 6.5, 7.7, 9.})
                    for (double z : {-9., -7.7, -3., 0., 3., 7.7, 9.}) {
                        const auto nominal = local(fort.body, space, x, height, z);
                        const auto previous = world->walking_surface(nominal, nominal, radius);
                        if (!previous)
                            continue;
                        for (double distance : {.06, .12, .24})
                            for (const auto offset : {std::array<double, 2>{1, 0},
                                                      {-1, 0},
                                                      {0, 1},
                                                      {0, -1},
                                                      {.7071067811865476, .7071067811865476},
                                                      {-.7071067811865476, .7071067811865476},
                                                      {.7071067811865476, -.7071067811865476},
                                                      {-.7071067811865476, -.7071067811865476}}) {
                                const auto desired = space.offset(*previous, offset[0] * distance, 0,
                                                                  offset[1] * distance, fort.yaw);
                                bool local_checked = false, shared_checked = false;
                                const auto local_result =
                                    world->walking_surface(desired, *previous, radius, &local_checked);
                                const auto shared_result =
                                    world->walking_surface(desired, *previous, radius, &shared_checked, &all);
                                require(
                                    local_result.has_value() == shared_result.has_value(),
                                    "a conservative shared candidate set preserves native support/headroom "
                                    "rejection");
                                if (local_result)
                                    require(
                                        space.dist(*local_result, *shared_result) < 1e-8 &&
                                            local_checked == shared_checked,
                                        "shared candidates preserve the exact floor and static-clear proof");
                                ++compared;
                            }
                    }
    std::cout << "native shared-candidate parity cases=" << compared << '\n';
    require(compared > 1000, "candidate parity covers real ground, stairs, walls and upper floors");
    index.clear();
    require(!index.may_overlap(world->fortresses()[0].body, {}),
            "clearing a structure index clears its cached object membership too");
}
void indexed_arrow(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain, true);
    const auto &space = terrain.space();
    const auto center = terrain.surface(h3::origin());
    const auto destination = terrain.surface(space.offset(center, 12, 0, 0));
    const auto bow = world->spawn("core:archer", 0, center);
    const auto target = world->spawn("core:swordsman", 1, destination);
    require(bow && target && world->possess(bow),
            "far-structure query fixture creates native opposing bodies");
    world->set_relation(0, 1, -1);
    for (int step = 0; step < 20; ++step)
        world->step();
    const double health = world->inspect(target)->values.health();
    const auto before = world->queries().projectile_structure_narrow;
    require(world->use_primary(bow, target), "center fixture launches through ordinary archer capability");
    for (int step = 0; step < 60; ++step)
        world->step();
    const auto narrow = world->queries().projectile_structure_narrow - before;
    require(world->inspect(target) && world->inspect(target)->values.health() < health,
            "index optimization retains real center-field projectile damage");
    std::cout << "center arrow structure narrow checks=" << narrow << '\n';
    require(narrow <= 12,
            "center-field arrows do not repeatedly narrow-test distant castle or forest geometry");
}
void scene_variety(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    std::set<std::string> trees;
    unsigned towers = 0, houses = 0;
    for (const auto &object : world->objects()) {
        if (object.base.starts_with("core:tree"))
            trees.insert(object.base);
        towers += object.base == "core:watchtower";
        houses += object.base == "core:wayhouse";
        require(world->resolve_object(object.handle.ref) == object.handle,
                "authored scene structure keeps real native reference identity");
    }
    require(trees.size() >= 3, "seeded forest selects at least three native procedural tree definitions");
    require(towers > 0 && houses > 0, "native scene exposes additional watchtower and wayhouse references");
    std::cout << "tree variants=" << trees.size() << " watchtowers=" << towers << " wayhouses=" << houses
              << '\n';
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2 && argc != 3)
            throw std::runtime_error("Expected project root and optional focused route case");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        if (argc == 3 && std::string_view(argv[2]) == "castle") {
            const auto &map = catalog.maps.front();
            auto flat = map;
            flat.geometry = h3::Geometry::Flat;
            castle_walk(catalog, Terrain(flat, 8147, 30));
            auto sphere = map;
            sphere.geometry = h3::Geometry::Spherical;
            sphere.closed_ground = true;
            sphere.curvature_radius = 32;
            castle_walk(catalog, Terrain(sphere, 8147, 48, 41));
            auto solid_keep = map;
            solid_keep.keep_cellar.reset();
            solid_keep.keep_scale = 1.06;
            castle_walk(catalog, Terrain(solid_keep, 8147, 30));
            return 0;
        }
        if (argc == 3 && std::string_view(argv[2]) == "spherical") {
            const auto recipe = std::find_if(catalog.maps.begin(), catalog.maps.end(), [](const MapRecipe &map) {
                return map.id == "core:sunward_basin";
            });
            require(recipe != catalog.maps.end(), "shipped spherical battlefield is available in the map catalog");
            const Terrain sphere(*recipe, 8147);
            require(sphere.space().spherical() && sphere.space().radius() == 96,
                    "map selects spherical geometry and its authored radius");
            castle_walk(catalog, sphere);
            wall_arrow(catalog, sphere);
            sight_parity(catalog, sphere);
            std::cout << "PASS spherical gameplay (" << assertions << " assertions)\n";
            return 0;
        }
        Terrain terrain(catalog.maps[0], 8147);
        Terrain previous(recorded_layout(catalog.maps[0]), 8147);
        if (argc == 3) {
            const std::string focus = argv[2];
            if (focus == "cross-fort")
                cross_fort_connectors(catalog, previous);
            else if (focus == "moved-keeps")
                moved_keeps(catalog, terrain);
            else if (focus == "wayhouse-control" || focus == "wayhouse")
                wayhouse_connector(catalog, previous, focus == "wayhouse");
            else if (focus == "crowd")
                crowd_bypass(catalog, terrain);
            else if (focus == "bridge-control")
                bridge_control(catalog);
            else if (focus == "map1")
                map_one_connectors(catalog);
            else if (focus == "candidates")
                candidate_reuse(catalog, terrain);
            else if (focus == "step-transition")
                interrupted_step(catalog, previous);
            else if (focus == "spawn-connectors" || focus == "caster-ridge") {
                auto recipe = catalog.maps[0];
                recipe.radius = 90;
                recipe.area_scale = 1;
                recipe.keep_scale = 1;
                recipe.rolling_hills = false;
                recipe.keep_ring_fraction = 0;
                recipe.keep_cellar.reset();
                recipe.buildings.clear();
                Terrain original(recipe, 8147);
                if (focus == "caster-ridge")
                    caster_ridge(catalog, original);
                else
                    spawn_connectors(catalog, original);
            }
            else if (focus == "small-drop")
                small_drop(catalog, terrain);
            else if (focus == "river-heavy")
                river_heavy(catalog);
            else
                throw std::runtime_error("Unknown structure gameplay focus");
            std::cout << "PASS " << focus << " (" << assertions << " assertions)\n";
            return 0;
        }
        scene_variety(catalog, terrain);
        sight_parity(catalog, terrain);
        castle_walk(catalog, terrain);
        watchtower_walk(catalog, terrain);
        wall_arrow(catalog, terrain);
        projectile_cover(catalog, terrain);
        elevated_projectiles(catalog, terrain);
        elevated_healing(catalog, terrain);
        auto inner_recipe = catalog.maps[0];
        inner_recipe.radius = 90;
        inner_recipe.area_scale = 1;
        inner_recipe.keep_scale = 1;
        inner_recipe.rolling_hills = false;
        inner_recipe.keep_ring_fraction = 0;
        inner_recipe.keep_cellar.reset();
        inner_recipe.buildings.clear();
        // These regressions depend on the old peace formation and specific
        // isolated samples in the original Klein lattice.
        const Terrain original(inner_recipe, 8147);
        generated_goal_admission(catalog, original);
        caster_ridge(catalog, original);
        unreachable_route(catalog, terrain);
        populated_navigation(catalog, terrain);
        populated_spawn_levels(catalog);
        spawn_connectors(catalog, original);
        courtyard_connectors(catalog, terrain);
        cross_fort_connectors(catalog, previous);
        moved_keeps(catalog, terrain);
        wayhouse_connector(catalog, previous, true);
        crowd_bypass(catalog, terrain);
        interrupted_step(catalog, previous);
        small_drop(catalog, terrain);
        bridge_control(catalog);
        map_one_connectors(catalog);
        candidate_reuse(catalog, terrain);
        indexed_arrow(catalog, terrain);
        std::cout << "PASS structure gameplay (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL structure gameplay: " << e.what() << '\n';
        return 1;
    }
}
