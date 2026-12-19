#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
using namespace curved;
namespace {
unsigned assertions = 0;
void require(bool value, const char *message) {
    ++assertions;
    if (!value)
        throw std::runtime_error(message);
}
std::unique_ptr<World> quiet(const Catalog &c, const Terrain &t) {
    auto w = std::make_unique<World>(c, t, false);
    w->ai = false;
    w->reinforce_rate = 0;
    return w;
}
Handle body(World &w, const std::string &base, int faction, h3::Vec point) {
    const auto h = w.spawn(base, faction, point);
    require(h && w.teleport(h, point), "weapon fixture creates exact live native body");
    return h;
}
PlayerIntent look(double yaw = 0, double pitch = 0, bool fire = false, Handle target = {}) {
    PlayerIntent intent;
    intent.facing = true;
    intent.facing_yaw = yaw;
    intent.facing_pitch = pitch;
    intent.primary = fire;
    intent.target = target;
    return intent;
}
void prime(World &w, Handle source, double yaw = 0, double pitch = 0) {
    require(w.possess(source), "weapon fixture uses production possession");
    w.player_intent(look(yaw, pitch));
    for (int tick = 0; tick < 20; ++tick)
        w.step();
}
int charge_windup_ticks(const AttackDef &attack) {
    return static_cast<int>(std::ceil(attack.minimum_charge / limits::step));
}
void trigger(World &w, double yaw = 0, double pitch = 0, Handle target = {}) {
    w.player_intent(look(yaw, pitch, true, target));
    w.step();
    const auto *a = w.inspect(w.possessed());
    if (a && (a->weapon.phase == WeaponPhase::Draw || a->weapon.phase == WeaponPhase::Load))
        for (int tick = 0; tick < 18; ++tick)
            w.step();
    if (a && a->weapon.phase == WeaponPhase::Charge) {
        const auto &content = w.catalog();
        const auto ticks = charge_windup_ticks(content.attacks.at(content.units.at(a->base).attack));
        for (int tick = 0; tick < ticks; ++tick)
            w.step();
    }
    w.player_intent(look(yaw, pitch));
    if (a && (a->weapon.phase == WeaponPhase::Draw || a->weapon.phase == WeaponPhase::Load ||
              a->weapon.phase == WeaponPhase::Charge))
        w.step();
}
bool heard(const World &w, const std::string &sound) {
    return std::any_of(w.events().begin(), w.events().end(),
                       [&](const BattleEvent &event) { return event.sound == sound; });
}
std::pair<double, double> aim(const World &w, Handle source, h3::Vec point, double height = 1.45) {
    const auto &h = w.terrain().space();
    const auto a = w.inspect(source);
    const bool siege = w.catalog().units.at(a->base).has(Capability::Siege);
    const auto muzzle = h.offset(a->position, 0, siege ? 2.4 : height, 0);
    const auto direction = h.transport(muzzle, a->position, h3::unit(h.log(muzzle, point)));
    const auto f = h.frame(a->position);
    const double x = h3::dot(direction, f.east), z = h3::dot(direction, f.north);
    return {std::atan2(x, z), std::atan2(h3::dot(direction, f.up), std::hypot(x, z))};
}
void empty_and_forward(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    {
        auto w = quiet(c, t);
        const auto source = body(*w, "core:swordsman", 0, p);
        prime(*w, source);
        const auto swings = w->stats().melee;
        trigger(*w);
        require(w->stats().melee == swings + 1 && w->inspect(source)->cooldown > 0 &&
                    w->inspect(source)->weapon.phase == WeaponPhase::Blade && !heard(*w, "core:steel"),
                "an empty-air input starts a real, quiet windup");
        bool whoosh = false;
        for (int tick = 0; tick < 21; ++tick) {
            w->step();
            whoosh |= heard(*w, "core:steel");
        }
        require(whoosh && !w->stats().blade_contacts && w->inspect(source)->weapon.phase == WeaponPhase::Blade,
                "a missed stroke plays its release cue and keeps its recovery pose while the sword is unavailable");
        require(!w->use_primary(source), "held melee cannot bypass native recovery after whiff");
        for (int tick = 0; tick < 13; ++tick)
            w->step();
        require(w->inspect(source)->weapon.phase == WeaponPhase::Idle && w->inspect(source)->cooldown < 1e-9,
                "the sword returns to idle at readiness");
    }
    for (const char *base : {"core:archer", "core:catapult", "core:arcanist"}) {
        auto w = quiet(c, t);
        const auto source = body(*w, base, 0, p);
        prime(*w, source);
        const double before = w->inspect(source)->values.mana();
        const auto shots = w->stats().shots;
        trigger(*w);
        require(w->stats().shots == shots + 1 && !w->projectiles().empty() &&
                    w->inspect(source)->cooldown > 0 && !w->events().empty(),
                "empty-air player primary launches actual native projectile without selection");
        const auto &attack = c.attacks.at(c.units.at(base).attack);
        require(std::abs(w->inspect(source)->values.mana() - (before - attack.mana_cost)) < 1e-7,
                "manual projectile pays authored mana exactly once upon admission");
        require(!w->use_primary(source) && w->stats().shots == shots + 1,
                "manual projectile repeat respects native cooldown");
    }
    for (const char *base : {"core:archer", "core:catapult", "core:arcanist"}) {
        auto w = quiet(c, t);
        const auto source = body(*w, base, 0, p);
        const double distance = c.units.at(base).has(Capability::Siege) ? 9.5 : 8.;
        const auto target = body(*w, "core:archer", 1, t.surface(h.offset(p, 0, 0, distance)));
        w->set_relation(0, 1, -1);
        prime(*w, source);
        const double health = w->inspect(target)->values.health();
        trigger(*w);
        bool impact = false;
        for (int tick = 0; tick < 90; ++tick) {
            w->step();
            impact |= !w->remnants().empty() || w->stats().rolling_stones > 0;
        }
        require(w->inspect(target) && w->inspect(target)->values.health() < health && impact,
                "unselected forward shot reaches native actor collision damage and impact state");
    }
}
void rear_and_targeted(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    {
        auto w = quiet(c, t);
        const auto source = body(*w, "core:swordsman", 0, p);
        const auto behind = body(*w, "core:archer", 1, t.surface(h.offset(p, 0, 0, -1.8)));
        w->set_relation(0, 1, -1);
        prime(*w, source);
        const double health = w->inspect(behind)->values.health();
        trigger(*w, 0, 0, behind);
        for (int tick = 0; tick < 40; ++tick)
            w->step();
        require(w->inspect(behind)->values.health() == health,
                "selected enemy behind player is not auto-hit by forward manual slash");
        trigger(*w, std::numbers::pi, 0, behind);
        require(w->inspect(behind)->values.health() == health, "the blade never damages in its windup");
        for (int tick = 0; tick < 20; ++tick)
            w->step();
        require(w->inspect(behind)->values.health() < health && w->stats().blade_contacts == 1 &&
                    w->combat_texts().size() == 1 && w->combat_texts().front().kind == CombatTextKind::Damage,
                "native blade contact follows the look and publishes one applied damage number");
        const auto wounded = w->inspect(behind)->values.health();
        for (int tick = 0; tick < 35; ++tick)
            w->step();
        trigger(*w, std::numbers::pi, 1.38, behind);
        for (int tick = 0; tick < 20; ++tick)
            w->step();
        require(w->inspect(behind)->values.health() == wounded,
                "blade raised over a nearby enemy misses despite the same yaw and distance");
    }
    {
        auto w = quiet(c, t);
        const auto source = body(*w, "core:archer", 0, p);
        const auto behind = body(*w, "core:archer", 1, t.surface(h.offset(p, 0, 0, -8)));
        w->set_relation(0, 1, -1);
        prime(*w, source);
        const double health = w->inspect(behind)->values.health();
        trigger(*w, 0, 0, behind);
        for (int tick = 0; tick < 90; ++tick)
            w->step();
        require(w->inspect(behind)->values.health() == health && w->stats().projectile_arrows_missed == 1 &&
                    !w->stats().projectile_arrows_shielded,
                "a forward shot misses its target behind the shooter and settles once as a miss");
        w->player_intent({});
        w->step();
        require(w->use_primary(source, behind),
                "explicit targeted API remains admitted without manual facing request");
        for (int tick = 0; tick < 90; ++tick)
            w->step();
        require(w->inspect(behind)->values.health() < health && w->stats().projectile_arrows_missed == 1,
                "an actual hostile body hit does not add a miss");
    }
}
void draw_and_block(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    {
        auto w = quiet(c, t);
        const auto archer = body(*w, "core:archer", 0, p);
        prime(*w, archer);
        w->player_intent(look(0, 0, true));
        w->step();
        require(w->inspect(archer)->weapon.phase == WeaponPhase::Draw && heard(*w, "core:bow_draw"),
                "holding primary admits a real nock with its own cue");
        w->player_intent(look());
        for (int tick = 0; tick < 10; ++tick)
            w->step();
        require(!w->stats().shots, "releasing before the arrow is nocked cancels the draw");
        w->player_intent(look(0, 0, true));
        for (int tick = 0; tick < 32; ++tick)
            w->step();
        require(!w->stats().shots && w->inspect(archer)->weapon.elapsed >= bow_draw_time,
                "holding a full draw waits for release");
        for (double alpha : {0., .13, .5, .92, 1.})
            require(charge_fraction(w->inspect(archer)->weapon.elapsed - (1 - alpha) * limits::step, bow_draw_time) > .999999,
                    "settled bow pose stays at full draw across render subframes");
        auto captured = look();
        captured.cancelled = true;
        w->player_intent(captured);
        w->step();
        require(!w->stats().shots && w->inspect(archer)->weapon.phase == WeaponPhase::Idle,
                "input capture discards a held draw without firing");
        trigger(*w);
        require(w->stats().shots == 1 && heard(*w, "core:bow") && w->inspect(archer)->cooldown > 0,
                "full draw releases one real arrow and plays its distinct shot sound");
        require(!w->projectiles().empty() && w->projectiles().front().charge_fraction == 1.,
                "a fully drawn arrow records a full charge");
        require(std::abs(w->inspect(archer)->cooldown - .2) < 1e-9 && bow_draw_time == .4,
                "core bow has a 400 ms full draw and 200 ms release cooldown");
        w->player_intent(look(0, 0, true));
        for (int tick = 1; tick < 6; ++tick) {
            w->step();
            require(w->inspect(archer)->weapon.phase == WeaponPhase::Recover,
                    "bow cannot draw before its fifth of a second after launch");
        }
        w->step();
        require(w->inspect(archer)->weapon.phase == WeaponPhase::Draw && w->stats().shots == 1,
                "holding the next draw starts exactly six ticks after the arrow launches");
    }
    for (int mode = 0; mode < 5; ++mode) {
        auto w = quiet(c, t);
        const bool active = mode != 0, melee = mode == 2, magic = mode == 3, siege = mode == 4;
        const auto shield = body(*w, "core:swordsman", 1, p);
        const double offset = active ? 0 : -.52;
        const auto origin = t.surface(h.offset(p, offset, 0, melee ? -1.9 : -9));
        const auto shooter = body(*w, melee ? "core:swordsman" : magic ? "core:arcanist"
                                             : siege ? "core:catapult" : "core:archer", 0, origin);
        w->set_relation(0, 1, -1);
        prime(*w, shield, std::numbers::pi);
        auto secondary = look(std::numbers::pi);
        secondary.secondary = active;
        w->player_intent(secondary);
        w->step();
        const double first = w->inspect(shield)->guard_raise;
        for (int tick = 0; tick < 6; ++tick)
            w->step();
        const double raised = w->inspect(shield)->guard_raise;
        require(active ? (first > 0 && first < 1 && raised == 1) : raised == 0,
                "guard lift has a real interpolated native pose");
        const double hp = w->inspect(shield)->values.health();
        // Passive arrow is aimed by the native shooter at a flank-biased
        // lane. Use a second friendly target behind it to hold that aim line.
        const auto target = active ? shield : body(*w, "core:archer", 1, t.surface(h.offset(p, offset, 0, 1.6)));
        require(w->use_primary(shooter, target), "incoming attack starts at a native body");
        bool block_sound = false;
        for (int tick = 0; tick < 36; ++tick) {
            w->step();
            block_sound |= heard(*w, "core:shield_block");
        }
        if (magic || siege)
            require(!w->stats().shield_blocks && w->inspect(shield)->values.health() < hp,
                    "magic and stones bypass the raised plate and reach the actual body");
        else
            require(w->stats().shield_blocks == 1 && block_sound && w->inspect(shield)->values.health() == hp,
                    "a blade or arrow meeting the physical shield is stopped with block feedback");
    }
}

void shield_stamina_and_facing(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto at = t.surface(h3::origin());
    const auto front = t.surface(h.offset(at, 0, 0, 5.));
    const auto side = t.surface(h.offset(at, 3.4, 0, 0));
    auto aegis_catalog = c;
    auto &sentinel = aegis_catalog.units.at("core:swordsman");
    sentinel.capabilities |= static_cast<unsigned>(Capability::Aegis);
    sentinel.mana = 72;
    for (const auto &[scale, ward, aegis] : std::array{std::tuple{.2, false, false}, std::tuple{3.5, false, false},
            std::tuple{1., true, false}, std::tuple{3.5, true, false}, std::tuple{1., false, true}}) {
        auto w = quiet(aegis ? aegis_catalog : c, t);
        const auto shield = body(*w, "core:swordsman", 0, at);
        const auto archer = body(*w, "core:archer", 1, front);
        require(w->set_relation(0, 1, -1, true) && w->set_actor_value(archer, Value::DamageMultiplier, scale) &&
                    w->set_actor_value(shield, Value::StaminaRegen, 0), "shield stamina fixture");
        prime(*w, shield);
        auto guard = look();
        guard.secondary = true;
        w->player_intent(guard);
        for (int i = 0; i < 14; ++i)
            w->step();
        if (ward) {
            const auto cleric = body(*w, "core:cleric", 0, t.surface(h.offset(at, -2.5, 0, -1.7)));
            require(w->use_secondary(cleric, shield), "a native Ward covers a raised shield");
        }
        const auto &before = *w->inspect(shield);
        const double hp = before.values.health();
        const double stamina = before.values.stamina();
        const double absorb = ward ? before.ward_health : aegis ? before.aegis->health : 0.;
        const auto &arrow = c.attacks.at(c.units.at("core:archer").attack);
        const double damage = arrow.damage * scale * damage_factor(arrow.damage_type, before.armor);
        const double physical = std::max(0., damage - absorb);
        require(w->use_primary(archer, shield), "a native arrow winds up against the guard");
        for (int i = 0; i < 40; ++i)
            w->step();
        const auto &after = *w->inspect(shield);
        const double ward_left = ward ? after.ward_health : aegis ? after.aegis->health : 0.;
        require(after.values.health() == hp && std::abs(stamina - after.values.stamina() - .90 * physical) < 1e-7 &&
                    std::abs(ward_left - std::max(0., absorb - damage)) < 1e-7 &&
                    w->stats().shield_blocks == (physical > 0 ? 1u : 0u),
                "stamina must match only the damage stopped by the physical shield");
        require(after.arrow_shield_hit_tick > 0 && w->stats().projectile_arrows_shielded == 1 &&
                    !w->stats().projectile_arrows_missed,
                "a blocked arrow settles once as shield contact, including when absorption paid the damage");
    }
    for (bool side_shot : {true, false}) {
        auto w = quiet(c, t);
        const auto defender = body(*w, "core:swordsman", 0, at);
        const auto archer = body(*w, "core:archer", 1, side_shot ? side : front);
        require(w->set_relation(0, 1, -1, true), "side shot fixture sets hostile teams");
        prime(*w, defender);
        w->release();
        require(w->use_primary(archer, defender), "archer targets the physical defender");
        for (int i = 0; i < 25 && w->projectiles().empty(); ++i)
            w->step();
        require(w->projectiles().size() == 1 && w->possess(defender),
                "a close arrow is already in flight when the defender reacts");
        const auto initial = w->inspect(defender)->yaw;
        const double hp = w->inspect(defender)->values.health();
        auto guard = look(side_shot ? std::numbers::pi / 2 : 0.);
        guard.secondary = true;
        w->player_intent(guard);
        w->step();
        const double first = std::abs(std::remainder(w->inspect(defender)->yaw - initial, 2 * std::numbers::pi));
        require(first <= shield_turn_speed * limits::step + 1e-8, "guard heading exceeded the angular speed limit");
        for (int i = 0; i < 12; ++i)
            w->step();
        require(side_shot ? w->stats().shield_blocks == 0 && w->inspect(defender)->values.health() < hp
                          : w->stats().shield_blocks == 1 && w->inspect(defender)->values.health() == hp,
                "a close ninety-degree arrow must land before the shield can turn, while frontal guard still works");
    }
}
void opaque_targets(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    auto weapons_only = c;
    // Isolate weapon visibility from valid class effects such as knockback,
    // which can move an otherwise stationary target back behind the wall.
    weapons_only.units.at("core:archer").extra_abilities.fill({});
    auto w = quiet(weapons_only, t);
    const auto &castle = w->fortresses()[0].body;
    auto local = [&](double x, double z) {
        return t.surface(h.offset(castle.position, x * castle.scale, 0, z * castle.scale, castle.yaw));
    };
    const auto a = body(*w, "core:archer", 0, local(7., -7.));
    const auto b = body(*w, "core:archer", 1, local(11., -7.));
    require(w->set_actor_value(a, Value::MoveSpeed, 0) && w->set_actor_value(b, Value::MoveSpeed, 0),
            "perception fixture holds two stationary, unpossessed AI");
    w->set_relation(0, 1, -1, true);
    w->ai = true;
    for (int tick = 0; tick < 55; ++tick)
        w->step();
    require(!w->inspect(a)->target && !w->inspect(b)->target && w->stats().bows_drawn == 0,
            "neither AI selects or draws at an enemy through the same opaque castle wall");
    bool visible = false;
    for (const double z : {-4.7, -9.3, -3.9})
        if (const auto point = local(7., z);
            w->position_clear(point, .58, b) &&
            w->visible_at(h.offset(w->inspect(a)->position, 0, 1.55, 0), h.offset(point, 0, 1.23, 0)) &&
            w->teleport(b, point)) {
            visible = true;
            break;
        }
    require(visible, "target steps into the same passage");
    for (int tick = 0; tick < 60; ++tick)
        w->step();
    if (!w->stats().shots) {
        const auto *actor = w->inspect(a); const auto report = w->actor_control_report(a);
        const auto *input = w->actor_controls(a);
        std::cerr << "Opaque target debug: " << (report ? report->reason : "no report") << " error "
            << (report ? report->error : "") << " focus " << bool(actor->target) << " phase " << int(actor->weapon.phase)
            << " elapsed " << actor->weapon.elapsed << " primary " << (input && input->primary)
            << " release " << (input && input->release) << " facing " << actor->facing_requested
            << " sees " << w->sees_actor(*actor, *w->inspect(b)) << '\n';
    }
    require(w->stats().shots >= 1, "AI uses a native weapon when the formerly hidden enemy becomes visible");
}
void stacked_targets(const Catalog &c) {
    const Terrain terrain(c.maps.at(2), 8147);
    const auto &h = terrain.space();
    auto w = quiet(c, terrain);
    const auto upper = body(*w, "core:archer", 0, terrain.surface(h3::origin()));
    const auto lower = body(*w, "core:archer", 1, terrain.crypt_floor());
    require(w->set_actor_value(upper, Value::MoveSpeed, 0) &&
                w->set_actor_value(lower, Value::MoveSpeed, 0),
            "layer fixture holds native archers on separate floors");
    w->set_relation(0, 1, -1, true);
    w->ai = true;
    for (int tick = 0; tick < 56; ++tick)
        w->step();
    require(!w->inspect(upper)->target && !w->inspect(lower)->target && !w->stats().bows_drawn,
            "AI does not target or draw across solid ground in either direction");
    const auto same_floor = h.offset(terrain.crypt_floor(), 0, 0, 3.8);
    require(w->teleport(upper, same_floor), "the upper actor can join the lower level through the native placement API");
    for (int tick = 0; tick < 56; ++tick)
        w->step();
    require(w->stats().shots >= 1, "AI acquires an enemy in the same clear lower passage");

    auto rune_world = quiet(c, terrain);
    const auto caster = body(*rune_world, "core:arcanist", 0, same_floor);
    const auto above = body(*rune_world, "core:swordsman", 1, terrain.surface(h3::origin()));
    rune_world->set_relation(0, 1, -1);
    const auto [yaw, pitch] = aim(*rune_world, caster, terrain.crypt_floor(), character_eye_height);
    prime(*rune_world, caster, yaw, pitch);
    auto cast = look(yaw, pitch);
    cast.secondary = true;
    rune_world->player_intent(cast);
    rune_world->step();
    cast.secondary = false;
    rune_world->player_intent(cast);
    rune_world->step();
    require(rune_world->runes().size() == 1 && rune_world->runes().front().site.support,
            "the rune binds to the crypt floor below the terrain");
    for (int tick = 0; tick < 28; ++tick)
        rune_world->step();
    require(rune_world->stats().runes_triggered == 0 && rune_world->runes().size() == 1,
            "an armed rune ignores hostile feet on the separate ground above it");
    require(rune_world->teleport(above, terrain.crypt_floor()), "the hostile can enter the rune's actual floor");
    rune_world->step();
    require(rune_world->stats().runes_triggered == 1 && rune_world->runes().empty(),
            "the same feet detonate the rune at the supported crypt height");
}
void walls(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    for (const char *base : {"core:archer", "core:catapult", "core:arcanist"}) {
        auto w = quiet(c, t);
        const auto &castle = w->fortresses()[0].body;
        auto local = [&](double x, double z) {
            return t.surface(h.offset(castle.position, x * castle.scale, 0, z * castle.scale, castle.yaw));
        };
        const auto source = body(*w, base, 0, local(7, -7));
        const auto target = body(*w, "core:swordsman", 1, local(11, -7));
        w->set_relation(0, 1, -1);
        prime(*w, source);
        const double health = w->inspect(target)->values.health();
        const auto [yaw, pitch] = aim(*w, source, h.offset(w->inspect(target)->position, 0, 1.2, 0));
        auto blocked = look(yaw, pitch);
        blocked.controller_aim = true;
        w->player_intent(blocked);
        w->step();
        require(w->weapon_aim().contact == AimContact::None && !w->weapon_aim().lead,
                "cover suppresses hostile reticle light and controller correction");
        trigger(*w, yaw, pitch, target);
        bool impact = false;
        for (int tick = 0; tick < 100; ++tick) {
            w->step();
            impact |= !w->remnants().empty();
        }
        if (std::string_view(base) == "core:catapult")
            require(!w->stats().shots && !impact && w->siege_aim() && w->siege_aim()->too_close &&
                        w->siege_aim()->obstacle == castle.handle && w->inspect(target)->values.health() == health,
                    "catapult preview stops at a real nearby castle wall and blocks the release");
        else
            require(w->stats().shots == 1 && impact && w->inspect(target)->values.health() == health,
                    "manual arrow and magic hit the castle wall before the actor behind it");
    }
}
void elevated_pitch(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    for (bool elevated : {false, true}) {
        auto w = quiet(c, t);
        const auto found = std::find_if(w->objects().begin(), w->objects().end(),
                                        [](const WorldObject &o) { return o.base == "core:stepping_ruin"; });
        require(found != w->objects().end(), "pitch fixture uses native raised cover");
        auto local = [&](double x, double y) { return h.offset(found->position, x, y, 0, found->yaw); };
        const auto source = body(*w, "core:archer", 0, t.surface(local(-4, 0)));
        const auto target = body(*w, "core:swordsman", 1, local(1.7, 2.1));
        w->set_relation(0, 1, -1);
        prime(*w, source);
        const double health = w->inspect(target)->values.health();
        auto [yaw, pitch] = aim(*w, source, h.offset(w->inspect(target)->position, 0, 1.1, 0));
        trigger(*w, yaw, elevated ? pitch : 0, target);
        for (int tick = 0; tick < 90; ++tick)
            w->step();
        require(w->inspect(target) && (elevated ? w->inspect(target)->values.health() < health
                                                : w->inspect(target)->values.health() == health),
                "look pitch controls upper-storey contact instead of selection snapping trajectory upward");
    }
}
void resources_and_validation(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    {
        auto w = quiet(c, t);
        const auto caster = body(*w, "core:cleric", 0, p);
        prime(*w, caster);
        const double mana = w->inspect(caster)->values.mana();
        trigger(*w);
        require(w->inspect(caster)->values.mana() == mana && w->inspect(caster)->cooldown == 0 &&
                    w->healing_links().empty(),
                "empty fully-healed cleric cast spends no resource recovery or fake effect");
        w->damage_actor(caster, 20);
        trigger(*w);
        require(w->inspect(caster)->values.health() ==
                        w->inspect(caster)->values.effective(Value::MaxHealth) &&
                    w->inspect(caster)->values.mana() == mana - 15 && !w->healing_links().empty(),
                "manual healer can restore injured self through actual heal VFX and mana lifecycle");
    }
    {
        auto w = quiet(c, t);
        const auto caster = body(*w, "core:cleric", 0, p);
        const auto ally = body(*w, "core:swordsman", 0, t.surface(h.offset(p, 0, 0, 7)));
        w->damage_actor(ally, 30);
        prime(*w, caster);
        const double health = w->inspect(ally)->values.health();
        trigger(*w);
        require(w->inspect(ally)->values.health() > health && !w->healing_links().empty(),
                "manual cleric selects valid injured ally in physical aim cone");
    }
    {
        auto w = quiet(c, t);
        const auto caster = body(*w, "core:arcanist", 0, p);
        prime(*w, caster);
        w->damage_value(caster, Value::ManaCurrent, 10000);
        const auto shots = w->stats().shots;
        require(!w->use_primary(caster) && w->stats().shots == shots &&
                    w->inspect(caster)->values.mana() == 0,
                "insufficient mana refuses manual projectile atomically");
        auto invalid = look(0, std::numeric_limits<double>::quiet_NaN(), true);
        w->player_intent(invalid);
        w->step();
        require(!w->inspect(caster)->facing_requested && w->stats().shots == shots,
                "nonfinite look pitch clears intent without firing");
        w->player_intent(look(0, 100));
        w->step();
        require(std::abs(w->inspect(caster)->facing_pitch - 1.45) < 1e-9,
                "native look pitch is bounded before actor admission");
    }
}
void melee_exchanges(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    {
        const auto shield = native_shield(h, p, 0, 1);
        const auto crosses = [&](double height) {
            return shield_contact(h, shield, h.offset(p, 0, height, 1.8),
                                  h.offset(p, 0, height, -.1), .025).has_value();
        };
        require(crosses(1.22) && !crosses(1.82), "raised shield covers the torso and leaves the head exposed");
        auto w = quiet(c, t);
        const auto attacker = body(*w, "core:swordsman", 0, p);
        const auto defender = body(*w, "core:swordsman", 1, t.surface(h.offset(p, 0, 0, 1.85)));
        w->set_relation(0, 1, -1);
        prime(*w, attacker, 0, .14);
        trigger(*w, 0, .14);
        for (int tick = 0; tick < 20; ++tick)
            w->step();
        require(w->stats().blade_contacts == 1 && !w->stats().shield_blocks &&
                    w->inspect(defender)->values.health() < 115,
                "a high aimed sword stroke reaches the body over the carried shield");
    }
    {
        auto w = quiet(c, t);
        const auto source = body(*w, "core:swordsman", 0, p);
        prime(*w, source);
        trigger(*w);
        while (w->inspect(source)->cooldown > .102)
            w->step();
        w->player_intent(look(0, 0, true));
        w->step();
        require(w->stats().melee == 1 && w->inspect(source)->weapon.phase == WeaponPhase::Blade,
                "a quick press at the end of recovery is queued while the sword is committed");
        w->player_intent(look());
        for (int tick = 0; tick < 6; ++tick)
            w->step();
        require(w->stats().melee == 2, "the released press becomes one legal swing at readiness");
    }
    for (bool timed : {true, false}) {
        auto w = quiet(c, t);
        const auto defender = body(*w, "core:swordsman", 1, p);
        const auto attacker = body(*w, "core:swordsman", 0, t.surface(h.offset(p, 0, 0, -1.9)));
        w->set_relation(0, 1, -1);
        prime(*w, defender, std::numbers::pi);
        auto guard = look(std::numbers::pi);
        guard.secondary = true;
        if (!timed) {
            w->player_intent(guard);
            for (int tick = 0; tick < 11; ++tick)
                w->step();
            w->set_actor_value(defender, Value::StaminaCurrent, 2);
        }
        require(w->use_primary(attacker, defender), "a real committed sword supplies a guard test");
        if (timed)
            w->step();
        w->player_intent(guard);
        for (int tick = 0; tick < 10 && !w->stats().shield_blocks; ++tick)
            w->step();
        const auto *shield = w->inspect(defender);
        require(w->stats().shield_blocks == 1 && shield->values.health() == 115,
                "raised guard catches the physical blade");
        require(shield->combat_state.active(w->stats().ticks) && w->inspect(attacker)->combat_state.active(w->stats().ticks),
                "a physical block flags both actors without health damage");
        if (timed)
            require(w->stats().timed_blocks == 1 && w->inspect(attacker)->weapon.ready_at > 1.3 &&
                        shield->values.stamina() > 90 && shield->values.stamina() < 100 &&
                        heard(*w, "core:timed_block"),
                    "timed guard spends less stamina and creates a distinct punishable recovery");
        else
            require(w->stats().guard_breaks == 1 && shield->guard_broken_until > w->time() &&
                        shield->values.stamina() == 0 && shield->guard_raise == 0,
                    "an exhausted held guard buckles after absorbing the strike");
    }
    {
        auto w = quiet(c, t);
        const auto source = body(*w, "core:swordsman", 0, p);
        const auto target = body(*w, "core:archer", 1, t.surface(h.offset(p, 0, 0, 3.4)));
        const double target_health = w->inspect(target)->values.health();
        const auto &attack = c.attacks.at(c.units.at("core:swordsman").attack);
        w->set_relation(0, 1, -1);
        prime(*w, source);
        auto lunge = look(0, 0, true);
        lunge.north = 1;
        lunge.sprint = true;
        w->player_intent(lunge);
        w->step();
        require(w->inspect(source)->weapon.thrust && w->stats().thrusts == 1 &&
                    w->inspect(source)->values.stamina() < 91,
                "legal forward sprint plus attack spends stamina on a narrow thrust");
        w->player_intent(look());
        for (int tick = 0; tick < 14; ++tick)
            w->step();
        require(h.dist(p, w->inspect(source)->position) > .55 &&
                    std::abs(target_health - w->inspect(target)->values.health() - attack.damage * 1.22) < 1e-8,
                "native footwork carries the thrust into a body beyond stationary sword reach");
    }
    {
        auto w = quiet(c, t);
        const auto defender = body(*w, "core:swordsman", 1, p);
        const auto leader = body(*w, "core:swordsman", 0, t.surface(h.offset(p, 0, 0, -1.9)));
        const auto wing = body(*w, "core:swordsman", 0, t.surface(h.offset(p, 0, 0, -3.3)));
        w->set_relation(0, 1, -1);
        prime(*w, defender);
        w->ai = true;
        bool flank = false;
        for (int tick = 0; tick < 48 && w->inspect(defender); ++tick) {
            w->step();
            flank |= std::abs(h.fermi(w->inspect(wing)->position)[0]) > .45 && w->inspect(leader)->target == defender;
        }
        require(flank && std::abs(h.fermi(w->inspect(wing)->position)[0]) > .45,
                "a second melee AI finds a lateral lane instead of queueing directly behind its ally");
    }
}

void centered_melee(const Catalog &catalog, const Terrain &terrain) {
    const auto &h = terrain.space();
    const auto feet = terrain.surface(h.from_fermi(-2., 3.));
    for (const std::string_view role : {"core:swordsman", "core:oathkeeper", "core:infiltrator"}) {
        auto w = quiet(catalog, terrain);
        const auto source = body(*w, std::string(role), 0, feet);
        constexpr double yaw = .71, pitch = -.13;
        const auto target = body(*w, "core:archer", 1, terrain.surface(h.offset(feet, 0, 0, 2.12, yaw)));
        require(w->set_relation(0, 1, -1, true), "centered melee fixture uses hostile teams");
        prime(*w, source, yaw, pitch);
        const auto &unit = catalog.units.at(std::string(role));
        const auto &attack = catalog.attacks.at(unit.attack);
        for (const bool repeat : {false, true}) {
            const auto preview = w->weapon_aim();
            require(preview.target == target && preview.contact == AimContact::Hostile && preview.point,
                    "the melee sightline identifies the unselected enemy on the crosshair");
            const auto health = w->inspect(target)->values.health();
            trigger(*w, yaw, pitch);
            const auto &actor = *w->inspect(source);
            const auto &action = actor.weapon;
            require(action.phase == WeaponPhase::Blade && action.left_hand == (repeat && !unit.offhand_visual.empty()) &&
                    action.reverse == (repeat && unit.offhand_visual.empty()), "native primary uses the expected hand and swing");
            const double contact_time = blade_crossing(action);
            const auto centered = native_blade(h, actor.position, action.yaw, action.pitch, contact_time, action,
                                               attack.reach(actor.values), action.left_hand);
            const auto eye = h.offset(actor.position, 0, character_eye_height, 0);
            const auto sight = h.frame(eye, h.transport_yaw(actor.position, eye, yaw));
            const auto dir = sight.north * std::cos(pitch) + sight.up * std::sin(pitch);
            for (const auto point : {centered.grip, centered.tip}) {
                const auto displacement = h.log(eye, point);
                const auto perpendicular = displacement - dir * h.dot(displacement, dir);
                require(h.norm(perpendicular) < .0003 && h.dot(displacement, dir) > 0,
                        "both endpoints of the blade cross the camera's native sightline");
            }
            double error = -1.;
            for (int tick = 0; tick < 50; ++tick) {
                const auto start = w->inspect(source)->position;
                const double elapsed = w->inspect(source)->weapon.elapsed;
                w->step();
                for (const auto &event : w->events())
                    if (event.faction == 0 && event.kind == Feedback::Impact) {
                        const auto &striker = *w->inspect(source);
                        const double alpha = std::clamp((striker.weapon.contact_at - elapsed) / limits::step, 0., 1.);
                        // Thrusts move the actor during windup, including over slopes.
                        const auto feet = h.interpolate(start, striker.position, alpha);
                        const auto at = h.offset(feet, 0, character_eye_height, 0);
                        const auto frame = h.frame(at, h.transport_yaw(feet, at, yaw));
                        const auto forward = frame.north * std::cos(pitch) + frame.up * std::sin(pitch);
                        const auto hit = h.log(at, event.position);
                        const double depth = h.dot(hit, forward);
                        error = depth > 0. ? h.norm(hit - forward * depth) : -1.;
                    }
            }
            if (error < 0. || error >= .02)
                std::cerr << role << " centered impact error " << error << " m\n";
            require(error >= 0. && error < .02, "the physical melee impact matches the center of the preview");
            const double expected = attack.damage * damage_factor(attack.damage_type, w->inspect(target)->armor);
            require(w->stats().blade_contacts == (repeat ? 2u : 1u) &&
                    std::abs(w->inspect(target)->values.health() - (health - expected)) < 1e-7,
                    "each aimed stroke deals one authored hit, with no second hit for dual wield");
        }
    }
}

void ranged_choices(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    {
        auto w = quiet(c, t);
        const auto bow = body(*w, "core:archer", 0, p);
        prime(*w, bow);
        w->player_intent(look(0, .18, true));
        const int partial_draw_ticks = 1 + static_cast<int>(std::ceil(bow_min_draw / limits::step));
        for (int tick = 0; tick < partial_draw_ticks; ++tick)
            w->step();
        const double before_release = w->inspect(bow)->weapon.elapsed;
        w->player_intent(look(0, .18));
        w->step();
        const auto &atk = c.attacks.at("core:arrow");
        require(w->stats().shots == 1 && !w->projectiles().empty() && w->projectiles().front().damage < atk.damage &&
                    h.norm(w->projectiles().front().flight) / w->projectiles().front().duration < atk.flight_speed * .8,
                "an early draw releases a weaker arrow with lower launch speed");
        const auto &arrow=w->projectiles().front();
        require(before_release >= bow_min_draw && before_release < bow_draw_time &&
                    std::abs(arrow.charge_fraction - before_release/bow_draw_time) < 1.e-8,
                "charge reflects the release instant before the final interpolation tick");
    }
    {
        auto w = quiet(c, t);
        const auto siege = body(*w, "core:catapult", 0, p);
        const auto nearby = body(*w, "core:archer", 1, t.surface(h.offset(p, 4, 0, 0)));
        w->set_relation(0, 1, -1);
        prime(*w, siege);
        require(!w->use_primary(siege, nearby), "explicit siege targeting also rejects a body inside the minimum");
        w->player_intent(look(0, -.62, true));
        for (int tick = 0; tick < 22; ++tick)
            w->step();
        require(w->siege_aim() && w->siege_aim()->contact && w->siege_aim()->range < 8 &&
                    w->siege_aim()->too_close && !w->stats().shots,
                "a downward trajectory previews an obstruction inside the siege minimum");
        w->player_intent(look(0, -.62));
        w->step();
        require(w->inspect(siege)->weapon.phase == WeaponPhase::Load && w->inspect(siege)->cooldown == 0 &&
                    !w->stats().shots,
                "refused close aim retains the load with no cooldown debit");
        w->player_intent(look(0, .19, true));
        w->step();
        require(w->siege_aim() && w->siege_aim()->contact && !w->siege_aim()->too_close &&
                    w->siege_aim()->range >= 8 && w->siege_aim()->arc.size() > 10,
                "a corrected aim previews a legal first contact beyond the minimum");
        const auto impact = w->siege_aim()->end;
        w->player_intent(look(0, .19));
        for (int tick = 0; tick < 65 && !w->stats().rolling_stones; ++tick)
            w->step();
        const auto contact = std::find_if(w->events().begin(), w->events().end(),
                                          [](const auto &e) { return e.kind == Feedback::Stone; });
        require(w->stats().shots == 1 && w->stats().siege_loads == 1 && w->stats().rolling_stones == 1 &&
                    contact != w->events().end() && h.dist(impact, contact->position) < .02,
                "retry releases the retained stone and its actual first contact matches the preview");
    }
}
void rolling_stone(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    {
        auto w = quiet(c, t);
        const auto origin = t.surface(h3::origin());
        const auto siege = body(*w, "core:catapult", 0, origin);
        prime(*w, siege, 0, .19);
        w->player_intent(look(0, .19, true));
        for (int tick = 0; tick < 20; ++tick)
            w->step();
        require(w->siege_aim() && w->siege_aim()->contact && !w->siege_aim()->too_close,
                "catapult previews a legal landing before the dodge");
        const auto landing = w->siege_aim()->end;
        w->player_intent(look(0, .19));
        w->step();
        require(w->stats().shots == 1, "stone is in flight before the sidestep");
        const auto dodger = body(*w, "core:archer", 1, t.surface(landing));
        require(w->set_relation(0, 1, -1) && w->possess(dodger), "dodger starts at the predicted impact");
        const double health = w->inspect(dodger)->values.health();
        PlayerIntent strafe;
        strafe.east = 1;
        w->player_intent(strafe);
        double impact_distance = 0;
        for (int tick = 0; tick < 100; ++tick) {
            if (tick == 25)
                w->player_intent({});
            w->step();
            require(w->inspect(dodger), "the dodger survives through the roll");
            for (const auto &event : w->events())
                if (event.kind == Feedback::Stone)
                    impact_distance = h.dist(event.position, h.offset(w->inspect(dodger)->position, 0, .9, 0));
        }
        require(impact_distance > 1 && impact_distance < 4.2 && w->inspect(dodger)->values.health() == health,
                "a native sidestep clears the flying stone and its roll inside the former splash radius");
    }
    for (bool wounded : {false, true}) {
        auto w = quiet(c, t);
        const auto siege = body(*w, "core:catapult", 0, t.surface(h3::origin()));
        require(w->set_relation(0, 1, -1), "stone fixture uses normal outgoing diplomacy");
        prime(*w, siege);
        trigger(*w, 0, .19);
        require(w->stats().shots == 1, "player releases an actual stone into clear ground");
        for (int tick = 0; tick < 180 && !w->projectiles().empty(); ++tick) {
            const auto &shot = w->projectiles().front();
            if (shot.stone && shot.stone->grounded && (!wounded || h.norm(shot.stone->velocity) <= 6.9))
                break;
            w->step();
        }
        require(!w->projectiles().empty() && w->projectiles().front().stone.has_value(),
                "catapult impact retains the stone as an active physical body");
        const auto &shot = w->projectiles().front();
        const double speed = h.norm(shot.stone->velocity);
        require(shot.stone->grounded && speed > 4 && (!wounded || speed < 8),
                "fixture stages genuine rolling contacts at the intended speed");
        const auto position = t.surface(h.exp(shot.position, shot.stone->direction * 1.15));
        const auto victim = body(*w, "core:archer", 1, position);
        if (wounded)
            require(w->set_actor_value(victim, Value::HealthCurrent, 1), "rolling target starts with one health");
        const double initial = w->inspect(victim)->values.health();
        for (int tick = 0; tick < 15 && !w->stats().stone_pushes; ++tick)
            w->step();
        require(w->inspect(victim) && w->stats().stone_pushes > 0 &&
                    h.dist(position, w->inspect(victim)->position) > .025,
                "grounded stone pushes the actor through native clearance");
        require(wounded ? w->inspect(victim)->values.health() == 1
                        : w->inspect(victim)->values.health() < initial && w->stats().stone_contacts == 1,
                "rolling impact deals physical damage and a slower tap preserves the last health point");
        const auto &struck = w->projectiles().front().stone->struck;
        require(std::find(struck.begin(), struck.end(), victim) != struck.end(),
                "the damage path evaluated both the fresh and wounded contacts");
        for (int tick = 0; tick < 280 && !w->projectiles().empty() &&
             w->projectiles().front().stone->still < .2; ++tick)
            w->step();
        require(!w->projectiles().empty() && w->projectiles().front().stone->still >= .2,
                "stone remains visible after the rolling physics reaches rest");
        const auto rest = w->projectiles().front().position;
        for (int tick = 0; tick < 30; ++tick)
            w->step();
        require(!w->projectiles().empty() && h.dist(rest, w->projectiles().front().position) < .01,
                "resting boulder stays settled for at least one second");
        for (int tick = 0; tick < 420 && !w->projectiles().empty(); ++tick)
            w->step();
        require(w->projectiles().empty(), "resting boulder expires within its bounded lifetime");
    }
}

void spell_choices(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    const auto &bolt = c.attacks.at("core:arcane_spell");
    const auto minimum_ticks = charge_windup_ticks(bolt) + 1;
    {
        auto w = quiet(c, t);
        const auto focus = body(*w, "core:arcanist", 0, p);
        require(w->set_actor_value(focus, Value::ManaRegen, 0), "mana fixture isolates the starting pool");
        prime(*w, focus);
        const auto recovery = c.attacks.at("core:arcane_spell").cooldown;
        const auto recovery_ticks = static_cast<int>(std::ceil(recovery / limits::step)) + 1;
        w->player_intent(look(0, 0, true));
        w->step();
        w->player_intent(look());
        w->step();
        require(w->stats().shots == 0 && w->inspect(focus)->values.mana() == 162.,
                "a released tap shorter than the minimum cancels without cost");
        for (int i = 0; i < 10; ++i) {
            w->player_intent(look(0, 0, true));
            for (int tick = 0; tick < minimum_ticks; ++tick)
                w->step();
            w->player_intent(look());
            w->step();
            for (int tick = 0; tick < recovery_ticks; ++tick)
                w->step();
        }
        require(w->stats().shots == 9 && std::abs(w->inspect(focus)->values.mana()) < 1e-8,
                "an Arcanist can fire nine minimum-hold bolts from a full pool before regeneration");
    }
    for (bool charged : {false, true}) {
        auto w = quiet(c, t);
        const auto focus = body(*w, "core:arcanist", 0, p);
        prime(*w, focus);
        w->player_intent(look(0, .08, true));
        for (int tick = 0; tick < (charged ? 35 : minimum_ticks); ++tick)
            w->step();
        const auto full_mana = c.units.at("core:arcanist").mana;
        require(!w->stats().shots && w->inspect(focus)->values.mana() == full_mana,
                "holding a spell never fires or debits mana before release");
        w->player_intent(look(0, .08));
        w->step();
        const auto &atk = c.attacks.at("core:arcane_spell");
        require(w->projectiles().size() == 1 && w->stats().charged_shots == static_cast<unsigned>(charged) &&
                    std::abs(w->projectiles().front().charge_fraction - (charged ? 1. : 0.)) < 1e-8 &&
                    std::abs(w->projectiles().front().damage - atk.damage * (charged ? 1 + magic_charge_damage : 1.)) < 1e-8 &&
                    std::abs(w->inspect(focus)->values.mana() - (full_mana - atk.mana_cost *
                             (charged ? 1 + magic_charge_cost : 1.))) < 1e-8,
                "the released spell scales force and debits exactly the affordable charge cost");
        const auto &caster = *w->inspect(focus);
        const auto mount = staff_cast_pose(h, caster.position, caster.weapon.yaw, caster.weapon.pitch, false);
        require(h.dist(w->projectiles().front().launch, mount.tip) < 1e-6 &&
                    h.dist(mount.tip, h.offset(caster.position, 0, 1.45, 0)) > .4,
                "both quick and charged bolts originate at the native staff crystal");
    }
    {
        auto w = quiet(c, t);
        const auto focus = body(*w, "core:arcanist", 0, p);
        prime(*w, focus);
        require(w->set_actor_value(focus, Value::ManaCurrent, 65.), "stage a depleted charge pool");
        w->player_intent(look(0, 0, true));
        w->step();
        const double before = w->inspect(focus)->values.mana();
        for (unsigned i = 0; i < 40; ++i)
            w->step();
        require(w->inspect(focus)->weapon.phase == WeaponPhase::Charge &&
                    w->inspect(focus)->values.mana() == before && w->stats().shots == 0,
                "holding a cast suspends all mana regeneration up to and past full charge");
        w->player_intent({.cancelled = true});
        w->step();
        require(w->inspect(focus)->values.mana() > before && w->stats().shots == 0,
                "cancelling the hold resumes recovery without spending mana");
        require(1 + magic_charge_damage > 1 + magic_charge_cost, "full charge improves damage per mana");
    }
    {
        auto pulse_catalog = c;
        pulse_catalog.units.at("core:arcanist").capabilities &= ~static_cast<unsigned>(Capability::Rune);
        auto w = quiet(pulse_catalog, t);
        const auto focus = body(*w, "core:arcanist", 0, p);
        const auto attacker = body(*w, "core:swordsman", 1, t.surface(h.offset(p, 0, 0, 2)));
        const auto remote = body(*w, "core:swordsman", 1, t.surface(h.offset(p, 0, 0, 5)));
        w->set_relation(0, 1, -1, true);
        prime(*w, focus);
        require(w->use_primary(attacker, focus), "enemy begins an ordinary sword attack");
        auto pulse = look();
        pulse.secondary = true;
        w->player_intent(pulse);
        w->step();
        require(w->stats().pulses == 1 && w->inspect(attacker)->weapon.phase == WeaponPhase::Idle &&
                    w->inspect(attacker)->stagger_until > w->time() && w->inspect(remote)->stagger_until == 0 &&
                    std::abs(w->inspect(focus)->values.mana() - (c.units.at("core:arcanist").mana - 21.6)) < 1e-8,
                "pulse interrupts a nearby hostile and spends one mana debit");
        for (int tick = 0; tick < 18; ++tick)
            w->step();
        require(w->stats().pulses == 1, "holding secondary cannot repeatedly pulse");
    }
    {
        auto w = quiet(c, t);
        const auto staff = body(*w, "core:cleric", 0, p);
        const auto ally = body(*w, "core:swordsman", 0, t.surface(h.offset(p, 0, 0, 6)));
        w->set_relation(1, 0, -1);
        prime(*w, staff);
        w->damage_actor(ally, 20);
        w->step();
        require(w->mend_aim() == ally && w->ward_aim() == ally && w->weapon_aim().contact == AimContact::Ally,
                "staff preview selects exactly the visible ally eligible for each cast");
        auto ward = look();
        ward.secondary = true;
        w->player_intent(ward);
        w->step();
        require(w->stats().wards == 1 && w->inspect(ally)->ward_until > w->time() && !w->ward_aim(),
                "ward gives that ally finite protection with a separate cooldown");
        const double before = w->inspect(ally)->values.health();
        require(w->damage_actor(ally, 20, 1) && w->inspect(ally)->values.health() == before &&
                    w->inspect(ally)->ward_health < 10,
                "hostile damage is absorbed by the live ward");
        trigger(*w);
        require(w->stats().heals == 1 && w->inspect(ally)->values.health() > before,
                "Mend still admits its own cast after warding");
        for (int tick = 0; tick <= static_cast<int>(ward_time / limits::step); ++tick)
            w->step();
        require(w->damage_actor(ally, 6, 1) && w->inspect(ally)->values.health() < 115,
                "expired ward no longer absorbs a later hit");
    }
}

void magic_projectile_outcomes(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto center = t.surface(h3::origin());
    for (bool expires : {false, true}) {
        auto w = std::make_unique<World>(c, t, false, 1, std::span<const PropPlacement>{}, false);
        w->ai = false;
        w->reinforce_rate = 0;
        const auto caster = body(*w, "core:arcanist", 0, center);
        const auto target = body(*w, "core:swordsman", 1, t.surface(h.offset(center, 0, 0, 30)));
        require(w->set_relation(0, 1, -1), "spell outcome fixture has a hostile beyond arcane reach");
        const double pitch = expires ? .10 : -.48;
        prime(*w, caster, 0, pitch);
        trigger(*w, 0, pitch, target);
        for (int tick = 0; tick < 90; ++tick)
            w->step();
        const auto &stats = w->stats();
        require(stats.shots == 1 && stats.hits == 0 && w->projectiles().empty() &&
                    stats.projectile_magic_missed == static_cast<unsigned>(!expires) &&
                    stats.projectile_magic_expired == static_cast<unsigned>(expires),
                "an arcane bolt settles once as ground impact or range expiry");
    }
}

void rune_proximity(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    auto w = quiet(c, t);
    const auto caster = body(*w, "core:arcanist", 0, p);
    require(w->set_actor_value(caster, Value::ManaRegen, 0), "rune fixture uses a fixed mana pool");
    const auto mana = [&] { return w->inspect(caster)->values.mana(); };
    const auto ground = [&](double x, double z) { return t.surface(h.offset(p, x, 0, z)); };
    const auto input_at = [&](h3::Vec point, bool secondary) {
        const auto [yaw, pitch] = aim(*w, caster, point, character_eye_height);
        auto intent = look(yaw, pitch);
        intent.secondary = secondary;
        w->player_intent(intent);
        w->step();
    };
    const auto first = ground(0, 5);
    prime(*w, caster);
    input_at(first, false);
    require(!w->rune_aim(), "holding no secondary input leaves the crosshair clear");
    const auto before = mana();
    input_at(first, true);
    require(w->rune_aim() && w->rune_aim()->footing && h.dist(w->rune_aim()->footing->position, first) < .015 &&
                w->runes().empty() && mana() == before,
            "holding secondary previews the native location without spending mana");
    const auto second = ground(4.5, 3.5);
    input_at(second, true);
    require(w->rune_aim()->footing && h.dist(w->rune_aim()->footing->position, second) < .015,
            "the held placement follows aim across the ground");
    input_at(first, false);
    require(w->runes().size() == 1 && w->stats().runes_placed == 1 && mana() == before - rune_mana &&
                w->runes().front().arms_at > w->time() && heard(*w, "core:rune_cast") && !w->rune_aim(),
            "release places one unarmed rune and clears the preview");
    input_at(first, true);
    for (int tick = 0; tick < 110; ++tick)
        w->step();
    require(w->stats().runes_placed == 1 && w->runes().size() == 1 && mana() == before - rune_mana,
            "holding secondary through recovery does not replace the live rune");
    auto sky = look(0, 1.1);
    sky.secondary = true;
    w->player_intent(sky);
    w->step();
    sky.secondary = false;
    w->player_intent(sky);
    w->step();
    require(w->runes().size() == 1 && h.dist(w->runes().front().site.position, first) < .015 &&
                mana() == before - rune_mana,
            "a miss into the sky leaves the existing rune and mana intact");

    input_at(second, true);
    w->player_intent({.cancelled = true});
    w->step();
    require(!w->rune_aim() && w->stats().runes_placed == 1,
            "input capture drops placement without releasing a spell");
    input_at(second, true);
    input_at(second, false);
    require(w->stats().runes_placed == 2 && w->runes().size() == 1 && mana() == before - 2 * rune_mana &&
                h.dist(w->runes().front().site.position, second) < .015,
            "the next valid placement replaces only the caster's rune");
    const auto placed = w->time();
    const auto site = w->runes().front().site.position;
    w->release();
    require(w->set_relation(0, 1, 1), "rune proximity fixture makes its walker an ally");
    const auto walker = body(*w, "core:swordsman", 1, t.surface(h.offset(site, 0, 0, 3.1)));
    w->set_ai(caster, false);
    w->ai = true;
    require(w->move_to(walker, site), "rune proximity fixture requests real surface movement");
    for (int tick = 0; tick < 50 && h.dist(w->inspect(walker)->position, site) > .14; ++tick)
        w->step();
    w->ai = false;
    while (w->time() < placed + 61)
        w->step();
    require(w->runes().size() == 1 && w->stats().runes_triggered == 0 &&
                h.dist(w->inspect(walker)->position, site) < .16,
            "an ally can cross the rune and it remains armed after one minute");
    require(w->set_relation(0, 1, 0), "rune proximity fixture changes the walker to neutral");
    w->step();
    require(w->runes().size() == 1 && w->jump(walker), "neutral feet do not detonate an armed rune");
    for (int tick = 0; tick < 6; ++tick)
        w->step();
    const auto health = w->inspect(walker)->values.health();
    require(w->inspect(walker)->airborne && w->set_relation(0, 1, -1), "hostility changes during a real jump");
    w->step();
    require(w->runes().size() == 1 && w->inspect(walker)->values.health() == health,
            "a hostile directly above the rune does not trigger from the air");
    const auto at_distance = [&](double metres, double angle) {
        return t.surface(h.offset(h.ground(site), 0, 0, metres, angle));
    };
    const auto affected = body(*w, "core:swordsman", 1, at_distance(rune_blast_radius - .15, 0.));
    const auto outside = body(*w, "core:swordsman", 1, at_distance(rune_blast_radius + .15, 1.57));
    const auto affected_health = w->inspect(affected)->values.health();
    const auto outside_health = w->inspect(outside)->values.health();
    require(w->teleport(walker, at_distance(rune_trigger_radius + .12, 3.14)),
            "the hostile can be placed just outside the inner ring");
    w->step();
    require(w->runes().size() == 1 && w->stats().runes_triggered == 0,
            "grounded hostiles outside the inner ring do not trigger the rune");
    require(w->teleport(walker, at_distance(rune_trigger_radius - .12, 3.14)) && w->jump(walker),
            "the hostile can start a new jump just inside the inner ring");
    for (int tick = 0; tick < 50 && !w->runes().empty(); ++tick)
        w->step();
    require(w->runes().empty() && w->stats().runes_triggered == 1 && w->inspect(walker)->values.health() < health &&
                heard(*w, "core:rune_burst"),
            "a hostile landing on the live footprint detonates once and takes native damage");
    require(w->inspect(affected)->values.health() < affected_health && w->inspect(outside)->values.health() == outside_health,
            "the blast damages a hostile just inside the outer ring and leaves one just outside unharmed");

    w->set_relation(0, 1, 0);
    prime(*w, caster);
    input_at(first, true);
    input_at(first, false);
    require(w->runes().size() == 1, "expiry fixture places a rune away from the hostile");
    const double expires = w->runes().front().expires_at;
    require(std::abs(expires - w->time() - rune_lifetime) < 1e-9 && w->kill(caster),
            "rune owns its lifetime independently of the caster");
    while (w->time() + limits::step * 1.5 < expires)
        w->step();
    require(w->runes().size() == 1, "an undisturbed rune lasts to the end of its lifetime");
    for (int tick = 0; tick < 3; ++tick)
        w->step();
    require(w->runes().empty() && w->stats().runes_triggered == 1, "expiry removes the rune without a detonation");

    auto ai_world = quiet(c, t);
    const auto ai_caster = body(*ai_world, "core:arcanist", 0, p);
    const auto enemy = body(*ai_world, "core:swordsman", 1, ground(0, 7));
    require(ai_world->set_actor_value(ai_caster, Value::MoveSpeed, 0) &&
                ai_world->set_actor_value(enemy, Value::MoveSpeed, 0), "AI rune fixture holds both endpoints");
    ai_world->set_relation(0, 1, -1);
    ai_world->ai = true;
    for (int tick = 0; tick < 70 && ai_world->runes().empty(); ++tick)
        ai_world->step();
    require(ai_world->runes().size() == 1 && ai_world->runes().front().caster == ai_caster.ref &&
                h.dist(ai_world->runes().front().site.position, ground(0, 7)) > rune_trigger_radius,
            "the autonomous caster places a validated rune ahead of a melee foe at range");
}

void reticle_and_lead(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto p = t.surface(h3::origin());
    {
        auto w = quiet(c, t);
        const auto bow = body(*w, "core:archer", 0, p);
        const auto target = body(*w, "core:archer", 1, t.surface(h.offset(p, .74, 0, 12)));
        w->set_relation(0, 1, -1);
        prime(*w, bow);
        require(w->weapon_aim().contact == AimContact::None && !w->weapon_aim().lead,
                "unassisted reticle stays neutral beside a visible hostile");
        auto pad = look();
        pad.controller_aim = true;
        w->player_intent(pad);
        w->step();
        require(w->weapon_aim().contact == AimContact::Hostile && w->weapon_aim().target == target &&
                    w->weapon_aim().lead.has_value(),
                "controller acquires a reachable near miss and publishes a lead mark");
        pad.facing_yaw = -.25;
        w->player_intent(pad);
        w->step();
        require(w->weapon_aim().contact == AimContact::None && !w->weapon_aim().lead,
                "controller cannot pull a shot from outside the small aim cone");
        w->player_intent(look(.061, .025));
        w->step();
        require(w->weapon_aim().contact == AimContact::Hostile && !w->weapon_aim().lead && w->weapon_aim().point,
                "unassisted direct line lights the reticle");
        w->set_relation(0, 1, 0);
        w->step();
        require(w->weapon_aim().contact == AimContact::None, "outgoing neutral relation clears hostile aim");
        pad.cancelled = true;
        w->player_intent(pad);
        require(w->weapon_aim().contact == AimContact::None && !w->weapon_aim().lead,
                "input capture immediately clears native aim feedback");
    }
    for (const char *role : {"core:archer", "core:arcanist"})
        for (bool assisted : {false, true}) {
            auto w = quiet(c, t);
            const auto source = body(*w, role, 0, p);
            const auto target = body(*w, "core:archer", 1, t.surface(h.offset(p, 0, 0, 16)));
            w->set_relation(0, 1, -1);
            w->set_relation(1, 0, 0);
            require(w->set_actor_value(target, Value::MoveSpeed, 2.05), "lead fixture sets native target speed");
            prime(*w, source);
            auto intent = look(0, 0, true);
            intent.controller_aim = assisted;
            w->player_intent(intent);
            w->step();
            const auto &attack = c.attacks.at(c.units.at(role).attack);
            const int windup = attack.magical ? charge_windup_ticks(attack) : 20;
            for (int i = 0; i < windup; ++i)
                w->step();
            // Keep this player-assist fixture's crossing route independent
            // of bot spells, knockbacks and defensive policy choices.
            w->ai = false;
            require(w->move_to(target, t.surface(h.offset(p, 7, 0, 16))), "lead fixture admits a native crossing route");
            intent.east = -.16;
            for (int i = 0; i < 2; ++i) {
                w->player_intent(intent);
                w->step();
            }
            const auto point = h.offset(w->inspect(target)->position, 0, 1.15, 0);
            const auto [yaw, pitch] = aim(*w, source, point);
            intent.facing_yaw = yaw;
            intent.facing_pitch = pitch + (std::string_view(role) == "core:archer" ? .054 : 0.);
            w->player_intent(intent);
            w->step();
            const auto &preview = w->weapon_aim();
            require(h.norm(w->inspect(target)->velocity_tangent) > 1.9 &&
                        h.norm(w->inspect(source)->velocity_tangent) > .25,
                    "lead fixture measures crossing target and moving launcher velocities");
            if (assisted)
                require(preview.target == target && preview.lead &&
                            h.fermi(*preview.lead)[0] > h.fermi(w->inspect(target)->position)[0] + .55,
                        "controller leads the native moving body during preparation");
            intent.primary = false;
            w->player_intent(intent);
            w->step();
            require(w->stats().shots == 1, "normal release fires exactly once with or without assist");
            for (int i = 0; i < 30; ++i)
                w->step();
            require(w->stats().hits == static_cast<unsigned>(assisted),
                    "same look and movement hit a crossing target only with controller correction");
        }
    {
        auto w = quiet(c, t);
        const auto siege = body(*w, "core:catapult", 0, p);
        const auto target = body(*w, "core:archer", 1, t.surface(h.offset(p, .85, 0, 16)));
        w->set_relation(0, 1, -1);
        prime(*w, siege);
        auto load = look(0, .24, true);
        load.controller_aim = true;
        w->player_intent(load);
        for (int tick = 0; tick < 20; ++tick)
            w->step();
        require(w->siege_aim() && !w->siege_aim()->too_close && w->siege_aim()->obstacle == target &&
                    w->weapon_aim().lead && w->weapon_aim().contact == AimContact::Hostile,
                "controller siege correction previews a legal arcing impact on the selected target");
        load.primary = false;
        w->player_intent(load);
        w->step();
        require(w->stats().shots == 1, "controller siege release uses normal minimum-range admission");
    }
}

void lodged_arrows(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto center = t.surface(h3::origin());
    const RigFrame rig{h, center, h.frame(center)};
    const auto shoulder = rig.at(-.43, 1.53, -.02);
    const auto forward = segment_pose(rig, shoulder, rig.at(-.43, 1.05, .06));
    const auto back = segment_pose(rig, shoulder, rig.at(-.43, 1.05, -.10));
    require(forward && back && h.dot(forward->frame.up, back->frame.up) > .94,
            "arm roll stays continuous across the vertical part of its stride");
    for (auto part : {ArrowPart::LegOne, ArrowPart::RightArm}) {
        auto w = quiet(c, t);
        const auto target = body(*w, "core:archer", 1, center);
        const bool leg = part == ArrowPart::LegOne;
        const auto bow = body(*w, "core:archer", 0, t.surface(h.offset(center, leg ? -.238 : -.51, 0, -5.5)));
        w->set_relation(0, 1, -1);
        prime(*w, target);
        prime(*w, bow);
        const auto [yaw, pitch] = aim(*w, bow, h.offset(center, leg ? -.238 : -.51, leg ? .48 : 1.36, 0));
        trigger(*w, yaw, pitch);
        for (int i = 0; i < 30 && w->remnants().empty(); ++i)
            w->step();
        require(w->stats().hits == 1 && w->remnants().size() == 1 && w->remnants().front().attachment &&
                    w->remnants().front().attachment->owner == target && w->remnants().front().attachment->part == part,
                leg ? "native arrow strikes and anchors to a leg" : "native arrow strikes and anchors to a rigged arm");
        const auto first = w->remnants().front();
        require(w->possess(target), "limb fixture takes control of the struck body");
        auto motion = look(.6, 0, !leg);
        motion.east = .8;
        w->player_intent(motion);
        for (int i = 0; i < 10; ++i)
            w->step();
        const auto &moving = w->remnants().front();
        require(moving.attachment && moving.attachment->tip == first.attachment->tip &&
                    moving.attachment->tail == first.attachment->tail &&
                    h.dist(first.position, moving.position) > .25 &&
                    h.dot(h.transport(first.position, moving.position, first.direction), moving.direction) < .99,
                "lodged shaft keeps its local attachment while the limb moves and turns");
        require(w->kill(target) && w->remnants().front().attachment->part == ArrowPart::Corpse,
                "attachment transfers through native death to the falling corpse");
        const auto &anchor = w->remnants().front().attachment->living_anchor;
        require(anchor && anchor->part == part && anchor->tip == first.attachment->tip &&
                    anchor->tail == first.attachment->tail,
                "the corpse retains the original limb anchor for its pose blend");
        const auto at_death = w->remnants().front().position;
        for (int i = 0; i < 15; ++i)
            w->step();
        require(h.dist(at_death, w->remnants().front().position) > .12,
                "arrow moves with the falling corpse");
    }
}

void ballistic_arrow(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    auto w = quiet(c, t);
    const auto bow = body(*w, "core:archer", 0, t.surface(h3::origin()));
    prime(*w, bow);
    trigger(*w, 0, .32);
    require(w->projectiles().size() == 1, "upward bow release starts a real flight");
    const auto shot = w->projectiles().front();
    const auto pose = projectile_pose(h, shot, .5);
    const auto ahead = projectile_pose(h, shot, .52);
    require(h.dot(pose.direction, h.unit(h.log(pose.position, ahead.position))) > .9999999 &&
                std::abs(h.dot(pose.position, pose.direction)) < 1e-10,
            "observed arrow points along the physical flight tangent");
    double distance = 0;
    bool descended = false;
    for (int i = 0; i < 180 && !w->projectiles().empty(); ++i) {
        const auto &current = w->projectiles().front();
        distance = h.dist(h.ground(shot.launch), h.ground(current.position));
        const auto shaft = projectile_pose(h, current, 1);
        descended |= h.dot(shaft.direction, h.up(shaft.position)) < -.01;
        w->step();
    }
    require(distance > c.attacks.at("core:arrow").range * 1.6 && descended,
            "a lofted arrow stays in live flight beyond its old cutoff and passes its apex");
    require(w->remnants().size() == 1 && !w->remnants().front().fall_speed &&
                (w->remnants().front().attachment || t.solid_at(w->remnants().front().position, .045)),
            "the lofted arrow stops at swept terrain or structure contact");
}

void ai_arrow_awareness(const Catalog &c, const Terrain &t) {
    const auto &h = t.space();
    const auto center = t.surface(h3::origin());
    for (bool facing : {false, true}) {
        auto w = quiet(c, t);
        const auto shooter = body(*w, "core:archer", 0, t.surface(h.offset(center, 0, 0, -9.4)));
        const auto defender = body(*w, "core:swordsman", 1, center);
        w->set_relation(0, 1, -1, true);
        require(w->set_actor_value(defender, Value::MoveSpeed, 0), "guard witness holds its original facing");
        prime(*w, defender, facing ? std::numbers::pi : 0);
        prime(*w, shooter);
        trigger(*w);
        require(w->projectiles().size() == 1, "guard witness launches a real player arrow");
        w->ai = true;
        double raised = 0;
        double yaw = w->inspect(defender)->yaw;
        for (int i = 0; i < 12 && !w->projectiles().empty(); ++i) {
            w->step();
            raised = std::max(raised, w->inspect(defender)->guard_raise);
            const double next = w->inspect(defender)->yaw;
            require(std::abs(std::remainder(next - yaw, 2 * std::numbers::pi)) <= actor_turn_speed * limits::step + 1e-8,
                    "a defensive reaction must respect the native turn rate");
            yaw = next;
        }
        require(facing ? raised > .5 && w->stats().shield_blocks == 1
                       : raised == 0 && w->stats().hits == 1,
                "a visible frontal arrow can be blocked and an unseen rear arrow hits");
    }
}

} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto c = load_catalog(root / "assets", root / "user");
        auto recipe = c.maps[0];
        recipe.relief = 0;
        recipe.rolling_hills = false;
        Terrain t(recipe, 8147);
        empty_and_forward(c, t);
        rear_and_targeted(c, t);
        draw_and_block(c, t);
        shield_stamina_and_facing(c, t);
        walls(c, t);
        elevated_pitch(c, t);
        resources_and_validation(c, t);
        opaque_targets(c, t);
        stacked_targets(c);
        melee_exchanges(c, t);
        centered_melee(c, t);
        ranged_choices(c, t);
        rolling_stone(c, t);
        spell_choices(c, t);
        magic_projectile_outcomes(c, t);
        rune_proximity(c, t);
        reticle_and_lead(c, t);
        lodged_arrows(c, t);
        ballistic_arrow(c, t);
        ai_arrow_awareness(c, t);
        std::cout << "PASS weapon input (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL weapon input: " << e.what() << '\n';
        return 1;
    }
}
