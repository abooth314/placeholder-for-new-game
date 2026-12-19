#include "sim/world.hpp"
#include "sim/field_team.hpp"
#include "sim/objective_clock.hpp"
#include "ai/autonomous_policy.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_io.hpp"
#include "ai/field_query.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace curved {
namespace {
constexpr unsigned scene_rows = combat_ai::autonomous_objects - combat_ai::autonomous_actor_rows;
constexpr unsigned scene_period = autonomous_scene_period, memory_ticks = 180;
constexpr unsigned kind_count = static_cast<unsigned>(AutonomousKind::Exit) + 1;
static_assert(combat_ai::AutoStateBegin + kind_count == combat_ai::typed_scene_state,
              "A scene kind change must preserve the model's recorded state offsets");

auto lookup(const std::vector<AutonomousSighting> &objects, std::uint64_t id) {
    return std::ranges::find_if(objects, [id](const auto &entry) { return entry.object.id == id; });
}

combat_ai::AutonomousObjectKind network_kind(AutonomousKind kind) {
    using K = combat_ai::AutonomousObjectKind;
    switch (kind) {
    case AutonomousKind::Pickup: case AutonomousKind::Supply: return K::Pickup;
    case AutonomousKind::Vehicle: return K::Vehicle;
    case AutonomousKind::Seat: return K::Seat;
    case AutonomousKind::Portal: case AutonomousKind::Exit: return K::Interactable;
    case AutonomousKind::Carrier: case AutonomousKind::Commander: return K::Actor;
    default: return K::Objective;
    }
}

bool has_direction(const h3::Space &space, h3::Vec from, h3::Vec to) {
    return !space.spherical() || space.dot(from + to, from + to) > 2e-12;
}

// The fixed location and semantic type are public. A newly introduced landmark
// must not expose a pickup timer, flag status or vehicle occupancy through fog.
AutonomousObject landmark(const AutonomousObject &object) {
    return {.id = object.id, .kind = object.kind, .point = object.point,
            .knowledge = AutonomousKnowledge::Landmark, .available = false,
            .health = 0, .variant = object.variant, .sight_range = object.sight_range,
            .use_radius = object.use_radius, .approach = object.approach};
}

void bound_scene(std::vector<AutonomousSighting> &objects, std::uint64_t goal,
                 const h3::Space &space, h3::Vec from) {
    // Reserve representation across kinds in a busy siege. This is sensor
    // admission only. The network scores the retained candidates itself.
    std::ranges::sort(objects, [&](const auto &a, const auto &b) {
        const auto &x = a.object, &y = b.object;
        const auto dx = space.distance_key(from, x.point), dy = space.distance_key(from, y.point);
        return dx == dy ? x.id < y.id : dx < dy;
    });
    if (objects.size() > scene_rows) {
        std::array<unsigned, kind_count> occurrence{};
        std::vector<unsigned> priority(objects.size());
        for (std::size_t i = 0; i < objects.size(); ++i) {
            const auto &object = objects[i].object;
            const auto rank = ++occurrence[static_cast<unsigned>(object.kind)];
            priority[i] = object.id == goal ? 0 : rank;
        }
        std::vector<std::size_t> slots(objects.size());
        for (std::size_t i = 0; i < slots.size(); ++i) slots[i] = i;
        std::stable_sort(slots.begin(), slots.end(), [&](auto i, auto j) { return priority[i] < priority[j]; });
        std::vector<AutonomousSighting> selected;
        selected.reserve(scene_rows);
        for (unsigned n = 0; n < scene_rows; ++n) selected.push_back(objects[slots[n]]);
        objects = std::move(selected);
    }
    std::ranges::sort(objects, {}, [](const auto &entry) { return entry.object.id; });
}
} // namespace

void World::set_autonomous_object_handlers(AutonomousObserve observe, AutonomousUse use, AutonomousContext context) {
    autonomous_observe_ = std::move(observe);
    autonomous_use_ = std::move(use);
    autonomous_match_context_ = std::move(context);
    while (!autonomous_scenes_.empty()) forget_autonomous_scene(autonomous_scenes_.begin()->first);
}

void World::forget_autonomous_scene(RefId pilot) {
    const auto it = autonomous_scenes_.find(pilot);
    if (it == autonomous_scenes_.end()) return;
    release_objective_credit(it->second.goal_credit, combat_ai::ObjectiveRetention::Goal);
    autonomous_scenes_.erase(it);
}

bool World::autonomous_policy(Handle handle) const {
    if (combat_active_learners_.empty()) return false;
    const auto control = combat_control_body(handle);
    const auto *pilot = inspect(control.pilot);
    if (!pilot || !pilot->ai || pilot->role != ActorRole::Field || pilot->controller != Controller::SquadAI ||
        possessed_ == control.body || possessed_ == control.pilot || !adaptive_combat(pilot->faction))
        return false;
    const auto *learner = combat_ai_controller(pilot->faction);
    unsigned model = 0;
    return learner && learner->autonomous() && learner->profile(pilot->base, model);
}

const AutonomousScene *World::autonomous_scene(Handle handle) const {
    const auto pilot = combat_control_body(handle).pilot;
    const auto it = autonomous_scenes_.find(pilot.ref);
    return pilot && it != autonomous_scenes_.end() ? &it->second : nullptr;
}

std::uint64_t World::autonomous_goal(Handle pilot) const {
    const auto *scene = autonomous_scene(pilot);
    return scene ? scene->goal : 0;
}

combat_ai::Credit World::autonomous_goal_credit(Handle pilot) const {
    const auto *scene = autonomous_scene(pilot);
    return scene ? scene->goal_credit : combat_ai::Credit{};
}

std::optional<h3::Vec> World::autonomous_route_goal(Handle pilot) const {
    const auto *scene = autonomous_scene(pilot);
    if (!scene || !scene->goal) return {};
    if (const auto it = lookup(scene->objects, scene->goal); it != scene->objects.end()) {
        const auto &object = it->object;
        return object.approach && terrain_.space().valid(*object.approach) ? *object.approach : object.point;
    }
    const auto *body = inspect(combat_control_body(pilot).body);
    if (body)
        for (const auto &record : body->combat_contacts)
            if (record.ref == scene->goal && !record.confirmed_dead && terrain_.space().valid(record.point))
                return record.point;
    return {};
}

void World::refresh_autonomous_scene(Handle pilot, const Actor &body, AutonomousScene &scene) {
    const auto &space = terrain_.space();
    const auto tick = stats_.ticks;
    std::vector<AutonomousObject> candidates;
    if (autonomous_observe_)
        autonomous_observe_(pilot, body.handle, candidates);
    else {
        if (arena_match_)
            for (const auto &post : arena_match_->controls())
                candidates.push_back({.id = autonomous_object_id(AutonomousKind::Site, post.building.ref),
                    .kind = AutonomousKind::Site, .point = post.point, .team = post.owner,
                    .knowledge = AutonomousKnowledge::Public, .contested = post.contested,
                    .progress = post.duration ? static_cast<float>(post.progress) / post.duration : 0.f,
                    .use_radius = post.radius,
                    // Authored banner anchors sit slightly above the physical
                    // foundation ground. Navigation needs an admitted feet
                    // point while the observed landmark and its ID stay exact.
                    .approach = walking_surface(post.point, post.point, catalog_.units.at(body.base).radius)});
        for (const auto &outpost : outposts_)
            if (outpost.building)
                candidates.push_back({.id = autonomous_object_id(AutonomousKind::Site, outpost.building->handle.ref),
                    .kind = AutonomousKind::Site, .point = outpost.rally, .team = outpost.owner,
                    .knowledge = AutonomousKnowledge::Public, .contested = outpost.under_attack, .use_radius = outpost.radius});
    }
    for (const auto slot : ground_effect_props_) {
        const auto &prop = objects_[slot];
        if (prop.ground_effect.type != GroundEffectType::Swiftness && prop.ground_effect.type != GroundEffectType::Renewal &&
            prop.ground_effect.type != GroundEffectType::Fury) continue;
        if (std::ranges::any_of(candidates, [&](const auto &entry) {
                return entry.kind == AutonomousKind::Pickup && space.dist(entry.point, prop.position) < .2;
            })) continue;
        candidates.push_back({.id = autonomous_object_id(AutonomousKind::Pickup, prop.handle.ref),
            .kind = AutonomousKind::Pickup, .point = prop.position, .team = prop.faction,
            .knowledge = AutonomousKnowledge::Landmark, .available = prop.enabled,
            .variant = static_cast<int>(prop.ground_effect.type), .sight_range = 16,
            .use_radius = prop.ground_effect.trigger_radius});
    }

    const auto eye = space.offset(body.position, 0, 1.35, 0);
    std::vector<AutonomousSighting> next;
    next.reserve(std::max(scene.objects.size(), candidates.size()));
    for (const auto &object : candidates) {
        if (!object.id || !space.valid(object.point) || static_cast<unsigned>(object.kind) >= kind_count) continue;
        const bool in_range = object.sight_range > 0 &&
            space.distance_key(body.position, object.point) <= space.distance_limit(object.sight_range);
        const bool seen = in_range && visible_at(eye, space.offset(object.point, 0, .35, 0));
        if (object.knowledge == AutonomousKnowledge::Public || seen) {
            next.push_back({object, tick, true, seen});
            continue;
        }
        if (object.knowledge == AutonomousKnowledge::Landmark) {
            const auto saved = lookup(scene.objects, object.id);
            if (saved != scene.objects.end() && saved->state_known && tick - saved->seen_tick <= memory_ticks) {
                next.push_back(*saved);
                next.back().visible = false;
            } else next.push_back({landmark(object), 0, false, false});
        }
    }
    for (const auto &previous : scene.objects)
        if (previous.object.knowledge == AutonomousKnowledge::Local && tick - previous.seen_tick <= memory_ticks &&
            lookup(next, previous.object.id) == next.end()) {
            next.push_back(previous);
            next.back().visible = false;
        }
    bound_scene(next, scene.goal, space, body.position);
    scene.objects = std::move(next);
    scene.refreshed = tick;
    scene.body = body.handle.ref;
}

void World::autonomous_objectives(combat_ai::Sample &sample, Handle pilot, Handle handle) {
    namespace ai = combat_ai;
    const auto *body = inspect(handle);
    const auto control = combat_control_body(pilot);
    if (!body || control.pilot != pilot || control.body != handle) return;
    auto &scene = autonomous_scenes_[pilot.ref];
    if (scene.body && scene.body!=handle.ref) scene.team={};
    if (scene.body != handle.ref || stats_.ticks - scene.refreshed >= scene_period)
        refresh_autonomous_scene(pilot, *body, scene);

    const auto &space = terrain_.space();
    const auto frame = space.frame(body->position, body->yaw);
    auto &observation = sample.autonomous_observation;
    const auto *controller=combat_ai_controller(body->faction);
    const bool typed_model=controller && controller->weight_set()==ai::WeightSet::AutonomousTypedClocked;
    const bool field=controller && controller->field_policy();
    namespace fq=combat_ai::field;
    if(field)std::fill(observation.self.begin()+fq::GateSlot,observation.self.begin()+fq::FeedbackEnd,0.f);
    if(typed_model) {
        scene.typed_scene_slots.resize(scene_rows);std::vector<std::uint64_t> admitted;
        for(const auto &s:scene.objects) admitted.push_back(s.object.id);
        ai::typed_retain_slots(scene.typed_scene_slots,admitted);
    }
    const bool use_allowed = (observation.trigger_mask & (1U << ai::AutoUse)) && !body->action_disabled(time());
    bool can_use = false;
    std::optional<h3::Vec> departure;
    bool friendly_stand=false,rival_stand=false;
    h3::Frame outward{};
    for (unsigned i = 0; i < scene.objects.size(); ++i) {
        const auto &sighting = scene.objects[i];
        const auto &object = sighting.object;
        const unsigned index = ai::autonomous_actor_rows + (typed_model?ai::typed_bind_slot(scene.typed_scene_slots,object.id):i);
        sample.autonomous_ids[index] = object.id;
        auto &typed=observation.typed.objects[index];
        typed.valid=1;typed.identity=object.id;typed.parent=object.parent;typed.state_known=sighting.state_known;
        typed.direction_known=has_direction(space,body->position,object.point);
        typed.velocity_known=sighting.state_known && typed.direction_known && h3::finite(object.velocity);
        typed.fine_kind=static_cast<unsigned>(object.kind);typed.knowledge=static_cast<unsigned>(object.knowledge);
        typed.variant=object.variant;
        typed.scene_seconds=object.seconds;typed.current_goal=scene.goal==object.id;
        typed.current_focus=body->autonomous_outcome.focus==object.id;
        auto &row = observation.objects[index];
        const double distance = space.dist(body->position, object.point);
        if (has_direction(space, body->position, object.point)) {
            const auto delta = space.log(body->position, object.point);
            row[ai::AutoForward] = static_cast<float>(space.dot(delta, frame.north));
            row[ai::AutoRight] = static_cast<float>(space.dot(delta, frame.east));
            row[ai::AutoUp] = static_cast<float>(space.dot(delta, frame.up));
            if (sighting.state_known && h3::finite(object.velocity)) {
                const auto v = space.transport(object.point, body->position, object.velocity);
                row[ai::AutoObjectVelocityForward] = static_cast<float>(space.dot(v, frame.north));
                row[ai::AutoObjectVelocityRight] = static_cast<float>(space.dot(v, frame.east));
                row[ai::AutoObjectVelocityUp] = static_cast<float>(space.dot(v, frame.up));
            }
        }
        row[ai::AutoPresent] = 1;
        row[ai::AutoKind] = static_cast<float>(network_kind(object.kind));
        row[ai::AutoDistance] = static_cast<float>(distance);
        row[ai::AutoAge] = sighting.state_known ? static_cast<float>((stats_.ticks - sighting.seen_tick) * limits::step) : -1.f;
        row[ai::AutoRelation] = valid_faction(object.team) ? static_cast<float>(relation(body->faction, object.team)) : 0.f;
        row[ai::AutoVisible] = sighting.visible;
        if(field && object.kind==AutonomousKind::Stand && field_team::public_post(sighting)) {
            friendly_stand|=row[ai::AutoRelation]>0;
            rival_stand|=row[ai::AutoRelation]<0;
        }
        row[ai::AutoHealthFraction] = sighting.state_known ? object.health : 0.f;
        row[ai::AutoRadius] = static_cast<float>(object.use_radius);
        row[ai::AutoFocusEligible] = sighting.state_known && (sighting.visible || object.knowledge == AutonomousKnowledge::Public);
        row[ai::AutoGoalEligible] = 1;
        const bool usable = use_allowed && autonomous_use_ && sighting.state_known && object.interactable &&
            (sighting.visible || object.knowledge == AutonomousKnowledge::Public) && distance <= object.use_radius;
        row[ai::AutoUseEligible] = usable;
        can_use |= usable;
        row[ai::AutoOccupied] = object.occupied;
        // Stable world keys bind commands externally. Only a within-world key
        // and parent relation enter the observations, never a process address.
        row[ai::AutoIdLow] = static_cast<float>(object.id & 0xffffU) / 65536.f;
        row[ai::AutoIdHigh] = static_cast<float>((object.id >> 16) & 0xffffU) / 65536.f;
        row[ai::AutoStateBegin + static_cast<unsigned>(object.kind)] = 1.f;
        constexpr unsigned state = ai::AutoStateBegin + kind_count;
        static_assert(state + 18 < ai::autonomous_object_values);
        row[state] = sighting.state_known;
        row[state + 1] = object.available; row[state + 2] = object.contested;
        row[state + 3] = object.carried; row[state + 4] = object.dropped; row[state + 5] = object.breached;
        row[state + 6] = object.progress; row[state + 7] = std::log1p(std::max(0.f, object.seconds));
        row[state + 8] = static_cast<float>(object.variant);
        row[state + 9] = object.knowledge != AutonomousKnowledge::Local;
        row[state + 10] = scene.goal == object.id;
        row[state + 11] = object.parent != 0;
        row[state + 12] = static_cast<float>(object.parent & 0xffffU) / 65536.f;
        row[state + 13] = static_cast<float>((object.parent >> 16) & 0xffffU) / 65536.f;
        row[state + 14] = object.parent == scene.goal && scene.goal != 0;
        row[state + 15] = object.move_speed;
        row[state + 16] = object.weapon_range;
        row[state + 17] = object.mobile;
        row[state + 18] = object.has_launcher;
        // Only a friendly, public gate with a mapped outward approach
        // supplies a departure frame. Recompute all distances at the body's
        // current position. The slot is used only to bind the goal scorer.
        if(field && !observation.self[fq::GateSlot] && object.kind==AutonomousKind::Gate &&
           object.knowledge==AutonomousKnowledge::Public && object.team==body->faction &&
           sighting.state_known && typed.direction_known && object.approach && space.valid(*object.approach) &&
           has_direction(space,object.point,*object.approach)) {
            const auto basis=space.frame(object.point);
            const auto road=space.log(object.point,*object.approach);
            const double x=space.dot(road,basis.east),z=space.dot(road,basis.north);
            if(std::hypot(x,z)>.01) {
                const double heading=std::atan2(x,z);
                const auto gate=space.frame(object.point,heading);
                departure=object.point;
                outward=gate;
                const auto offset=space.log(object.point,body->position);
                const double turn=space.transport_yaw(object.point,body->position,heading)-body->yaw;
                auto &s=observation.self;
                s[fq::GateSlot]=float(index+1);
                s[fq::GateOpen]=float(object.breached);
                s[fq::GateDepth]=float(space.dot(offset,gate.north));
                s[fq::GateLateral]=float(space.dot(offset,gate.east));
                s[fq::GateForward]=float(std::cos(turn));s[fq::GateRight]=float(std::sin(turn));
            }
        }
    }
    // Both positions are on the public map. Derive the chart after binding
    // all the scene slots, including when the gate appeared after the sites.
    if (departure || (friendly_stand && rival_stand)) {
        field_team::receive(scene,stats_.ticks,body->faction,observation.self[ai::AutoLifeSeedReal],
            autonomous_scenes_,[&](RefId ref,RefId advertised) {
                const auto other=entities_.resolve(ref);
                const auto other_control=combat_control_body(other);
                if(!other || other_control.pilot!=other || other_control.body.ref!=advertised)return 0;
                const auto *peer=inspect(other_control.body);
                if(!peer || peer->faction!=body->faction || !autonomous_policy(other))return 0;
                return peer->base==body->base?2:1;
            },autonomous_objective_stats_);
        observation.self[fq::CanConsult]=float(field_team::ready(scene.team,stats_.ticks));
        for (unsigned i=0; i<scene.objects.size(); ++i) {
            const auto &sighting=scene.objects[i];
            const auto &site=sighting.object;
            if(!field_team::public_post(sighting))continue;
            const unsigned index=ai::autonomous_actor_rows+(typed_model?ai::typed_bind_slot(scene.typed_scene_slots,site.id):i);
            auto &r=observation.objects[index];
            if(site.kind==AutonomousKind::Stand) {
                // Only stationary public markers can carry announcements.
                // Moving carriers and local sightings are never broadcast.
                field_team::inform(scene.team,stats_.ticks,site.id,r);
                continue;
            }
            if(!departure || !has_direction(space,*departure,site.point))continue;
            const auto delta=space.log(*departure,site.point);
            r[fq::MappedPost]=1;
            r[fq::PostForward]=float(space.dot(delta,outward.north));
            r[fq::PostRight]=float(space.dot(delta,outward.east));
            // A public banner can be challenged. Actual use still requires
            // the body's present eligibility, distance and native validation.
            r[fq::CanChannel]=float(site.interactable);
            field_team::inform(scene.team,stats_.ticks,site.id,r);
        }
    }
    if (!can_use) observation.trigger_mask &= ~(1U << ai::AutoUse);
    if (!scene.goal) observation.trigger_mask &= ~(1U << ai::AutoFollowRoute);
    observation.self[ai::AutoContextBegin] = scene.goal != 0;
    observation.self[ai::AutoContextBegin + 1] = scene.last_use_accepted;
    AutonomousMatchContext hud{};
    if (autonomous_match_context_) hud = autonomous_match_context_(pilot);
    else if (arena_match_) {
        hud.team_score = static_cast<float>(arena_match_->score(body->faction));
        for (int faction = 0; faction < static_cast<int>(faction_count()); ++faction)
            if (faction != body->faction)
                hud.opposing_score = std::max(hud.opposing_score, static_cast<float>(arena_match_->score(faction)));
        hud.score_limit = static_cast<float>(arena_match_->rules().score_limit);
        hud.seconds_left = static_cast<float>(arena_match_->seconds_left(stats_.ticks));
    }
    if(field && !combat && hud.staging) {
        observation.weapon_mask=1;
        observation.trigger_mask&=(1u<<ai::AutoSprint)|(1u<<ai::AutoFollowRoute);
        observation.self[ai::AutoMountAvailable]=0;
    }
    observation.self[ai::AutoContextBegin + 2] = hud.team_score / std::max(1.f, hud.score_limit);
    observation.self[ai::AutoContextBegin + 3] = hud.opposing_score / std::max(1.f, hud.score_limit);
    observation.self[ai::AutoContextBegin + 4] = hud.seconds_left;
    observation.self[ai::AutoContextBegin + 5] = hud.carrying;
    observation.self[ai::AutoContextBegin + 6] = hud.score_limit;
}

void World::apply_autonomous_objective(Handle pilot, Handle handle, const combat_ai::Choice &choice) {
    const auto control = combat_control_body(pilot);
    if (!choice.autonomous || !autonomous_policy(pilot) || control.pilot != pilot || control.body != handle) return;
    auto entry = autonomous_scenes_.find(pilot.ref);
    if (entry == autonomous_scenes_.end()) return;
    auto &scene = entry->second;
    if (scene.body != handle.ref || (scene.last_decision && scene.last_decision >= choice.tick)) return;
    scene.last_decision = choice.tick;
    const auto &action = *choice.autonomous;
    if (scene.goal != action.goal_id) {
        release_objective_credit(scene.goal_credit, combat_ai::ObjectiveRetention::Goal);
        scene.goal = action.goal_id;
        if (scene.goal && !autonomous_route_goal(pilot)) scene.goal = 0;
        scene.goal_credit = scene.goal ? retain_objective_credit(choice.credit, combat_ai::ObjectiveRetention::Goal)
                                     : combat_ai::Credit{};
        ++autonomous_objective_stats_.goal_changes;
    }
    if(const auto *body=inspect(handle); body && (choice.consult_team || scene.team.request)) {
        const auto *controller=combat_ai_controller(body->faction);
        if(controller && controller->field_policy())
            field_team::announce(scene,stats_.ticks,choice.consult_team,body->faction,
                                 terrain_.space(),body->position,autonomous_objective_stats_);
    }
    const bool pressed = action.pressed(combat_ai::AutoUse);
    const bool edge = pressed && !scene.used;
    scene.used = pressed;
    if (!edge || !autonomous_use_ || !action.use_id) return;
    ++autonomous_objective_stats_.use_requests;
    scene.last_use_accepted = false;
    const auto found = lookup(scene.objects, action.use_id);
    const auto *body = inspect(handle);
    if (!body || body->action_disabled(time()) || found == scene.objects.end() || !found->state_known || !found->object.interactable ||
        (!found->visible && found->object.knowledge != AutonomousKnowledge::Public)) return;
    if (terrain_.space().dist(body->position, found->object.point) > found->object.use_radius) return;
    // The mode re-resolves the chosen ID against live ownership, range, seat
    // occupancy and current match state. A stale choice cannot select a neighbor.
    if (body->mount.traveling()) use_mount(handle);
    if (!autonomous_use_(pilot, handle, action.use_id, choice.credit)) return;
    ++autonomous_objective_stats_.uses_accepted;
    if (auto *physical = entities_.get(handle))
        physical->autonomous_outcome.accepted_triggers |= 1U << combat_ai::AutoUse;
    // Using a seat or another object can change controllers during the callback.
    if (const auto current = autonomous_scenes_.find(pilot.ref); current != autonomous_scenes_.end()) {
        current->second.last_use_accepted = true;
        current->second.body = 0;
    }
}
} // namespace curved
