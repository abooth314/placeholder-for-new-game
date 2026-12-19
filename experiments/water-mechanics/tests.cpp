#include "ai.hpp"
#include "effects.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace curved;
using namespace curved::water;
namespace {
void require(bool value, const char *message) { if (!value) throw std::runtime_error(message); }
void near(double a, double b, double eps = 1e-7) { require(std::abs(a - b) < eps, "numeric mismatch"); }
template<class F> void rejects(F fn) {
    bool rejected = false;
    try { fn(); } catch (const std::invalid_argument &) { rejected = true; }
    require(rejected, "invalid input accepted");
}
Column pool{true, 1, 0, -12};
Rules rules;
Body body;
Capabilities caps;
h3::Space space;
Motion motion(double height, Intent in = {}, Mode previous = Mode::Dry, Capabilities c = {}) {
    return propose_motion(space, space.point(0, 0, height), pool, body, c, in, previous, {}, 1. / 30, rules);
}
EntryQuery entry() { return {true, true, true, false, false, true, 30, 6, 6}; }
} // namespace
int main() {
    unsigned passed = 0, failed = 0;
    auto test = [&](const char *name, const std::function<void()> &fn) {
        try { fn(); ++passed; std::cout << "PASS " << name << '\n'; }
        catch (const std::exception &e) { ++failed; std::cerr << "FAIL " << name << ": " << e.what() << '\n'; }
    };
    test("rules reject NaN and invalid thresholds", [] {
        auto r = rules; r.swim_ratio = std::numeric_limits<double>::quiet_NaN(); rejects([&] { validate(r); });
        r = rules; r.swim_leave_fraction = .8; rejects([&] { validate(r); });
        auto c = caps; c.swim_multiplier = -1; rejects([&] { validate(rules, body, c); });
    });
    test("land speed is preserved and wading slows progressively", [] {
        Intent in; in.forward = 1;
        const auto dry = motion(1, in), shallow = motion(-.2, in), deep = motion(-.9, in);
        require(dry.mode == Mode::Dry && shallow.mode == Mode::Wade && deep.mode == Mode::Wade, "wrong medium");
        near(space.norm(dry.velocity), 7);
        require(deep.propulsion_speed < shallow.propulsion_speed && shallow.propulsion_speed < 7, "wading not progressive");
    });
    test("swimming speed and diagonal normalization", [] {
        Intent in; in.forward = in.right = in.vertical = 1;
        const auto m = motion(-5, in);
        require(m.mode == Mode::Submerged, "not underwater");
        near(space.norm(m.velocity), 7 * .675);
    });
    test("reverse speed and sprint use water capabilities", [] {
        Intent in; in.forward = -1; in.sprint = true;
        const auto m = motion(-5, in);
        near(space.norm(m.velocity), 7 * .675 * .7);
        require(m.sprint_ignored, "sprint boosted swimming");
        auto c = caps; c.swim_multiplier = 2;
        in.forward = 1;
        near(space.norm(motion(-5, in, Mode::Submerged, c).velocity), 7 * .675 * 2);
    });
    test("pitch steering preserves physical speed", [] {
        Intent in; in.forward = 1; in.pitch = .6;
        const auto p = space.point(0, 0, -5);
        const auto m = motion(-5, in);
        near(space.norm(m.velocity), 7 * .675);
        near(space.dot(m.velocity, space.up(p)), std::sin(.6) * 7 * .675);
    });
    test("surface buoyancy keeps mouth above water", [] {
        auto p = space.point(0, 0, -1.43);
        for (int i = 0; i < 120; ++i) {
            const auto m = propose_motion(space, p, pool, body, caps, {}, Mode::Surface, {}, 1. / 30);
            require(m.mode == Mode::Surface, "lost surface swim state");
            p = space.exp(p, m.velocity * (1. / 30));
        }
        near(space.height(p) + body.mouth_height, rules.freeboard);
    });
    test("swim transition has hysteresis", [] {
        require(motion(-1.0).mode == Mode::Wade, "entered swim too soon");
        require(motion(-1.0, {}, Mode::Surface).mode == Mode::Surface, "swim flickered at bank");
        require(motion(-.85, {}, Mode::Surface).mode == Mode::Wade, "did not exit water");
    });
    test("mouth probe hysteresis and dry volumes", [] {
        require(!measure(pool, -1.57, body, false).mouth_wet, "wave started false breath loss");
        require(measure(pool, -1.57, body, true).mouth_wet, "wave refilled breath");
        require(!measure(pool, -1.49, body, true).mouth_wet, "mouth never surfaced");
        require(!measure(pool, -20, body, false).mouth_wet, "water leaked below its floor");
        Column dry; require(!measure(dry, -5, body, false).mouth_wet, "dry cave flooded");
    });
    test("nonswimmer sinks and cannot generate swim propulsion", [] {
        auto c = caps; c.can_swim = false;
        Intent in; in.forward = in.vertical = 1;
        const auto m = motion(-4, in, Mode::Dry, c);
        require(m.mode == Mode::Struggling, "nonswimmer got swimmer mode");
        near(m.propulsion_speed, 0);
        near(space.dot(m.velocity, space.up(space.point(0, 0, -4))), -.8);
    });
    test("currents are bounded physical tangents", [] {
        const auto p = space.point(0, 0, -4);
        const auto frame = space.frame(p);
        const auto m = propose_motion(space, p, pool, body, caps, {}, Mode::Submerged, frame.east * 100, 1. / 30);
        near(space.norm(m.velocity), 6);
    });
    test("water walking and deliberate dive are separate requests", [] {
        auto c = caps; c.water_walking = true;
        require(motion(0, {}, Mode::Dry, c).mode == Mode::WaterWalk, "water walk did not support feet");
        Intent in; in.vertical = -1;
        require(motion(0, in, Mode::WaterWalk, c).release_water_walk, "dive did not release water walk");
    });
    test("native movement works in all three metrics", [] {
        for (const auto geometry : {h3::Geometry::Hyperbolic, h3::Geometry::Spherical, h3::Geometry::Flat}) {
            const h3::Space s(48, geometry);
            for (const double radial : {0., 20., 80.}) {
                const auto p = s.point(radial, .7, -4);
                Intent in; in.forward = .8; in.right = .6;
                const auto m = propose_motion(s, p, pool, body, caps, in, Mode::Submerged, {}, 1. / 30);
                const auto next = s.exp(p, m.velocity * (1. / 30));
                require(s.valid(next), "movement left native geometry");
                near(s.dist(p, next), 7 * .675 / 30, 1e-6);
            }
        }
    });
    test("breath warnings and delayed first damage tick", [] {
        auto b = full_breath();
        auto r = advance_breath(b, {true}, caps, 135);
        require(r.low_warning && r.phase == BreathPhase::Low, "missing low warning");
        r = advance_breath(b, {true}, caps, 27);
        require(r.critical_warning && r.phase == BreathPhase::Critical, "missing critical warning");
        r = advance_breath(b, {true}, caps, 18);
        near(b.remaining, 0); near(r.damage_max_health_fraction, 0);
        r = advance_breath(b, {true}, caps, .5); require(!r.drowning_ticks, "premature damage");
        r = advance_breath(b, {true}, caps, .5); require(r.drowning_ticks == 1, "missed damage tick");
        near(r.damage_max_health_fraction, .1);
    });
    test("breath damage is invariant to step partition", [] {
        auto batch = full_breath(), stepped = full_breath();
        const auto all = advance_breath(batch, {true}, caps, 185.75);
        double damage = 0;
        for (int i = 0; i < 743; ++i) damage += advance_breath(stepped, {true}, caps, .25).damage_max_health_fraction;
        near(all.damage_max_health_fraction, damage); near(batch.drowning_clock, stepped.drowning_clock);
    });
    test("air recovery resets drowning and emits a single gasp", [] {
        auto b = full_breath(); advance_breath(b, {true}, caps, 181.4);
        auto r = advance_breath(b, {}, caps, .5);
        require(r.gasp && !r.drowning_ticks, "gasp/recovery wrong");
        near(b.remaining, 2.5); near(b.drowning_clock, 0);
        require(!advance_breath(b, {}, caps, .5).gasp, "gasp repeated");
    });
    test("air pockets and water breathing recover breath", [] {
        auto b = full_breath(); b.remaining = 2;
        require(!advance_breath(b, {true, true}, caps, 2).drowning_ticks, "air pocket drowned actor");
        near(b.remaining, 12);
        auto c = caps; c.water_breathing = true;
        require(advance_breath(b, {true}, c, 60).phase == BreathPhase::Exempt, "breathing exemption missing");
        near(b.remaining, 180);
    });
    test("fatigue requires an authored enabled region", [] {
        auto b = full_breath();
        require(!advance_breath(b, {false, false, true}, caps, 100).fatigue_ticks, "depth automatically caused fatigue");
        auto r = rules; r.fatigue_enabled = true; b = full_breath(r);
        auto c = caps; c.water_breathing = c.water_walking = true;
        const auto result = advance_breath(b, {false, false, true}, c, 61, r);
        require(result.fatigue_ticks == 1 && !result.drowning_ticks, "fatigue tied to head immersion");
    });
    test("dead actors and paused time take no environmental damage", [] {
        auto b = full_breath(); b.remaining = 0;
        require(!advance_breath(b, {true, false, false, false}, caps, 100).drowning_ticks, "dead actor drowned");
        require(!advance_breath(b, {true}, caps, 0).drowning_ticks, "pause advanced timer");
    });
    test("terminal-speed deep entry consumes fall", [] {
        const auto result = resolve_entry(entry());
        require(result.cancel_fall && result.kind == EntryKind::Caught, "deep water did not catch fall");
        near(result.required_depth, 2.85); near(result.downward_speed, 0);
    });
    test("shallow water preserves impact speed", [] {
        auto q = entry(); q.water_depth = .8;
        const auto result = resolve_entry(q);
        require(!result.cancel_fall && result.kind == EntryKind::Shallow, "puddle granted fall immunity");
        near(result.downward_speed, 30);
    });
    test("entry checks actual full-body lane and first solid", [] {
        auto q = entry(); q.clear_descent = .5;
        require(resolve_entry(q).kind == EntryKind::Obstructed, "submerged rock ignored");
        q = entry(); q.solid_hit_first = true;
        require(!resolve_entry(q).cancel_fall, "bridge collision suppressed");
        q = entry(); q.contiguous_water = false;
        require(!resolve_entry(q).cancel_fall, "disconnected water granted immunity");
    });
    test("unknown water and water walking never erase a fall", [] {
        auto q = entry(); q.clearance_known = false;
        require(resolve_entry(q).kind == EntryKind::Unknown, "unknown clearance accepted");
        q = entry(); q.water_walking = true;
        require(resolve_entry(q).kind == EntryKind::WaterWalkImpact, "water walking cushioned fall");
        q = entry(); q.crossed_surface_descending = false;
        require(!resolve_entry(q).cancel_fall, "water proximity erased fall");
    });
    test("AI observations are bounded and hide unseen contacts", [] {
        ai::OwnObservation o; o.feet = space.point(0, 0, -4); o.mode = Mode::Submerged;
        o.breath = full_breath(); o.exposure.mouth_wet = true;
        o.air = {true, 3, .1, 1}; o.immersion = measure(pool, -4, body, false);
        const auto encoded = ai::encode_own(space, o);
        for (const auto value : encoded) require(std::isfinite(value) && std::abs(value) <= 1, "invalid feature");
        require(encoded[ai::AirRouteKnown] == 1 && encoded[ai::HoldingBreath] == 1, "missing own state");
        const auto hidden = ai::encode_contact({false, true, true, true});
        for (const auto value : hidden) near(value, 0);
        require(ai::encode_contact({true, true, true, false})[0] == 1, "visible contact masked");
    });
    test("AI route costs use swim speed and counter cross currents", [] {
        const std::array legs{ai::Leg{47.25, true, true}};
        const auto route = ai::assess_route(legs, caps, full_breath());
        near(route.travel_seconds, 10); near(route.remaining_breath, 170);
        auto side = legs; side[0].current_across = 4;
        require(ai::assess_route(side, caps, full_breath()).travel_seconds > 10, "cross current ignored");
        side[0].current_across = 6;
        require(!ai::assess_route(side, caps, full_breath()).traversable, "impossible cross current admitted");
    });
    test("AI predicts air reserves, pockets, and unknown routes", [] {
        auto b = full_breath(); b.remaining = 8;
        std::array legs{ai::Leg{47.25, true, true}};
        require(!ai::assess_route(legs, caps, b).breath_safe, "insufficient air considered safe");
        legs[0].breathable_pocket = true;
        require(ai::assess_route(legs, caps, b).breath_safe, "air pocket route rejected");
        legs[0].geometry_verified = false;
        const auto unknown = ai::assess_route(legs, caps, b);
        require(!unknown.known && !unknown.traversable, "unknown route fabricated");
        auto c = caps; c.can_swim = false; legs[0].geometry_verified = true;
        require(!ai::assess_route(legs, c, b).traversable, "nonswimmer routed through water");
    });
    test("AI air advice follows verified route without inventing upward clearance", [] {
        ai::OwnObservation o; o.exposure.mouth_wet = true; o.breath = full_breath(); o.breath.remaining = 3;
        require(ai::air_advice(o).suggested_vertical == 0, "unknown roof ignored");
        o.air = {true, 2, 0, -.5};
        const auto advice = ai::air_advice(o);
        require(advice.seek_known_air && advice.suggested_vertical < 0, "verified escape direction ignored");
        near(ai::environmental_reward({BreathPhase::Drowning, 1, 0, .1}), -.1);
    });
    test("camera effects and actor breath are independent", [] {
        auto b = full_breath(); EffectState state;
        const auto dry_camera = update_effects(state, {}, b, {true}, caps, {}, .1);
        near(dry_camera.water_blend, 0); require(dry_camera.show_breath, "submerged mouth bar missing");
        const auto wet_camera = update_effects(state, {true, 3}, b, {}, caps, {}, .1);
        require(wet_camera.water_blend > 0 && !wet_camera.show_breath, "camera consumed breath");
        const auto exit = update_effects(state, {}, b, {}, caps, {}, .1);
        require(exit.wet_lens > 0 && (exit.audio_cues & ExitWater), "exit feedback missing");
    });
    test("reduced motion keeps warnings without distortions or flashes", [] {
        auto b = full_breath(); b.remaining = 2;
        EffectState state;
        const auto frame = update_effects(state, {true, 3}, b, {true}, caps,
            {BreathPhase::Drowning, 1}, .1, {true});
        near(frame.refraction, 0); near(frame.damage_flash, 0); near(frame.bubble_rate, 0);
        require(frame.low_air > 0 && frame.show_breath && frame.vignette > 0, "static warning removed");
    });
    test("invalid timers and movement dt fail before mutation", [] {
        auto b = full_breath(), before = b;
        rejects([&] { advance_breath(b, {true}, caps, -1); }); near(b.remaining, before.remaining);
        rejects([&] { propose_motion(space, space.point(0, 0, -4), pool, body, caps, {}, Mode::Dry, {}, 1); });
        auto q = entry(); q.downward_speed = std::numeric_limits<double>::quiet_NaN();
        rejects([&] { resolve_entry(q); });
    });
    std::cout << passed << " passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
