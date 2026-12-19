#include "ai/combat_learner.hpp"
#include "sim/combat_drill.hpp"
#include "sim/weapon.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace curved;
using namespace curved::combat_ai;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition) throw std::runtime_error(message);
}
void near(double actual, double expected, double tolerance, const char *message) {
    if (std::abs(actual - expected) > tolerance)
        std::cerr << message << ": actual=" << actual << " expected=" << expected << '\n';
    require(std::abs(actual - expected) <= tolerance, message);
}
class PhysicalPolicy final : public Compute {
  public:
    std::complex<float> look{}, move{};
    std::uint32_t triggers = 0;
    unsigned weapon = 0, goal_key = 0;
    unsigned submissions = 0;
    std::vector<AutonomousInput> inputs;
    bool submit_inference(std::span<const ModelBank>, std::span<const NetworkInput>) override { return false; }
    Poll read_inference(std::span<NetworkOutput>) override { return Poll::Failed; }
    bool submit_training(const Weights &, const Weights &, std::span<const Sequence>) override { return false; }
    Poll read_training(Weights &) override { return Poll::Failed; }
    bool submit_autonomous_inference(std::span<const ModelBank>, std::span<const AutonomousInput> batch) override {
        inputs.assign(batch.begin(), batch.end());
        ++submissions;
        return true;
    }
    Poll read_autonomous_inference(std::span<AutonomousOutput> batch) override {
        const auto latent = [](float value) { return std::atanh(std::clamp(value, -.999f, .999f)); };
        for (unsigned index = 0; index < batch.size(); ++index) {
            auto &output = batch[index];
            output = {};
            const auto &observation = inputs[index].observation;
            const float limit = std::max(.001f, observation.self[AutoLookRateLimit]);
            output.heads[0] = {latent(look.real() / limit), latent(look.imag() / limit)};
            output.heads[1] = {latent(move.real()), latent(move.imag())};
            for (unsigned slot = 0; slot < autonomous_weapons; ++slot)
                output.heads[2 + slot] = {slot == weapon ? 20.f : -20.f, 0.f};
            for (unsigned trigger = 0; trigger < autonomous_triggers; ++trigger)
                if (triggers & (1U << trigger)) output.heads[2 + autonomous_weapons + trigger] = {4.f, 0.f};
            output.focus_logits.fill(-20.f); output.focus_logits.back() = 0.f;
            output.goal_logits.fill(-20.f); output.goal_logits.back() = 0.f;
            if (goal_key)
                for (unsigned row = autonomous_actor_rows; row < autonomous_objects; ++row)
                    if (std::lround(observation.objects[row][AutoIdLow] * 65536.f) == goal_key)
                        output.goal_logits[row] = 20.f;
        }
        return Poll::Ready;
    }
    std::string_view device() const override { return "Forced autonomous physical controls"; }
};

MapRecipe level(const Catalog &) {
    MapRecipe recipe{.id = "test:autonomous_physical", .radius = 68, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.curvature_radius = 96;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; },
                                  .trail = +[](double, double) { return 0.; }};
    return recipe;
}
void step(World &world, unsigned count = 12) { for (unsigned i = 0; i < count; ++i) world.step(); }

void controls(const Catalog &catalog, const Profiles &profiles) {
    Terrain terrain(level(catalog), 7813);
    auto backend = std::make_unique<PhysicalPolicy>(); auto *policy = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.weights = WeightSet::AutonomousComplex});
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 8, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0;
    world.attach_combat_ai(&learner);
    const auto &space = terrain.space();
    const auto point = [&](double right, double forward) { return terrain.surface(space.from_fermi(right, forward)); };
    const auto bot = world.spawn("core:swordsman", 0, point(0, 0), 0.);
    require(bool(bot), "autonomous physical fixture spawns its learned body");
    const auto start = world.inspect(bot)->position;
    policy->look = {1.2f, .3f};
    step(world);
    require(!policy->inputs.empty() && learner.last_choice(bot.ref) && learner.last_choice(bot.ref)->autonomous,
            "World submits the separate autonomous physical observation and accepts its learned control");
    const auto *body = world.inspect(bot);
    require(body->yaw > .12 && body->facing_pitch > .02 && !body->target,
            "free yaw and pitch turn without a target or native target selection");
    near(space.dist(start, body->position), 0., 1e-6, "zero independent movement remains still while turning");
    policy->look = {}; policy->move = {0.f, .5f};
    step(world, 6); // Allow the submitted command to reach the next decision.
    const double held_yaw = world.inspect(bot)->yaw, held_pitch = world.inspect(bot)->facing_pitch;
    const auto strafe_start = world.inspect(bot)->position;
    step(world, 18);
    body = world.inspect(bot);
    const auto frame = space.frame(strafe_start, held_yaw);
    const auto displacement = space.log(strafe_start, body->position);
    require(space.dot(displacement, frame.east) > .3 && std::abs(space.dot(displacement, frame.north)) < .25,
            "right-only learned motion retains its analog amount and moves independently of facing");
    near(body->yaw, held_yaw, 1e-6, "zero yaw control does not rotate into the movement heading");
    near(body->facing_pitch, held_pitch, 1e-6, "zero pitch control does not level the body's look");
    const auto capacity = world.movement_propulsion(bot);
    require(capacity.forward > 0 && body->values.velocity > 0 && body->values.velocity < capacity.forward * .6,
            "measured half-stick strafe velocity is distinct from available full forward propulsion");
    policy->move = {}; step(world);
    const auto stopped = world.inspect(bot)->position;
    const auto enemy = world.spawn("core:archer", 1, point(-5, 9), 0., ActorRole::Npc);
    require(enemy && world.set_ai(enemy, false) && world.set_relation(0, 1, -1, true), "raw contact fixture admits visible foe");
    step(world, 36);
    body = world.inspect(bot);
    near(space.dist(stopped, body->position), 0., 1e-6, "a visible foe adds no native pursuit to a zero learned command");
    near(body->yaw, held_yaw, 1e-6, "a visible foe adds no native geometric yaw correction");
    near(body->facing_pitch, held_pitch, 1e-6, "a visible foe adds no native pitch or ballistic lead correction");
    const auto &observation = policy->inputs.front().observation;
    require(std::ranges::any_of(observation.objects, [](const auto &row) { return row[AutoPresent] && row[AutoVisible] && row[AutoRelation] < 0; }),
            "autonomous policy receives raw visible contacts while native aiming stays idle");
    near(8 * (observation.self[AutoBaseWalkSpeed] + observation.self[AutoEffectiveForwardSpeed]),
         world.movement_propulsion(bot).forward, 1e-5, "base-plus-delta speed pair decodes to native available forward speed");
    near(observation.self[AutoVelocityForward], 0., 1e-6, "stationary measured velocity stays zero despite available propulsion");

    constexpr unsigned goal_key = 173;
    auto goal = point(0, 35);
    world.set_autonomous_object_handlers([&](Handle, Handle, std::vector<curved::AutonomousObject> &objects) {
        objects.push_back({.id = autonomous_object_id(AutonomousKind::Site, goal_key), .kind = AutonomousKind::Site,
                           .point = goal, .team = 0, .knowledge = AutonomousKnowledge::Public});
    });
    policy->goal_key = goal_key;
    step(world, 45);
    require(world.autonomous_goal(bot) == autonomous_object_id(AutonomousKind::Site, goal_key),
            "a learned objective choice persists independently of direct body motion");
    const auto before_route = world.inspect(bot)->position;
    step(world, 12);
    near(space.dist(before_route, world.inspect(bot)->position), 0., 1e-6,
         "a persistent objective plus zero local input and route-off means a physical hold");
    policy->triggers = 1U << AutoFollowRoute;
    step(world, 36);
    require(space.dist(world.inspect(bot)->position, goal) < space.dist(before_route, goal) - .5,
            "explicit learned route button executes the selected native route");
    near(world.inspect(bot)->yaw, held_yaw, 1e-6, "following an objective route does not take ownership of learned look");
    // Same bound objective, new physical position. A carrier can take
    // this small step and then stand still for the rest of a match.
    const auto before_shift = world.inspect(bot)->position;
    goal = point(1.6, 35);
    step(world, 15);
    const auto shifted = world.autonomous_route_goal(bot);
    require(shifted && space.dist(*shifted, goal) < .01,
            "a moved objective with the same identity reaches the pilot");
    const auto after_shift = world.inspect(bot)->position;
    step(world, 36);
    require(space.dist(world.inspect(bot)->position, goal) < space.dist(after_shift, goal) - .5 &&
            space.dist(before_shift, after_shift) > .1,
            "a small destination update cannot strand an active route follower");
    step(world, 450);
    require(space.dist(world.inspect(bot)->position, goal) < .4 && world.inspect(bot)->path_request &&
            space.dist(*world.inspect(bot)->path_request, goal) < .01,
            "the final approach re-admits the actual shifted destination");
    policy->triggers = 0; step(world, 12);
    const auto route_stopped = world.inspect(bot)->position;
    step(world, 12);
    near(space.dist(route_stopped, world.inspect(bot)->position), 0., 1e-6,
         "route-off returns to exact zero motion while keeping the selected objective");
    for (unsigned replacement = 0; replacement < contacts_per_side + 2; ++replacement) {
        const auto next_enemy = world.spawn("core:swordsman", 1, point(8, 0), 0., ActorRole::Npc);
        require(next_enemy && world.set_ai(next_enemy, false), "contact replacement fixture admits a fresh enemy lifetime");
        step(world, 12);
        const auto low_key = static_cast<float>(next_enemy.ref & 0xffffU) / 65536.f;
        require(std::ranges::any_of(policy->inputs.front().observation.objects, [&](const auto &row) {
                    return row[AutoPresent] && row[AutoVisible] && row[AutoIdLow] == low_key;
                }), "bounded autonomous actor sensors continue admitting enemies beyond ten destroyed lifetimes");
        require(world.kill(next_enemy), "contact replacement fixture resolves its previous enemy");
        step(world, 3);
    }
}

void route_waypoints(const std::filesystem::path &root, const Profiles &profiles) {
    const auto catalog = load_catalog(root / "assets", {}, root / "assets/arena", {}, std::string(arena_waypost_id));
    Terrain terrain(catalog.maps.front(), 8147);
    auto backend = std::make_unique<PhysicalPolicy>(); auto *policy = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.weights = WeightSet::AutonomousComplex});
    learner.mode(Mode::Frozen);
    SpawnPauses pauses{};
    for (unsigned team = 2; team < catalog.factions.size(); ++team) pauses[team] = true;
    SpawnRosters rosters{};
    for (auto &roster : rosters) roster = std::vector<std::string>{"core:swordsman"};
    auto rules = ArenaRules::domination();
    rules.fighters_per_team = 1; rules.round_seconds = ArenaRules::unlimited;
    rules.round_limit = ArenaRules::unlimited; rules.score_limit = ArenaRules::unlimited;
    World world(catalog, terrain, false, 8, std::nullopt, false, rosters, std::nullopt, rules, pauses);
    world.reinforce_rate = 0;
    FactionModes modes{}; modes[0] = Mode::Frozen;
    world.attach_combat_ai(&learner, modes);
    const auto &space = terrain.space();
    const auto *match = world.arena_match();
    require(match && match->ready() && match->controls().size() == 3, "route fixture uses actual native Waypost controls");
    const auto from = terrain.surface(match->controls().at(0).point);
    const auto goal = match->controls().at(2).point;
    const auto goal_id = autonomous_object_id(AutonomousKind::Site, match->controls().at(2).building.ref);
    const auto goal_key = static_cast<unsigned>(goal_id & 0xffffU);
    Handle bot;
    for (const auto handle : world.actors()) {
        const auto *body = world.inspect(handle);
        if (body->faction == 0) bot = handle;
        else require(world.set_ai(handle, false), "route fixture leaves the opposing fighter physically idle");
    }
    require(bot && goal_key && world.teleport(bot, from), "multi-waypoint fixture starts at a native Waypost control");
    policy->goal_key = goal_key;
    policy->triggers = 1U << AutoFollowRoute;
    std::size_t maximum_waypoint = 0, maximum_route = 0, previous_waypoint = 0;
    std::uint64_t previous_path = 0, previous_choice = 0;
    unsigned repeated_route_ticks = 0;
    bool accepted_heading = false, observed_receipt = false, checked_approach = false;
    for (unsigned tick = 0; tick < 1800; ++tick) {
        world.step();
        const auto *body = world.inspect(bot);
        if (body && body->path_failed) {
            const auto radius = catalog.units.at(body->base).radius;
            std::cerr << "Native post route failure tick=" << world.stats().ticks
                      << " goal_supported=" << world.supported(goal, radius)
                      << " goal_height=" << space.height(goal) << " surface_height=" << terrain.height(goal)
                      << " remaining=" << space.dist(body->position, goal);
            if (!world.path_failure_details().empty())
                std::cerr << " reason=" << world.path_failure_details().back().reason;
            std::cerr << '\n';
        }
        require(body && !body->path_failed, "learned route retains a legal admitted path to the chosen post");
        if (!checked_approach)
            if (const auto *scene = world.autonomous_scene(bot)) {
                const auto found = std::ranges::find_if(scene->objects, [&](const auto &entry) { return entry.object.id == goal_id; });
                if (found != scene->objects.end()) {
                    const auto &object = found->object;
                    const auto radius = catalog.units.at(body->base).radius;
                    require(space.dist(object.point, goal) < 1e-8 && object.approach &&
                            world.supported(*object.approach, radius) && world.position_clear(*object.approach, radius, bot),
                            "native post keeps its raw observed anchor and supplies a supported clear navigation approach");
                    require(space.dist(*object.approach, terrain.surface(goal)) < 1e-6,
                            "Waypost route resolves the actual foundation ground below the banner anchor");
                    checked_approach = true;
                }
            }
        maximum_route = std::max(maximum_route, body->route.size());
        maximum_waypoint = std::max(maximum_waypoint, body->waypoint);
        if (previous_path && previous_path == body->path_at)
            require(body->waypoint >= previous_waypoint, "repeat local movement ticks never rewind consumed autonomous waypoints");
        previous_waypoint = body->waypoint; previous_path = body->path_at;
        accepted_heading |= (body->autonomous_outcome.accepted_triggers & (1U << AutoFollowRoute)) != 0;
        if (!policy->inputs.empty())
            observed_receipt |= policy->inputs.front().observation.self[AutoOutcomeBegin + static_cast<unsigned>(AutoFollowRoute)] > 0;
        if (const auto *choice = learner.last_choice(bot.ref); choice && choice->autonomous) {
            require(choice->autonomous->move == std::complex<float>{} && choice->autonomous->look == std::complex<float>{},
                    "post traversal adds neither direct movement nor native look guidance to the learned command");
            if (choice->tick == previous_choice && body->waypoint > 2 && body->values.velocity > .01)
                ++repeated_route_ticks;
            previous_choice = choice->tick;
        }
        if (space.dist(body->position, goal) <= .35) break;
    }
    const auto *body = world.inspect(bot);
    require(maximum_route >= 5 && maximum_waypoint > 2,
            "learned FollowRoute consumes more than two intermediate native nodes");
    require(repeated_route_ticks > 2, "held route command advances across repeated simulation ticks between policy decisions");
    require(checked_approach && accepted_heading && observed_receipt, "native route heading publishes accepted-trigger feedback to the next policy observation");
    require(world.autonomous_goal(bot) == goal_id && space.dist(body->position, goal) <= .35,
            "zero direct movement plus learned FollowRoute reaches its individually chosen native post");
    step(world, 12);
    require(!(world.inspect(bot)->autonomous_outcome.accepted_triggers & (1U << AutoFollowRoute)),
            "route button remains a request at arrival without claiming a heading was executed");
    step(world, 190);
    require(match->controls().at(2).owner == 0 && match->controls().at(2).captures > 0 && match->score(0) > 0,
            "the selected post completes its actual native capture and team scoring after learned route arrival");
    std::cout << "Native autonomous post route: " << maximum_route << " nodes, waypoint " << maximum_waypoint
              << ", repeated ticks " << repeated_route_ticks << '\n';
}

void propulsion(const Catalog &catalog, const Profiles &profiles) {
    Terrain terrain(level(catalog), 6812);
    auto backend = std::make_unique<PhysicalPolicy>();
    Learner learner(profiles, {}, std::move(backend), {.weights = WeightSet::AutonomousComplex});
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 8, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0; world.attach_combat_ai(&learner);
    const auto &space = terrain.space();
    const auto point = [&](double east) { return terrain.surface(space.from_fermi(east, 0)); };
    const auto bot = world.spawn("core:swordsman", 0, point(0));
    require(bool(bot), "propulsion fixture admits actor");
    step(world);
    auto *body = const_cast<Actor *>(world.inspect(bot));
    const double base = body->values.base(Value::MoveSpeed);
    require(world.add_modifier(bot, {"test:slow", Value::MoveSpeed, 0, .5}), "propulsion fixture applies native snare");
    near(world.movement_propulsion(bot).forward, base * .5, 1e-7, "propulsion applies movement source modifiers");
    body->weapon.phase = WeaponPhase::Draw; body->guard_raise = .5;
    near(world.movement_propulsion(bot).forward, base * .5 * .68 * .86, 1e-7,
         "reported forward propulsion uses the same weapon/guard reductions as native ground movement");
    body->weapon = {}; body->guard_raise = 0; body->sprinting = true;
    near(world.movement_propulsion(bot).forward, base * .5 * body->values.effective(Value::SprintMultiplier), 1e-7,
         "reported available propulsion includes native accepted sprint");
    body->sprinting = false;
    body->sap_until = world.time() + 1.;
    near(world.movement_propulsion(bot).forward, 0., 1e-9, "native disable removes propulsion without changing the base speed");
    body->sap_until = 0;
    body->weapon = {};
    require(world.remove_modifier(bot, "test:slow") && world.use_mount(bot), "propulsion fixture starts native mount cast");
    near(world.movement_propulsion(bot).forward, 0., 1e-9, "native mount cast inhibits forward propulsion");
    step(world, limits::mount_cast_ticks + 6);
    require(world.inspect(bot)->mount.riding(), "idle autonomous policy preserves accepted mount cast");
    near(world.movement_propulsion(bot).forward, base * limits::mount_speed_factor, 1e-6,
         "native mounted propulsion is available even when actual velocity remains zero");
    near(world.inspect(bot)->values.velocity, 0., 1e-9, "available mounted propulsion never fabricates actual velocity");
    require(world.use_mount(bot), "propulsion fixture dismounts through native command");
    const auto rig = world.spawn("core:catapult", 0, point(3), 0., ActorRole::Npc);
    require(rig && world.configure_vehicle(rig) && world.board_vehicle(bot, rig), "native reciprocal vehicle occupancy is established");
    require(world.combat_control_body(bot).pilot == bot && world.combat_control_body(bot).body == rig &&
            world.combat_control_body(rig).pilot == bot && world.combat_control_body(rig).body == rig,
            "either occupied reference resolves stable pilot identity and actual controlled rig");
    require(world.set_actor_value(rig, Value::MoveSpeed, 0), "native stationary gun fixture has zero movement base");
    step(world);
    const auto *choice = learner.last_choice(bot.ref);
    require(choice && choice->autonomous && !learner.last_choice(rig.ref),
            "occupied controls keep one recurrent decision under pilot identity");
    require(world.movement_propulsion(bot).base_on_foot == 0 && world.movement_propulsion(bot).forward == 0,
            "stationary occupied weapon has a finite zero propulsion capacity");
}

void swimming(const Catalog &catalog, const Profiles &profiles) {
    auto recipe = level(catalog);
    recipe.rivers = 1; recipe.water_level = 1.5;
    recipe.layout->height = +[](double east, double north) {
        return -4.5 + 6.5 * std::clamp((std::hypot(east, north) - 12.) / 10., 0., 1.);
    };
    recipe.layout->water_elevation = +[](double, double) { return 1.5; };
    recipe.layout->water_region = +[](double, double) { return 1.; };
    Terrain terrain(recipe, 9812);
    auto backend = std::make_unique<PhysicalPolicy>(); auto *policy = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.weights = WeightSet::AutonomousComplex});
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 4, std::span<const PropPlacement>{}, false);
    world.reinforce_rate = 0; world.attach_combat_ai(&learner);
    const auto &space = terrain.space();
    const auto bot = world.spawn("core:swordsman", 0, terrain.surface(space.from_fermi(27, 0)));
    require(bot && world.relocate_actor(bot, space.from_fermi(0, 0, -2.5)), "native water fixture admits submerged autonomous body");
    const auto *body = world.inspect(bot);
    require(body->water.swimming() && body->water.mouth_wet, "native water probes report submerged mode");
    const double base = body->values.base(Value::MoveSpeed);
    near(world.movement_propulsion(bot).forward, base * .675, 1e-6,
         "available forward swim propulsion uses the same native water proposal as actual swimming");
    policy->move = {.5f, 0.f}; step(world, 18);
    body = world.inspect(bot);
    near(space.norm(body->velocity_tangent), world.movement_propulsion(bot).forward * .5, .01,
         "independent analog swim input retains native reduced propulsion without replacing actual velocity");
    const auto &self = policy->inputs.front().observation.self;
    near(8 * (self[AutoBaseWalkSpeed] + self[AutoEffectiveForwardSpeed]), base * .675, 1e-5,
         "submerged observer's base-plus-delta pair describes physical swim capacity");
    require(self[AutoBreath] < 180 && self[AutoSwimCapacity] > 0,
            "autonomous swimming reports native breath and available propulsion");
}

void practice(Catalog catalog, const Profiles &profiles) {
    author_combat_drill(catalog);
    CombatDrillOptions options;
    options.classes = {"core:archer"}; options.copies = 1; options.targets = DrillTargets::Stationary;
    options.setup = DrillSetup::Behind; options.shaped = true;
    auto recipe = combat_drill_recipe(catalog.factions.size(), options);
    const double radius = recipe.curvature_radius;
    const Terrain terrain(std::move(recipe), options.seed, radius);
    auto backend = std::make_unique<PhysicalPolicy>(); auto *policy = backend.get();
    Learner learner(profiles, {}, std::move(backend), {.weights = WeightSet::AutonomousComplex});
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 16, combat_drill_props(terrain, options), false);
    world.reinforce_rate = 0; world.attach_combat_ai(&learner); world.start_combat_drill(options);
    step(world, 45);
    require(!policy->inputs.empty() && !world.combat_drill()->demonstrating(), "autonomous shaped drill issues independent physical samples");
    for (const auto &lane : world.combat_drill()->lanes()) {
        const auto *body = world.inspect(lane.trainee);
        require(body && !body->target && body->weapon.phase == WeaponPhase::Idle,
                "guided drill cannot invent target selection or weapon actions for an idle autonomous policy");
        require(!lane.aim_timing[0].first_alignment && lane.totals().turns_rewarded == 0,
                "autonomous guided drill does not compute alignment targets or turn-improvement rewards");
    }
    learner.mode(Mode::Learn);
    world.set_fast_forward(true);
    step(world, 245); // Cross a complete reset into a guided Learn round.
    require(!world.combat_drill()->demonstrating(), "guided Learn rounds keep autonomous exploration instead of a teacher");
    for (const auto &lane : world.combat_drill()->lanes())
        require(lane.totals().decisions > 0 && !lane.aim_timing[0].first_alignment && lane.totals().turns_rewarded == 0,
                "guided Learn records independent decisions with no computed alignment signal");
}
void practice_actions(Catalog catalog, const Profiles &profiles) {
    author_combat_drill(catalog);
    CombatDrillOptions options;options.classes={"core:oathkeeper"};options.copies=2;
    options.setup=DrillSetup::Level;options.distractions=DrillDistractions::Contacts;
    auto recipe=combat_drill_recipe(catalog.factions.size(),options);const auto radius=recipe.curvature_radius;
    Terrain terrain(std::move(recipe),options.seed,radius);
    auto backend=std::make_unique<PhysicalPolicy>();auto *policy=backend.get();
    Learner learner(profiles,{},std::move(backend),{.weights=WeightSet::AutonomousComplex});learner.mode(Mode::Frozen);
    World world(catalog,terrain,false,16,combat_drill_props(terrain,options),false);
    FactionModes modes{};modes[0]=Mode::Frozen;
    world.attach_combat_ai(&learner,modes);world.set_fast_forward(true);world.start_combat_drill(options);
    policy->weapon=static_cast<unsigned>(Intent::RightBumper);
    step(world,150);
    const auto &lanes=world.combat_drill()->lanes();
    for(const auto &lane:lanes)
        require(lane.totals().hits==0 && lane.totals().attempts==0,
                "A basic autonomous weapon lesson admitted Consecration instead of its displayed skill");
    bool offered_primary=false,offered_judgment=false;
    for(unsigned tick=0;tick<3;++tick) {
        step(world,1);
        for(const auto &input:policy->inputs) {
            const auto &obs=input.observation;
            offered_primary|=(obs.weapon_mask&(1U<<static_cast<unsigned>(Intent::Primary)))!=0;
            offered_judgment|=(obs.weapon_mask&(1U<<static_cast<unsigned>(Intent::Secondary)))!=0;
            require(!(obs.weapon_mask&(1U<<static_cast<unsigned>(Intent::RightBumper))) &&
                    !(obs.trigger_mask&((1U<<AutoRightBumper)|(1U<<AutoMount)|(1U<<AutoJump))),
                    "Basic practice must exclude unrelated button actions from the sampled and replayed masks");
        }
    }
    require(offered_primary && offered_judgment,"Both autonomous lessons must retain their native weapon control");
    policy->weapon=static_cast<unsigned>(Intent::Secondary);
    step(world,30);
    require(lanes[0].totals().attempts==0 && lanes[1].totals().attempts>0,
            "Judgment attempts must count native attempts only in the Judgment lesson");
    world.set_combat_drill_distractions(DrillDistractions::LiveFire);
    bool full_controls=false;
    for(unsigned tick=0;tick<70;++tick) {
        step(world,1);
        full_controls|=world.combat_drill()->full_combat() &&
            std::ranges::any_of(policy->inputs,[](const auto &input) {
                return (input.observation.weapon_mask&(1U<<static_cast<unsigned>(Intent::RightBumper))) &&
                       (input.observation.trigger_mask&(1U<<AutoJump));
            });
    }
    if (!world.combat_drill()->full_combat() || !full_controls) {
        std::cerr<<"Practice scope: tick="<<world.stats().ticks<<" round="<<world.combat_drill()->round()
                 <<" active="<<unsigned(world.combat_drill()->active_distractions())<<" inputs="<<policy->inputs.size()<<'\n';
        for (const auto &input:policy->inputs)
            std::cerr<<"weapon mask="<<input.observation.weapon_mask<<" trigger mask="<<input.observation.trigger_mask<<'\n';
    }
    require(world.combat_drill()->full_combat() && full_controls,
            "Full combat must retain autonomous extra abilities and available native movement buttons");
}
void practice_abilities(const Catalog &source, const Profiles &profiles) {
    for(const bool button:{false,true}) {
        auto catalog=source;author_combat_drill(catalog);
        CombatDrillOptions options;options.classes={"core:arcanist"};options.copies=1;
        options.distractions=DrillDistractions::ClassAbilities;
        auto recipe=combat_drill_recipe(catalog.factions.size(),options);const auto radius=recipe.curvature_radius;
        Terrain terrain(std::move(recipe),options.seed,radius);
        auto backend=std::make_unique<PhysicalPolicy>();auto *policy=backend.get();
        Learner learner(profiles,{},std::move(backend),{.weights=WeightSet::AutonomousComplex});learner.mode(Mode::Frozen);
        World world(catalog,terrain,false,16,combat_drill_props(terrain,options),false);
        FactionModes modes{};modes[0]=Mode::Frozen;
        world.attach_combat_ai(&learner,modes);world.set_fast_forward(true);world.start_combat_drill(options);
        policy->weapon=button?0:static_cast<unsigned>(Intent::RightBumper);
        policy->triggers=button?1U<<AutoRightBumper:0;
        step(world,24);
        const auto &lane=world.combat_drill()->lanes().front();const auto &score=lane.abilities[0];
        require(lane.ability.definition && lane.ability.definition->kind==AbilityKind::FrostNova &&
                score.opportunities>0 && score.choices==1 && score.casts==1 && score.outcomes==1,
                "Autonomous class-ability practice must count legal offers, sampled choices, native casts and outcomes for either head");
        require(!policy->inputs.empty() && !(policy->inputs.front().observation.weapon_mask&(1U<<static_cast<unsigned>(Intent::Thrust))),
                "A ranged body must never offer a melee Thrust that aliases its primary weapon");
    }
}
}
int main(int argc, char **argv) {
    try {
        if (argc < 2) throw std::runtime_error("Repository root is required");
        const auto root = std::filesystem::path(argv[1]);
        const auto catalog = load_catalog(root / "assets", {});
        const auto profiles = load_profiles(root / "assets/core/combat_ai.lua");
        std::cout << "Checking autonomous physical controls\n";
        controls(catalog, profiles);
        std::cout << "Checking persistent native route waypoints\n";
        route_waypoints(root, profiles);
        std::cout << "Checking native propulsion and occupied identity\n";
        propulsion(catalog, profiles);
        std::cout << "Checking independent swimming and physical water capacity\n";
        swimming(catalog, profiles);
        std::cout << "Checking autonomous guided practice\n";
        practice(load_catalog(root / "assets", {}, root / "assets/testingroom"), profiles);
        std::cout << "Checking autonomous practice action scope and native Judgment attempts\n";
        practice_actions(load_catalog(root / "assets", {}, root / "assets/testingroom"), profiles);
        std::cout << "Checking autonomous class-ability accounting for both action heads\n";
        practice_abilities(load_catalog(root / "assets", {}, root / "assets/testingroom"), profiles);
        std::cout << "Autonomous embodiment: " << assertions << " assertions passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Autonomous embodiment: " << error.what() << '\n';
        return 1;
    }
}
