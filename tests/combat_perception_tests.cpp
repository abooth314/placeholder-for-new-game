#include "ai/combat_checkpoints.hpp"
#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>

using namespace curved;
using namespace curved::combat_ai;
namespace fs = std::filesystem;
namespace {
unsigned assertions = 0;
void require(bool condition, const char *message) {
    ++assertions;
    if (!condition)
        throw std::runtime_error(message);
}
void geometry() {
    constexpr double pi = std::numbers::pi;
    const auto all = decode_search_controls(default_search_controls);
    require(all.min_radius == 0 && all.max_radius == 500 && all.near_half_width == pi && all.far_half_width == pi,
            "zero arc and zero phase must represent full angular coverage");
    auto encoded = default_search_controls;
    encoded[4] = encoded[5] = 0;
    require(decode_search_controls(encoded, {.direction = {0, 1}}).direction == std::complex<double>(0, 1),
            "zero center direction must preserve its previous phase");
    encoded[3] = 1e-9f;
    require(decode_search_controls(encoded).far_half_width == pi, "near-zero phase must snap to full coverage");
    encoded[2] = std::numeric_limits<float>::quiet_NaN();
    require(decode_search_controls(encoded, {.max_radius = 19}).max_radius == 19, "invalid control must preserve the prior query");
    for (const bool reverse_radius : {false, true})
        for (const bool reverse_height : {false, true}) {
            SearchVolume requested{.min_radius = 100, .max_radius = 450, .near_half_width = .6, .far_half_width = .9,
                                   .min_height = -15, .max_height = 40,
                                   .farthest_first = reverse_radius, .highest_first = reverse_height};
            const auto controls = encode_search_volume(requested);
            const auto decoded = decode_search_controls(controls);
            require(decoded.farthest_first == reverse_radius && decoded.highest_first == reverse_height &&
                    std::abs(decoded.min_radius - 100) < 1e-4 && std::abs(decoded.max_radius - 450) < 1e-4 &&
                    std::abs(decoded.near_half_width - .6) < 1e-6 && std::abs(decoded.far_half_width - .9) < 1e-6 &&
                    std::abs(decoded.min_height + 15) < 1e-5 && std::abs(decoded.max_height - 40) < 1e-5,
                    "reversed radial and height controls retain both ordering signals without changing the valid sector");
            const auto prefers = [&](double da, double za, double db, double zb) {
                return search_candidate_priority(decoded, da, za) > search_candidate_priority(decoded, db, zb);
            };
            require(reverse_radius ? prefers(250, -15, 225, 40) : prefers(225, 40, 250, -15),
                    "a substantial radial difference always outweighs the secondary height preference");
            require(reverse_height ? prefers(200, 40, 200, -15) : prefers(200, -15, 200, 40),
                    "height direction has a real effect for actors at the same ground range");
        }
    SearchVolume biased;
    biased.highest_first = true;
    require(search_candidate_priority(biased, 102, 60) > search_candidate_priority(biased, 100, 0),
            "height can choose a slightly farther actor rather than being only an exact-distance tie-breaker");
    biased.max_radius = 20;
    require(search_candidate_priority(biased, 10, -60) > search_candidate_priority(biased, 12, 60),
            "narrow radial bands reduce the height trade-off to five percent of the band width");
    biased.max_height = biased.min_height;
    require(std::isfinite(search_candidate_priority(biased, 10, biased.min_height)),
            "a zero-height search interval still has a finite candidate priority");
    for (const auto metric : {h3::Geometry::Flat, h3::Geometry::Hyperbolic, h3::Geometry::Spherical}) {
        const h3::Space space(256, metric);
        const auto full = prepare_search_geometry(space, space.from_fermi(0, 0), 0, all);
        require(search_contains(space, full, space.exp(full.ground, full.frame.north * 499.9)) &&
                !search_contains(space, full, space.exp(full.ground, full.frame.north * 500.1)),
                "500 m native ground-radius boundary admits incoming contacts and rejects those beyond it");
        const h3::Space small(4, metric);
        const auto bounded = prepare_search_geometry(small, small.from_fermi(0, 0), 0, all);
        require(small.valid(bounded.far_left) && small.valid(bounded.far_right) &&
                bounded.volume.max_radius < (metric == h3::Geometry::Spherical ? pi : 12.) * small.radius(),
                "expanded search endpoints respect native numerical and antipodal bounds on small spaces");
    }
    for (const auto metric : {h3::Geometry::Flat, h3::Geometry::Hyperbolic, h3::Geometry::Spherical}) {
        const h3::Space space(56, metric);
        const auto origin = space.from_fermi(12, -9, 5);
        SearchVolume volume{.min_radius = 10, .max_radius = 34, .near_half_width = .55, .far_half_width = .9,
                            .direction = std::polar(1., .7), .min_height = -2, .max_height = 3};
        const auto search = prepare_search_geometry(space, origin, -.4, volume);
        const auto point = [&](double radius, double angle, double height) {
            const auto base = space.exp(search.ground, search.frame.north * (radius * std::cos(angle)) +
                                                       search.frame.east * (radius * std::sin(angle)));
            return space.lift(base, search.origin_height + height);
        };
        require(search_contains(space, search, point(22, 0, 0)), "center of native query missing");
        require(!search_contains(space, search, point(5, 0, 0)) && !search_contains(space, search, point(40, 0, 0)),
                "native radial bounds were ignored");
        require(!search_contains(space, search, point(22, 1.2, 0)) && !search_contains(space, search, point(22, -1.2, 0)),
                "angular bounds were ignored");
        require(search_contains(space, search, point(22, 0, -2)) && search_contains(space, search, point(22, 0, 3)) &&
                !search_contains(space, search, point(22, 0, 3.01)) && !search_contains(space, search, point(22, 0, -2.01)),
                "height bounds must be relative to the scan origin");
        for (const auto ends : {std::pair{search.near_left, search.far_left}, std::pair{search.near_right, search.far_right}}) {
            const auto tangent = space.log(ends.first, ends.second);
            for (unsigned k = 0; k <= 20; ++k)
                require(search_contains(space, search, space.lift(space.exp(ends.first, tangent * (k / 20.)), 5)),
                        "straight native side join fell outside its query");
        }
        auto full = prepare_search_geometry(space, origin, .5, all);
        for (unsigned k = 0; k < 32; ++k) {
            const double angle = 2 * pi * k / 32;
            const auto ground = space.exp(full.ground, full.frame.north * (20 * std::cos(angle)) +
                                                      full.frame.east * (20 * std::sin(angle)));
            require(search_contains(space, full, space.lift(ground, 5)), "full-circle query has an angular seam");
        }
        const auto restored = decode_search_controls(encode_search_volume(volume));
        require(std::abs(restored.min_radius - 10) < 1e-5 && std::abs(restored.far_half_width - .9) < 1e-6,
                "polar search controls did not round trip");
    }
    for (const double radius : {4., 30.065082829564098, 48., 128., 256.}) {
        const h3::Space space(radius);
        for (const double bearing : {0., 1.2, 3.1}) {
            const auto origin = space.point(std::min(90., 4.8 * radius), bearing, 2.);
            const auto search = prepare_search_geometry(space, origin, bearing, all);
            for (const auto point : {search.near_left, search.near_right, search.far_left, search.far_right}) {
                require(space.valid(point), "off-center broad search endpoints remain inside the H3 domain");
                require(space.valid(space.lift(point, search.origin_height + search.volume.min_height)) &&
                        space.valid(space.lift(point, search.origin_height + search.volume.max_height)),
                        "off-center broad search also retains numerical headroom for its height interval");
            }
        }
    }
}

class Policy final : public Compute {
  public:
    SearchControls search = default_search_controls;
    unsigned release = 0;
    unsigned focus = focus_actions;
    unsigned action = actions;
    bool submit_inference(std::span<const ModelBank>, std::span<const NetworkInput>) override { return true; }
    Poll read_inference(std::span<NetworkOutput> output) override {
        for (auto &row : output) {
            row = {};
            row.search = search;
            if (action < actions)
                row.scores[action] = 2;
            if (focus < focus_actions)
                row.focus_scores[focus] = 2;
            for (unsigned i = 0; i < observed_contact_count; ++i)
                row.retention[i] = (release & (1U << i)) ? -8.f : 8.f;
        }
        return Poll::Ready;
    }
    bool submit_training(const Weights &, const Weights &, std::span<const Sequence>) override { return false; }
    Poll read_training(Weights &) override { return Poll::Failed; }
    std::string_view device() const override { return "perception test fixture"; }
};

void sparse_arena(const fs::path &root) {
    auto catalog = load_catalog(root / "assets", {}, root / "assets/arena", {}, std::string(arena_session_id));
    const Terrain terrain(catalog.maps.front(), 8153, 30.065082829564098);
    auto rules = ArenaRules::elimination();
    rules.round_seconds = 240;
    rules.randomize_team_spawns = true;
    SpawnPauses pauses{};
    for (unsigned team = 1; team + 1 < catalog.factions.size(); ++team)
        pauses[team] = true;
    auto world = std::make_unique<World>(catalog, terrain, true, 80, std::nullopt, true,
                                         SpawnRosters{}, 16, rules, pauses, 8147);
    require(world->actors().size() == 32 && world->factions().front().alive == 16 &&
                world->factions().back().alive == 16,
            "elimination reproduction deploys only the first and last teams");
    Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::make_unique<Policy>());
    FactionModes modes{};
    modes.fill(Mode::Learn);
    world->attach_combat_ai(&learner, modes);
    for (unsigned tick = 0; tick < 12; ++tick)
        world->step();
    require(world->stats().ticks == 12 && learner.stats().gpu_inferences > 0,
            "a sparse Learn-bot Arena can leave deployment and run its first perception updates");
    for (unsigned team = 1; team + 1 < catalog.factions.size(); ++team)
        require(world->factions()[team].alive == 0, "paused middle teams stay absent during learning");
    world->attach_combat_ai(nullptr);
}

void long_range_contacts(const fs::path &root) {
    for (const auto metric : {h3::Geometry::Flat, h3::Geometry::Hyperbolic}) {
        auto catalog = load_catalog(root / "assets", {});
        VisualRecipe wall{.id = "test:long_range_wall"};
        wall.parts.push_back({.primitive = Primitive::Box, .center = {0, 8, 0}, .size = {16, 16, 2}, .solid = true});
        catalog.visuals.emplace(wall.id, wall);
        MapRecipe recipe{.id = "test:long_range", .radius = 540, .relief = 0};
        recipe.geometry = metric;
        recipe.generate_scenery = false;
        recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
        const Terrain terrain(recipe, 9127, 256, 33);
        const auto &space = terrain.space();
        const auto at = [&](double x, double y) { return terrain.surface(space.from_fermi(x, y)); };
        const std::array props{PropPlacement{wall.id, "Long-range sight blocker", at(0, 250)}};
        auto backend = std::make_unique<Policy>();
        auto *policy = backend.get();
        Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::move(backend));
        learner.mode(Mode::Frozen);
        World world(catalog, terrain, false, 12, props, false);
        world.reinforce_rate = 0;
        const auto bot = world.spawn("core:archer", 0, at(0, 0));
        require(bot && world.set_value(bot, Value::MoveSpeed, 0) && world.set_relation(0, 1, -1, true) &&
                    world.set_relation(0, 2, 0, true), "could not stage long-range observer");
        world.attach_combat_ai(&learner);
        learner.inspect_actor(bot.ref);
        const auto target = [&](int faction, double x, double y) {
            const auto actor = world.spawn("core:swordsman", faction, at(x, y), 0, ActorRole::Npc);
            require(actor && world.teleport(actor, at(x, y)) && world.set_ai(actor, false), "could not stage distant contact");
            return actor;
        };
        const auto near = target(1, 0, 20), incoming = target(1, 80, 400), edge = target(1, 0, -499);
        const auto neutral = target(2, -80, 400), ally = target(0, 40, 300);
        const auto blocked = target(1, 0, 450), outside = target(1, 0, -501);
        for (unsigned tick = 0; tick < 120; ++tick)
            world.step();
        const auto &actor = *world.inspect(bot);
        const auto slot = [&](Handle handle) {
            return static_cast<unsigned>(std::ranges::find(actor.combat_contacts, handle.ref, &CombatContactMemory::ref) -
                                         actor.combat_contacts.begin());
        };
        for (const auto contact : {near, incoming, edge, neutral, ally})
            require(slot(contact) < observed_contact_count && actor.combat_contacts[slot(contact)].last_seen,
                    "native 500 m search admits visible incoming enemies, neutrals and allies beyond the old cap");
        require(slot(blocked) == observed_contact_count && slot(outside) == observed_contact_count,
                "expanded awareness preserves native occlusion and the hard outer radius");
        require(learner.inspection(), "long-range observations reached the normal model inspector");
        const auto &observation = learner.inspection()->input.observation;
        for (const auto contact : {near, incoming, edge}) {
            const auto expected = space.dist(actor.position, world.inspect(contact)->position) / 60.;
            require(std::abs(observation[contact_offset(slot(contact)) + Range] - expected) < 1e-5,
                    "near contacts keep their old units and distant contacts retain distinct unsaturated distances");
        }
        require(world.combat_sight_stats().peak_refreshes_per_tick <= sight_refresh_budget,
                "long-range sight keeps the native per-tick refresh budget");
        policy->focus = slot(incoming) - contacts_per_side + 1;
        for (unsigned tick = 0; tick < 30; ++tick)
            world.step();
        require(learner.inspection()->current_target == incoming.ref &&
                    std::abs(learner.inspection()->input.observation[TargetRange] -
                        space.dist(world.inspect(bot)->position, world.inspect(incoming)->position) / 60.) < 1e-5,
                "current-target range preserves distances beyond 60 m instead of saturating all long-range observations");
    }
}

void search_area_counts(const fs::path &root) {
    auto catalog = load_catalog(root / "assets", {});
    VisualRecipe wall{.id = "test:census_wall"};
    wall.parts.push_back({.primitive = Primitive::Box, .center = {0, 3, 0}, .size = {30, 6, 1}, .solid = true});
    catalog.visuals.emplace(wall.id, wall);
    MapRecipe recipe{.id = "test:search_census", .radius = 220, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
    const Terrain terrain(recipe, 9127, 256, 33);
    const auto &space = terrain.space();
    const auto at = [&](double x, double y) { return terrain.surface(space.from_fermi(x, y)); };
    const std::array props{PropPlacement{wall.id, "Census occluder", at(0, 70)}};
    auto backend = std::make_unique<Policy>();
    auto *policy = backend.get();
    SearchVolume volume;
    volume.max_radius = 100;
    policy->search = encode_search_volume(volume);
    Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 96, props, false);
    world.reinforce_rate = 0;
    const auto bot = world.spawn("core:archer", 0, at(0, 0));
    require(bot && world.set_value(bot, Value::MoveSpeed, 0) && world.set_relation(0, 1, -1, true) &&
                world.set_relation(0, 2, 0, true), "search census observer is staged");
    world.attach_combat_ai(&learner);
    learner.inspect_actor(bot.ref);
    const auto actor = [&](int faction, double x, double y) {
        const auto handle = world.spawn("core:swordsman", faction, at(x, y), 0, ActorRole::Npc);
        require(handle && world.teleport(handle, at(x, y)) && world.set_ai(handle, false), "census actor is staged");
        return handle;
    };
    for (unsigned i = 0; i < 12; ++i) {
        actor(0, 8 + 3 * (i % 6), 12 + 4 * (i / 6));
        actor(1, -(8. + 3 * (i % 6)), 18 + 4 * (i / 6));
    }
    std::array<Handle, 7> neutrals;
    for (unsigned i = 0; i < neutrals.size(); ++i) neutrals[i] = actor(2, 40 + 3 * i, 30);
    actor(0, 12, 90); // Allies are counted through the wall, unlike enemies and neutrals.
    const auto blocked_enemy = actor(1, 0, 90), blocked_neutral = actor(2, -8, 90);
    actor(1, 150, 0); // Inside the sensor radius, outside the selected footprint.
    const auto run = [&] { for (unsigned tick = 0; tick < 180; ++tick) world.step(); };
    const auto check = [&](std::array<unsigned, 3> expected) {
        const auto &search = world.inspect(bot)->combat_search;
        if (search.area_count != expected)
            std::cerr << "Census actual " << search.area_count[0] << '/' << search.area_count[1] << '/' << search.area_count[2] << '\n';
        require(search.area_count == expected, "census uses the exact footprint and current LOS before slot caps");
        require(learner.inspection(), "census reaches a real saved model observation");
        require(std::ranges::all_of(learner.inspection()->input.observation, [](float value) { return std::isfinite(value); }),
                "every observation passed to the model remains finite during full slots, occlusion and stale-memory updates");
        for (unsigned group = 0; group < 3; ++group)
            require(std::abs(learner.inspection()->input.observation[SearchFriendlyCount + group] * search_count_scale -
                        expected[group]) < 1e-5, "three independent census scalars reach the model without slot clipping");
    };
    run();
    check({13, 12, 7});
    const auto &memory = world.inspect(bot)->combat_contacts;
    require(std::ranges::count_if(memory, [](const auto &record) { return record.ref != 0; }) == observed_contact_count,
            "census still exceeds capacities when all 25 retained slots are occupied");
    require(std::ranges::none_of(memory, [&](const auto &record) { return record.ref == blocked_enemy.ref || record.ref == blocked_neutral.ref; }),
            "occluded enemy and neutral actors are not secretly discovered");
    const auto remembered = std::ranges::find(memory, neutrals[0].ref, &CombatContactMemory::ref);
    require(remembered != memory.end(), "the nearest neutral has a retained record before losing sight");
    const auto before = *remembered;
    require(world.teleport(neutrals[0], at(3, 90)) && world.set_value(neutrals[0], Value::MaxHealth, 1),
            "a previously seen neutral moves out of sight");
    run();
    check({13, 12, 6});
    const auto after = std::ranges::find(world.inspect(bot)->combat_contacts, neutrals[0].ref, &CombatContactMemory::ref);
    require(after != world.inspect(bot)->combat_contacts.end() && after->last_seen == before.last_seen &&
                after->values[CurrentHealth] == before.values[CurrentHealth] && after->values[HealthCapacity] == before.values[HealthCapacity] &&
                space.dist(after->point, before.point) < 1e-8,
            "out-of-sight neutral memory does not receive live position, health or sighting updates");
    volume.max_radius = 35;
    policy->search = encode_search_volume(volume);
    run();
    check({12, 12, 0});
    require(world.combat_sight_stats().peak_refreshes_per_tick <= sight_refresh_budget,
            "census respects the existing global native sight budget");
}

void aim_alignment_observations(const fs::path &root) {
    const auto catalog = load_catalog(root / "assets", {});
    const auto profiles = load_profiles(root / "assets/core/combat_ai.lua");
    MapRecipe recipe{.id = "test:aim_alignment_observations", .radius = 220, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
    const Terrain terrain(recipe, 9127, 256, 33);
    const auto &space = terrain.space();
    const auto at = [&](double x, double z) { return terrain.surface(space.from_fermi(x, z)); };
    for (const int initial_relation : {1, 0}) {
        auto backend = std::make_unique<Policy>();
        auto *policy = backend.get();
        Learner learner(profiles, {}, std::move(backend), {.aim_objective = AimObjective::Combat});
        learner.mode(Mode::Frozen);
        unsigned model = 0;
        const auto *profile = learner.profile("core:archer", model);
        require(profile, "aim alignment fixture has an Archer profile");
        const auto wait = std::ranges::find(profile->intents, Intent::Wait);
        require(wait != profile->intents.end(), "aim alignment fixture can hold its look");
        policy->action = static_cast<unsigned>(wait - profile->intents.begin());
        World world(catalog, terrain, false, 12, std::span<const PropPlacement>{}, false);
        world.reinforce_rate = 0;
        const auto bot = world.spawn("core:archer", 0, at(0, 0), 0);
        const auto target = world.spawn("core:swordsman", 1, at(12, 120), 0, ActorRole::Npc);
        require(bot && target && world.teleport(target, at(12, 120)) && world.set_ai(target, false) &&
                    world.set_value(bot, Value::MoveSpeed, 0) && world.set_relation(0, 1, initial_relation, true) &&
                    world.set_tactical_order(bot, at(0, 0), 0, 0, true, TacticalOrder::Combat::Adaptive),
                "aim alignment fixture stages a distant actor inside the native cone");
        world.attach_combat_ai(&learner);
        learner.inspect_actor(bot.ref);
        const auto advance = [&] { for (unsigned tick = 0; tick < 90; ++tick) world.step(); };
        const auto slot = [&] {
            const auto &records = world.inspect(bot)->combat_contacts;
            return static_cast<unsigned>(std::ranges::find(records, target.ref, &CombatContactMemory::ref) - records.begin());
        };
        advance();
        const unsigned original_slot = slot();
        require(original_slot < observed_contact_count && (initial_relation ? original_slot < contacts_per_side :
                    original_slot >= contact_count), "initial relationship chooses the expected stable admission group");
        require(learner.inspection() && world.inspect(bot)->combat_look &&
                    learner.inspection()->input.observation[AimAlignedAlly] == initial_relation &&
                    learner.inspection()->input.observation[AimAlignedHostile] == 0,
                "native cone uses unsaturated distant geometry and does not call neutral contacts hostile");
        require(world.set_relation(0, 1, -1, true), "aim alignment changes diplomacy to hostile");
        advance();
        require(slot() == original_slot && learner.inspection()->input.observation[AimAlignedAlly] == 0 &&
                    learner.inspection()->input.observation[AimAlignedHostile] == 1 &&
                    std::abs(learner.inspection()->input.observation[AimAlignedDistance] -
                        space.dist(world.inspect(bot)->position, world.inspect(target)->position) / 60.) < 1e-5,
                "hostility in an original friendly or neutral slot reaches the model with the correct native cone distance");
        require(world.set_relation(0, 1, 1, true), "aim alignment changes diplomacy back to friendly");
        advance();
        require(slot() == original_slot && learner.inspection()->input.observation[AimAlignedAlly] == 1 &&
                    learner.inspection()->input.observation[AimAlignedHostile] == 0,
                "friendship updates aim-cone input flags without moving the stable contact slot");
        world.attach_combat_ai(nullptr);
    }
}

void admission_order(const fs::path &root) {
    const auto catalog = load_catalog(root / "assets", {});
    MapRecipe recipe{.id = "test:admission_order", .radius = 550, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double x, double) {
                                      if (x <= -70) return 32.;
                                      if (x < -10) return 32. - (x + 70) * .5;
                                      if (x <= 20) return 2.;
                                      if (x < 90) return 2. + (x - 20) * (50. / 70.);
                                      if (x <= 150) return 52.;
                                      return std::min(112., 52. + (x - 150) * .75);
                                  },
                                  .trail = +[](double, double) { return 0.; }};
    const Terrain terrain(recipe, 9127, 256, 33);
    const auto &space = terrain.space();
    const auto at = [&](double x, double y) { return terrain.surface(space.from_fermi(x, y)); };
    for (const bool farthest : {false, true})
        for (const bool height_first : {false, true}) {
            auto backend = std::make_unique<Policy>();
            auto *policy = backend.get();
            SearchVolume volume;
            volume.farthest_first = farthest;
            volume.highest_first = height_first;
            policy->search = encode_search_volume(volume);
            Learner learner(load_profiles(root / "assets/core/combat_ai.lua"), {}, std::move(backend));
            learner.mode(Mode::Frozen);
            World world(catalog, terrain, false, 32, std::span<const PropPlacement>{}, false);
            world.reinforce_rate = 0;
            const auto bot = world.spawn("core:archer", 0, at(-80, 0));
            require(bot && world.set_value(bot, Value::MoveSpeed, 0), "could not stage admission-order observer");
            world.attach_combat_ai(&learner);
            for (unsigned tick = 0; tick < 12; ++tick)
                world.step();
            std::vector<Handle> expected;
            const auto spawn = [&](double x, double y) {
                const auto target = world.spawn("core:swordsman", 0, at(x, y), 0, ActorRole::Npc);
                require(target && world.teleport(target, at(x, y)) && world.set_ai(target, false), "could not stage admission candidate");
                return target;
            };
            for (unsigned i = 0; i < 6; ++i) {
                const double radius = 240 + 40 * i;
                expected.push_back(spawn(10, std::sqrt(radius * radius - 90 * 90)));
                expected.push_back(spawn(120, std::sqrt(radius * radius - 200 * 200)));
            }
            const auto outside_radius = spawn(0, 510), outside_height = spawn(250, 80);
            const auto origin = world.inspect(bot)->position;
            std::ranges::sort(expected, [&](Handle a, Handle b) {
                const auto p = world.inspect(a)->position, q = world.inspect(b)->position;
                const auto dp = space.dist(space.ground(origin), space.ground(p));
                const auto dq = space.dist(space.ground(origin), space.ground(q));
                const auto ap = search_candidate_priority(volume, dp, space.height(p) - space.height(origin));
                const auto bp = search_candidate_priority(volume, dq, space.height(q) - space.height(origin));
                return ap == bp ? a.ref < b.ref : ap > bp;
            });
            for (unsigned tick = 0; tick < 90; ++tick)
                world.step();
            const auto &actor = *world.inspect(bot);
            std::array<RefId, contacts_per_side> retained{};
            for (unsigned i = 0; i < contacts_per_side; ++i) {
                require(actor.combat_contacts[i].ref == expected[i].ref,
                        "vacant contact slots follow the chosen native distance and vertical ordering");
                retained[i] = actor.combat_contacts[i].ref;
            }
            require(std::ranges::none_of(actor.combat_contacts, [&](const auto &record) {
                        return record.ref == outside_radius.ref || record.ref == outside_height.ref;
                    }), "ordering never admits an actor outside the radius or height bounds");
            require(actor.combat_search.geometry && actor.combat_search.geometry->volume.farthest_first == farthest &&
                        actor.combat_search.geometry->volume.highest_first == height_first,
                    "the actual policy outputs carry both ordering signals into the recorded native sweep");
            volume.farthest_first = !farthest;
            volume.highest_first = !height_first;
            policy->search = encode_search_volume(volume);
            for (unsigned tick = 0; tick < 45; ++tick)
                world.step();
            for (unsigned i = 0; i < contacts_per_side; ++i)
                require(actor.combat_contacts[i].ref == retained[i], "changing scan order does not reorder or evict retained contact slots");
        }
}

void cyclic_and_perception_heads() {
    auto weights = std::make_unique<Weights>(initial_weights(617));
    NetworkInput a, b;
    constexpr float epsilon = 1e-5f;
    a.observation[TargetYawError] = 1 - epsilon;
    b.observation[TargetYawError] = -1 + epsilon;
    a.observation[TargetYawCos] = b.observation[TargetYawCos] = -1;
    a.observation[TargetYawSin] = epsilon;
    b.observation[TargetYawSin] = -epsilon;
    NetworkLayers la, lb;
    const auto oa = infer(*weights, a, &la), ob = infer(*weights, b, &lb);
    require(la.dense_input[TargetYawError] == 0 && lb.dense_input[TargetYawError] == 0, "wrapped yaw reached a real model column");
    for (unsigned i = 0; i < encoded_features; ++i)
        require(std::abs(la.dense_input[i] - lb.dense_input[i]) < 3 * epsilon, "cyclic inputs jumped at the yaw seam");
    for (unsigned i = 0; i < score_count; ++i)
        require(std::abs(oa.scores[i] - ob.scores[i]) < 1e-4, "policy scores jumped at the yaw seam");
    require(oa.search == default_search_controls && oa.retention[0] == 4, "fresh perception heads lost broad-search/keep defaults");
    ComplexAimOutput aim{};
    aim[CoarseSensitivity] = {.8, .8};
    aim[FineSensitivity] = {.5, .5};
    aim[PositiveDirection] = {1, 1};
    aim[AimLock] = std::polar(.1, .4);
    aim[PitchLock] = {.15 / fine_aim_step, 0};
    constexpr unsigned mask = (1U << aim_choices) - 1;
    const auto first = select_complex_aim_rate(aim, {.35, .1}, mask, .1, 3);
    aim[AimLock] *= 100;
    const auto second = select_complex_aim_rate(aim, {.35, .1}, mask, .1, 3);
    require(first.score == second.score && std::abs(first.rate - second.rate) < 1e-8, "yaw output magnitude affected the turn");
    auto sequence = std::make_unique<Sequence>();
    auto &step = (*sequence)[burn_in];
    step.mask = 1;
    step.action = 0;
    step.reward = 1;
    step.perception_active = 3;
    step.search_action = default_search_controls;
    step.search_action[0] = .05f;
    step.release_mask = 1U << contacts_per_side;
    step.observation[contact_offset(contacts_per_side) + Present] = 1;
    step.observation[contact_offset(contacts_per_side) + Relation] = -1;
    const auto initial = infer(*weights, {.observation = step.observation});
    step.perception_log_probability = perception_log_probability(initial.search, initial.retention,
        step.search_action, step.release_mask, step.observation);
    auto scratch = std::make_unique<TrainingScratch>();
    require(train_cpu_batch(*weights, *weights, std::span(sequence.get(), 1), *scratch, 1.f, nullptr),
            "perception replay update failed");
    require(scratch->candidate[compact_layout.search_offset + width] > (*weights)[compact_layout.search_offset + width] &&
            scratch->candidate[compact_layout.retention_offset + width] < (*weights)[compact_layout.retention_offset + width],
            "positive return failed to train the chosen search and release actions");
    step.perception_active = 1;
    step.perception_log_probability = perception_log_probability(initial.search, initial.retention,
        step.search_action, step.release_mask, step.observation, false);
    require(train_cpu_batch(*weights, *weights, std::span(sequence.get(), 1), *scratch, 1.f, nullptr) &&
            std::ranges::equal(std::span(scratch->candidate).subspan(compact_layout.search_offset,
                compact_layout.retention_offset - compact_layout.search_offset),
                std::span(*weights).subspan(compact_layout.search_offset, compact_layout.retention_offset - compact_layout.search_offset)),
            "a non-exploratory sweep trained a fictitious Gaussian query action");
}

void checkpoint_migration(const fs::path &root, const fs::path &source, const fs::path &output) {
    const auto profiles = load_profiles(root / "assets/core/combat_ai.lua");
    for (const auto family : {WeightSet::Standard57k, WeightSet::Standard93k, WeightSet::Wide673k, WeightSet::Grokfast858k}) {
        auto bank = std::make_unique<ModelWeights>(combat_model(family));
        initialize_model_weights(family, *bank);
        const auto seed = root / "assets/core/combat-models" / (std::string(weight_set_name(family)) + ".bin");
        const auto record = read_model_checkpoint(seed, profiles, family, *bank);
        require(record.has_value(), "bundled seed did not migrate to the perception layout");
        const auto &layout = network_layout(combat_model(family).size);
        require(std::ranges::all_of((*bank)[0].subspan(layout.search_offset), [](float value) { return value == 0; }),
                "migrated seed has non-neutral perception weights");
    }
    constexpr auto family = WeightSet::GrokfastFullComplexDuel;
    const auto &spec = combat_model(family);
    auto bank = std::make_unique<ModelWeights>(spec);
    initialize_model_weights(family, *bank);
    const auto record = read_model_checkpoint(source, profiles, family, *bank);
    require(record && record->version == spec.terrain_version, "actual saved Duel checkpoint did not migrate");
    for (unsigned role = 0; role < classes; ++role) {
        const auto &layout = network_layout(spec.size);
        require(valid_weights((*bank)[role]) && std::ranges::all_of((*bank)[role].subspan(2 * layout.search_offset),
                    [](float value) { return value == 0; }), "Duel migration changed perception defaults or produced invalid weights");
    }
    const auto digest = model_digest(*bank);
    const auto destination = output / "duel-v17-roundtrip.bin";
    save_model_checkpoint(destination, profiles, family, *bank, record->progress);
    const auto restored = read_model_checkpoint(destination, profiles, family, *bank);
    require(restored && restored->version == spec.version && restored->progress.updates == record->progress.updates &&
            model_digest(*bank) == digest, "migrated Duel weights or training counters failed their current-format round trip");
    std::cout << "PASS bundled seeds and actual Duel migration: old_version=" << std::hex << record->version
              << " new_version=" << restored->version << std::dec << " updates="
              << std::accumulate(record->progress.updates.begin(), record->progress.updates.end(), std::uint64_t{})
              << " parameters=" << spec.total_parameters() << " digest=" << digest << '\n';
}

void stable_contacts(const fs::path &root) {
    auto catalog = load_catalog(root / "assets", {});
    const auto profiles = load_profiles(root / "assets/core/combat_ai.lua");
    MapRecipe recipe{.id = "test:stable_contacts", .radius = 540, .relief = 0};
    recipe.geometry = h3::Geometry::Flat;
    recipe.generate_scenery = false;
    recipe.layout = TerrainLayout{.height = +[](double, double) { return 2.; }, .trail = +[](double, double) { return 0.; }};
    const Terrain terrain(recipe, 9127, 256, 33);
    const auto point = [&](double x, double y) { return terrain.space().from_fermi(x, y, 2); };
    VisualRecipe wall{.id = "test:perception_wall"};
    PartRecipe part{};
    part.primitive = Primitive::Box;
    part.center = {0, 3, 0};
    part.size = {4, 6, .5};
    part.solid = true;
    wall.parts.push_back(part);
    catalog.visuals.emplace(wall.id, wall);
    const std::array props{PropPlacement{wall.id, "Sight barrier", point(0, 15)}};
    auto backend = std::make_unique<Policy>();
    auto *policy = backend.get();
    policy->search = encode_search_volume({.min_radius = 20, .max_radius = 40, .near_half_width = .65,
                                          .far_half_width = .9, .min_height = -1, .max_height = 1});
    Learner learner(profiles, {}, std::move(backend));
    learner.mode(Mode::Frozen);
    World world(catalog, terrain, false, 32, props, false);
    world.reinforce_rate = 0;
    world.attach_combat_ai(&learner);
    const auto observer = world.spawn("core:archer", 0, point(0, 0));
    require(observer && world.teleport(observer, point(0, 0)) && world.set_value(observer, Value::MoveSpeed, 0) &&
                world.set_tactical_order(observer, point(0, 0), 0, 0, true, TacticalOrder::Combat::Adaptive) &&
                world.set_relation(0, 1, -1, true) && world.set_relation(0, 2, 0, true), "could not stage observer");
    learner.inspect_actor(observer.ref);
    const auto advance = [&](unsigned ticks) {
        for (unsigned i = 0; i < ticks; ++i) {
            // The native route may turn a sentry at its post. Request the same
            // world direction through the actual body-relative output contract.
            const auto direction = std::polar(1., -world.inspect(observer)->yaw);
            policy->search[4] = static_cast<float>(direction.real());
            policy->search[5] = static_cast<float>(direction.imag());
            world.step();
        }
    };
    advance(12);
    const auto spawn = [&](int faction, double x, double y) {
        const auto actor = world.spawn("core:swordsman", faction, point(x, y), 0, ActorRole::Npc);
        require(actor && world.teleport(actor, point(x, y)) && world.set_ai(actor, false), "could not stage target");
        return actor;
    };
    std::vector<Handle> near;
    for (unsigned i = 0; i < 14; ++i)
        near.push_back(spawn(1, (static_cast<int>(i % 5) - 2) * 1.2, 3 + i / 5 * 2.));
    const auto far = spawn(1, 8, 30), neutral = spawn(2, -8, 30), blocked = spawn(1, 0, 30);
    advance(100);
    const auto slot_of = [&](RefId id) {
        const auto &slots = world.inspect(observer)->combat_contacts;
        return static_cast<unsigned>(std::ranges::find(slots, id, &CombatContactMemory::ref) - slots.begin());
    };
    const unsigned slot = slot_of(far.ref), neutral_slot = slot_of(neutral.ref);
    if (slot == observed_contact_count || neutral_slot == observed_contact_count) {
        const auto &actor = *world.inspect(observer);
        std::cerr << "query diagnostics: tick=" << world.stats().ticks << " yaw=" << actor.yaw
                  << " scans=" << actor.combat_search.scan_serial << " observations=" << actor.combat_search.observation_tick
                  << " radii=" << actor.combat_search.requested.min_radius << ',' << actor.combat_search.requested.max_radius
                  << " rays=" << world.combat_sight_stats().cpu_rays << '\n';
        if (actor.combat_search.geometry)
            std::cerr << "contains far=" << search_contains(terrain.space(), *actor.combat_search.geometry, world.inspect(far)->position)
                      << " neutral=" << search_contains(terrain.space(), *actor.combat_search.geometry, world.inspect(neutral)->position) << '\n';
        for (unsigned i = 0; i < actor.combat_contacts.size(); ++i)
            if (actor.combat_contacts[i].ref)
                std::cerr << "slot " << i << " id=" << actor.combat_contacts[i].ref << " seen=" << actor.combat_contacts[i].last_seen << '\n';
    }
    require(slot < observed_contact_count && neutral_slot < observed_contact_count, "sweep did not admit distant hostile and neutral");
    require(slot_of(blocked.ref) == observed_contact_count, "occluded hostile entered the contact list");
    for (const auto actor : near)
        require(slot_of(actor.ref) == observed_contact_count, "close crowd occupied a slot outside the requested annulus");
    const auto saved = world.inspect(observer)->combat_contacts[slot];
    require(world.teleport(far, point(2, 31)) && world.damage_actor(far, 12, 0), "could not move target behind cover");
    advance(45);
    const auto &hidden = world.inspect(observer)->combat_contacts[slot];
    require(hidden.last_seen == saved.last_seen && hidden.values == saved.values &&
            terrain.space().dist(hidden.point, saved.point) < 1e-9, "occluded slot received hidden movement or health");
    require(world.teleport(far, point(0, 510)), "could not move target out of range");
    advance(240);
    const auto &stale = world.inspect(observer)->combat_contacts[slot];
    require(stale.ref == far.ref && stale.last_seen == saved.last_seen &&
            terrain.space().dist(stale.point, saved.point) < 1e-9 && stale.values == saved.values,
            "out-of-range slot expired, moved, or received hidden live state");
    require(slot_of(neutral.ref) == neutral_slot, "unrelated slot shifted automatically");
    require(world.set_relation(0, 2, -1, true), "could not change diplomacy");
    advance(35);
    require(slot_of(neutral.ref) == neutral_slot && learner.inspection()->input.observation[contact_offset(neutral_slot) + Relation] < 0,
            "diplomacy moved a retained slot or failed to publish its current relation");
    require(world.teleport(neutral, point(0, 35)), "could not hide retained neutral");
    advance(45);
    require(world.damage_actor(neutral, 1e7, 0), "could not kill hidden contact");
    advance(3);
    require(!world.inspect(neutral) && world.inspect(observer)->combat_contacts[neutral_slot].ref == neutral.ref &&
            !world.inspect(observer)->combat_contacts[neutral_slot].confirmed_dead, "hidden death leaked into the retained snapshot");
    require(world.teleport(far, point(8, 30)), "could not reacquire target");
    advance(60);
    require(world.damage_actor(far, 1e7, 0), "could not kill visible target");
    advance(3);
    require(!world.inspect(far) && world.inspect(observer)->combat_contacts[slot].ref == far.ref &&
            world.inspect(observer)->combat_contacts[slot].confirmed_dead, "confirmed death did not retain its slot");
    policy->release = 1U << slot;
    advance(40);
    require(world.inspect(observer)->combat_contacts[slot].ref == 0, "model could not release its dead contact");
    policy->release = 0;
    const auto replacement = spawn(1, 10, 31);
    advance(70);
    require(slot_of(replacement.ref) == slot && slot_of(neutral.ref) == neutral_slot,
            "new contact did not fill the vacancy without reordering other slots");
    require(world.combat_sight_stats().peak_refreshes_per_tick <= sight_refresh_budget,
            "LOS refresh exceeded its global per-tick budget");
    std::cout << "LOS: " << world.combat_sight_stats().cpu_rays << " native rays, "
              << world.combat_sight_stats().reused_geometry << " geometry reuses\n";
}
} // namespace
int main(int argc, char **argv) {
    try {
        require(argc == 2 || argc == 4, "expected source directory, optionally old Duel snapshot and output directory");
        if (argc == 4) {
            checkpoint_migration(argv[1], argv[2], argv[3]);
            return 0;
        }
        geometry();
        sparse_arena(argv[1]);
        cyclic_and_perception_heads();
        stable_contacts(argv[1]);
        long_range_contacts(argv[1]);
        search_area_counts(argv[1]);
        aim_alignment_observations(argv[1]);
        admission_order(argv[1]);
        std::cout << "PASS perception geometry, fixed contacts, stale snapshots, death, release and LOS budget ("
                  << assertions << " assertions)\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL perception: " << error.what() << '\n';
        return 1;
    }
}
