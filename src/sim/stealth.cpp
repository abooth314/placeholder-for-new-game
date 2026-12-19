#include "sim/world.hpp"
#include "sim/animals.hpp"
#include "sim/combat_drill.hpp"
#include <cmath>
#include <cstdlib>

namespace curved {
namespace {
constexpr unsigned observe_every = 3;

const AwarenessContact *memory(const Actor &observer, Handle target, double now) {
    const auto it = std::find_if(observer.awareness.begin(), observer.awareness.end(), [&](const auto &entry) {
        return entry.target == target && entry.expires_at > now;
    });
    return it == observer.awareness.end() ? nullptr : &*it;
}

AwarenessContact &remember(Actor &observer, Handle target) {
    for (auto &entry : observer.awareness)
        if (entry.target == target)
            return entry;
    if (observer.awareness.size() >= limits::observations) {
        auto &oldest = *std::min_element(observer.awareness.begin(), observer.awareness.end(),
                                         [](const auto &a, const auto &b) { return a.expires_at < b.expires_at; });
        oldest = {target, {}};
        return oldest;
    }
    return observer.awareness.emplace_back(AwarenessContact{target, {}});
}

double forward_component(const h3::Space &space, const Actor &observer, const Actor &target) {
    const double yaw = observer.controller == Controller::Player && observer.facing_requested
                           ? observer.facing_yaw : observer.yaw;
    return space.dot(space.log(observer.position, target.position), space.frame(observer.position, yaw).north);
}
} // namespace

Awareness World::awareness(Handle observer, Handle target) const {
    const auto *watcher = inspect(observer), *subject = inspect(target);
    if (!watcher || !subject || relation(watcher->faction, subject->faction) != -1)
        return Awareness::Unaware;
    const auto *record = memory(*watcher, target, time());
    if (subject->sneaking && uses_pvp_stealth(*watcher, *subject)) {
        if (sees_actor(*watcher, *subject))
            return Awareness::Alert;
        if (record && record->state == Awareness::Alert)
            return Awareness::Suspicious;
    }
    if (record)
        return record->state;
    return Awareness::Unaware;
}

bool World::tracks_hostile(const Actor &observer, const Actor &target) const {
    if (!target.sneaking || relation(observer.faction, target.faction) != -1)
        return true;
    if (uses_pvp_stealth(observer, target)) {
        const double distance = terrain_.space().dist(observer.position, target.position);
        return pvp_stealth_proximity(observer, target, distance) == StealthExposure::Spotted;
    }
    const auto *record = memory(observer, target.handle, time());
    return record && record->state == Awareness::Alert && time() - record->seen_at <= combat_number(catalog_, "stealth.lost_sight_delay", .22);
}

bool World::uses_pvp_stealth(const Actor &observer, const Actor &target) const {
    return battleground_stealth_ && observer.role == ActorRole::Field && target.role == ActorRole::Field;
}

StealthExposure World::pvp_stealth_proximity(const Actor &observer, const Actor &target, double distance,
                                            bool check_warning) const {
    if (!combat || stats_.ticks < target.sneak_cover_until)
        return StealthExposure::Hidden;
    const double scale = std::sqrt(std::min(4., target.values.effective(Value::StealthDetectability)));
    if (scale <= 0.)
        return StealthExposure::Hidden;
    if (distance <= combat_number(catalog_, "stealth.contact_range", 1.35) * std::min(1., scale))
        return StealthExposure::Spotted;
    const double reach = combat_number(catalog_, "stealth.front_range", 5.5) * scale;
    const double limit = check_warning ? std::min(combat_number(catalog_, "stealth.vision_range", 13.5), reach + combat_number(catalog_, "stealth.warning_margin", 1.5) * scale) : reach;
    if (distance > limit || forward_component(terrain_.space(), observer, target) < combat_number(catalog_, "stealth.front_cosine", .26) * distance)
        return StealthExposure::Hidden;
    return distance <= reach ? StealthExposure::Spotted : StealthExposure::NearDetection;
}

int World::player_view_faction() const {
    if (const auto *observer = inspect(possessed_))
        return observer->faction;
    return player_respawning() ? player_faction_ : -1;
}

bool World::visible_to_player(const Actor &target, int viewer_team, Handle spectator) const {
    const auto *observer = inspect(spectator ? spectator : possessed_);
    if (spectator && observer)
        viewer_team = observer->faction;
    else if (viewer_team < 0)
        viewer_team = player_view_faction();
    return !target.sneaking || viewer_team < 0 || relation(viewer_team, target.faction) == 1 ||
           (observer && observer->faction == viewer_team &&
            relation(viewer_team, target.faction) == -1 && sees_actor(*observer, target));
}

// The bot scheduler knows which pilots will request contacts on this
// tick. Warm only the immutable terrain part of their likely sight rays,
// sharing the same worker group as the neural sensors. No result grants
// sight. The normal observation still checks the live actor, concealment,
// structure intersections and exact endpoints after preceding commands.
void World::prepare_actor_sight(std::span<const RefId> observers,std::span<const Handle> candidates,
                                double reach) const {
    const auto &layout=terrain_.recipe().layout;
    thread_local const bool skip=std::getenv("CURVED_SERIAL_TERRAIN_SIGHT") ||
        std::getenv("CURVED_DISABLE_TERRAIN_SIGHT_CACHE") || std::getenv("CURVED_DISABLE_BOT_SIGHT_BATCH");
    if(skip || !layout || !layout->parallel_terrain_sight || observers.size()<2 ||
       observers.size()>16 || candidates.size()>96 || candidates.empty())return;
    const auto &space=terrain_.space();
    std::vector<TerrainRay> rays;
    rays.reserve(observers.size()*candidates.size());
    for(const auto id:observers) {
        const auto *eye=inspect(resolve(id));
        if(!eye || eye->sneaking)continue;
        const auto from=space.offset(eye->position,0,1.55,0);
        for(const auto handle:candidates) {
            const auto *other=inspect(handle);
            if(!other || eye==other || other->sneaking || other->role==ActorRole::Animal ||
               space.dist(eye->position,other->position)>reach)continue;
            rays.push_back({from,space.offset(other->position,0,1.23,0)});
        }
    }
    if(rays.size()>=8)
        terrain_sight_batch_.run(terrain_,rays,epoch(),geometry_revision_);
}

bool World::sees_actor(const Actor &observer, const Actor &target) const {
    if (!tracks_hostile(observer, target))
        return false;
    if (const auto &animal = catalog_.units.at(target.base).animal) {
        const auto &h = terrain_.space();
        return line_of_sight(h.offset(observer.position, 0, observer.sneaking ? 1.2 : 1.55, 0),
                             animal_body_center(h, *animal, target.position, target.yaw));
    }
    if (!observer.sneaking && !target.sneaking)
        return sees_actor(observer.position, target.position);
    return sneak_sightline(observer, target);
}

bool World::sneak_sightline(const Actor &observer, const Actor &target) const {
    const auto &h = terrain_.space();
    return line_of_sight(h.offset(observer.position, 0, 1.55 - (observer.sneaking ? sneak_crouch : 0), 0),
                         h.offset(target.position, 0, 1.23 - (target.sneaking ? sneak_crouch : 0), 0));
}

bool World::spots_actor(const Actor &observer, const Actor &target, double range) const {
    if (!tracks_hostile(observer, target))
        return false;
    const auto &h = terrain_.space();
    const double distance = h.dist(observer.position, target.position);
    if (distance > range)
        return false;
    if (target.sneaking && uses_pvp_stealth(observer, target) && relation(observer.faction, target.faction) == -1)
        return sneak_sightline(observer, target);
    if (distance > 2.2) {
        const auto f = h.frame(observer.position, observer.yaw);
        const auto ray = h.log(observer.position, target.position);
        const double north = h.dot(ray, f.north), east = h.dot(ray, f.east);
        if (north < .44 * std::hypot(east, north))
            return false;
    }
    if (distance < 18 || target.sneaking)
        return sees_actor(observer, target);
    const auto eye = h.offset(observer.position, 0, 1.55 - (observer.sneaking ? sneak_crouch : 0), 0);
    return line_of_sight(eye, h.offset(target.position, 0, 1.66, 0));
}

bool World::set_sneak(Actor &actor, bool enabled) {
    if (actor.sneaking == enabled ||
        (!catalog_.units.at(actor.base).has(Capability::Sneak) && (enabled || !actor.camouflage_until)))
        return false;
    if (enabled && (actor.mount.traveling() || actor.airborne || actor.sprinting || actor.weapon.phase != WeaponPhase::Idle ||
                    actor.action_disabled(time()) || (!actor.sneak_vanish_ready &&
                        (actor.combat_state.active(stats_.ticks) || actor.sneak_ready_at > time())) ||
                    !actor_supported(actor)))
        return false;
    actor.sneaking = enabled;
    actor.sneak_changed_at = time();
    const bool vanished = enabled && actor.sneak_vanish_ready;
    if (!enabled) {
        if (actor.camouflage_until) {
            const auto slot = actor.camouflage_slot;
            const double cooldown = std::max(0., actor.ability_ready_at[slot] - actor.camouflage_until);
            actor.camouflage_until = 0;
            actor.ability_ready_at[slot] = time() + cooldown;
        }
        actor.sneak_ready_at = time() + combat_number(catalog_, "stealth.reentry_time", 1.1);
        actor.sneak_cover_until = 0;
    } else if (vanished) {
        vanish(actor);
    }
    if (enabled) {
        const auto kind = vanished ? AbilityKind::Vanish : AbilityKind::Sneak;
        begin_ability_gesture(actor, kind, .46);
        ability_effect(kind, AbilityStage::Cast, actor.handle, actor.faction, actor.position);
        if (actor.handle == possessed_)
            sound(vanished ? "sneak-vanish" : "sneak-enter", {});
    }
    if (enabled && combat_drill_)
        combat_drill_->enter_sneak(actor, vanished);
    return true;
}

bool World::break_concealment(Handle source) {
    auto *actor = entities_.get(source);
    return actor && set_sneak(*actor, false);
}

void World::vanish(Actor &actor) {
    actor.sneak_vanish_ready = false;
    actor.sneak_ready_at = 0;
    actor.sneak_cover_until = stats_.ticks + combat_ticks(combat_number(catalog_, "stealth.cover_time", 1.));
    actor.think_at = 0;
    ++stats_.sneak_vanishes;
    for (auto handle : entities_.live()) {
        auto *observer = entities_.get(handle);
        if (!observer || relation(observer->faction, actor.faction) != -1)
            continue;
        if (observer->target == actor.handle || observer->queued_pursuit == actor.handle) {
            observer->target = {};
            observer->moving = false;
            observer->route.clear();
            cancel_route(*observer);
            observer->think_at = 0;
        }
        for (auto &contact : observer->awareness)
            if (contact.target == actor.handle && contact.state == Awareness::Alert && contact.expires_at > time()) {
                contact.state = Awareness::Suspicious;
                contact.suspicion = .2;
                contact.seen_at = -1;
                observer->think_at = 0;
                break;
            }
    }
}

void World::record_sneak_strike(Actor &actor, Handle target, bool opening, double health_before) {
    if (!opening && actor.sneak_finish_target != target)
        return;
    const auto *survivor = inspect(target);
    if (opening && (!survivor || survivor->values.health() < health_before)) {
        ++stats_.sneak_openings;
        if (combat_drill_)
            combat_drill_->sneak_opening(actor, target);
        combat_reward(actor.weapon.learning_credit, .12f);
        actor.sneak_finish_target = target;
        actor.sneak_finish_before = stats_.ticks + combat_ticks(combat_number(catalog_, "stealth.finish_time", 3.));
    }
    if (!survivor && actor.sneak_finish_target == target) {
        actor.sneak_vanish_ready |= stats_.ticks < actor.sneak_finish_before;
        if (actor.sneak_vanish_ready)
            combat_reward(actor.weapon.learning_credit, .18f);
        actor.sneak_finish_target = {};
        actor.sneak_finish_before = 0;
    }
}

void World::sneak_noise(Actor &actor, double range) {
    actor.noise_point = actor.position;
    actor.noise_range = range;
    actor.noise_until = time() + .22;
}

void World::warn_allies(const Actor &observer, const Actor &target) {
    const auto &h = terrain_.space();
    for (auto handle : spatial_.query(observer.position, combat_number(catalog_, "stealth.call_range", 7.), h)) {
        auto *ally = entities_.get(handle);
        if (!ally || ally == &observer || relation(observer.faction, ally->faction) != 1 ||
            relation(ally->faction, target.faction) != -1 || h.dist(observer.position, ally->position) > combat_number(catalog_, "stealth.call_range", 7.) ||
            !sees_actor(observer.position, ally->position))
            continue;
        auto &record = remember(*ally, target.handle);
        if (record.state == Awareness::Alert && record.expires_at > time())
            continue;
        record.last_known = target.position;
        record.state = Awareness::Suspicious;
        record.suspicion = std::max(.52, record.suspicion);
        record.expires_at = time() + combat_number(catalog_, "stealth.search_time", 3.2);
        record.stimulated_at = time();
        ally->think_at = 0;
    }
}

void World::reveal_sneak(Actor &actor, Handle witness) {
    if (!set_sneak(actor, false))
        return;
    sneak_noise(actor, 7.5);
    auto *target = entities_.get(witness);
    if (target && relation(target->faction, actor.faction) == -1) {
        auto &record = remember(*target, actor.handle);
        if (record.state != Awareness::Alert || record.expires_at <= time())
            ++stats_.sneak_alerts;
        record = {actor.handle, actor.position, 1, time() + combat_number(catalog_, "stealth.search_time", 3.2), time(), Awareness::Alert, time()};
        target->think_at = 0;
        warn_allies(*target, actor);
    }
}

void World::update_awareness(const std::vector<Handle> &handles) {
    const auto &h = terrain_.space();
    for (auto handle : handles)
        if (auto *observer = entities_.get(handle); observer && !observer->awareness.empty()) {
            std::erase_if(observer->awareness, [&](const AwarenessContact &entry) {
                const auto *target = inspect(entry.target);
                return entry.expires_at <= time() || !target || relation(observer->faction, target->faction) != -1;
            });
            for (auto &entry : observer->awareness) {
                const auto *target = inspect(entry.target);
                if (!target->sneaking)
                    continue;
                if (entry.state == Awareness::Alert && time() - entry.seen_at > combat_number(catalog_, "stealth.lost_sight_delay", .22)) {
                    entry.state = Awareness::Suspicious;
                    entry.suspicion = .62;
                    observer->think_at = 0;
                }
                if (entry.state == Awareness::Suspicious && time() - entry.stimulated_at > .36)
                    entry.suspicion = std::max(.08, entry.suspicion - .32 * limits::step);
            }
        }
    if (!combat)
        return;
    for (auto handle : handles) {
        const auto *target = inspect(handle);
        if (!target)
            continue;
        const bool sample = (stats_.ticks + (handle.ref & 0xffffffffU)) % observe_every == 0;
        const bool pvp_target = battleground_stealth_ && target->role == ActorRole::Field && target->sneaking;
        if ((!sample && !pvp_target) || !catalog_.units.at(target->base).has(Capability::Sneak))
            continue;
        const double detectability = target->sneaking ? target->values.effective(Value::StealthDetectability) : 1.;
        const double audible_range = std::min(combat_number(catalog_, "stealth.vision_range", 13.5), target->noise_range * detectability);
        const bool vanish_cover = target->sneaking && stats_.ticks < target->sneak_cover_until;
        for (auto nearby : spatial_.query(target->position, combat_number(catalog_, "stealth.vision_range", 13.5), h)) {
            auto *observer = entities_.get(nearby);
            if (!observer || relation(observer->faction, target->faction) != -1)
                continue;
            const bool pvp = pvp_target && uses_pvp_stealth(*observer, *target);
            if (!sample && !pvp)
                continue;
            const double distance = h.dist(observer->position, target->position);
            if (distance > combat_number(catalog_, "stealth.vision_range", 13.5) || distance < .01)
                continue;
            const auto *prior = memory(*observer, handle, time());
            const bool alerted = prior && prior->state == Awareness::Alert &&
                                 time() - prior->seen_at <= combat_number(catalog_, "stealth.lost_sight_delay", .22);
            double facing = 0;
            bool in_view = false;
            if (pvp) {
                in_view = pvp_stealth_proximity(*observer, *target, distance) == StealthExposure::Spotted &&
                          sneak_sightline(*observer, *target);
                if (!in_view && alerted) {
                    auto &record = remember(*observer, handle);
                    record.state = Awareness::Suspicious;
                    record.suspicion = .62;
                    observer->think_at = 0;
                }
            } else {
                facing = forward_component(h, *observer, *target) / distance;
                const double front_range = target->values.velocity > .25 ? 9.5 : 8.2;
                const bool in_range = !target->sneaking || distance < (alerted ? 11.5 : front_range);
                const bool in_arc = facing >= (alerted ? -.12 : .38) || distance < (alerted ? 2.1 : 1.35);
                in_view = !vanish_cover && in_range && in_arc && (detectability > 0 || alerted) &&
                          sneak_sightline(*observer, *target);
            }
            const bool new_glimpse = pvp && in_view && (!alerted || prior->seen_at < target->sneak_changed_at);
            const double noise_distance = target->noise_until > time() ? h.dist(observer->position, target->noise_point)
                                                                      : combat_number(catalog_, "stealth.vision_range", 13.5) + 1;
            const bool heard = !vanish_cover && audible_range > 0 && target->noise_until > time() &&
                noise_distance <= audible_range &&
                (noise_distance < audible_range * .45 ||
                 line_of_sight(h.offset(observer->position, 0, 1.25, 0), h.offset(target->noise_point, 0, .35, 0)));
            if (!in_view && !heard)
                continue;
            auto &record = remember(*observer, handle);
            const auto previous = record.state;
            if (in_view) {
                if (pvp || !target->sneaking || alerted) {
                    record.suspicion = 1.;
                } else {
                    const double speed = target->values.velocity > .25 ? 1.3 : .8;
                    const double proximity = distance < 2.6 ? (2.6 - distance) * 3.8 : 0.;
                    const double rate = (.40 + proximity + 4.5 * std::pow(std::max(0., 1 - distance / combat_number(catalog_, "stealth.vision_range", 13.5)), 2)) *
                                        std::max(distance < 1.35 ? .5 : .22, facing) *
                                        speed * combat_number(catalog_, "stealth.sight_multiplier", 1. / 3.) * detectability;
                    record.suspicion = std::min(1., record.suspicion + rate * (observe_every * limits::step));
                }
                record.last_known = target->position;
                record.seen_at = time();
            } else {
                record.suspicion = std::max(record.suspicion, .36 * std::min(1., detectability));
                record.last_known = target->noise_point;
            }
            record.state = record.suspicion >= 1 ? Awareness::Alert : Awareness::Suspicious;
            record.expires_at = time() + combat_number(catalog_, "stealth.search_time", 3.2);
            record.stimulated_at = time();
            if (previous != record.state || new_glimpse)
                observer->think_at = 0;
            if (target->sneaking && record.state == Awareness::Alert && (previous != Awareness::Alert || new_glimpse)) {
                ++stats_.sneak_alerts;
                if (observer->handle == possessed_)
                    sound("sneak-detected", target->position, .75f);
                if (!pvp)
                    warn_allies(*observer, *target);
            }
        }
    }
}

std::optional<h3::Vec> World::investigation(const Actor &observer) const {
    const AwarenessContact *best = nullptr;
    for (const auto &entry : observer.awareness) {
        const auto *target = inspect(entry.target);
        if (target && entry.expires_at > time() && entry.state != Awareness::Unaware &&
            relation(observer.faction, target->faction) == -1 && (!best || entry.suspicion > best->suspicion ||
                (entry.suspicion == best->suspicion && entry.expires_at > best->expires_at)))
            best = &entry;
    }
    return best ? std::optional{best->last_known} : std::nullopt;
}

DetectionThreat World::detection_threat(Handle handle) const {
    DetectionThreat threat;
    const auto *target = inspect(handle);
    if (!target || !target->sneaking || stats_.ticks < target->sneak_cover_until)
        return threat;
    const auto &h = terrain_.space();
    double nearest = combat_number(catalog_, "stealth.vision_range", 13.5);
    auto visible_exposure = StealthExposure::Hidden;
    for (auto nearby : spatial_.query(target->position, combat_number(catalog_, "stealth.vision_range", 13.5), h)) {
        const auto *observer = inspect(nearby);
        if (!observer || relation(observer->faction, target->faction) != -1)
            continue;
        const double distance = h.dist(target->position, observer->position);
        if (distance > combat_number(catalog_, "stealth.vision_range", 13.5))
            continue;
        const bool pvp = uses_pvp_stealth(*observer, *target);
        const auto geometry = pvp ? pvp_stealth_proximity(*observer, *target, distance, true) : StealthExposure::Hidden;
        const auto *record = memory(*observer, handle, time());
        auto exposure = StealthExposure::Hidden;
        if (pvp ? geometry != StealthExposure::Hidden && sneak_sightline(*observer, *target)
                : sees_actor(*observer, *target)) {
            exposure = pvp ? geometry : StealthExposure::Spotted;
            threat.spotters += exposure == StealthExposure::Spotted;
        } else if (record && record->state != Awareness::Unaware) {
            exposure = StealthExposure::Searching;
        }
        if (exposure == StealthExposure::Hidden || exposure < visible_exposure || !sees_actor(*target, *observer))
            continue;
        if (exposure > visible_exposure || distance < nearest ||
            (distance == nearest && nearby.ref < threat.observer.ref)) {
            threat.observer = nearby;
            visible_exposure = exposure;
            nearest = distance;
        }
    }
    threat.exposure = threat.spotters ? StealthExposure::Spotted : visible_exposure;
    if (threat.exposure != visible_exposure)
        threat.observer = {};
    return threat;
}
} // namespace curved
