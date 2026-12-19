#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/terrain_sight.hpp"
#include "sim/weapon.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>

namespace curved {
namespace {

float fraction(double value, double scale) {
    return static_cast<float>(std::clamp(value / scale, -1., 1.));
}

bool has_short_arc_direction(const h3::Space &space, h3::Vec from, h3::Vec to) {
    if (!space.spherical())
        return true;
    const auto sum = from + to;
    return space.dot(sum, sum) > 2e-12 && space.dot(from, to) >= -1. + 1e-12;
}

std::pair<float, float> body_aim_error(const h3::Space &space, h3::Vec observer, bool observer_crouched,
                                      h3::Vec target, bool crouched, double yaw, double pitch) {
    const auto eye = space.offset(observer, 0, character_eye_height - (observer_crouched ? sneak_crouch : 0.), 0);
    const auto chest = space.offset(target, 0, 1.23 - (crouched ? sneak_crouch : 0.), 0);
    if (!has_short_arc_direction(space, eye, chest))
        return {};
    const auto frame = space.frame(eye, space.transport_yaw(observer, eye, yaw));
    const auto ray = space.log(eye, chest);
    const double right = space.dot(ray, frame.east), forward = space.dot(ray, frame.north);
    return {fraction(std::atan2(right, forward), std::numbers::pi),
            fraction(std::atan2(space.dot(ray, frame.up), std::hypot(right, forward)) - pitch, std::numbers::pi)};
}

std::pair<float, float> body_aim_error(const h3::Space &space, const Actor &actor, h3::Vec target,
                                      bool crouched, double yaw, double pitch) {
    return body_aim_error(space, actor.position, actor.sneaking, target, crouched, yaw, pitch);
}

float pool(double value) {
    return fraction(std::log1p(std::max(0., value)), std::log1p(ActorValues::max_pool));
}

float effect_value(double value) {
    return std::copysign(pool(std::abs(value)), value);
}

float faction_identity(int faction) {
    static_assert(max_factions <= 16);
    return static_cast<float>(faction + 1) / 16.f;
}

bool same_point(h3::Vec a, h3::Vec b) {
    return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z;
}

void local_vector(const h3::Space &space, const h3::Frame &frame, h3::Vec v, float *out, double scale) {
    out[0] = fraction(space.dot(v, frame.east), scale);
    out[1] = fraction(space.dot(v, frame.up), scale);
    out[2] = fraction(space.dot(v, frame.north), scale);
}

void local_position(const h3::Space &space, const h3::Frame &frame, h3::Vec from, h3::Vec to, float *out, double scale) {
    if (has_short_arc_direction(space, from, to))
        local_vector(space, frame, space.log(from, to), out, scale);
}

void pools(const Actor &actor, float *out) {
    out[0] = pool(actor.values.health());
    out[1] = pool(actor.values.effective(Value::MaxHealth));
    if (const auto resource = actor.values.ability_pool()) {
        const auto &resource_values = pool_values[static_cast<unsigned>(*resource)];
        out[2] = pool(actor.values.effective(resource_values.current));
        out[3] = pool(actor.values.effective(resource_values.capacity));
    }
    out[4] = pool(actor.values.stamina());
    out[5] = pool(actor.values.effective(Value::MaxStamina));
}

} // namespace

void World::collect_combat_contacts(Actor &observer, double reach, CombatNeighbors &candidates) {
    using namespace combat_ai;
    const auto &space = terrain_.space();
    const double range = actor_observation_range(observer, reach);
    const auto observer_ground = space.ground(observer.position);
    const double observer_height = space.height(observer.position);
    const auto in_range = [&](const Actor &actor) {
        return std::abs(space.height(actor.position) - observer_height) <= max_search_height &&
               space.dist(observer_ground, space.ground(actor.position)) <= range;
    };
    auto &search = observer.combat_search;
    const auto *controller = combat_ai_controller(observer.faction);
    const bool field_enabled = controller && controller->field_policy() && autonomous_policy(observer.handle);
    if (field_enabled != search.field_enabled) {
        search = {};
        search.field_enabled = field_enabled;
        if (field_enabled) search.requested = field::volume(field::Sweep::None);
    }
    if (observer.combat_contacts.size() != observed_contact_count)
        observer.combat_contacts.resize(observed_contact_count);
    if (autonomous_policy(observer.handle))
        for (auto &record : observer.combat_contacts)
            if (record.ref && (record.confirmed_dead ||
                // A public change of allegiances can move a record to another
                // capacity group. Consult its remembered faction only.
                (field_enabled && relation(observer.faction,record.faction)!=record.relation) ||
                (record.last_seen && stats_.ticks - record.last_seen > contact_life)))
                record = {};
    for (auto &group : candidates)
        group.clear();
    if (search.pending || !search.geometry || stats_.ticks - search.sweep_tick >= search_interval_ticks) {
        if (!search.pending)
            search.released.fill(0);
        search.geometry = prepare_search_geometry(space, observer.position, observer.yaw, search.requested);
        search.sweep_tick = stats_.ticks;
        ++search.scan_serial;
        search.found.fill(0);
        search.admitted.fill(0);
        search.deferred.fill(0);
        search.pending = false;
    }
    for (unsigned slot = 0; slot < observer.combat_contacts.size(); ++slot) {
        const auto &record = observer.combat_contacts[slot];
        const auto *actor = record.ref && !record.confirmed_dead ? inspect(resolve(record.ref)) : nullptr;
        if (actor && in_range(*actor))
            candidates[contact_group(slot)].push_back({actor, space.dist(observer_ground, space.ground(actor->position))});
    }
    if (!search.geometry || stats_.ticks - search.sweep_tick >= search_interval_ticks)
        return;
    const auto &geometry = *search.geometry;
    const auto &volume = geometry.volume;
    if (volume.min_height > volume.max_height)
        return;
    // A route through the ground origin supplies a conservative native bound.
    const double extent = volume.max_radius + std::max(std::abs(geometry.origin_height + volume.min_height),
                                                      std::abs(geometry.origin_height + volume.max_height));
    const auto duplicate = [&](RefId ref) {
        return std::ranges::any_of(observer.combat_contacts, [ref](const auto &record) { return record.ref == ref; });
    };
    std::array<bool, 3> vacancies{};
    for (unsigned group = 0; group < vacancies.size(); ++group) {
        const auto slots = std::span(observer.combat_contacts).subspan(group * contacts_per_side, contact_group_size[group]);
        vacancies[group] = std::ranges::any_of(slots, [](const auto &record) { return !record.ref; });
        // A capacity flag is independent of unseen actors in the search area.
        search.deferred[group] = !vacancies[group];
    }
    for (const auto body : spatial_.query(geometry.ground, extent + .01, space)) {
        if (field_enabled) ++search.field_candidate_checks;
        if (body == observer.handle || duplicate(body.ref) ||
            (combat_drill_ && !combat_drill_->allows_contact(observer.handle.ref, body)))
            continue;
        const auto *actor = inspect(body);
        if (!actor || !actor->values.alive())
            continue;
        const int side = relation(observer.faction, actor->faction);
        const unsigned group = side == 0 ? neutral_group : static_cast<unsigned>(side < 0);
        if (!in_range(*actor) || !search_contains(space, geometry, actor->position))
            continue;
        candidates[group].push_back({actor, space.dist(observer_ground, space.ground(actor->position))});
    }
    for (auto &group : candidates)
        std::sort(group.begin(), group.end(), [&](const auto &a, const auto &b) {
            const double a_height = space.height(a.actor->position) - observer_height;
            const double b_height = space.height(b.actor->position) - observer_height;
            const double a_priority = search_candidate_priority(volume, a.distance, a_height);
            const double b_priority = search_candidate_priority(volume, b.distance, b_height);
            if (a_priority != b_priority)
                return a_priority > b_priority;
            if (a.distance == b.distance && a_height != b_height)
                return volume.highest_first ? a_height > b_height : a_height < b_height;
            if (a.distance == b.distance)
                return a.actor->handle.ref < b.actor->handle.ref;
            return volume.farthest_first ? a.distance > b.distance : a.distance < b.distance;
        });
}

double World::actor_observation_range(const Actor &, double) const {
    return combat_ai::max_search_radius;
}

float World::observe_combat_duration(const Actor &actor) const {
    const auto &state = actor.combat_state;
    const auto tick = stats_.ticks;
    const bool engaged = state.active(tick);
    const double seconds = engaged ? state.seconds(tick) : state.idle_seconds(tick);
    const double scaled = seconds / (5. + seconds);
    return static_cast<float>(engaged ? .1 + .9 * scaled : -scaled);
}

void World::observe_combat_contacts(Actor &observer, const CombatNeighbors &candidates, double reach,
                                    std::uint64_t prior, combat_ai::Observation &out,
                                    std::span<RefId, combat_ai::observed_contact_count> identities,
                                    std::span<const TerrainRay> friendly) {
    ScopedNativeTiming timing(stats_.cpu.combat_contacts);
    using namespace combat_ai;
    const auto tick = stats_.ticks;
    const auto &space = terrain_.space();
    const auto frame = space.frame(observer.position, observer.yaw);
    const auto own_damage = catalog_.attacks.at(catalog_.units.at(observer.base).attack).damage_type;
    auto &memory = observer.combat_contacts;
    if (memory.size() != observed_contact_count)
        memory.resize(observed_contact_count);
    auto &search = observer.combat_search;
    search.observation_tick = tick;
    search.area_count.fill(0);
    static_assert(limits::actors == search_count_scale);
    std::array<unsigned, 3> visible_count{};
    const bool autonomous = autonomous_policy(observer.handle);
    std::size_t ray = 0;
    const auto allied = [&](const Actor &other) {
        if (!autonomous) return true;
        if (friendly.empty())
            return line_of_sight(space.offset(observer.position, 0, 1.55, 0), space.offset(other.position, 0, 1.23, 0));
        // Same visit order and full structure admission as line_of_sight.
        if (ray >= friendly.size()) throw std::logic_error("Unexpected friendly sight ray");
        const auto &result = friendly[ray++];
        return result.clear && structure_line_of_sight(result.from, result.to);
    };
    for (unsigned side = 0; side < candidates.size(); ++side) {
        for (const auto &candidate : candidates[side]) {
            const auto &other = *candidate.actor;
            const int current_relation = relation(observer.faction, other.faction);
            auto previous = std::ranges::find(memory, other.handle.ref, &CombatContactMemory::ref);
            const unsigned group = current_relation == 0 ? neutral_group : static_cast<unsigned>(current_relation < 0);
            const unsigned first = group * contacts_per_side;
            auto slots = std::span(memory).subspan(first, contact_group_size[group]);
            const auto free = std::ranges::find(slots, RefId{}, &CombatContactMemory::ref);
            const bool visible = current_relation == 1 ? allied(other) : combat_contact_visible(observer, other);
            if (!visible)
                continue;
            if (other.values.alive() && search.geometry && search_contains(space, *search.geometry, other.position))
                ++search.area_count[group];
            // An individual change of faction requires a real sighting.
            // Reacquire in the correct group only when it has room.
            if(search.field_enabled && previous!=memory.end() &&
               contact_group(static_cast<unsigned>(previous-memory.begin()))!=group) {
                *previous={};
                previous=memory.end();
            }
            if (previous == memory.end() && (free == slots.end() ||
                std::ranges::find(search.released, other.handle.ref) != search.released.end()))
                continue;
            if (previous == memory.end()) {
                ++search.found[group];
                previous = memory.begin() + first + (free - slots.begin());
                *previous = {};
                previous->ref = other.handle.ref;
                previous->first_seen = tick;
                ++search.admitted[group];
            }
            auto &record = *previous;
            if (record.confirmed_dead)
                continue;
            const auto &def = catalog_.units.at(other.base);
            const auto &attack = catalog_.attacks.at(def.attack);
            record.faction = other.faction;
            record.relation = relation(observer.faction, other.faction);
            record.sampled = tick;
            {
                if (record.last_seen && tick - record.last_seen > 6)
                    record.reacquisitions = std::min(8U, record.reacquisitions + 1);
                record.previous_point = record.seen_point;
                record.previous_seen = record.last_seen;
                record.previous_health = record.seen_health;
                record.last_seen = tick;
                record.seen_point = other.position;
                record.seen_health = fraction(other.values.health(), other.values.effective(Value::MaxHealth));
            }
            record.point = other.position;
            record.velocity = other.velocity_tangent;
            if (autonomous_policy(observer.handle) && other.platform_velocity_tick &&
                stats_.ticks >= other.platform_velocity_tick && stats_.ticks - other.platform_velocity_tick <= 1)
                record.velocity = record.velocity + other.platform_velocity;
            const auto other_frame = space.frame(other.position, other.yaw);
            record.facing = other_frame.north;
            record.facing_right = other_frame.east;
            auto &row = record.values;
            row = {};
            row[Present] = 1;
            row[Relation] = static_cast<float>(record.relation);
            const auto identity = ground_effect_identity(record.ref);
            std::ranges::copy(identity, row.begin() + ContactId0);
            row[ContactCombat] = observe_combat_duration(other);
            row[ContactMounted] = other.mount.riding();
            row[ContactMountCasting] = other.mount.casting();
            row[HealthFraction] = fraction(other.values.health(), other.values.effective(Value::MaxHealth));
            pools(other, row.data() + CurrentHealth);
            row[GuardRaised] = static_cast<float>(other.guard_raise);
            if (other.weapon.phase == WeaponPhase::Blade)
                row[Windup] = fraction(std::max(0., blade_windup(other.weapon) - other.weapon.elapsed), .65);
            if (other.weapon.phase == WeaponPhase::Recover)
                row[Recovery] = fraction(std::max(0., weapon_recovery(def, attack) - other.weapon.elapsed), .7);
            row[Airborne] = other.airborne;
            row[Warded] = other.ward_active(time()) ? fraction(other.ward_health, 60) : 0;
            row[Aegis] = other.aegis && other.aegis->until > time() ? fraction(other.aegis->health, aegis_health) : 0;
            row[Human] = other.controller == Controller::Player;
            row[FieldBot] = other.controller != Controller::Player && other.role == ActorRole::Field && other.ai;
            row[Npc] = row[Human] == 0 && row[FieldBot] == 0;
            row[Summoned] = std::ranges::any_of(other.buffs, [tick](const auto &effect) {
                return effect.id == summoned_effect && effect.active(tick);
            });
            unsigned model = 0;
            row[combat_ai_controller(observer.faction)->profile(other.base, model) ? FirstClass + model : UnknownClass] = 1;
            row[Melee] = def.has(Capability::Melee);
            row[Ranged] = attack.mode == AttackMode::Projectile || attack.hostile_damage > 0;
            row[Shield] = def.has(Capability::Shield);
            row[Healer] = def.has(Capability::Heal);
            row[Siege] = def.has(Capability::Siege);
            row[Stealth] = def.has(Capability::Sneak);
            row[Mechanical] = def.mechanical;
            row[Reach] = fraction(attack.reach(other.values), 60.);
            row[Radius] = fraction(def.radius, 2.);
            row[ArmorFactor] = fraction(combat_damage_factor(catalog_, own_damage, other.armor), 2.);
            row[JudgmentCaster] = def.has(Capability::Judgment);
            row[RuneCaster] = def.has(Capability::Rune);
            row[Warder] = ward_capable(def, attack);
            double prepare_time = other.weapon.phase == WeaponPhase::Draw ? bow_draw_time :
                              other.weapon.phase == WeaponPhase::Charge ? magic_charge_time :
                              other.weapon.phase == WeaponPhase::Load ? siege_load_time : 0.;
            row[Drawing] = fraction(std::max(0., prepare_time - other.weapon.elapsed), 1.);
            row[TimeInAction] = fraction(other.weapon.elapsed, 1.);
            ++visible_count[current_relation == 0 ? neutral_group : static_cast<unsigned>(current_relation < 0)];
        }
    }
    out[FriendlyContacts] = fraction(visible_count[0], contacts_per_side);
    out[HostileContacts] = fraction(visible_count[1], contacts_per_side);
    for (unsigned slot = 0; slot < memory.size(); ++slot) {
        const auto &record = memory[slot];
        if (!record.ref)
            continue;
        identities[slot] = record.ref;
        auto *row = out.data() + contact_offset(slot);
        std::copy(record.values.begin(), record.values.end(), row);
        row[KnownDead] = record.confirmed_dead;
        row[Relation] = static_cast<float>(relation(observer.faction, record.faction));
        row[Visible] = !record.confirmed_dead && record.last_seen == tick;
        row[EverSeen] = record.last_seen != 0;
        row[SightingAge] = record.last_seen ? static_cast<float>(double(tick - record.last_seen) / (contact_life + double(tick - record.last_seen))) : 1;
        row[TrackAge] = fraction(tick - record.first_seen, 30. * 30.);
        row[Reacquisitions] = fraction(record.reacquisitions, 8.);
        row[CurrentTarget] = record.ref == prior;
        if (record.previous_seen) {
            local_position(space, frame, observer.position, record.previous_point, row + PreviousRight, 45.);
            row[PreviousSightingAge] = fraction(tick - record.previous_seen, contact_life);
            row[ObservedDamage] = record.previous_health - record.seen_health;
            row[ObservedMovement] = fraction(space.dist(record.previous_point, record.seen_point), 12.);
        }
        // An antipodal contact has a distance but no unique direction to project or carry along.
        if (!has_short_arc_direction(space, observer.position, record.point)) {
            row[Range] = static_cast<float>(space.dist(observer.position, record.point) / 60.);
            continue;
        }
        const auto relative = space.log(observer.position, record.point);
        local_vector(space, frame, relative, row + Right, 45.);
        // Preserve trained distance units while distinguishing contacts beyond
        // the old 60 m sensor cap. Position/velocity encoding stays unchanged.
        row[Range] = static_cast<float>(space.norm(relative) / 60.);
        local_vector(space, frame, space.transport(record.point, observer.position, record.velocity),
                 row + VelocityRight, 12.);
        const auto toward = space.log(record.point, observer.position);
        const double length = space.norm(toward);
        if (length > .01) {
            row[Facing] = fraction(space.dot(record.facing, toward) / length, 1.);
            row[FacingSide] = fraction(space.dot(record.facing_right, toward) / length, 1.);
        }
    }
    const auto controls = encode_search_volume(search.geometry ? search.geometry->volume : search.requested);
    std::ranges::copy(controls, out.begin() + SearchNearReal);
    out[SearchAge] = search.scan_serial ? static_cast<float>(double(tick - search.sweep_tick) /
                                                            (search_interval_ticks + double(tick - search.sweep_tick))) : 1.f;
    out[SearchDue] = !search.decision_tick || tick - search.decision_tick >= search_interval_ticks;
    for (unsigned group = 0; group < contact_group_size.size(); ++group) {
        const auto slots = std::span(memory).subspan(group * contacts_per_side, contact_group_size[group]);
        out[SearchOccupancy + group] = fraction(std::ranges::count_if(slots, [](const auto &record) { return record.ref != 0; }), contact_group_size[group]);
        out[SearchFound + group] = fraction(search.found[group], contact_group_size[group]);
        out[SearchAdmitted + group] = fraction(search.admitted[group], contact_group_size[group]);
        out[SearchDeferred + group] = search.deferred[group] != 0;
        out[SearchFriendlyCount + group] = static_cast<float>(search.area_count[group]) / search_count_scale;
    }
    if (ray != friendly.size()) throw std::logic_error("Unused friendly sight rays");
    (void)reach;
}

std::optional<h3::Vec> World::combat_step(const Actor &actor, double side, double forward) const {
    const auto &space = terrain_.space();
    if (actor.water.mode != water::Mode::Dry) {
        // Water movement validates the accepted native body sweep. It has no
        // ground-floor requirement, and existing aim pitch can steer a dive.
        return space.offset(actor.position, side, 0, forward, actor.yaw);
    }
    const auto radius = catalog_.units.at(actor.base).radius;
    const auto find_floor = [&]() -> std::optional<h3::Vec> {
        const auto at = space.offset(actor.position, side, 0, forward, actor.yaw);
        const auto floor = walking_surface(at, actor.position, radius);
        return floor && static_segment(actor.position, *floor, radius) ? floor : std::nullopt;
    };
    std::optional<h3::Vec> floor;
    if (fast_forward_) {
        auto &cache = actor.combat_step_cache;
        if (cache.geometry_revision != geometry_revision_ || cache.yaw != actor.yaw ||
            !same_point(cache.position, actor.position)) {
            cache.geometry_revision = geometry_revision_;
            cache.position = actor.position;
            cache.yaw = actor.yaw;
            cache.used = 0;
        }
        const auto probes = std::span(cache.probes).first(cache.used);
        const auto found = std::ranges::find_if(probes, [&](const auto &probe) {
            return probe.side == side && probe.forward == forward;
        });
        if (found != probes.end()) {
            floor = found->floor;
        } else {
            floor = find_floor();
            if (cache.used < cache.probes.size())
                cache.probes[cache.used++] = {side, forward, floor};
        }
    } else {
        floor = find_floor();
    }
    if (!floor)
        return {};
    for (auto body : spatial_.query(*floor, radius + 3., space)) {
        const auto *other = inspect(body);
        if (!other || body == actor.handle || relation(actor.faction, other->faction) != 1)
            continue;
        const auto other_radius = catalog_.units.at(other->base).radius;
        if (bodies_overlap(space, *floor, radius, std::max(1.9, radius * 2), other->position,
                           other_radius, std::max(1.9, other_radius * 2)))
            return {};
    }
    return floor;
}

std::optional<bool> World::combat_cover_clear(h3::Vec from, h3::Vec to, CombatProbe probe) {
    const auto known = sight_table_.lookup(terrain_.space(), from, to, geometry_revision_);
    if (known.clear() || known.blocked()) {
        ++sight_stats_.cover_table_rays;
        return known.clear();
    }
    if (!(fast_forward_ && combat_drill_))
        sight_table_.queue(terrain_.space(), from, to, geometry_revision_);
    constexpr std::array budgets{48U, 96U, 16U, 24U};
    static_assert(budgets.size() == static_cast<unsigned>(CombatProbe::Count));
    const auto kind = static_cast<unsigned>(probe);
    auto &used = cover_rays_this_tick_[kind];
    if (used >= budgets[kind]) {
        ++sight_stats_.cover_deferred;
        return {};
    }
    ++used;
    ++sight_stats_.cover_cpu_rays;
    return (known.terrain == SightCoverage::Clear || terrain_.line_of_sight(from, to)) &&
           (known.structures == SightCoverage::Clear || structure_line_of_sight(from, to));
}

std::optional<float> World::combat_cover_amount(h3::Vec from, h3::Vec point, bool crouched, CombatProbe probe) {
    const auto &space = terrain_.space();
    const double crouch = crouched ? sneak_crouch : 0.;
    const auto lower = combat_cover_clear(from, space.offset(point, 0, .76 - crouch, 0), probe);
    const auto upper = combat_cover_clear(from, space.offset(point, 0, 1.38 - crouch, 0), probe);
    if (!lower || !upper)
        return {};
    return .25f * (1 + (!*lower) + (!*upper));
}

CombatGroundEffects World::observe_combat_ground_effects(const Actor &observer) {
    CombatGroundEffects observed;
    if (runes_.empty() && ground_effect_props_.empty())
        return observed;
    ScopedNativeTiming timing(stats_.cpu.combat_environment);
    const auto &space = terrain_.space();
    constexpr double sight_range = 16.;
    const double limit = space.distance_limit(sight_range);
    struct Candidate {
        h3::Vec position{};
        GroundEffectId instance = 0;
        GroundEffectTag effect{};
        int faction = -1;
        double arms_at = 0, expires_at = 0, area = 0, damage = 0;
        double distance = 0;
    };
    // Allow closer occluded effects to be skipped while limiting sight work.
    std::array<Candidate, 2 * combat_ai::observed_ground_effects> nearest{};
    const auto consider = [&](Candidate effect) {
        effect.distance = space.distance_key(observer.position, effect.position);
        if (effect.distance > limit)
            return;
        const auto at = std::ranges::find_if(nearest, [&](const Candidate &candidate) {
            return !candidate.instance || effect.distance < candidate.distance;
        });
        if (at != nearest.end()) {
            std::move_backward(at, std::prev(nearest.end()), nearest.end());
            *at = effect;
        }
    };
    for (const auto &rune : runes_) {
        if (rune_active(rune))
            consider({rune.site.position, rune.instance, {GroundEffectType::Rune, combat_number(catalog_, "rune.trigger_radius", 3.)}, rune.faction,
                      rune.arms_at, rune.expires_at, combat_number(catalog_, "rune.blast_radius", 4.), rune.damage});
    }
    for (const auto &field : consecrations_)
        if (const auto *caster = inspect(field.caster); caster && field.expires > time())
            consider({field.site.position, field.instance, {GroundEffectType::Consecration, field.radius},
                      caster->faction, 0., field.expires, field.radius, field.damage});
    for (const auto slot : ground_effect_props_) {
        const auto &prop = objects_[slot];
        if (prop.ground_effect_instance)
            consider({prop.position, prop.ground_effect_instance, prop.ground_effect, prop.faction});
    }
    if (!nearest.front().instance)
        return observed;

    using namespace combat_ai;
    const auto eye = space.offset(observer.position, 0, character_eye_height - (observer.sneaking ? sneak_crouch : 0.), 0);
    const auto frame = space.frame(observer.position, observer.yaw);
    for (const auto &entry : nearest) {
        if (!entry.instance || observed.count == observed.rows.size())
            break;
        const auto center = space.offset(entry.position, 0, .18, 0);
        if (!combat_cover_clear(eye, center, CombatProbe::GroundEffect).value_or(false))
            continue;
        auto &row = observed.rows[observed.count++];
        const auto identity = ground_effect_identity(entry.instance);
        const int side = relation(entry.faction, observer.faction);
        std::copy(identity.begin(), identity.end(), row.begin() + GroundId0);
        row[GroundType] = ground_type_value(entry.effect.type);
        row[GroundFaction] = faction_identity(entry.faction);
        row[GroundRelation] = static_cast<float>(side);
        local_vector(space, frame, space.log(observer.position, entry.position), row.data() + GroundRight, sight_range);
        row[GroundArmDelay] = fraction(std::max(0., entry.arms_at - time()), rune_arm_time);
        row[GroundRemaining] = entry.expires_at ? fraction(entry.expires_at - time(), rune_lifetime) : -1.f;
        row[GroundTriggerRadius] = fraction(entry.effect.trigger_radius, 8.);
        row[GroundEffectRadius] = fraction(entry.area, 8.);
        row[GroundDamage] = pool(entry.damage);
        observed.hostile_hazard |= entry.damage > 0 && side == -1;
    }
    return observed;
}

void World::observe_combat_effects(const Actor &actor, combat_ai::Observation &out, bool requested) const {
    using namespace combat_ai;
    std::array<unsigned, 2> counts{};
    const unsigned first_row = requested ? SensePositiveEffects : PositiveEffects;
    const auto write = [&](bool beneficial, CombatEffectId id, double seconds, unsigned stacks,
                           std::array<double, combat_effect_data_values> data) {
        auto &count = counts[!beneficial];
        if (count == observed_effects_per_side)
            return;
        const auto side = beneficial ? 0U : observed_effects_per_side;
        auto *row = out.data() + first_row + (side + count++) * EffectFeatures;
        const auto identity = effect_identity(id);
        row[EffectIdLow] = identity[0];
        row[EffectIdHigh] = identity[1];
        row[EffectDuration] = seconds < 0 ? -1.f : fraction(std::log1p(seconds), std::log1p(3600.));
        row[EffectStacks] = fraction(std::log1p(stacks), std::log1p(1024.));
        row[EffectData0] = effect_value(data[0]);
        row[EffectData1] = effect_value(data[1]);
    };
    const auto remaining = [&](std::uint64_t expiry) {
        return expiry ? std::max(0., (static_cast<double>(expiry) - stats_.ticks) * limits::step) : -1.;
    };
    const auto &space = terrain_.space();
    double aegis = actor.aegis && actor.aegis->until > time() ? actor.aegis->health : 0.;
    double aegis_until = aegis > 0 ? actor.aegis->until : 0.;
    for (const auto handle : active_aegis_) {
        const auto *ally = inspect(handle);
        if (ally && ally->aegis && ally->aegis->until > time() && ally->aegis->health > aegis &&
            std::ranges::find(ally->aegis->allies, actor.handle) != ally->aegis->allies.end() &&
            relation(ally->faction, actor.faction) == 1 && !actor.airborne &&
            space.dist(ally->position, actor.position) <= combat_number(catalog_, "aegis.reach", 3.5)) {
            aegis = ally->aegis->health;
            aegis_until = ally->aegis->until;
        }
    }
    const double ward = actor.ward_active(time()) ? actor.ward_health : 0.;
    if (!requested) {
        out[AbsorptionShield] = pool(ward + aegis);
        out[HealingAbsorb] = pool(healing_absorb(actor));
    }
    if (ward > 0)
        write(true, ward_effect, actor.ward_until - time(), 1, {ward, 0.});
    if (aegis > 0)
        write(true, aegis_effect, aegis_until - time(), 1, {aegis, 0.});
    if (actor.sneaking)
        write(true, sneak_effect, actor.camouflage_until ? actor.camouflage_until - time() : -1., 1,
              {actor.camouflage_until ? 1. : combat_number(catalog_, "stealth.speed", .75), 0.});
    if (actor.sneaking && actor.sneak_cover_until > stats_.ticks)
        write(true, vanish_effect, remaining(actor.sneak_cover_until), 1, {});
    const auto summon = std::ranges::find(actor.buffs, summoned_effect, &CombatEffect::id);
    if (summon != actor.buffs.end() && summon->active(stats_.ticks))
        write(true, summon->id, remaining(summon->expires), summon->stacks, summon->data);
    for (const auto &effect : actor.debuffs) {
        if (counts[1] == observed_effects_per_side)
            break;
        if (effect.id == healing_absorb_effect && effect.active(stats_.ticks))
            write(false, effect.id, remaining(effect.expires), effect.stacks, effect.data);
    }
    for (const auto &m : actor.values.modifiers())
        if (m.source == judgment_modifier && m.value == Value::MoveSpeed && (!m.expires || m.expires > stats_.ticks))
            write(false, judgment_effect, remaining(m.expires), 1, {1. - m.multiplier, 0.});
    for (const auto &effect : actor.buffs) {
        if (counts[0] == observed_effects_per_side)
            break;
        if (effect.id != summoned_effect && effect.active(stats_.ticks))
            write(true, effect.id, remaining(effect.expires), effect.stacks, effect.data);
    }
    for (const auto &effect : actor.debuffs) {
        if (counts[1] == observed_effects_per_side)
            break;
        if (effect.id != healing_absorb_effect && effect.active(stats_.ticks))
            write(false, effect.id, remaining(effect.expires), effect.stacks, effect.data);
    }
}

void World::observe_combat_sense(Actor &observer, combat_ai::SenseRequest request, double reach,
                                std::span<const RefId, combat_ai::observed_contact_count> identities,
                                combat_ai::Observation &out) {
    using namespace combat_ai;
    if (request.kind != SenseKind::Effects && request.kind != SenseKind::Cover)
        return;
    if (request.kind == SenseKind::Effects && request.target)
        observer.combat_effects_inspection = CombatEffectsInspection{request.target, stats_.ticks, false};

    out[SenseStatus] = -1.f;
    out[SenseEffects] = request.kind == SenseKind::Effects;
    out[SenseCover] = request.kind == SenseKind::Cover;
    for (unsigned i = 0; i < 4; ++i)
        out[SenseId0 + i] = static_cast<float>((request.target >> (16 * i)) & 0xffffU) / 65536.f;
    const auto row = std::ranges::find(identities, request.target);
    if (!request.target || row == identities.end())
        return;
    if (request.target && row != identities.end()) {
        const auto slot = static_cast<unsigned>(row - identities.begin());
        if (combat_ai_controller(observer.faction)->observes_neutrals()) {
            const unsigned group = slot / contacts_per_side;
            out[SenseReplySlot] = fraction(slot % contacts_per_side + 1, contact_group_size[group]);
            out[SenseReplyGroup] = fraction(group, neutral_group);
        } else {
            out[SenseReplySlot] = fraction(slot + 1, contact_count);
        }
    }

    const auto &space = terrain_.space();
    const auto *subject = inspect(resolve(request.target));
    const auto slot = static_cast<unsigned>(row - identities.begin());
    const auto *observed = out.data() + contact_offset(slot);
    const int side = static_cast<int>(observed[Relation]);
    const bool current = subject && observed[Visible] > 0 && observed[KnownDead] == 0 &&
                         (side != 1 || request.kind == SenseKind::Effects);

    h3::Vec point;
    if (current) {
        out[SenseStatus] = 1.f;
        out[SenseFaction] = faction_identity(subject->faction);
        point = subject->position;
    } else if (request.kind == SenseKind::Cover) {
        const auto &remembered = observer.combat_contacts[slot];
        if (!remembered.last_seen || remembered.confirmed_dead || side == 1)
            return;
        point = remembered.point;
        out[SenseStatus] = .5f;
        out[SenseFaction] = faction_identity(remembered.faction);
        out[SenseAge] = fraction(stats_.ticks - remembered.last_seen, contact_life);
    } else {
        return;
    }

    const auto frame = space.frame(observer.position, observer.yaw);
    local_position(space, frame, observer.position, point, out.data() + SenseRight, 45.);
    if (request.kind == SenseKind::Effects) {
        observe_combat_effects(*subject, out, true);
        observer.combat_effects_inspection->available = true;
        return;
    }

    const auto from = space.offset(point, 0, 1.4 - (current && subject->sneaking ? sneak_crouch : 0.), 0);
    const auto cover = [&](h3::Vec at) {
        return combat_cover_amount(from, at, observer.sneaking, CombatProbe::Requested).value_or(0.f);
    };
    out[SenseHere] = cover(observer.position);
    (void)reach;
    constexpr std::array offsets{std::pair{-2.4, .2}, std::pair{2.4, .2},
                                 std::pair{0., -2.4}, std::pair{0., 2.4}};
    const bool can_step = catalog_.units.at(observer.base).has(Capability::Move) && !observer.airborne;
    for (unsigned i = 0; i < offsets.size(); ++i) {
        if (!can_step) {
            out[SenseHere + 1 + i] = -1.f;
            continue;
        }
        if (requested_cover_steps_this_tick_ >= 32)
            break;
        ++requested_cover_steps_this_tick_;
        const auto [side_offset, forward] = offsets[i];
        const auto at = combat_step(observer, side_offset, forward);
        out[SenseHere + 1 + i] = at ? cover(*at) : -1.f;
    }
}

void World::observe_combat_environment(Actor &actor, combat_ai::Observation &out,
                                       const std::optional<CombatProjectile> &threat, const Actor *enemy) {
    ScopedNativeTiming timing(stats_.cpu.combat_environment);
    using namespace combat_ai;
    const auto &space = terrain_.space();
    const auto frame = space.frame(actor.position, actor.yaw);
    const auto delta = [&](h3::Vec point, unsigned index, double scale) {
        local_position(space, frame, actor.position, point, out.data() + index, scale);
    };
    pools(actor, out.data() + Health);
    out[OwnFaction] = faction_identity(actor.faction);
    observe_combat_effects(actor, out);
    if (actor.arrow_shield_hit_tick && stats_.ticks - actor.arrow_shield_hit_tick < arrow_shield_memory_ticks)
        out[ArrowShieldHit] = 1.f - static_cast<float>(stats_.ticks - actor.arrow_shield_hit_tick) / arrow_shield_memory_ticks;
    if (enemy) {
        const auto [yaw, pitch] = body_aim_error(space, actor, enemy->position, enemy->sneaking,
                                                 actor.yaw, actor.facing_pitch);
        out[TargetYawError] = yaw;
        out[TargetPitchError] = pitch;
        out[TargetYawCos] = std::cos(yaw * std::numbers::pi_v<float>);
        out[TargetYawSin] = std::sin(yaw * std::numbers::pi_v<float>);
    }
    if (actor.combat_look) {
        const double yaw_error = std::remainder(actor.combat_look->yaw - actor.yaw, 2 * std::numbers::pi);
        out[LookYawCos] = static_cast<float>(std::cos(yaw_error));
        out[LookYawSin] = static_cast<float>(std::sin(yaw_error));
        out[AimPitch] = fraction(actor.facing_pitch, 1.45);
        out[AimYawError] = fraction(std::remainder(actor.combat_look->yaw - actor.yaw, 2 * std::numbers::pi), 1.57);
        out[AimPitchError] = fraction(actor.combat_look->pitch - actor.facing_pitch, 1.45);
        float closest = std::numeric_limits<float>::infinity();
        for (unsigned i = 0; i < observed_contact_count && i < actor.combat_contacts.size(); ++i) {
            const auto *contact = out.data() + contact_offset(i);
            const auto point = actor.combat_contacts[i].point;
            if (!contact[Visible] || contact[KnownDead] || contact[Relation] == 0 ||
                !has_short_arc_direction(space, actor.position, point))
                continue;
            // The learned local-position columns saturate at 45 m. Derive the
            // cone from the confirmed native observation so that distant angles
            // and diplomacy changes do not turn into misleading input flags.
            const auto relative = space.log(actor.position, point);
            const double nx = space.dot(relative, frame.east), ny = space.dot(relative, frame.up) - .35,
                         nz = space.dot(relative, frame.north);
            const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
            const double alignment = length > .001 ?
                (nz * std::cos(actor.facing_pitch) + ny * std::sin(actor.facing_pitch)) / length : 0;
            if (alignment < .98 || contact[Range] >= closest)
                continue;
            closest = contact[Range];
            out[AimAlignedAlly] = contact[Relation] > 0;
            out[AimAlignedHostile] = contact[Relation] < 0;
            out[AimAlignedShield] = contact[GuardRaised];
            out[AimAlignedDistance] = closest;
        }
    }
    const auto &unit = catalog_.units.at(actor.base);
    if (unit.has(Capability::Rune)) {
        const RunePreview preview = preview_rune(actor);
        if (preview.hit) {
            out[AimHit] = 1;
            delta(*preview.hit, AimRight, rune_range);
            out[AimRange] = fraction(space.dist(actor.position, *preview.hit), rune_range);
            out[AimFooting] = preview.footing.has_value();
            out[AimFits] = preview.fits;
        }
    }
    if (threat) {
        out[ProjectileThreat] = 1;
        delta(threat->point, ProjectileRight, 24.);
        out[ProjectileTime] = fraction(threat->time, .85);
        out[ProjectileMiss] = fraction(threat->miss, 2.);
    }
    std::optional<h3::Vec> cover_origin;
    if (threat) {
        cover_origin = threat->point;
        if (enemy && enemy->handle.ref == threat->source)
            cover_origin = space.offset(enemy->position, 0, 1.4 - (enemy->sneaking ? sneak_crouch : 0), 0);
    } else if (enemy) {
        const auto &weapon = catalog_.attacks.at(catalog_.units.at(enemy->base).attack);
        if (weapon.mode == AttackMode::Projectile || weapon.hostile_damage > 0)
            cover_origin = space.offset(enemy->position, 0, 1.4 - (enemy->sneaking ? sneak_crouch : 0), 0);
    }
    if (!cover_origin) {
        const CombatContactMemory *last = nullptr;
        for (const auto &contact : actor.combat_contacts)
            if (contact.relation < 0 && contact.last_seen && stats_.ticks - contact.last_seen <= contact_life &&
                (!last || contact.last_seen > last->last_seen) && contact.values[Ranged])
                last = &contact;
        if (last && space.dist(actor.position, last->point) <= 60.)
            cover_origin = space.offset(last->point, 0, 1.4, 0);
    }
    if (cover_origin && (actor.combat_cover_revision != geometry_revision_ ||
                        actor.combat_cover_crouched != actor.sneaking ||
                        !same_point(actor.combat_cover_origin, *cover_origin))) {
        actor.combat_cover_origin = *cover_origin;
        actor.combat_cover_revision = geometry_revision_;
        actor.combat_cover_crouched = actor.sneaking;
        actor.combat_cover_values.fill(0.f);
    }
    const auto cover = [&](unsigned slot, h3::Vec point) {
        auto &previous = actor.combat_cover_values[slot];
        auto &probe = actor.combat_cover_points[slot];
        if (previous > 0.f && same_point(probe, point)) {
            ++sight_stats_.cover_reused;
            return previous;
        }
        const auto amount = combat_cover_amount(*cover_origin, point, actor.sneaking,
                                                threat ? CombatProbe::Incoming : CombatProbe::Cover);
        if (!amount)
            return 0.f;
        probe = point;
        previous = *amount;
        return previous;
    };
    if (cover_origin)
        out[CoverHere] = cover(0, actor.position);
    if (unit.has(Capability::Move) && !actor.airborne) {
        constexpr std::array offsets{std::pair{-1.15, .2}, std::pair{1.15, .2},
                                     std::pair{0., -1.1}, std::pair{0., 1.25}};
        for (unsigned i = 0; i < offsets.size(); ++i) {
            const auto [side, north] = offsets[i];
            const auto point = combat_step(actor, side, north);
            if (!point)
                continue;
            out[StepLeft + i] = 1;
            out[StepRise + i] = fraction(space.height(*point) - space.height(actor.position), 1.25);
            if (cover_origin)
                out[CoverLeft + i] = cover(i + 1, *point);
        }
    }

    auto objective = actor.combat_objective;
    if (const auto *response = chat_assignment(actor.handle);
        response && !response->response.empty() && actor.tactical_order) {
        objective.point = actor.tactical_order->destination;
        objective.duty = CombatDuty::Recover;
        objective.channeler = 0;
        objective.deadline = 0;
        objective.owner = -2;
        objective.contested = false;
    } else if (objective.duty == CombatDuty::None) {
        const auto *company = squad(actor.squad);
        if (company && company->outpost >= 0) {
            const auto &site = outposts_[company->outpost];
            objective.point = site.rally;
            objective.duty = site.owner == actor.faction ? CombatDuty::Hold : CombatDuty::Assault;
            objective.contested = site.under_attack;
            objective.owner = site.owner;
        } else if (actor.tactical_order) {
            objective.point = actor.tactical_order->destination;
            objective.duty = actor.tactical_order->leash > 0 ? CombatDuty::Hold : CombatDuty::Assault;
        }
    }
    if (objective.duty != CombatDuty::None) {
        delta(objective.point, ObjectiveRight, 60.);
        out[ObjectiveRange] = fraction(space.dist(actor.position, objective.point), 90.);
        out[ObjectiveHold + static_cast<unsigned>(objective.duty) - 1] = 1;
        out[ObjectiveContested] = objective.contested;
        out[HasObjectiveFlag] = objective.owner >= -1;
        out[GoalOwned] = objective.owner == actor.faction;
        out[GoalEnemyOwned] = objective.owner >= 0 && relation(actor.faction, objective.owner) == -1;
        out[GoalUnclaimed] = objective.owner == -1;
        out[CloseToWinning] = objective.score;
        out[EnemyCloseToWinning] = objective.opposing_score;
        if (objective.deadline > stats_.ticks)
            out[ObjectiveDeadline] = fraction((objective.deadline - stats_.ticks) * limits::step, 60.);
        if (objective.channel_finish > stats_.ticks)
            if (const auto *channeler = inspect(resolve(objective.channeler));
                channeler && relation(actor.faction, channeler->faction) == 1) {
                delta(channeler->position, ChannelRight, 30.);
                out[HasChanneler] = 1;
                out[ChannelRemaining] = fraction((objective.channel_finish - stats_.ticks) * limits::step, 8.);
            }
    }
    const auto &rotation = actor.combat_rotation;
    if (rotation.site) {
        out[Rotation] = 1;
        delta(rotation.point, DestinationRight, 400.);
        out[TravelTime] = fraction(rotation.travel, 90.);
        out[DestinationDeadline] = fraction(rotation.deadline, 90.);
        out[ReportAge] = fraction(rotation.age, 24.);
        out[ReportCount] = fraction(rotation.count, 10.);
        out[LocalReserve] = fraction(rotation.reserve, 10.);
        out[Responders] = fraction(rotation.responders, 10.);
        out[DestinationCoverage] = fraction(rotation.coverage, 10.);
        out[DestinationContested] = rotation.contested;
        out[LocalHealers] = fraction(rotation.local_healers, 4.);
        out[DestinationOwned] = rotation.owned;
    }
}

void World::observe_combat_aim(const Actor &actor, const Actor &enemy, const AttackDef &attack, WeaponStyle style,
                               bool learning, combat_ai::Sample &sample) const {
    using namespace combat_ai;
    const auto &space = terrain_.space();
    const auto errors = [&](double yaw, double pitch, double time) {
        if (style != WeaponStyle::Blade)
            if (const auto desired = projectile_aim_angles(actor, attack, enemy, time))
                return std::pair{fraction(std::remainder(desired->first - yaw, 2 * std::numbers::pi), std::numbers::pi),
                                 fraction(desired->second - pitch, std::numbers::pi)};
        const auto target = time > 0 ? space.exp(enemy.position, enemy.velocity_tangent * time) : enemy.position;
        return body_aim_error(space, actor, target, enemy.sneaking, yaw, pitch);
    };
    auto [yaw, pitch] = errors(actor.yaw, actor.facing_pitch, 0);
    constexpr unsigned pitch_mask = (1U << 3) | (1U << 4) | (1U << 7) | (1U << 8);
    if (sample.aim_objective == AimObjective::Complex && !(sample.aim_mask & pitch_mask))
        pitch = 0.f;
    sample.aim_reference = geometric_aim_scores(yaw, pitch);
    sample.aim_rate_limit = actor.guard_raise > .15 ? shield_turn_speed : actor_turn_speed;
    if (sample.aim_objective == AimObjective::Complex) {
        constexpr double period = decision_ticks * limits::step;
        const auto [body_yaw, body_pitch] = body_aim_error(space, actor, enemy.position, enemy.sneaking,
                                                          actor.yaw, actor.facing_pitch);
        const auto next_origin = space.exp(actor.position, actor.velocity_tangent * period);
        const auto next_target = space.exp(enemy.position, enemy.velocity_tangent * period);
        const auto [next_yaw, next_pitch] = body_aim_error(space, next_origin, actor.sneaking, next_target,
            enemy.sneaking, space.transport_yaw(actor.position, next_origin, actor.yaw), actor.facing_pitch);
        const float yaw_motion = std::remainder(next_yaw - body_yaw, 2.f);
        const float pitch_motion = sample.aim_mask & pitch_mask ? next_pitch - body_pitch : 0.f;
        auto &observation = sample.input.observation;
        observation[SteeringYawError] = yaw;
        observation[SteeringPitchError] = pitch;
        observation[SteeringYawMotion] = yaw_motion;
        observation[SteeringPitchMotion] = pitch_motion;
        observation[SteeringTurnBudget] = static_cast<float>(sample.aim_rate_limit * period);
        if (learning) {
            sample.aim_targets[0] = yaw + yaw_motion;
            sample.aim_targets[1] = pitch + pitch_motion;
        }
    }
    if (learning && sample.aim_objective == AimObjective::Fourier) {
        const auto [next_yaw, next_pitch] = errors(actor.yaw, actor.facing_pitch, decision_ticks * limits::step);
        sample.aim_targets[0] = fraction(std::remainder(next_yaw - yaw, 2.f), fourier_aim_limit);
        sample.aim_targets[1] = fraction(next_pitch - pitch, fourier_aim_limit);
    }
    if (learning && sample.aim_objective == AimObjective::Alignment) {
        const auto [goal_yaw, goal_pitch] = errors(actor.yaw, actor.facing_pitch, decision_ticks * limits::step);
        sample.aim_targets = geometric_aim_scores(goal_yaw, goal_pitch);
    }
}
} // namespace curved
