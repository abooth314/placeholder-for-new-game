#include "weapon_fixture.hpp"
#include "sim/world.hpp"
#include "view/picking.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace curved;
static unsigned assertions = 0;
static void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
static std::unique_ptr<World> quiet(const Catalog &c, const Terrain &t) {
    auto w = std::make_unique<World>(c, t, false);
    w->reinforce_rate = 0;
    w->ai = false;
    return w;
}
int main(int argc, char **argv) {
    try {
        if (argc != 2)
            throw std::runtime_error("Expected project root");
        const std::filesystem::path root = argv[1];
        const auto c = load_catalog(root / "assets", root / "user");
        Terrain t(c.maps[0], 8147);
        const auto &h = t.space();
        const auto center = t.surface(h3::origin());
        {
            auto w = quiet(c, t);
            require(default_faction_count == 5 && c.factions.size() == 5 && w->fortresses().size() == 5,
                    "five native teams own five separately addressable castles");
            for (int team = 0; team < static_cast<int>(default_faction_count); ++team) {
                const auto body = w->spawn("core:swordsman", team);
                require(body && w->inspect(body)->faction == team, "each team admits normal native spawns");
                for (int other = 0; other < team; ++other)
                    require(h.dist(w->fortresses()[team].position, w->fortresses()[other].position) > 25,
                            "fifth castle does not reuse another team's position");
            }
            const auto victim = w->spawn("core:swordsman", 0, center);
            require(w->damage_actor(victim, 10000, 4) && w->factions()[4].kills == 1,
                    "fifth team uses native damage eligibility and kill statistics");
            require(w->set_relation(4, 0, 1) && w->relation(0, 4) == -1,
                    "fifth diplomacy row remains independently outgoing");
            require(!w->spawn("core:swordsman", 5) && !w->set_relation(5, 0, 1),
                    "only five team identities are valid");
        }
        {
            auto w = quiet(c, t);
            w->combat = false;
            const auto body = w->spawn("core:swordsman", 0, center);
            require(w->possess(body), "possess for movement fixture");
            w->player_intent({0, 0, false, false, {}, 0, true});
            for (int i = 0; i < 45; ++i)
                w->step();
            const auto before = w->inspect(body)->position;
            w->player_intent({0, -1, false, false, {}, 0, true});
            for (int i = 0; i < 30; ++i)
                w->step();
            const auto *a = w->inspect(body);
            require(std::abs(std::atan2(std::sin(a->yaw), std::cos(a->yaw))) < .01,
                    "backwards movement preserves forward facing");
            require(h3::dot(h.log(before, a->position), h.frame(before).north) < -1.8,
                    "reverse input physically backpedals");
            require(a->values.velocity > 2 && a->values.velocity < 2.3,
                    "backpedal uses reduced native speed");
        }
        {
            auto w = quiet(c, t);
            w->combat = false;
            h3::Vec start, forward;
            for (double angle : {.0, .54, 1.11, 1.83, 2.55, 3.37, 4.23, 5.02, 5.81}) {
                const auto p = h.point(39, angle);
                const auto across = h.frame(p, -angle).north;
                bool clear = true;
                for (int sample = 0; sample <= 48 && clear; ++sample)
                    clear = w->position_clear(t.surface(h.exp(p, across * (.5 * sample))), .58);
                if (clear) {
                    start = p;
                    forward = across;
                    break;
                }
            }
            require(h.valid(start), "native heading fixture finds a clear off-axis path");
            const auto axes = h.frame(start);
            const auto side = h.unit(h.log(start, h3::origin()));
            const double east = h.dot(forward, axes.east), north = h.dot(forward, axes.north);
            const auto body = w->spawn("core:swordsman", 0, t.surface(start));
            require(body && w->teleport(body, t.surface(start)) && w->possess(body),
                    "possessed heading fixture starts off the hyperbolic origin");
            w->player_intent({east, north, false, false, {}, std::atan2(east, north), true});
            double drift = 0;
            for (int tick = 0; tick < 180; ++tick) {
                w->step();
                const auto *actor = w->inspect(body);
                require(actor && !actor->airborne, "unobstructed transverse run stays grounded");
                drift = std::max(drift, h.radius() * std::abs(h.inverse_sine(h.dot(h.ground(actor->position), side))));
            }
            const auto finish = h.ground(w->inspect(body)->position);
            std::cout << "Held heading drift=" << drift << " travelled=" << h.dist(start, finish) << '\n';
            require(h.dist(start, finish) > 19 && drift < .02,
                    "one held forward input follows its native ground geodesic away from the origin");
        }
        {
            auto w = quiet(c, t);
            w->combat = false;
            for (int i = 0; i < 30; ++i)
                require(static_cast<bool>(w->spawn("core:swordsman", 0, center)),
                        "crowded spawn finds clear space");
            const auto handles = w->actors();
            w->possess(handles.front());
            w->player_intent({1, 0, false, false, {}});
            for (int step = 0; step < 180; ++step) {
                w->step();
                for (std::size_t i = 0; i < handles.size(); ++i)
                    for (std::size_t j = i + 1; j < handles.size(); ++j)
                        require(h.dist(w->inspect(handles[i])->position, w->inspect(handles[j])->position) >=
                                    1.159,
                                "native spawn and swept movement keep unit footprints disjoint");
            }
        }
        {
            auto w = quiet(c, t);
            const auto &fort = w->fortresses()[0];
            auto local = [&](double x, double z) {
                return t.surface(h.offset(fort.position, x * fort.body.scale, 0, z * fort.body.scale, fort.yaw));
            };
            require(w->position_clear(local(0, 0), .58), "castle courtyard is traversable");
            require(w->position_clear(local(0, -4.8), .58), "castle hall has a real empty interior");
            require(w->position_clear(local(0, 9), .58), "castle gate admits an actor");
            require(!w->position_clear(local(9, 0), .58), "castle wall rejects an actor");
            const auto f = h.frame(fort.position, fort.yaw);
            auto roof_point = [&](double x, double y) {
                return h.exp(fort.position, (f.east * x + f.up * y + f.north * (-4.2)) * fort.body.scale);
            };
            require(object_overlap(fort.body, h, roof_point(0, 8), .04, .08),
                    "roof gable is a physical projectile obstruction");
            require(!object_overlap(fort.body, h, roof_point(4.8, 9), .04, .08),
                    "roof proxy excludes empty air above its sloping edge");
            const auto eye = h.offset(local(0, -4.8), 0, 1.65, 0);
            const auto desired = h.offset(eye, 8 * fort.body.scale, 0, 0, fort.yaw);
            require(w->camera_clearance(eye, desired) < 7 * fort.body.scale,
                    "possessed orbit camera stops before physical hall wall");
            const double keep_radius = h.dist(h.ground(fort.position), h3::origin());
            require(keep_radius > .62 * t.playable_radius() && keep_radius < t.playable_radius() - 25,
                    "castles ring the outer map with substantial play space behind them");
            const auto body = w->spawn("core:swordsman", 0, fort.position);
            require(w->possess(body), "courtyard body exists");
            const auto goal = local(13, 4);
            require(w->move_to(body, goal), "route request around castle wall admitted");
            for (int i = 0; i < 700 && h.dist(w->inspect(body)->position, goal) > 2.2; ++i) {
                w->step();
                const auto &actor = *w->inspect(body);
                require(actor.step_target ? !object_overlap(fort.body, h, h.offset(actor.position, 0, .33, 0),
                                                           .58, 1.57)
                                          : w->position_clear(actor.position, .58, body),
                        "route never crosses walls");
            }
            require(h.dist(w->inspect(body)->position, goal) < 2.2,
                    "actor navigates courtyard gate around side wall");
            const double hp = fort.health();
            auto enemy = w->spawn("core:swordsman", 1, local(11, 0));
            for (int i = 0; i < 20; ++i)
                w->step();
            require(w->use_primary(enemy), "melee attack reaches actual castle wall surface");
            for (int i = 0; i < 13; ++i)
                w->step();
            require(w->fortresses()[0].health() < hp, "castle damage has a real native consumer");
        }
        {
            auto w = quiet(c, t);
            auto caster = w->spawn("core:cleric", 0, center);
            auto patient = w->spawn("core:swordsman", 0, t.surface(h.offset(center, 7, 0, 0)));
            require(w->inspect(caster)->values.has_mana() && !w->inspect(patient)->values.has_mana(),
                    "mana belongs only to authored caster definitions");
            require(!w->set_value(patient, Value::MaxMana, 100),
                    "numeric edits cannot add a pool to noncaster");
            w->set_value(patient, Value::MaxHealth, 10000);
            w->damage_actor(patient, 35);
            w->possess(caster);
            for (int i = 0; i < 20; ++i)
                w->step();
            require(w->use_primary(caster, patient), "mana-funded healing executes");
            require(std::abs(w->inspect(caster)->values.mana() - 70) < 1e-8,
                    "successful cast pays authored cost once");
            require(!w->use_primary(caster, patient), "cooldown refuses repeated cast");
            require(std::abs(w->inspect(caster)->values.mana() - 70) < 1e-8, "refused cast has no mana cost");
            require(w->damage_value(caster, Value::ManaCurrent, 10000), "native resource depletion");
            for (int i = 0; i < 67; ++i)
                w->step();
            require(!w->use_primary(caster, patient), "insufficient mana refuses effect even after cooldown");
            require(w->restore_value(caster, Value::ManaCurrent, 100000), "native restore current pool");
            require(w->inspect(caster)->values.mana() == 85, "restore clamps to effective max");
            w->damage_value(caster, Value::ManaCurrent, 85);
            for (int i = 0; i < 300; ++i)
                w->step();
            const double expected_regen = 10 * c.units.at("core:cleric").mana_regen;
            require(w->inspect(caster)->values.mana() > expected_regen - 2 &&
                        w->inspect(caster)->values.mana() <= expected_regen + 1e-8,
                    "regeneration is finite and tied to simulation time");
        }
        {
            Terrain curved(c.maps[0], 8147, 30);
            auto w = quiet(c, curved);
            w->combat = false;
            const auto &space = curved.space();
            const auto &fort = w->fortresses()[0];
            const auto frame = space.frame(fort.position, fort.yaw);
            auto local = [&](double z) { return space.exp(fort.position, frame.north * (z * fort.body.scale)); };
            auto body = w->spawn("core:cleric", 0, curved.surface(local(10.5)));
            require(body && w->possess(body), "small-step fixture starts on terrain outside castle gate");
            const auto goal = local(6);
            require(w->move_to(body, goal), "terrain to structure floor transition admitted");
            for (int i = 0; i < 240 && space.dist(w->inspect(body)->position, goal) > .18; ++i) {
                const auto before = w->inspect(body)->position;
                w->step();
                require(space.dist(before, w->inspect(body)->position) <= 3.3 / 30 + .001,
                        "small risers consume physical movement across ticks without teleporting");
            }
            require(space.dist(w->inspect(body)->position, goal) < .18,
                    "slower body climbs a sub-step floor riser instead of sticking below it");
        }
        for (bool miss : {false, true}) {
            auto w = quiet(c, t);
            const auto bow = w->spawn("core:archer", 0, center);
            const auto target = w->spawn("core:archer", 1, t.surface(h.offset(center, 12, 0, 0)));
            w->possess(bow);
            for (int i = 0; i < 20; ++i)
                w->step();
            const auto hp = w->inspect(target)->values.health();
            require(test::launch(*w, bow, target), "native projectile launch admitted");
            if (miss)
                require(w->teleport(target, t.surface(h.offset(center, 12, 0, 1.15))),
                        "dodge fixture admitted");
            for (int i = 0; i < 100; ++i)
                w->step();
            if (miss)
                require(w->inspect(target)->values.health() == hp && w->stats().hits == 0,
                        "near miss cannot damage adjacent unit at end of projectile lifetime");
            else
                require(w->inspect(target)->values.health() < hp && w->stats().hits > 0,
                        "physical projectile body contact deals damage");
        }
        {
            auto w = quiet(c, t);
            auto body = w->start_player("core:cleric", 4);
            require(static_cast<bool>(body), "character mode starts at base");
            auto snapshot = *w->inspect(body);
            w->kill(body);
            w->step();
            require(!w->inspect(body) && w->player_respawning() && !w->corpses().empty(),
                    "death invalidates live ref, publishes corpse and keeps character session");
            for (int i = 0; i < 152; ++i)
                w->step();
            auto next = w->possessed();
            require(next && next != body && w->inspect(next)->base == snapshot.base,
                    "respawn creates a fresh matching lifetime");
            require(h.dist(w->inspect(next)->position, w->fortresses()[4].position) < 38 &&
                        h.dist(w->inspect(next)->position, w->fortresses()[4].position) > 13,
                    "respawn uses nearby castle exterior staging");
            require(w->inspect(next)->values.mana() == 85, "new caster body has native starting mana");
            w->release();
            for (int i = 0; i < 180; ++i)
                w->step();
            require(!w->possessed() && !w->player_respawning(), "voluntary release cancels automatic return");
        }
        {
            auto w = quiet(c, t);
            const auto body = w->spawn("core:swordsman", 0, center);
            CameraRig camera;
            camera.focus(h.offset(w->inspect(body)->position, 0, 1, 0), 12);
            const auto view = camera.view(h, 1.6);
            const auto projected =
                CameraRig::project(h.offset(w->inspect(body)->position, 0, 1, 0), view, 1600, 1000);
            require(pick_object(*w, view, projected.x, projected.y, 1600, 1000) == body,
                    "screen ray resolves actual actor handle");
            for (const auto &o : w->objects())
                if (o.base == "core:tree") {
                    camera.focus(h.offset(o.position, 0, 2, 0), 14);
                    const auto v = camera.view(h, 1.6);
                    const auto p = CameraRig::project(h.offset(o.position, 0, 2, 0), v, 1600, 1000);
                    require(pick_object(*w, v, p.x, p.y, 1600, 1000) == o.handle,
                            "tree selection resolves native scenery RefId");
                    break;
                }
        }
        std::cout << "PASS gameplay polish (" << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL gameplay polish: " << error.what() << '\n';
        return 1;
    }
}
