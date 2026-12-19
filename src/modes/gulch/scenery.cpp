#include "modes/gulch/scenery.hpp"
#include "modes/gulch/battlefield.hpp"
#include "modes/gulch/details.hpp"
#include "modes/gulch/surveyed_scenery.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace curved::gulch {

void place_remaster_scenery(Battlefield &field) {
    const auto &space = field.terrain.space();
    constexpr double pi = std::numbers::pi;
    const auto pavilion = field.surface(97., 181.);
    const auto add = [&](const char *visual, const char *name, h3::Vec p, double yaw = 0., double scale = 1.) {
        field.props.push_back({std::string("gulch:") + visual, name, p, yaw, scale});
    };
    const auto grounded = [&](h3::Vec p) { return field.terrain.surface(space.ground(p)); };
    // A native-metre clearance ring protects all lane grades and objective
    // approaches, including routes away from the flag axis in the Fermi chart.
    const auto clear = [&](h3::Vec p, double radius) {
        for (int i = -1; i < 12; ++i) {
            const auto sample = i < 0 ? p : space.offset(p, radius * std::cos(i * pi / 6.), 0.,
                                                        radius * std::sin(i * pi / 6.));
            const auto uv = space.fermi(sample);
            if (trail_at(uv[0], uv[1]) > .10)
                return false;
            if (space.dist(space.ground(sample), space.ground(pavilion)) < 10.)
                return false;
            for (const auto &pickup : field.pickups)
                if (space.dist(space.ground(sample), space.ground(pickup)) < 11.)
                    return false;
            for (int team = 0; team < team_count; ++team)
                if (space.dist(space.ground(sample), space.ground(field.flags[team])) < 45. ||
                    space.dist(space.ground(sample), space.ground(field.yards[team])) < 12.)
                    return false;
        }
        return true;
    };
    for (int team = 0; team < team_count; ++team) {
        const bool moon = team == 0;
        const auto &base = bases[team];
        add(moon ? "moon_court_art" : "ember_court_art", "Carved flag court and upper gallery",
            field.hall_point(team, hall::recipe_origin), base.yaw);
        add(moon ? "moon_portal_art" : "ember_portal_art", "Ornamented tunnel facade",
            field.tunnel_mouths[team], tunnel_cut(team).yaw);
        for (const auto across : {-16.7, 16.7}) {
            // Mount into the level rear corners of the authored hall rather
            // than into the steep, independently sampled bank behind it.
            const auto p = field.hall_point(team, across, 0., -9.7);
            add(moon ? "moon_spire" : "ember_tower", "Flanking lookout tower", p, base.yaw, .82);
        }
        const auto mouth = field.tunnel_mouths[team];
        const auto yaw = tunnel_cut(team).yaw;
        for (const auto side : {-1., 1.}) {
            const auto p = grounded(space.offset(mouth, side * 10.5, 0., 8., yaw));
            add(moon ? "moon_lamp" : "ember_post", moon ? "Curled moon lantern" : "Stockade fire post",
                p, yaw + side * .6);
        }
        const auto path_edge = [&](h3::Vec p, h3::Vec next, bool lamp, bool roof = false) {
            const auto heading = field.heading(p, next);
            const double across = roof ? (lamp ? 6.3 : -6.8) : (lamp ? -6.3 : 6.8);
            const auto edge = grounded(space.offset(p, across, 0., 0., heading));
            for (const double along : {-2., 0., 2.}) {
                const auto uv = space.fermi(space.offset(edge, 0., 0., along, heading));
                if (trail_at(uv[0], uv[1]) > .10)
                    return;
            }
            const auto foot = space.lift(space.ground(edge), space.height(edge) - (lamp ? .08 : .22));
            add(lamp ? (moon ? "moon_lamp" : "ember_roof_marker") : (moon ? "moon_fence" : "ember_fence"),
                lamp ? "Upper approach lantern" : "Upper path guard rail", foot,
                lamp ? heading : heading + pi * .5, lamp ? .80 : .78);
        };
        for (const std::size_t leg : {4U, 6U}) {
            path_edge(field.roof_point(team, leg), field.roof_point(team, leg + 1), false, true);
            path_edge(field.roof_point(team, leg), field.roof_point(team, leg + 1), true, true);
        }
        for (const std::size_t leg : {1U, 3U, 6U, 8U}) {
            const auto p = field.approach_point(team, Lane::Ramp, leg);
            const auto next = field.approach_point(team, Lane::Ramp, leg + 1);
            path_edge(p, next, leg % 2 != 0);
        }
        if (moon) {
            // Keep the gateway beside the resurrection dispersal corridor.
            // Disable only ambient fill that would grow through this authored
            // landmark; preserve stable prop indices used by the match.
            for (auto &prop : field.props)
                if ((prop.name == "Woodland tree" || prop.name == "Cliff boulder" || prop.name == "Clearing timber") &&
                    space.dist(space.ground(prop.position), space.ground(pavilion)) < 10.)
                    prop.enabled = false;
            add("moon_pavilion", "Graveyard-side curved gateway", pavilion, base.yaw + .2);
            add("root_arch", "Roots beside the graveyard approach", field.surface(92., 148.), -.35, 1.15);
        }
    }
    for (std::size_t i = 2; i < supplies.size(); ++i) {
        const auto &supply = supplies[i];
        add(supply.team == 0 ? "moon_hut_art" : "ember_hut_art", "Swept pickup-house roof and trim",
            field.surface(supply.point), bases[supply.team].yaw);
    }
    // Surveyed relief now supplies the enclosing cliffs. The former stacked
    // rock silhouettes floated above the shoulders of those steeper slopes.

    std::mt19937 random(2106489);
    const auto unit = [&] { return random() / 4294967296.; };
    for (double north = 34.; north < 309.; north += 23.)
        for (double west = -153.; west < 156.; west += 25.) {
            const auto p = field.surface(west + (unit() - .5) * 12., north + (unit() - .5) * 12.);
            if (!clear(p, 5.5))
                continue;
            const bool ancient = (std::abs(west) > 97. || north > 201.) && unit() < .40;
            add(ancient ? "ancient_tree" : "violet_tree", ancient ? "Old forest with exposed roots" : "Violet woodland tree",
                p, unit() * 2 * pi, ancient ? 1.10 + unit() * .32 : .75 + unit() * .52);
        }
    for (double north = -263.; north < -29.; north += 34.)
        for (const auto side : {-1., 1.}) {
            const auto p = field.surface(side * (76. + unit() * 61.), north);
            if (clear(p, 5.))
                add("gold_acacia", "Golden logging-side acacia", p, unit() * 2 * pi, 1.1 + unit() * .65);
        }
    // Small herbs follow the sides of the established tracks rather than
    // creating another walk surface or a competing gameplay obstruction.
    for (int team = 0; team < team_count; ++team)
        for (const auto lane : {Lane::Ramp, Lane::Graveyard}) {
            const auto path = approach(team, lane);
            for (std::size_t leg = 2; leg < path.size(); leg += 2) {
                const auto p = field.approach_point(team, lane, leg);
                const auto yaw = field.heading(p, field.approach_point(team, lane, leg - 1));
                for (const auto side : {-1., 1.}) {
                    const auto border = grounded(space.offset(p, side * 7.0, 0., 0., yaw));
                    const auto coordinates = space.fermi(border);
                    const bool covered = std::abs(coordinates[0] - speed_room_entries[team].west) < 15. &&
                                         std::abs(coordinates[1] - speed_room_entries[team].north) < 20.;
                    const bool mouth = space.dist(space.ground(border), space.ground(field.tunnel_mouths[team])) < 17.;
                    const bool near_hut = std::ranges::any_of(field.pickups, [&](h3::Vec pickup) {
                        return space.dist(space.ground(border), space.ground(pickup)) < 9.;
                    });
                    if (std::abs(coordinates[1]) < 238. && !covered && !mouth && !near_hut)
                        add(team == 0 ? "flower_bank" : "scrub_bank", "Route-side vegetation",
                            border, yaw, .85 + .3 * unit());
                }
                if (leg % 4 == 0 && leg > 6) {
                    const auto lamp = grounded(space.offset(p, 9.6, 0., 0., yaw));
                    if (clear(lamp, 1.3))
                        add(team == 0 ? "moon_lamp" : "ember_post", "Approach lantern", lamp, yaw);
                }
            }
        }
    for (int team = 0; team < team_count; ++team) {
        const auto path = graveyard_return(team);
        const auto homeward = field.surface(path[path.size() - 2]);
        add(team == 0 ? "moon_graveyard_art" : "ember_graveyard_art", "Carved resurrection stones",
            field.yards[team], field.heading(homeward, field.yards[team]));
    }
    field.reference_scenery = place_surveyed_scenery(field);
    place_map_details(field);
}

} // namespace curved::gulch
