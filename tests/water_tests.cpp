#include "sim/world.hpp"
#include "ai/combat_models.hpp"
#include "ai/combat_learner.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
using namespace curved;
namespace {
unsigned assertions = 0;
class WaterRecorder final : public combat_ai::Compute {
  public:
    std::vector<combat_ai::NetworkInput> inputs;
    bool submit_inference(std::span<const combat_ai::ModelBank>, std::span<const combat_ai::NetworkInput> batch) override {
        inputs.assign(batch.begin(), batch.end()); return true;
    }
    combat_ai::Poll read_inference(std::span<combat_ai::NetworkOutput> output) override {
        for (auto &row : output) { row = {}; row.scores[1] = 1; }
        return combat_ai::Poll::Ready;
    }
    bool submit_training(const combat_ai::Weights &, const combat_ai::Weights &, std::span<const combat_ai::Sequence>) override { return false; }
    combat_ai::Poll read_training(combat_ai::Weights &) override { return combat_ai::Poll::Failed; }
    std::string_view device() const override { return "Water observation fixture"; }
};
void require(bool value, const char *message) { ++assertions; if (!value) throw std::runtime_error(message); }
void near(double a, double b, double eps, const char *message) { require(std::abs(a - b) <= eps, message); }
double bed(double x, double z) { return -4.5 + 6.5 * std::clamp((std::hypot(x, z) - 12.) / 10., 0., 1.); }
double shallow_bed(double x, double z) { return .8 + 1.2 * std::clamp((std::hypot(x, z) - 12.) / 10., 0., 1.); }
double trail(double, double) { return 0; }
double surface(double, double) { return 1.5; }
double region(double, double) { return 1; }
MapRecipe pond(const Catalog &catalog, h3::Geometry geometry = h3::Geometry::Hyperbolic, bool shallow = false) {
    auto r = catalog.maps.front();
    r.id = "test:swimming"; r.radius = 68; r.area_scale = 1; r.relief = 0; r.rivers = 1;
    r.rolling_hills = r.crypt = false; r.water_level = 1.5; r.buildings.clear(); r.keep_cellar.reset();
    r.geometry = geometry; r.curvature_radius = 96; r.closed_ground = false;
    TerrainLayout layout;
    layout.height = shallow ? shallow_bed : bed; layout.trail = trail;
    layout.water_elevation = surface; layout.water_region = region;
    for (int i = 0; i < 5; ++i) {
        const double a = i * 2 * std::numbers::pi / 5;
        layout.homes.push_back({48 * std::cos(a), 48 * std::sin(a)});
    }
    r.layout = layout;
    return r;
}
std::unique_ptr<World> quiet(const Catalog &c, const Terrain &t) {
    auto w = std::make_unique<World>(c, t, false, 160, std::span<const PropPlacement>{}, false);
    w->ai = w->combat = false; w->reinforce_rate = 0;
    return w;
}
Handle swimmer(World &w, const Terrain &t, double height) {
    const auto &s = t.space();
    const auto h = w.spawn("core:swordsman", 0, t.surface(s.from_fermi(27, 0, 0)));
    require(h && w.possess(h) && w.relocate_actor(h, s.from_fermi(0, 0, height)), "native swimming fixture admits body");
    require(w.set_actor_value(h, Value::HealthRegen, 0), "fixture disables health regeneration");
    return h;
}
void ford_mount(const Catalog &catalog) {
    // A ford can be valid ground for the graph yet deep enough to swim.
    for (bool deep : {false, true}) {
        auto recipe = pond(catalog, h3::Geometry::Hyperbolic, true);
        recipe.layout->shallow_depth = +[](double, double) { return 2.15; };
        if (deep)
            recipe.layout->height = +[](double x, double z) {
                return .1 + 1.9 * std::clamp((std::hypot(x, z) - 12.) / 10., 0., 1.);
            };
        Terrain t(recipe, 7401);
        auto w = quiet(catalog, t);
        const auto h = swimmer(*w, t, deep ? .1 : .8);
        const auto *soldier = w->inspect(h);
        require(soldier && soldier->water.swimming() == deep && t.ground_contact(soldier->position),
                "Expected distinct swimming and shallow wading on a supported ford");
        const bool accepted = w->use_mount(h);
        std::cout<<"Ford swimming "<<deep<<" accepted "<<accepted<<'\n';
        require(accepted == !deep, "A swimmer was allowed to start a doomed mount cast");
    }
}
void floating_wade(const Catalog &catalog, h3::Geometry geometry) {
    // The bottom can be several metres below a body whose feet are
    // temporarily shallower than the swimming threshold.
    Terrain terrain(pond(catalog,geometry),7401);
    auto w=quiet(catalog,terrain);
    const auto h=swimmer(*w,terrain,.57); // .93 m immersion over the deep basin.
    const auto &s=terrain.space();
    const auto start=w->inspect(h)->position;
    PlayerIntent input;
    input.north=1;
    input.facing=true;
    w->player_intent(input);
    double max_step=0;
    for(int tick=0;tick<50;++tick) {
        const auto before=w->inspect(h)->position;
        w->step();
        max_step=std::max(max_step,s.dist(before,w->inspect(h)->position));
    }
    const auto &a=*w->inspect(h);
    const auto advanced=s.dist(s.ground(start),s.ground(a.position));
    std::cout<<"Above-bed swim "<<advanced<<" m, height "<<s.height(a.position)
             <<" mode "<<int(a.water.mode)<<" peak step "<<max_step<<'\n';
    require(advanced>1. && a.water.swimming() && !a.water.mouth_wet,
            "An unsupported swimmer cannot wade on empty space");
    require(max_step<.35,"Water entry must move continuously rather than jump to the bed");
    Terrain shelf(pond(catalog,geometry,true),7401);
    auto shallow=quiet(catalog,shelf);
    const auto walker=swimmer(*shallow,shelf,1.16);
    for(int tick=0;tick<15;++tick) shallow->step();
    const auto &settled=*shallow->inspect(walker);
    near(shelf.space().height(settled.position),.8,.001,"An idle body settles onto the shallow bed");
    require(settled.water.mode==water::Mode::Wade,"Supported shallow entry returns to wading");
}
void polar() {
    water::State state;
    auto input = water::polar_observation(state);
    near(std::hypot(input[0], input[1]), .5, 1e-7, "dry radius is .5");
    near(std::atan2(input[1], input[0]), std::numbers::pi / 2, 1e-7, "full breath angle is pi/2");
    state.mode = water::Mode::Surface; state.breath.remaining = 90;
    input = water::polar_observation(state);
    near(std::hypot(input[0], input[1]), 1, 1e-7, "surface radius is 1");
    near(std::atan2(input[1], input[0]), std::numbers::pi / 4, 1e-7, "half breath angle is pi/4");
    state.mouth_wet = true; state.breath.remaining = 0;
    input = water::polar_observation(state);
    near(input[0], 1.5, 1e-7, "submerged empty breath is 1.5 + 0i"); near(input[1], 0, 1e-7, "empty breath angle is zero");
    for (const auto &layout : combat_ai::network_layouts) {
        if (layout.autonomous) {
            require(layout.water_columns() == 0 && combat_ai::AutoWaterDepth / 2 == combat_ai::AutoBreath / 2,
                    "autonomous water depth and breath share a physical complex input pair");
        } else {
            require(layout.water_columns() == (layout.full_complex ? 1U : 2U),
                    "one complex water feature has correct storage width");
        }
    }
    combat_ai::NetworkInput sample;
    sample.observation[combat_ai::OwnWaterReal] = .6f;
    sample.observation[combat_ai::OwnWaterImaginary] = .8f;
    combat_ai::NetworkLayers layers;
    const auto weights = combat_ai::initial_weights(5913);
    combat_ai::infer(weights, sample, &layers);
    near(layers.dense_input[combat_ai::compact_layout.water_column()], .6, 1e-6, "real CPU encoder receives water's real component");
    near(layers.dense_input[combat_ai::compact_layout.water_column() + 1], .8, 1e-6, "real CPU encoder receives water's imaginary component");
}
void refill() {
    auto b = water::full_breath(); water::advance_breath(b, {true}, {}, 180);
    water::advance_breath(b, {}, {}, .25);
    near(b.remaining, 2.5, 1e-8, "breath recovery is gradual at ten times drain rate");
    water::advance_breath(b, {true}, {}, 1);
    near(b.remaining, 1.5, 1e-8, "diving again retains partial breath");
    water::advance_breath(b, {}, {}, 17.85);
    near(b.remaining, 180, 1e-8, "empty to full recovery requires 18 seconds total in air");
    auto one = water::full_breath(), many = one;
    const auto batch = water::advance_breath(one, {true}, {}, 183.5);
    unsigned ticks = 0;
    for (int i = 0; i < 5505; ++i) ticks += water::advance_breath(many, {true}, {}, 1. / 30).drowning_ticks;
    require(ticks == batch.drowning_ticks, "fixed-tick drowning count matches elapsed-time batch");
}
void swimming(const Catalog &c, h3::Geometry geometry) {
    std::cout << "Checking " << h3::geometry_name(geometry) << " swimming\n";
    Terrain t(pond(c, geometry), 7401); auto w = quiet(c, t); const auto h = swimmer(*w, t, -2.5);
    auto *actor = const_cast<Actor *>(w->inspect(h));
    require(actor->water.mouth_wet && actor->water.swimming(), "native probes detect submerged character");
    const double start = t.space().height(actor->position);
    for (int i = 0; i < 15; ++i) w->step();
    actor = const_cast<Actor *>(w->inspect(h));
    require(actor && !actor->airborne, "neutral buoyancy uses water movement instead of gravity");
    near(t.space().height(actor->position), start, .005, "idle swimmer holds depth");
    near(actor->water.breath.remaining, 179.5, 1e-5, "submerged mouth drains breath");
    PlayerIntent input; input.north = 1; input.facing = true; input.sprint = true;
    w->player_intent(input); w->step(); actor = const_cast<Actor *>(w->inspect(h));
    near(t.space().norm(actor->velocity_tangent), actor->values.effective(Value::MoveSpeed) * .675, .01,
         "native swimming has reduced speed without sprint boost");
    require(!actor->sprinting, "swimming does not drain sprint stamina");
    input.east = 1; input.swim_vertical = 1; w->player_intent(input); w->step();
    actor = const_cast<Actor *>(w->inspect(h));
    require(t.space().norm(actor->velocity_tangent) <= actor->values.effective(Value::MoveSpeed) * .675 + .01,
            "combined native swim axes cannot increase speed");
    input = {}; input.swim_vertical = 1; w->player_intent(input);
    for (int i = 0; i < 150; ++i) w->step();
    actor = const_cast<Actor *>(w->inspect(h));
    require(actor && !actor->water.mouth_wet && actor->water.mode == water::Mode::Surface, "held ascend reaches breathable surface");
    near(t.space().height(actor->position) + 1.65, 1.62, .015, "surface buoyancy leaves 12 cm mouth freeboard");
    actor->water.breath.remaining = 60; w->step(); actor = const_cast<Actor *>(w->inspect(h));
    near(actor->water.breath.remaining, 60 + 10. / 30, 1e-5, "native surfaced body refills gradually");
    input.swim_vertical = -1; w->player_intent(input);
    for (int i = 0; i < 20; ++i) w->step();
    actor = const_cast<Actor *>(w->inspect(h));
    require(actor->water.mouth_wet && actor->water.mode == water::Mode::Submerged, "held dive submerges the mouth");
    require(actor->water.breath.remaining < 70, "rediving does not reset the breath meter");
}
void drowning(const Catalog &c) {
    Terrain t(pond(c), 7402); auto w = quiet(c, t); const auto h = swimmer(*w, t, -2.5);
    auto *actor = const_cast<Actor *>(w->inspect(h)); actor->water.breath.remaining = .25;
    const double hp = actor->values.health();
    for (int i = 0; i < 38; ++i) w->step();
    actor = const_cast<Actor *>(w->inspect(h));
    require(actor && actor->water.breath.remaining == 0, "native breath reaches zero");
    near(actor->values.health(), hp * .9, 1e-5, "drowning applies max-health environmental damage");
    require(!actor->combat_state.active(w->stats().ticks), "drowning does not invent hostile combat");
    require(w->relocate_actor(h, t.space().from_fermi(0, 0, -.03)), "resurface native body");
    w->step(); actor = const_cast<Actor *>(w->inspect(h));
    require(actor->water.breath.remaining > 0 && actor->water.breath.remaining < 1,
            "leaving drowning starts a real refill rather than instant recovery");
}
void fall(const Catalog &c, bool shallow) {
    Terrain t(pond(c, h3::Geometry::Hyperbolic, shallow), 7403); auto w = quiet(c, t);
    const auto h = swimmer(*w, t, 20); const double hp = w->inspect(h)->values.health();
    for (int i = 0; i < 100; ++i) w->step();
    const auto *a = w->inspect(h);
    require(a != nullptr, "water landing fixture survives its finite fall");
    if (shallow) require(a->values.health() < hp - 20 && a->water.mode == water::Mode::Wade,
                         "shallow water retains normal fall damage and supports a wading survivor");
    else near(a->values.health(), hp, 1e-7, "verified deep-water entry eliminates fall damage");
}
void shore(const Catalog &c) {
    Terrain t(pond(c), 7404); auto w = quiet(c, t); const auto h = swimmer(*w, t, -.03);
    PlayerIntent input; input.east = 1; input.facing = true; input.facing_yaw = std::numbers::pi / 2;
    w->player_intent(input);
    for (int i = 0; i < 390; ++i) w->step();
    const auto *actor = w->inspect(h);
    require(actor && actor->water.mode == water::Mode::Dry, "swimmer can traverse the graded bank onto dry land");
    require(t.space().fermi(actor->position)[0] > 22, "shore exit makes forward progress");
    input.east = -1; w->player_intent(input);
    for (int i = 0; i < 720; ++i) { w->step(); if (w->inspect(h)->water.swimming()) break; }
    actor = w->inspect(h);
    require(actor && actor->water.swimming(), "walking back into water crosses the shoreline and enters swimming");
}
void ai_state(const Catalog &c, const std::filesystem::path &root) {
    const auto profiles = combat_ai::load_profiles(root / "assets/core/combat_ai.lua");
    auto backend = std::make_unique<WaterRecorder>(); auto *recorder = backend.get();
    combat_ai::Learner learner(profiles, {}, std::move(backend)); learner.mode(combat_ai::Mode::Frozen);
    Terrain t(pond(c), 7405); auto w = quiet(c, t); w->ai = w->combat = true;
    const auto bot = w->spawn("core:arcanist", 0, t.surface(t.space().from_fermi(27, 0, 0)));
    const auto enemy = w->spawn("core:swordsman", 1, {}, {}, ActorRole::Npc);
    require(bot && enemy && w->relocate_actor(bot, t.space().from_fermi(0, 0, -2.5)) &&
            w->relocate_actor(enemy, t.space().from_fermi(0, 6, -2.5)) && w->set_ai(enemy, false) &&
            w->set_relation(0, 1, -1, true), "stage native AI water observation");
    w->set_god(bot, true); w->set_god(enemy, true);
    w->set_tactical_order(bot, w->inspect(bot)->position, 0, 15, true);
    w->attach_combat_ai(&learner);
    const auto sample = [&]() {
        recorder->inputs.clear();
        for (int i = 0; i < 40 && recorder->inputs.empty(); ++i) w->step();
        require(!recorder->inputs.empty(), "native learner receives a water observation");
        const auto &x = recorder->inputs.front().observation;
        return std::array<double, 2>{x[combat_ai::OwnWaterReal], x[combat_ai::OwnWaterImaginary]};
    };
    const_cast<Actor *>(w->inspect(bot))->water.breath.remaining = 90;
    const auto underwater = sample();
    near(std::hypot(underwater[0], underwater[1]), 1.5, 1e-6, "actual AI packet identifies submerged mouth");
    near(std::atan2(underwater[1], underwater[0]), std::numbers::pi / 4, .02, "actual AI packet encodes remaining breath as phase");
    require(w->relocate_actor(bot, t.space().from_fermi(0, 0, -.03)), "move AI to surface");
    const auto surfaced = sample();
    near(std::hypot(surfaced[0], surfaced[1]), 1, 1e-6, "actual AI packet identifies surface swimming");
    require(w->relocate_actor(bot, t.surface(t.space().from_fermi(27, 0, 0))), "move AI onto land");
    const auto dry = sample();
    near(std::hypot(dry[0], dry[1]), .5, 1e-6, "actual AI packet identifies dry land");
    require(std::atan2(dry[1], dry[0]) > std::atan2(surfaced[1], surfaced[0]), "AI sees gradual breath recovery on land");
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected repository root");
        const std::filesystem::path root = argv[1]; const auto c = load_catalog(root / "assets", root / "user");
        polar(); refill(); ford_mount(c);
        for (const auto g : {h3::Geometry::Hyperbolic, h3::Geometry::Spherical, h3::Geometry::Flat}) {
            swimming(c, g);
            floating_wade(c, g);
        }
        drowning(c); fall(c, false); fall(c, true); shore(c); ai_state(c, root);
        std::cout << "PASS native water mechanics: " << assertions << " assertions\n"; return 0;
    } catch (const std::exception &e) { std::cerr << "FAIL water: " << e.what() << '\n'; return 1; }
}
