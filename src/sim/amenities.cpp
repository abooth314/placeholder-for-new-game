#include "sim/world.hpp"
#include <cmath>

namespace curved {
namespace {
constexpr double use_range = 1.65, arrival_range = .36, danger_range = 12.;

bool can_use_amenity(const Actor &actor, const UnitDef &unit, double time) {
    return unit.has(Capability::Move) && !unit.has(Capability::Siege) && !unit.mechanical &&
           actor.role != ActorRole::Animal && !actor.airborne && !actor.step_target &&
           actor.weapon.phase == WeaponPhase::Idle && !actor.mount.traveling() &&
           actor.guard_raise < .2 && !actor.action_disabled(time);
}
} // namespace

bool World::amenity_available(int index, Handle actor) const {
    if (index < 0 || static_cast<std::size_t>(index) >= amenities_.size())
        return false;
    const auto &station = amenities_[index];
    return station.building->enabled && (station.occupant == actor || !inspect(station.occupant));
}

const Actor *World::amenity_threat(const Actor &actor) const {
    const auto &h = terrain_.space();
    for (auto handle : spatial_.query(actor.position, danger_range, h))
        if (const auto *enemy = inspect(handle); enemy && relation(actor.faction, enemy->faction) == -1 &&
            h.dist(actor.position, enemy->position) <= danger_range && sees_actor(actor, *enemy))
            return enemy;
    return nullptr;
}

const BuildingAmenity *World::nearby_amenity(Handle handle) const {
    const auto *actor = inspect(handle);
    if (!actor || actor->controller != Controller::Player || actor->activity || player_noclip())
        return nullptr;
    const auto &unit = catalog_.units.at(actor->base);
    if (!can_use_amenity(*actor, unit, time()))
        return nullptr;
    const auto &h = terrain_.space();
    double best_distance = use_range;
    const BuildingAmenity *best = nullptr;
    for (int i = 0; i < static_cast<int>(amenities_.size()); ++i) {
        const auto &station = amenities_[i];
        if (!amenity_available(i, handle) ||
            h.distance_key(actor->position, station.approach) >= h.distance_limit(best_distance))
            continue;
        const double distance = h.dist(actor->position, station.approach);
        if (std::abs(h.height(station.approach) - h.height(actor->position)) < .51 &&
            position_clear(station.approach, unit.radius, handle) &&
            (distance < .02 || static_segment(actor->position, station.approach, unit.radius))) {
            best_distance = distance;
            best = &station;
        }
    }
    return best && !amenity_threat(*actor) ? best : nullptr;
}

bool World::start_activity(Actor &actor, int index, bool player_route) {
    const auto &unit = catalog_.units.at(actor.base);
    if (actor.activity || !amenity_available(index, actor.handle) || !can_use_amenity(actor, unit, time()) ||
        amenity_threat(actor))
        return false;
    auto &station = amenities_[index];
    const auto &h = terrain_.space();
    if (!position_clear(station.approach, unit.radius, actor.handle))
        return false;
    const double distance = h.dist(actor.position, station.approach);
    if (distance > arrival_range && (!player_route || !move_to(actor.handle, station.approach)))
        return false;
    actor.activity = BuildingUse{station.pose, index, ActivityPhase::Approach, time()};
    station.occupant = actor.handle;
    if (distance <= arrival_range)
        enter_activity(actor);
    return true;
}

void World::enter_activity(Actor &actor) {
    auto &use = *actor.activity;
    use.phase = ActivityPhase::Enter;
    use.phase_at = time();
    actor.moving = false;
    actor.manual_intent = false;
    actor.route.clear();
    cancel_route(actor);
    set_sneak(actor, false);
}

void World::leave_activity(Actor &actor) {
    auto &use = *actor.activity;
    if (use.phase == ActivityPhase::Approach) {
        clear_activity(actor);
    } else if (use.phase != ActivityPhase::Leave) {
        use.leave_from = activity_weight(use, time());
        use.phase_at = time();
        use.phase = ActivityPhase::Leave;
    }
}

void World::clear_activity(Actor &actor) {
    if (!actor.activity)
        return;
    const auto use = *actor.activity;
    actor.activity.reset();
    if (use.amenity >= 0 && amenities_[use.amenity].occupant == actor.handle)
        amenities_[use.amenity].occupant = {};
    if (use.phase == ActivityPhase::Approach) {
        cancel_route(actor);
        actor.route.clear();
        actor.moving = actor.manual_intent = false;
    }
}

bool World::interact_amenity(Handle handle) {
    auto *actor = entities_.get(handle);
    if (!actor || actor->controller != Controller::Player)
        return false;
    if (actor->activity) {
        leave_activity(*actor);
        return true;
    }
    const auto *station = nearby_amenity(handle);
    return station && start_activity(*actor, static_cast<int>(station - amenities_.data()), true);
}

void World::update_activity(Actor &actor) {
    if (!actor.activity)
        return;
    auto &use = *actor.activity;
    const bool player = actor.controller == Controller::Player;
    const auto &unit = catalog_.units.at(actor.base);
    const bool command = player && (std::hypot(input_.east, input_.north) > .01 || input_.primary ||
                                    input_.ability || input_.secondary || input_.extra_ability_taps);
    if (!can_use_amenity(actor, unit, time()) || !amenity_available(use.amenity, actor.handle) || command ||
        (player && player_noclip()) || (!player && (actor.tactical_order || actor.duty.alerted_until > time()))) {
        clear_activity(actor);
        return;
    }
    if (const auto *enemy = amenity_threat(actor)) {
        clear_activity(actor);
        if (!player) {
            actor.duty.post = -1;
            actor.duty.post_yaw.reset();
            actor.duty.alert_point = enemy->position;
            actor.duty.alerted_until = time() + 3.5;
            actor.think_at = stats_.ticks;
        }
        return;
    }
    const auto &station = amenities_[use.amenity];
    const auto distance = terrain_.space().dist(actor.position, station.approach);
    if (use.phase == ActivityPhase::Approach) {
        if (distance <= arrival_range)
            enter_activity(actor);
        else if (!actor.moving || time() - use.phase_at > 4)
            clear_activity(actor);
        return;
    }
    if (distance > arrival_range + .12 || actor.moving) {
        clear_activity(actor);
        return;
    }
    if (use.phase == ActivityPhase::Leave) {
        if (activity_stage(use, time()) >= 1) {
            clear_activity(actor);
            if (!player)
                actor.think_at = stats_.ticks;
        }
    } else if (!player && time() >= actor.duty.change_at) {
        leave_activity(actor);
    } else if (use.phase == ActivityPhase::Enter && activity_stage(use, time()) >= 1) {
        use.phase = ActivityPhase::Active;
        use.phase_at = time();
    }
}
} // namespace curved
