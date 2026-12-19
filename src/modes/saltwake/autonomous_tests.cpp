#include "modes/saltwake/match.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace curved::saltwake {
namespace {
using namespace combat_ai;
void check(bool value, const char *message) { if (!value) throw std::runtime_error(message); }

// A command oracle at the actual compute boundary. These deterministic heads
// verify native actuation and credit; they do not stand in for trained weights.
class ForcedPolicy final : public Compute {
  public:
    unsigned submissions = 0;
    std::function<void(const AutonomousInput &, AutonomousOutput &)> policy;
    bool submit_inference(std::span<const ModelBank>, std::span<const NetworkInput>) override { return false; }
    Poll read_inference(std::span<NetworkOutput>) override { return Poll::Failed; }
    bool submit_training(const Weights &, const Weights &, std::span<const Sequence>) override { return false; }
    Poll read_training(Weights &) override { return Poll::Failed; }
    bool submit_autonomous_inference(std::span<const ModelBank>, std::span<const AutonomousInput> input) override {
        ++submissions;
        output_.assign(input.size(), {});
        for (std::size_t i = 0; i < input.size(); ++i) {
            auto &out = output_[i];
            out.heads[2 + static_cast<unsigned>(Intent::Route)] = {30.f, 0.f};
            out.focus_logits[autonomous_none] = out.goal_logits[autonomous_none] = 30.f;
            if (policy) policy(input[i], out);
        }
        return true;
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> output) override {
        if (output.size() != output_.size()) return Poll::Failed;
        std::ranges::copy(output_, output.begin());
        return Poll::Ready;
    }
    std::string_view device() const override { return "saltwake forced native-command fixture"; }
  private:
    std::vector<AutonomousOutput> output_;
};

Profiles profiles() {
    Profiles result{};
    for (unsigned i = 0; i < result.size(); ++i) {
        result[i].base = roles[i];
        result[i].intents[0] = Intent::Wait;
        result[i].count = 1;
    }
    return result;
}
Rules rules() {
    Rules result;
    result.preparation = 1; result.opening = 2; result.capture = 3;
    result.population_cap = 2; result.resource_period = ticks(1000);
    return result;
}
bool place(World &world, const Battlefield &field, Handle body, h3::Vec point) {
    const auto *actor = world.inspect(body);
    if (!actor) return false;
    const auto radius = world.catalog().units.at(actor->base).radius;
    for (double x : {0., -1.8, 1.8, -3., 3.}) for (double z : {0., 1.5, -1.5, 3., -3.}) {
        const auto desired = field.terrain.space().offset(point, x, 0, z);
        const auto foot = world.walking_surface(desired, point, radius);
        if (foot && world.teleport(body, *foot)) return true;
    }
    return false;
}
void capture(Match &match, const Battlefield &field, Handle actor, unsigned site) {
    check(place(match.world(), field, actor, field.nodes[site].flag), "Forced fixture reaches a supported banner");
    check(match.interact_object(actor, actor, autonomous_object_id(AutonomousKind::Site, site + 1)), "Forced fixture opens its chosen banner");
    for (Tick i = 0; i < match.rules().opening + match.rules().capture + 1; ++i) match.step();
    check(match.nodes()[site].owner == match.world().inspect(actor)->faction, "Forced fixture completes native capture");
}
void enable_only(World &world, Handle pilot) {
    for (const auto handle : world.actors()) world.set_ai(handle, handle == pilot);
    world.ai = world.combat = true;
}
float latent(double value) { return std::atanh(static_cast<float>(std::clamp(value, -.98, .98))); }
void button(AutonomousOutput &out, AutonomousTrigger trigger) { out.heads[2 + autonomous_weapons + trigger] = {30.f, 0.f}; }
void aim_command(const AutonomousInput &input, AutonomousOutput &out, const World &world, Handle pilot,
                 h3::Vec target, bool fire) {
    const auto *body = world.inspect(world.combat_control_body(pilot).body);
    if (!body) return;
    const auto &space = world.terrain().space();
    const auto launch = space.offset(body->position, 0, 2.4, 0);
    const auto ray = space.log(launch, target);
    const auto frame = space.frame(launch);
    const double east = space.dot(ray, frame.east), north = space.dot(ray, frame.north);
    const double yaw = std::atan2(east, north), pitch = std::atan2(space.dot(ray, frame.up), std::hypot(east, north));
    const double yaw_error = std::remainder(yaw - body->yaw, 2 * std::numbers::pi);
    const double pitch_error = pitch - body->facing_pitch;
    const double rate = input.observation.self[AutoLookRateLimit];
    if (rate > 0) out.heads[0] = {latent(yaw_error / (.2 * rate)), latent(pitch_error / (.2 * rate))};
    if (fire && std::abs(yaw_error) < .10 && std::abs(pitch_error) < .10) {
        out.heads[2 + static_cast<unsigned>(Intent::Route)] = {};
        out.heads[2 + static_cast<unsigned>(Intent::Primary)] = {30.f, 0.f};
        button(out, AutoRelease);
    }
}
}

void run_autonomous_checks(const Catalog &catalog, const Battlefield &field) {
    const auto &space = field.terrain.space();
    auto compute = std::make_unique<ForcedPolicy>();
    auto *forced = compute.get();
    LearnerOptions options; options.weights = WeightSet::AutonomousComplex;
    Learner learner(profiles(), {}, std::move(compute), options);
    {
        learner.mode(Mode::Learn);
        Match match(catalog, field, rules()); auto &world = match.world();
        world.ai = false; match.watch(); match.step(); world.combat = false;
        const auto pilot = match.fighter(0, 0);
        capture(match, field, pilot, Docks);
        const auto glaive = match.vehicles()[5].body;
        check(bool(glaive), "Forced autonomous test uses the real Docks Glaive");
        const auto &gate_site = field.keeps[1].gates[0];
        const auto fire_point = field.terrain.surface(space.exp(gate_site.point,
            space.unit(space.log(gate_site.point, gate_site.approach)) * 28.));
        check(place(world, field, glaive, fire_point), "Docks Glaive has a supported native firing position");
        check(place(world, field, pilot, world.inspect(glaive)->position) && world.board_vehicle(pilot, glaive), "Living field pilot boards Docks Glaive");
        const auto gate = match.gates()[1][0].body;
        const auto gate_object = std::ranges::find(world.objects(), gate, &WorldObject::handle);
        const auto elevated = space.lift(space.ground(world.inspect(glaive)->position),
            space.height(gate_object->position) + std::min(5., gate_object->height * .5));
        const auto target = closest_body_point(*gate_object, space, elevated);
        forced->policy = [&](const auto &input, auto &out) { aim_command(input, out, world, pilot, target, true); };
        enable_only(world, pilot);
        // Native boarding carries the pilot's AI enable state into the rig.
        world.set_ai(glaive, true);
        world.attach_combat_ai(&learner);
        const double health = world.object(gate)->health;
        bool credited_projectile = false;
        for (unsigned i = 0; i < 600 && world.object(gate)->health >= health; ++i) {
            match.step();
            for (const auto &shot : world.projectiles())
                if (shot.source == glaive.ref && shot.learning_credit.source == pilot.ref && shot.learning_credit)
                    credited_projectile = true;
        }
        std::cout << "Glaive outcome: shots " << world.stats().shots << ", gate " << health << " -> " << world.object(gate)->health
                  << ", pilot credit " << credited_projectile << ", objective rewards " << learner.stats().objective_rewards << '\n' << std::flush;
        const auto *physical = world.inspect(glaive);
        const auto *decision = learner.last_choice(pilot.ref);
        check(physical && world.inspect(pilot), "Glaive and its pilot remain live through the commanded shot fixture");
        std::cout << "Glaive control: submissions " << forced->submissions << ", decisions " << learner.stats().decisions[0]
                  << ", GPU " << learner.stats().gpu_inferences << ", missed " << learner.stats().missed
                  << ", pilot AI " << world.inspect(pilot)->ai << ", body AI " << physical->ai
                  << ", owned " << world.autonomous_policy(glaive) << ", phase " << int(physical->weapon.phase)
                  << ", yaw " << physical->yaw << ", pitch " << physical->facing_pitch
                  << ", choice " << (decision ? int(decision->intent) : -1)
                  << ", trigger " << (decision && decision->autonomous ? decision->autonomous->triggers : 0)
                  << ", battle " << int(match.phase()) << '\n' << std::flush;
        if (world.stats().shots == 0) {
            // On a failed fixture, inspect the same physical muzzle/facing
            // through the existing player preview without releasing a shot.
            const double yaw = physical->yaw, pitch = physical->facing_pitch;
            if (world.possess(glaive)) {
                PlayerIntent preview; preview.facing = true; preview.facing_yaw = yaw;
                preview.facing_pitch = pitch; preview.primary = true;
                world.player_intent(preview); world.step();
                if (const auto &aim = world.siege_aim())
                    std::cout << "Glaive rejected-shot preview: range " << aim->range << ", too_close " << aim->too_close
                              << ", obstacle " << aim->obstacle.ref << '\n' << std::flush;
                world.release();
            }
        }
        check(credited_projectile, "Docks Glaive projectile retains its physical shooter and learned pilot decision credit");
        check(world.object(gate)->health < health && learner.stats().objective_rewards > 0,
              "Pilot-commanded Glaive projectile causes native gate damage and returns objective credit");
        check(world.inspect(pilot) && world.inspect(pilot)->vehicle == glaive && learner.last_choice(pilot.ref) && !learner.last_choice(glaive.ref),
              "Glaive control keeps the pilot's recurrent policy identity");
        std::cout << "autonomous Docks Glaive projectile and actual gate credit passed\n" << std::flush;
    }
    {
        learner.mode(Mode::Frozen);
        Match match(catalog, field, rules()); auto &world = match.world();
        world.ai = false; match.watch(); match.step(); world.combat = false;
        const auto pilot = match.fighter(0, 0);
        capture(match, field, pilot, Hangar);
        check(place(world, field, pilot, field.boarding_post) &&
              match.interact_object(pilot, pilot, autonomous_object_id(AutonomousKind::Portal, 101)),
              "Autonomous deck fixture takes the native owned Hangar portal");
        Handle gun{};
        const auto ship_handle = world.objects()[field.ships[0]].handle;
        for (const auto handle : world.actors())
            if (const auto *actor = world.inspect(handle); actor && actor->attached_to == ship_handle) { gun = handle; break; }
        check(gun && space.dist(world.inspect(pilot)->position, world.inspect(gun)->position) > 5.,
              "Hangar arrival begins outside cannon boarding reach");
        const auto gun_id = autonomous_object_id(AutonomousKind::Seat, gun.ref);
        unsigned use_phase = 0;
        forced->policy = [&](const auto &input, auto &out) {
            for (unsigned row = autonomous_actor_rows; row < autonomous_objects; ++row) {
                const auto &object = input.observation.objects[row];
                if (object[AutoPresent] <= 0 || object[AutoKind] != float(AutonomousObjectKind::Seat) ||
                    std::abs(object[AutoIdLow] - float(gun_id & 0xffffU) / 65536.f) > 1e-7f ||
                    std::abs(object[AutoIdHigh] - float((gun_id >> 16) & 0xffffU) / 65536.f) > 1e-7f) continue;
                out.goal_logits[autonomous_none] = 0; out.goal_logits[row] = 30.f;
                if (object[AutoUseEligible] > 0) { if (++use_phase % 2) button(out, AutoUse); }
                else {
                    const double forward = object[AutoForward], right = object[AutoRight], length = std::hypot(forward, right);
                    if (length > .01) out.heads[1] = {latent(.8 * forward / length), latent(.8 * right / length)};
                }
            }
        };
        enable_only(world, pilot); world.attach_combat_ai(&learner);
        const auto path_failures = world.stats().path_failures;
        const auto before = world.inspect(pilot)->position;
        for (unsigned i = 0; i < unsigned(240*world_scale) && !world.inspect(pilot)->vehicle; ++i) match.step();
        std::cout << "Deck walk outcome: seat " << world.inspect(pilot)->vehicle.ref << ", selected " << gun.ref
                  << ", distance " << space.dist(world.inspect(pilot)->position, world.inspect(gun)->position)
                  << ", decisions " << learner.stats().decisions[0] << ", missed " << learner.stats().missed << '\n' << std::flush;
        check(world.inspect(pilot)->vehicle == gun && space.dist(before, world.inspect(pilot)->position) > 2.,
              "Continuous learned body-local movement traverses the moving deck and boards the selected cannon");
        check(world.stats().path_failures == path_failures,
              "Moving deck local controls do not require admission to the static route graph");
        const auto gun_before = world.inspect(gun)->position;
        forced->policy = [](const auto &input, auto &out) {
            const double rate = input.observation.self[AutoLookRateLimit];
            if (rate > 0) out.heads[0] = {latent(.8 / rate), 0};
        };
        double turned_by = 0;
        for (unsigned i = 0; i < 360; ++i) {
            const auto old_position = world.inspect(gun)->position;
            const auto old_yaw = world.inspect(gun)->yaw;
            match.step();
            turned_by += std::abs(std::remainder(world.inspect(gun)->yaw -
                space.transport_yaw(old_position, world.inspect(gun)->position, old_yaw), 2 * std::numbers::pi));
            if (turned_by > .4 && space.dist(gun_before, world.inspect(gun)->position) > .05) break;
        }
        const auto *turned = world.inspect(gun);
        check(turned_by > .35 && space.dist(gun_before, turned->position) > .05,
              "Attached neural cannon turns independently while its airship physically moves");
        const auto yaw_synced = turned->yaw;
        world.sync_vehicle_passengers(); world.sync_vehicle_passengers();
        check(std::abs(std::remainder(world.inspect(gun)->yaw - yaw_synced, 2 * std::numbers::pi)) < 1e-7 &&
              world.movement_propulsion(gun).platform_present,
              "Repeated attachment synchronization preserves learned gun yaw and measured platform motion");

        const auto ship = world.object(ship_handle);
        // Across the open main deck: the diagonal toward the forward port
        // station crosses native fittings and is not a clear shot fixture.
        const auto victim_point = field.authored_local(ship->position,ship->yaw,5.,ship_deck(0),3.5);
        const auto victim_floor = world.walking_surface(victim_point, victim_point, .43);
        check(bool(victim_floor), "Cannon target has a native supported deck position");
        const auto victim = world.spawn("core:swordsman", 1, *victim_floor, 0, ActorRole::Npc);
        check(bool(victim), "Native cannon target spawn");
        world.set_ai(victim, false);
        world.set_value(victim, Value::MaxHealth, 1000.); world.set_actor_value(victim, Value::HealthCurrent, 1000.);
        check(world.visible_at(space.offset(world.inspect(gun)->position, 0, 2.4, 0),
                               space.offset(world.inspect(victim)->position, 0, .9, 0)),
              "Cannon fixture has native unoccluded muzzle-to-body sight across its clear supported deck");
        forced->policy = [&](const auto &input, auto &out) {
            if (const auto *target_actor = world.inspect(victim)) {
                const auto *body = world.inspect(gun);
                const auto &attack = catalog.attacks.at(catalog.units.at(body->base).attack);
                const auto launch = space.offset(body->position, 0, 2.4, 0);
                const auto target = space.offset(target_actor->position, 0, .9, 0);
                const auto inherited_motion = space.transport(target_actor->position, target, target_actor->platform_velocity);
                // A station swung around a route corner can briefly outrun
                // its shot. The fixture's intercept oracle must not diverge
                // or demand a hit outside the native five-second flight.
                if(space.norm(inherited_motion)>=attack.flight_speed*.9) {
                    aim_command(input,out,world,pilot,target,false);return;
                }
                const double range = std::min({attack.reach(body->values), space.radius() * 3., attack.flight_speed * 5.});
                const double arc = std::max(.6, range * attack.arc);
                double flight = std::min(5.,space.dist(launch, target) / attack.flight_speed);
                auto aim = target;
                // An explicit test command oracle accounts for the known
                // transport and authored drop. Runtime bots receive no such
                // solved angle or target-leading path.
                for (unsigned i = 0; i < 5; ++i) {
                    aim = space.exp(target, inherited_motion * flight);
                    const double drop = attack.trajectory == Trajectory::Arc
                        ? 4 * arc * std::pow(flight * attack.flight_speed / range, 2) : 0.;
                    aim = space.offset(aim, 0, drop, 0);
                    flight = std::min(5.,space.dist(launch, aim) / attack.flight_speed);
                }
                aim_command(input, out, world, pilot, aim, true);
            }
        };
        const double health = world.inspect(victim)->values.health();
        const auto shots_before = world.stats().shots;
        unsigned contacts = 0;
        for (unsigned i = 0; i < 600 && world.inspect(victim) && world.inspect(victim)->values.health() >= health; ++i) {
            match.step();
            for (const auto &event : world.events()) if (event.kind == Feedback::Stone && contacts++ < 6) {
                const auto current_ship = world.object(ship_handle);
                const auto frame = space.frame(current_ship->position, current_ship->yaw);
                const auto delta = space.log(current_ship->position, event.position);
                const auto obstacle = std::ranges::find_if(world.objects(), [&](const auto &object) {
                    return object.enabled && object_overlap(object, space, event.position, .3, .6);
                });
                std::cout << "Cannon contact: " << event.cue << ", local " << space.dot(delta, frame.east) << ','
                          << space.dot(delta, frame.up) << ',' << space.dot(delta, frame.north) << ", obstacle "
                          << (obstacle == world.objects().end() ? "body/ground" : obstacle->name) << '\n' << std::flush;
            }
        }
        std::cout << "Cannon outcome: shots " << world.stats().shots - shots_before << ", target " << health << " -> "
                  << (world.inspect(victim) ? world.inspect(victim)->values.health() : 0.) << '\n' << std::flush;
        check(world.stats().shots > shots_before && (!world.inspect(victim) || world.inspect(victim)->values.health() < health),
              "Neural deck cannon commands release native projectiles along learned facing and damage a physical actor");
        check(world.inspect(pilot) && world.inspect(pilot)->vehicle == gun && learner.last_choice(pilot.ref) && !learner.last_choice(gun.ref),
              "Airship cannon keeps its field pilot identity through movement, turning and firing");
        std::cout << "autonomous Hangar transfer, moving deck walk, independent cannon yaw and physical projectile passed\n" << std::flush;
    }
}
} // namespace curved::saltwake
