#include "app/runtime.hpp"
#include "assets/mount_mesh.hpp"
#include "assets/mesh.hpp"
#include "audio/bank.hpp"
#include "modes/valley/battlefield.hpp"
#include "modes/gulch/battlefield.hpp"
#include "modes/gulch/match.hpp"
#include "sim/world.hpp"
#include "ui/character_hud.hpp"
#include "ui/interface_hud.hpp"
#include "ui/content_interface.hpp"
#include "ui/ui.hpp"
#include "app/settings.hpp"
#include "view/actor_rig.hpp"
#include "view/mount_motion.hpp"
#include "view/actor_spectator.hpp"
#include "view/motion.hpp"
#include "view/renderer.hpp"
#include <backends/imgui_impl_opengl3.h>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <set>
#include <stdexcept>

using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void near(double actual, double expected, double tolerance, const char *message) {
    require(std::isfinite(actual) && std::abs(actual - expected) < tolerance, message);
}
void advance(World &world, unsigned ticks) {
    for (unsigned i = 0; i < ticks; ++i)
        world.step();
}
std::unique_ptr<World> quiet(const Catalog &catalog, const Terrain &terrain,
                            std::span<const PropPlacement> props = {}) {
    auto world = std::make_unique<World>(catalog, terrain, false, 160, props, false);
    world->ai = false;
    world->reinforce_rate = 0;
    return world;
}
Handle rider(World &world, const std::string &base = "core:swordsman", std::optional<h3::Vec> site = {}) {
    const auto point = site.value_or(world.terrain().surface(h3::origin()));
    const auto body = world.spawn(base, 0, point);
    require(body && world.teleport(body, point) && world.possess(body), "mount fixture uses ordinary spawn and possession");
    world.player_intent({.target = {}, .facing = true});
    world.step();
    return body;
}
void mount(World &world, Handle body) {
    world.player_intent({.target = {}, .facing = true});
    require(world.queue_player_mount(body), "class can request its mount");
    world.step();
    require(world.inspect(body)->mount.casting(), "mount uses a simulation-owned cast");
    advance(world, limits::mount_cast_ticks - 1);
    require(world.inspect(body)->mount.casting(), "mount remains on foot until the complete three-second cast");
    world.step();
    require(world.inspect(body)->mount.riding(), "completed stationary cast admits mounted movement");
}

void class_mounts(const Catalog &catalog, const Terrain &terrain) {
    constexpr std::array classes{"core:swordsman", "core:archer", "core:cleric", "core:arcanist",
                                  "core:oathkeeper", "core:infiltrator"};
    std::set<std::string> designs;
    for (const auto *base : classes) {
        auto world = quiet(catalog, terrain);
        const auto body = rider(*world, base);
        mount(*world, body);
        const auto *actor = world->inspect(body);
        require(actor->mount.design->id == catalog.units.at(base).mount &&
                    designs.insert(actor->mount.design->id).second, "every playable class has its own authored mount");
        near(actor->movement_speed(), 2 * actor->values.base(Value::MoveSpeed), 1e-8, "riding doubles each class base speed");
        require(!world->sounds().empty(), "native mount completion publishes spatial audio");
        const auto foot_before = actor->position;
        const double stamina = actor->values.stamina();
        world->player_intent({.north = 1, .target = {}, .facing = true, .sprint = true});
        world->step();
        actor = world->inspect(body);
        near(terrain.space().dist(foot_before, actor->position), actor->movement_speed() * limits::step, .001,
             "mounted travel uses the native physical movement budget");
        require(!actor->sprinting && actor->values.stamina() >= stamina, "mounted sprint requests spend no stamina or extra speed");
        require(world->jump(body), "mounted jumping keeps native grounded admission");
        world->step();
        require(world->inspect(body)->mount.riding() && world->inspect(body)->airborne, "mounted jump preserves riding");
    }
    auto world = quiet(catalog, terrain);
    const auto siege = rider(*world, "core:catapult");
    require(!world->queue_player_mount(siege), "siege chassis retains its existing movement capabilities");
    auto autonomous = quiet(catalog, terrain);
    const auto npc = autonomous->spawn("core:archer", 0, terrain.surface(h3::origin()));
    require(npc && autonomous->use_mount(npc), "autonomous actors use the same validated mount command");
    advance(*autonomous, limits::mount_cast_ticks);
    require(autonomous->inspect(npc)->mount.riding(), "autonomous mount cast advances through ordinary fixed steps");
    require(!autonomous->use_primary(npc) && !autonomous->inspect(npc)->mount.riding(),
            "autonomous attacks obey the same dismount admission");
}

void cast_admission(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto body = rider(*world);
    world->player_intent({.north = 1, .target = {}, .facing = true});
    require(world->queue_player_mount(body), "moving mount input reaches native validation");
    world->step();
    require(!world->inspect(body)->mount.traveling(), "mount cast cannot start while moving");
    world->player_intent({.target = {}, .facing = true});
    world->queue_player_mount(body);
    world->step();
    advance(*world, 19);
    const auto start = world->inspect(body)->mount.since;
    require(world->damage_actor(body, 1, 1), "incoming hostile damage reaches the ordinary damage path");
    advance(*world, limits::mount_cast_ticks - 19);
    require(world->inspect(body)->mount.riding() && world->inspect(body)->mount.since == start + limits::mount_cast_ticks,
            "damage and entry into combat preserve the accepted cast deadline");
    require(world->use_primary(body) == false && !world->inspect(body)->mount.traveling(),
            "public attack request dismounts without a mounted attack");
    world->queue_player_mount(body);
    world->step();
    require(!world->inspect(body)->mount.casting(), "new mount cast is rejected while already in combat");
    advance(*world, limits::combat_grace_ticks + 1);
    world->queue_player_mount(body);
    world->step();
    require(world->inspect(body)->mount.casting(), "mount becomes available after combat expires");
    world->player_intent({.north = 1, .target = {}, .facing = true});
    world->step();
    require(!world->inspect(body)->mount.traveling(), "movement interrupts an unfinished cast");
    world->player_intent({.target = {}, .facing = true});
    world->queue_player_mount(body);
    world->step();
    require(world->jump(body) && !world->inspect(body)->mount.casting(), "jump cancels mount casting immediately");
}

void combat_threat_admission(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto player = rider(*world);
    const auto point = terrain.surface(terrain.space().offset(world->inspect(player)->position, 0, 0, 5.));
    const auto archer = world->spawn("core:archer", 1, point);
    require(archer && world->teleport(archer, point) && world->set_relation(0, 1, -1, true),
            "the incoming-shot fixture has a clear hostile shooter");
    advance(*world, 20);
    const auto active = [&](Handle body) { return world->inspect(body)->combat_state.active(world->stats().ticks); };
    const auto health = world->inspect(player)->values.health();
    require(world->use_primary(archer, player) && !active(archer) && !active(player),
            "drawing a bow at a hostile leaves both actors outside combat");
    for (unsigned i = 0; i < 40 && world->projectiles().empty(); ++i)
        world->step();
    require(world->projectiles().size() == 1 && world->inspect(player)->values.health() == health &&
                active(player) && active(archer) &&
                world->inspect(player)->combat_state.until == world->stats().ticks + limits::combat_commitment_ticks,
            "a released shot must flag both actors before native contact");
    require(world->queue_player_mount(player), "the player mount input reaches native admission");
    world->step();
    require(!world->inspect(player)->mount.traveling(), "a credible arrow threat blocks a new mount cast");
    advance(*world, 8);
    require(world->inspect(player)->values.health() < health &&
                world->inspect(player)->combat_state.until == world->inspect(archer)->combat_state.until &&
                world->inspect(player)->combat_state.until > world->stats().ticks + limits::combat_commitment_ticks,
            "contact extends the short commitment window for both actors");
    advance(*world, limits::combat_grace_ticks);
    require(!active(player) && world->queue_player_mount(player), "the player can retry after combat expires");
    world->step();
    require(world->inspect(player)->mount.casting(), "a clear combat deadline restores native mount admission");
}

void mount_into_projectile_path(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto &space = terrain.space();
    const auto at = [&](double east, double north) { return terrain.surface(space.from_fermi(east, north)); };
    const auto player = rider(*world, "core:swordsman", at(4, 8));
    const auto shooter = world->spawn("core:archer", 1, at(0, 0));
    const auto target = world->spawn("core:swordsman", 0, at(0, 16));
    require(shooter && target && world->teleport(shooter, at(0, 0)) && world->teleport(target, at(0, 16)) &&
                world->set_relation(0, 1, -1, true), "the in-flight check has a clear shot past the player");
    advance(*world, 20);
    require(world->use_primary(shooter, target), "the archer can release a shot toward the other character");
    for (unsigned i = 0; i < 40 && world->projectiles().empty(); ++i)
        world->step();
    require(world->projectiles().size() == 1 && !world->inspect(player)->combat_state.active(world->stats().ticks),
            "a shot passing nearby leaves a clear bystander out of combat");
    require(world->teleport(player, at(0, 8)) && world->queue_player_mount(player),
            "the player can request a mount after moving into an existing flight path");
    const auto health = world->inspect(player)->values.health();
    world->step();
    require(!world->inspect(player)->mount.traveling() && world->inspect(player)->values.health() == health &&
                world->inspect(player)->combat_state.active(world->stats().ticks),
            "combat admission must trace a shot already in flight before approving a cast");
}

void attacks_and_speed(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto body = rider(*world);
    mount(*world, body);
    require(!world->use_ability(body, static_cast<AbilitySlot>(99)) && world->inspect(body)->mount.riding(),
            "an invalid ability slot preserves the mounted state");
    world->player_intent({.primary = true, .target = {}, .facing = true});
    world->step();
    require(!world->inspect(body)->mount.traveling() && world->stats().melee == 0 &&
                world->inspect(body)->weapon.phase == WeaponPhase::Idle, "attack input dismounts with no same-tick attack");
    for (unsigned i = 0; i < 12; ++i) {
        world->player_intent({.primary = true, .target = {}, .facing = true});
        world->step();
    }
    require(world->stats().melee == 0, "held mounted attack stays consumed until release");
    world->player_intent({.target = {}, .facing = true});
    world->step();
    world->player_intent({.primary = true, .target = {}, .facing = true});
    world->step();
    require(world->stats().melee == 1, "fresh attack after dismount uses the ordinary weapon");
    world->player_intent({.target = {}, .facing = true});
    advance(*world, 45);
    mount(*world, body);
    require(!world->use_ability(body, AbilitySlot::RightBumper) && !world->inspect(body)->mount.riding(),
            "class abilities use the same dismount gate");
    mount(*world, body);
    world->queue_player_mount(body);
    world->step();
    require(!world->inspect(body)->mount.riding() && world->inspect(body)->mount.phase == MountPhase::Dismount,
            "mount button manually dismounts through its authored transition");
    require(world->use_primary(body) && world->inspect(body)->mount.phase == MountPhase::Foot,
            "an on-foot attack immediately takes over a cosmetic dismount");
    require(world->set_actor_value(body, Value::MoveSpeed, 4.2), "base speed remains editable");
    world->add_modifier(body, {"fixture:haste", Value::MoveSpeed, .5, 1.2});
    advance(*world, 24);
    mount(*world, body);
    near(world->inspect(body)->movement_speed(), (4.2 * 2 + .5) * 1.2, 1e-8,
         "mount bonus uses the current base speed while existing speed modifiers compose once");
    require(world->set_actor_value(body, Value::MoveSpeed, 6), "mounted base edits remain supported");
    near(world->inspect(body)->movement_speed(), (6 * 2 + .5) * 1.2, 1e-8,
         "live base edits update mounted movement");
    world->release();
    require(world->inspect(body)->mount.phase == MountPhase::Foot, "controller transfer clears mount presentation and travel state");
}

void interiors(const Catalog &base, const Terrain &terrain) {
    auto catalog = base;
    VisualRecipe indoor;
    indoor.id = "fixture:interior";
    indoor.interiors = {{{0, 1.5f, 0}, {12, 3.4f, 10}}};
    catalog.visuals.emplace(indoor.id, indoor);
    const auto &space = terrain.space();
    const auto origin = terrain.surface(space.from_fermi(15, 6));
    const std::array props{PropPlacement{indoor.id, "Interior volume", origin, .71, 1.35}};
    auto world = quiet(catalog, terrain, props);
    const auto body = rider(*world);
    mount(*world, body);
    require(world->indoors(space.offset(origin, 3, 0, 2, .71)) && !world->indoors(space.offset(origin, 15, 0, 0, .71)) &&
                !world->indoors(space.offset(origin, 0, 6, 0)), "placed recipes transform interior volumes in native local metres");
    require(world->teleport(body, origin), "enter interior through native relocation");
    world->step();
    require(world->inspect(body)->mount.riding(), "entering an interior allows a short dismount grace");
    advance(*world, limits::indoor_dismount_ticks - 1);
    require(world->inspect(body)->mount.riding(), "indoor riding persists until the full grace expires");
    world->step();
    require(!world->inspect(body)->mount.riding(), "indoor grace forces a dismount");
    advance(*world, 24);
    world->queue_player_mount(body);
    world->step();
    require(!world->inspect(body)->mount.casting(), "interior prevents a fresh mount cast");
    require(world->set_prop_enabled(world->objects().front().handle, false) && !world->indoors(origin),
            "disabled buildings release their indoor properties");
    mount(*world, body);
    world->set_prop_enabled(world->objects().front().handle, true);
    world->step();
    advance(*world, 30);
    require(world->teleport(body, terrain.surface(h3::origin())), "leave indoor volume during grace");
    world->step();
    require(world->inspect(body)->mount.indoor_until == 0, "leaving indoors clears its pending dismount");
    advance(*world, 90);
    require(world->inspect(body)->mount.riding(), "expired former indoor deadline has no delayed effect outdoors");
}

std::unique_ptr<World> dazed_world(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto body = rider(*world);
    mount(*world, body);
    const auto &space = terrain.space();
    const auto rear = terrain.surface(space.offset(world->inspect(body)->position, 0, 0, -1.8));
    const auto enemy = world->spawn("core:swordsman", 1, rear, 0);
    require(enemy && world->teleport(enemy, rear) && world->set_relation(1, 0, -1) && world->set_immortal(body, true),
            "rear melee fixture has hostile NPC and persistent victim");
    bool hit = false, applied = false;
    for (unsigned attempt = 0; attempt < 75 && !applied; ++attempt) {
        for (unsigned recovery = 0; recovery < 90 &&
                (world->inspect(enemy)->weapon.phase != WeaponPhase::Idle || world->inspect(enemy)->cooldown > 1e-9);
             ++recovery)
            world->step();
        world->restore_value(body, Value::HealthCurrent, ActorValues::max_pool);
        require(world->use_primary(enemy, body), "NPC attacks through the production weapon path");
        for (unsigned tick = 0; tick < 38 && !applied; ++tick) {
            world->step();
            hit |= world->stats().blade_contacts > 0;
            applied = std::ranges::any_of(world->inspect(body)->debuffs, [](const auto &effect) { return effect.id == dazed_effect; });
        }
    }
    require(hit && applied && !world->inspect(body)->mount.riding(), "damaging rear NPC melee can daze and forcibly dismount");
    return world;
}

void dazed(const Catalog &catalog, const Terrain &terrain) {
    auto world = dazed_world(catalog, terrain);
    const auto body = world->possessed();
    near(world->inspect(body)->movement_speed(), world->inspect(body)->values.effective(Value::MoveSpeed) * .5, 1e-8,
         "Dazed halves the unmounted movement speed");
    const auto effect = *std::ranges::find_if(world->inspect(body)->debuffs, [](const auto &effect) { return effect.id == dazed_effect; });
    require(effect.expires == world->stats().ticks + limits::dazed_ticks, "Dazed publishes a four-second source-owned debuff");
    require(world->withdraw_actor(world->resolve(effect.source)), "remove rear attacker through its ordinary lifecycle");
    advance(*world, limits::dazed_ticks);
    require(std::ranges::none_of(world->inspect(body)->debuffs, [](const auto &effect) { return effect.id == dazed_effect; }),
            "Dazed expires through the shared combat effect lifecycle");
    near(world->inspect(body)->movement_speed(), world->inspect(body)->values.effective(Value::MoveSpeed), 1e-8,
         "daze expiry restores movement");
}

void authored_areas(const std::filesystem::path &root, const Catalog &catalog) {
    const auto spooky = std::ranges::find_if(catalog.maps, [](const auto &map) { return map.crypt; });
    require(spooky != catalog.maps.end(), "spooky map fixture resolves authored crypt");
    Terrain terrain(*spooky, 8147);
    auto world = quiet(catalog, terrain);
    for (const auto &passage : terrain.crypt_passages())
        if (passage.room != CryptRoom::Ramp) {
            require(world->indoors(passage.position), "every spooky underground passage inherits enclosure");
            require(!world->indoors(terrain.surface(passage.position)), "surface above a crypt remains outdoors");
        }
    const auto valley_catalog = load_catalog(root / "assets", root / "user", root / "assets/valley");
    const valley::Battlefield field;
    auto valley_world = quiet(valley_catalog, field.terrain, field.props);
    for (const auto &start : field.starts) {
        require(valley_world->indoors(start.muster), "Valley starting caves inherit terrain enclosure");
        require(!valley_world->indoors(start.point(field.terrain, 0, 8)), "Valley cave exit trench remains outdoors");
    }
    for (const auto &object : valley_world->objects())
        if (object.base == "valley:mine")
            require(valley_world->indoors(field.terrain.space().offset(object.position, 0, .1, -2, object.yaw)),
                    "Valley mines inherit their building's interior volumes");
    const auto gulch_catalog = load_catalog(root / "assets", root / "user", root / "assets/gulch", "gulch:timberline");
    const gulch::Battlefield gulch;
    auto gulch_world = quiet(gulch_catalog, gulch.terrain, gulch.props);
    for (unsigned team = 0; team < gulch.flags.size(); ++team) {
        require(gulch_world->indoors(gulch.flags[team]), "Gulch flag rooms inherit their hall recipe");
        require(!gulch_world->indoors(gulch.roofs[team]), "Gulch exposed roof platforms remain outdoors");
    }
    for (const auto &object : gulch_world->objects())
        if (object.base.ends_with("_tunnel") || object.base.ends_with("_speed_room"))
            require(gulch_world->indoors(object.position), "Gulch covered walkways inherit their building volumes");
    gulch::Match match(gulch_catalog, gulch);
    auto &match_world = match.world();
    match_world.ai = false;
    require(match.join(0, 0), "flag-carrier fixture joins through normal class selection");
    for (unsigned tick = 0; tick < 360 && match.phase() != gulch::Phase::Battle; ++tick)
        match.step();
    match_world.combat = false;
    const auto runner = match_world.possessed();
    require(match_world.teleport(runner, gulch.hall_point(1, 0, .17, -9.75)) && match.interact(runner),
            "flag-carrier fixture takes the opposing flag");
    require(match_world.teleport(runner, gulch.surface(0, 0)) && !match_world.indoors(match_world.inspect(runner)->position),
            "flag carrier reaches outdoor native terrain");
    match_world.queue_player_mount(runner);
    match.step();
    require(!match_world.inspect(runner)->mount.casting() && match.flags()[1].carrier == runner,
            "authoritative flag state blocks mounting while carrying");
    require(match.interact(runner), "carrier voluntarily drops the flag");
    match_world.queue_player_mount(runner);
    match.step();
    require(match_world.inspect(runner)->mount.casting(), "dropping a flag immediately releases its mount restriction");
}

void art(const Catalog &catalog, const Terrain &terrain) {
    for (const auto &[id, design] : catalog.mounts) {
        (void)id;
        for (const auto &recipe : mount_recipes(design))
            require(!evaluate_mesh(recipe).empty(), "each native procedural mount part produces a bounded mesh");
    }
    auto world = quiet(catalog, terrain);
    const auto body = rider(*world);
    mount(*world, body);
    const auto &actor = *world->inspect(body);
    const auto &space = terrain.space();
    const RigFrame frame{space, actor.position, space.frame(actor.position, actor.yaw)};
    const auto pose = actor_mount_rig(frame, actor, world->time());
    require(pose.has_value(), "seated rig uses the native mounted pose provider");
    near(space.dist(actor.position, pose->skeleton[Bone::Pelvis].position), actor.mount.design->seat_y, .03,
         "rider pelvis reaches the mount's authored saddle");
    require(space.height(activity_camera_target(space, actor, actor.position, CameraRig::eye_height, world->time(), true)) >
                space.height(actor.position) + 2.4, "first-person camera follows seated head height");
    require(world->jump(body) && !world->inspect(body)->airborne && world->inspect(body)->mount.special_at >= 0,
            "stationary jump input plays the mounted flourish");
    advance(*world, 16);
    const auto special = mount_motion_pose(space, *world->inspect(body), world->time());
    require(special.body_pitch < -.1 && special.legs[0].foot[1] > special.legs[2].foot[1] + .25,
            "stationary flourish raises the front legs and follows the authored body clip");
    for(const auto &[id,design]:catalog.mounts) {
        auto observed=actor;observed.mount.design=&design;observed.mount.phase=MountPhase::Cast;observed.mount.since=0;
        const auto start=mount_motion_pose(space,observed,0);
        near(start.hip[0],0,1e-8,"mounting starts at the standing actor origin without a sideways snap");
        near(start.hip[1],.99,1e-8,"mounting starts at standing pelvis height");
        near(start.presence,0,1e-8,"mount appears after the rider steps aside");
        const auto finish=mount_motion_pose(space,observed,limits::mount_cast_ticks*limits::step);
        near(finish.hip[0],0,1e-8,"mounting ends centered on the saddle");
        near(finish.presence,1,1e-8,"the mount is fully present at cast completion");
        observed.mount.phase=MountPhase::Dismount;
        const auto landing=mount_motion_pose(space,observed,catalog.riding_motion.dismount_seconds);
        near(landing.hip[0],0,1e-8,"dismount returns to the physical actor origin before on-foot motion resumes");
        near(landing.hip[1],.99,1e-8,"dismount ends at standing pelvis height");
        near(landing.left[1],.04,1e-8,"a landed boot does not bob with the mount's idle breathing");
        near(landing.presence,0,1e-8,"the mount is dismissed before the standing pose resumes");
        for(const auto phase:{MountPhase::Cast,MountPhase::Dismount}) {
            observed.mount.phase=phase;
            const auto &keys=phase==MountPhase::Cast?catalog.riding_motion.mount:catalog.riding_motion.dismount;
            const double seconds=phase==MountPhase::Cast?limits::mount_cast_ticks*limits::step:catalog.riding_motion.dismount_seconds;
            constexpr double delta=1e-5;
            for(std::size_t key=1;key+1<keys.size();++key) {
                const double at=keys[key].time*seconds;
                const auto before=mount_motion_pose(space,observed,at-delta);
                const auto exact=mount_motion_pose(space,observed,at);
                const auto after=mount_motion_pose(space,observed,at+delta);
                for(const auto member:{&MountMotionPose::hip,&MountMotionPose::left,&MountMotionPose::right})
                    for(unsigned axis=0;axis<3;++axis) {
                        const double incoming=((exact.*member)[axis]-(before.*member)[axis])/delta;
                        const double outgoing=((after.*member)[axis]-(exact.*member)[axis])/delta;
                        near(incoming,outgoing,.02,"rider limbs retain continuous velocity through authored transition keys");
                    }
            }
        }
    }
}

class MountedRouteControls final : public ActorControlSource {
  public:
    h3::Vec goal{};
    bool owns(const World &, Handle) const noexcept override { return true; }
    ActorControls sample(const World &, Handle) override {
        return {.movement = ActorControls::Movement::Route, .destination = goal,
                .facing = true, .yaw = 0};
    }
};

void travel_facing(const Catalog &catalog) {
    for (const auto geometry : {h3::Geometry::Hyperbolic, h3::Geometry::Flat, h3::Geometry::Spherical}) {
        auto recipe = catalog.maps[0];
        recipe.geometry = geometry;
        recipe.relief = 0;
        recipe.rivers = 0;
        recipe.rolling_hills = false;
        recipe.generate_scenery = false;
        recipe.curvature_radius = 80;
        recipe.closed_ground = geometry == h3::Geometry::Spherical;
        Terrain terrain(recipe, 8147, geometry == h3::Geometry::Flat ? 0 : 48);
        const auto &space = terrain.space();
        for (const auto input : {std::array{1., 0.}, std::array{-1., 0.},
                                 std::array{.6, .8}, std::array{0., -1.}}) {
            auto world = quiet(catalog, terrain);
            const auto body = rider(*world);
            mount(*world, body);
            world->player_intent({.east = input[0], .north = input[1], .target = {}, .facing = true});
            advance(*world, 18);
            const auto &actor = *world->inspect(body);
            const auto frame = mount_frame({space, actor.position, space.frame(actor.position, actor.yaw)},
                                           actor, world->time());
            const auto travel = actor.velocity_tangent - frame.axes.up * space.dot(actor.velocity_tangent, frame.axes.up);
            require(space.dot(space.unit(travel), frame.axes.north) > .995,
                    "mount artwork faces committed forward, sideways, diagonal and reverse movement");
            const auto pose = actor_mount_rig({space, actor.position, space.frame(actor.position, actor.yaw)},
                                              actor, world->time());
            const auto &pelvis = pose->skeleton[Bone::Pelvis];
            const auto seated_forward = space.transport(pelvis.position, actor.position, pelvis.frame.north);
            require(space.dot(seated_forward, frame.axes.north) > .995,
                    "rider and saddle share the same travel heading");
            const auto heading = actor.mount.travel_yaw;
            world->player_intent({.target = {}, .facing = true});
            world->step();
            near(std::remainder(world->inspect(body)->mount.travel_yaw - heading, 2 * std::numbers::pi),
                 0, .001, "stopping retains the mount heading");
        }
        auto world = quiet(catalog, terrain);
        const auto body = world->spawn("core:swordsman", 0, terrain.surface(h3::origin()));
        require(body && world->use_mount(body), "unpossessed rider uses native mount admission");
        advance(*world, limits::mount_cast_ticks + 1);
        require(world->inspect(body)->mount.riding(), "unpossessed rider completes the cast");
        auto controls = std::make_shared<MountedRouteControls>();
        controls->goal = terrain.surface(space.offset(world->inspect(body)->position, 25, 0, 0));
        world->set_actor_control_source(controls);
        world->ai = true;
        advance(*world, 24);
        const auto &actor = *world->inspect(body);
        require(actor.values.velocity > 0 && actor.mount.riding(), "scripted rider physically follows its objective");
        require(space.dot(space.unit(actor.velocity_tangent), space.frame(actor.position, actor.yaw).north) > .98,
                "mounted routed AI faces its path despite a conflicting distant look request");
    }
}

void geometries(const Catalog &catalog) {
    for (const auto geometry : {h3::Geometry::Flat, h3::Geometry::Spherical}) {
        auto recipe = catalog.maps[0];
        recipe.geometry = geometry;
        recipe.relief = 0;
        recipe.rolling_hills = false;
        recipe.generate_scenery = false;
        recipe.curvature_radius = 80;
        recipe.closed_ground = geometry == h3::Geometry::Spherical;
        Terrain terrain(recipe, 8147, geometry == h3::Geometry::Flat ? 0 : 48);
        auto world = quiet(catalog, terrain);
        const auto body = rider(*world);
        mount(*world, body);
        const auto &space = terrain.space();
        const auto before = world->inspect(body)->position;
        world->player_intent({.east = .6, .north = .8, .target = {}, .facing = true});
        world->step();
        const auto &actor = *world->inspect(body);
        near(space.dist(before, actor.position), actor.movement_speed() * limits::step, .001,
             "mounted physical movement is valid in flat and spherical geometry");
        require(actor_mount_rig({space, actor.position, space.frame(actor.position, actor.yaw)}, actor, world->time()).has_value(),
                "native riding articulation supports flat and spherical geometry");
        interiors(catalog, terrain);
    }
}

void death_camera(const Catalog &catalog, const Terrain &terrain) {
    auto world = quiet(catalog, terrain);
    const auto body = rider(*world);
    const auto feet = world->inspect(body)->position;
    CameraRig camera;
    camera.focus(feet, 7);
    camera.toggle_first_person();
    require(!hold_death_camera(camera, *world, body), "a living player retains their camera");
    require(world->kill(body), "death-camera fixture uses a real lethal outcome");
    world->step();
    require(hold_death_camera(camera, *world, body) && !camera.first_person && camera.death_hold,
            "death automatically shows the fallen character in third person");
    near(terrain.space().dist(camera.target, feet), .65, .01, "death view stays beside the fallen character");
    advance(*world, 30);
    require(hold_death_camera(camera, *world, body), "camera still shows the death after one second");
    advance(*world, 9);
    require(!hold_death_camera(camera, *world, body) && !camera.death_hold,
            "camera permits the automatic graveyard handoff after the short death hold");
}

void render(const std::filesystem::path &root, const Catalog &catalog, const Terrain &terrain,
            const std::filesystem::path &output) {
    std::filesystem::create_directories(output);
    AppRuntime runtime;
    runtime.initialize({.width = 1280, .height = 800, .hidden = true, .silent_audio = true}, root / "assets");
    Renderer renderer(catalog, terrain);
    Input input;
    Settings settings;
    const auto capture = [&](World &world, Handle body, const std::string &name, bool first_person = false,
                             bool mounting_side = false) {
        const auto &space = terrain.space();
        const auto &actor = *world.inspect(body);
        CameraRig rig;
        rig.focus(actor.position, 6.8);
        if (first_person)
            rig.toggle_first_person();
        rig.pitch = first_person ? .08 : .26;
        rig.yaw = first_person ? std::numbers::pi : mounting_side ? -1.02 : 1.02;
        rig.set_mounted(actor.mount.phase != MountPhase::Foot);
        const bool eye = rig.first_person;
        rig.track(space, activity_camera_target(space, actor, actor.position,
                  eye ? CameraRig::eye_height : CameraRig::orbit_height, world.time(), eye), true);
        require(actor.mount.phase == MountPhase::Foot || !eye, "native mounted render cannot select first person");
        for (unsigned frame = 0; frame < 3; ++frame) {
            runtime.new_frame();
            configure_hud_scale(hud_viewport_scale(1280,800,settings.ui_scale));
            ImGui::NewFrame();
            renderer.draw(world, rig.view(space, 1.6), 1280, 800, {}, eye ? body : Handle{},
                          nullptr, 1, eye);
            draw_content_character_hud(runtime,world,body,input,settings,false,true);
            ImGui::Render();
            runtime.draw_content_ui();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (frame == 2)
                renderer.screenshot(output / (name + ".bmp"), 1280, 800);
            runtime.swap();
        }
        require(renderer.stats().triangles > 1000, "native frame includes procedural world and mounted presentation");
    };
    constexpr std::array classes{"core:swordsman", "core:archer", "core:cleric", "core:arcanist",
                                  "core:oathkeeper", "core:infiltrator"};
    for (const auto *base : classes) {
        auto world = quiet(catalog, terrain);
        const auto body = rider(*world, base);
        mount(*world, body);
        capture(*world, body, catalog.units.at(base).mount);
        require(renderer.stats().visible_actors == 1, "native rendered frame includes the living mounted identity");
    }
    auto world = quiet(catalog, terrain);
    const auto body = rider(*world);
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.scancode = input.binding(Action::Mount);
    input.event(key, false);
    require(input.pressed(Action::Mount) && world->queue_player_mount(body),
            "semantic mount keyboard binding reaches the production native request");
    world->step();
    capture(*world, body, "state-mount-start");
    advance(*world, 22);
    capture(*world, body, "state-mount-approach");
    advance(*world, 23);
    capture(*world, body, "state-mounting");
    advance(*world, 21);
    capture(*world, body, "state-mount-swing");
    capture(*world, body, "state-mount-swing-left", false, true);
    advance(*world, 24);
    world->jump(body);
    advance(*world, 16);
    capture(*world, body, "state-flourish");
    advance(*world, 45);
    capture(*world, body, "state-mounted-forced-third", true);
    world->player_intent({.north = .8, .target = {}, .facing = true});
    advance(*world, 11);
    capture(*world, body, "state-moving");
    world->player_intent({.east = -.7, .north = -.7, .target = {}, .facing = true});
    advance(*world, 7);
    capture(*world, body, "state-backwards-strafe");
    world->player_intent({.east = 1, .target = {}, .facing = true});
    advance(*world, 18);
    capture(*world, body, "state-strafe-facing-travel");
    world->player_intent({.target = {}, .facing = true});
    world->step();
    world->queue_player_mount(body);
    world->step();
    advance(*world, 21);
    capture(*world, body, "state-dismounting");
    advance(*world, 31);
    capture(*world, body, "state-dismount-landed");
    auto daze = dazed_world(catalog, terrain);
    capture(*daze, daze->possessed(), "state-dazed");
    auto routed = quiet(catalog, terrain);
    const auto bot = routed->spawn("core:swordsman", 0, terrain.surface(h3::origin()));
    require(bot && routed->use_mount(bot), "rendered bot requests mount through native admission");
    advance(*routed, limits::mount_cast_ticks + 1);
    auto controls = std::make_shared<MountedRouteControls>();
    controls->goal = terrain.surface(terrain.space().offset(routed->inspect(bot)->position, 25, 0, 0));
    routed->set_actor_control_source(controls);
    routed->ai = true;
    advance(*routed, 24);
    capture(*routed, bot, "state-ai-riding-route");
    MotionHistory death_motion;
    auto dying = quiet(catalog, terrain);
    const auto victim = rider(*dying);
    const auto death_point = dying->inspect(victim)->position;
    death_motion.begin_step(*dying);
    dying->step();
    death_motion.end_step(*dying);
    death_motion.begin_step(*dying);
    require(dying->kill(victim), "rendered death uses the native actor lifecycle");
    dying->step();
    death_motion.end_step(*dying);
    CameraRig death_view;
    death_view.focus(death_point, 7.2);
    death_view.yaw = 1.02;
    for (const auto tick : {0u, 7u, 18u, 33u, 40u}) {
        while (dying->stats().ticks < tick + 2) {
            death_motion.begin_step(*dying);
            dying->step();
            death_motion.end_step(*dying);
        }
        const bool held = hold_death_camera(death_view, *dying, victim);
        require(held == (tick < 37), "rendered camera hold matches the native corpse clock");
        if (!held) death_view.focus(terrain.surface(terrain.space().offset(death_point, 14, 0, 0)), 18);
        runtime.new_frame();
        renderer.draw(*dying, death_view.view(terrain.space(), 1.6), 1280, 800, {}, {}, &death_motion, 1, false);
        renderer.screenshot(output / ("state-death-" + std::to_string(tick) + ".bmp"), 1280, 800);
        runtime.swap();
    }
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2 && argc != 3)
            throw std::runtime_error("Expected repository root and optional capture directory");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        auto recipe = catalog.maps[0];
        recipe.relief = 0;
        recipe.rolling_hills = false;
        recipe.generate_scenery = false;
        const Terrain terrain(recipe, 8147);
        class_mounts(catalog, terrain);
        cast_admission(catalog, terrain);
        combat_threat_admission(catalog, terrain);
        mount_into_projectile_path(catalog, terrain);
        attacks_and_speed(catalog, terrain);
        interiors(catalog, terrain);
        dazed(catalog, terrain);
        authored_areas(root, catalog);
        art(catalog, terrain);
        geometries(catalog);
        travel_facing(catalog);
        death_camera(catalog, terrain);
        if (argc == 3)
            render(root, catalog, terrain, argv[2]);
        std::cout << "mounts passed " << assertions << " checks\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "mounts failed after " << assertions << " checks: " << error.what() << '\n';
        return 1;
    }
}
