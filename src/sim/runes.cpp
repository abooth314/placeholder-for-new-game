#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include <cmath>
#include <numbers>

namespace curved {
namespace {
constexpr double footing_tolerance = .16;

h3::Vec raise(const h3::Space &space, h3::Vec point, double metres) {
    return space.lift(space.ground(point), space.height(point) + metres);
}
} // namespace

std::optional<h3::Vec> World::rune_footing(const RuneSite &site, h3::Vec base) const {
    if (!site.support)
        return !terrain_.ground_hole(base) ? std::optional{terrain_.surface(base)} : std::nullopt;
    const auto *object = static_object(site.support);
    if (object && object->enabled)
        for (const auto &floor : structure_support_samples(*object, terrain_.space(), base))
            if (floor.surface == site.patch)
                return floor.point;
    return {};
}

bool World::rune_fits(const RuneSite &site) const {
    const auto &h = terrain_.space();
    const auto base = h.ground(site.position);
    const auto frame = h.frame(base);
    const auto nearby = structures_.query(site.position, combat_number(catalog_, "rune.trigger_radius", 3.) + 1);
    constexpr int rim_samples = 12;
    for (int i = 0; i <= rim_samples; ++i) {
        const double angle = i * 2 * std::numbers::pi / rim_samples;
        const auto at = i == 0 ? base : h.exp(base, (frame.east * std::cos(angle) + frame.north * std::sin(angle)) *
                                                  combat_number(catalog_, "rune.trigger_radius", 3.));
        const auto surface = rune_footing(site, at);
        if (!surface || std::abs(h.height(*surface) - h.height(site.position)) > .93 * combat_number(catalog_, "rune.trigger_radius", 3.))
            return false;
        const auto above = raise(h, *surface, .13);
        if (terrain_.solid_at(above, .01) || !static_clear(above, .025, .05, {}, &nearby))
            return false;
    }
    return true;
}

RunePreview World::trace_rune_surface(h3::Vec from, h3::Vec direction, double reach, bool check_footprint) const {
    const auto &h = terrain_.space();
    const auto nearby = structures_.query(h.exp(from, direction * (reach * .5)), reach * .5 + .36);
    const auto blocked = [&](h3::Vec p) {
        return (!terrain_.above_sight_ceiling(p) && terrain_.solid_at(p)) ||
               std::any_of(nearby.begin(), nearby.end(), [&](const auto *object) {
                   return object->enabled && object_overlap(*object, h, p, .025, .035);
               });
    };
    double last_clear = 0;
    const int samples = static_cast<int>(std::ceil(reach / .055));
    for (int i = 1; i <= samples; ++i) {
        double contact = reach * i / samples;
        auto point = h.exp(from, direction * contact);
        if (!terrain_.valid_position(point))
            return {};
        if (!blocked(point)) {
            last_clear = contact;
            continue;
        }
        for (int refine = 0; refine < 8; ++refine) {
            const double middle = (last_clear + contact) * .5;
            if (blocked(h.exp(from, direction * middle)))
                contact = middle;
            else
                last_clear = middle;
        }
        point = h.exp(from, direction * contact);
        const auto velocity = h.transport(from, point, direction);
        std::optional<RuneSite> best;
        double difference = .23;
        const auto consider = [&](RuneSite site) {
            const double gap = std::abs(h.height(point) - h.height(site.position));
            if (gap < difference) {
                best = site;
                difference = gap;
            }
        };
        if (terrain_.solid_at(point) && !terrain_.ground_hole(point))
            consider({terrain_.surface(point)});
        for (const auto *object : nearby)
            if (object->enabled)
                for (const auto &floor : structure_support_samples(*object, h, point))
                    if (h.dot(floor.normal, h.transport(point, floor.point, velocity)) < -.02)
                        consider({floor.point, object->handle, floor.surface});
        return {point, best, best && (!check_footprint || rune_fits(*best))};
    }
    return {};
}

std::optional<RuneSite> World::trace_rune(h3::Vec from, h3::Vec direction, double reach) const {
    auto preview = trace_rune_surface(from, direction, reach);
    return preview.fits ? preview.footing : std::nullopt;
}

RunePreview World::preview_rune(const Actor &a, bool check_footprint) const {
    const auto &h = terrain_.space();
    const auto frame = h.frame(a.position, a.facing_requested ? a.facing_yaw : a.yaw);
    const auto from = raise(h, a.position, character_eye_height);
    const auto pitch = a.facing_requested ? a.facing_pitch : 0.;
    const auto look = frame.north * std::cos(pitch) + frame.up * std::sin(pitch);
    return trace_rune_surface(from, h.unit(h.transport(a.position, from, look)), combat_number(catalog_, "rune.range", 16.), check_footprint);
}

std::optional<RuneSite> World::aimed_rune(const Actor &a) const {
    const auto preview = preview_rune(a, a.controller != Controller::Player);
    return preview.fits ? preview.footing : std::nullopt;
}

bool World::rune_ready(const Actor &actor) const {
    return combat && actor.secondary_ready_at <= time() && !actor.action_disabled(time()) &&
           actor.values.has_mana() && (actor.god || actor.values.mana() >= combat_number(catalog_, "rune.mana", 24.));
}

bool World::combat_rune_ready(const Actor &actor) const {
    return actor.weapon.phase == WeaponPhase::Idle && catalog_.units.at(actor.base).has(Capability::Rune) &&
           rune_ready(actor) && runes_.size() < limits::runes &&
           std::ranges::none_of(runes_, [&](const GroundRune &rune) { return rune.caster == actor.handle.ref; });
}

bool World::place_rune(Actor &a, Handle requested, bool aimed, bool planned_ai) {
    if (!rune_ready(a))
        return false;
    const auto old = std::find_if(runes_.begin(), runes_.end(), [&](const auto &r) { return r.caster == a.handle.ref; });
    if ((planned_ai && old != runes_.end()) || (old == runes_.end() && runes_.size() >= limits::runes))
        return false;

    const auto &h = terrain_.space();
    auto site = aimed ? aimed_rune(a) : std::optional<RuneSite>{};
    if (!aimed) {
        const auto *target = inspect(requested);
        if (!target || target->airborne || relation(a.faction, target->faction) != -1 ||
            h.dist(a.position, target->position) > (planned_ai ? 9. : combat_number(catalog_, "rune.range", 16.)))
            return false;
        auto goal = target->position;
        if (planned_ai) {
            if (!catalog_.units.at(target->base).has(Capability::Melee))
                return false;
            const auto start = h.ground(goal), end = h.ground(a.position);
            const double distance = h.dist(start, end);
            const double lead = combat_number(catalog_, "rune.trigger_radius", 3.) + .43;
            if (distance < lead + .85)
                return false;
            const auto ahead = h.interpolate(start, end, lead / distance);
            const auto footing = walking_surface(ahead, goal, .045);
            if (!footing)
                return false;
            goal = *footing;
        }
        const auto from = raise(h, a.position, 1.45);
        const auto ray = h.log(from, goal);
        const double distance = h.norm(ray);
        if (distance < .01)
            return false;
        site = trace_rune(from, ray * (1 / distance), std::min(combat_number(catalog_, "rune.range", 16.), distance + .7));
        if (!site || h.dist(site->position, goal) > .55)
            return false;
    }
    if (!site)
        return false;
    const auto &attack = catalog_.attacks.at(catalog_.units.at(a.base).attack);
    GroundRune rune{*site, a.handle.ref, a.faction, time() + combat_number(catalog_, "rune.arm_time", .7), time() + combat_number(catalog_, "rune.lifetime", 75.),
                    attack.damage * combat_number(catalog_, "rune.damage_factor", 1.55) * a.values.effective(Value::DamageMultiplier), combat_credit(a),
                    next_ground_effect_id_++};
    if (old == runes_.end())
        runes_.push_back(rune);
    else
        *old = rune;
    a.secondary_ready_at = time() + combat_number(catalog_, "rune.recovery", 3.4);
    if (a.weapon.phase == WeaponPhase::Charge)
        a.weapon = {};
    spend_cast(a, combat_number(catalog_, "rune.mana", 24.));
    ++stats_.runes_placed;
    if (combat_drill_)
        combat_drill_->attempt(*this, a, rune.learning_credit);
    feedback(catalog_.sounds.contains("core:rune_cast") ? "core:rune_cast" : attack.sound,
             raise(h, site->position, .16), Feedback::Magic, a.faction, "rune-place");
    begin_ability_gesture(a, AbilityKind::RunePlace);
    ability_effect(AbilityKind::RunePlace, AbilityStage::Impact, a.handle, a.faction, site->position, {}, a.position);
    return true;
}

bool World::rune_active(const GroundRune &rune) const {
    if (time() >= rune.expires_at)
        return false;
    if (!rune.site.support)
        return true;
    const auto *support = static_object(rune.site.support);
    return support && support->enabled;
}

bool World::can_detonate_rune(const Actor &actor, double range, bool planned, Handle requested) const {
    const auto rune = std::ranges::find(runes_, actor.handle.ref, &GroundRune::caster);
    if (rune == runes_.end() || !rune_active(*rune) || time() < rune->arms_at)
        return false;
    const auto &h = terrain_.space();
    if (h.dist(actor.position, rune->site.position) > range)
        return false;
    const auto eye = raise(h, actor.position, 1.55);
    const auto point = raise(h, rune->site.position, .14);
    if (!line_of_sight(eye, point))
        return false;
    if (planned) {
        const auto *enemy = inspect(requested);
        return enemy && relation(actor.faction, enemy->faction) == -1 &&
               h.dist(rune->site.position, enemy->position) <= combat_number(catalog_, "rune.blast_radius", 4.) &&
               line_of_sight(point, raise(h, enemy->position, .7));
    }
    const auto frame = h.frame(eye, h.transport_yaw(actor.position, eye, actor.facing_requested ? actor.facing_yaw : actor.yaw));
    const auto look = frame.north * std::cos(actor.facing_pitch) + frame.up * std::sin(actor.facing_pitch);
    const auto delta = h.log(eye, point);
    const double along = h.dot(look, delta);
    return along > 0 && h.norm(delta - look * along) <= .95;
}

void World::burst_rune(const GroundRune &rune, Handle trigger) {
    const auto &h = terrain_.space();
    const auto base = h.ground(rune.site.position);
    const auto center = raise(h, rune.site.position, .27);
    const double height = h.height(rune.site.position);
    for (const auto handle : spatial_.query(base, combat_number(catalog_, "rune.blast_radius", 4.), h)) {
        const auto *enemy = inspect(handle);
        if (!enemy || relation(rune.faction, enemy->faction) != -1)
            continue;
        const double distance = h.dist(base, h.ground(enemy->position));
        if (handle != trigger && (distance > combat_number(catalog_, "rune.blast_radius", 4.) ||
            std::abs(h.height(enemy->position) - height) > combat_number(catalog_, "rune.blast_radius", 4.) ||
            !line_of_sight(center, raise(h, enemy->position, .70))))
            continue;
        const double falloff = handle == trigger ? 1. : .45 + .55 * (1 - distance / combat_number(catalog_, "rune.blast_radius", 4.));
        strike_actor(handle, rune.damage * falloff, DamageType::Arcane, rune.faction, rune.caster, center, 0, rune.learning_credit);
    }
    ++stats_.runes_triggered;
    feedback(catalog_.sounds.contains("core:rune_burst") ? "core:rune_burst" : "core:magic", center,
             Feedback::RuneBurst, rune.faction, "rune-burst", {}, {}, "core:rune_burst");
}

void World::step_runes() {
    const auto &h = terrain_.space();
    std::erase_if(runes_, [&](const GroundRune &rune) {
        const auto &site = rune.site;
        if (!rune_active(rune))
            return true;
        if (!combat || time() < rune.arms_at)
            return false;
        const auto base = h.ground(site.position);
        // The spatial index covers the ground projection. Both radii are
        // measured on that same native ground plane as the visible rings.
        const auto nearby = spatial_.query(base, combat_number(catalog_, "rune.blast_radius", 4.), h);
        Handle trigger;
        for (const auto handle : nearby) {
            const auto *enemy = inspect(handle);
            if (!enemy || enemy->airborne || relation(rune.faction, enemy->faction) != -1)
                continue;
            const auto feet = h.ground(enemy->position);
            if (h.dist(base, feet) > combat_number(catalog_, "rune.trigger_radius", 3.))
                continue;
            const auto footing = rune_footing(site, feet);
            if (footing && h.dist(*footing, enemy->position) <= footing_tolerance) {
                trigger = handle;
                break;
            }
        }
        if (!trigger)
            return false;
        burst_rune(rune, trigger);
        return true;
    });
}
} // namespace curved
