#include "sim/world.hpp"
#include <cmath>
#include <cstdlib>

namespace curved {
bool World::configure_prop_health(Handle handle, double maximum) {
    const auto *object = static_object(handle);
    if (!object || ((handle.ref >> 28) & 15) != 9 || !std::isfinite(maximum) ||
        maximum <= 0 || maximum > ActorValues::max_pool_change)
        return false;
    auto &prop = objects_[static_cast<std::uint32_t>(handle.ref) & 0x0fffffffU];
    prop.damageable = true;
    prop.health = prop.max_health = maximum;
    return true;
}

bool World::damage_prop(Handle handle, double amount, int faction, combat_ai::Credit credit, RefId source) {
    const auto *object = static_object(handle);
    if (!object || !object->enabled || !object->damageable || object->health <= 0 ||
        !std::isfinite(amount) || amount <= 0 || amount > ActorValues::max_pool_change ||
        !valid_faction(faction) || !valid_faction(object->faction) || relation(faction, object->faction) != -1)
        return false;
    auto &prop = objects_[static_cast<std::uint32_t>(handle.ref) & 0x0fffffffU];
    const auto before = prop.health;
    prop.health = std::max(0., prop.health - amount);
    // Structure damage is a committed native contact. Keep the original
    // decision through projectile flight and delayed planted charges.
    if (auto *attacker = combat_source(faction, source))
        attacker->combat_state.engage(stats_.ticks, stats_.ticks + limits::combat_grace_ticks);
    if (credit)
        reward_objective(credit, static_cast<float>((before - prop.health) / prop.max_health * .8 +
                                                    (prop.health == 0 ? .25 : 0.)));
    if (prop.health == 0) {
        set_prop_enabled(handle, false);
        feedback("core:collapse", prop.position, Feedback::Collapse, faction);
    }
    if (prop_damage_observer_)
        prop_damage_observer_({handle, source, faction, before - prop.health, prop.health == 0, credit});
    return true;
}

bool World::set_prop_pose(Handle handle, h3::Vec point, double yaw) {
    const auto *object = static_object(handle);
    const auto &space = terrain_.space();
    if (!object || !object->kinematic || !object->enabled || !terrain_.valid_position(point) || !std::isfinite(yaw))
        return false;
    auto &prop = objects_[static_cast<std::uint32_t>(handle.ref) & 0x0fffffffU];
    struct Rider { Handle handle; h3::Vec point; double yaw, facing, weapon_yaw; };
    std::vector<Rider> riders;
    const auto old = prop.position;
    if (old.t==point.t && old.x==point.x && old.y==point.y && old.z==point.z && prop.yaw==yaw) return true;
    const auto frame = object_frame(prop, space);
    // Only a surface-bearing prop can own authored_footing. Bound that exact
    // support search before asking about every actor for every moving fitting.
    // This matters on ships with dozens of decorative, non-walkable children.
    static const bool support_cull = std::getenv("CURVED_DISABLE_KINEMATIC_SUPPORT_CULL") == nullptr;
    double support_reach = 0.;
    if(support_cull)
        for(std::size_t i=0;i<prop.walk_surfaces.size();++i)
            support_reach=std::max(support_reach,surface_geometry(prop,space,i).bound);
    for (auto handle : entities_.live())
        if (const auto *actor = inspect(handle); actor && !actor->vehicle && !actor->attached_to && !actor->airborne)
            if (!support_cull || (!prop.walk_surfaces.empty() &&
                space.distance_key(old,actor->position)<=space.distance_limit(support_reach+.33)))
            if (const auto footing = authored_footing(actor->position); footing && footing->object == &prop) {
                const auto offset = space.log(old, actor->position);
                const auto p = space.offset(point, space.dot(offset, frame.east), space.dot(offset, frame.up),
                                            space.dot(offset, frame.north), yaw);
                if (!space.valid(p)) return false;
                const double radius=catalog_.units.at(actor->base).radius;
                if (!static_clear(p,radius,-1,prop.handle)) return false;
                riders.push_back({handle, p, space.transport_yaw(old, point, actor->yaw - prop.yaw + yaw),
                                 space.transport_yaw(old, point, actor->facing_yaw - prop.yaw + yaw),
                                 space.transport_yaw(old, point, actor->weapon.yaw - prop.yaw + yaw)});
            }
    prop.position = point;
    prop.yaw = yaw;
    prop.geometry.valid = false;
    ++geometry_revision_;
    for (const auto &rider : riders)
        if (auto *actor = entities_.get(rider.handle)) {
            const auto before = actor->position;
            actor->velocity_tangent = space.transport(actor->position, rider.point, actor->velocity_tangent);
            actor->position = rider.point;
            actor->yaw = rider.yaw;
            if (space.dist(before, rider.point) > 1e-8) {
                actor->platform_velocity = space.transport(before, rider.point, space.log(before, rider.point)) * (1. / limits::step);
                actor->platform_velocity_tick = stats_.ticks;
            }
            if (autonomous_policy(actor->handle)) {
                actor->facing_yaw = rider.facing;
                if (actor->weapon.phase != WeaponPhase::Idle) actor->weapon.yaw = rider.weapon_yaw;
                if (actor->combat_look)
                    actor->combat_look->yaw = actor->facing_yaw;
            }
            actor->support_known = false;
            cancel_route(*actor);
        }
    spatial_.rebuild(entities_, space);
    sync_vehicle_passengers();
    return true;
}

bool World::configure_vehicle(Handle handle, bool launcher) {
    auto *actor = entities_.get(handle);
    if (!actor || !catalog_.units.at(actor->base).mechanical || !catalog_.units.at(actor->base).has(Capability::Siege))
        return false;
    actor->boardable = true;
    actor->vehicle_launcher = launcher;
    actor->ai = false;
    return true;
}

bool World::attach_actor(Handle child, Handle parent, std::array<double,3> offset, double yaw) {
    auto *actor=entities_.get(child);const auto info=object(parent);
    const auto *carrier=inspect(parent);const auto *platform=static_object(parent);
    if (!actor || !actor->boardable || actor->vehicle || actor->driver || child==parent || !info || actor->faction!=info->faction ||
        !std::isfinite(yaw) || !std::ranges::all_of(offset,[](double x){return std::isfinite(x)&&std::abs(x)<=64.;}) ||
        (carrier?(!carrier->boardable || bool(carrier->attached_to)):(!platform || !platform->kinematic || !platform->enabled))) return false;
    actor->attached_to=parent;actor->attachment_offset=offset;actor->attachment_yaw=yaw;
    cancel_route(*actor);actor->moving=false;sync_vehicle_passengers();return true;
}

bool World::board_vehicle(Handle passenger, Handle vehicle) {
    auto *rider = entities_.get(passenger), *rig = entities_.get(vehicle);
    const auto *carrier=rig&&rig->attached_to?inspect(rig->attached_to):nullptr;
    // A seat on a vehicle is boarded by touching that carrying body. A cannon
    // fixed to a prop still requires approaching its actual station on deck.
    const auto boarding_point=carrier?carrier->position:rig?rig->position:h3::Vec{};
    const double reach=rig?4.+catalog_.units.at(carrier?carrier->base:rig->base).radius:0.;
    if (!rider || !rig || !rig->boardable || rig->driver || rider->vehicle || rider->boardable ||
        rider->faction != rig->faction || rider->airborne || rider->action_disabled(time()) ||
        terrain_.space().dist(rider->position, boarding_point) > reach ||
        !line_of_sight(terrain_.space().offset(rider->position, 0, 1.25, 0),
                       terrain_.space().offset(boarding_point, 0, .85, 0)))
        return false;
    if (rig->attached_to) {
        const auto parent = object(rig->attached_to);
        const auto *platform = static_object(rig->attached_to);
        if (!parent || (platform && !platform->enabled)) return false;
    }
    const bool player = possessed_ == passenger;
    dismount(*rider, false);
    cancel_route(*rider);
    rider->moving = false;
    rider->weapon = {};
    rider->vehicle = vehicle;
    rider->solid_body = false;
    rig->driver = passenger;
    rig->ai = rider->ai;
    if (player) possess(vehicle);
    sync_vehicle_passengers();
    return true;
}

bool World::leave_vehicle(Handle passenger) {
    auto *rider = entities_.get(passenger);
    if (!rider || !rider->vehicle) return false;
    const auto vehicle = rider->vehicle;
    auto *rig = entities_.get(vehicle);
    if (rig && rig->driver != passenger) return false;
    const auto &space = terrain_.space();
    const auto origin = rig ? rig->position : rider->position;
    const double yaw = rig ? rig->yaw : rider->yaw;
    const double radius = catalog_.units.at(rider->base).radius;
    const double exit_distance=rig?std::max(2.8,catalog_.units.at(rig->base).radius+radius+1.):2.8;
    std::optional<h3::Vec> exit;
    for (const double angle : {1.57, -1.57, 3.14, 0.}) {
        const auto point = space.offset(origin, std::sin(angle) * exit_distance, 0, std::cos(angle) * exit_distance, yaw);
        const auto foot = walking_surface(point, origin, radius);
        if (foot && position_clear(*foot, radius, passenger)) { exit = foot; break; }
    }
    const auto parent=rig&&rig->attached_to?object(rig->attached_to):std::nullopt;
    const auto *parent_prop=rig&&rig->attached_to?static_object(rig->attached_to):nullptr;
    const bool orphaned=rig&&rig->attached_to&&(!parent||(parent_prop&&!parent_prop->enabled));
    if (!exit && rig && !orphaned) return false;
    rider->vehicle = {};
    rider->solid_body = true;
    rider->position = exit.value_or(origin);
    rider->support_known = false;
    if (rig) { rig->driver = {}; rig->moving = rig->ai = false; }
    if (possessed_ == vehicle) possess(passenger);
    if (!exit) { rider->airborne = true; rider->vertical_speed = 0; rider->landing_harness = true; }
    spatial_.rebuild(entities_, space);
    return true;
}

bool World::launch_vehicle_passenger(Handle vehicle) {
    const auto *rig=inspect(vehicle);
    if (!rig || !rig->boardable || !rig->vehicle_launcher || !rig->driver) return false;
    const auto rider=rig->driver;const auto origin=rig->position;
    const auto frame=terrain_.space().frame(origin,rig->yaw);
    if (!leave_vehicle(rider)) return false;
    const auto *actor=inspect(rider);if (!actor) return false;
    return launch_actor(rider,terrain_.space().transport(origin,actor->position,frame.north*19.+frame.up*17.),true);
}

void World::sync_vehicle_passengers() {
    const auto handles=entities_.live();const auto &space=terrain_.space();
    for (const auto handle:handles)if (auto *actor=entities_.get(handle);actor&&actor->attached_to) {
        const auto info=object(actor->attached_to);
        const auto *platform=static_object(actor->attached_to);
        if (!info || (platform&&!platform->enabled)) {
            if(actor->driver)leave_vehicle(actor->driver);
            if(possessed_==handle)release();
            withdraw_actor(handle);continue;
        }
        const auto old=actor->position;
        const auto point=space.offset(info->position,actor->attachment_offset[0],actor->attachment_offset[1],actor->attachment_offset[2],info->yaw);
        actor->position=point;
        if (space.dist(old, point) > 1e-8) {
            actor->platform_velocity = space.transport(old, point, space.log(old, point)) * (1. / limits::step);
            actor->platform_velocity_tick = stats_.ticks;
        }
        const bool autonomous = autonomous_policy(handle);
        if (actor->controller==Controller::Player || autonomous) {
            actor->yaw=space.transport_yaw(old,point,actor->yaw);
            actor->facing_yaw=space.transport_yaw(old,point,actor->facing_yaw);
            if(actor->combat_look)actor->combat_look->yaw=space.transport_yaw(old,point,actor->combat_look->yaw);
            if(autonomous&&actor->weapon.phase!=WeaponPhase::Idle)
                actor->weapon.yaw=space.transport_yaw(old,point,actor->weapon.yaw);
            if(actor->controller==Controller::Player)carry_player_intent(*actor,old);
        } else actor->yaw=space.transport_yaw(info->position,point,info->yaw+actor->attachment_yaw);
        actor->weapon.previous=space.isometry(actor->weapon.previous.t==0?old:actor->weapon.previous,old,point);
        actor->moving=actor->airborne=false;actor->support_known=false;
    }
    for (const auto handle : handles)
        if (auto *actor = entities_.get(handle); actor) {
            if (actor->driver && !inspect(actor->driver)) { actor->driver={}; actor->ai=actor->moving=false; }
            if (!actor->vehicle) continue;
            if (const auto *rig = inspect(actor->vehicle)) {
                const double seat_scale=std::max(1.,catalog_.units.at(rig->base).radius/1.3);
                actor->position = terrain_.space().offset(rig->position, 0, 1.15*seat_scale, -.45*seat_scale, rig->yaw);
                actor->yaw = rig->yaw;
                actor->airborne = actor->moving = false;
                actor->velocity_tangent={};actor->values.velocity=0;
                actor->platform_velocity=rig->platform_velocity;
                actor->platform_velocity_tick=rig->platform_velocity_tick;
            } else leave_vehicle(handle);
        }
}

bool World::launch_actor(Handle handle, h3::Vec velocity, bool harness) {
    auto *actor = entities_.get(handle);
    const auto &space = terrain_.space();
    if (!actor || actor->vehicle || actor->boardable || !std::isfinite(velocity.t) || !std::isfinite(velocity.x) ||
        !std::isfinite(velocity.y) || !std::isfinite(velocity.z) ||
        !std::isfinite(space.norm(velocity)) || space.norm(velocity) > 50.) return false;
    velocity = space.project(actor->position, velocity);
    if (space.norm(velocity)>50.) return false;
    dismount(*actor, false);
    cancel_route(*actor);
    const auto up = space.up(actor->position);
    actor->vertical_speed = space.dot(velocity, up);
    actor->air_velocity = velocity - up * actor->vertical_speed;
    actor->airborne = actor->launched = true;
    actor->landing_harness = harness;
    actor->support_known = actor->moving = false;
    return true;
}
} // namespace curved
