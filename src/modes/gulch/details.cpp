#include "modes/gulch/details.hpp"
#include "modes/gulch/battlefield.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace curved::gulch {
namespace {
bool ambient_tree(const PropPlacement &prop) {
    return prop.name == "Woodland tree" || prop.name == "Violet woodland tree" ||
           prop.name == "Old forest with exposed roots" || prop.name == "Golden logging-side acacia";
}
} // namespace

void place_map_details(Battlefield &field) {
    const auto &space = field.terrain.space();
    constexpr double pi = std::numbers::pi;
    const auto ground = [&](h3::Vec p) { return field.terrain.surface(space.ground(p)); };
    const auto nearby = [&](h3::Vec p, double x, double z, double yaw = 0.) {
        return ground(space.offset(p, x, 0., z, yaw));
    };
    const auto add = [&](const char *visual, const char *name, h3::Vec p, double yaw = 0., double scale = 1.) {
        field.props.push_back({std::string("gulch:") + visual, name, p, yaw, scale});
    };
    const auto clear_ambient = [&](h3::Vec centre, double radius) {
        for (auto &prop : field.props)
            if (prop.enabled && (ambient_tree(prop) || prop.name == "Clearing timber") &&
                space.dist(space.ground(centre), space.ground(prop.position)) < radius)
                prop.enabled = false;
    };
    const auto camp = field.surface(detail::rear_camp), hollow = field.surface(detail::forest_hollow);
    const auto crossroads = field.surface(detail::forest_crossroads), cart = field.surface(detail::broken_cart);
    // Carve only small authored pockets out of ambient fill. Stable identities,
    // objective props and the original scatter sequence remain intact.
    clear_ambient(camp, 10.);
    clear_ambient(hollow, 7.5);
    clear_ambient(crossroads, 4.2);
    clear_ambient(cart, 8.2);

    // Settle only the estimated Ember lobby outcrop against its entire
    // multi-lobed footprint. The retained visual extends about 3.2 native
    // metres from its origin at the authored scale. If the sampled bank
    // varies too much for a credible footing, omit this estimate instead.
    for (auto &prop : field.props) {
        if (!prop.enabled || prop.name != "Outcrop by the lobby" || prop.visual != "gulch:ember_rock_0")
            continue;
        const auto uv = space.fermi(space.ground(prop.position));
        if (std::abs(uv[0] + 36.) > 1. || std::abs(uv[1] + 271.) > 1.)
            continue;
        const auto centre = ground(prop.position);
        const auto up = space.frame(centre).up;
        double low = 0., high = 0.;
        for (const double radius : {1., 2., 3.2}) {
            for (int i = 0; i < 16; ++i) {
                const double angle = i * pi / 8.;
                const auto sample = nearby(centre, radius * std::cos(angle), radius * std::sin(angle));
                const double rise = space.dot(space.log(centre, sample), up);
                low = std::min(low, rise);
                high = std::max(high, rise);
            }
        }
        if (high - low > 2.5)
            prop.enabled = false;
        else
            prop.position = space.offset(centre, 0., low + .6, 0.);
    }

    // The surveyed Warsong lower hall contains a saw recess near the upper
    // approach. The prototype's compact hall leaves that site outside its
    // footprint, so use a supported open-front work bay beside the existing
    // ramp rather than claiming to reproduce the original interior geometry.
    const auto ramp = field.approach_point(1, Lane::Ramp, 1);
    const auto saw_recess = space.offset(ramp, -6.2, 0., 2.0, bases[1].yaw);
    for (auto &prop : field.props)
        if (prop.enabled && (prop.name == "Outcrop by the connector" || prop.name == "Upper approach lantern") &&
            space.dist(space.ground(prop.position), space.ground(saw_recess)) < 6.)
            prop.enabled = false;
    add("ember_saw_recess", "Supported saw recess by the Ember ramp", saw_recess, bases[1].yaw);

    struct Reserved {
        h3::Vec point;
        double radius;
    };
    std::vector<Reserved> reserved;
    const auto suitable = [&](h3::Vec p, double radius) {
        const auto base = space.ground(p);
        for (int team = 0; team < team_count; ++team)
            if (space.dist(base, space.ground(field.flags[team])) < 35. + radius ||
                space.dist(base, space.ground(field.yards[team])) < 9. + radius)
                return false;
        for (const auto pickup : field.pickups)
            if (space.dist(base, space.ground(pickup)) < 7.2 + radius)
                return false;
        for (const auto &prior : reserved)
            if (space.dist(base, space.ground(prior.point)) < radius + prior.radius + .4)
                return false;
        const auto up = space.frame(p).up;
        for (int i = -1; i < 8; ++i) {
            const auto sample = i < 0 ? p : nearby(p, radius * std::cos(i * pi / 4.),
                                                  radius * std::sin(i * pi / 4.));
            const auto uv = space.fermi(sample);
            if (trail_at(uv[0], uv[1]) > .10 || !field.terrain.legal(sample) ||
                std::abs(space.dot(space.log(p, sample), up)) > .85)
                return false;
        }
        return true;
    };
    const auto place = [&](const char *visual, const char *name, h3::Vec p, double yaw, double radius,
                           double scale = 1.) {
        if (!suitable(p, radius * scale))
            return false;
        const auto up = space.frame(p).up;
        double low = 0.;
        for (int i = 0; i < 8; ++i) {
            const auto rim = nearby(p, radius * scale * std::cos(i * pi / 4.),
                                      radius * scale * std::sin(i * pi / 4.));
            low = std::min(low, space.dot(space.log(p, rim), up));
        }
        // Recipe feet extend into the bank; settle the downhill edge as well.
        const auto foot = space.offset(p, 0., std::min(0., low + .25 * scale), 0.);
        add(visual, name, foot, yaw, scale);
        reserved.push_back({p, radius * scale});
        return true;
    };
    const auto plants = [&](h3::Vec p, bool dry, double scale, double yaw) {
        const auto uv = space.fermi(p);
        if (trail_at(uv[0], uv[1]) > .10)
            return;
        for (const auto pickup : field.pickups)
            if (space.dist(space.ground(p), space.ground(pickup)) < 8.5)
                return;
        add(dry ? "scrub_bank" : "flower_bank", dry ? "Dry verge planting" : "Woodland verge flowers",
            p, yaw, scale);
    };

    // Small provisions sit between the existing tents, outside the hall lane.
    for (const auto site : {Site{57., 228., 0.}, Site{44., 228., 0.}, Site{-61., 170., 0.}})
        place("moon_camp_supplies", "Camp provisions and rolled blankets", field.surface(site), pi - .25, 2.1, .85);
    place("moon_lamp", "Camp moon lantern", field.surface(60., 235.), pi, .9, .80);
    for (int i = 0; i < 7; ++i) {
        const double angle = i * pi / 4.;
        plants(nearby(camp, 11.3 * std::cos(angle), 10.5 * std::sin(angle)), false, .60, angle);
    }

    place("moon_waystone", "Carved stone in the forest hollow", hollow, pi + .1, 1.9);
    place("moon_waystone", "Carved stone beside the woodland track", crossroads, .7, 1.9, .86);
    add("root_arch", "Old roots above the forest hollow", nearby(hollow, 0., 5.5), .15, .76);
    for (const auto centre : {hollow, crossroads})
        for (int i = 0; i < 9; ++i) {
            const double angle = i * pi / 4.5;
            plants(nearby(centre, 3.3 * std::cos(angle), 3.3 * std::sin(angle)), false, .48, angle);
        }

    // Grave flowers inherit the existing marker frames; the resurrection and
    // five-column dispersal corridor retain their original ground and width.
    const auto existing = field.props;
    for (const auto &prop : existing) {
        if (!prop.enabled)
            continue;
        if (prop.name == "Surveyed camp tent") {
            const bool moon = prop.visual == "gulch:moon_camp_tent";
            add(moon ? "moon_camp_detail" : "ember_camp_detail", "Camp seams, ropes, bedroll and corner stores",
                prop.position, prop.yaw, prop.scale);
        }
        if (prop.name == "Grave marker") {
            const bool moon = space.fermi(prop.position)[1] > 0.;
            for (const double side : {-1., 1.})
                add(moon ? "flower_bank" : "scrub_bank", moon ? "Flowers at a grave marker" : "Grasses at a grave marker",
                    nearby(prop.position, side * .7, .20, prop.yaw), prop.yaw, moon ? .33 : .28);
        }
        if (prop.name == "Timber hoist") {
            add("ember_hoist_art", "Bound hoist timber, winch and pulley", prop.position, prop.yaw, prop.scale);
            bool clear_load=true;
            for (double x : {-.65,.7,2.05})
                for (double z : {6.05,6.9,7.7}) {
                    const auto foot=space.offset(prop.position,x*prop.scale,.89*prop.scale,z*prop.scale,prop.yaw);
                    clear_load &= space.height(foot) > space.height(field.terrain.surface(foot)) + .2;
                }
            if (clear_load)
                add("hoist_load", "Suspended timber below the hoist hook", prop.position, prop.yaw, prop.scale);
            // A few physical clusters replace empty workyard corners. Search
            // alternate sides rather than flattening a steep bank or a road.
            for (const double side : {-1., 1.})
                if (place("ember_workbench", "Timber cutting bench and tools",
                          nearby(prop.position, side * 6.2, -.4, prop.yaw), prop.yaw, 2.1, .92))
                    break;
            for (const auto offset : {std::array{6.5, -6.0}, std::array{-6.5, -6.0}, std::array{7.8, 1.0}})
                if (place("ember_logging_stores", "Hoist ropes, barrels and stores",
                          nearby(prop.position, offset[0], offset[1], prop.yaw), prop.yaw + .25, 2.1, .9))
                    break;
        }
        if (prop.name == "Lumber shed") {
            // Fit the tool bench onto the existing shed's table, preserving
            // the native floor and the clear front entrance on its left.
            add("ember_workbench", "Mill cutting tools and blade",
                space.offset(prop.position, 0., .31 * prop.scale, -1.82 * prop.scale, prop.yaw),
                prop.yaw, prop.scale);
            place("ember_logging_stores", "Mill supplies and coiled rope", nearby(prop.position, -9., 4.8, prop.yaw),
                  prop.yaw + .25, 2.1);
            place("ember_post", "Mill-yard fire post", nearby(prop.position, -8.5, -5.2, prop.yaw), prop.yaw, .9, .70);
        }
    }
    for (int team = 0; team < team_count; ++team) {
        const double yaw = bases[team].yaw;
        add(team == 0 ? "moon_shell_detail" : "ember_shell_detail", "Rear wall panels and roof-edge soffits",
            field.hall_point(team, hall::recipe_origin), yaw);
        if (team == 0)
            place("moon_waystone", "Graveyard memorial stone", nearby(field.yards[team], -5., -15., yaw), yaw, 1.9, .82);
        else
            place("ember_logging_stores", "Graveyard offerings and supplies", nearby(field.yards[team], -5., -15., yaw),
                  yaw, 2.1, .72);
        for (const double across : {-5., -11., -17.})
            place(team == 0 ? "moon_fence" : "ember_fence", "Graveyard rear boundary",
                  nearby(field.yards[team], across, -18.5, yaw), yaw, 3.3, .60);
        if (team == 1)
            place("ember_post", "Graveyard fire post", nearby(field.yards[team], -20., -8., yaw), yaw, 1., .66);
    }

    for (std::size_t i = 2; i < supplies.size(); ++i) {
        const auto p = field.pickups[i];
        const bool moon = supplies[i].team == 0;
        const double yaw = bases[supplies[i].team].yaw;
        place(moon ? "moon_camp_supplies" : "ember_logging_stores", moon ? "Hut provisions" : "Hut stores",
              nearby(p, 7.7, -5.5, yaw), yaw + .25, 2.1, .72);
        // This small bundle rests on the existing interior floor, below the
        // shelf and outside the full-width route to the supply crystal.
        add(moon ? "moon_camp_supplies" : "ember_logging_stores", moon ? "Stowed cabin provisions" : "Stowed cabin tools",
            space.offset(p, -2.55, 0., -2.60, yaw), yaw, .35);
        for (const double side : {-1., 1.})
            plants(nearby(p, side * 7.5, -5.5, yaw), !moon, .56, yaw);
    }
    place("ember_logging_stores", "Salvaged supplies beside the broken cart", nearby(cart, -6.2, -.8, -.53), -.53,
          2.1, .80);
    for (int i = 0; i < 6; ++i) {
        const double angle = i * pi / 3.;
        plants(nearby(cart, 6.8 * std::cos(angle), 5.5 * std::sin(angle)), true, .58, angle);
    }

    // Give each upper entrance its own architectural frame. The paired
    // supports extend into the steep native bank; the route stays on its
    // existing terrain. These are compact adaptations, not surveyed WMO
    // copies or claims about the original hall's exact extent.
    for (int team = 0; team < team_count; ++team) {
        const auto gate = field.approach_point(team, Lane::Ramp, 3);
        const auto yaw = field.heading(gate, field.approach_point(team, Lane::Ramp, 2));
        for (auto &prop : field.props)
            if (prop.enabled && (prop.name == "Route-side vegetation" || prop.name == "Upper approach lantern") &&
                space.dist(space.ground(prop.position), space.ground(gate)) < 8.)
                prop.enabled = false;
        add(team == 0 ? "moon_upper_approach_gateway" : "ember_upper_gateway",
            team == 0 ? "Moonwood upper approach gateway" : "Ember upper approach gateway", gate, yaw);
    }

    // This decorative planting belongs to the existing supported roof-deck
    // planter, in the same local frame as the hall art. It adds no collision.
    add("moon_upper_court_planter_detail", "Moonwood upper court planter detail",
        field.hall_point(0, hall::recipe_origin), bases[0].yaw);

    // Small, individually grounded pieces follow the actual bends rather than
    // spanning uneven earth or making a second walking surface. Select the
    // requested side first, then an alternate if the bank or existing props
    // cannot admit its full footprint. Old local rails/lamps can be replaced;
    // surveyed objects, objectives, and roof/tunnel supports are retained.
    const auto upper_edge = [&](int team, bool roof, std::size_t leg, const char *visual, const char *name,
                                double preferred, double half_width, double half_length, bool outward = false) {
        const auto point = roof ? field.roof_point(team, leg) : field.approach_point(team, Lane::Ramp, leg);
        const auto next = roof ? field.roof_point(team, leg + 1) : field.approach_point(team, Lane::Ramp, leg + 1);
        const auto yaw = field.heading(point, next);
        const double side = preferred < 0. ? -1. : 1.;
        for (const double across : {preferred, -preferred, side * 9.0, -side * 9.0}) {
            const auto centre = nearby(point, across, 0., yaw);
            const auto axes = space.frame(centre, yaw);
            double low = 0., high = 0.;
            bool valid = true;
            for (double x : {-half_width, 0., half_width})
                for (double z : {-half_length, 0., half_length}) {
                    const auto sample = nearby(centre, x, z, yaw);
                    const auto uv = space.fermi(sample);
                    const double height = space.dot(space.log(centre, sample), axes.up);
                    low = std::min(low, height);
                    high = std::max(high, height);
                    valid &= field.terrain.legal(sample) && trail_at(uv[0], uv[1]) < .20;
                }
            if (!valid || high - low > 1.65)
                continue;
            const double radius = std::hypot(half_width, half_length);
            for (const auto &prior : reserved)
                if (space.dist(space.ground(centre), space.ground(prior.point)) < radius + prior.radius + .4)
                    valid = false;
            for (const auto &prop : field.props) {
                if (!prop.enabled)
                    continue;
                const bool protected_prop = prop.name == "Supported saw recess by the Ember ramp" ||
                    prop.name == "Mossy tunnel shoulder" || prop.name == "Redstone tunnel shoulder" ||
                    prop.name.starts_with("Surveyed ");
                if (protected_prop && space.dist(space.ground(centre), space.ground(prop.position)) < radius + 3.)
                    valid = false;
            }
            if (!valid)
                continue;
            for (auto &prop : field.props)
                if (prop.enabled && (prop.name == "Upper path guard rail" || prop.name == "Upper approach lantern" ||
                                     prop.name == "Roof path lantern" || prop.name == "Route-side vegetation") &&
                    space.dist(space.ground(centre), space.ground(prop.position)) < radius + 1.7)
                    prop.enabled = false;
            const auto foot = space.offset(centre, 0., std::min(0., low - .05), 0.);
            add(visual, name, foot, outward && across < 0. ? yaw + pi : yaw);
            reserved.push_back({centre, radius});
            return;
        }
    };
    upper_edge(0, true, 3, "moon_upper_terrace_edge", "Moonwood roof approach carved wall", 7.8, .75, 2.2);
    upper_edge(0, true, 4, "moon_upper_terrace_planter", "Moonwood roof approach planting", 7.8, 1., 1.95);
    upper_edge(0, true, 5, "moon_upper_terrace_brazier", "Moonwood roof approach blue fire", 7.8, .65, .65);
    upper_edge(0, true, 6, "moon_upper_terrace_edge", "Moonwood roof approach carved wall", 7.8, .75, 2.2);
    upper_edge(0, false, 1, "moon_upper_terrace_planter", "Moonwood upper ramp planting", -7.8, 1., 1.95);
    upper_edge(0, false, 2, "moon_upper_terrace_planter", "Moonwood upper ramp planting", -7.8, 1., 1.95);
    upper_edge(0, false, 4, "moon_upper_terrace_brazier", "Moonwood upper ramp blue fire", -7.8, .65, .65);
    upper_edge(0, false, 5, "moon_upper_terrace_edge", "Moonwood upper ramp carved wall", 7.8, .75, 2.2);
    upper_edge(1, true, 3, "ember_terrace_palisade", "Ember roof approach palisade", -7.8, .75, 2.3);
    upper_edge(1, true, 4, "ember_terrace_brazier", "Ember roof approach fire", 7.8, .65, .65);
    upper_edge(1, true, 5, "ember_terrace_rail", "Ember roof approach timber rail", -7.8, .65, 2.2);
    upper_edge(1, true, 6, "ember_roof_route_marker", "Ember roof approach standard", 7.8, .75, .75, true);
    upper_edge(1, false, 1, "ember_terrace_palisade", "Ember upper ramp palisade", -7.8, .75, 2.3);
    upper_edge(1, false, 4, "ember_terrace_brazier", "Ember upper ramp fire", -7.8, .65, .65);

    // The retained exterior views have woodland and acacias near the raised
    // approaches. These are separately identified native fill, not shifted
    // instances from the source-origin tree survey. Keep the actual walking
    // corridor, surveyed trunks and other reserved objects clear.
    for (int team = 0; team < team_count; ++team)
        for (const std::size_t leg : {2U, 4U}) {
            const auto point = field.approach_point(team, Lane::Ramp, leg);
            const auto yaw = field.heading(point, field.approach_point(team, Lane::Ramp, leg + 1));
            for (const double side : {-1., 1.}) {
                const auto site = nearby(point, side * 15., 0., yaw);
                bool separate = true;
                for (const auto &prop : field.props)
                    if (prop.enabled && (ambient_tree(prop) || prop.name.starts_with("Surveyed ") ||
                                         prop.name == "Supported saw recess by the Ember ramp") &&
                        space.dist(space.ground(site), space.ground(prop.position)) < 8.)
                        separate = false;
                if (separate)
                    place(team == 0 ? (side < 0. ? "ancient_tree" : "violet_tree") : "gold_acacia",
                          team == 0 ? "Upper Moonwood approach tree" : "Upper Ember approach acacia",
                          site, yaw + side * .6, 2.1, team == 0 && side < 0. ? 1.08 : .95);
            }
        }
}
} // namespace curved::gulch
