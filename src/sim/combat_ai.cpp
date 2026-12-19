#include "sim/world.hpp"
#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/field_feedback.hpp"
#include "sim/field_floor.hpp"
#include "sim/route_target.hpp"
#include "sim/weapon.hpp"
#include <bit>
#include <cmath>
#include <numbers>
#include <utility>

namespace curved {
namespace {
using combat_ai::Intent;

void apply_search(Actor &actor,const combat_ai::PerceptionDecision &decision,std::uint64_t tick) {
    auto &search=actor.combat_search;
    search.requested=combat_ai::decode_search_controls(decision.search,search.requested);
    search.decision_tick=tick;
    search.pending=true;
    apply_contact_releases(actor,decision);
}

float fraction(double amount, double maximum) {
    return static_cast<float>(std::clamp(amount / std::max(1e-6, maximum), -1., 1.));
}

float health(const Actor &actor) { return fraction(actor.values.health(), actor.values.effective(Value::MaxHealth)); }

float life_seed(std::uint32_t match_seed, RefId ref) {
    // The low word is assigned once per spawn. The world epoch varies between replays.
    auto bits = static_cast<std::uint32_t>(ref) + (match_seed ^ 0x9e3779b9U);
    bits = (bits ^ (bits >> 16)) * 0x7feb352dU;
    bits = (bits ^ (bits >> 15)) * 0x846ca68bU;
    bits ^= bits >> 16;
    return static_cast<float>(bits >> 8) * (1.f / 8388608.f) - 1.f;
}

float life_seed_imaginary(std::uint32_t match_seed, RefId ref) {
    // Mix a second sample from the map seed and spawn serial, independent of the world epoch.
    auto bits = (std::uint64_t{match_seed} << 32 | static_cast<std::uint32_t>(ref)) + 0x9e3779b97f4a7c15ULL;
    bits = (bits ^ (bits >> 30)) * 0xbf58476d1ce4e5b9ULL;
    bits = (bits ^ (bits >> 27)) * 0x94d049bb133111ebULL;
    bits ^= bits >> 31;
    return static_cast<float>(bits >> 40) * (1.f / 8388608.f) - 1.f;
}

bool moving_intent(Intent intent) {
    return intent == Intent::Close || intent == Intent::Left || intent == Intent::Right ||
           intent == Intent::Backstep || intent == Intent::Sprint || intent == Intent::Thrust || intent == Intent::Sneak;
}

bool may_choose_combat(const Actor &actor, bool autonomous = false) {
    return !actor.combat_ai_suspended && (autonomous || actor.combat_objective.duty != CombatDuty::Carry);
}

bool may_override_route(const h3::Space &space, const Actor &actor) {
    const auto &order = actor.tactical_order;
    return !actor.manual_intent && !actor.duty.site &&
           (!order || (order->combat == TacticalOrder::Combat::Adaptive &&
                       (!order->hold_position || space.dist(actor.position, order->destination) <= 2.5)));
}

double order_contact(const h3::Space &space, const Actor &actor) {
    const auto &order = actor.tactical_order;
    const double limit = order ? order->contact_limit(space, actor.position) : 0.;
    return limit > 0 ? limit : 60.;
}

void encode_actor(combat_ai::Observation &x, const Actor &actor, const h3::Space &space, std::uint64_t tick,
                  bool taking_cover) {
    const auto &values = actor.values;
    const double now = tick * limits::step;
    const auto frame = space.frame(actor.position, actor.yaw);
    x[0] = health(actor);
    if (const auto resource = values.ability_pool()) {
        const auto &pool = pool_values[static_cast<unsigned>(*resource)];
        x[combat_ai::AbilityResourceFraction] = fraction(values.effective(pool.current), values.effective(pool.capacity));
    }
    x[2] = fraction(values.stamina(), values.effective(Value::MaxStamina));
    x[3] = fraction(values.morale, 1.25);
    x[4] = fraction(values.velocity, 8);
    x[5] = fraction(space.dot(actor.velocity_tangent, frame.east), 8);
    x[6] = fraction(space.dot(actor.velocity_tangent, frame.north), 8);
    x[7] = fraction(actor.vertical_speed, 10);
    x[8] = fraction(actor.cooldown, 3);
    x[9] = fraction(actor.weapon.elapsed, 1);
    x[10] = fraction(std::max(0., actor.secondary_ready_at - now), 4);
    x[11] = fraction(std::max(0., std::max(actor.stagger_until, actor.sap_until) - now), 1);
    x[12] = static_cast<float>(actor.guard_raise);
    x[13] = actor.airborne;
    x[14] = actor.sprinting;
    x[15] = actor.sneaking;
    x[16] = actor.sneak_vanish_ready;
    x[17] = taking_cover ? fraction(actor.sneak_cover_until - tick, 30) : 0;
    x[18] = actor.ward_active(now) ? fraction(actor.ward_health, 60) : 0;
    x[19] = actor.aegis && actor.aegis->until > now ? fraction(actor.aegis->health, aegis_health) : 0;
    x[20 + static_cast<unsigned>(actor.weapon.phase)] = 1;
}

double signed_bearing(const h3::Space &space, const Actor &from, h3::Vec to) {
    const auto ray = space.log(from.position, to);
    const auto frame = space.frame(from.position, from.yaw);
    return std::atan2(space.dot(ray, frame.east), space.dot(ray, frame.north));
}
} // namespace

void World::attach_combat_ai(combat_ai::Learner *learner, const std::optional<combat_ai::FactionModes> &modes) {
    FactionLearners learners{};
    combat_ai::FactionModes selected{};
    if (learner) {
        for (unsigned faction = 0; faction < faction_count(); ++faction) {
            selected[faction] = modes ? (*modes)[faction] : learner->mode(static_cast<int>(faction));
            if (!modes || selected[faction] != combat_ai::Mode::Off)
                learners[faction] = learner;
        }
    }
    attach_combat_ai_impl(learners, selected, modes.has_value());
    // The single-learner API borrows its pointer; callers may destroy the
    // previous learner as soon as it is replaced. Session-managed multi-model
    // attachments keep their retired learners alive for delayed rewards.
    std::erase_if(combat_learner_history_, [learner](const auto *entry) { return entry != learner; });
}

void World::attach_combat_ai(const FactionLearners &learners, const combat_ai::FactionModes &modes) {
    attach_combat_ai_impl(learners, modes, true);
}

void World::attach_combat_ai_impl(const FactionLearners &learners, const combat_ai::FactionModes &modes, bool configure) {
    const auto previous = combat_faction_learners_;
    auto *previous_primary = combat_ai_;
    combat_ai::FactionModes before{};
    for (unsigned faction = 0; faction < faction_count(); ++faction)
        before[faction] = combat_mode(faction);
    for (auto body : entities_.live())
        if (const auto *actor = entities_.get(body); actor && valid_faction(actor->faction) &&
            (previous[actor->faction] != learners[actor->faction] || before[actor->faction] != modes[actor->faction]))
            if (auto *old = previous[actor->faction]) {
                old->interrupt(body.ref);
                old->inspect_actor(0);
            }

    combat_faction_learners_ = learners;
    combat_active_learners_.clear();
    for (unsigned faction = 0; faction < faction_count(); ++faction) {
        auto *learner = combat_faction_learners_[faction];
        if (!learner || (configure && modes[faction] == combat_ai::Mode::Off)) {
            combat_faction_learners_[faction] = nullptr;
            continue;
        }
        if (std::ranges::find(combat_active_learners_, learner) == combat_active_learners_.end())
            combat_active_learners_.push_back(learner);
    }
    for (auto *learner : combat_active_learners_) {
        combat_ai::FactionModes own{};
        for (unsigned faction = 0; faction < faction_count(); ++faction)
            if (combat_faction_learners_[faction] == learner)
                own[faction] = modes[faction];
        const bool fresh = std::ranges::find(combat_learner_history_, learner) == combat_learner_history_.end();
        if (configure)
            learner->configure_factions(own, fresh);
        learner->set_fast_forward(fast_forward_);
        if (fresh)
            combat_learner_history_.push_back(learner);
    }
    combat_ai_ = combat_active_learners_.empty() ? nullptr : combat_active_learners_.front();
    if (combat_ai_ != previous_primary) {
        sight_pending_ = sight_prepared_ = false;
        // Resolved sight belongs to the battlefield. Keep it through a model
        // swap so visible enemies remain available on the next decision.
        if (!adaptive_combat())
            for (auto &contacts : combat_sight_)
                contacts.clear();
    }
    for (auto body : entities_.live())
        if (auto *actor = entities_.get(body); actor && valid_faction(actor->faction) &&
            actor->controller != Controller::Player &&
            (previous[actor->faction] != combat_faction_learners_[actor->faction] ||
             before[actor->faction] != combat_mode(actor->faction))) {
            actor->combat_look.reset();
            actor->combat_terrain.reset();
            actor->combat_rune_hold_until = 0;
            actor->combat_search.decision_tick = 0;
            actor->combat_rotation_request = 0;
            actor->combat_rotation_credit = {};
            actor->combat_objective_credit = {};
            actor->combat_travel = {};
            actor->combat_mount_retry.reset();
            forget_autonomous_scene(body.ref);
            actor->autonomous_choice_tick = 0;
            actor->autonomous_outcome = {};
            actor->autonomous_motion = {};
            actor->facing_requested = false;
            if (actor->weapon.policy_aimed || (combat_policy_owns(*actor) && actor->weapon.phase != WeaponPhase::Recover))
                actor->weapon = {};
        }
}

void World::forget_combat_ai(combat_ai::Learner *learner) {
    if (std::ranges::find(combat_active_learners_, learner) == combat_active_learners_.end())
        std::erase(combat_learner_history_, learner);
}

combat_ai::Learner *World::combat_ai_controller(int faction) const {
    return valid_faction(faction) ? combat_faction_learners_[faction] : nullptr;
}

combat_ai::Learner *World::combat_ai_controller(Handle body) const {
    const auto *actor = inspect(body);
    return actor ? combat_ai_controller(actor->faction) : nullptr;
}

combat_ai::Learner *World::combat_credit_controller(combat_ai::Credit credit) const {
    if (credit)
        for (auto *learner : combat_learner_history_)
            if (learner->owns(credit))
                return learner;
    return nullptr;
}

bool World::adaptive_combat() const {
    return combat_ai_ && combat_ai_->mode() != combat_ai::Mode::Off;
}

bool World::adaptive_combat(int faction) const {
    return combat_mode(faction) != combat_ai::Mode::Off;
}

combat_ai::Mode World::combat_mode(int faction) const {
    const auto *learner = combat_ai_controller(faction);
    return learner ? learner->mode(faction) : combat_ai::Mode::Off;
}

const combat_ai::Profile *World::combat_profile(const Actor &actor, unsigned &model) const {
    const auto *learner = combat_ai_controller(actor.faction);
    const auto control = learner && learner->autonomous() ? combat_control_body(actor.handle) : CombatControlBody{actor.handle, actor.handle};
    const auto *pilot = inspect(control.pilot);
    const auto *body = inspect(control.body);
    return learner && adaptive_combat(actor.faction) && pilot && pilot->ai && pilot->role == ActorRole::Field &&
           pilot->controller == Controller::SquadAI && body && body->controller != Controller::Player
        ? learner->profile(pilot->base, model) : nullptr;
}

bool World::combat_policy_owns(const Actor &actor) const {
    unsigned model;
    return combat_profile(actor, model) != nullptr;
}

void World::set_combat_objective(Handle body, CombatObjective objective) {
    if (auto *actor = entities_.get(body)) {
        if (objective.duty != CombatDuty::None && !terrain_.valid_position(objective.point))
            return;
        if (actor->combat_objective.duty != objective.duty || (objective.duty != CombatDuty::None &&
            terrain_.space().dist(actor->combat_objective.point, objective.point) > 28.))
            actor->combat_objective_credit = {};
        actor->combat_objective = objective;
        auto &travel = actor->combat_travel;
        if (objective.duty == CombatDuty::None)
            travel = {};
        else if (!travel.active || terrain_.space().dist(travel.goal, objective.point) > 2.)
            travel = {.goal = objective.point, .active = true, .since = stats_.ticks,
                      .closest = terrain_.space().dist(terrain_.space().ground(actor->position),
                                                      terrain_.space().ground(objective.point))};
    }
}

void World::set_combat_rotation(Handle body, CombatRotation rotation) {
    if (auto *actor = entities_.get(body)) {
        if (actor->combat_rotation.site != rotation.site) {
            actor->combat_rotation_request = 0;
            actor->combat_rotation_credit = {};
            actor->combat_rotation_reconsider = 0;
        }
        actor->combat_rotation = rotation;
    }
}

std::optional<combat_ai::Credit> World::take_combat_rotation(Handle body, unsigned site) {
    auto *actor = entities_.get(body);
    if (!actor || !adaptive_combat(actor->faction) || !site || actor->combat_rotation_request != site ||
        stats_.ticks - actor->combat_rotation_tick > 210)
        return {};
    actor->combat_rotation_request = 0;
    return actor->combat_rotation_credit;
}

void World::record_combat_rotation(Handle actor) {
    if (auto *learner = combat_ai_controller(actor))
        learner->note_rotation();
}

combat_ai::Credit World::objective_credit(Handle body) const {
    const auto *actor = inspect(body);
    if (!actor || !adaptive_combat(actor->faction) || actor->controller == Controller::Player)
        return {};
    if (autonomous_policy(body)) {
        const auto control = combat_control_body(body);
        if (const auto goal = autonomous_goal_credit(control.pilot))
            return goal;
        const auto *choice = combat_ai_controller(actor->faction)->last_choice(control.pilot.ref);
        return choice && choice->credit && stats_.ticks - choice->tick <= 90 ? choice->credit : combat_ai::Credit{};
    }
    if (actor->role != ActorRole::Field)
        return {};
    const auto *choice = combat_ai_controller(actor->faction)->last_choice(body.ref);
    return choice && choice->credit && !choice->credit.rotation() && stats_.ticks - choice->tick <= 90
               ? choice->credit : actor->combat_objective_credit;
}

void World::reward_objective(combat_ai::Credit credit, float value) {
    if (auto *learner = combat_credit_controller(credit))
        learner->reward_objective(credit, value);
}

void World::reward_objective_pool(std::span<const combat_ai::Credit> contributors, float value,
                                  std::span<const Actor *const> present) {
    if (combat_learner_history_.empty())
        return;
    const auto count = std::count_if(contributors.begin(), contributors.end(),
                                     [&](auto credit) { return combat_credit_controller(credit) != nullptr; });
    if (count) {
        const float share = value / static_cast<float>(count);
        for (auto credit : contributors) {
            auto *learner = combat_credit_controller(credit);
            if (!learner) continue;
            float retained = share;
            // A capture rewards both the choice of destination and the physical
            // controls of a contributor still holding this post when it scores.
            if (credit.rotation() && combat_ai::autonomous_family(learner->weight_set()) &&
                std::ranges::any_of(present, [&](const Actor *body) { return body->handle.ref == credit.source; })) {
                const auto *choice = learner->last_choice(credit.source);
                if (choice && choice->credit && choice->autonomous && stats_.ticks - choice->tick <= 3 &&
                    learner->reward(choice->credit, share * .5f))
                    retained = share * .5f;
            }
            learner->reward_objective(credit, retained);
        }
    }
}

void World::suspend_combat_ai(Handle handle, bool suspended) {
    if (auto *actor = entities_.get(handle); actor && actor->combat_ai_suspended != suspended) {
        actor->combat_ai_suspended = suspended;
        if (suspended)
            actor->combat_rune_hold_until = 0;
        if (suspended && actor->weapon.policy_aimed && actor->weapon.phase != WeaponPhase::Recover)
            actor->weapon = {};
        if (suspended)
            if (auto *learner = combat_ai_controller(actor->faction))
                learner->interrupt(handle.ref);
    }
}

const combat_ai::Choice *World::combat_choice(const Actor &actor) const {
    const auto *learner = combat_ai_controller(actor.faction);
    const bool autonomous = learner && learner->autonomous();
    const auto control = autonomous ? combat_control_body(actor.handle) : CombatControlBody{actor.handle, actor.handle};
    const auto *pilot = inspect(control.pilot);
    if (!ai || !pilot || (!combat && !(learner && learner->field_policy() && autonomous_match_context_ &&
            autonomous_match_context_(pilot->handle).staging)) ||
        !combat_policy_owns(actor) || !may_choose_combat(*pilot, autonomous) ||
        !may_choose_combat(actor, autonomous))
        return nullptr;
    return learner->choice(control.pilot.ref, stats_.ticks);
}

combat_ai::Credit World::combat_credit(const Actor &actor) const {
    if (const auto *choice = combat_choice(actor)) {
        auto credit = choice->credit;
        if (credit.rotation())
            return {};
        const auto control = combat_control_body(actor.handle);
        credit.source = choice->autonomous && control ? control.pilot.ref : actor.handle.ref;
        if (actor.combat_look && actor.combat_look->credit.model == credit.model &&
            stats_.ticks - actor.combat_look->changed < 60)
            credit.aim_serial = actor.combat_look->credit.serial;
        const auto &objective = actor.combat_objective;
        if (!choice->autonomous && objective.duty != CombatDuty::None)
            credit.impact_scale = terrain_.space().dist(actor.position, objective.point) <= 28. ? .85f : .32f;
        return credit;
    }
    return {};
}

bool World::combat_reward(combat_ai::Credit credit, float amount) {
    if (auto *learner = combat_credit_controller(credit))
        return learner->reward(credit, amount);
    return false;
}

void World::prepare_combat_sight(std::span<const Handle> handles) {
    ScopedNativeTiming timing(stats_.cpu.combat_sight_prepare);
    using namespace combat_ai;
    sight_refreshes_this_tick_ = 0;
    // Retire a fraction of stale contacts each tick to avoid a periodic sweep.
    std::erase_if(combat_sight_[stats_.ticks % sight_refresh_ticks], [tick = stats_.ticks](const auto &entry) {
        const auto &contact = entry.second;
        return tick - std::max({contact.requested, contact.gpu_tick, contact.last_clear_tick}) > contact_life;
    });
    const bool batched = gpu_combat_sight_available();
    sight_prepared_ = true;
    combat_observers_.resize(std::max(combat_observers_.size(), handles.size()));
    combat_observer_count_ = 0;
    for (const auto handle : handles) {
        if ((stats_.ticks + static_cast<std::uint32_t>(handle.ref)) % decision_ticks != 0)
            continue;
        auto *actor = entities_.get(handle);
        const auto *learner = actor ? combat_ai_controller(actor->faction) : nullptr;
        const bool autonomous = learner && learner->autonomous();
        const auto control = autonomous ? combat_control_body(handle) : CombatControlBody{handle, handle};
        if (autonomous && control.pilot != handle)
            continue; // One recurrent decision belongs to the stable pilot.
        auto *body = entities_.get(control.body);
        if (!actor || !body || !ai ||
            (!combat && !(learner && learner->field_policy() && autonomous_match_context_ &&
                          autonomous_match_context_(handle).staging)) ||
            !may_choose_combat(*actor, autonomous) || !may_choose_combat(*body, autonomous)) {
            if (actor)
                if (auto *learner = combat_ai_controller(actor->faction))
                    learner->interrupt(handle.ref);
            continue;
        }
        unsigned model = 0;
        const auto *profile = combat_profile(*actor, model);
        if (!profile) {
            if (auto *learner = combat_ai_controller(actor->faction))
                learner->interrupt(handle.ref);
            continue;
        }
        const auto &unit = catalog_.units.at(body->base);
        const auto &attack_def = catalog_.attacks.at(unit.attack);
        const double reach = attack_def.reach(body->values);
        auto &observer = combat_observers_[combat_observer_count_++];
        observer.actor = body;
        observer.pilot = handle;
        observer.profile = profile;
        observer.model = model;
        observer.reach = reach;
        observer.prepared = batched;
        if (observer.prepared)
            collect_combat_contacts(*body, reach, observer.neighbors);
    }
    submit_combat_sight();
}

void World::plan_combat_ai(std::span<const Handle> handles) {
    if (!combat_ai_ || combat_ai_->mode() == combat_ai::Mode::Off)
        return;
    ScopedNativeTiming timing(stats_.cpu.adaptive_combat);
    if (!sight_prepared_)
        prepare_combat_sight(handles);
    sight_prepared_ = false;
    const auto observers = std::span(combat_observers_).first(combat_observer_count_);
    cover_rays_this_tick_.fill(0);
    terrain_probes_this_tick_ = 0;
    requested_cover_steps_this_tick_ = 0;
    for (auto &observer : observers)
        observer.threat = incoming_projectile(*observer.actor);
    resolve_combat_sight();
    const auto &space = terrain_.space();
    const bool practice = combat_drill_ && !combat_drill_->full_combat();
    std::array<std::vector<combat_ai::Sample>, max_factions> samples;
    // Rotate the first claim on native cover work in crowded fights. Every
    // observer may still use any definitive sight table answer.
    const auto first = observers.size() > 8 ? (stats_.ticks * 7) % observers.size() : 0;
    // A single batch keeps the terrain workers busy even when an individual
    // pilot can see only a couple of teammates. Sample only the rays that
    // each pilot already requested. The terrain is immutable here. Structure,
    // hostile sight, stealth and contact admission remain in observer order.
    const auto &layout=terrain_.recipe().layout;
    friendly_sight_.clear();
    if(layout && layout->parallel_terrain_sight) {
        ScopedNativeTiming timer(stats_.cpu.combat_contacts);
        for(std::size_t i=0;i<observers.size();++i) {
            auto &observer=observers[(first+i)%observers.size()];
            observer.friendly_begin=friendly_sight_.size();
            observer.friendly_count=0;
            auto &body=*observer.actor;
            if(!entities_.get(observer.pilot) || !autonomous_policy(body.handle))continue;
            if(!observer.prepared) {
                collect_combat_contacts(body,observer.reach,observer.neighbors);
                observer.prepared=true;
            }
            const auto from=space.offset(body.position,0,1.55,0);
            for(const auto &group:observer.neighbors)
                for(const auto &candidate:group)
                    if(relation(body.faction,candidate.actor->faction)==1)
                        friendly_sight_.push_back({from,space.offset(candidate.actor->position,0,1.23,0)});
            observer.friendly_count=friendly_sight_.size()-observer.friendly_begin;
        }
        terrain_sight_batch_.run(terrain_,friendly_sight_,epoch(),geometry_revision_);
    }
    for (std::size_t i = 0; i < observers.size(); ++i) {
        auto &observer = observers[(first + i) % observers.size()];
        auto *actor = observer.actor;
        auto *learner = combat_ai_controller(actor->faction);
        auto *pilot = entities_.get(observer.pilot);
        if (!pilot)
            continue;
        const bool independent_aim = learner->independent_aim();
        const auto handle = actor->handle;
        const auto *profile = observer.profile;
        const auto &unit = catalog_.units.at(actor->base);
        const auto &attack_def = catalog_.attacks.at(unit.attack);
        const auto style = weapon_style(unit, attack_def);
        const double reach = observer.reach;
        combat_ai::Sample sample;
        sample.actor = pilot->handle.ref;
        sample.faction = actor->faction;
        sample.input.model = observer.model;
        auto &x = sample.input.observation;
        x[combat_ai::OwnCombat] = observe_combat_duration(*actor);
        const auto water_input = water::polar_observation(actor->water);
        x[combat_ai::OwnWaterReal] = water_input[0];
        x[combat_ai::OwnWaterImaginary] = water_input[1];
        x[combat_ai::OwnMounted] = actor->mount.riding();
        x[combat_ai::OwnMountCasting] = actor->mount.casting();
        if (actor->mount.casting())
            x[combat_ai::OwnMountRemaining] = fraction(
                std::max(0., double(actor->mount.since + limits::mount_cast_ticks) - stats_.ticks), limits::mount_cast_ticks);
        x[combat_ai::OwnMountAvailable] = learner->autonomous() ? mount_ready(*actor) : combat_mount_ready(*actor);
        x[combat_ai::LifeSeed] = life_seed(terrain_.seed(), handle.ref);
        x[combat_ai::LifeSeedImaginary] = life_seed_imaginary(terrain_.seed(), handle.ref);
        if (!observer.prepared)
            collect_combat_contacts(*actor, reach, observer.neighbors);
        const auto *last_choice = learner->last_choice(pilot->handle.ref);
        observe_combat_contacts(*actor, observer.neighbors, reach,
                                last_choice ? last_choice->focus : actor->target.ref, x, sample.sense_contacts,
                                friendly_sight_.empty() ? std::span<const TerrainRay>{} :
                                    std::span<const TerrainRay>(friendly_sight_).subspan(
                                        observer.friendly_begin,observer.friendly_count));
        if (learner->autonomous()) {
            // This family has a separate physical observation ABI. Native aim,
            // target selection, alignment rewards and demonstrations never run.
            observe_autonomous_body(*pilot, *actor, sample);
            autonomous_objectives(sample, pilot->handle, actor->handle);
            if (learner->field_policy()) {
                const auto request=learner->take_sense_request(pilot->handle.ref);
                observe_combat_sense(*actor,request,reach,sample.sense_contacts,x);
                // Pass no live opponent. The native view query may only use
                // the last actually observed contact, including under cover.
                observe_combat_terrain(*actor,nullptr,request,sample);
                sample.terrain_points[static_cast<unsigned>(combat_ai::TerrainTarget::Objective)]=
                    autonomous_route_goal(pilot->handle);
                field_feedback(*actor,sample,request,space,stats_.ticks,time());
                if(field_floor::fresh(*actor,sample.autonomous_observation,request,stats_.ticks))
                    field_floor::survey(*this,*actor,catalog_.units.at(actor->base).radius,
                        sample.autonomous_observation,[&](auto a,auto b,double r){return static_segment(a,b,r);});
                field_evidence(*actor,sample.autonomous_observation,space,time(),runes_);
            }
            if (combat_drill_)
                combat_drill_->sample(*this, *pilot, *profile, sample);
            if (autonomous_teacher_ && combat_mode(pilot->faction) == combat_ai::Mode::Learn)
                sample.autonomous_teaching = autonomous_teacher_(*actor, sample);
            x = {}; // The new learner and its inspector have no legacy aliases.
            const auto index = std::ranges::find(combat_active_learners_, learner) - combat_active_learners_.begin();
            samples[index].push_back(std::move(sample));
            continue;
        }
        // Isolated aim/class drills already fix eligible contacts and guide
        // weapon choices. Live fire and ordinary battles learn perception.
        sample.perception_due = !practice && x[combat_ai::SearchDue] != 0;
        std::array<const AttackDef *, extra_ability_slots> abilities{};
        std::array<const AbilityDef *, extra_ability_slots> class_abilities{};
        for (unsigned slot = 0; slot < abilities.size(); ++slot) {
            abilities[slot] = extra_ability(unit, slot);
            class_abilities[slot] = class_ability(unit, slot);
        }
        const auto eligible_hostile = [&](const Actor &target) {
            return relation(actor->faction, target.faction) == -1 &&
                   (target.handle != actor->ignored_target || stats_.ticks >= actor->ignore_target_until) &&
                   (!combat_drill_ || combat_drill_->allows_contact(handle.ref, target.handle));
        };
        const auto visible_hostile = [&](const Actor *target) -> const Actor * {
            if (!target || !eligible_hostile(*target))
                return nullptr;
            const auto record = std::ranges::find(actor->combat_contacts, target->handle.ref, &CombatContactMemory::ref);
            return record != actor->combat_contacts.end() && !record->confirmed_dead && record->last_seen == stats_.ticks
                ? target : nullptr;
        };
        const Actor *enemy = nullptr;
        if (const auto *last = learner->last_choice(handle.ref);
            last && last->focus && stats_.ticks - last->tick <= 4) {
            enemy = visible_hostile(inspect(resolve(last->focus)));
            if (last->focus != last->contacts.enemy && (!enemy || !confirm_combat_focus(*actor, *enemy)))
                enemy = visible_hostile(inspect(resolve(last->contacts.enemy)));
        }
        if (!enemy)
            enemy = visible_hostile(inspect(actor->target));
        const auto *company = squad(actor->squad);
        if (!enemy && company) {
            const auto *threat = inspect(company->engagement);
            if (threat && space.dist(actor->position, threat->position) <= std::max(16., reach))
                enemy = visible_hostile(threat);
        }
        if (!enemy)
            for (const auto &record : actor->combat_contacts)
                if (const auto *candidate = visible_hostile(inspect(resolve(record.ref))); candidate &&
                    (!enemy || space.distance_key(actor->position, candidate->position) <
                               space.distance_key(actor->position, enemy->position)))
                    enemy = candidate;
        const auto *patient = style == WeaponStyle::Staff ? inspect(actor->target) : nullptr;
        if (patient && (relation(actor->faction, patient->faction) != 1 || !can_receive_healing(*patient) ||
                        (health(*patient) >= 1 && healing_absorb(*patient) <= 0) ||
                        !ward_in_reach(*actor, *patient, reach)))
            patient = nullptr;
        if (style == WeaponStyle::Staff && !patient && can_receive_healing(*actor) &&
            (health(*actor) < .95f || healing_absorb(*actor) > 0))
            patient = actor;
        Handle ward;
        if (style == WeaponStyle::Staff && ward_ready(*actor, attack_def) && (enemy || patient))
            ward = planned_ward(*actor, attack_def);
        const Fortress *keep = nullptr;
        h3::Vec keep_point{};
        if (style == WeaponStyle::Siege || style == WeaponStyle::Blade)
            for (const auto &candidate : fortresses_)
                if (!candidate.ruined && relation(actor->faction, candidate.faction) == -1 &&
                    space.dist(actor->position, candidate.position) < reach + candidate.body.collision_bound) {
                    const auto point = closest_body_point(candidate.body, space, space.offset(actor->position, 0, 1.2, 0));
                    if (space.dist(actor->position, point) <= reach &&
                        (attack_def.minimum_range <= 0 ||
                         space.dist(space.ground(actor->position), space.ground(point)) >= attack_def.minimum_range)) {
                        keep = &candidate;
                        keep_point = point;
                        break;
                    }
                }
        // Keep processing recently seen contacts when their live sightline breaks.
        const auto &threat = observer.threat;
        const auto request = learner->take_sense_request(handle.ref);
        const auto ground = observe_combat_ground_effects(*actor);
        const bool holding_rune = actor->combat_rune_hold_until > time();
        const bool shield_hit = actor->arrow_shield_hit_tick &&
                                stats_.ticks - actor->arrow_shield_hit_tick < arrow_shield_memory_ticks;
        const bool rotation_due = actor->combat_rotation.site &&
            stats_.ticks >= actor->combat_rotation_reconsider &&
            (!actor->combat_rotation_request || stats_.ticks - actor->combat_rotation_tick > 210);
        const auto &values = actor->values;
        const auto frame = space.frame(actor->position, actor->yaw);
        const double distance = enemy ? space.dist(actor->position, enemy->position) : 0;
        const double ground_range = enemy && attack_def.minimum_range > 0 ?
            space.dist(space.ground(actor->position), space.ground(enemy->position)) : distance;
        const double bearing = enemy ? signed_bearing(space, *actor, enemy->position) : 0;
        const bool idle = actor->weapon.phase == WeaponPhase::Idle;
        const bool ready = idle && !holding_rune && actor->cooldown <= limits::step && !actor->action_disabled(time()) &&
                           actor->guard_raise <= .4 && actor->guard_broken_until <= time();
        const bool can_move = unit.has(Capability::Move) && !actor->step_target && !actor->airborne &&
                              !actor->action_disabled(time()) && values.effective(Value::MoveSpeed) > 0 &&
                              (idle || actor->weapon.phase == WeaponPhase::Recover);
        const bool has_stamina = values.effective(Value::MaxStamina) > 0 &&
                                 (actor->sprinting || values.stamina() > values.effective(Value::MaxStamina) * .12);
        const bool enough_mana = attack_def.mana_cost <= 0 || values.mana() >= attack_def.mana_cost;
        const bool enemy_in_reach = enemy && distance <= reach && ground_range >= attack_def.minimum_range;
        const bool taking_cover = actor->sneaking && actor->sneak_cover_until > stats_.ticks;
        const bool engagement = enemy || ward || keep || threat || ground.hostile_hazard || shield_hit ||
                                actor->hurt_until > time() || taking_cover;
        const bool preparing_weapon = actor->weapon.policy_aimed && !actor->weapon.quick_cast &&
                                      (actor->weapon.phase == WeaponPhase::Draw || actor->weapon.phase == WeaponPhase::Load ||
                                       actor->weapon.phase == WeaponPhase::Charge);
        const bool preparing = holding_rune || preparing_weapon;
        const bool rune_available = unit.has(Capability::Rune) && combat_rune_ready(*actor);
        sample.engaged = engagement || patient;
        const bool traveling_to_objective = actor->mount.riding() && actor->combat_objective.duty != CombatDuty::None &&
            space.dist(actor->position, actor->combat_objective.point) > 12.;
        sample.quiet_mount = (actor->mount.casting() || traveling_to_objective) && !actor->combat_state.active(stats_.ticks) &&
            !ground.hostile_hazard && !threat && !patient && (!enemy || distance > 28.);
        encode_actor(x, *actor, space, stats_.ticks, taking_cover);
        if (actor->weapon.phase == WeaponPhase::Blade)
            x[combat_ai::OwnWindupLeft] = fraction(std::max(0., blade_windup(actor->weapon) - actor->weapon.elapsed), .65);
        if (actor->weapon.phase == WeaponPhase::Recover)
            x[combat_ai::OwnRecoveryLeft] = fraction(std::max(0., weapon_recovery(unit, attack_def) - actor->weapon.elapsed), .7);
        x[combat_ai::OwnGuardBreakLeft] = fraction(std::max(0., actor->guard_broken_until - time()), 2.);
        x[combat_ai::OwnRecoilLeft] = fraction(std::max(0., actor->hurt_until - time()), .5);
        x[combat_ai::OwnDisableLeft] = x[11];
        if (holding_rune)
            x[combat_ai::RuneHoldRemaining] = fraction(actor->combat_rune_hold_until - time(), combat_rune_hold_time);
        for (unsigned row = 0; row < ground.count; ++row)
            std::ranges::copy(ground.rows[row], x.begin() + combat_ai::ground_effect_offset(row));
        sample.contacts = {enemy ? enemy->handle.ref : 0, actor->combat_rotation.site};
        sample.input.focus_mask = enemy ? 1U : 0U;
        for (unsigned option = 1; option < combat_ai::focus_actions; ++option) {
            const auto slot = combat_ai::focus_contact(option);
            const auto ref = sample.sense_contacts[slot];
            if (ref && ref != sample.contacts.enemy && x[combat_ai::contact_offset(slot) + combat_ai::Visible])
                if (const auto *target = inspect(resolve(ref)); target && eligible_hostile(*target))
                    sample.input.focus_mask |= 1U << option;
        }
        observe_combat_environment(*actor, x, threat, enemy);
        observe_combat_sense(*actor, request, reach, sample.sense_contacts, x);
        if (learner->senses_terrain())
            observe_combat_terrain(*actor, enemy, request, sample);
        const bool local_movement = may_override_route(space, *actor);
        if (style == WeaponStyle::Blade && enemy && ready && enough_mana && local_movement && !practice &&
            !actor->airborne && !actor->step_target && !taking_cover && !threat && actor->hurt_until <= time() &&
            health(*actor) >= .55f && distance <= 1.65 * reach && actor->combat_objective.duty == CombatDuty::None &&
            (!company || company->state != ActorState::Retreating) &&
            (enemy->weapon.phase != WeaponPhase::Blade || enemy->weapon.elapsed > blade_follow(enemy->weapon))) {
            const double aim_error = std::hypot(x[combat_ai::TargetYawError], x[combat_ai::TargetPitchError]) * std::numbers::pi;
            const bool opening = enemy_in_reach && aim_error <= .24 && enemy->guard_raise <= .4;
            sample.pressure = opening ? combat_ai::MeleePressure::Opening
                : enemy_in_reach ? combat_ai::MeleePressure::InReach : combat_ai::MeleePressure::Engaged;
        }
        if (!independent_aim) {
            x[combat_ai::TargetYawError] = 0;
            x[combat_ai::TargetPitchError] = 0;
        }
        x[26] = enemy != nullptr;
        if (enemy) {
            const auto relative = space.log(actor->position, enemy->position);
            const auto velocity = space.transport(enemy->position, actor->position, enemy->velocity_tangent);
            // Keep the trained unit without flattening every target beyond
            // the former 60 m sensor radius to the same input value.
            x[combat_ai::TargetRange] = static_cast<float>(distance / 60.);
            x[28] = fraction(distance - reach, std::max(2., reach));
            x[combat_ai::TargetBearingSin] = static_cast<float>(std::sin(bearing));
            x[combat_ai::TargetBearingCos] = static_cast<float>(std::cos(bearing));
            x[31] = fraction(space.dot(relative, frame.up), 6);
            x[combat_ai::TargetVelocityRight] = fraction(space.dot(velocity, frame.east), 8);
            x[combat_ai::TargetVelocityForward] = fraction(space.dot(velocity, frame.north), 8);
            x[34] = health(*enemy);
            x[35] = static_cast<float>(enemy->guard_raise);
            if (enemy->weapon.phase == WeaponPhase::Blade)
                x[36] = fraction(std::max(0., blade_follow(enemy->weapon) - enemy->weapon.elapsed), .65);
            if (enemy->weapon.phase == WeaponPhase::Recover)
                x[37] = fraction(std::max(0., weapon_recovery(catalog_.units.at(enemy->base),
                    catalog_.attacks.at(catalog_.units.at(enemy->base).attack)) - enemy->weapon.elapsed), .7);
            x[38] = fraction(enemy->weapon.elapsed, 1);
            x[39] = enemy->airborne;
            x[40] = enemy->handle == actor->sneak_finish_target && stats_.ticks < actor->sneak_finish_before
                ? fraction(actor->sneak_finish_before - stats_.ticks, 90) : 0;
            const double enemy_bearing = signed_bearing(space, *enemy, actor->position);
            x[combat_ai::EnemyFacing] = static_cast<float>(std::cos(enemy_bearing));
            x[combat_ai::EnemyFacingSide] = static_cast<float>(std::sin(enemy_bearing));
            x[combat_ai::EnemyGuardBreakLeft] = fraction(std::max(0., enemy->guard_broken_until - time()), 2.);
            x[combat_ai::EnemyRecoilLeft] = fraction(std::max(0., enemy->hurt_until - time()), .5);
            x[combat_ai::EnemyDisableLeft] = fraction(std::max(0., std::max(enemy->stagger_until, enemy->sap_until) - time()), 1.);
            x[42] = ground_range < attack_def.minimum_range;
            x[43] = catalog_.units.at(enemy->base).has(Capability::Melee);
        }
        x[44] = patient != nullptr;
        if (patient) {
            x[45] = health(*patient);
            x[46] = fraction(space.dist(actor->position, patient->position), 18);
            x[47] = patient->ward_active(time()) ? fraction(patient->ward_health, 60.) : 0.f;
            x[combat_ai::PatientHealingAbsorb] = fraction(std::log1p(healing_absorb(*patient)),
                                                         std::log1p(ActorValues::max_pool));
        }
        x[48] = static_cast<bool>(ward);
        if (keep) {
            x[49] = 1;
            x[50] = fraction(keep->health(), keep->max_health());
            x[51] = fraction(space.dist(actor->position, keep_point), 60);
        }
        x[52] = actor->hurt_until > time();
        x[53] = actor->moving;
        x[54] = actor->blocked_at != 0;
        x[55] = actor->step_target.has_value();
        x[56] = ready;
        x[57] = has_stamina;
        x[58] = enough_mana;
        x[59] = fraction(reach, 60);
        x[60] = fraction(attack_def.minimum_range, 16);
        if (company)
            x[61] = fraction(company->ratio, 2);
        if (const auto *last = learner->last_choice(handle.ref)) {
            const auto intent = static_cast<unsigned>(last->intent);
            // Retain the existing positive encoding for actions in old checkpoints.
            x[62] = last->intent == Intent::Mount ? -.5f :
                    intent < combat_ai::first_ability_action ? fraction(intent, combat_ai::first_ability_action) :
                    -fraction(intent - combat_ai::first_ability_action + 1, extra_ability_slots);
        }
        if (actor->aegis && enemy) {
            const auto nearby = spatial_.query(actor->position, combat_number(catalog_, "aegis.reach", 3.5), space);
            for (const auto ally : nearby)
                if (const auto *candidate = inspect(ally); candidate && aegis_eligible(*actor, *candidate)) {
                    x[63] += .5f;
                    if (x[63] >= 1.f)
                        break;
                }
        } else if (style == WeaponStyle::Siege && enemy) {
            const auto nearby = spatial_.query(enemy->position, 4, space);
            for (const auto contact : nearby)
                if (const auto *candidate = inspect(contact);
                    candidate && candidate != enemy && relation(actor->faction, candidate->faction) == -1 &&
                    space.dist(enemy->position, candidate->position) <= 4 && combat_contact_visible(*actor, *candidate)) {
                    x[63] += .25f;
                    if (x[63] >= 1.f)
                        break;
                }
        }

        for (unsigned i = 1; i < combat_ai::profile_action_count(*profile); ++i) {
            const auto intent = profile->intents[i];
            bool legal = false;
            switch (intent) {
            case Intent::Wait: legal = local_movement; break;
            case Intent::Close: case Intent::Left: case Intent::Right: case Intent::Backstep: {
                const auto step = profile->intents[i] == Intent::Left ? combat_ai::StepLeft :
                                  profile->intents[i] == Intent::Right ? combat_ai::StepRight :
                                  profile->intents[i] == Intent::Backstep ? combat_ai::StepBack : combat_ai::StepForward;
                legal = can_move && local_movement && x[step];
                break;
            }
            case Intent::Sprint:
                legal = can_move && idle && has_stamina && actor->guard_raise <= .1 &&
                         local_movement && x[combat_ai::StepForward] != 0; break;
            case Intent::Jump:
                legal = can_move && idle && local_movement && unit.has(Capability::Jump) &&
                        values.effective(Value::JumpSpeed) > 0;
                break;
            case Intent::Guard:
                legal = unit.has(Capability::Shield) && idle && values.stamina() > 1 &&
                        actor->guard_broken_until <= time(); break;
            case Intent::Primary:
                legal = ready && enough_mana;
                break;
            case Intent::Bombard: legal = style == WeaponStyle::Siege && ready && enough_mana; break;
            case Intent::Quick:
                legal = (style == WeaponStyle::Focus && ready && enough_mana) ||
                        (style == WeaponStyle::Bow && actor->weapon.phase == WeaponPhase::Draw &&
                         actor->weapon.elapsed >= bow_min_draw);
                break;
            case Intent::Thrust:
                legal = attack_def.mode == AttackMode::Melee && ready && can_move && local_movement && has_stamina &&
                        values.stamina() >= 9 && attack_def.melee_action == MeleeAction::Slash; break;
            case Intent::Heal: legal = style == WeaponStyle::Staff && ready && enough_mana; break;
            case Intent::Ward:
                legal = style == WeaponStyle::Staff && idle && ward_ready(*actor, attack_def);
                break;
            case Intent::Rune:
                legal = rune_available && !holding_rune;
                break;
            case Intent::Sneak:
                legal = unit.has(Capability::Sneak) && can_move && idle &&
                        (actor->sneaking || (!actor->combat_state.active(stats_.ticks) &&
                            actor->sneak_ready_at <= time() && !actor->sneak_vanish_ready));
                break;
            case Intent::Vanish:
                legal = unit.has(Capability::Sneak) && can_move && idle &&
                         actor->sneak_vanish_ready && !actor->sneaking;
                break;
            case Intent::AimLeft: case Intent::AimRight: case Intent::AimUp: case Intent::AimDown:
            case Intent::FineLeft: case Intent::FineRight: case Intent::FineUp: case Intent::FineDown:
                legal = actor->stagger_until <= time();
                break;
            case Intent::Release:
                legal = holding_rune ? rune_available && x[combat_ai::AimFits] :
                        preparing_weapon && ((actor->weapon.phase == WeaponPhase::Draw && actor->weapon.elapsed >= bow_min_draw) ||
                        (actor->weapon.phase == WeaponPhase::Load && actor->weapon.elapsed >= siege_load_time) ||
                        (actor->weapon.phase == WeaponPhase::Charge &&
                         actor->weapon.elapsed + 1e-9 >= attack_def.minimum_charge));
                break;
            case Intent::Secondary:
                legal = unit.has(Capability::Judgment) && judgment_ready(*actor);
                break;
            case Intent::Rotate:
                legal = rotation_due && local_movement && !engagement && !patient && idle && !actor->airborne;
                break;
            default: break;
            }
            if (legal) {
                if (independent_aim && combat_ai::is_aim_intent(intent))
                    sample.aim_mask |= 1U << (combat_ai::aim_score(intent) - combat_ai::hold_aim);
                else
                    sample.mask |= 1U << i;
            }
        }
        for (unsigned slot = 0; slot < abilities.size(); ++slot) {
            const auto *ability = abilities[slot];
            if (const auto *kit = class_abilities[slot]) {
                double capacity = 0;
                if (const auto pool = values.ability_pool())
                    capacity = values.effective(pool_values[static_cast<unsigned>(*pool)].capacity);
                x[combat_ai::AbilityCooldown + slot] =
                    fraction(std::max(0., actor->ability_ready_at[slot] - time()), 30.);
                x[combat_ai::AbilityManaCost + slot] = fraction(kit->cost, std::max(1., capacity));
                x[combat_ai::AbilityReach + slot] = fraction(std::max(kit->range, kit->radius), 60.);
                if (!holding_rune && class_ability_ready(*actor, slot, *kit))
                    sample.mask |= 1U << combat_ai::ability_action(slot);
                continue;
            }
            if (!ability)
                continue;
            x[combat_ai::AbilityCooldown + slot] = fraction(std::max(0., actor->ability_ready_at[slot] - time()), 30.);
            x[combat_ai::AbilityManaCost + slot] = fraction(ability->mana_cost, std::max(1., values.effective(Value::MaxMana)));
            x[combat_ai::AbilityReach + slot] = fraction(ability->reach(values), 60.);
            if (!holding_rune && extra_ability_ready(*actor, slot, *ability))
                sample.mask |= 1U << combat_ai::ability_action(slot);
        }
        if (local_movement && (actor->mount.riding() || x[combat_ai::OwnMountAvailable]))
            sample.mask |= 1U << combat_ai::mount_action;
        if (!sample.engaged && !preparing && rotation_due) {
            unsigned rotation_mask = 1 | (sample.mask & (1U << combat_ai::mount_action));
            for (unsigned i = 1; i < combat_ai::profile_action_count(*profile); ++i)
                if (profile->intents[i] == Intent::Rotate)
                    rotation_mask |= sample.mask & (1U << i);
            sample.mask = rotation_mask;
            sample.aim_mask = 0;
            sample.rotation_only = (rotation_mask & ~(1U | (1U << combat_ai::mount_action))) != 0 &&
                                   !(rotation_mask & (1U << combat_ai::mount_action));
            if (sample.rotation_only) {
                sample.input.focus_mask = 0;
                actor->combat_rotation_reconsider = stats_.ticks + 30;
            }
        }
        const bool ranged_aim = style == WeaponStyle::Bow || style == WeaponStyle::Focus;
        const bool hostile_staff = style == WeaponStyle::Staff && !patient;
        if (sample.aim_mask && enemy && !practice && !holding_rune && (style == WeaponStyle::Blade || ranged_aim || hostile_staff)) {
            sample.aim_objective = learner->aim_objective(ranged_aim || hostile_staff);
            if (sample.aim_objective != combat_ai::AimObjective::Combat)
                observe_combat_aim(*actor, *enemy, attack_def, style, learner->mode(actor->faction) == combat_ai::Mode::Learn,
                                   sample);
        }
        if (combat_drill_)
            combat_drill_->sample(*this, *actor, *profile, sample);
        const auto index = std::ranges::find(combat_active_learners_, learner) - combat_active_learners_.begin();
        samples[index].push_back(sample);
    }
    ScopedNativeTiming learner_timing(stats_.cpu.combat_learner);
    for (std::size_t i = 0; i < combat_active_learners_.size(); ++i)
        combat_active_learners_[i]->tick(stats_.ticks, samples[i]);
}

void World::update_combat_look(Actor &actor) {
    const auto *choice = combat_choice(actor);
    const bool new_choice = choice && choice->tick == stats_.ticks;
    if (autonomous_policy(actor.handle)) {
        const auto control = combat_control_body(actor.handle);
        auto *pilot = entities_.get(control.pilot);
        if (!pilot || actor.controller == Controller::Player)
            return;
        if (!actor.combat_look)
            actor.combat_look = CombatLook{actor.yaw, actor.facing_pitch};
        auto &look = *actor.combat_look;
        look.rate_controlled = true;
        actor.facing_requested = true;
        actor.facing_yaw = actor.yaw;
        actor.target = {};
        if (new_choice && choice->autonomous) {
            const auto &command = *choice->autonomous;
            auto &outcome = actor.autonomous_outcome;
            outcome = {};
            outcome.command_tick = stats_.ticks;
            outcome.look_yaw = command.look.real();
            outcome.look_pitch = command.look.imag();
            outcome.move_forward = command.move.real();
            outcome.move_right = command.move.imag();
            outcome.weapon = command.weapon;
            outcome.triggers = command.triggers;
            outcome.semantic_requests = command.semantic_requests;
            outcome.focus = command.focus_id;outcome.goal = command.goal_id;
            auto &search = actor.combat_search;
            if (choice->perception && search.field_enabled && !search.pending &&
                (!search.decision_tick || stats_.ticks-search.decision_tick>=combat_ai::search_interval_ticks)) {
                const auto before=search.field_released;
                apply_search(actor,*choice->perception,stats_.ticks);
                ++search.field_requests;
                ++stats_.field_sweeps;
                const auto opened=search.field_released-before;
                stats_.field_openings+=opened;
                stats_.field_stale_releases+=std::popcount(choice->perception->release_mask)-opened;
                const auto &v=search.requested;
                // A comparative footprint proxy, not exact curved surface area.
                stats_.field_sector_cost+=(v.max_radius*v.max_radius-v.min_radius*v.min_radius)*
                    (v.far_half_width+v.near_half_width)/(2*std::numbers::pi);
            }
            outcome.command_accepted = std::isfinite(outcome.look_yaw) && std::isfinite(outcome.look_pitch) &&
                std::isfinite(outcome.move_forward) && std::isfinite(outcome.move_right);
            if (pilot->autonomous_choice_tick != stats_.ticks) {
                pilot->autonomous_choice_tick = stats_.ticks;
                apply_autonomous_objective(pilot->handle, actor.handle, *choice);
            }
            look.changed = stats_.ticks;
            look.credit = choice->credit;
        }
        const auto *command = choice && choice->autonomous ? &*choice->autonomous : nullptr;
        const double yaw = command && !actor.action_disabled(time()) && std::isfinite(command->look.real()) ? command->look.real() : 0.;
        const double pitch = command && !actor.action_disabled(time()) && std::isfinite(command->look.imag()) ? command->look.imag() : 0.;
        look.yaw = std::remainder(actor.yaw + yaw * limits::step, 2 * std::numbers::pi);
        look.pitch = std::clamp(actor.facing_pitch + pitch * limits::step, -1.45, 1.45);
        return;
    }
    const auto intent = choice ? choice->intent : Intent::Route;
    const auto aim = choice ? choice->aim : Intent::Route;
    const bool controlled = ai && combat && combat_policy_owns(actor) && may_choose_combat(actor);
    if (new_choice && choice->perception)
        apply_search(actor,*choice->perception,stats_.ticks);
    if (!controlled || actor.action_disabled(time()) || actor.combat_rune_hold_until <= time())
        actor.combat_rune_hold_until = 0;
    // Keep the bot's look through brief gaps between decisions.
    const bool aiming = controlled && ((choice && intent != Intent::Route) ||
        combat_ai_controller(actor.faction)->recent_contact(actor.handle.ref, stats_.ticks) ||
        actor.weapon.policy_aimed || actor.combat_rune_hold_until > 0 || intent == Intent::Rune ||
        combat_ai::is_aim_intent(aim) || (choice && choice->aim_rate));
    if (!aiming)
        actor.combat_look.reset();
    else if (!actor.combat_look) {
        actor.combat_look.emplace(CombatLook{actor.yaw});
        actor.facing_pitch = 0;
    }
    if (choice && choice->credit && !choice->credit.rotation()) {
        const auto *company = squad(actor.squad);
        if (actor.combat_objective.duty != CombatDuty::None || (company && company->outpost >= 0))
            actor.combat_objective_credit = choice->credit;
    }
    if (intent == Intent::Rotate && new_choice && choice->contacts.rotation &&
        may_override_route(terrain_.space(), actor) &&
        actor.combat_rotation.site == choice->contacts.rotation) {
        actor.combat_rotation_request = choice->contacts.rotation;
        actor.combat_rotation_tick = stats_.ticks;
        actor.combat_rotation_credit = choice->credit;
    }
    if (new_choice && choice->aim_rate) {
        auto &look = *actor.combat_look;
        const auto delta = *choice->aim_rate * (combat_ai::decision_ticks * limits::step);
        look.rate_controlled = true;
        look.yaw = std::remainder(actor.yaw + delta.real(), 2 * std::numbers::pi);
        look.pitch = std::clamp(actor.facing_pitch + delta.imag(), -1.45, 1.45);
        if (combat_ai::is_aim_intent(aim)) {
            look.changed = stats_.ticks;
            look.credit = choice->credit;
            combat_ai_controller(actor.faction)->note_aim();
        }
    } else if (combat_ai::is_aim_intent(aim) && new_choice) {
        auto &look = *actor.combat_look;
        look.rate_controlled = false;
        const auto [yaw, pitch] = combat_ai::aim_steps[combat_ai::aim_score(aim) - combat_ai::hold_aim];
        look.yaw += yaw;
        look.pitch += pitch;
        look.yaw = std::remainder(look.yaw, 2 * std::numbers::pi);
        look.pitch = std::clamp(look.pitch, -1.45, 1.45);
        look.changed = stats_.ticks;
        look.credit = choice->credit;
        combat_ai_controller(actor.faction)->note_aim();
    }
    if (actor.combat_look) {
        actor.facing_requested = true;
        actor.facing_yaw = actor.yaw;
        if (!actor.combat_look->rate_controlled) {
            const double turn = actor_turn_speed * limits::step;
            actor.facing_pitch += std::clamp(actor.combat_look->pitch - actor.facing_pitch, -turn, turn);
        }
    } else {
        actor.facing_requested = false;
        actor.facing_yaw = actor.yaw;
        actor.facing_pitch = 0;
    }
}

std::optional<h3::Vec> World::combat_move_goal(Actor &actor, bool &follow_route) {
    follow_route = false;
    const auto *choice = combat_choice(actor);
    const auto &space = terrain_.space();
    if (autonomous_policy(actor.handle)) {
        actor.autonomous_motion = {};
        const auto control = combat_control_body(actor.handle);
        if (!choice || !choice->autonomous || actor.attached_to || actor.sap_until > time())
            return actor.position;
        const auto &command = *choice->autonomous;
        double forward = std::isfinite(command.move.real()) ? command.move.real() : 0.;
        double right = std::isfinite(command.move.imag()) ? command.move.imag() : 0.;
        const auto goal = autonomous_route_goal(control.pilot);
        auto endpoint = goal;
        if (command.pressed(combat_ai::AutoFollowRoute) && goal) {
            // Use the queue's moving-goal tolerance during a long trip.
            // A stricter check here used to refuse the leg at the same
            // time that queue_route declined to replace it.
            bool same_goal = actor.path_request && same_route_target(space, *actor.path_request, *goal);
            if (same_goal && !actor.path_failed && !actor.awaiting_route &&
                space.dist(*actor.path_request, *goal) > .4) {
                if (space.dist(actor.position, *actor.path_request) < 3.) {
                    // Near the endpoint, admit the new point through the usual
                    // support, clearance and connector checks before turning.
                    actor.path_request.reset();
                    same_goal = false;
                } else {
                    endpoint = actor.path_request;
                }
            }
            if (!same_goal || (actor.path_failed && stats_.ticks - actor.path_at >= 60))
                queue_route(actor, *goal);
            if (same_goal && !actor.path_failed && !actor.awaiting_route && !actor.route_queued &&
                space.dist(actor.position, *goal) > .35) {
                while (actor.waypoint < actor.route.size() && space.dist(actor.position, nav_point(actor, actor.route[actor.waypoint])) < .22)
                    ++actor.waypoint;
                const auto next = actor.waypoint < actor.route.size() ? nav_point(actor, actor.route[actor.waypoint]) : *endpoint;
                const auto direction = space.log(actor.position, next);
                const auto frame = space.frame(actor.position, actor.yaw);
                const double f = space.dot(direction, frame.north), r = space.dot(direction, frame.east);
                const double length = std::hypot(f, r);
                if (length > 1e-8) {
                    // A pure route command delegates the physical stride to
                    // move(). Preserve its waypoint distances, drift limits
                    // and traffic checks. A simultaneous local stick input
                    // still mixes with the path direction below.
                    follow_route = forward == 0 && right == 0;
                    forward += f / length; right += r / length;
                    actor.autonomous_outcome.accepted_triggers |= 1U << combat_ai::AutoFollowRoute;
                }
            }
        }
        const double magnitude = std::hypot(forward, right);
        if (magnitude > 1.) { forward /= magnitude; right /= magnitude; }
        actor.autonomous_motion = {forward, right};
        if (choice->tick == stats_.ticks && command.pressed(combat_ai::AutoJump) && jump(actor.handle, choice)) {
            actor.autonomous_outcome.accepted_triggers |= 1U << combat_ai::AutoJump;
            combat_ai_controller(actor.faction)->note_jump();
        }
        if (follow_route)
            return endpoint;
        if (std::hypot(forward, right) < 1e-9)
            return actor.position;
        const double length = std::hypot(forward, right);
        return space.offset(actor.position, right * 2 / length, 0, forward * 2 / length, actor.yaw);
    }
    if (!choice || !may_override_route(space, actor))
        return {};
    const auto intent = choice->intent;
    const bool new_choice = choice->tick == stats_.ticks;
    const auto enemy_contact = [&](RefId ref) -> const Actor * {
        const auto *enemy = inspect(entities_.resolve(ref));
        return enemy && relation(actor.faction, enemy->faction) == -1 &&
                       (!actor.tactical_order || space.dist(actor.position, enemy->position) <= order_contact(space, actor)) &&
                       combat_contact_visible(actor, *enemy, false) ? enemy : nullptr;
    };
    if (intent == Intent::Jump) {
        if (new_choice && actor.weapon.phase == WeaponPhase::Idle && actor.stagger_until <= time() && jump(actor.handle, choice)) {
            combat_ai_controller(actor.faction)->note_jump();
            combat_reward(choice->credit, -.015f);
        }
        return {};
    }
    if (!moving_intent(intent))
        return {};
    if (actor.step_target || actor.airborne || actor.stagger_until > time())
        return {};
    const auto *enemy = enemy_contact(choice->contacts.enemy);
    double east = intent == Intent::Left ? -1.15 : intent == Intent::Right ? 1.15 : 0;
    if (intent == Intent::Sneak && enemy)
        east = signed_bearing(space, *enemy, actor.position) < 0 ? 1.1 : -1.1;
    const double north = intent == Intent::Backstep ? -1.1 : east != 0 ? .20 : 1.25;
    const auto point = combat_step(actor, east, north);
    if (!point)
        return {};
    if (intent == Intent::Sprint && actor.sneaking)
        reveal_sneak(actor, {});
    if (enemy && intent != Intent::Backstep)
        actor.target = enemy->handle;
    return point;
}

bool World::combat_holds_position(const Actor &actor) const {
    const auto *choice = combat_choice(actor);
    if (autonomous_policy(actor.handle))
        return std::hypot(actor.autonomous_motion[0], actor.autonomous_motion[1]) < 1e-9;
    return choice && (choice->intent == Intent::Wait || choice->intent == Intent::Mount) &&
           !actor.airborne && !actor.step_target &&
           may_override_route(terrain_.space(), actor);
}

void World::apply_combat_action(Actor &actor) {
    const auto *choice = combat_choice(actor);
    if (!choice || choice->tick != stats_.ticks)
        return;
    if (choice->autonomous) {
        apply_autonomous_action(actor, *choice);
        return;
    }
    const auto overflows = stats_.projectile_overflow;
    const bool turning = combat_ai::is_aim_intent(choice->aim);
    // A mounted combat choice consumes this decision as a dismount, just as
    // player input does. Route, movement and aim keep the ride/cast intact.
    const bool combat_action = choice->intent == Intent::Primary || choice->intent == Intent::Quick ||
        choice->intent == Intent::Thrust || choice->intent == Intent::Bombard || choice->intent == Intent::Heal ||
        choice->intent == Intent::Guard || choice->intent == Intent::Ward || choice->intent == Intent::Secondary ||
        choice->intent == Intent::Rune || choice->intent == Intent::Release || choice->intent == Intent::Sneak ||
        choice->intent == Intent::Vanish ||
        (choice->intent >= Intent::RightBumper && choice->intent <= Intent::BothBumpers);
    if (combat_action && interrupt_mount_for_action(actor, choice))
        return;
    switch (choice->intent) {
    case Intent::Mount: {
        const bool moving = std::exchange(actor.moving, false);
        const bool starting = !actor.mount.traveling();
        if (use_mount(actor.handle, choice) && starting) {
            auto &travel = actor.combat_travel;
            travel.mount_credit = retain_objective_credit(choice->credit);
            travel.mount_started = stats_.ticks;
            travel.mount_start_progress = travel.metres;
            travel.mount_start_range = travel.active
                ? terrain_.space().dist(terrain_.space().ground(actor.position), terrain_.space().ground(travel.goal)) : 0.;
            travel.foot_speed = actor.movement_speed();
        }
        actor.moving = moving;
        break;
    }
    case Intent::Primary: case Intent::Quick: case Intent::Thrust: case Intent::Bombard: case Intent::Heal:
        if (!actor.facing_requested)
            break;
        if (attack(actor, {}, false, true, choice->intent, true)) {
            if (actor.weapon.phase == WeaponPhase::Idle || actor.weapon.phase == WeaponPhase::Recover ||
                actor.weapon.phase == WeaponPhase::Blade)
                combat_ai_controller(actor.faction)->note_aimed_attack(turning);
        } else if (stats_.projectile_overflow == overflows) {
            combat_reward(combat_credit(actor), -.025f);
        }
        break;
    case Intent::Ward:
        if (actor.facing_requested && secondary(actor, {}, true))
            combat_ai_controller(actor.faction)->note_aimed_attack();
        else
            combat_reward(combat_credit(actor), -.025f);
        break;
    case Intent::Secondary: {
        const auto result = actor.facing_requested ? cast_judgment(actor, {}, true, false) : JudgmentResult::Rejected;
        if (result == JudgmentResult::Hit)
            combat_ai_controller(actor.faction)->note_aimed_attack();
        else if (result == JudgmentResult::Miss)
            penalize_combat_miss(combat_credit(actor), .025f);
        else
            combat_reward(combat_credit(actor), -.025f);
        break;
    }
    case Intent::Rune:
        if (!actor.combat_rune_hold_until && actor.facing_requested && combat_rune_ready(actor))
            actor.combat_rune_hold_until = time() + combat_number(catalog_, "rune.combat_hold", 3.);
        break;
    case Intent::Release:
        if (actor.combat_rune_hold_until > time()) {
            actor.combat_rune_hold_until = 0;
            if (actor.facing_requested && combat_rune_ready(actor) && secondary(actor, {}, true))
                combat_ai_controller(actor.faction)->note_aimed_attack();
            else
                combat_reward(combat_credit(actor), -.025f);
        }
        break;
    case Intent::RightBumper: case Intent::LeftBumper: case Intent::BothBumpers:
        if (actor.facing_requested && cast_extra_ability(actor, static_cast<unsigned>(choice->intent) - combat_ai::first_ability_action,
                                                        resolve(choice->contacts.enemy), true))
            combat_ai_controller(actor.faction)->note_aimed_attack();
        else if (stats_.projectile_overflow == overflows)
            combat_reward(combat_credit(actor), -.025f);
        break;
    case Intent::Sneak:
        if (!actor.sneak_vanish_ready || actor.sneaking)
            secondary(actor, {}, false);
        break;
    case Intent::Vanish:
        if (actor.sneak_vanish_ready && set_sneak(actor, true))
            combat_reward(choice->credit, .12f);
        break;
    default: break;
    }
}

} // namespace curved
