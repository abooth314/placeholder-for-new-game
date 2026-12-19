#include "modes/coppermere/match.hpp"
#include "modes/coppermere/hydrology.hpp"
#include "modes/coppermere/fences.hpp"
#include "modes/coppermere/grade_bounds.hpp"
#include "modes/coppermere/audit_io.hpp"
#include "ai/combat_learner.hpp"
#include "view/window_light.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <thread>

namespace {
using namespace curved;
using namespace curved::coppermere;

void check(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

void height_cache_test(const Catalog &catalog) {
    const auto original = catalog.landscape_content;
    auto replacement = std::make_shared<LandscapeContent>();
    replacement->tables = original->tables;
    auto &records = replacement->tables.at("coppermere/controls-landform-hpp/districts").records;
    check(!records.empty(), "Missing district controls for height cache test");
    // Raise all three pads at every objective. Later terrain stages can mask a
    // pad, so locate a point where the complete uncached recipe really differs.
    for (auto &record : records) {
        check(record.array.size() == 4, "Unexpected district record shape");
        for (std::size_t i = 1; i != 4; ++i) {
            auto &location = record.array[i];
            check(location.array.size() == 3, "Unexpected district location shape");
            location.array[2].number += 25.;
        }
    }
    const auto bits = [](double value) { return std::bit_cast<std::uint64_t>(value); };
    const auto trace = [](const std::shared_ptr<const LandscapeContent> &content, double west, double north) {
        LandscapeEvaluation scope(content);
        return inspect_height(west, north).final;
    };
    double west = 0., north = 0.;
    bool found = false;
    {
        LandscapeEvaluation scope(original);
        for (const auto &district : districts) {
            for (const auto location : {district.flag, district.yard, district.pickup}) {
                for (int x = -4; x <= 4 && !found; ++x)
                    for (int y = -4; y <= 4 && !found; ++y) {
                        const double w = -location.east + x * 2., n = location.north + y * 2.;
                        if (bits(trace(original, w, n)) != bits(trace(replacement, w, n))) {
                            west = w; north = n; found = true;
                        }
                    }
            }
            if (found) break;
        }
    }
    check(found, "Modified district controls did not change a final terrain sample");
    const auto retained_height = [](const std::shared_ptr<const LandscapeContent> &content) {
        LandscapeEvaluation scope(content);
        const auto recipe = field_recipe(false);
        check(recipe.layout && bool(recipe.layout->height), "Coppermere height callback missing");
        return recipe.layout->height;
    };
    const auto original_height = retained_height(original);
    const auto replacement_height = retained_height(replacement);
    const auto verify = [&](const std::shared_ptr<const LandscapeContent> &content, const auto &height,
                            double w, double n) {
        const auto expected = bits(trace(content, w, n));
        for (int i = 0; i != 3; ++i)
            check(bits(height(w, n)) == expected, "Height callback differs from uncached recipe");
    };
    // The audit retains the complete pre-road recipe even where an exactly
    // weighted road makes those stages redundant in ordinary sampling.
    // Include open ground, road centers/shoulders, water and both catalogs.
    unsigned compared = 0;
    for (int w = -330; w <= 330; w += 11)
        for (int n = -220; n <= 220; n += 11) {
            verify(original, original_height, w, n);
            verify(replacement, replacement_height, w, n);
            compared += 2;
        }
    // Both sides of the relief bins, including exterior clamped bins,
    // must agree with the trace that applies all authored features.
    for (int w = -396; w <= 396; w += 12)
        for (int n = -300; n <= 300; n += 12) {
            verify(original, original_height, std::nextafter(double(w), -INFINITY), std::nextafter(double(n), INFINITY));
            verify(replacement, replacement_height, std::nextafter(double(w), INFINITY), std::nextafter(double(n), -INFINITY));
            compared += 2;
        }
    const auto flat = std::make_unique<survey::FlatExposure>();
    check(!(*flat)(-408.,-300.) && !(*flat)(385.,0.) && !(*flat)(NAN,0.), "Unguarded survey boundary");
    unsigned skipped = 0;
    for (int e = -404; e < 380; e += 3)
        for (int n = -296; n < 296; n += 3) {
            const double x = e + ((e + 405) % 5) * .237;
            const double y = n + ((n + 298) % 7) * .159;
            if (!(*flat)(x,y)) continue;
            verify(original,original_height,-x,y);
            verify(original,original_height,-std::nextafter(double(e+1),-INFINITY),double(n));
            ++skipped;
            compared += 2;
        }
    check(skipped > 1000, "Survey bounds did not skip any meaningful area");
    std::cout << "Coppermere flat-exposure sample pairs: " << skipped << '\n';
    std::cout << "Coppermere complete-recipe height comparisons: " << compared << '\n';
    for (int i = 0; i != 8; ++i) {
        verify(original, original_height, west, north);
        verify(replacement, replacement_height, west, north);
    }
    for (double w : {0., -0., west, std::nextafter(west, INFINITY), std::nextafter(west, -INFINITY)})
        for (double n : {0., -0., north, std::nextafter(north, INFINITY), std::nextafter(north, -INFINITY)}) {
            verify(original, original_height, w, n);
            verify(replacement, replacement_height, w, n);
        }
    for (int i = 0; i != 16; ++i) {
        auto transient = std::make_shared<LandscapeContent>();
        transient->tables = (i % 2 ? original : replacement)->tables;
        const auto transient_height = retained_height(transient);
        verify(transient, transient_height, west, north);
    }
    {
        LandscapeAuthoring author;
        verify(original, original_height, west, north);
        verify(replacement, replacement_height, west, north);
    }
    verify(original, original_height, west, north);
    verify(replacement, replacement_height, west, north);
    std::atomic<bool> isolated{true};
    const auto concurrent = [&](std::shared_ptr<const LandscapeContent> content, const auto &height) {
        const auto expected = bits(trace(content, west, north));
        for (int i = 0; i != 128; ++i)
            if (bits(height(west, north)) != expected) isolated = false;
    };
    std::thread first([&] { concurrent(original, original_height); });
    std::thread second([&] { concurrent(replacement, replacement_height); });
    first.join(); second.join();
    check(isolated, "Concurrent terrain evaluations shared another content's result");
}

void advance(Rules &rules, Tick from, Tick to) {
    for (Tick now = from + 1; now <= to; ++now)
        rules.advance(now);
}

void rule_tests() {
    for (unsigned bases = 1; bases <= site_count; ++bases) {
        Rules rules;
        for (std::size_t i = 0; i < bases; ++i)
            check(rules.finish_channel(i, 0, 1) == Change::Claimed, "Neutral flag did not start an assault");
        const auto capture = 1 + claim_time;
        advance(rules, 1, capture - 1);
        check(rules.scores()[0].bases == 0 && rules.scores()[0].resources == 0,
              "Contested flag produced income");
        advance(rules, capture - 1, capture);
        check(rules.scores()[0].bases == bases, "Capture did not resolve at sixty seconds");
        advance(rules, capture, capture + income_interval[bases] - 1);
        check(rules.scores()[0].resources == 0, "Income arrived before its first tick");
        advance(rules, capture + income_interval[bases] - 1, capture + income_interval[bases]);
        check(rules.scores()[0].resources == income_amount[bases], "Wrong resource tick for this base count");
    }

    Rules rules(true);
    Tick tick = 1;
    check(rules.finish_channel(0, 0, tick) == Change::Claimed, "First assault failed");
    check(!rules.can_channel(0, 1, tick + banner_delay - 1), "Banner swapped too early");
    tick += channel_time + banner_delay;
    check(rules.finish_channel(0, 1, tick) == Change::Assaulted, "Neutral re-assault did not flip");
    advance(rules, tick, tick + claim_time - 1);
    check(rules.sites()[0].secured() == -1, "Neutral re-assault did not restart the timer");
    advance(rules, tick + claim_time - 1, tick + claim_time);
    tick += claim_time + banner_delay;
    check(rules.sites()[0].secured() == 1, "Re-assault owner did not take the base");
    check(rules.finish_channel(0, 0, tick) == Change::Assaulted && rules.scores()[1].bases == 0,
          "Assault on an occupied base did not disable its income");
    tick += channel_time + banner_delay;
    check(rules.finish_channel(0, 1, tick) == Change::Defended && rules.sites()[0].secured() == 1,
          "Former owner did not restore the base immediately");
    check(rules.finish_channel(0, 1, tick + banner_delay) == Change::None, "Team could assault its own base");
    for (std::size_t i = 1; i < site_count; ++i)
        check(rules.finish_channel(i, 1, tick) == Change::Claimed, "Five-base setup failed");
    advance(rules, tick, tick + claim_time + seconds(70));
    const auto score = rules.scores()[1];
    check(rules.complete() && rules.winner() == 1 && score.resources == goal_score && score.marks == 3 &&
              rules.scores()[0].marks == 1 && score.most_bases == 5 && score.honor == 1 + goal_score / 160 &&
              score.reputation == 10 * (goal_score / 120),
          "End condition, score cap or holiday rewards failed");
    check(!rules.can_channel(0, 0, tick + seconds(180)), "Completed game accepted another assault");
}

void step(Match &match, Tick count) {
    for (Tick i = 0; i < count; ++i)
        match.step();
}

void source_fixture_sides(const Battlefield &field) {
    const auto &space = field.terrain.space();
    const auto origin = mine_section_origin(space, mine_sections[2]);
    const auto axes = space.frame(origin, mine_section_heading(space, origin));
    bool left_bones = false, right_lantern = false;
    for (const auto &prop : field.props) {
        if (prop.visual != "coppermere:old_bones" && prop.visual != "coppermere:mine_lantern")
            continue;
        const auto delta = space.log(origin, prop.position);
        const double x = space.dot(delta, axes.east), z = space.dot(delta, axes.north);
        left_bones |= prop.visual == "coppermere:old_bones" && std::abs(z - .20) < .5 && x < -1.8 && x > -2.5;
        right_lantern |= prop.visual == "coppermere:mine_lantern" && std::abs(z - 1.56) < .5 && x > .2 && x < 1.2;
    }
    // Pinned left10 attachment0 has negative local V; attachment1 is on
    // positive V. Placed MODF/portal axes establish +V -> native +X.
    check(left_bones && right_lantern, "Source Mine furnishings were mirrored across the passage");
}

void worksite_windows(const Catalog &catalog, const Battlefield &field) {
    const auto &space = field.terrain.space();
    constexpr double farm_x = .86, farm_z = 1.12, forge_x = .90, forge_z = 1.35;
    const auto origin = worksites[farm].center.native(space);
    const auto yaw = worksite_heading(space, worksites[farm]);
    const auto at = [&](double x, double y, double z) {
        return space.offset(origin, x * farm_x, y, z * farm_z, yaw);
    };
    World world(catalog, field.terrain, false, 1, std::span(field.props), false);
    world.ai = world.combat = false;
    check(world.visible_at(at(-7.2, 2.15, .14), at(-8.7, 2.15, .14)) &&
              world.visible_at(at(7.2, 2.15, .14), at(8.7, 2.15, .14)),
          "Farm window openings do not connect the interior and exterior");
    check(!world.visible_at(at(-7.2, 2.15, 3.0), at(-8.7, 2.15, 3.0)),
          "Farm window work removed the adjacent solid wall");
    for (const double side : {-1., 1.})
        check(world.visible_at(at(side*7.2, 4.67, 0), at(side*8.7, 4.67, 0)),
              "Farm upper gable window is not open to both sides");
    for (const auto [x, z] : {std::pair{0., 0.}, std::pair{4., -2.},
                              std::pair{4., 3.}, std::pair{-3., 2.}}) {
        const auto indoors = at(x, 2., z);
        check(world.precipitation_blocked(indoors, space.height(indoors) + 14.),
              "The Farm roof does not shelter its interior");
        check(!world.visible_at(indoors, at(x, 10., z)),
              "The Farm roof does not block a shot from above");
    }
    const auto &stable_site = worksites[stable];
    const auto stable_origin = stable_site.center.native(space);
    const auto stable_yaw = worksite_heading(space, stable_site);
    const auto stable_at = [&](double x, double y, double z) {
        return space.offset(stable_origin, x, y, z, stable_yaw);
    };
    for (const double side : {-1., 1.})
        check(world.visible_at(stable_at(side*6.2,2.48,.06), stable_at(side*7.5,2.48,.06)),
              "Stable side window is not open to both sides");
    for (const double x : {-2.02, 2.83})
        check(world.visible_at(stable_at(x,4.55,4.5), stable_at(x,4.55,5.6)),
              "Stable upper window is not open to both sides");
    const auto &forge_site = worksites[forge];
    const auto forge_origin = forge_site.center.native(space);
    const auto forge_yaw = worksite_heading(space, forge_site);
    const auto forge_at = [&](double x, double y, double z) {
        return space.offset(forge_origin, x * forge_x, y, z * forge_z, forge_yaw);
    };
    for (const double x : {-3.62, 3.62})
        check(world.visible_at(forge_at(x,1.83,5.9), forge_at(x,1.83,7.15)),
              "Forge front window is not open to both sides");
    const auto &mill_site = worksites[mill];
    const auto mill_origin = mill_site.center.native(space);
    const auto mill_yaw = worksite_heading(space, mill_site);
    const auto mill_at = [&](double x, double y, double z) {
        return space.offset(mill_origin, x, y, z, mill_yaw);
    };
    check(world.visible_at(mill_at(0, 2.65, -6.0), mill_at(0, 2.65, -7.55)),
          "Mill rear arch is blocked by the retained wall");
    const auto body = world.spawn("core:archer", 0, field.starts[0].muster);
    const auto mill_start = mill_at(0, .095 + mill_floor_pitch * -5., -5.);
    const auto mill_goal = field.terrain.surface(mill_at(0, 0, -8.8));
    check(body && world.possess(body) && world.teleport(body, mill_start),
          "Could not stage the mill rear doorway traversal");
    for (Tick tick = 0; tick < seconds(8); ++tick) {
        const auto *actor = world.inspect(body);
        if (space.dist(space.ground(actor->position), space.ground(mill_goal)) < .9 && !actor->airborne)
            break;
        const auto facing = field.heading(space.ground(actor->position), space.ground(mill_goal));
        world.player_intent({.east=std::sin(facing), .north=std::cos(facing), .facing_yaw=facing, .facing=true});
        world.step();
    }
    check(space.dist(space.ground(world.inspect(body)->position), space.ground(mill_goal)) < .9,
          "Mill rear arch does not admit native walking");
    for (const auto [id, count] : {std::pair{"coppermere:farmhouse", 6},
                                   std::pair{"coppermere:stable", 4},
                                   std::pair{"coppermere:forge", 4}}) {
        const auto &lights = catalog.visuals.at(id).lights;
        check(std::count_if(lights.begin(), lights.end(), [](const auto &light) {
                  return light.daylight_normal.has_value();
              }) == count, "A worksite lost its window daylight openings");
    }
    const auto point = space.from_fermi(0, 0, 0);
    constexpr std::array<float, 3> toward_sun{-1.f, 0.f, 0.f}, shaded{1.f, 0.f, 0.f};
    const auto clear = window_daylight(space, point, 0, toward_sun, true, Weather::Clear);
    check(clear > window_daylight(space, point, 0, shaded, true, Weather::Clear) &&
              window_daylight(space, point, 0, toward_sun, true, Weather::Rain) < clear &&
              window_daylight(space, point, 0, toward_sun, false, Weather::Clear) == 0.,
          "Window daylight ignored orientation, weather, or the daylight sky");
}

void geography(const Battlefield &field) {
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    check(!space.spherical() && space.radius() == curvature_radius, "Battlefield has the wrong metric");
    const auto component = terrain.component(terrain.homes()[0]);
    const auto compare = [&](std::string_view label, h3::Vec a, h3::Vec b, double reference) {
        const double distance = space.dist(a, b);
        std::cout << label << "  reference " << reference << " m, ambient " << distance << " m\n";
        check(std::abs(distance / reference - 1) < .045, "A surveyed distance drifted more than 4.5 percent");
    };
    constexpr std::array gate_to_home_flag{135.95, 179.59}, gate_to_muster{32.29, 31.0},
        gate_to_camp_yard{65.02, 57.63};
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &start = field.starts[team];
        const auto mapped = terrain.overview_coordinates(start.yard);
        check(std::abs(mapped[0]) < 1 &&
                  space.dist(start.yard, terrain.overview_point(mapped[0], mapped[1])) < .01,
              "Atlas clipped a camp graveyard");
        compare("Gate to first flag", start.gate, field.objectives[camps[team].first_site].flag,
                gate_to_home_flag[team]);
        compare("Gate to muster", start.gate, start.muster, gate_to_muster[team]);
        compare("Gate to camp graveyard", start.gate, start.yard, gate_to_camp_yard[team]);
    }
    compare("Between starting gates", field.starts[0].gate, field.starts[1].gate, 743.07);
    constexpr std::array flag_to_yard{46.63, 86.91, 85.73, 96.33, 82.65},
        flag_to_pickup{22.27, 36.71, 31.13, 54.64, 30.86};
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &site = field.objectives[i];
        check(field_area(districts[i].flag.east, districts[i].flag.north) == districts[i].name,
              "The legacy area transition missed its flag");
        for (const auto at : {site.flag, site.yard, site.pickup}) {
            check(space.valid(at) && terrain.legal(at), "A surveyed objective has no legal footing");
            const int nearest = terrain.nearest(at);
            check(terrain.component(nearest) == component &&
                      terrain.segment_legal(at, terrain.nodes()[nearest].point),
                  "A surveyed objective is disconnected from the field");
        }
        check(std::abs(space.height(site.flag) - districts[i].flag.height) < .4,
              "Flag terrace missed surveyed height");
        const auto mapped = terrain.overview_coordinates(site.yard);
        check(space.dist(site.yard, terrain.overview_point(mapped[0], mapped[1])) < .01,
              "Atlas lost a graveyard");
        compare(std::string(districts[i].name) + " to graveyard", site.flag, site.yard, flag_to_yard[i]);
        compare(std::string(districts[i].name) + " to pickup", site.flag, site.pickup, flag_to_pickup[i]);
    }
    for (std::size_t team = 0; team < team_count; ++team)
        check(field_area(camps[team].gate.east, camps[team].gate.north) == camp_halls[team].name,
              "The legacy area transition missed its starting gate");
    check(field_area(-22., 130.) == title, "A named district swallowed the neutral road");
    check(space.height(field.objectives[mine].flag) < terrain.water_level() &&
              !terrain.sample(field.objectives[mine].flag).water,
          "Dry mine cut was flooded by the central lake");
    check(terrain.sample(field.surface(-116, 12)).water, "Central lake lost its water");
    // Reference straight-line metres, including the surveyed height differences.
    constexpr std::array expected{223.5, 444.4, 294.5, 326.1, 222.1, 153.6, 246.4, 262.5, 316.5, 398.5};
    std::size_t pair = 0;
    for (std::size_t i = 0; i < site_count; ++i)
        for (std::size_t j = i + 1; j < site_count; ++j) {
            const auto a = field.objectives[i].flag, b = field.objectives[j].flag;
            const double d = space.dist(a, b);
            const auto route = terrain.path(terrain.nearest(a), terrain.nearest(b));
            const double walk = terrain.route_length(route);
            const double error = std::abs(d / expected[pair] - 1);
            std::cout << districts[i].name << " -> " << districts[j].name << "  reference "
                      << expected[pair++] << " m, ambient " << d << " m, ground route " << walk << " m\n";
            check(error < .045, "Flag-to-flag distance drifted more than 4.5 percent");
            check(route.empty() || walk > d - 10, "Terrain route is shorter than the ambient bound");
            if ((i == stable && j == mine) || (i == farm && j == mill))
                check(!route.empty() && walk < d * 1.4, "An approach has reverted to a long detour");
        }
}

void terrain_regressions(const Catalog &catalog, const Battlefield &field) {
    // Original client fan samples in the southern/eastern playable rim and
    // two outer cascade collars. The old added ridge/coarse grade missed
    // these by 6.75, 23.08, 65.90 and 57.69 m respectively.
    for (const auto probe : std::array{
             std::array{252., 66., 56.2384849, 3.5},
             std::array{-5., -240., 43.3600154, 3.5},
             std::array{-457.2233905, 148.7280434, 194.1527845, 6.0},
             std::array{421.9575047, -84.9318092, 134.6986023, 6.0}}) {
        const auto at = field.surface(probe[0], probe[1]);
        check(std::abs(field.terrain.space().height(at) - probe[2]) < probe[3],
              "An outer terrain/cascade collar diverged from its original ADT fan height");
    }
    {
        // These adjacent source cells share a flat 174.780 m shore, but the
        // dry-ring cell refers to a lower pool than its wet neighbour. Their
        // water levels must not introduce a discontinuity into the same bed.
        constexpr double step = 25. / 6., origin = 512. * step * 8.;
        const auto left = source_to_survey(origin - 3904.5 * step, origin - (3977. - .0001) * step);
        const auto right = source_to_survey(origin - 3904.5 * step, origin - (3977. + .0001) * step);
        const auto dry = survey_water(left[0], left[1]), wet = survey_water(right[0], right[1]);
        check(dry && wet && dry->body == 0 && wet->body == 18 && wet->level > dry->level + 10.,
              "Shore seam fixture no longer straddles the two surveyed pool levels");
        check(std::abs(dry->bed - 174.780) < .000001 && std::abs(dry->bed - wet->bed) < .000001,
              "Shared shore cells disagree on their surveyed bed");
        const double dry_height = water_bed(left[0], left[1], 100.);
        const double wet_height = water_bed(right[0], right[1], 100.);
        check(std::abs(dry_height - dry->bed) < .000001 && std::abs(dry_height - wet_height) < .000001,
              "Different nearby pool levels introduced a discontinuous shore bed");
    }
    const auto &terrain = field.terrain;
    const auto sample = [&](double east, double north) {
        return terrain.sample(field.surface(east, north));
    };
    const auto lake = sample(100.5, 20.);
    const auto crest = sample(100.5, 64.);
    const auto mine_face = sample(100.5, 73.);
    check(lake.water && crest.height > terrain.water_level() + 1.5 && !crest.water && !mine_face.water,
          "The lake crossed the dry crest onto the Gold Mine face");
    check(!sample(143.9, -10.7).water,
          "Lake water crossed the southern end of the Gold Mine crest");
    for (const auto &body : water_bodies()) {
        const auto at = field.surface(body.deep_probe[0], body.deep_probe[1]);
        const double level = terrain.water_level_at(at), depth = level - terrain.space().height(at);
        std::cout << body.name << " level " << level << " depth " << depth << " m\n";
        check(std::abs(level - body.level) < .0001, "A surveyed water surface has the wrong elevation");
        if (body.exposed)
            check(terrain.sample(at).water && std::abs(depth - body.maximum_depth) < .025,
                  std::string("Surveyed water depth drifted at ") + body.name);
        else
            check(!terrain.sample(at).water, "A wholly buried liquid remnant became a pond");
    }
    check(water_bodies().size() == 19 && terrain.recipe().layout->liquid_triangles.size() > 10000,
          "Surveyed freshwater components or exposed triangles are missing");
    World water_world(catalog, terrain, false, 1, std::span(field.props), false);
    water_world.ai = water_world.combat = false;
    for (const auto &body : water_bodies()) {
        const auto point = field.surface(body.deep_probe[0], body.deep_probe[1]);
        if (!body.exposed || !terrain.within_boundary(point))
            continue;
        const auto column = water_world.water_column(point);
        check(column.present && std::abs(column.surface - body.level) < .0001 &&
                  std::abs(column.surface - column.bed - body.maximum_depth) < .025,
              "Swimming received a different water column from the surveyed terrain");
    }
    unsigned submerged_bridge_samples = 0;
    for (const auto &bridge : crossings) {
        const auto center = bridge.center.native(terrain.space());
        for (double across : {-6.2, -3., 0., 3., 6.2})
            for (double along = -bridge.half_span() - 3.; along <= bridge.half_span() + 3.; along += 1.) {
                const auto point = terrain.space().offset(center, across, 0, along, bridge.yaw);
                const auto coordinates = terrain.space().fermi_ground(terrain.space().ground(point));
                const auto measured = survey_water(-coordinates[0], coordinates[1]);
                if (measured && measured->body && measured->bed < measured->level) {
                    ++submerged_bridge_samples;
                    check(std::abs(terrain.height(point) - measured->bed) < 1e-7,
                          "A bridge landing compressed the measured submerged bed");
                }
            }
    }
    check(submerged_bridge_samples > 20, "Bridge depth regression did not cover the surveyed channels");
    for (const auto probe : {Location{214.4921483252, 4.7000139629, -22.0225600000},
                             Location{295.3248400000, -172.5426400000, 42.0091000000}}) {
        const auto at = field.surface(probe.east, probe.north);
        check(std::abs(terrain.space().height(at) - probe.height) < .03,
              "A measured playable source bank drifted back to the coarse grade");
    }

    const auto upper = sample(-224., -62.);
    const auto slope = sample(-224., -42.);
    const auto lower = sample(-224., -26.);
    const auto road = sample(-192.7, -47.);
    check(slope.height > 45. && upper.height > slope.height && slope.height > lower.height,
          "The Lumber Mill hillside still drops into the off-road hollow");
    check(road.road && road.walkable && std::abs(road.height - 40.5) < 1.,
          "The Lumber Mill descent lost its surveyed road through the cleft");

    const auto &space = terrain.space();
    const auto bridge = stable_crossing.center.native(space);
    const auto frame = space.frame(bridge, stable_crossing.yaw);
    for (const auto landing : {Location{-202.7, 110.1, 0.}, Location{-196.9, 74.1, 0.}}) {
        const auto point = field.surface(landing);
        const double cross_track = std::abs(space.dot(space.log(bridge, point), frame.east));
        const auto ground = terrain.sample(point);
        check(cross_track < .75 && ground.road && ground.walkable && !ground.water,
              "The Stables–Lumber Mill bridge is skewed from a dry trail landing");
    }
}

void autonomous_island_bridges(const Catalog &catalog, const Battlefield &field) {
    World world(catalog, field.terrain, false, 1, std::span(field.props), false);
    // This standalone fixture has no match objectives for a scripted bot.
    // Exercise the native tactical order and the shared physical route service.
    world.set_actor_control_source({});
    world.combat = false;
    const auto &space = field.terrain.space();
    const auto actor = world.spawn("core:archer", 0, field.objectives[stable].flag);
    check(bool(actor), "Could not stage autonomous bridge routing");
    constexpr std::array trips{std::array<std::size_t, 3>{stable, forge, 0},
                              std::array<std::size_t, 3>{forge, stable, 0},
                              std::array<std::size_t, 3>{farm, forge, 1},
                              std::array<std::size_t, 3>{forge, farm, 1}};
    for (const auto &trip : trips) {
        const auto goal = field.objectives[trip[1]].flag;
        const auto &bridge = crossings[trip[2]];
        const auto center = bridge.center.native(space);
        check(world.teleport(actor, field.objectives[trip[0]].flag) &&
                  world.set_battleground_order(actor, {goal, 0, 0, false, TacticalOrder::Combat::Native, {}}, {}),
              "Could not assign the autonomous cross-water objective");
        bool used_deck = false, arrived = false;
        double closest_bridge = 1e9;
        for (Tick tick = 0; tick < seconds(150); ++tick) {
            world.step();
            const auto *body = world.inspect(actor);
            check(body && body->values.alive(), "Autonomous bridge route lost its actor");
            closest_bridge = std::min(closest_bridge, space.dist(space.ground(body->position), space.ground(center)));
            const auto local = space.log(center, body->position);
            const auto frame = space.frame(center, bridge.yaw);
            used_deck |= std::abs(space.dot(local, frame.east)) < bridge.half_width() &&
                         std::abs(space.dot(local, frame.north)) < 5. &&
                         space.height(body->position) > bridge.center.height + bridge.scale;
            if (space.dist(body->position, goal) < 3. && !body->airborne) {
                arrived = true;
                break;
            }
        }
        if (!arrived || !used_deck) {
            const auto *body = world.inspect(actor);
            const auto p = space.fermi(body->position), goal_at = space.fermi(body->move_goal);
            std::cerr << "Bridge route actor: failed=" << body->path_failed
                      << " waiting=" << body->awaiting_route << " route=" << body->route.size()
                      << " waypoint=" << body->waypoint << " goal=" << -goal_at[0] << ',' << goal_at[1]
                      << " arrived=" << arrived << " used_deck=" << used_deck
                      << " goal_error=" << space.dist(body->position, goal) << " closest_bridge=" << closest_bridge << '\n';
            for (const auto &failure : world.path_failure_details())
                std::cerr << "Route failure: " << failure.reason << " reached=" << failure.search.reached_nodes
                          << '/' << failure.search.graph_nodes << '\n';
            throw std::runtime_error(std::string("Autonomous objective route missed ") + bridge.name +
                                     " at " + std::to_string(-p[0]) + "," + std::to_string(p[1]));
        }
    }
}

void player_descents(const Catalog &catalog, const Battlefield &field) {
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    World world(catalog, terrain, false, 1, std::span(field.props), false);
    world.ai = world.combat = false;
    const auto trailhead = field.surface(mine_descent.front());
    const auto body = world.spawn("core:archer", 0, trailhead);
    check(body && world.possess(body) && world.teleport(body, trailhead), "Mine descent trailhead is blocked");
    const double health = world.inspect(body)->values.health();
    const auto walk_to = [&](h3::Vec goal, bool sprint, double tolerance) {
        for (Tick tick = 0; tick < seconds(14); ++tick) {
            const auto *actor = world.inspect(body);
            check(actor && actor->values.health() >= health - 1e-7, "An ordinary descent injured the archer");
            if (space.dist(space.ground(actor->position), space.ground(goal)) <= tolerance && !actor->airborne)
                return;
            const auto yaw = field.heading(space.ground(actor->position), space.ground(goal));
            world.player_intent({.east = std::sin(yaw), .north = std::cos(yaw), .facing_yaw = yaw,
                                 .facing = true, .sprint = sprint});
            world.step();
        }
        const auto at = space.fermi(world.inspect(body)->position), to = space.fermi(goal);
        throw std::runtime_error("Descent stopped at " + std::to_string(-at[0]) + "," + std::to_string(at[1]) +
                                 " toward " + std::to_string(-to[0]) + "," + std::to_string(to[1]));
    };
    for (std::size_t i = 1; i < mine_descent.size(); ++i)
        walk_to(field.surface(mine_descent[i]), true, 1.);
    walk_to(field.objectives[mine].flag, false, 1.);
    check(health == world.inspect(body)->values.health(), "Mine descent should end at full health");
    check(world.teleport(body, field.surface(-46., -24.)), "Could not stand on the Blacksmith hill");
    walk_to(field.surface(-67., -56.), true, 1.);
    check(space.height(world.inspect(body)->position) < 2., "Player did not reach the bottom of the Blacksmith hill");

    const auto mill_slope = field.surface(-80.97818, -163.49949);
    check(!terrain.legal(mill_slope) && terrain.ground_contact(mill_slope),
          "The reported hillside distinguishes physical support from route admission");
    check(world.relocate_actor(body, space.lift(space.ground(mill_slope), space.height(mill_slope) + 1.8)),
          "Could not stage the reported steep slope landing");
    // Native fixed ticks emulate a short drop onto the reported grade.
    for (int tick = 0; tick < 40; ++tick)
        world.step();
    const auto *actor = world.inspect(body);
    check(actor && !actor->airborne && actor->values.health() == health,
          "A short drop onto the reported hillside should settle safely");
    for (const auto point : {Location{-380., 161., 0.}, Location{-24., 265., 0.},
                             Location{310., 75., 0.}, Location{185., -255., 0.}}) {
        const auto at = field.surface(point);
        check(!terrain.within_boundary(at) && !terrain.legal(at) &&
                  !terrain.body_clear(space.lift(space.ground(at), space.height(at) + 12), 1.9),
              "An exterior sector accepts ground or airborne player movement");
    }
}

void native_match(const Catalog &catalog, const Battlefield &field, bool native_orders_only = false) {
    Match match(catalog, field);
    auto &world = match.world();
    if (native_orders_only)
        world.set_actor_control_source({}); // Isolate geometry and native orders; the default suite still tests scripted control.
    const auto &space = field.terrain.space();
    check(world.factions()[0].alive == 15 && world.factions()[1].alive == 15, "Bad opening rosters");
    check(world.factions()[mounts_faction].alive == field.mounts.size() && world.relation(0, mounts_faction) == 0 &&
              world.relation(1, mounts_faction) == 0, "Stable horses are not live neutral actors");
    std::vector<std::pair<Handle, h3::Vec>> mounts;
    std::array<std::array<unsigned, roles.size()>, team_count> roster_counts{};
    const auto count_near_gates = [&] {
        std::array<unsigned, team_count> count{};
        for (auto body : world.actors()) {
            const auto &actor = *world.inspect(body);
            if (actor.faction >= static_cast<int>(team_count))
                continue;
            const auto &start = field.starts[actor.faction];
            if (start.progress(field.terrain, actor.position) > -9.)
                ++count[actor.faction];
        }
        return count;
    };
    for (auto body : world.actors()) {
        const auto &actor = *world.inspect(body);
        if (actor.faction == mounts_faction) {
            check(actor.base == mount_unit && !world.use_primary(body), "A stable horse has an attack");
            mounts.emplace_back(body, actor.position);
            continue;
        }
        const auto role = std::find(roles.begin(), roles.end(), actor.base);
        check(role != roles.end(), "Unexpected class in the opening roster");
        ++roster_counts[actor.faction][role - roles.begin()];
    }
    constexpr std::array<unsigned, roles.size()> expected{3, 2, 3, 3, 2, 2};
    check(roster_counts[0] == expected && roster_counts[1] == expected, "Opening roles differ between sides");
    check(match.join(0, 0), "Player could not join");
    check(match.countdown() == 10., "Gate countdown must begin at ten seconds");
    check(count_near_gates() == std::array<unsigned, team_count>{0, 0}, "Roster did not start inside the camps");
    for (const auto &start : field.starts)
        check(world.objects()[start.barrier].enabled && !world.position_clear(start.gate, .55),
              "Preparation gate is not solid");
    step(match, preparation_time - 1);
    check(match.phase() == Phase::Preparation && !match.interact(), "Preparation ended early");
    const auto mustered = count_near_gates();
    check(mustered[0] >= 12 && mustered[1] >= 13,
          "AI did not gather at both closed gates: " + std::to_string(mustered[0]) + "/" + std::to_string(mustered[1]));
    check(std::any_of(mounts.begin(), mounts.end(), [&](const auto &entry) {
              return space.dist(entry.second, world.inspect(entry.first)->position) > .9;
          }), "Stable horses did not move on their own feet");
    step(match, 1);
    check(match.phase() == Phase::Battle, "Gates failed to open");
    world.ai = world.combat = false;
    for (const auto &start : field.starts) {
        check(!world.objects()[start.barrier].enabled && world.position_clear(start.gate, .55),
              "Gate kept blocking after opening");
        for (const auto leaf : start.open_leaves)
            check(world.objects()[leaf].enabled, "An open gate leaf is missing");
    }
    for (std::size_t i = 0; i < field.objectives.size(); ++i) {
        const auto &district = field.objectives[i];
        for (const auto point : {district.flag, district.yard, district.pickup})
            check(world.position_clear(point, .55), std::string("Scenery blocks ") + districts[i].name);
    }

    const auto worksite_object = [&](const Worksite &site) {
        const auto found = std::find_if(world.objects().begin(), world.objects().end(),
                                        [&](const auto &object) { return object.base == site.visual; });
        check(found != world.objects().end() && found->scale == 1.,
              std::string(site.name) + " is missing at its authored scale");
        return found;
    };
    for (const auto &outbuilding : farm_outbuildings)
        worksite_object(outbuilding);

    auto player = world.possessed();
    for (const auto &worksite : worksites) {
        const auto found = worksite_object(worksite);
        const auto start =
            field.terrain.surface(space.offset(found->position, 0, 0, worksite.front + 3, found->yaw));
        const auto goal = found->position;
        const auto support = world.walking_surface(start, start, .55);
        check(support && world.teleport(player, *support),
              std::string(worksite.name) + " has no entrance approach");
        const auto heading = field.heading(*support, goal);
        match.player_intent({.east = std::sin(heading), .north = std::cos(heading)});
        for (Tick tick = 0; tick < seconds(5); ++tick) {
            if (space.dist(space.ground(world.inspect(player)->position), space.ground(goal)) < 1.)
                break;
            step(match, 1);
        }
        match.player_intent({});
        const auto *actor = world.inspect(player);
        check(actor && !actor->airborne && space.dist(space.ground(actor->position), space.ground(goal)) < 1.,
              std::string("Could not walk into ") + worksite.name);
    }
    const auto &site = field.objectives[forge];
    check(world.teleport(player, site.flag) && match.interact(), "Native flag interaction was not admitted");
    step(match, 30);
    match.player_intent({.north = 1.});
    check(!match.channel_site(), "Movement did not interrupt the capture");
    match.player_intent({});
    check(match.interact(), "Player could not retry a cancelled channel");
    step(match, 30);
    world.damage_actor(player, 5, 1);
    step(match, 1);
    check(!match.channel_site() && match.rules().sites()[forge].attacker == -1,
          "Damage did not interrupt the channel");
    step(match, 8);
    check(match.interact(), "Player could not restart an interrupted flag channel");
    step(match, channel_time - 1);
    check(match.rules().sites()[forge].attacker == -1, "Player channel completed early");
    step(match, 1);
    check(match.rules().sites()[forge].attacker == 0 && match.player_tally()->assaults == 1,
          "Player channel did not finish at eight seconds");
    check(match.notices().back().message == "You have claimed the Blacksmith." &&
              match.notices().back().cue == Cue::Objective, "A claim does not identify its player");
    check(!world.objects()[site.banner].enabled && !world.objects()[site.contested].enabled &&
              !world.objects()[site.beacon].enabled,
          "Banner did not wait for its visual swap");
    step(match, banner_delay);
    check(world.objects()[site.contested].enabled && world.objects()[site.contested].faction == 0 &&
              world.objects()[site.beacon].enabled && world.objects()[site.beacon].faction == 0,
          "Contested banner is not visible in the correct color");
    step(match, claim_time - banner_delay);
    check(match.rules().sites()[forge].secured() == 0 &&
              space.dist(site.yard, match.resurrection_site(0, site.flag)) < .01,
          "Captured graveyard did not become active");
    check(match.notices().back().message == "Blue Watch has taken the Blacksmith." &&
              match.notices().back().cue == Cue::Capture, "A completed capture should announce the team");
    const auto actor_for = [&](int team) {
        for (const auto body : world.actors())
            if (body != player && world.inspect(body)->faction == team)
                return body;
        throw std::runtime_error("A team has no field soldier");
    };
    const auto enemy = actor_for(1);
    step(match, banner_delay);
    check(world.teleport(enemy, field.terrain.surface(space.offset(site.flag, 2.2, 0, 0))) &&
              match.request_channel(enemy, forge),
          "Enemy could not assault the captured flag");
    step(match, channel_time);
    check(match.rules().sites()[forge].secured() < 0 &&
              space.dist(field.starts[0].yard, match.resurrection_site(0, site.flag)) < .01,
          "Assaulted graveyard remained available");
    check(match.notices().back().message == world.chat_speaker(*world.inspect(enemy)) + " has assaulted the Blacksmith." &&
              match.notices().back().cue == Cue::Objective, "An assault should name its actor");
    const auto defender = actor_for(0);
    step(match, banner_delay);
    check(world.objects()[site.beacon].enabled && world.objects()[site.beacon].faction == 1,
          "Banner beacon did not switch to the challenger");
    check(world.teleport(defender, field.terrain.surface(space.offset(site.flag, -2.2, 0, 0))) &&
              match.request_channel(defender, forge),
          "Former owner could not defend");
    step(match, channel_time);
    check(match.rules().sites()[forge].secured() == 0, "Defense did not restore the graveyard");
    check(match.notices().back().message == world.chat_speaker(*world.inspect(defender)) + " has defended the Blacksmith." &&
              match.notices().back().cue == Cue::Defense, "A defense should name its actor and use its own cue");
    check(world.kill(player), "Could not stage a casualty");
    step(match, 1);
    check(!world.possessed() && match.waiting_at() && match.respawn_remaining() > 0,
          "Casualty missed the wave queue");
    const auto wait = static_cast<Tick>(std::lround(match.respawn_remaining() / limits::step));
    step(match, wait - 1);
    check(!world.possessed(), "Player resurrected too early");
    step(match, 1);
    player = world.possessed();
    check(player && space.dist(world.inspect(player)->position, site.yard) < 6 &&
              world.inspect(player)->values.health() ==
                  world.inspect(player)->values.effective(Value::MaxHealth),
          "Wave did not restore the player at the graveyard");
    check(match.supplies()[forge].type == Pickup::Renewal && world.teleport(player, site.pickup),
          "Renewal has no native footing");
    check(world.damage_actor(player, 40), "Could not wound the pickup witness");
    step(match, 8);
    const auto cancelled = match.remaining_buffs();
    check(cancelled[static_cast<std::size_t>(Pickup::Renewal)] == 0, "Damage did not break Renewal");
    check(!match.supplies()[forge].available && match.player_tally()->pickups == 1,
          "Pickup was not consumed on contact");
    const auto return_at = match.supplies()[forge].ready_at;

    check(match.supplies()[stable].type == Pickup::Fury &&
              world.teleport(player, field.objectives[stable].pickup),
          "Fury has no native footing");
    step(match, 1);
    check(std::abs(world.inspect(player)->values.effective(Value::DamageMultiplier) - 1.3) < .01 &&
              std::abs(world.inspect(player)->values.effective(Value::DamageTakenMultiplier) - 1.1) < .01,
          "Fury did not apply its native damage modifiers");
    check(match.supplies()[farm].type == Pickup::Swiftness &&
              world.teleport(player, field.objectives[farm].pickup),
          "Swiftness has no native footing");
    step(match, 1);
    check(std::abs(world.inspect(player)->values.effective(Value::MoveSpeed) - 14 * .9144) < .01,
          "Swiftness did not double movement speed");
    check(match.supplies()[mill].type == Pickup::Renewal &&
              world.teleport(player, field.objectives[mill].pickup),
          "Second Renewal supply has no footing");
    const double before = world.inspect(player)->values.health();
    step(match, 1 + seconds(2));
    check(world.inspect(player)->values.health() >=
              before + world.inspect(player)->values.effective(Value::MaxHealth) * .19,
          "Renewal did not restore health in native ticks");
    check(world.teleport(player, site.yard), "Could not leave the pickup");
    step(match, return_at - match.now());
    check(match.supplies()[forge].available, "Pickup did not regenerate");

    check(world.teleport(player, field.surface(-125.274641, 15.470582)), "Could not enter the surveyed shallows");
    step(match, 1);
    check(world.inspect(player)->water.mode == water::Mode::Wade &&
              world.inspect(player)->movement_speed() < world.inspect(player)->values.effective(Value::MoveSpeed),
          "Water did not slow native movement");
    check(world.teleport(player, field.objectives[mine].flag), "Could not enter the mine");
    step(match, 1);
    check(std::abs(world.inspect(player)->values.effective(Value::MoveSpeed) - 7 * .9144) < .01,
          "Dry mine applied the water slowdown");

    const auto cross_bridge = [&](const Crossing &bridge, double direction, double lane = 0.) {
        const auto center = bridge.center.native(space);
        const double entry = direction * (bridge.half_span() + 2);
        const auto start_at = space.offset(center, lane * bridge.scale, 0, -entry, bridge.yaw);
        const auto goal_at = space.offset(center, lane * bridge.scale, 0, entry, bridge.yaw);
        const auto start = lane == 0. ? field.terrain.surface(start_at) : start_at;
        const auto goal = lane == 0. ? field.terrain.surface(goal_at) : goal_at;
        check(field.terrain.sample(center).water, std::string(bridge.name) + " does not cross water");
        const auto support = world.walking_surface(start, start, .55);
        check(support && world.teleport(player, *support), std::string(bridge.name) + " has no approach");
        bool used_deck = false;
        for (Tick tick = 0; tick < seconds(8); ++tick) {
            const auto yaw = field.heading(world.inspect(player)->position, goal);
            match.player_intent({.east = std::sin(yaw), .north = std::cos(yaw)});
            step(match, 1);
            const auto at = world.inspect(player)->position;
            const auto local = space.log(center, at);
            const auto axes = space.frame(center, bridge.yaw);
            used_deck |= std::abs(space.dot(local, axes.east)) < bridge.half_width() &&
                         std::abs(space.dot(local, axes.north)) < 3. &&
                         space.height(at) > bridge.center.height + bridge.scale;
            if (used_deck && !world.inspect(player)->airborne && space.dist(at, goal) < 2.)
                break;
        }
        match.player_intent({});
        const auto *actor = world.inspect(player);
        if (actor && (actor->airborne || !used_deck || space.dist(actor->position, goal) >= 2.)) {
            const auto at = space.fermi(actor->position), to = space.fermi(goal);
            std::cerr << bridge.name << " direction=" << direction << " actor=" << -at[0] << ',' << at[1]
                      << ',' << at[2] << " goal=" << -to[0] << ',' << to[1] << ',' << to[2]
                      << " used_deck=" << used_deck << " airborne=" << actor->airborne
                      << " mode=" << int(actor->water.mode) << " error=" << space.dist(actor->position, goal) << '\n';
        }
        check(actor && !actor->airborne && used_deck && space.dist(actor->position, goal) < 2.,
              std::string("Player did not walk ") + bridge.name);
    };
    for (const auto &bridge : crossings) {
        cross_bridge(bridge, 1.);
        cross_bridge(bridge, -1.);
        cross_bridge(bridge, 1., -5.3);
        cross_bridge(bridge, -1., 5.3);
    }

    // Run the whole west road under player movement. The bridge test alone
    // cannot catch an obstructed paddock turnout, cleft or crest bend.
    const auto west_bridge = stable_crossing.center.native(space);
    const auto landing = [&](double direction) {
        return field.terrain.surface(space.offset(west_bridge, 0, 0,
                                                  direction * (stable_crossing.half_span() + 2.),
                                                  stable_crossing.yaw));
    };
    const std::array west_road{
        field.objectives[stable].flag, field.surface(-196.4, 128.3), field.surface(-207.2, 127.8),
        field.surface(-205.1, 118.), landing(1.), landing(-1.), field.surface(-193.9, 60.7),
        field.surface(-185., 41.), field.surface(-174.2, 27.3), field.surface(-167.4, 3.3),
        field.surface(-176.6, -10.9), field.surface(-188.5, -19.4), field.surface(-193.5, -32.1),
        field.surface(-192.7, -47.), field.surface(-185.2, -65.), field.surface(-175.9, -81.8),
        field.surface(-167., -100.8), field.surface(-152., -116.4), field.objectives[mill].flag};
    check(world.teleport(player, west_road.front()), "Could not start the west road at Stables");
    const auto walk_west_road = [&](bool from_stables) {
        bool used_deck = false;
        for (std::size_t i = 1; i < west_road.size(); ++i) {
            const auto goal = west_road[from_stables ? i : west_road.size() - 1 - i];
            const auto goal_base = space.ground(goal);
            auto at = world.inspect(player)->position;
            for (Tick tick = 0; tick < seconds(9) && space.dist(space.ground(at), goal_base) > .85; ++tick) {
                const auto yaw = field.heading(at, goal);
                match.player_intent({.east = std::sin(yaw), .north = std::cos(yaw)});
                step(match, 1);
                at = world.inspect(player)->position;
                used_deck |= space.dist(space.ground(at), space.ground(west_bridge)) < 3. &&
                             space.height(at) > stable_crossing.center.height + stable_crossing.scale;
            }
            if (space.dist(space.ground(at), goal_base) > .85) {
                const auto [west, north, height] = space.fermi(at);
                throw std::runtime_error(std::string(from_stables ? "Stables to Mill" : "Mill to Stables") +
                                         " stopped before road checkpoint " + std::to_string(i) + " near " +
                                         std::to_string(-west) + ", " + std::to_string(north));
            }
        }
        match.player_intent({});
        check(used_deck, "The Stables–Lumber Mill route did not use the west bridge deck");
    };
    walk_west_road(true);
    walk_west_road(false);

    const auto portal = mine_gallery.native(space);
    const auto yaw = worksite_heading(space, worksites[mine]);
    const auto entry = field.terrain.surface(space.offset(portal, 0, 0, 8.5, yaw));
    const auto inside = space.offset(portal, 0, -2.3, -28., yaw);
    const auto walk = [&](h3::Vec goal) {
        for (Tick i = 0; i < seconds(9); ++i) {
            const auto *actor = world.inspect(player);
            if (space.dist(space.ground(actor->position), space.ground(goal)) < .52)
                break;
            const double heading = field.heading(actor->position, goal);
            match.player_intent({.east = std::sin(heading), .north = std::cos(heading)});
            match.step();
        }
        match.player_intent({});
        return world.inspect(player)->position;
    };
    check(world.teleport(player, entry), "Gallery entrance has no supported approach");
    const auto arrived = walk(inside);
    if (space.dist(arrived, inside) > 1.5 || !field.terrain.underground(arrived)) {
        const auto delta = space.log(portal, arrived);
        const auto axes = space.frame(portal, yaw);
        throw std::runtime_error("Could not descend into the mine chamber at local z=" +
                                 std::to_string(space.dot(delta, axes.north)) + ", y=" +
                                 std::to_string(space.dot(delta, axes.up)));
    }
    // The surveyed mine's entrance leads into a covered gallery. Check the
    // roof seam above its descent, across the full ordinary walking aisle.
    for (const double x : {-3., 0., 3.})
        for (double z = -8.; z >= -18.; z -= 2.)
            check(!world.visible_at(space.offset(portal, x, .6, z, yaw),
                                    space.offset(portal, x, 10., z, yaw)),
                  "Mine descent roof exposes the gallery at x=" + std::to_string(x) +
                      ", z=" + std::to_string(z));
    const auto section_point = [&](std::size_t section, double x, double z, double y = .025) {
        const auto center = mine_section_origin(space, mine_sections[section]);
        return space.offset(center, x, y, z, mine_section_heading(space, center));
    };
    const std::array mine_route{
        section_point(0, 0, -7.1), section_point(0, -6.5, -7.1), section_point(1, 4.5, -1.1),
        section_point(1, -4.0, -1.1), section_point(1, -4.0, -4.25), section_point(2, 0, 3.9),
        section_point(2, 0, -4.1), section_point(3, 0, 8.05), section_point(3, 0, -4.9),
    };
    const auto walk_inside = [&](h3::Vec goal, std::size_t index) {
        const auto at = walk(goal);
        const auto distance = space.dist(at, goal);
        const bool underground = field.terrain.underground(at);
        const bool opening = field.terrain.ground_hole(at);
        const bool airborne = world.inspect(player)->airborne;
        if (distance >= 1.5 || !underground || opening || airborne) {
            const auto [west, north, height] = space.fermi(at);
            throw std::runtime_error("Native mine floor or cover failed at waypoint " + std::to_string(index) +
                                     ", " + std::to_string(distance) + " m short, at " +
                                     std::to_string(-west) + ", " + std::to_string(north) + ", " +
                                     std::to_string(height) + ", underground=" + std::to_string(underground) +
                                     ", opening=" + std::to_string(opening) + ", airborne=" + std::to_string(airborne));
        }
    };
    for (std::size_t i = 0; i < mine_route.size(); ++i)
        walk_inside(mine_route[i], i);
    check(!world.visible_at(space.offset(mine_route.front(), 0, 1.5, 0),
                            space.offset(mine_route.back(), 0, 1.5, 0)),
          "The mine's bend should block direct sight into the rear chamber");
    // Use both newly extended side aisles of the terminal chamber. Each
    // endpoint lies beyond the old floor edge and beneath the enlarged roof.
    for (const double side : {-1., 1.}) {
        const auto aisle_start = section_point(3, side * 14., -5.);
        const auto aisle_end = section_point(3, side * 14., -14.);
        check(world.teleport(player, aisle_start), "The enlarged mine chamber has no side-aisle support");
        walk_inside(aisle_end, mine_route.size());
        walk_inside(aisle_start, mine_route.size());
        check(!world.visible_at(section_point(3, side * 14., -14., 1.7),
                                section_point(3, side * 14., -14., 11.)),
              "The enlarged mine chamber has an uncovered side aisle");
    }
    check(world.teleport(player, mine_route.back()), "Could not return to the mine's main route");
    for (std::size_t i = mine_route.size() - 1; i > 0; --i)
        walk_inside(mine_route[i - 1], i - 1);
    check(space.dist(walk(entry), entry) < 1.5, "The rear chamber did not admit an uphill exit");

    const auto forge_center = worksites[forge].center.native(space);
    const auto forge_yaw = worksite_heading(space, worksites[forge]);
    const auto forge_at = [&](double x, double y, double z) {
        return space.offset(forge_center, x * .90, y, z * 1.35, forge_yaw);
    };
    const auto rear_apron = field.terrain.surface(forge_at(-4.2, 0, -9.68));
    const auto front_apron = field.terrain.surface(forge_at(0, 0, 9.8));
    check(world.teleport(player, front_apron), "The forge front stairs have no clear approach");
    for (const auto goal : {forge_at(0, .42, 4.9), forge_at(-4.2, .42, -3.8), rear_apron,
                           forge_at(-4.2, .42, -3.8), forge_at(0, .42, 4.9), front_apron})
        check(space.dist(walk(goal), goal) < 1.05 && !world.inspect(player)->airborne,
              "A native forge doorway does not admit through-travel");
    // Exercise the additional usable width on both sides of the centered
    // opening, including its widened, supported exterior steps.
    for (const double x : {-1.45, 1.45}) {
        const auto outside = field.terrain.surface(forge_at(x, 0., 9.8));
        const auto inside = forge_at(x, .42, 4.9);
        check(world.teleport(player, outside), "Widened forge stairs have no clear approach");
        check(space.dist(walk(inside), inside) < 1.05 && !world.inspect(player)->airborne &&
                  space.dist(walk(outside), outside) < 1.05 && !world.inspect(player)->airborne,
              "Widened forge opening or stairs block an offset lane");
    }
    check(!world.position_clear(forge_at(2.8, .42, -6.48), .42),
          "The solid wall beside the forge rear doorway admits traversal");

    const auto center = worksites[mill].center.native(space);
    const auto mill_yaw = worksite_heading(space, worksites[mill]);
    const auto deck = [&](double z) {
        return space.offset(center, 0, .095 + mill_floor_pitch * z, z, mill_yaw);
    };
    const auto start = field.terrain.surface(space.offset(center, 0, 0, 9.5, mill_yaw));
    check(world.teleport(player, start), "Mill deck has no supported approach");
    const auto floor_low = walk(deck(5.));
    const auto floor_high = walk(deck(-5.));
    check(space.dist(floor_low, deck(5.)) < .65 && space.dist(floor_high, deck(-5.)) < .65 &&
              space.height(floor_high) - space.height(floor_low) > 1.25 &&
              world.acoustic_footing(floor_high).material == AcousticMaterial::Stone &&
              !world.inspect(player)->airborne,
          "Native walking did not follow the slanted mill floor");
}

void adaptive_field_combat(const Catalog &catalog, const Battlefield &field, const std::filesystem::path &assets) {
    using namespace combat_ai;
    auto profiles = load_profiles(assets / "core/combat_ai.lua");
    for (auto &profile : profiles)
        profile.count = 1;
    Learner learner(std::move(profiles), {});
    learner.mode(Mode::Learn);
    Match match(catalog, field);
    auto &world = match.world();
    world.attach_combat_ai(&learner);
    match.watch();
    step(match, preparation_time);
    const auto first = [&](int team) {
        for (const auto body : world.actors())
            if (world.inspect(body)->faction == team)
                return body;
        return Handle{};
    };
    const auto bot = first(0), hostile = first(1);
    check(bot && hostile && !learner.last_choice(bot.ref), "Coppermere preparation admitted learning");
    const auto &space = field.terrain.space();
    const auto flag = field.objectives[forge].flag;
    check(world.teleport(bot, flag), "Could not stage Coppermere claimant");
    const auto enemy_point = field.terrain.surface(space.offset(flag, 0, 0, -6.));
    check(world.teleport(hostile, enemy_point) && world.set_ai(hostile, false) &&
              world.set_tactical_order(bot, flag, 20., 0., false, TacticalOrder::Combat::Adaptive),
          "Could not stage Coppermere field combat");
    for (unsigned i = 0; i < sight_refresh_ticks + decision_ticks && !learner.last_choice(bot.ref); ++i)
        match.step();
    check(learner.last_choice(bot.ref), "Coppermere field order suppressed learning in contact");
    check(world.teleport(bot, flag) && match.request_channel(bot, forge) && !world.ai_enabled(bot) &&
              !learner.last_choice(bot.ref), "Coppermere channel kept an adaptive command");
    step(match, channel_time);
    check(match.rules().sites()[forge].attacker == 0 && world.ai_enabled(bot),
          "Coppermere channel failed to complete and return control");
}

void restricted_rosters(const Catalog &catalog, const Battlefield &field) {
    SpawnRosters rosters;
    rosters[0] = std::vector<std::string>{"core:archer"};
    rosters[1] = std::vector<std::string>{};
    Match match(catalog, field, false, rosters);
    auto &world = match.world();
    check(world.factions()[0].alive == roster_size && world.factions()[1].alive == 0 && !match.join(1, 1),
          "Coppermere opened with disallowed field soldiers");
    for (auto body : world.actors())
        if (const auto *actor = world.inspect(body); actor && actor->faction == 0)
            check(actor->base == "core:archer", "Coppermere did not fill opening slots with permitted classes");
    match.watch();
    step(match, preparation_time + wave_time);
    check(world.factions()[1].spawned == 0, "Coppermere's reinforcement wave repopulated a disabled faction");
    rosters[1] = std::vector<std::string>{"core:cleric"};
    world.set_spawn_rosters(rosters);
    step(match, wave_time);
    check(world.factions()[1].spawned == roster_size, "Coppermere did not restore the enabled team's roster");
    for (auto body : world.actors())
        if (const auto *actor = world.inspect(body); actor && actor->faction == 1)
            check(actor->base == "core:cleric", "Coppermere's reinforcement wave bypassed the class whitelist");
}

class ReliefPolicy : public combat_ai::Compute {
  public:
    bool saw_opportunity = false;

    bool submit_inference(std::span<const combat_ai::ModelBank>,
                          std::span<const combat_ai::NetworkInput> batch) override {
        output_.clear();
        for (const auto &input : batch) {
            auto &output = output_.emplace_back();
            if (input.observation[combat_ai::Rotation] && input.observation[combat_ai::TravelTime] > 0 &&
                input.observation[combat_ai::TravelTime] * 90. <=
                    input.observation[combat_ai::DestinationDeadline] * 90.) {
                output.scores[1] = 1;
                saw_opportunity = true;
            }
        }
        return true;
    }
    combat_ai::Poll read_inference(std::span<combat_ai::NetworkOutput> output) override {
        std::copy(output_.begin(), output_.end(), output.begin());
        return combat_ai::Poll::Ready;
    }
    bool submit_training(const combat_ai::Weights &, const combat_ai::Weights &,
                         std::span<const combat_ai::Sequence>) override { return false; }
    combat_ai::Poll read_training(combat_ai::Weights &) override { return combat_ai::Poll::Failed; }
    std::string_view device() const override { return "Relief fixture"; }

  private:
    std::vector<combat_ai::NetworkOutput> output_;
};

void learned_relief(const Catalog &catalog, const Battlefield &field, const std::filesystem::path &assets) {
    using namespace combat_ai;
    auto profiles = load_profiles(assets / "core/combat_ai.lua");
    for (auto &profile : profiles) {
        profile.intents = {Intent::Route, Intent::Rotate};
        profile.count = 2;
    }
    auto fixture = std::make_unique<ReliefPolicy>();
    auto *policy = fixture.get();
    Learner learner(std::move(profiles), {}, std::move(fixture));
    learner.mode(Mode::Learn);
    Match match(catalog, field);
    auto &world = match.world();
    world.attach_combat_ai(&learner);
    check(match.join(0, 0), "Could not deploy the relief fixture player");
    const auto player = world.possessed();
    std::array<std::vector<Handle>, team_count> teams;
    for (const auto body : world.actors()) {
        const auto *actor = world.inspect(body);
        if (actor->faction >= 0 && actor->faction < int(team_count) && body != player) {
            teams[actor->faction].push_back(body);
            world.set_ai(body, false);
        }
    }
    step(match, preparation_time);
    const auto flag = field.objectives[stable].flag;
    const auto reserve = teams[0][4];
    check(world.teleport(player, flag) && match.request_channel(player, stable), "Could not start the defended claim");
    step(match, channel_time + banner_delay + seconds(6));
    check(world.teleport(player, field.surface(-165., 126.)) &&
          world.teleport(reserve, field.surface(-163., 169.)) &&
          world.set_ai(reserve, true), "Could not place the nearby reserve");
    world.enable_chat_model(true);
    check(match.player_chat("inc 3 st") == ChatSendResult::Sent && match.incoming(0, stable) == 3 &&
              world.team_chat(0).size() == 1 && world.team_chat(0).back().text == "inc 3 st",
          "Adaptive relief must still get a warning while the interpreter is enabled");
    for (Tick tick = 0; tick < seconds(12) && learner.stats().rotations == 0; ++tick)
        match.step();
    check(policy->saw_opportunity && learner.stats().rotations == 1 && world.inspect(reserve)->tactical_order &&
          field.terrain.space().dist(world.inspect(reserve)->tactical_order->destination, flag) < 12.,
          "A legal learned relief request did not become a native assignment");
    check(world.teleport(reserve, flag), "Could not stage the admitted reserve arrival");
    step(match, seconds(6));
    check(learner.stats().objective_rewards > 0, "Arriving at the defended objective did not credit the request");
}

void incoming_calls(const Catalog &catalog, const Battlefield &field) {
    Match match(catalog, field);
    auto &world = match.world();
    // This fixture explicitly commands the native lookout sector and inspects
    // native relief orders. Scripted reinforcement has a separate motion test.
    world.set_actor_control_source({});
    const auto &h = field.terrain.space();
    check(match.join(0, 0), "Could not join the reconnaissance fixture");
    const auto player = world.possessed();
    std::array<std::vector<Handle>, team_count> troops;
    for (const auto body : world.actors())
        if (const auto &actor = *world.inspect(body); actor.faction < int(team_count)) {
            troops[actor.faction].push_back(body);
            world.set_ai(body, false);
        }
    step(match, preparation_time);
    const auto flag = field.objectives[stable].flag;
    check(world.teleport(player, flag) && match.request_channel(player, stable), "Could not claim Stables in fixture");
    step(match, channel_time + banner_delay);
    check(match.rules().sites()[stable].attacker == 0, "Fixture did not start claiming Stables");
    check(match.player_chat("   ") == ChatSendResult::Empty &&
              match.player_chat("bad\nline") == ChatSendResult::InvalidText,
          "Chat accepted empty or multiline text");
    check(match.player_chat("  Holding Stables  ") == ChatSendResult::Sent &&
              match.player_chat("another line") == ChatSendResult::Sent &&
              world.team_chat(1).empty() && world.team_chat(0).size() == 2 &&
              world.team_chat(0).front().text == "Holding Stables" &&
              world.team_chat(0).back().text == "another line",
          "Team chat missed trimming, quick follow-ups or faction privacy");
    check(match.player_chat("inc 1 bs") == ChatSendResult::Sent &&
              match.player_chat("inc st 99") == ChatSendResult::Sent &&
              world.team_chat(0).size() == 4 && world.team_chat(0)[2].text == "inc 1 bs" &&
              world.team_chat(0).back().text == "inc st 99" && match.incoming_calls() == 0,
          "An ineligible warning blocked chat or affected the battle");

    const auto defender = troops[0][0];
    const auto reserve = troops[0][4];
    const auto &enemies = troops[1];
    // Use a clear lane on the real map. Checking both positions of each
    // soldier keeps steep ground, fences and vegetation out of this fixture.
    std::optional<double> lane_yaw;
    const auto lane = [&](double yaw, double x, double z) {
        return field.terrain.surface(h.offset(flag, x, 0, z, yaw));
    };
    for (int direction = 0; direction < 24 && !lane_yaw; ++direction) {
        const double yaw = direction * (std::numbers::pi / 12.);
        const auto lookout = lane(yaw, 0., 6.);
        bool clear = world.position_clear(lookout, .68, defender);
        for (const double z : {37., 43.})
            for (const double x : {-2.5, 0., 2.5}) {
                const auto point = lane(yaw, x, z);
                clear &= world.position_clear(point, .69) &&
                         world.visible_at(h.offset(lookout, 0, 1.55, 0), h.offset(point, 0, 1.66, 0));
            }
        if (clear)
            lane_yaw = yaw;
    }
    check(lane_yaw.has_value(), "No unobstructed approach for the incoming group fixture");
    const auto lookout = lane(*lane_yaw, 0., 6.);
    check(world.teleport(player, field.surface(-165., 126.)) && world.teleport(defender, lookout) &&
              world.teleport(reserve, field.surface(-163., 169.)),
          "Could not stage lookout and relief");
    world.set_ai(defender, true);
    const auto visible_point = lane(*lane_yaw, 0., 37.);
    const double sight_yaw = field.heading(lookout, visible_point);
    const auto look = [&] {
        check(world.set_tactical_order(defender, lookout, 20., 17., true, TacticalOrder::Combat::Native,
                                       visible_point, true), "Could not set up the lookout direction");
    };
    look();
    step(match, seconds(1));
    check(std::abs(std::remainder(world.inspect(defender)->yaw - sight_yaw, 2 * std::numbers::pi)) < .2,
          "The lookout never turned to its sector");
    const auto stage_group = [&](double z, unsigned count) {
        for (unsigned i = 0; i < count; ++i)
            check(world.teleport(enemies[i], lane(*lane_yaw, (static_cast<int>(i) - 1) * 2.5, z)),
                  "Could not place visible incoming group");
    };
    stage_group(43., 1);
    for (int tick = 0; tick < 24; ++tick) {
        look();
        match.step();
    }
    stage_group(37., 1);
    for (int tick = 0; tick < 24; ++tick) {
        look();
        match.step();
    }
    check(match.incoming(0, stable) == 0 && !world.inspect(defender)->target,
          "One distant passerby triggered a call or aggro");
    stage_group(43., 3);
    for (int tick = 0; tick < 24; ++tick) {
        look();
        match.step();
    }
    const auto hits = world.stats().hits;
    world.set_ai(reserve, true);
    stage_group(37., 3);
    for (int tick = 0; tick < 24 && !match.incoming(0, stable); ++tick) {
        look();
        match.step();
    }
    if (match.incoming(0, stable) != 3 || world.team_chat(0).back().text != "3 inc Stables" ||
        !world.team_chat(1).empty() || match.relief_orders() < 1 || world.stats().hits != hits ||
        world.inspect(defender)->target) {
        unsigned visible = 0;
        for (unsigned i = 0; i < 3; ++i)
            visible += world.spots_actor(*world.inspect(defender), *world.inspect(enemies[i]), 225.);
        throw std::runtime_error("Early relief fixture saw " + std::to_string(visible) + ", called " +
                                 std::to_string(match.incoming(0, stable)) + ", sent " +
                                 std::to_string(match.relief_orders()));
    }
    check(world.inspect(reserve)->tactical_order &&
              h.dist(world.inspect(reserve)->tactical_order->destination, flag) < 10.,
          "The reserve did not move its assignment to the defended flag");
    const auto calls = match.incoming_calls();
    check(match.player_chat("/inc st 3") == ChatSendResult::Sent &&
              world.team_chat(0).back().text == "/inc st 3" && match.incoming_calls() == calls,
          "A duplicate call should appear in chat without starting a second warning");
    for (unsigned i = 0; i < 3; ++i)
        check(world.teleport(enemies[i], field.surface(139. - 3. * i, 117.)), "Could not leave the approach");
    step(match, seconds(26));
    check(match.incoming_calls() == calls && match.incoming(0, stable) == 0,
          "A withdrawn approach was repeated or never expired");
    check(match.player_chat("inc st 2") == ChatSendResult::Sent && match.incoming(0, stable) == 2 &&
              world.team_chat(0).back().text == "inc st 2",
          "A player's chat call could not start the same team warning");
}

void starting_approaches(const Catalog &catalog, const Battlefield &field) {
    const auto &h = field.terrain.space();
    for (std::size_t team = 0; team < team_count; ++team) {
        World world(catalog, field.terrain, false, 1, std::span(field.props), false);
        world.ai = world.combat = false;
        const auto &start = field.starts[team];
        const auto body = world.spawn(roles[0], static_cast<int>(team), start.point(field.terrain, 0., -15.));
        check(body && world.possess(body), "Could not join the camp approach probe");
        const auto walk_to = [&](h3::Vec goal, Tick max_ticks) {
            for (Tick tick = 0; tick < max_ticks; ++tick) {
                const auto at = world.inspect(body)->position;
                if (h.dist(h.ground(at), h.ground(goal)) < .65)
                    break;
                const double yaw = field.heading(at, goal);
                world.player_intent({.east = std::sin(yaw), .north = std::cos(yaw)});
                world.step();
            }
            world.player_intent({.cancelled = true});
            return world.inspect(body)->position;
        };
        const auto stopped = walk_to(start.exit_road, seconds(6));
        check(start.progress(field.terrain, stopped) < -.4 && start.progress(field.terrain, stopped) > -2.,
              "Closed gate did not stop the player at the opening");
        check(world.jump(body), "Could not attempt a jump against the closed gate");
        const auto jumped = walk_to(start.exit_road, seconds(2));
        check(start.progress(field.terrain, jumped) < -.4, "A soldier jumped through the closed gate");

        const auto &hall = camp_halls[team];
        const auto origin = camp_hall_origin(h, hall);
        const auto yaw = worksite_heading(h, hall);
        for (const double side : {-1., 1.}) {
            const auto perimeter = camp_perimeter_side(h, team, side, start.gate, start.yaw, origin, yaw);
            for (std::size_t i = 1; i < perimeter.size(); ++i) {
                const auto a = h.ground(perimeter[i - 1]), b = h.ground(perimeter[i]);
                const int samples = static_cast<int>(std::ceil(h.dist(a, b) / .5));
                for (int j = 0; j <= samples; ++j) {
                    const auto at = field.terrain.surface(h.interpolate(a, b, static_cast<double>(j) / samples));
                    check(!world.position_clear(at, .42, body),
                          std::string(hall.name) + " has a gap in the camp railing");
                }
            }
        }

        world.set_prop_enabled(world.objects()[start.barrier].handle, false);
        for (const auto leaf : start.open_leaves)
            world.set_prop_enabled(world.objects()[leaf].handle, true);
        for (const auto goal : {start.exit_road, field.surface(camps[team].bend)}) {
            const auto arrived = walk_to(goal, seconds(11));
            const auto [west, north, height] = h.fermi(arrived);
            check(!world.inspect(body)->airborne && h.dist(h.ground(arrived), h.ground(goal)) < .65,
                  "Camp " + std::to_string(team + 1) + " exit stalled at " + std::to_string(-west) + ", " +
                      std::to_string(north) + ", " + std::to_string(height));
        }
    }
}

void starting_hall_interiors(const Catalog &catalog, const Battlefield &field) {
    const auto &space = field.terrain.space();
    World world(catalog, field.terrain, false, 1, std::span(field.props), false);
    world.ai = world.combat = false;
    Handle body;
    for (std::size_t team = 0; team < camp_halls.size(); ++team) {
        const auto &hall = camp_halls[team];
        const auto origin = camp_hall_origin(space, hall);
        const auto yaw = worksite_heading(space, hall);
        const auto axes = space.frame(origin, yaw);
        const auto point = [&](double x, double y, double z) {
            return space.offset(origin, x * 1.40, y - hall_recipe_origin_lift, z * 1.18, yaw);
        };
        const auto outside = field.terrain.surface(point(0., 0., 12.7));
        const auto spawn = field.starts[team].point(field.terrain, 0., -18.);
        if (!body)
            body = world.spawn(roles[0], int(team), spawn);
        check(body && world.teleport(body, spawn) && world.possess(body),
              std::string(hall.name) + " has no walkable starting yard");
        const auto walk = [&](h3::Vec goal, const char *label, Tick duration = seconds(6)) {
            for (Tick i = 0; i < duration; ++i) {
                const auto at = world.inspect(body)->position;
                if (space.dist(space.ground(at), space.ground(goal)) < .42)
                    break;
                const double heading = field.heading(at, goal);
                world.player_intent({.east = std::sin(heading), .north = std::cos(heading)});
                world.step();
            }
            world.player_intent({.cancelled = true});
            const auto *actor = world.inspect(body);
            const auto delta = space.log(origin, actor->position);
            check(!actor->airborne && space.dist(actor->position, goal) < .58,
                  std::string(hall.name) + " could not reach " + label + " at local x=" +
                      std::to_string(space.dot(delta, axes.east)) + ", y=" +
                      std::to_string(space.dot(delta, axes.up) + hall_recipe_origin_lift) + ", z=" +
                      std::to_string(space.dot(delta, axes.north)));
        };
        const auto entry = point(0., 1.22, 3.62);
        const auto landing = point(-6.56, 1.47, -.85);
        const auto dais_approach = point(0., 1.47, -3.40);
        const auto dais = point(0., 1.98, -6.15);
        const auto store = point(-6.56, 1.22, 3.62);
        walk(outside, "stairs from the starting yard", seconds(10));
        walk(entry, "entry");
        walk(store, "tower doorway");
        walk(landing, "main room");
        walk(dais_approach, "dais approach");
        walk(dais, "dais");
        walk(dais_approach, "dais descent");
        walk(landing, "main room on the way out");
        if (team == 1) {
            // These use the final physical recipe frame, not the earlier
            // shared-hall scale factors. Cross the Company-only rear strip
            // in both directions and approach it along both side aisles.
            const auto rear = [&](double x, double z) {
                return space.offset(origin, x, 1.47 - hall_recipe_origin_lift, z, yaw);
            };
            walk(rear(-9.4, -8.8), "left rear aisle");
            walk(rear(-9.4, -10.2), "left rear extension");
            walk(rear(9.4, -10.2), "rear extension from the left", seconds(10));
            check(world.indoors(world.inspect(body)->position), "Company rear extension lost indoor cover");
            walk(rear(9.4, -8.8), "right rear aisle");
            walk(rear(9.4, -10.2), "right rear extension");
            walk(rear(-9.4, -10.2), "rear extension from the right", seconds(10));
            walk(rear(-9.4, -8.8), "left rear return");
            walk(landing, "main room from the rear");
        }
        walk(store, "tower room on the way out");
        walk(entry, "entry from the store");
        walk(outside, "exit stairs");
        // Cross each side of the surveyed-width outer doorway and its
        // continuous stairs in both directions, not just its centerline.
        for (const double side : {-1., 1.}) {
            const auto outside_lane = field.terrain.surface(point(side, 0., 12.7));
            const auto inside_lane = point(side, 1.22, 3.62);
            check(world.teleport(body, outside_lane), std::string(hall.name) + " lacks a side stair approach");
            walk(inside_lane, "side of the outer doorway", seconds(10));
            walk(outside_lane, "side of the exit stairs", seconds(10));
        }
        check(world.visible_at(point(0., 2.88, 7.30), point(0., 2.88, 2.55)) &&
                  world.visible_at(point(-6.56, 2.88, 3.62), point(-6.56, 2.88, -.80)) &&
                  !world.visible_at(point(0., 2.88, 3.62), point(0., 2.88, -.80)) &&
                  !world.position_clear(point(2.6, 1.22, 6.21), .42),
              std::string(hall.name) + " entry and walls disagree with native obstruction");
    }
}
void scenery_access(const Catalog &catalog, const Battlefield &field) {
    const auto &space = field.terrain.space();
    check(field.surveyed_scenery[0] >= 120 && field.surveyed_scenery[1] >= 1400 &&
              field.surveyed_scenery[2] >= 400,
          "The measured tree, land-plant or underwater-plant layout was mostly omitted");
    for (const auto &hall : camp_halls)
        check(catalog.visuals.at(hall.visual).lights.size() == 6,
              "A starting hall lost the six lights in its placed source attachment set");
    for (const auto &hall : camp_halls) {
        const auto origin = camp_hall_origin(space, hall);
        const auto yaw = worksite_heading(space, hall);
        for (const double side : {-1., 1.})
            for (const double z : {hall.front - .2, -hall.back + .2}) {
                const auto corner = space.ground(space.offset(origin, side * (hall.half_width - .2), 0., z, yaw));
                check(in_camp_hall(space, corner), "Expanded hall corner lost its scenery and grass clearance");
            }
    }
    for (const auto &prop : field.props)
        check(prop.scale > 0. && prop.scale <= 4., "A scenery placement exceeds the native World scale contract");
    World world(catalog, field.terrain, false, 1, std::span(field.props), false);
    world.ai = world.combat = false;
    const auto body = world.spawn("core:archer", 0, field.starts[0].muster);
    check(body && world.possess(body), "Could not stage the scenery traversal");
    for (const auto &site : field.objectives)
        check(world.teleport(body, site.yard) && world.position_clear(site.yard, .55, body),
              "Detailed graveyard obstructs a resurrection anchor");
    for (const auto &start : field.starts)
        check(world.teleport(body, start.yard) && world.position_clear(start.yard, .55, body),
              "Detailed camp graves obstruct a resurrection anchor");

    for (const auto &mouth : camp_tunnels) {
        const auto center = mouth.floor.native(space);
        const auto at = [&](double x, double y, double z) { return space.offset(center, x, y, z, mouth.yaw); };
        check(world.teleport(body, at(0, 0, 2.7)), "Rear camp tunnel has no clear apron");
        const double health = world.inspect(body)->values.health();
        const auto walk = [&](double z) {
            const auto goal = at(0, 0, z);
            for (Tick tick = 0; tick < seconds(7); ++tick) {
                const auto *actor = world.inspect(body);
                if (space.dist(actor->position, goal) < .38 && !actor->airborne)
                    return;
                const auto yaw = field.heading(actor->position, goal);
                world.player_intent({.east = std::sin(yaw), .north = std::cos(yaw), .facing_yaw = yaw, .facing = true});
                world.step();
            }
            throw std::runtime_error("Rear camp tunnel cannot be traversed in both directions");
        };
        walk(-5.8);
        check(world.indoors(world.inspect(body)->position), "Rear tunnel recess is exposed to the sky");
        walk(2.7);
        check(world.inspect(body)->values.health() == health &&
                  world.visible_at(at(0, 1.7, 2.7), at(0, 1.7, -5.8)) &&
                  !world.position_clear(at(4.1, 0, -4.5), .42, body) &&
                  !world.position_clear(at(0, 0, -7.8), .42, body),
              "Rear camp tunnel walls, view or footing disagree with the rendered recess");
    }
}

void perimeter_guard(const Catalog &catalog, const Battlefield &field) {
    const auto &terrain = field.terrain;
    const auto &space = terrain.space();
    World world(catalog, terrain, false, 1, std::span(field.props), false);
    world.ai = world.combat = false;
    const auto body = world.spawn("core:archer", 0, field.starts[0].muster);
    check(body && world.possess(body), "Could not stage perimeter movement checks");
    unsigned attempts = 0;
    for (unsigned direction = 0; direction < 32; ++direction) {
        const double angle = 2 * std::numbers::pi * direction / 32.;
        const auto base = [&](double radius) {
            return Location{radius * std::cos(angle), radius * std::sin(angle), 0.}.native(space);
        };
        double outside = 5.;
        while (outside < 650. && terrain.within_boundary(base(outside)))
            outside += 5.;
        check(outside < 650., "A perimeter bearing never leaves the map boundary");
        const auto beyond = terrain.surface(base(outside));
        check(!terrain.legal(beyond) && !terrain.body_clear(space.lift(space.ground(beyond),
                  space.height(beyond) + 12.), 1.9) && !world.teleport(body, beyond),
              "A perimeter bearing admits ground, airborne, or teleport placement outside the map");
        bool staged = false;
        for (const double inset : {5., 8., 12., 18., 25.}) {
            const auto point = terrain.surface(base(outside - inset));
            if (terrain.legal(point) && world.teleport(body, point)) {
                staged = true;
                break;
            }
        }
        if (!staged)
            continue; // A cliff or other obstacle already blocks this approach.
        ++attempts;
        world.jump(body);
        for (Tick tick = 0; tick < seconds(3); ++tick) {
            const auto *actor = world.inspect(body);
            check(actor && terrain.within_boundary(actor->position),
                  "A player crossed the perimeter during a sprint or jump");
            const double facing = field.heading(space.ground(actor->position), space.ground(beyond));
            world.player_intent({.east=std::sin(facing), .north=std::cos(facing),
                                 .facing_yaw=facing, .facing=true, .sprint=true});
            world.step();
        }
    }
    check(attempts >= 8, "Too few perimeter approaches admitted a native sprint/jump test");
    std::cout << "Perimeter: 32 bearings reject outside placement; " << attempts
              << " accessible approaches resisted sprint and jump\n";
}

void fence_alignment(const Battlefield &field) {
    const auto &space = field.terrain.space();
    std::vector<h3::Vec> field_ends;
    unsigned count = 0, joined_posts = 0;
    for (const auto &prop : field.props) {
        const bool field_fence = prop.visual.starts_with("coppermere:farm_fence");
        const bool camp_fence = prop.visual.starts_with("coppermere:camp_rail") ||
                                prop.visual.starts_with("coppermere:company_rail");
        if (!field_fence && !camp_fence) continue;
        const auto half = (field_fence ? 3.1 : camp_rail_length * .5) * prop.scale;
        for (const double side : {-1., 1.}) {
            const auto end = space.offset(prop.position, side * half,
                                          side * half * fitted_fence_grade(prop.visual), 0., prop.yaw);
            check(std::abs(space.height(end) - space.height(field.terrain.surface(end))) < .20,
                  "A fence end is detached from the local ground");
            if (field_fence && prop.name == "Weathered field fence") field_ends.push_back(end);
            ++count;
        }
    }
    for (const auto &prop : field.props) {
        if (prop.visual != "coppermere:fence_post") continue;
        if (std::any_of(field_ends.begin(), field_ends.end(), [&](h3::Vec end) {
                return space.dist(space.ground(prop.position), space.ground(end)) < .25;
            })) ++joined_posts;
    }
    check(count >= 300 && joined_posts >= 20, "Field fence ends or their posts are missing");
    std::cout << "Fences: " << count << " rail ends follow terrain; " << joined_posts << " posts join a rail\n";
}

void fence_audit(const Battlefield &field) {
    struct End { std::size_t owner; h3::Vec point; double ground_offset; };
    const auto &space = field.terrain.space();
    std::vector<End> ends;
    for (std::size_t i = 0; i < field.props.size(); ++i) {
        const auto &prop = field.props[i];
        double half = 0.;
        if (prop.visual.starts_with("coppermere:farm_fence")) half = 3.1 * prop.scale;
        else if (prop.visual.starts_with("coppermere:camp_rail") || prop.visual.starts_with("coppermere:company_rail"))
            half = camp_rail_length * .5 * prop.scale;
        else if (prop.visual != "coppermere:fence_post") continue;
        for (const double side : {-1., 1.}) {
            if (half == 0. && side > 0.) continue;
            const auto at = space.offset(prop.position, side * half,
                                         side * half * fitted_fence_grade(prop.visual), 0, prop.yaw);
            ends.push_back({i, at, space.height(at) - space.height(field.terrain.surface(at))});
        }
    }
    std::cout << "owner,visual,name,east,north,endpoint,nearest_gap,vertical_offset,nearest_offset\n";
    for (const auto &end : ends) {
        double nearest = 1e6, other_offset = 0.;
        for (const auto &other : ends) {
            if (end.owner == other.owner) continue;
            const auto distance = space.dist(space.ground(end.point), space.ground(other.point));
            if (distance < nearest) { nearest = distance; other_offset = other.ground_offset; }
        }
        const auto &prop = field.props[end.owner];
        const auto [west, north, height] = space.fermi(prop.position);
        (void)height;
        std::cout << end.owner << ',' << prop.visual << ',' << prop.name << ',' << -west << ',' << north << ','
                  << (&end - ends.data()) << ',' << nearest << ',' << end.ground_offset << ',' << other_offset << '\n';
    }
}
void mine_rim_audit(const Battlefield &field) {
    const auto &space = field.terrain.space();
    const auto origin = mine_gallery.native(space);
    const auto axes = space.frame(origin, worksite_heading(space, worksites[mine]));
    std::cout << "face,vertex,local_x,local_y,local_z\n";
    const auto &faces = field.terrain.excavation_faces();
    std::size_t found = 0;
    for (std::size_t i = 0; i < faces.size(); ++i) {
        std::array<std::array<double, 3>, 3> local{};
        bool rear_edge = true;
        for (std::size_t v = 0; v < 3; ++v) {
            const auto delta = space.log(origin, faces[i][v]);
            local[v] = {space.dot(delta, axes.east), space.dot(delta, axes.up), space.dot(delta, axes.north)};
            rear_edge &= std::abs(local[v][0]) < 7.6 && std::abs(local[v][2] + 7.6) < .6;
        }
        if (!rear_edge)
            continue;
        ++found;
        for (std::size_t v = 0; v < 3; ++v)
            std::cout << i << ',' << v << ',' << local[v][0] << ',' << local[v][1] << ',' << local[v][2] << '\n';
    }
    check(found > 0, "Mine rear excavation rim was not found by the audit");
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc == 4 && std::string_view(argv[2]) == "--fence-audit") {
            const auto assets = std::filesystem::path(argv[3]);
            const auto catalog = curved::load_catalog(assets, {}, assets / "coppermere", "coppermere:field");
            LandscapeEvaluation scope(catalog.landscape_content);
            const Battlefield field(true, catalog.landscape_content);
            fence_audit(field);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[2]) == "--terrain-audit") {
            curved::coppermere::audit::terrain(argv[3], argv[4]);
            return 0;
        }
        if (argc == 4 && std::string_view(argv[2]) == "--liquid-audit") {
            curved::coppermere::audit::liquid_faces(argv[3]);
            return 0;
        }
        if (argc == 5 && std::string_view(argv[2]) == "--grade-audit") {
            curved::coppermere::audit::grades(argv[3], argv[4]);
            return 0;
        }
        const bool native_orders_only = argc == 3 && std::string_view(argv[2]) == "--native-orders";
        const bool mine_rim_only = argc == 3 && std::string_view(argv[2]) == "--mine-rim-audit";
        const bool height_cache_only = argc == 3 && std::string_view(argv[2]) == "--height-cache-test";
        if (argc != 2 && !native_orders_only && !mine_rim_only && !height_cache_only)
            throw std::runtime_error("Pass the project directory and optionally --native-orders, --mine-rim-audit or --height-cache-test");
        const auto root = std::filesystem::path(argv[1]);
        if (height_cache_only) {
            const auto catalog = curved::load_catalog(root / "assets", {}, root / "src/modes/coppermere/content", "coppermere:field");
            height_cache_test(catalog);
            std::cout << "Coppermere height cache equivalence passed\n";
            return 0;
        }
        rule_tests();
        const auto catalog = curved::load_catalog(root / "assets", {}, root / "src/modes/coppermere/content", "coppermere:field");
        const curved::coppermere::Battlefield field;
        if (mine_rim_only) {
            mine_rim_audit(field);
            return 0;
        }
        source_fixture_sides(field);
        fence_alignment(field);
        worksite_windows(catalog, field);
        adaptive_field_combat(catalog, field, root / "assets");
        restricted_rosters(catalog, field);
        learned_relief(catalog, field, root / "assets");
        geography(field);
        terrain_regressions(catalog, field);
        autonomous_island_bridges(catalog, field);
        player_descents(catalog, field);
        starting_approaches(catalog, field);
        starting_hall_interiors(catalog, field);
        scenery_access(catalog, field);
        perimeter_guard(catalog, field);
        native_match(catalog, field, native_orders_only);
        if (native_orders_only) {
            std::cout << "Coppermere geometry and native-order match checks passed; the match did not test scripted control\n";
            return 0;
        }
        incoming_calls(catalog, field);
        std::cout << "Coppermere rules, geometry, and native interactions passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
