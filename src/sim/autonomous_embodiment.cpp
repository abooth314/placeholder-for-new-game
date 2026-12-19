#include "sim/world.hpp"
#include "ai/autonomous_policy.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_io.hpp"
#include "sim/weapon.hpp"
#include "sim/typed_observation.hpp"
#include "sim/field_motion.hpp"
#include <cmath>
#include <numbers>
#include <utility>

namespace curved {
namespace {
float scalar(double value) { return std::isfinite(value) ? static_cast<float>(value) : 0.f; }
constexpr double tau = 2 * std::numbers::pi;
combat_ai::Intent secondary_intent(const UnitDef &unit) {
    using combat_ai::Intent;
    return unit.has(Capability::Rune) ? Intent::Rune :
        unit.has(Capability::Judgment) ? Intent::Secondary : Intent::Ward;
}
}

CombatControlBody World::combat_control_body(Handle handle) const {
    const auto *actor = inspect(handle);
    if (!actor)
        return {};
    if (actor->vehicle) {
        const auto *rig = inspect(actor->vehicle);
        if (rig && rig->driver == handle && rig->boardable && rig->faction == actor->faction)
            return {handle, rig->handle};
        return {};
    }
    if (actor->driver) {
        const auto *pilot = inspect(actor->driver);
        if (pilot && pilot->vehicle == handle && actor->boardable && pilot->faction == actor->faction)
            return {pilot->handle, handle};
        return {};
    }
    return {handle, handle};
}

double World::ground_propulsion(const Actor &actor, double signed_forward, bool sprint, double magnitude) const {
    if (!catalog_.units.at(actor.base).has(Capability::Move) || actor.sap_until > time() ||
        actor.mount.casting() || actor.attached_to || !actor.values.alive())
        return 0.;
    double speed = actor.movement_speed();
    if (actor.weapon.phase == WeaponPhase::Draw || actor.weapon.phase == WeaponPhase::Charge)
        speed *= .68;
    if (actor.weapon.phase == WeaponPhase::Load)
        speed *= .42;
    speed *= 1 - .28 * actor.guard_raise;
    if (actor.sneaking && !actor.camouflage_until && !sprint)
        speed *= combat_number(catalog_, "stealth.speed", .75);
    if (actor.aegis && actor.aegis->until > time())
        speed *= .70;
    if (actor.stagger_until > time())
        speed *= .46;
    const bool thrust = actor.weapon.phase == WeaponPhase::Blade && actor.weapon.thrust && !actor.weapon.sneak_attack &&
        actor.weapon.elapsed < thrust_windup;
    if ((actor.controller == Controller::Player && actor.facing_requested && !actor.manual_intent && !thrust) ||
        autonomous_policy(actor.handle))
        speed *= signed_forward < -.15 ? .62 : signed_forward < .65 ? .82 : 1.;
    speed *= std::clamp(magnitude, 0., 1.);
    if (sprint && signed_forward >= -.15 && speed > 0 && speed < ActorValues::max_move_speed)
        speed = std::min(ActorValues::max_move_speed, speed * actor.values.effective(Value::SprintMultiplier));
    return speed;
}

double World::water_propulsion(const Actor &actor, double forward) const {
    const auto &definition = catalog_.units.at(actor.base);
    if (!definition.has(Capability::Move) || actor.attached_to || actor.action_disabled(time()) ||
        actor.values.effective(Value::MoveSpeed) <= 0)
        return 0.;
    const bool dazed = std::ranges::any_of(actor.debuffs, [](const auto &effect) { return effect.id == dazed_effect; });
    water::Capabilities caps;
    caps.can_swim = !definition.mechanical;
    caps.run_speed = std::max(.001, actor.values.movement_speed(1., dazed ? limits::dazed_speed_factor : 1.));
    water::Intent intent;
    intent.yaw = actor.yaw;
    intent.pitch = actor.facing_pitch;
    intent.forward = forward;
    return water::propose_motion(terrain_.space(), actor.position, water_column(actor.position),
                                {std::max(1.9, definition.radius * 2), 1.65, definition.radius},
                                caps, intent, actor.water.mode, {}, limits::step).propulsion_speed;
}

MovementPropulsion World::movement_propulsion(Handle handle) const {
    const auto control = combat_control_body(handle);
    const auto *actor = inspect(control.body);
    if (!actor)
        return {};
    MovementPropulsion out;
    out.base_on_foot = actor->values.base(Value::MoveSpeed);
    out.measured = actor->velocity_tangent;
    const auto &space = terrain_.space();
    if (actor->platform_velocity_tick && stats_.ticks >= actor->platform_velocity_tick &&
        stats_.ticks - actor->platform_velocity_tick <= 1) {
        out.platform = actor->platform_velocity;
        out.platform_present = true;
    } else if (actor->attached_to) {
        out.platform_present = true;
        if (const auto *carrier = inspect(actor->attached_to))
            out.platform = space.transport(carrier->position, actor->position, carrier->velocity_tangent);
    }
    out.measured = out.measured + out.platform;
    if (actor->attached_to || actor->sap_until > time() || actor->mount.casting() ||
        !catalog_.units.at(actor->base).has(Capability::Move))
        return out;
    if (actor->airborne) {
        out.air = actor->movement_speed();
        out.forward = out.side = out.air;
    } else if (actor->water.swimming()) {
        out.forward = out.side = water_propulsion(*actor);
    } else {
        out.forward = ground_propulsion(*actor, 1., actor->sprinting);
        out.side = ground_propulsion(*actor, 0., actor->sprinting);
    }
    return out;
}

void World::observe_autonomous_body(Actor &pilot, Actor &body, combat_ai::Sample &sample) {
    using namespace combat_ai;
    auto &observation = sample.autonomous_observation;
    auto &self = observation.self;
    const auto &space = terrain_.space();
    const auto frame = space.frame(body.position, body.yaw);
    const auto &unit = catalog_.units.at(body.base);
    const auto &attack = catalog_.attacks.at(unit.attack);
    const auto style = weapon_style(unit, attack);
    const auto propulsion = movement_propulsion(body.handle);
    const auto &values = body.values;
    self[AutoHealth] = scalar(values.health());
    self[AutoMaxHealth] = scalar(values.effective(Value::MaxHealth));
    if (const auto resource = values.ability_pool()) {
        const auto &pool = pool_values[static_cast<unsigned>(*resource)];
        self[AutoResource] = scalar(values.effective(pool.current));
        self[AutoMaxResource] = scalar(values.effective(pool.capacity));
    }
    self[AutoStamina] = scalar(values.stamina());
    self[AutoMaxStamina] = scalar(values.effective(Value::MaxStamina));
    self[AutoYaw] = scalar(body.yaw);
    self[AutoPitch] = scalar(body.facing_pitch);
    self[AutoVelocityForward] = scalar(space.dot(propulsion.measured, frame.north));
    self[AutoVelocityRight] = scalar(space.dot(propulsion.measured, frame.east));
    self[AutoVelocityUp] = scalar(space.dot(propulsion.measured, frame.up));
    // A normal jump is also admitted from a solid ledge supporting the
    // feet. Revalidate the actual contact as World::jump does. Merely being
    // next to a wall or touching another body cannot open this button.
    const bool footing=!body.airborne && (actor_supported(body) ||
                       (body.contact_support && contact_supported(body,unit.radius)));
    self[AutoGrounded] = footing && !body.water.swimming();
    self[AutoPlatformForward] = scalar(space.dot(propulsion.platform, frame.north));
    self[AutoPlatformRight] = scalar(space.dot(propulsion.platform, frame.east));
    self[AutoPlatformUp] = scalar(space.dot(propulsion.platform, frame.up));
    self[AutoPlatformPresent] = propulsion.platform_present;
    self[AutoBaseWalkSpeed] = scalar(propulsion.base_on_foot / 8.);
    self[AutoEffectiveForwardSpeed] = scalar((propulsion.forward - propulsion.base_on_foot) / 8.);
    self[AutoEffectiveSideSpeed] = scalar(propulsion.side / 8.);
    self[AutoLookRateLimit] = body.action_disabled(time()) ? 0.f : scalar(body.guard_raise > .15 ? shield_turn_speed : actor_turn_speed);
    self[AutoJumpCapacity] = unit.has(Capability::Jump) && values.effective(Value::MoveSpeed) > 0 &&
        footing && !body.step_target && !body.attached_to && body.sap_until <= time()
        ? scalar(values.effective(Value::JumpSpeed)) : 0.f;
    // A moving sprint cancels concealment. A crouched pilot must be able
    // to ask for that transition, including during a native route.
    self[AutoSprintCapacity] = !body.mount.traveling() && !body.water.swimming() &&
        body.water.mode != water::Mode::Wade && !body.step_target && !body.airborne &&
        body.weapon.phase == WeaponPhase::Idle && !body.action_disabled(time()) && self[AutoMaxStamina] > 0 &&
        (body.god || values.stamina() >= std::max(values.effective(Value::SprintDrain) * limits::step,
            body.sprinting ? 0. : values.effective(Value::MaxStamina) * .12))
        ? scalar(ground_propulsion(body, 1., true)) : 0.f;
    self[AutoSwimCapacity] = body.water.swimming() ? scalar(water_propulsion(body)) : 0.f;
    self[AutoFlyCapacity] = scalar(propulsion.air);
    self[AutoMounted] = body.mount.riding();
    self[AutoMountCasting] = body.mount.casting();
    self[AutoMountTime] = body.mount.casting() ? scalar(std::max(0.,
        double(body.mount.since + limits::mount_cast_ticks - std::min(stats_.ticks, body.mount.since + limits::mount_cast_ticks))) * limits::step) : 0.f;
    self[AutoMountAvailable] = mount_ready(body);
    const auto column = water_column(body.position);
    self[AutoWaterDepth] = column.present ? scalar(std::max(0., column.surface - space.height(body.position))) : 0.f;
    self[AutoBreath] = scalar(body.water.breath.remaining);
    self[AutoVehicle] = body.handle != pilot.handle;
    self[AutoSeat] = bool(body.attached_to);
    self[AutoWindup] = body.weapon.phase == WeaponPhase::Blade ? scalar(std::max(0., blade_windup(body.weapon) - body.weapon.elapsed)) : 0.f;
    self[AutoRecovery] = body.weapon.phase == WeaponPhase::Recover ? scalar(std::max(0., weapon_recovery(unit, attack) - body.weapon.elapsed)) : 0.f;
    self[AutoDraw] = scalar(body.weapon.elapsed);
    self[AutoGuard] = scalar(body.guard_raise);
    self[AutoDisabled] = scalar(std::max(0., std::max(body.sap_until, body.stagger_until) - time()));
    self[AutoRecoil] = scalar(std::max(0., body.hurt_until - time()));
    const auto &previous = body.autonomous_outcome;
    self[AutoLastLookYaw] = scalar(previous.look_yaw);
    self[AutoLastLookPitch] = scalar(previous.look_pitch);
    self[AutoLastMoveForward] = scalar(previous.move_forward);
    self[AutoLastMoveRight] = scalar(previous.move_right);
    self[AutoMeasuredYaw] = scalar(previous.yaw);
    self[AutoMeasuredPitch] = scalar(previous.pitch);
    self[AutoMeasuredForward] = scalar(previous.forward);
    self[AutoMeasuredRight] = scalar(previous.right);
    self[AutoMeasuredUp] = scalar(previous.up);
    self[AutoCommandAccepted] = previous.command_accepted;
    self[AutoLastWeapon] = scalar(previous.weapon);
    self[AutoLastTriggers] = scalar(previous.triggers);
    unsigned model = 0;
    if (const auto *learner = combat_ai_controller(pilot.faction); learner && learner->profile(pilot.base, model))
        self[AutoClass] = static_cast<float>(model);
    self[AutoFaction] = static_cast<float>(pilot.faction);
    self[AutoLifeSeedReal] = sample.input.observation[LifeSeed];
    self[AutoLifeSeedImag] = sample.input.observation[LifeSeedImaginary];
    for (unsigned trigger = 0; trigger < autonomous_triggers; ++trigger)
        self[AutoOutcomeBegin + trigger] = (previous.accepted_triggers & (1U << trigger)) != 0;
    self[AutoOutcomeBegin + autonomous_triggers] = scalar(previous.measured_tick ? (stats_.ticks - previous.measured_tick) * limits::step : 0.);
    self[AutoOutcomeBegin + autonomous_triggers + 1] = previous.weapon_accepted;
    // Physical neighborhood samples describe supports and blockers, never a
    // target, an aim solution, or a precomputed steering direction.
    const auto *controller=combat_ai_controller(pilot.faction);
    const bool local_probe=controller && controller->field_policy();
    unsigned terrain = AutoTerrainBegin;
    for (const double distance : {1., 4., 12.})
        for (unsigned direction = 0; direction < 8; ++direction) {
            // Field reads only the first forward pair here. A later
            // successful floor request may fill reserved clearance slots.
            // Keep other pairs and support flags zero for this policy.
            if(local_probe && (direction!=0 || distance!=1.))continue;
            const double angle = direction * std::numbers::pi / 4.;
            const auto at = space.offset(body.position, std::sin(angle) * distance, 0, std::cos(angle) * distance, body.yaw);
            const auto support = walking_surface(at, body.position, unit.radius);
            observation.typed.self.support[(terrain-AutoTerrainBegin)/2] = support.has_value();
            self[terrain++] = support ? scalar(space.height(*support) - space.height(body.position)) : 0.f;
            self[terrain++] = support && static_segment(body.position, *support, unit.radius);
        }
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot) {
        const unsigned offset = AutoAbilityBegin + slot * 8;
        self[offset] = scalar(std::max(0., body.ability_ready_at[slot] - time()));
        if (const auto *ability = class_ability(unit, slot)) {
            self[offset + 1] = scalar(ability->cost);
            self[offset + 2] = scalar(ability->range);
            self[offset + 3] = scalar(ability->radius);
            self[offset + 4] = class_ability_ready(body, slot, *ability);
        } else if (const auto *ability = extra_ability(unit, slot)) {
            self[offset + 1] = scalar(ability->mana_cost);
            self[offset + 2] = scalar(ability->reach(values));
            self[offset + 4] = extra_ability_ready(body, slot, *ability);
        }
    }
    self[AutoAbilityBegin + 24] = scalar(body.cooldown);
    self[AutoAbilityBegin + 25] = static_cast<float>(body.weapon.phase);
    self[AutoAbilityBegin + 26] = static_cast<float>(style);
    self[AutoAbilityBegin + 27] = scalar(attack.reach(values));
    self[AutoAbilityBegin + 28] = scalar(attack.minimum_range);
    self[AutoAbilityBegin + 29] = scalar(attack.flight_speed);
    self[AutoAbilityBegin + 30] = scalar(attack.mana_cost);
    self[AutoAbilityBegin + 31] = scalar(std::max(0., body.secondary_ready_at - time()));
    self[AutoAbilityBegin + 32] = static_cast<float>(unit.capabilities);
    self[AutoAbilityBegin + 33] = unit.mechanical;
    self[AutoAbilityBegin + 34] = scalar(unit.radius);
    self[AutoAbilityBegin + 35] = observe_combat_duration(body);
    self[AutoAbilityBegin + 36] = scalar(body.combat_rune_hold_until > time() ? body.combat_rune_hold_until - time() : 0.);
    self[AutoAbilityBegin + 37] = body.path_failed;
    self[AutoAbilityBegin + 38] = body.awaiting_route;
    if(local_probe) {
        const bool automatic=body.weapon.phase==WeaponPhase::Charge && body.weapon.quick_cast;
        self[field::quick_cast]=automatic;
        self[field::quick_remaining]=automatic?scalar(std::max(0.,attack.minimum_charge-body.weapon.elapsed)):0.f;
    }
    const auto permit = [&](Intent intent, bool allowed) {
        const auto index = static_cast<unsigned>(intent);
        if (allowed && index < autonomous_weapons)
            observation.weapon_mask |= 1U << index;
    };
    const bool idle = body.weapon.phase == WeaponPhase::Idle;
    const bool ready = idle && body.cooldown <= limits::step && !body.action_disabled(time()) &&
        body.guard_raise <= .4 && body.guard_broken_until <= time();
    const bool mana = body.god || attack.mana_cost <= 0 || values.mana() >= attack.mana_cost;
    permit(Intent::Primary, ready && mana && attack.mode != AttackMode::None);
    permit(Intent::Quick, ready && mana && style == WeaponStyle::Focus);
    permit(Intent::Heal, ready && mana && style == WeaponStyle::Staff);
    permit(Intent::Bombard, ready && mana && style == WeaponStyle::Siege);
    permit(Intent::Thrust, ready && mana && attack.mode == AttackMode::Melee &&
        values.stamina() >= 9 && attack.melee_action == MeleeAction::Slash);
    permit(Intent::Ward, idle && ward_ready(body, attack));
    permit(Intent::Rune, unit.has(Capability::Rune) && combat_rune_ready(body) && body.combat_rune_hold_until <= time());
    permit(Intent::Secondary, unit.has(Capability::Judgment) && judgment_ready(body));
    // Only entering stealth requires support. Movement resolves the new sprint
    // request before set_sneak rechecks the resulting state at admission.
    const bool stealth = unit.has(Capability::Sneak) && !body.action_disabled(time()) && idle;
    const bool enter_stealth = stealth && !body.sneaking && !body.airborne && actor_supported(body);
    permit(Intent::Sneak, (stealth && body.sneaking) || (enter_stealth && !body.sneak_vanish_ready &&
        !body.combat_state.active(stats_.ticks) && body.sneak_ready_at <= time()));
    permit(Intent::Vanish, enter_stealth && body.sneak_vanish_ready);
    const bool preparing = body.weapon.phase == WeaponPhase::Draw || body.weapon.phase == WeaponPhase::Load || body.weapon.phase == WeaponPhase::Charge;
    permit(Intent::Release, preparing || body.combat_rune_hold_until > time());
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot)
        permit(static_cast<Intent>(static_cast<unsigned>(Intent::RightBumper) + slot), self[AutoAbilityBegin + slot * 8 + 4] != 0);
    observation.trigger_mask = 0;
    const auto trigger = [&](AutonomousTrigger button, bool allowed) {
        if (allowed) observation.trigger_mask |= 1U << button;
    };
    trigger(AutoJump, self[AutoJumpCapacity] > 0 || body.water.swimming());
    trigger(AutoSprint, self[AutoSprintCapacity] > 0);
    trigger(AutoGuardButton, unit.has(Capability::Shield) && !body.action_disabled(time()) &&
        body.guard_broken_until <= time() && values.stamina() > 1);
    trigger(AutoUse, !body.action_disabled(time()));
    trigger(AutoRelease, preparing || body.combat_rune_hold_until > time());
    trigger(AutoMount, body.mount.traveling() || self[AutoMountAvailable] != 0);
    trigger(AutoDismount, body.mount.traveling());
    trigger(AutoFollowRoute, !body.attached_to && unit.has(Capability::Move));
    trigger(AutoPrimary, observation.weapon_mask & (1U << static_cast<unsigned>(Intent::Primary)));
    trigger(AutoSecondary, observation.weapon_mask & (1U << static_cast<unsigned>(secondary_intent(unit))));
    trigger(AutoQuick, observation.weapon_mask & (1U << static_cast<unsigned>(Intent::Quick)));
    for (unsigned slot = 0; slot < extra_ability_slots; ++slot)
        trigger(static_cast<AutonomousTrigger>(AutoRightBumper + slot), self[AutoAbilityBegin + slot * 8 + 4] != 0);

    observe_typed_body(pilot,body,sample);
    // Contact memory stores raw observed poses. Re-project it in the physical
    // observer frame rather than copying legacy aim/alignment encoder columns.
    const bool typed_model=controller && controller->weight_set()==WeightSet::AutonomousTypedClocked;
    std::span<std::uint64_t> stable_slots;
    if(local_probe)body.combat_search.motion.resize(autonomous_actor_rows);
    if(typed_model) {
        auto &slots=autonomous_scenes_[pilot.handle.ref].typed_actor_slots;
        slots.resize(autonomous_actor_rows);stable_slots=slots;
        std::array<std::uint64_t,autonomous_actor_rows> admitted{};
        for(unsigned slot=0;slot<std::min<unsigned>(autonomous_actor_rows,body.combat_contacts.size());++slot) {
            const auto &r=body.combat_contacts[slot];if(r.ref!=pilot.handle.ref && !r.confirmed_dead) admitted[slot]=r.ref;
        }
        typed_retain_slots(stable_slots,admitted);
    }
    for (unsigned slot = 0; slot < std::min<unsigned>(autonomous_actor_rows, body.combat_contacts.size()); ++slot) {
        auto &record = body.combat_contacts[slot];
        if (!record.ref || record.ref == pilot.handle.ref || record.confirmed_dead)
            continue;
        const unsigned index=typed_model?typed_bind_slot(stable_slots,record.ref):slot;
        auto &row = observation.objects[index];
        if (record.last_seen == stats_.ticks)
            if (const auto *contact = inspect(resolve(record.ref))) {
                auto &seen = record.physical_values;
                const auto &definition = catalog_.units.at(contact->base);
                const auto &weapon = catalog_.attacks.at(definition.attack);
                record.typed_physical = observe_typed_actor(*contact,definition,weapon,stats_.ticks);
                seen[AutoHealthFraction] = scalar(contact->values.health() / std::max(1., contact->values.effective(Value::MaxHealth)));
                seen[AutoHealthCapacity] = scalar(contact->values.effective(Value::MaxHealth));
                seen[AutoRadius] = scalar(definition.radius);
                seen[AutoReach] = scalar(weapon.reach(contact->values));
                seen[AutoGuardRaised] = scalar(contact->guard_raise);
                seen[AutoDrawing] = scalar(contact->weapon.elapsed);
                seen[AutoWindupLeft] = contact->weapon.phase == WeaponPhase::Blade ? scalar(std::max(0., blade_windup(contact->weapon) - contact->weapon.elapsed)) : 0.f;
                seen[AutoRecoveryLeft] = contact->weapon.phase == WeaponPhase::Recover ? scalar(std::max(0., weapon_recovery(definition, weapon) - contact->weapon.elapsed)) : 0.f;
                seen[AutoAirborne] = contact->airborne;
                seen[AutoMountedContact] = contact->mount.riding();
                unsigned contact_class = 0;
                seen[AutoClassId] = combat_ai_controller(pilot.faction)->profile(contact->base, contact_class) ? static_cast<float>(contact_class + 1) : 0.f;
                seen[AutoWeaponKind] = static_cast<float>(weapon_style(definition, weapon));
                seen[AutoFacingPitch] = scalar(contact->facing_pitch);
                seen[AutoStateBegin] = static_cast<float>(definition.capabilities);
                seen[AutoStateBegin + 1] = definition.mechanical;
                seen[AutoStateBegin + 2] = static_cast<float>(contact->weapon.phase);
                seen[AutoStateBegin + 3] = scalar(contact->cooldown);
                seen[AutoStateBegin + 4] = scalar(contact->values.stamina());
                seen[AutoStateBegin + 5] = contact->mount.casting();
                seen[AutoStateBegin + 6] = observe_combat_duration(*contact);
                seen[AutoStateBegin + 7] = contact->sneaking;
                seen[AutoStateBegin + 8] = scalar(std::max(1.9, definition.radius * 2));
                seen[AutoStateBegin + 9] = scalar(std::max(0., std::max(contact->sap_until, contact->stagger_until) - time()));
                seen[AutoStateBegin + 10] = scalar(std::max(0., contact->hurt_until - time()));
                seen[AutoStateBegin + 11] = scalar(std::max(0., contact->guard_broken_until - time()));
                seen[AutoStateBegin + 12] = contact->ward_active(time()) ? scalar(contact->ward_health) : 0.f;
                seen[AutoOccupied] = bool(contact->driver);
            }
        row = record.physical_values;
        sample.autonomous_ids[index] = record.ref;
        row[AutoPresent] = 1;
        row[AutoKind] = static_cast<float>(AutonomousObjectKind::Actor);
        row[AutoIdLow] = static_cast<float>(record.ref & 0xffffU) / 65536.f;
        row[AutoIdHigh] = static_cast<float>((record.ref >> 16) & 0xffffU) / 65536.f;
        row[AutoAge] = scalar((stats_.ticks - record.last_seen) * limits::step);
        row[AutoRelation] = static_cast<float>(relation(pilot.faction, record.faction));
        row[AutoVisible] = record.last_seen == stats_.ticks;
        if(local_probe) {
            row[field::ContactHeight]=scalar(space.height(record.point)-space.height(body.position));
            row[field::AcquiredSeconds]=scalar((stats_.ticks-record.first_seen)*limits::step);
        }
        row[AutoDistance] = scalar(space.dist(body.position, record.point));
        const bool direction = !space.spherical() || row[AutoDistance] < std::numbers::pi * space.radius() - 1e-5;
        auto &typed=observation.typed.objects[index];typed=record.typed_physical;
        typed.identity=record.ref;typed.direction_known=direction;
        typed.velocity_known=typed.velocity_known && direction;
        typed.current_goal=autonomous_goal(pilot.handle)==record.ref;
        typed.current_focus=body.autonomous_outcome.focus==record.ref;
        if (direction) {
            const auto relative = space.log(body.position, record.point);
            row[AutoRight] = scalar(space.dot(relative, frame.east));
            row[AutoForward] = scalar(space.dot(relative, frame.north));
            row[AutoUp] = scalar(space.dot(relative, frame.up));
            const auto velocity = space.transport(record.point, body.position, record.velocity);
            row[AutoObjectVelocityRight] = scalar(space.dot(velocity, frame.east));
            row[AutoObjectVelocityForward] = scalar(space.dot(velocity, frame.north));
            row[AutoObjectVelocityUp] = scalar(space.dot(velocity, frame.up));
            if(local_probe && row[AutoVisible] && typed.velocity_known)
                observe_field_motion(body.combat_search.motion[index],record,row,space,body.position,frame);
            const auto facing = space.transport(record.point, body.position, record.facing);
            row[AutoFacingYaw] = scalar(std::atan2(space.dot(facing, frame.east), space.dot(facing, frame.north)));
        }
        row[AutoFocusEligible] = row[AutoVisible];
        row[AutoGoalEligible] = row[AutoVisible];
    }
}

void World::apply_autonomous_action(Actor &body, const combat_ai::Choice &choice) {
    using namespace combat_ai;
    if (!choice.autonomous || !body.facing_requested || body.action_disabled(time()))
        return;
    const auto &command = *choice.autonomous;
    auto &outcome = body.autonomous_outcome;
    const auto &unit = catalog_.units.at(body.base);
    std::array<bool, static_cast<unsigned>(Intent::Count)> requests{};
    if (command.weapon < autonomous_weapons)
        requests[command.weapon] = true;
    for(unsigned i=0;i<typed_extra_intents.size();++i)
        if(command.semantic_requests&(1U<<(autonomous_triggers+i))) requests[static_cast<unsigned>(typed_extra_intents[i])]=true;
    const auto request = [&](AutonomousTrigger button, Intent intent) {
        if (command.pressed(button)) requests[static_cast<unsigned>(intent)] = true;
    };
    request(AutoPrimary, Intent::Primary);
    request(AutoQuick, Intent::Quick);
    request(AutoRelease, Intent::Release);
    request(AutoRightBumper, Intent::RightBumper);
    request(AutoLeftBumper, Intent::LeftBumper);
    request(AutoBothBumpers, Intent::BothBumpers);
    const auto secondary_button = secondary_intent(unit);
    request(AutoSecondary, secondary_button);
    if (command.pressed(AutoDismount) && body.mount.traveling()) {
        dismount(body, true, &choice);
        outcome.accepted_triggers |= 1U << AutoDismount;
    }
    // Mount toggles. Resolve an explicit dismount only once, even if the
    // mount state changed while inference was in flight.
    if (command.pressed(AutoMount) && !command.pressed(AutoDismount)) {
        const bool moving = body.moving;
        body.moving = std::hypot(body.autonomous_motion[0], body.autonomous_motion[1]) > 1e-9;
        if (use_mount(body.handle, &choice))
            outcome.accepted_triggers |= 1U << AutoMount;
        body.moving = moving;
    }
    const auto accepted = [&](Intent intent, bool succeeded) {
        if (!succeeded) return;
        outcome.weapon_accepted |= command.weapon == static_cast<unsigned>(intent);
        for(unsigned i=0;i<typed_extra_intents.size();++i)
            if(intent==typed_extra_intents[i] && (command.semantic_requests&(1U<<(autonomous_triggers+i))))
                outcome.accepted_semantic_requests|=1U<<(autonomous_triggers+i);
        const auto receipt = [&](AutonomousTrigger button) {
            if (command.pressed(button)) outcome.accepted_triggers |= 1U << button;
        };
        if (intent == secondary_button) receipt(AutoSecondary);
        switch (intent) {
        case Intent::Primary: receipt(AutoPrimary); break;
        case Intent::Quick: receipt(AutoQuick); break;
        case Intent::Release: receipt(AutoRelease); break;
        case Intent::RightBumper: receipt(AutoRightBumper); break;
        case Intent::LeftBumper: receipt(AutoLeftBumper); break;
        case Intent::BothBumpers: receipt(AutoBothBumpers); break;
        default: break;
        }
    };
    // These are independently requested native buttons. Native timing/resource
    // admission resolves simultaneous commands; no opportunity policy chooses one.
    for (const auto intent : {Intent::Primary, Intent::Quick, Intent::Heal, Intent::Bombard, Intent::Thrust,
                              Intent::Ward, Intent::Rune, Intent::Release, Intent::Secondary,
                              Intent::Sneak, Intent::Vanish, Intent::RightBumper, Intent::LeftBumper, Intent::BothBumpers}) {
        if (!requests[static_cast<unsigned>(intent)])
            continue;
        if (interrupt_mount_for_action(body, &choice))
            break;
        bool succeeded = false;
        switch (intent) {
        case Intent::Primary: case Intent::Quick: case Intent::Heal: case Intent::Bombard: case Intent::Thrust:
            succeeded = attack(body, {}, false, true, intent, true);
            break;
        case Intent::Ward: succeeded = secondary(body, {}, true); break;
        case Intent::Secondary: {
            const auto result = cast_judgment(body, {}, true, false);
            succeeded = result != JudgmentResult::Rejected;
            if (result == JudgmentResult::Miss)
                penalize_combat_miss(combat_credit(body), .025f);
            break;
        }
        case Intent::Rune:
            if (unit.has(Capability::Rune) && body.combat_rune_hold_until <= time() && combat_rune_ready(body)) {
                body.combat_rune_hold_until = time() + combat_number(catalog_, "rune.combat_hold", 3.);
                succeeded = true;
            }
            break;
        case Intent::Release:
            if (body.combat_rune_hold_until > time()) {
                body.combat_rune_hold_until = 0;
                succeeded = combat_rune_ready(body) && secondary(body, {}, true);
            }
            break; // Charged weapon release belongs to advance_weapon.
        case Intent::Sneak: succeeded = secondary(body, {}, false); break;
        case Intent::Vanish: succeeded = body.sneak_vanish_ready && set_sneak(body, true); break;
        case Intent::RightBumper: case Intent::LeftBumper: case Intent::BothBumpers:
            succeeded = cast_extra_ability(body, static_cast<unsigned>(intent) - first_ability_action,
                                           resolve(command.focus_id), false);
            break;
        default: break;
        }
        accepted(intent, succeeded);
    }
}

void World::record_autonomous_motion(Actor &body, h3::Vec previous, double yaw, double pitch) {
    if (!autonomous_policy(body.handle))
        return;
    auto &outcome = body.autonomous_outcome;
    if (!outcome.command_tick) return; // No command interval exists before the first decision.
    const auto &space = terrain_.space();
    const auto frame = space.frame(previous, yaw);
    const auto displacement = space.log(previous, body.position);
    outcome.yaw += std::remainder(body.yaw - space.transport_yaw(previous, body.position, yaw), tau);
    outcome.pitch += body.facing_pitch - pitch;
    outcome.forward += space.dot(displacement, frame.north);
    outcome.right += space.dot(displacement, frame.east);
    outcome.up += space.dot(displacement, frame.up);
    outcome.measured_tick = stats_.ticks;
}
} // namespace curved
