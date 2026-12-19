#include "sim/world.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace curved;
namespace {
void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
PlayerIntent intent(double yaw, bool primary = false, bool secondary = false) {
    PlayerIntent out;
    out.facing = true;
    out.facing_yaw = yaw;
    out.primary = primary;
    out.secondary = secondary;
    return out;
}
struct Arena {
    const Terrain &terrain;
    std::unique_ptr<World> storage;
    World &world;

    Arena(const Catalog &catalog, const Terrain &ground)
        : terrain(ground), storage(std::make_unique<World>(catalog, ground, false)), world(*storage) {
        world.ai = false;
        world.reinforce_rate = 0;
    }
    h3::Vec at(double x, double z) const { return terrain.surface(terrain.space().from_fermi(x, z)); }
    Handle spawn(const char *role, int faction, double x, double z) {
        const auto point = at(x, z);
        const auto handle = world.spawn(role, faction, point);
        require(handle && world.teleport(handle, point), "class fixture stages a supported live body");
        return handle;
    }
    const Actor &actor(Handle handle) const { return *world.inspect(handle); }
    void steps(int ticks, PlayerIntent look = {}) {
        world.player_intent(look);
        for (int tick = 0; tick < ticks; ++tick)
            world.step();
    }
};

void arcanist_regeneration(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    const auto mage = arena.spawn("core:arcanist", 0, 0, 0);
    require(arena.world.set_actor_value(mage, Value::ManaCurrent, 30), "the Arcanist starts below full mana");
    arena.steps(30);
    require(std::abs(arena.actor(mage).values.mana() - 36.5) < 1e-7, "the Arcanist restores 6.5 mana in one second");
}

void combat_state_lifecycle(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto patient = arena.spawn("core:swordsman", 0, 0, 3);
    const auto healer = arena.spawn("core:cleric", 0, 0, 0);
    const auto state = [&](Handle actor) -> const CombatState & { return arena.actor(actor).combat_state; };
    const auto active = [&](Handle actor) { return state(actor).active(world.stats().ticks); };
    require(world.set_relation(0, 1, -1, true) && !active(patient) && !active(healer) &&
                state(patient).idle_seconds(world.stats().ticks) == 0.,
            "new actors start outside combat");
    require(!world.damage_actor(patient, 5, 0) && world.damage_actor(patient, 0, 1) &&
                world.damage_actor(patient, 30) && !active(patient) && !active(healer),
            "invalid, zero and environmental damage leave the flag clear");
    require(world.damage_actor(patient, 30, 1) && active(patient) && !active(healer) &&
                state(patient).seconds(world.stats().ticks) == 0.,
            "validated faction damage flags its recipient at tick zero even without an attributed attacker");
    arena.steps(90);
    require(state(healer).idle_seconds(world.stats().ticks) == 3. &&
                state(patient).idle_seconds(world.stats().ticks) == 0.,
            "the idle clock runs only outside combat");
    require(world.use_primary(healer, patient) && active(healer) && state(healer).until == state(patient).until &&
                state(healer).seconds(world.stats().ticks) == 0. && state(patient).seconds(world.stats().ticks) == 3.,
            "healing a combatant inherits the original timeout and starts the healer's own duration");
    require(world.damage_actor(patient, 5, 1) && state(patient).since == 0 && state(patient).until > state(healer).until,
            "a new hostile event refreshes only its participants without resetting continuous duration");
    arena.steps(limits::combat_grace_ticks - 91);
    require(active(patient) && active(healer), "a character stays in combat through the grace period");
    arena.steps(1);
    require(active(patient) && !active(healer) && state(healer).idle_seconds(world.stats().ticks) == 0.,
            "a support-only deadline expires into a fresh idle interval");
    arena.steps(90);
    require(!active(patient) && state(patient).seconds(world.stats().ticks) == 0. &&
                state(patient).idle_seconds(world.stats().ticks) == 0. && state(healer).idle_seconds(world.stats().ticks) == 3.,
            "the idle clock measures from combat expiry for each actor");
    require(world.use_primary(healer, patient) && !active(patient) && !active(healer),
            "a successful heal outside combat leaves both flags clear");
    require(world.damage_actor(patient, 3, 1) && active(patient) && state(patient).since == world.stats().ticks,
            "a later hostile event starts a new combat interval");
    require(world.kill(patient) && !world.inspect(patient), "death removes the old combatant's identity");
    const auto replacement = arena.spawn("core:swordsman", 0, 0, 3);
    require(!active(replacement) && state(replacement).idle_seconds(world.stats().ticks) == 0.,
            "a replacement body starts with a fresh idle clock");
    arena.steps(30);
    require(state(replacement).idle_seconds(world.stats().ticks) == 1.,
            "a replacement's idle clock measures from its spawn");

    const auto archer = arena.spawn("core:archer", 0, 0, -4);
    require(world.possess(archer) && world.damage_actor(archer, 1, 1), "Camouflage fixture starts with hostile damage");
    arena.steps(100);
    require(active(archer) && !world.use_ability(archer, AbilitySlot::BothBumpers),
            "Camouflage must respect the same in-combat flag after its quiet period");
    arena.steps(limits::combat_grace_ticks - 100);
    require(!active(archer) && world.use_ability(archer, AbilitySlot::BothBumpers),
            "Camouflage is available once both the quiet period and combat flag have cleared");
}

void class_resources(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto fighter = arena.spawn("core:swordsman", 0, 0, 0);
    const auto archer = arena.spawn("core:archer", 1, 0, 1.86);
    const auto rogue = arena.spawn("core:infiltrator", 0, 4, 0);
    const auto amount = [&](Handle actor, Value value) { return arena.actor(actor).values.effective(value); };
    require(amount(fighter, Value::RageCurrent) == 0 && amount(fighter, Value::MaxRage) == 100 &&
                amount(archer, Value::FocusCurrent) == 100 && amount(rogue, Value::EnergyCurrent) == 100,
            "the three classes enter with their authored resource and starting amount");
    require(world.damage_value(archer, Value::FocusCurrent, 85) &&
                world.damage_value(rogue, Value::EnergyCurrent, 85) &&
                world.possess(fighter) && world.set_relation(0, 1, -1, true),
            "stage passive recovery and a possessed swordsman");
    arena.steps(30, intent(0));
    require(std::abs(amount(archer, Value::FocusCurrent) - 20.) < 1e-7 &&
                std::abs(amount(rogue, Value::EnergyCurrent) - 25.) < 1e-7 &&
                amount(fighter, Value::RageCurrent) == 0,
            "positive regeneration refills Focus and Energy while negative Rage clamps at zero");
    arena.steps(1, intent(0, true));
    for (int tick = 0; tick < 24 && amount(fighter, Value::RageCurrent) == 0; ++tick)
        arena.steps(1, intent(0));
    require(world.stats().blade_contacts == 1 && amount(fighter, Value::RageCurrent) == 10.,
            "one damaging primary hit grants one authored Rage award");
    require(arena.actor(fighter).combat_state.active(world.stats().ticks) &&
                arena.actor(archer).combat_state.active(world.stats().ticks),
            "a native body strike flags attacker and defender without a model");
    arena.steps(30, intent(0));
    require(std::abs(amount(fighter, Value::RageCurrent) - 8.) < 1e-7,
            "Rage decays at two points per simulation second");
    require(world.set_actor_value(fighter, Value::RageRegen, 2.), "a Rage rate is a normal signed actor value");
    arena.steps(30, intent(0));
    require(std::abs(amount(fighter, Value::RageCurrent) - 10.) < 1e-7 &&
                world.restore_value(fighter, Value::RageCurrent, 500.) && amount(fighter, Value::RageCurrent) == 100.,
            "changing the sign reverses recovery and restoration clamps to capacity");
}

void fighter_and_archer_kits(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &w = arena.world;
    const auto sword = arena.spawn("core:swordsman", 0, 0, 0);
    const auto enemy = arena.spawn("core:swordsman", 1, 0, 1.95);
    const auto ally = arena.spawn("core:archer", 0, 4, 2);
    require(w.set_relation(0, 1, -1, true), "opponents for the fighter kit");
    arena.steps(30);
    require(w.set_actor_value(sword, Value::RageCurrent, 55) && w.use_primary(enemy, sword),
            "shield bash fixture has a hostile swing in progress");
    require(w.use_ability(sword, AbilitySlot::RightBumper, enemy) &&
                arena.actor(enemy).action_disabled(w.time()) &&
                arena.actor(sword).values.effective(Value::RageCurrent) == 35,
            "Shield Bash interrupts a wind-up and pays Rage exactly once");
    require(!w.use_ability(sword, AbilitySlot::RightBumper, enemy) &&
                w.damage_value(ally, Value::StaminaCurrent, 45) &&
                w.use_ability(sword, AbilitySlot::BothBumpers) && arena.actor(ally).values.stamina() == 80,
            "Rallying Cry restores Stamina and a rejected bash spends nothing");
    const auto before = arena.actor(sword).position;
    require(w.use_ability(sword, AbilitySlot::LeftBumper, ally) &&
                terrain.space().dist(before, arena.actor(sword).position) > 1 &&
                arena.actor(sword).guard_raise >= .9,
            "Intervene travels to supported footing by an ally and raises the real shield");

    Arena field(catalog, terrain);
    auto &battle = field.world;
    const auto bow = field.spawn("core:archer", 0, 0, 0);
    const auto victim = field.spawn("core:cleric", 1, 0, 9);
    battle.enable_battleground_stealth();
    require(battle.set_relation(0, 1, -1, true) && battle.possess(bow), "stage a possessed Archer");
    field.steps(24, intent(0));
    auto cast = intent(0);
    cast.extra_ability_taps = 1U << static_cast<unsigned>(AbilitySlot::BothBumpers);
    field.steps(1, cast);
    require(field.actor(bow).camouflage_until > battle.time(),
            "Camouflage is a native stance on the bow class");
    auto walk = intent(0);
    walk.north = 1;
    field.steps(6, walk);
    require(field.actor(bow).sneaking && !battle.sees_actor(field.actor(victim), field.actor(bow)) &&
                field.actor(bow).values.velocity > 3.35,
            "Concealment preserves normal walk speed and observer-specific detection");
    require(battle.use_ability(bow, AbilitySlot::RightBumper) && field.actor(bow).primed_arrow &&
                battle.damage_actor(bow, 1, 1) && !field.actor(bow).sneaking &&
                !battle.use_ability(bow, AbilitySlot::BothBumpers),
            "The primed arrow can be prepared in concealment and damage reveals the archer");
    battle.release();
    field.steps(24);
    require(battle.use_primary(bow, victim), "concussive arrow uses the normal bow");
    field.steps(42);
    require(!field.actor(bow).primed_arrow &&
                field.actor(victim).values.effective(Value::MoveSpeed) < field.actor(victim).values.base(Value::MoveSpeed),
            "Concussive Shot slows on its next body contact");
    require(field.actor(bow).combat_state.until == field.actor(victim).combat_state.until &&
                field.actor(victim).combat_state.active(battle.stats().ticks) &&
                field.actor(victim).combat_state.since > field.actor(bow).combat_state.since,
            "a delayed projectile refreshes its live source and flags the victim on impact");
    require(battle.use_ability(bow, AbilitySlot::LeftBumper) && field.actor(bow).airborne &&
                terrain.space().norm(field.actor(bow).air_velocity) > 4.,
            "Disengage starts native backward flight");
}

void support_and_spell_kits(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &w = arena.world;
    const auto cleric = arena.spawn("core:cleric", 0, 0, 0);
    const auto patient = arena.spawn("core:swordsman", 0, 0, 3);
    const auto next = arena.spawn("core:archer", 0, 2.5, 3);
    require(w.set_relation(0, 1, -1, true) && w.damage_actor(patient, 30) &&
                w.use_ability(cleric, AbilitySlot::RightBumper, patient), "a wounded ally receives Renew");
    arena.steps(31);
    require(std::abs(arena.actor(patient).values.health() - 89) < 1e-7 &&
                w.use_ability(cleric, AbilitySlot::LeftBumper, patient) && w.damage_actor(patient, 18, 1) &&
                std::abs(arena.actor(patient).values.health() - 83) < 1e-7,
            "Renew ticks and Prayer of Mending responds to health damage");
    require(std::ranges::any_of(arena.actor(next).buffs, [](const auto &effect) {
                return effect.id == mending_effect && effect.stacks == 2;
            }), "Prayer of Mending transfers its remaining charges to the nearest ally");
    require(w.apply_healing_absorb(patient, {.data = {12., 0.}}) &&
                w.use_ability(cleric, AbilitySlot::BothBumpers, patient) && arena.actor(patient).debuffs.empty(),
            "Purify removes one native healing absorb");

    Arena field(catalog, terrain);
    auto &battle = field.world;
    const auto oath = field.spawn("core:oathkeeper", 0, 0, 0);
    const auto foe = field.spawn("core:cleric", 1, 0, 2.05);
    const auto ally = field.spawn("core:archer", 0, 2.7, 0);
    require(battle.set_relation(0, 1, -1, true) && battle.use_secondary(oath, foe),
            "Judgment primes an enemy for the hammer follow-up");
    field.steps(31);
    require(battle.use_primary(oath, foe), "the Oathkeeper can follow Judgment with a normal hammer swing");
    field.steps(40);
    require(battle.damage_actor(ally, 22) && battle.use_ability(oath, AbilitySlot::BothBumpers, ally) &&
                field.actor(ally).values.health() > 60,
            "A landed hammer hit on the judged enemy earns the Word of Glory heal");
    require(battle.use_ability(oath, AbilitySlot::LeftBumper, ally) && battle.damage_actor(ally, 20, 1) &&
                field.actor(oath).values.health() == 130,
            "Blessing of Sacrifice diverts a bounded share to the Oathkeeper");
    require(battle.set_actor_value(oath, Value::ManaCurrent, 60) &&
                battle.use_ability(oath, AbilitySlot::RightBumper), "Consecration accepts real footing");
    const double before = field.actor(foe).values.health();
    field.steps(19);
    require(field.actor(foe).values.health() < before, "Consecration damages a hostile on its support");

    Arena magic(catalog, terrain);
    const auto mage = magic.spawn("core:arcanist", 0, 0, 0);
    const auto pursuer = magic.spawn("core:archer", 1, 2.5, 0);
    require(magic.world.set_relation(0, 1, -1, true) && magic.world.use_ability(mage, AbilitySlot::RightBumper) &&
                magic.actor(pursuer).values.effective(Value::MoveSpeed) == 0 && !magic.world.jump(pursuer),
            "Frost Nova immobilizes a visible nearby enemy, including jump");
    const auto start = magic.actor(mage).position;
    require(magic.world.use_ability(mage, AbilitySlot::LeftBumper) &&
                terrain.space().dist(start, magic.actor(mage).position) > 4.9,
            "Blink traverses clear supported footing");
}

void sabotage_and_rune_kits(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &w = arena.world;
    const auto rogue = arena.spawn("core:infiltrator", 0, 0, 7.4);
    const auto sentry = w.spawn("core:archer", 1, arena.at(0, 9.2), 0.);
    require(sentry && w.set_relation(0, 1, -1, true), "the sentry faces away from the Infiltrator");
    w.enable_battleground_stealth();
    require(w.use_secondary(rogue) && w.use_ability(rogue, AbilitySlot::BothBumpers, sentry) &&
                arena.actor(rogue).sneaking && arena.actor(sentry).sap_until > w.time(),
            "Sap dazes an unaware sentry from concealment");
    require(arena.actor(rogue).combat_state.active(w.stats().ticks) && arena.actor(sentry).combat_state.active(w.stats().ticks),
            "a landed control effect flags both actors without health damage");
    require(w.damage_actor(sentry, 1, 0) && arena.actor(sentry).sap_until == 0 && w.break_concealment(rogue) &&
                w.teleport(rogue, arena.at(0, 4.3)), "a hit wakes the sentry before the flank approach");
    const auto before = arena.actor(rogue).position;
    require(w.use_ability(rogue, AbilitySlot::LeftBumper, sentry) &&
                terrain.space().dist(before, arena.actor(rogue).position) > 2,
            "Shadowstep reaches the enemy's flank over clear footing");
    require(w.use_ability(rogue, AbilitySlot::RightBumper), "Wound Poison primes a blade");
    arena.steps(20);
    require(w.use_primary(rogue, sentry), "the poisoned blade uses the ordinary attack");
    arena.steps(24);
    require(!arena.actor(rogue).primed_poison && std::ranges::any_of(arena.actor(sentry).debuffs, [](const auto &effect) {
                return effect.id == healing_absorb_effect && effect.data[0] == 14.;
            }), "Wound Poison applies one native healing absorb on a damaging hit");

    Arena magic(catalog, terrain);
    auto &battle = magic.world;
    const auto mage = magic.spawn("core:arcanist", 0, 0, 0);
    const auto foe = magic.spawn("core:archer", 1, 0, 6);
    require(battle.set_relation(0, 1, -1, true) && battle.use_secondary(mage, foe) && !battle.runes().empty(),
            "create the Arcanist's proximity rune by its normal secondary cast");
    const auto site = battle.runes().front().site.position;
    require(!battle.use_ability(mage, AbilitySlot::BothBumpers) &&
                battle.teleport(foe, magic.at(3.45, 6)) && battle.possess(mage),
            "unarmed runes cannot be manually detonated");
    const auto &h = terrain.space();
    const auto eye = h.offset(magic.actor(mage).position, 0, 1.55, 0);
    const auto ray = h.log(eye, h.offset(site, 0, .14, 0));
    const auto axes = h.frame(eye);
    auto look = intent(std::atan2(h.dot(ray, axes.east), h.dot(ray, axes.north)));
    look.facing_pitch = std::atan2(h.dot(ray, axes.up), std::hypot(h.dot(ray, axes.east), h.dot(ray, axes.north)));
    magic.steps(30, look);
    const double health = magic.actor(foe).values.health();
    require(battle.runes().size() == 1 && battle.use_ability(mage, AbilitySlot::BothBumpers) &&
                battle.runes().empty() && magic.actor(foe).values.health() < health,
            "an aimed remote burst consumes the armed rune and catches a target outside its trigger ring");
}

void health_regeneration(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto living = arena.spawn("core:swordsman", 0, 0, 0);
    const auto machine = arena.spawn("core:catapult", 0, 4, 0);
    require(!catalog.units.at("core:swordsman").mechanical && catalog.units.at("core:catapult").mechanical,
            "the Catapult's mechanical flag comes from its unit definition");
    require(world.possess(living) && world.damage_actor(living, 10) && world.damage_actor(machine, 50),
            "the possessed unit and the Catapult start wounded");
    arena.steps(120);
    require(world.damage_actor(living, 2), "taking more health damage restarts the regeneration delay");
    arena.steps(150);
    require(arena.actor(living).values.health() == 103 && arena.actor(machine).values.health() == 100,
            "regeneration waits five seconds from the last damage and excludes machines");
    arena.steps(30);
    require(std::abs(arena.actor(living).values.health() - 105.3) < 1e-7,
            "regeneration restores two percent of maximum health per second");
    arena.steps(150);
    require(arena.actor(living).values.health() == 115 && arena.actor(machine).values.health() == 100 &&
                world.stats().heals == 0,
            "passive recovery clamps at maximum and emits no healing spell");
}

void combat_effect_lifecycle(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto target = arena.spawn("core:swordsman", 0, 0, 0);
    const auto source = arena.spawn("core:arcanist", 1, 0, 5);
    const auto baseline = world.digest();
    const auto first = first_custom_effect;
    require(world.apply_combat_effect(target, true, {.id = first, .stacks = 3, .data = {12, -.75}, .source = source.ref}) &&
                world.digest() != baseline && !world.clear_combat_effect(target, first),
            "a permanent effect enters the digest and can only be cleared by its matching source");
    require(world.clear_combat_effect(target, first, source.ref) && world.digest() == baseline,
            "clearing the effect restores the original simulation digest");

    const auto expiry = world.stats().ticks + 2;
    constexpr unsigned effects_per_side = 25;
    for (unsigned i = 0; i < effects_per_side; ++i) {
        require(world.apply_combat_effect(target, true,
                    {.id = first + i, .expires = i == 0 || i == effects_per_side - 1 ? expiry : 0}) &&
                world.apply_combat_effect(target, false, {.id = first + i, .source = source.ref}),
                "actors can carry more effects than the combat model can see");
    }
    require(arena.actor(target).buffs.size() == effects_per_side && arena.actor(target).debuffs.size() == effects_per_side &&
                !world.apply_combat_effect(target, false, {.id = first}),
            "effect lists can grow and still enforce polarity consistency");
    require(world.apply_combat_effect(target, false, {.id = first, .stacks = 7, .data = {31, -9}, .source = source.ref}),
            "a matching source and ID can refresh an existing effect");
    const auto &refreshed = arena.actor(target).debuffs.front();
    require(refreshed.stacks == 7 && refreshed.data[0] == 31 && refreshed.data[1] == -9 && refreshed.expires == 0,
            "refresh preserves both numeric values and the requested stack count");

    arena.steps(2);
    require(arena.actor(target).buffs.size() == effects_per_side - 2 && arena.actor(target).buffs.front().id == first + 1 &&
                arena.actor(target).buffs.back().id == first + effects_per_side - 2 &&
                arena.actor(target).debuffs.front().active(world.stats().ticks),
            "temporary effects expire at the specified tick regardless of their position in the list");
    require(!world.apply_combat_effect(target, true, {.id = first, .expires = expiry}) &&
                !world.apply_combat_effect(target, true, {.id = first, .stacks = 0}) &&
                !world.apply_combat_effect(target, true, {.id = first, .data = {std::numeric_limits<double>::infinity()}}) &&
                !world.apply_combat_effect(target, true, {.id = first, .source = source.ref + (std::uint64_t{1} << 32)}) &&
                !world.apply_combat_effect(target, true, {.id = ward_effect}) &&
                world.apply_combat_effect(target, true, {.id = first}),
            "effects can be reapplied after expiry and reject reserved IDs, stale duration and invalid data");
    require(world.clear_combat_effect(target, first + effects_per_side - 1, source.ref) &&
                arena.actor(target).debuffs.size() == effects_per_side - 1,
            "removing a debuff works past the model's ten observations");
    require(world.kill(target) && !world.apply_combat_effect(target, true, {.id = first}),
            "effect application rejects a dead target reference");
}

void healing_absorption(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto cleric = arena.spawn("core:cleric", 0, 0, 0);
    const auto patient = arena.spawn("core:swordsman", 0, 0, 6);
    const auto source = arena.spawn("core:arcanist", 1, 4, 6);
    const auto machine = arena.spawn("core:catapult", 0, 6, 0);
    require(world.set_actor_value(cleric, Value::ManaRegen, 0) &&
                world.set_actor_value(patient, Value::HealthRegen, 0) && world.possess(cleric),
            "healing absorption fixture fixes regeneration and uses the Cleric aim path");
    const auto expires = world.stats().ticks + 175;
    for (unsigned i = 0; i < 12; ++i)
        require(world.apply_combat_effect(patient, false, {.id = first_custom_effect + i}),
                "could not stage existing harmful effects ahead of healing absorption");
    require(!world.apply_healing_absorb(machine, {.data = {5}}) &&
                !world.apply_healing_absorb(patient, {.id = first_custom_effect, .data = {5}}) &&
                !world.apply_healing_absorb(patient, {.data = {0}}) &&
                world.apply_healing_absorb(patient, {.data = {5}}) &&
                world.apply_healing_absorb(patient, {.expires = expires, .stacks = 2, .data = {25, 11}, .source = source.ref}),
            "healing absorption is a separate native debuff for actors eligible for healing");

    arena.steps(20, intent(0));
    require(world.mend_aim() == patient && world.use_secondary(cleric, patient),
            "a full-health ally with a healing absorb is an aimable Radiance target and can receive Ward");
    const auto ward = arena.actor(patient).ward_health;
    const auto healthy = arena.actor(patient).values.health();
    const auto mana = arena.actor(cleric).values.mana();
    arena.steps(1, intent(0, true));
    const auto remaining = arena.actor(patient).debuffs.back();
    require(arena.actor(patient).values.health() == healthy && arena.actor(patient).ward_health == ward &&
                arena.actor(cleric).values.mana() == mana - 15 && world.stats().healing_absorbed == 22 &&
                remaining.id == healing_absorb_effect && remaining.source == source.ref && remaining.data[0] == 8 &&
                remaining.data[1] == 11 && remaining.stacks == 2 && remaining.expires == expires,
            "an absorbed Radiance pays mana, spends pools in application order, and leaves the damage shield intact");

    require(world.damage_actor(patient, 40) && world.restore_value(patient, Value::HealthCurrent, 1) &&
                arena.actor(patient).values.health() == healthy - 39 && arena.actor(patient).debuffs.back().data[0] == 8,
            "explicit health restoration retains its administrative behavior");
    arena.steps(75, intent(0));
    arena.steps(1, intent(0, true));
    require(arena.actor(patient).values.health() == healthy - 25 && arena.actor(patient).ward_health == ward &&
                arena.actor(patient).debuffs.size() == 12 && world.stats().healing_absorbed == 30 &&
                world.stats().heals == 2 && arena.actor(cleric).values.mana() == mana - 30,
            "additional healing drains the remainder before reaching health and clears the exhausted effect");

    require(world.apply_healing_absorb(patient, {.expires = world.stats().ticks + 1, .data = {7}}),
            "fresh healing absorption can be applied after clearing an exhausted effect");
    arena.steps(1);
    require(arena.actor(patient).debuffs.size() == 12, "an unspent healing absorb expires on its own timer");
}

void archer_firing_lane(const Catalog &catalog, const Terrain &terrain) {
    auto storage = std::make_unique<World>(catalog, terrain, false, 8, std::span<const PropPlacement>{}, false);
    auto &world = *storage;
    world.reinforce_rate = 0;
    const auto &h = terrain.space();
    const auto stage = [&](const char *role, int faction, double north) {
        const auto point = terrain.surface(h.from_fermi(0, north));
        const auto handle = world.spawn(role, faction, point);
        require(handle && world.teleport(handle, point), "archer fixture stages each actor on the firing lane");
        return handle;
    };
    const auto archer = stage("core:archer", 0, 0);
    const auto ally = stage("core:swordsman", 0, 3.5);
    const auto target = stage("core:arcanist", 1, 11);
    require(world.set_ai(ally, false) && world.set_ai(target, false) && world.set_relation(0, 1, -1, true),
            "the ally and enemy hold position while the Archer finds a shot");
    for (int tick = 0; tick < 150 && !world.stats().hits; ++tick)
        world.step();
    require(world.stats().hits > 0 && std::abs(h.fermi(world.inspect(archer)->position)[0]) > .7,
            "an autonomous Archer steps around its blocking ally and lands a shot");
}

void radiance(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &w = arena.world;
    const auto cleric = arena.spawn("core:cleric", 0, 0, 0);
    const auto enemy = arena.spawn("core:swordsman", 1, 0, 6);
    const auto patient = arena.spawn("core:swordsman", 0, 3.7, 5.5);
    require(w.damage_actor(patient, 52) && w.set_actor_value(cleric, Value::ManaRegen, 0) && w.possess(cleric),
            "Radiance fixture has a wounded ally and a fixed caster pool");
    arena.steps(20, intent(0));
    const auto mana = arena.actor(cleric).values.mana();
    require(w.weapon_aim().contact == AimContact::Hostile && w.weapon_aim().target == enemy && w.weapon_aim().point,
            "aim prioritizes the enemy aligned with the reticle");
    arena.steps(1, intent(0, true));
    require(w.stats().radiance_shots == 1 && w.projectiles().size() == 1 && arena.actor(cleric).values.mana() == mana - 15,
            "hostile Radiance launches exactly one native projectile and pays once");
    const auto &a = arena.actor(cleric);
    const auto &h = terrain.space();
    const auto emitter = staff_cast_pose(h, a.position, a.weapon.yaw, a.weapon.pitch, true).tip;
    require(h.dist(emitter, w.projectiles().front().launch) < 1e-7, "Radiance originates at the Cleric staff gem");
    const double ally_yaw = std::atan2(3.7, 5.5);
    arena.steps(12, intent(ally_yaw, true));
    require(arena.actor(enemy).values.health() == 105 && w.stats().heals == 0,
            "the hostile bolt deals 10 and the same recovery governs healing");
    arena.steps(62, intent(ally_yaw));
    require(w.weapon_aim().contact == AimContact::Ally && w.mend_aim() == patient && w.weapon_aim().point,
            "healing aim marks the wounded ally");
    arena.steps(1, intent(ally_yaw, true));
    require(arena.actor(patient).values.health() == 85 && arena.actor(cleric).values.mana() == mana - 30,
            "the same primary heals 22 for the same 15 mana");
    arena.steps(1, intent(ally_yaw, false, true));
    require(w.stats().wards == 1 && w.damage_actor(patient, 18, 1, arena.at(0, 6)) &&
                arena.actor(patient).values.health() == 85, "independent Ward still protects its selected ally");

    Arena ai(catalog, terrain);
    const auto ai_caster = ai.spawn("core:cleric", 0, 0, 0);
    const auto ai_enemy = ai.spawn("core:swordsman", 1, 0, 6);
    const auto ai_ally = ai.spawn("core:swordsman", 0, 2.2, 4.5);
    for (auto handle : {ai_caster, ai_ally, ai_enemy})
        ai.world.set_actor_value(handle, Value::MoveSpeed, 0);
    ai.world.set_ai(ai_enemy, false);
    ai.world.set_ai(ai_ally, false);
    ai.world.damage_actor(ai_ally, 22);
    ai.world.ai = true;
    ai.steps(55);
    require(ai.world.stats().heals == 1 && ai.world.stats().radiance_shots == 0,
            "the AI Cleric prioritizes its wounded ally");
    ai.steps(60);
    if (!ai.world.stats().radiance_shots) {
        const auto report = ai.world.actor_control_report(ai_caster);
        std::cerr << "Cleric policy debug: " << (report ? report->reason : "no report") << " error "
            << (report ? report->error : "") << " mana " << ai.actor(ai_caster).values.mana()
            << " phase " << int(ai.actor(ai_caster).weapon.phase) << " cooldown " << ai.actor(ai_caster).cooldown
            << " ally health " << ai.actor(ai_ally).values.health() << '\n';
    }
    require(ai.world.stats().radiance_shots > 0 && ai.actor(ai_enemy).values.health() < 115,
            "the AI Cleric attacks with Radiance when allies are healthy");
}

void radiance_mechanical(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto cleric = arena.spawn("core:cleric", 0, 0, 0);
    const auto catapult = arena.spawn("core:catapult", 0, 0, 6);
    const auto patient = arena.spawn("core:swordsman", 0, 7, 1);
    const auto hostile = arena.spawn("core:catapult", 1, 0, -7);
    require(world.damage_actor(catapult, 90) && world.damage_actor(patient, 22) &&
                world.set_actor_value(cleric, Value::ManaRegen, 0) && world.possess(cleric),
            "Radiance fixture stages a mechanical ally in aim and an organic ally off aim");
    arena.steps(20, intent(0));
    const double mana = arena.actor(cleric).values.mana();
    require(!world.mend_aim() && !world.use_primary(cleric, catapult),
            "mechanical allies are ineligible through aim and explicit commands");
    arena.steps(1, intent(0, true));
    require(world.stats().heals == 0 && arena.actor(catapult).values.health() == 60,
            "an aimed cast does not heal the Catapult or an ally off aim");
    require(arena.actor(cleric).values.mana() == mana, "an ineligible cast spends no mana");
    require(arena.actor(cleric).cooldown == 0, "an ineligible cast starts no cooldown");
    world.release();
    for (const auto ally : {catapult, patient, hostile})
        world.set_ai(ally, false);
    world.set_actor_value(cleric, Value::MoveSpeed, 0);
    world.ai = true;
    arena.steps(55);
    require(world.stats().heals == 1 && arena.actor(patient).values.health() == 115 &&
                arena.actor(catapult).values.health() == 60,
            "AI heals the living ally even when the closer Catapult is much more damaged");
    world.ai = false;
    require(world.possess(cleric), "the Cleric takes aim at the hostile Catapult");
    arena.steps(75, intent(std::numbers::pi));
    require(world.weapon_aim().target == hostile && world.weapon_aim().contact == AimContact::Hostile,
            "a hostile mechanical unit remains a legal damage target");
    arena.steps(1, intent(std::numbers::pi, true));
    arena.steps(16, intent(std::numbers::pi));
    require(world.stats().radiance_shots == 1 && arena.actor(hostile).values.health() < 150,
            "the Radiance bolt damages the hostile Catapult");
}

void ward(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &w = arena.world;
    const auto cleric = arena.spawn("core:cleric", 0, 0, 0);
    const auto other_cleric = arena.spawn("core:cleric", 0, 6, 0);
    const auto ally = arena.spawn("core:swordsman", 0, 0, 6);
    const auto enemy = arena.spawn("core:swordsman", 1, 4, 7);
    require(w.possess(cleric) && w.set_actor_value(cleric, Value::ManaRegen, 0) && w.set_relation(0, 1, -1, true),
            "Ward fixture has a possessed Cleric and fixed mana");
    arena.steps(1, intent(0));
    const double ally_health = arena.actor(ally).values.health();
    const double mana = arena.actor(cleric).values.mana(), other_mana = arena.actor(other_cleric).values.mana();
    const double cost = ward_mana_cost(catalog.attacks.at(catalog.units.at("core:cleric").attack));
    require(w.ward_aim() == ally && !w.use_secondary(cleric, enemy), "Ward previews a healthy ally and rejects hostiles");
    arena.steps(1, intent(0, false, true));
    require(arena.actor(ally).ward_active(w.time()) && arena.actor(cleric).values.mana() == mana - cost &&
                !w.use_secondary(other_cleric, ally), "a cast pays once and another Cleric cannot overwrite the shield");
    const double capacity = arena.actor(ally).ward_health;
    require(w.damage_absorb(ally) == capacity && w.damage_absorb(cleric) == 0,
            "the HUD observation reports only the active recipient's personal Ward");
    require(!arena.actor(ally).combat_state.active(w.stats().ticks) && !arena.actor(cleric).combat_state.active(w.stats().ticks),
            "casting Ward before a fight leaves both actors outside combat");
    arena.steps(60, intent(0));
    require(w.damage_actor(ally, capacity - 5, 1) && arena.actor(ally).values.health() == ally_health &&
                arena.actor(ally).ward_health == 5 && w.damage_absorb(ally) == 5,
            "the shield observation falls as real damage is absorbed");
    require(arena.actor(ally).combat_state.active(w.stats().ticks) && arena.actor(cleric).combat_state.active(w.stats().ticks),
            "a fully absorbed hit flags both its recipient and the Ward caster");
    require(w.damage_actor(ally, 9, 1) && arena.actor(ally).values.health() == ally_health - 4 &&
                !arena.actor(ally).ward_active(w.time()) && w.damage_absorb(ally) == 0 &&
                !w.effects().empty() && w.effects().back().kind == Feedback::WardBreak,
            "the final hit breaks the shield and only its overflow damages health");
    require(!w.use_secondary(other_cleric, ally) && arena.actor(other_cleric).values.mana() == other_mana,
            "a depleted shield's recipient lockout survives a break and a failed cast spends no mana");
    arena.steps(62, intent(0));
    arena.steps(1, intent(0, false, true));
    require(!w.ward_aim() && !arena.actor(cleric).ward_active(w.time()) && w.stats().wards == 1,
            "an ineligible aimed ally does not redirect the cast onto the Cleric");
    arena.steps(1, intent(std::numbers::pi));
    require(w.ward_aim() == cleric, "Ward previews self-cast while looking away from allies");
    arena.steps(1, intent(std::numbers::pi, false, true));
    require(arena.actor(cleric).ward_active(w.time()) && arena.actor(cleric).values.mana() == mana - 2 * cost,
            "the Cleric can shield themselves after their own cooldown while the ally is still locked out");
    arena.steps(122);
    require(w.use_secondary(other_cleric, ally) && arena.actor(ally).ward_active(w.time()),
            "the recipient can receive a fresh Ward after its lockout expires");

    Arena threatened(catalog, terrain);
    auto &ai = threatened.world;
    const auto healer = threatened.spawn("core:cleric", 0, 0, 0);
    const auto patient = threatened.spawn("core:swordsman", 0, 0, 5);
    const auto attacker = threatened.spawn("core:swordsman", 1, 0, 6.9);
    require(ai.set_actor_value(healer, Value::MoveSpeed, 0) && ai.set_ai(patient, false) && ai.set_ai(attacker, false) &&
                ai.set_relation(0, 1, -1, true), "AI Ward fixture holds a full-health ally in reach of a hostile blade");
    threatened.steps(20);
    ai.ai = true;
    require(ai.use_primary(attacker, patient), "the enemy winds up an ordinary melee attack");
    threatened.steps(7);
    require(ai.stats().wards == 1 && threatened.actor(patient).ward_active(ai.time()) &&
                threatened.actor(patient).values.health() == ally_health,
            "an autonomous Cleric wards a healthy ally in the path of a visible attack");
}

void queued_player_ability(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto archer = arena.spawn("core:archer", 0, 0, 0);
    const auto other = arena.spawn("core:cleric", 0, 5, 0);
    require(world.possess(archer), "the HUD request fixture possesses an Archer");
    world.player_intent(intent(0));
    const double focus = arena.actor(archer).values.effective(Value::FocusCurrent);
    require(!world.queue_player_ability(other, AbilitySlot::RightBumper) &&
                !world.queue_player_ability(archer, static_cast<AbilitySlot>(99)),
            "HUD requests reject another actor and invalid slots");
    require(world.queue_player_ability(archer, AbilitySlot::RightBumper) && !arena.actor(archer).primed_arrow,
            "a HUD click queues rather than immediately resolving a class ability");
    world.player_intent(intent(0));
    world.step();
    require(arena.actor(archer).primed_arrow && arena.actor(archer).ability_ready_at[0] > world.time() &&
                arena.actor(archer).values.effective(Value::FocusCurrent) < focus - 19,
            "the fixed-step player command spends Focus and starts the real cooldown");
    world.player_intent({.cancelled = true});
    require(!world.queue_player_ability(archer, AbilitySlot::LeftBumper),
            "cancelled player input cannot queue an ability");
    world.release();
    require(!world.queue_player_ability(archer, AbilitySlot::RightBumper),
            "release clears ownership of player HUD requests");
}

void aegis(const Catalog &catalog, const Terrain &terrain) {
    auto content = catalog;
    auto &sentinel = content.units.at("core:oathkeeper");
    sentinel.capabilities &= ~static_cast<unsigned>(Capability::Judgment);
    sentinel.capabilities |= static_cast<unsigned>(Capability::Shield) | static_cast<unsigned>(Capability::Aegis);
    sentinel.mana = 72;
    Arena arena(catalog, terrain);
    const auto shieldless = arena.spawn("core:oathkeeper", 0, 0, 0);
    require(arena.world.possess(shieldless) && !arena.actor(shieldless).aegis &&
                !arena.world.use_secondary(shieldless), "the playable Oathkeeper has no shield or targetless cast");
    arena.steps(18, intent(0, false, true));
    require(arena.actor(shieldless).guard_raise == 0 && arena.world.stats().aegis_raises == 0,
            "holding secondary cannot raise a shield or Aegis for the playable Oathkeeper");
    Arena warded(content, terrain);
    auto &w = warded.world;
    const auto keeper = warded.spawn("core:oathkeeper", 0, 0, 0);
    const auto left = warded.spawn("core:swordsman", 0, -1., -1.8);
    const auto right = warded.spawn("core:swordsman", 0, 1., -1.8);
    const auto third = warded.spawn("core:swordsman", 0, 0, -3.);
    require(w.possess(keeper) && w.set_actor_value(keeper, Value::ManaRegen, 0),
            "Aegis uses the normal possessed shield owner and a fixed mana pool");
    const double mana = warded.actor(keeper).values.mana();
    warded.steps(18, intent(0));
    warded.steps(8, intent(0, false, true));
    const auto &ward = *warded.actor(keeper).aegis;
    require(ward.until > w.time() && ward.health == aegis_health && warded.actor(keeper).values.mana() == mana - aegis_mana &&
            std::find(ward.allies.begin(), ward.allies.end(), left) != ward.allies.end() &&
            std::find(ward.allies.begin(), ward.allies.end(), right) != ward.allies.end(),
            "the raised shield covers exactly the two nearest allies behind it");
    require(w.damage_actor(third, 10, 1, warded.at(0, 6)) && warded.actor(third).values.health() == 105 &&
                w.damage_actor(left, 10, 1, warded.at(-1, -8)) && warded.actor(left).values.health() == 105 &&
                ward.health == aegis_health, "third ally and rear contact leave the shared pool untouched");
    require(w.damage_actor(left, 31, 1, warded.at(-1, 5)) && warded.actor(left).values.health() == 105 &&
                w.damage_actor(right, 31, 1, warded.at(1, 5)) && warded.actor(right).values.health() == 105 &&
                ward.until == 0 && w.stats().aegis_absorbed == 52,
            "frontal hits share the pool, which breaks and passes overflow to the second ally");
    warded.steps(100, intent(0, false, true));
    require(w.stats().aegis_raises == 1, "holding after depletion cannot reset the pool");
    warded.steps(9, intent(0));
    warded.steps(8, intent(0, false, true));
    require(w.stats().aegis_raises == 2 && ward.health == aegis_health, "a fresh raise after recovery starts a new Aegis");
    warded.steps(125, intent(0, false, true));
    require(ward.until == 0, "the shared ward expires after its four-second hold");
    require(w.set_actor_value(keeper, Value::ManaCurrent, aegis_mana - 1), "deplete the ward resource");
    warded.steps(85, intent(0));
    warded.steps(8, intent(0, false, true));
    require(ward.until == 0 && warded.actor(keeper).guard_raise > .9 && w.stats().aegis_raises == 2,
            "low mana still allows an ordinary physical shield raise");

    Arena ai(content, terrain);
    const auto lead = ai.spawn("core:oathkeeper", 0, 0, 0);
    const auto guard = ai.spawn("core:swordsman", 0, 0, -2.2);
    const auto foe = ai.spawn("core:archer", 1, 0, 8);
    for (auto handle : {lead, guard, foe})
        ai.world.set_actor_value(handle, Value::MoveSpeed, 0);
    ai.world.ai = true;
    ai.steps(52);
    require(ai.world.stats().aegis_raises > 0 && ai.actor(lead).aegis->allies[0] == guard,
            "an autonomous Aegis bearer protects an ally behind it under a visible threat");
}

void judgment(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto caster = arena.spawn("core:oathkeeper", 0, 0, 0);
    const auto target = arena.spawn("core:swordsman", 1, 0, 7.5);
    const auto second = arena.spawn("core:archer", 1, 0, 9.6);
    const auto far = arena.spawn("core:archer", 1, 2.3, 12);
    const auto ally = arena.spawn("core:archer", 0, 2., 1.4);
    const auto hidden = arena.spawn("core:infiltrator", 1, 3.5, 5.8);
    require(world.possess(caster) && world.set_actor_value(caster, Value::ManaRegen, 0) &&
                world.set_relation(0, 1, -1, true) && world.use_secondary(hidden), "stage Judgment against hostile bodies");
    const auto health = arena.actor(target).values.health();
    const auto second_health = arena.actor(second).values.health();
    const auto mana = arena.actor(caster).values.mana();
    const auto aim_at = [&](Handle handle, bool press = false) {
        const auto &h = terrain.space();
        const auto at = arena.actor(caster).position;
        const auto eye = h.offset(at, 0, 1.65, 0);
        const auto dir = h.log(eye, h.offset(arena.actor(handle).position, 0, 1.12, 0));
        const auto frame = h.frame(eye);
        const double x = h.dot(dir, frame.east), z = h.dot(dir, frame.north);
        auto look = intent(h.transport_yaw(eye, at, std::atan2(x, z)), false, press);
        look.facing_pitch = std::atan2(h.dot(dir, frame.up), std::hypot(x, z));
        return look;
    };
    arena.steps(18, aim_at(hidden));
    require(!world.judgment_aim() && !world.use_secondary(caster, hidden) && !world.use_secondary(caster, far) &&
                !world.use_secondary(caster, ally) && !world.use_secondary(caster, second),
            "Judgment refuses hidden, far, friendly and obstructed requested targets");
    arena.steps(1, intent(std::numbers::pi, false, true));
    require(!world.judgment_aim() && world.stats().judgments == 0 && arena.actor(caster).values.mana() == mana,
            "aiming behind the enemy spends neither mana nor the cooldown");
    arena.steps(1, aim_at(target));
    require(world.judgment_aim().has_value(), "Judgment preview finds the centered enemy beyond melee reach");
    arena.steps(3, aim_at(target, true));
    const double ordinary_speed = arena.actor(target).values.base(Value::MoveSpeed);
    require(world.stats().judgments == 1 && !world.judgment_aim() && !world.use_secondary(caster, target) &&
                std::abs(arena.actor(target).values.health() - (health - judgment_damage * damage_factor(
                    DamageType::Arcane, arena.actor(target).armor))) < 1e-7 && arena.actor(second).values.health() == second_health &&
                arena.actor(caster).values.mana() == mana - judgment_mana &&
                std::abs(arena.actor(target).values.effective(Value::MoveSpeed) - ordinary_speed * judgment_slow) < 1e-7,
            "one Secondary press hurts only the first enemy, applies the slow, pays mana and starts the cooldown");
    arena.steps(judgment_slow_ticks, aim_at(target));
    require(arena.actor(target).values.effective(Value::MoveSpeed) == ordinary_speed && !world.use_secondary(caster, target),
            "the slow expires before Judgment recovers");
    arena.steps(145, aim_at(target));
    require(world.set_actor_value(caster, Value::ManaCurrent, judgment_mana - 1), "set insufficient Judgment mana");
    arena.steps(1, aim_at(target, true));
    require(world.stats().judgments == 1 && !world.judgment_aim(), "insufficient mana prevents both aim confirmation and casting");
    require(world.set_actor_value(caster, Value::ManaCurrent, judgment_mana) && world.use_secondary(caster, target),
            "the shared explicit cast works again after recovery and mana restoration");

    Arena blocked(catalog, terrain);
    auto &cover = blocked.world;
    const auto &castle = cover.fortresses().front().body;
    const auto &h = terrain.space();
    const auto at = [&](double x) { return terrain.surface(h.offset(castle.position, x * castle.scale, 0,
                                                                    -7. * castle.scale, castle.yaw)); };
    const auto behind = cover.spawn("core:oathkeeper", 0, at(7.));
    const auto sheltered = cover.spawn("core:archer", 1, at(11.));
    require(behind && sheltered && cover.teleport(behind, at(7.)) && cover.teleport(sheltered, at(11.)) &&
                cover.set_relation(0, 1, -1, true), "stage two valid Judgment actors across a castle wall");
    blocked.steps(18);
    require(!cover.use_secondary(behind, sheltered) && cover.stats().judgments == 0,
            "a solid wall blocks Judgment before the hostile body");
}

void healer_position(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    const auto front = arena.spawn("core:swordsman", 0, 0, .8);
    const auto healer = arena.spawn("core:cleric", 0, 1.8, 2.6);
    const auto enemy = arena.spawn("core:swordsman", 1, 0, 8.5);
    require(arena.world.set_actor_value(front, Value::MoveSpeed, 0) && arena.world.set_ai(enemy, false),
            "healer positioning fixture holds the front line and threat");
    arena.world.ai = true;
    arena.steps(80);
    const auto &h = terrain.space();
    require(h.dist(arena.actor(healer).position, arena.actor(enemy).position) >
                h.dist(arena.actor(front).position, arena.actor(enemy).position) + 2.5,
            "an autonomous healer backs off behind the front line");
}

void stealth(const Catalog &catalog, const Terrain &terrain) {
    const auto &h = terrain.space();
    constexpr double pi = std::numbers::pi;
    {
        Arena cooldown(catalog, terrain);
        auto &world = cooldown.world;
        const auto blade = cooldown.spawn("core:infiltrator", 0, 0, 9);
        require(world.use_secondary(blade) && world.use_secondary(blade) && !cooldown.actor(blade).sneaking,
                "Sneak enters and exits immediately on separate taps");
        cooldown.steps(30);
        require(!world.use_secondary(blade) && !cooldown.actor(blade).sneaking,
                "manual exit prevents ordinary re-entry during the short cooldown");
        cooldown.steps(4);
        require(world.use_secondary(blade) && cooldown.actor(blade).sneaking,
                "ordinary Sneak re-entry is allowed when its cooldown expires");
        require(world.damage_actor(blade, 1, 1) && !cooldown.actor(blade).sneaking &&
                    cooldown.actor(blade).combat_state.active(world.stats().ticks),
                "hostile damage breaks Sneak and enters native combat");
        cooldown.steps(35);
        require(!world.use_secondary(blade) && !cooldown.actor(blade).sneaking,
                "combat blocks ordinary Sneak even after the re-entry cooldown expires");
        cooldown.steps(limits::combat_grace_ticks);
        require(world.use_secondary(blade) && cooldown.actor(blade).sneaking,
                "ordinary Sneak becomes available after native combat ends");
    }
    Arena arena(catalog, terrain);
    auto &w = arena.world;
    const auto rogue = arena.spawn("core:infiltrator", 0, 0, 9);
    require(w.possess(rogue), "Sneak uses normal possession");
    arena.steps(20, intent(pi, false, true));
    require(arena.actor(rogue).sneaking, "holding secondary enters Sneak exactly once");
    const auto before = arena.actor(rogue).position;
    auto walk = intent(pi);
    walk.north = 1;
    arena.steps(5, walk);
    require(h.dist(before, arena.actor(rogue).position) > .20 &&
                arena.actor(rogue).values.velocity <= arena.actor(rogue).values.effective(Value::MoveSpeed) * sneak_speed + .02,
            "Sneak uses slower grounded native movement");
    const auto watcher = arena.spawn("core:swordsman", 1, 0, 14.2);
    const auto rear = arena.spawn("core:swordsman", 2, 0, 5.4);
    const auto called = arena.spawn("core:swordsman", 1, .8, 7.5);
    arena.steps(7, intent(pi));
    require(w.awareness(watcher, rogue) == Awareness::Suspicious && w.awareness(rear, rogue) == Awareness::Unaware &&
                w.detection_threat(rogue).observer == watcher, "facing and sight give two enemies independent awareness");
    arena.steps(29, intent(pi));
    require(w.awareness(watcher, rogue) == Awareness::Suspicious,
            "Sneak stays below detection after 1.2 seconds of direct sight in this fixture");
    arena.steps(39, intent(pi));
    require(w.awareness(watcher, rogue) == Awareness::Alert && w.awareness(rear, rogue) == Awareness::Unaware,
            "sustained sight confirms one observer without broadcasting to another faction");
    require(w.awareness(called, rogue) == Awareness::Suspicious, "the alert warns a nearby ally with a last known position");
    require(w.teleport(rogue, arena.at(-14, 3)), "the rogue can leave the observer's search range");
    arena.steps(103, intent(pi));
    require(w.awareness(watcher, rogue) == Awareness::Unaware, "old last-known contacts expire without a fresh sighting");

    for (bool sneaking : {false, true}) {
        Arena strike(catalog, terrain);
        const auto blade = strike.spawn("core:infiltrator", 0, 0, 9);
        require(strike.world.possess(blade), "the Infiltrator uses normal possession");
        strike.steps(20, intent(pi, false, sneaking));
        const auto victim = strike.spawn("core:archer", 1, 0, 7.3);
        require(strike.world.set_actor_value(victim, Value::MaxHealth, 100) &&
                    strike.world.set_actor_value(victim, Value::HealthCurrent, 100),
                "the damage witness can survive either thrust");
        strike.steps(4, intent(pi));
        require(strike.world.awareness(victim, blade) == Awareness::Unaware,
                "the archer starts unaware of the attacker behind them");
        strike.steps(17, intent(pi, true));
        const auto *target = strike.world.inspect(victim);
        require(target && std::abs(target->values.health() - (sneaking ? 10. : 70.)) < 1e-7 &&
                    strike.world.stats().sneak_openings == static_cast<unsigned>(sneaking),
                "a normal thrust deals 30 damage and a Sneak opening deals 90");
        if (sneaking)
            require(!strike.actor(blade).sneaking && strike.world.awareness(victim, blade) == Awareness::Alert,
                    "the opening exposes the Infiltrator");
    }

    Arena hearing(catalog, terrain);
    const auto quiet = hearing.spawn("core:infiltrator", 0, 0, 9);
    hearing.world.possess(quiet);
    hearing.steps(20, intent(pi, false, true));
    const auto guard = hearing.spawn("core:swordsman", 1, 0, 6.6);
    hearing.world.set_actor_value(guard, Value::MoveSpeed, 0);
    hearing.world.ai = true;
    auto step = intent(pi);
    step.north = -1;
    bool investigated = false;
    for (unsigned tick = 0; tick < 14; ++tick) {
        hearing.steps(1, tick < 12 ? step : intent(pi));
        const auto report = hearing.world.actor_control_report(guard);
        investigated |= hearing.world.awareness(guard, quiet) == Awareness::Suspicious && report &&
            report->reason == "Investigating evidence" && hearing.actor(guard).facing_requested && !hearing.actor(guard).target;
    }
    require(investigated, "a copied quiet footstep drives a script investigation without revealing a live target");

    Arena ai(catalog, terrain);
    const auto ai_blade = ai.spawn("core:infiltrator", 0, 0, 9);
    const auto ai_victim = ai.spawn("core:archer", 1, 0, 7.3);
    const auto ai_watcher = ai.spawn("core:swordsman", 2, 0, 14.2);
    ai.world.set_ai(ai_victim, false);
    ai.world.set_ai(ai_watcher, false);
    ai.world.ai = true;
    for (int tick = 0; tick < 55 && !ai.world.stats().sneak_vanishes; ++tick)
        ai.steps(1);
    require(ai.world.stats().sneak_openings == 1 && !ai.world.inspect(ai_victim) &&
                ai.world.stats().sneak_vanishes == 1 && ai.actor(ai_blade).sneaking &&
                ai.world.awareness(ai_watcher, ai_blade) == Awareness::Suspicious,
            "an autonomous Infiltrator vanishes from a witness after a surprise kill");
    const auto watcher_distance = [&] { return h.dist(ai.actor(ai_blade).position, ai.actor(ai_watcher).position); };
    const double before_retreat = watcher_distance();
    ai.steps(12);
    require(ai.actor(ai_blade).sneaking && watcher_distance() > before_retreat + .2,
            "the Infiltrator uses the regained Sneak to move away from the witness");
}

void stealth_detectability(const Catalog &catalog, const Terrain &terrain) {
    const auto time_to_alert = [&](double factor) {
        Arena arena(catalog, terrain);
        const auto rogue = arena.spawn("core:infiltrator", 0, 0, 9);
        require(arena.world.possess(rogue) && arena.world.set_actor_value(rogue, Value::StealthDetectability, factor),
                "the native ActorValue accepts a detectability factor on one live Infiltrator");
        arena.steps(20, intent(std::numbers::pi, false, true));
        const auto observer = arena.spawn("core:swordsman", 1, 0, 14.2);
        require(arena.actor(rogue).sneaking && arena.actor(observer).values.effective(Value::StealthDetectability) == 1,
                "the setting affects only the selected actor");
        constexpr int observation = 480;
        int elapsed = 0;
        while (elapsed < observation && arena.world.awareness(observer, rogue) != Awareness::Alert) {
            arena.steps(1, intent(std::numbers::pi));
            ++elapsed;
        }
        if (factor == 0) {
            require(arena.world.awareness(observer, rogue) == Awareness::Unaware, "zero suppresses passive discovery");
            arena.steps(25, intent(std::numbers::pi, false, true));
            require(!arena.actor(rogue).sneaking && arena.world.awareness(observer, rogue) == Awareness::Alert,
                    "exiting Sneak returns to ordinary detection");
        } else {
            require(elapsed < observation, "a visible sneaking actor can eventually be discovered");
        }
        return elapsed;
    };
    const int normal = time_to_alert(1.);
    const int easier = time_to_alert(4.);
    const int harder = time_to_alert(.25);
    require(easier < normal / 2 && harder > normal * 2 && time_to_alert(0.) > harder,
            "detectability controls the native time to acquire a hidden target");
}

void player_perception(const Catalog &catalog, const Terrain &terrain) {
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    const auto rogue = arena.spawn("core:infiltrator", 1, 0, 9);
    const auto observer = arena.spawn("core:cleric", 0, 0, 14.2);
    const auto ally = arena.spawn("core:swordsman", 1, 3.6, 9);
    require(world.use_secondary(rogue) && world.possess(observer), "stage a sneaking enemy and a player observer");
    arena.steps(9, intent(std::numbers::pi));
    require(!world.visible_to_player(arena.actor(rogue)) && !world.weapon_aim().target &&
                !world.use_primary(observer, rogue),
            "an undetected enemy neither appears nor supplies a targeted cast");
    for (int tick = 0; tick < 95 && !world.visible_to_player(arena.actor(rogue)); ++tick)
        arena.steps(1, intent(std::numbers::pi));
    require(world.visible_to_player(arena.actor(rogue)) && world.weapon_aim().target == rogue &&
                arena.actor(rogue).sneaking,
            "the player can acquire a close enemy shimmer by looking at it");
    arena.steps(10, intent(0));
    require(!world.visible_to_player(arena.actor(rogue)) && !world.weapon_aim().target,
            "turning away loses the sighting and aim cue");
    require(world.possess(ally) && world.visible_to_player(arena.actor(rogue)),
            "a teammate can see the crouched Infiltrator");
    require(world.damage_actor(rogue, 10, 0) && !arena.actor(rogue).sneaking &&
                !world.use_secondary(rogue),
            "taking health damage reveals a sneaking enemy and delays ordinary re-entry");
}

void battleground_perception(const Catalog &catalog, const Terrain &terrain) {
    constexpr double pi = std::numbers::pi;
    Arena arena(catalog, terrain);
    auto &world = arena.world;
    world.enable_battleground_stealth();
    const auto watcher = world.spawn("core:cleric", 0, arena.at(0, 9), 0.);
    const auto bystander = world.spawn("core:swordsman", 0, arena.at(0, 17.6), 0.);
    const auto rogue = world.spawn("core:infiltrator", 1, arena.at(0, 15.6), pi);
    const auto guard = world.spawn("core:swordsman", 0, arena.at(-1.5, 8.5), 0., ActorRole::Npc);
    require(watcher && bystander && guard && world.use_secondary(rogue),
            "stage a concealed fighter and three independent observers");
    const auto sees_rogue = [&](Handle observer) { return world.sees_actor(arena.actor(observer), arena.actor(rogue)); };
    const auto exposure = [&] { return world.detection_threat(rogue); };
    arena.steps(1);
    require(exposure().exposure == StealthExposure::NearDetection && exposure().observer == watcher &&
                !sees_rogue(watcher), "the warning band gives the sneaker time to step back before being seen");

    require(world.teleport(rogue, arena.at(0, 14.2)), "stage the edge of the front cone");
    arena.steps(1);
    require(world.awareness(watcher, rogue) == Awareness::Alert && sees_rogue(watcher) &&
                !sees_rogue(bystander) && world.awareness(bystander, rogue) == Awareness::Unaware &&
                !sees_rogue(guard) && exposure().exposure == StealthExposure::Spotted && exposure().spotters == 1 &&
                arena.actor(rogue).sneaking,
            "a bot glimpses another bot in one tick without revealing it to a nearby ally or accelerating an NPC guard");

    require(world.possess(watcher) && world.teleport(rogue, arena.at(3.3, 9)), "the player takes over as the rogue passes laterally");
    arena.steps(1, intent(0));
    require(!world.visible_to_player(arena.actor(rogue)) && !world.weapon_aim().target &&
                !world.use_primary(watcher, rogue) && exposure().exposure == StealthExposure::Searching,
            "the old sighting leaves search memory but does not grant targeting at the flank");
    world.clear_sounds();
    require(world.teleport(rogue, arena.at(0, 14.2)), "stage re-entry into the player's view");
    arena.steps(1, intent(0));
    require(world.visible_to_player(arena.actor(rogue)) && world.weapon_aim().target == rogue &&
                world.spots_actor(arena.actor(watcher), arena.actor(rogue), 6.),
            "the player's shimmer, target aim and scouting agree on the close glimpse");
    arena.steps(4, intent(0));
    require(std::count_if(world.sounds().begin(), world.sounds().end(),
                         [](const WorldSound &sound) { return sound.cue == "sneak-detected"; }) == 1,
            "a sustained sighting emits one local detection cue");
    arena.steps(1, intent(pi));
    require(!world.visible_to_player(arena.actor(rogue)) && !world.weapon_aim().target && arena.actor(rogue).sneaking,
            "the same distance is concealed immediately after turning away");
    require(world.teleport(rogue, arena.at(0, 10.28)), "stage near-contact behind the player");
    arena.steps(1, intent(pi));
    require(sees_rogue(watcher) && exposure().observer == watcher, "near-contact can expose a fighter from behind");
    require(world.set_actor_value(rogue, Value::StealthDetectability, .25) && !sees_rogue(watcher),
            "a better concealment factor shrinks the all-direction radius");
    arena.steps(1, intent(0));
    require(sees_rogue(watcher) && world.set_actor_value(rogue, Value::StealthDetectability, 0) && !sees_rogue(watcher),
            "the smaller frontal zone still detects at close range and zero disables passive detection");
    require(world.damage_actor(rogue, 2, 0) && !arena.actor(rogue).sneaking &&
                sees_rogue(watcher) && sees_rogue(bystander), "damage breaks Sneak globally even at zero detectability");
}

void battleground_stealth_cover(Catalog catalog, const Terrain &terrain) {
    const auto point = [&](double east, double north) { return terrain.surface(terrain.space().from_fermi(east, north)); };
    const VisualRecipe blocker{"test:stealth_gate", {{.primitive = Primitive::Box, .center = {0, 1.6f, 0},
                                                      .size = {6, 3.2f, .5f}, .solid = true}}};
    catalog.visuals.emplace(blocker.id, blocker);
    const std::array props{PropPlacement{blocker.id, "Stealth gate", point(0, 11.5), 0, 1, -1, false}};
    World world(catalog, terrain, false, 8, props, false);
    world.enable_battleground_stealth();
    world.ai = false;
    world.reinforce_rate = 0;
    const auto observer = world.spawn("core:cleric", 0, point(0, 9), 0.);
    const auto rogue = world.spawn("core:infiltrator", 1, point(0, 14), std::numbers::pi);
    const auto gate = std::find_if(world.objects().begin(), world.objects().end(),
                                   [&](const auto &object) { return object.base == blocker.id; });
    require(observer && rogue && gate != world.objects().end() && world.possess(observer) && world.use_secondary(rogue),
            "stage a concealed fighter beyond a native sight blocker");
    world.player_intent(intent(0));
    world.step();
    require(world.visible_to_player(*world.inspect(rogue)), "the player sees the crouched body through the open gate");
    require(world.set_prop_enabled(gate->handle, true) && !world.visible_to_player(*world.inspect(rogue)) &&
                world.awareness(observer, rogue) == Awareness::Suspicious &&
                world.detection_threat(rogue).exposure == StealthExposure::Hidden,
            "solid cover removes targeting and the directional warning even before the next memory update");
    require(world.set_prop_enabled(gate->handle, false) && world.visible_to_player(*world.inspect(rogue)),
            "an opening restores the glimpse while the rogue remains in Sneak");

    const auto hidden_observer = world.spawn("core:infiltrator", 0, point(2.5, 14), -std::numbers::pi / 2);
    require(hidden_observer && world.use_secondary(hidden_observer) && world.teleport(observer, point(0, 4)),
            "stage a hidden enemy at the rogue's flank");
    world.step();
    const auto threat = world.detection_threat(rogue);
    require(threat.exposure == StealthExposure::Spotted && threat.spotters == 1 && !threat.observer,
            "a concealed spotter warns the rogue without disclosing its bearing");
}

void vanish(const Catalog &catalog, const Terrain &terrain) {
    enum class Kill { Surprise, QuickFollowup, LateFollowup, Ally, Spotted };
    for (const auto kill : {Kill::Surprise, Kill::QuickFollowup, Kill::LateFollowup, Kill::Ally, Kill::Spotted}) {
        Arena arena(catalog, terrain);
        auto &w = arena.world;
        const auto rogue = arena.spawn("core:infiltrator", 0, 0, 9);
        require(w.possess(rogue), "the vanish fixture uses normal possession");
        const bool spotted = kill == Kill::Spotted;
        const double yaw = spotted ? 0 : std::numbers::pi;
        if (!spotted)
            arena.steps(20, intent(yaw, false, true));
        const auto target = arena.spawn("core:archer", 1, 0, spotted ? 10.7 : 7.3);
        const auto watcher = arena.spawn("core:swordsman", 2, 3.6, 14.2);
        if (spotted) {
            require(w.set_actor_value(target, Value::HealthCurrent, 25), "the alert target can die in one normal thrust");
            arena.steps(20, intent(yaw));
            require(w.awareness(target, rogue) == Awareness::Alert, "the target has already spotted the Infiltrator");
            arena.steps(1, intent(yaw, false, true));
        } else if (kill != Kill::Surprise) {
            require(w.set_actor_value(target, Value::MaxHealth, 100) &&
                        w.set_actor_value(target, Value::HealthCurrent, 100),
                    "the surprise target survives long enough to test a follow-up");
        }
        arena.steps(4, intent(yaw));
        require(arena.actor(rogue).sneaking, "the first thrust begins from Sneak");
        const auto strike = [&] {
            arena.steps(1, intent(yaw, true));
            arena.steps(23, intent(yaw));
        };
        strike();
        require(w.stats().sneak_openings == static_cast<unsigned>(!spotted),
                "only a body hit on the unaware target counts as a surprise attack");
        if (kill == Kill::LateFollowup)
            arena.steps(90, intent(yaw));
        if (kill == Kill::QuickFollowup || kill == Kill::LateFollowup)
            strike();
        else if (kill == Kill::Ally)
            require(w.damage_actor(target, 100, 0), "allied damage finishes the Infiltrator's target");

        const bool qualifies = kill == Kill::Surprise || kill == Kill::QuickFollowup;
        if (!qualifies)
            arena.steps(20, intent(yaw));
        require(!w.inspect(target) && w.awareness(watcher, rogue) == Awareness::Alert,
                "the target is dead and the remaining watcher has seen the Infiltrator");
        arena.steps(1, intent(yaw, false, true));
        require(arena.actor(rogue).sneaking == qualifies && w.stats().sneak_vanishes == static_cast<unsigned>(qualifies) &&
                    w.awareness(watcher, rogue) == (qualifies ? Awareness::Suspicious : Awareness::Alert),
                "only the earned surprise-kill reset admits Sneak during combat and shakes off the watcher");

        if (kill == Kill::Surprise) {
            arena.steps(1, intent(yaw));
            arena.steps(1, intent(yaw, false, true));
            arena.steps(6, intent(yaw));
            arena.steps(1, intent(yaw, false, true));
            require(!arena.actor(rogue).sneaking && w.stats().sneak_vanishes == 1,
                    "leaving Sneak after Vanish starts the ordinary re-entry cooldown");
            arena.steps(34, intent(yaw));
            arena.steps(1, intent(yaw, false, true));
            require(!arena.actor(rogue).sneaking && w.stats().sneak_vanishes == 1,
                    "spending the kill reset does not permit a second combat re-entry");
            arena.steps(limits::combat_grace_ticks, intent(yaw));
            arena.steps(1, intent(yaw, false, true));
            require(arena.actor(rogue).sneaking && w.stats().sneak_vanishes == 1 &&
                        w.awareness(watcher, rogue) == Awareness::Alert,
                    "the surprise kill grants only one vanish");
        }
    }
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto catalog = load_catalog(root / "assets", root / "user");
        auto recipe = catalog.maps.front();
        recipe.relief = 0;
        recipe.rolling_hills = false;
        const Terrain terrain(recipe, 8147);
        arcanist_regeneration(catalog, terrain);
        combat_state_lifecycle(catalog, terrain);
        class_resources(catalog, terrain);
        fighter_and_archer_kits(catalog, terrain);
        support_and_spell_kits(catalog, terrain);
        sabotage_and_rune_kits(catalog, terrain);
        health_regeneration(catalog, terrain);
        combat_effect_lifecycle(catalog, terrain);
        healing_absorption(catalog, terrain);
        archer_firing_lane(catalog, terrain);
        radiance(catalog, terrain);
        radiance_mechanical(catalog, terrain);
        ward(catalog, terrain);
        queued_player_ability(catalog, terrain);
        aegis(catalog, terrain);
        judgment(catalog, terrain);
        healer_position(catalog, terrain);
        stealth(catalog, terrain);
        stealth_detectability(catalog, terrain);
        player_perception(catalog, terrain);
        battleground_perception(catalog, terrain);
        battleground_stealth_cover(catalog, terrain);
        vanish(catalog, terrain);
        std::cout << "PASS native class abilities\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL class abilities: " << error.what() << '\n';
        return 1;
    }
}
