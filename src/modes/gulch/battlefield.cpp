#include "modes/gulch/battlefield.hpp"
#include "modes/gulch/scenery.hpp"
#include "modes/gulch/details.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

namespace curved::gulch {
namespace {
constexpr double pi = std::numbers::pi;
constexpr std::array team_visual{"moon", "ember"};
constexpr std::array names{"Tunnel speed", "Restoration", "Fury"};
constexpr std::array pickup_visual{"speed", "restoration", "fury"};
constexpr std::array pickup_effects{GroundEffectType::Swiftness, GroundEffectType::Renewal, GroundEffectType::Fury};
constexpr double tunnel_first_section = 139.5;
constexpr double tunnel_section_spacing = 14.35;
constexpr int tunnel_sections = 8;

const auto inside_depths = authored_landscape_table("gulch/authored/battlefield/inside_depths", [] {
    return std::array{std::array{16.9, 0.}, std::array{10.6, 26.3}};
});

struct Landmark {
    const char *visual;
    const char *name;
    double west, north, yaw, scale;
    double sink = 0.;
};

static const auto field_landmarks = authored_landscape_table("gulch/authored/battlefield/field_landmarks", [] { return std::array{
    Landmark{"moon_rock_0", "Woodland crossing rocks", -17.0, 93., .37, 1.08, .64},
    Landmark{"moon_rock_1", "Woodland crossing rocks", -21.6, 98.2, .84, .92, .46},
    Landmark{"moon_rock_0", "Mossy field boulder", 43.7, 100.9, -1.32, .84, .60},
    Landmark{"moon_rock_1", "Mossy field boulder", 56.2, 72.9, .24, .97, .49},
    Landmark{"snag", "Split trunk", -43.2, 84.7, .88, 1.36},
    Landmark{"wood_2", "Grove at Moonwood", 51.4, 137.1, 1.64, 1.20},
    Landmark{"wood_1", "Grove at Moonwood", 44.8, 150.2, -.45, 1.05},
    Landmark{"wood_0", "Grove at Moonwood", 57.7, 145.4, .68, .94},
    Landmark{"ember_rock_0", "Redstone outcrop", 33.7, -119.5, 1.88, 1.22, .62},
    Landmark{"ember_rock_1", "Redstone outcrop", 36.9, -122.0, .17, .89, .50},
    Landmark{"ember_rock_1", "Redstone outcrop", -23.4, -130.2, -.27, 1.04, .52},
    Landmark{"wreck", "Damaged timber cart", 50.1, -109.2, .65, 1.05},
    Landmark{"log_stack", "Cut timber", 61.0, -99.2, -.70, 1.12},
    Landmark{"log_stack", "Cut timber", 66.8, -120.5, -.25, .95},
    Landmark{"stump_1", "Split stump", -29.1, -60.3, 1.21, 1.76}}; });

Site at(std::span<const Site> path, double north) {
    for (std::size_t i = 1; i < path.size(); ++i) {
        const auto a = path[i - 1], b = path[i];
        if (north >= std::min(a.north, b.north) && north <= std::max(a.north, b.north)) {
            const double t = (north - a.north) / (b.north - a.north);
            return {std::lerp(a.west, b.west, t), north, std::lerp(a.height, b.height, t)};
        }
    }
    return path.back();
}
} // namespace

Battlefield::Battlefield(std::uint32_t seed, std::shared_ptr<const LandscapeContent> content) : terrain(evaluate_landscape(content, [&] { return field_recipe(); }), seed, curvature_radius) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    for (int team = 0; team < team_count; ++team)
        place_base(team);
    place_tunnel_floors();
    for (std::size_t i = 0; i < supplies.size(); ++i) {
        const auto &site = supplies[i];
        const auto type = static_cast<std::size_t>(site.type);
        if (site.type == Supply::Speed) {
            pickups[i] = speed_room_pickup(site.team, terrain.space());
        } else {
            pickups[i] = surface(site.point);
            add(std::string(team_visual[site.team]) + "_hut", std::string(names[type]) + " hut", pickups[i],
                site.team == 0 ? pi : 0.);
            pickups[i] = terrain.space().lift(terrain.space().ground(pickups[i]), site.point.height + .135);
        }
        pickup_models[i] = add(pickup_visual[type], names[type], pickups[i], 0., 1., -1, false);
        props[pickup_models[i]].ground_effect = {pickup_effects[type], supply_reach};
    }
    place_terrain_props();
    place_remaster_scenery(*this);
    reference_trees = place_reference_trees(*this);
}

h3::Vec Battlefield::surface(double west, double north) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.surface(terrain.space().from_fermi(west, north));
}

h3::Vec Battlefield::hall_anchor(int team) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto &base = bases[team];
    return space.offset(base.hall.native(space), hall::recipe_origin.across, 0., hall::recipe_origin.along, base.yaw);
}

h3::Vec Battlefield::hall_point(int team, double across, double rise, double along) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    return space.offset(hall_anchor(team), across - hall::recipe_origin.across, rise,
                        along - hall::recipe_origin.along, bases[team].yaw);
}

std::array<double, 3> Battlefield::hall_coordinates(int team, h3::Vec point) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto &base = bases[team];
    const auto center = hall_anchor(team);
    const auto frame = space.frame(center, base.yaw);
    const auto local = space.log(center, point);
    return {space.dot(local, frame.east) + hall::recipe_origin.across, space.dot(local, frame.up),
            space.dot(local, frame.north) + hall::recipe_origin.along};
}

h3::Vec Battlefield::approach_point(int team, Lane lane, std::size_t leg) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto point = approach(team, lane)[leg];
    if (lane == Lane::Ramp && (leg == ramp_crossing_leg || leg == ramp_crossing_leg + 1))
        return point.native(terrain.space());
    if (lane == Lane::Tunnel) {
        const auto mouth_leg = tunnel_mouth_legs[team];
        if (leg == mouth_leg)
            return tunnel_mouths[team];
        // Checkpoints within the excavation refer to the lower floor.
        if (leg < mouth_leg && mouth_leg - leg <= inside_depths[team].size()) {
            const double depth = inside_depths[team][mouth_leg - leg - 1];
            if (depth > 0.)
                return terrain.space().offset(tunnel_mouths[team], 0., -tunnel_floor_pitch[team] * depth,
                                              -depth, tunnel_cut(team).yaw);
        }
        if (leg < mouth_leg)
            return point.native(terrain.space());
    }
    return surface(point);
}

h3::Vec Battlefield::roof_point(int team, std::size_t leg) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto point = roof_approach(team)[leg];
    return leg == 0 ? point.native(terrain.space()) : surface(point);
}

void Battlefield::place_tunnel_floors() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    for (int team = 0; team < team_count; ++team) {
        const auto route = tunnel_floor_route(team);
        const auto pave = [&](h3::Vec from, h3::Vec to, const char *visual) {
            const int panels = std::max(1, static_cast<int>(std::ceil(space.dist(from, to) / 3.4)));
            for (int i = 0; i <= panels; ++i) {
                const auto point = space.interpolate(from, to, double(i) / panels);
                add(visual, "Buried tunnel paving", point, heading(from, to));
            }
        };
        for (std::size_t leg = 1; leg < route.size(); ++leg)
            pave(route[leg - 1].native(space), route[leg].native(space), "tunnel_paving");
        const auto branch = roof_approach(team);
        pave(space.interpolate(branch[0].native(space), branch[1].native(space), .5),
             branch[1].native(space), "tunnel_landing");
        // The exterior bend is narrower than the coarse terrain graph. Give
        // the ordinary supported-route graph its actual ground turns, just
        // as the tunnel paving supplies turns below the hill. The last point
        // meets the roof support rather than the earth beneath the hall.
        for (std::size_t leg = 1; leg < branch.size(); ++leg) {
            const auto from = leg == 1 ? branch[0].native(space) : surface(branch[leg - 1]);
            const auto to = leg + 1 == branch.size() ? branch[leg].native(space) : surface(branch[leg]);
            const int samples = std::max(1, static_cast<int>(std::ceil(space.dist(from, to) / 2.)));
            for (int sample = 0; sample <= samples; ++sample) {
                auto point = space.interpolate(from, to, double(sample) / samples);
                if (leg > 1 && leg + 1 < branch.size())
                    point = terrain.surface(point);
                add("path_stone", "Roof approach ground turn", point, heading(from, to));
            }
        }
    }
}

h3::Vec Battlefield::yard_exit_point(int team, std::size_t leg, double lateral) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto route = graveyard_exit(team);
    const auto previous = surface(route[leg - 1]), point = surface(route[leg]);
    const auto yaw = space.transport_yaw(previous, point, heading(previous, point));
    return terrain.surface(space.offset(point, lateral, 0., 0., yaw));
}

double Battlefield::heading(h3::Vec from, h3::Vec toward) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto start = space.ground(from);
    const auto frame = space.frame(start);
    const auto ray = space.log(start, space.ground(toward));
    return std::atan2(space.dot(ray, frame.east), space.dot(ray, frame.north));
}

std::size_t Battlefield::add(std::string visual, std::string name, h3::Vec point, double yaw, double scale,
                             int team, bool enabled) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    props.push_back({"gulch:" + std::move(visual), std::move(name), point, yaw, scale, team, enabled});
    return props.size() - 1;
}

void Battlefield::place_base(int team) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto &base = bases[team];
    const std::string tag = team_visual[team];
    const double side = team == 0 ? 1. : -1.;
    add(tag + "_hall", base.hall_name, hall_anchor(team), base.yaw, 1., team);
    flags[team] = space.lift(space.ground(base.flag.native(space)), base.flag.height + .20);
    yards[team] = surface(base.yard);
    const auto homeward = graveyard_return(team);
    const auto rear = surface(homeward[homeward.size() - 2]);
    const auto rear_yaw = heading(yards[team], rear);
    const auto guard_line = space.offset(yards[team], 0., 0., 3.1, rear_yaw);
    const auto guard_yaw = space.transport_yaw(yards[team], guard_line, rear_yaw);
    for (int i = 0; i < 2; ++i)
        guard_spawns[team][i] = terrain.surface(space.offset(guard_line, (i == 0 ? -1. : 1.) * 1.24,
                                                             0., 0., guard_yaw));
    gates[team] = hall_point(team, hall::tunnel_gate);
    balconies[team] = hall_point(team, hall::balcony);
    roofs[team] = hall_point(team, hall::roof);
    standards[team] =
        add("flag", "Home flag", space.offset(flags[team], 0., .29, 0.), base.yaw, 1., team, false);
    add("flag_socket", "Flag stand", flags[team], base.yaw, 1., team);
    barriers[team][0] = add("gate", "Tunnel gate", gates[team], base.yaw, .94);
    barriers[team][1] = add("gate", "Lobby gate", hall_point(team, hall::lobby_gate), base.yaw + pi * .5, .72);
    barriers[team][2] = add("gate", "Connector gate", hall_point(team, hall::connector_gate), base.yaw, .77);
    barriers[team][lobby_ramp_barrier] =
        add("gate", "Lobby ramp gate", hall_point(team, hall::ramp_barrier), base.yaw, .61);

    const auto path = approach(team, Lane::Tunnel);
    const auto mouth_leg = tunnel_mouth_legs[team];
    const auto mouth = path[mouth_leg];
    const auto cut = tunnel_cut(team);
    const auto exit = mouth.native(space);
    tunnel_mouths[team] = exit;
    const auto exit_yaw = cut.yaw;
    add(tag + "_portal", "Lower tunnel mouth", exit, exit_yaw, 1., team);
    const auto lining = space.offset(exit, 0., -14. * tunnel_floor_pitch[team], -22., exit_yaw);
    add(tag + "_entrance_lining", "Excavated tunnel floor", lining,
        space.transport_yaw(exit, lining, exit_yaw));
    if (team == 1)
        for (const double flank : {-1., 1.}) {
            const auto p = terrain.surface(space.offset(exit, flank * 6.7, 0., 5.8, exit_yaw));
            add("ember_brazier", "Tunnel mouth fire", p, exit_yaw, 1.12);
        }
    const auto liner_height = [&](Site site) {
        const double depth = side * (site.north - mouth.north);
        if (depth > 0. && depth < 35.)
            site.height += .68;
        return site.native(space);
    };
    const auto speed_entry = speed_room_entries[team];
    const auto station = [&](int i) {
        const double n = side * (tunnel_first_section + i * tunnel_section_spacing);
        return std::abs(n - speed_entry.north) < tunnel_section_spacing * .5 ? speed_entry.north : n;
    };
    for (int i = 0; i < tunnel_sections; ++i) {
        const double n = station(i);
        const bool speed_room = n == speed_entry.north;
        const auto section = speed_room ? speed_entry : at(path, n);
        const auto point = liner_height(section);
        const auto ahead = at(path, n - side).native(space);
        const auto yaw = speed_room ? speed_room_yaw(team, space) : heading(point, ahead);
        const bool branch = std::abs(std::abs(n) - tunnel_branch_station) < .1;
        if (speed_room)
            add(tag + "_speed_room", "Tunnel speed chamber", point, yaw);
        else
            add(tag + (branch ? "_tunnel_branch" : "_tunnel"), branch ? "Roof path junction" : "Covered tunnel",
                point, yaw);
        if (i + 1 < tunnel_sections) {
            const auto joint = liner_height(at(path, (n + station(i + 1)) * .5));
            add(tag + "_tunnel_joint", "Stone tunnel vault", joint, heading(joint, point));
        }
        if (!speed_room) {
            const auto torch = space.offset(point, i % 4 == 0 ? -2.57 : 2.57, 0, .4, yaw);
            add(tag + "_tunnel_lamp", "Tunnel lantern", torch, yaw);
        }
    }
    const auto high_path = roof_approach(team);
    const auto marker = high_path[high_path.size() - 4];
    const auto marker_site = team == 0 ? moon_roof_marker_site() : Site{marker.west - side * 4.6, marker.north, 0.};
    add(tag + "_roof_marker", "Roof path lantern", surface(marker_site), base.yaw);
    const auto crossing = ramp_crossings[team];
    add(tag + "_ridge_crossing", "Ramp above the tunnel", crossing.native(space),
        heading(approach_point(team, Lane::Ramp, ramp_crossing_leg),
                approach_point(team, Lane::Ramp, ramp_crossing_leg + 1)));
    const auto ramp = approach(team, Lane::Ramp);
    const auto ramp_entry = surface(ramp[ramp_entry_leg]);
    const auto entry_yaw = heading(ramp_entry, surface(ramp[ramp_entry_leg + 1]));
    add(tag + "_ramp_arch", "Outer ramp arch", ramp_entry, entry_yaw);
    for (const double flank : {-1., 1.}) {
        const auto position = space.offset(ramp_entry, 6.6 * flank, 0., 1.0, entry_yaw);
        add(tag + "_fence", "Ramp fence", terrain.surface(position), entry_yaw);
    }

    // The fence stands on the native shelf, including its span over the
    // bore. Its ends follow the shoulders toward the open side lanes.
    const auto above = [&](double across, double along) {
        return terrain.surface(space.offset(exit, across, 0., along, exit_yaw));
    };
    constexpr double pitch = 5.05;
    for (int section = -4; section <= 4; ++section) {
        const double across = section * pitch;
        const double along = -tunnel_fence_depth - .055 * std::abs(across);
        const auto p = above(across, along);
        const auto facing = heading(p, above(across + pitch, along)) + pi * .5;
        add(tag + "_fence", "Fence above the tunnel", p, facing, 1.05);
    }
    for (int i = 0; i < 8; ++i) {
        const double x = base.yard.west + side * (5. + 3.2 * (i % 4));
        const double z = base.yard.north + side * (5.0 + 4.5 * (i / 4));
        add(team == 0 ? "headstone" : "ember_grave", "Grave marker", surface(x, z),
            base.yaw + (i % 3 - 1) * .14, .82 + .10 * (i % 3));
    }
    const auto yard_marker = surface(base.yard.west + side * 5.0, base.yard.north + side * 5.6);
    add("flag", "Graveyard standard", yard_marker, base.yaw, 1.08, team);
    add("torch", "Yard lantern", surface(base.yard.west + side * 5.0, base.yard.north - side * 5.6), 0., .87);
    for (const auto &landmark : team == 0
             ? std::array{Landmark{"moon_rock_0", "Mossy tunnel shoulder", -12.1, 234., .37, 2.55, 1.7},
                          Landmark{"moon_rock_1", "Mossy tunnel shoulder", -16., 239.2, .93, 2.18, 1.45},
                          Landmark{"moon_rock_0", "Outcrop by the lobby", 35., 271., 1.8, 1.32, .8},
                          Landmark{"moon_rock_1", "Ledge beside the tunnel mouth", -14.7, 136.5, .72, 2.1, 2.7},
                          Landmark{"moon_rock_0", "Rock below the fence", -22., 142.6, -.32, 2.7, 2.98},
                          Landmark{"moon_rock_0", "Rock below the fence", 15.3, 139.2, .71, 2.42, 3.8},
                          Landmark{"wood_1", "Tree at the graveyard gate", 44., 241., 1.0, 1.35}}
             : std::array{Landmark{"ember_rock_0", "Redstone tunnel shoulder", 15.6, -234.5, .52, 2.45, 1.65},
                          Landmark{"ember_rock_1", "Redstone tunnel shoulder", 18.1, -239.4, .89, 2.2, 1.5},
                          Landmark{"ember_rock_0", "Outcrop by the lobby", -36., -271., 2.2, 1.25, .8},
                          Landmark{"ember_rock_1", "Ledge beside the tunnel mouth", 5.8, -140., .72, 1.76, 3.12},
                          Landmark{"ember_rock_0", "Rock below the palisade", 33., -140.5, -.32, 2.15, 3.47},
                          Landmark{"ember_rock_1", "Outcrop by the connector", -25., -239., .71, 1.65, .93},
                          Landmark{"snag", "Cut trunk above the tunnel", 10.3, -238., .8, 1.52}}) {
        const auto p = surface(landmark.west, landmark.north);
        add(landmark.visual, landmark.name, space.lift(space.ground(p), space.height(p) - landmark.sink),
            landmark.yaw, landmark.scale);
    }
}

void Battlefield::place_terrain_props() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    for (const auto &landmark : field_landmarks) {
        const auto footing = surface(landmark.west, landmark.north);
        const auto point = space.lift(space.ground(footing), space.height(footing) - landmark.sink);
        add(landmark.visual, landmark.name, point, landmark.yaw, landmark.scale);
    }
    for (const auto &site : std::array{Site{-43, -90, 0}, Site{-103, -122, 0}, Site{-49, -255, 0}}) {
        add("crane", "Superseded estimated timber hoist", surface(site), -.32 + site.west * .009, 1.22, -1, false);
    }
    add("wreck", "Broken siege cart", surface(detail::broken_cart), -.70401273, 1.48 * .7597656);
    add("sawmill", "Lumber shed", surface(mill_yard), -.49, 1.18);
    add("log_stack", "Logs waiting for the mill", surface(-44, -281), -.60, 1.25);
    add("log_stack", "Logs waiting for the mill", surface(-50, -276), -.81, .98);
    add("tent", "Superseded estimated woodland tent", surface(40, 273), -.44, 1.04, -1, false);
    add("tent", "Superseded estimated woodland tent", surface(44, 281), .66, .76, -1, false);
    add("tent", "Superseded estimated woodland tent", surface(52, 268), 2.26, .97, -1, false);
    for (const auto &site : std::array{Site{31, 92, 0}, Site{-71.8, 20, 0}, Site{70, -11, 0},
                                       Site{-16, -47, 0}, Site{17, -74, 0}, Site{-50, -101, 0},
                                       Site{94, -46, 0}, Site{-102, 61, 0}, Site{49, 115, 0}})
        add("stump_1", "Old cut stump", surface(site), .72 + site.west * .08, 1.47);

    std::mt19937 rng(489147);
    const auto random = [&] { return rng() / 4294967296.; };
    const auto protected_site = [&](double west, double north) {
        if ((std::abs(west) < 29 && std::abs(north) > 242) ||
            (std::abs(west) < 44 && std::abs(north) > 230 && std::abs(north) < 290) ||
            trail_at(west, north) > .11)
            return true;
        const auto team = north < 0. ? 1 : 0;
        const auto mouth = approach(team, Lane::Tunnel)[tunnel_mouth_legs[team]];
        const double ahead = (north - mouth.north) * (team == 0 ? -1. : 1.);
        if (ahead > -17. && ahead < 33. && std::abs(west - mouth.west) < 28.)
            return true;
        if (std::abs(west - 81.) < 13. && north > 139. && north < 165.)
            return true;
        for (const auto &base : bases)
            if (std::hypot(west - base.yard.west, north - base.yard.north) < 17.)
                return true;
        for (const auto &supply : supplies)
            if (std::hypot(west - supply.point.west, north - supply.point.north) < 12.)
                return true;
        return false;
    };
    for (double n = -312; n <= 321; n += 10.1)
        for (double x = -207; x <= 207; x += 10.1) {
            const double west = x + (random() - .5) * 10., north = n + (random() - .5) * 10.;
            const auto base = space.from_fermi(west, north);
            const double height = terrain.height(base);
            const bool forest = north > 8 + 13 * std::sin(west * .035);
            const bool wall = std::abs(west) > 108 + 15 * std::sin(north * .019);
            if (protected_site(west, north))
                continue;
            const auto point = space.lift(base, height);
            const double choice = random(), yaw = random() * (2 * pi);
            if (height > (wall ? 44. : 64.) && choice < (wall ? .30 : .16)) {
                const auto tag = forest ? "moon_rock_" : "ember_rock_";
                const auto visual = std::string(tag) + (random() < .47 ? "0" : "1");
                const double scale = 1.0 + random() * 2.9;
                // A centre sample alone leaves the downhill lobes hanging off
                // steep banks. Settle the whole footprint into the native
                // hillside, keeping the deterministic scatter sequence intact.
                const auto frame = space.frame(point, yaw);
                double settle = -.85;
                for (int sample = 0; sample < 16; ++sample) {
                    const double angle = sample * pi / 8.;
                    const auto rim = space.offset(point, 4.4 * scale * std::cos(angle), 0.,
                                                  4.4 * scale * std::sin(angle), yaw);
                    const auto ground = terrain.surface(space.ground(rim));
                    settle = std::min(settle, space.dot(space.log(point, ground), frame.up) - .45 * scale);
                }
                // Near-vertical banks already supply their own rock face.
                // Isolated rounded lobes there read as suspended stones even
                // after settling; keep this scatter on supported shoulders.
                if (settle > -1.9 * scale)
                    add(visual, "Cliff boulder", space.offset(point, 0., settle, 0.), yaw, scale);
            } else if (forest && (wall || north > 119 || std::abs(west) > 74) && choice < .50) {
                add("wood_" + std::to_string(rng() % 3), "Woodland tree", point, yaw, .87 + random() * 1.29);
            } else if (std::abs(west) < 148. && std::abs(north) < 164. && choice < (forest ? .23 : .15)) {
                const char *prop = forest ? "stump_0" : choice < .047 ? "snag" : "stump_1";
                add(prop, "Clearing timber", point, yaw, .50 + random() * .75);
            }
        }
}

} // namespace curved::gulch
