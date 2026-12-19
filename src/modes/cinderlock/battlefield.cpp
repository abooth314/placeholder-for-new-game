#include "modes/cinderlock/battlefield.hpp"
#include "modes/cinderlock/survey.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved::cinderlock {
namespace {
constexpr double pi = std::numbers::pi;
struct DetailFixture {
    std::string_view recipe;
    std::array<double, 3> point;
    double yaw, scale;
    std::string_view source_id;
};
#include "modes/cinderlock/detail_placements.inc"
struct RockFixture {
    std::string_view recipe;
    std::array<double, 3> point;
    double scale;
};
#include "modes/cinderlock/rock_placements.inc"
struct FidelityFixture {
    std::string_view recipe;
    std::array<double, 3> point;
    double yaw, scale;
    std::string_view source_id;
    bool ground, roof;
};
#include "modes/cinderlock/fidelity_placements.inc"
} // namespace
Battlefield::Battlefield(std::uint32_t seed, std::shared_ptr<const LandscapeContent> content) : terrain(evaluate_landscape(content, [&] { return field_recipe(); }), seed, curvature), tracks(terrain) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    build_cavern();
    build_rooms();
    build_shaft();
    build_covered_routes();
    for (const auto &c : tracks.stem)
        build_rail(c);
    for (const auto &fork : tracks.branches)
        for (const auto &c : fork)
            build_rail(c);
    for (const auto &c : tracks.overhead) {
        const auto first = props.size();
        build_rail(c);
        for (auto id = first; id < props.size(); ++id)
            roof.push_back(id);
    }
    build_chambers();
    build_bridges();
    dress_chambers();
}
h3::Vec Battlefield::surface(Station s) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return ground(terrain, s);
}
std::size_t Battlefield::place(std::string_view recipe, h3::Vec p, double yaw, double scale, int team,
                               bool enabled, std::string name) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    props.push_back({"cinderlock:" + std::string(recipe),
                     name.empty() ? std::string(recipe) : std::move(name), p, yaw, scale, team, enabled});
    return props.size() - 1;
}
void Battlefield::build_cavern() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    for (const auto &wall : survey::walls) {
        const auto a = s.from_fermi(wall.a.east, wall.a.north), b = s.from_fermi(wall.b.east, wall.b.north);
        const double length = s.dist(a, b);
        const int panels = std::max(1, int(std::ceil(length / 14.)));
        for (int p = 0; p < panels; ++p) {
            const auto base = s.interpolate(a, b, (p + .5) / panels);
            const auto q = s.fermi(base);
            if (std::hypot(q[0], q[1]) < 42.)
                continue;
            bool approach = false;
            for (const auto &r : floor_profiles()) {
                const double de = r.b[0] - r.a[0], dn = r.b[1] - r.a[1];
                const double t = std::clamp(((q[0] - r.a[0]) * de + (q[1] - r.a[1]) * dn) /
                                                std::max(.001, de * de + dn * dn),
                                            0., 1.);
                approach |= t > .035 && t < .965 &&
                            std::hypot(q[0] - r.a[0] - t * de, q[1] - r.a[1] - t * dn) < r.width + 4.;
            }
            // The shoulder is deliberately outside the measured floor footprint.
            double yaw = heading(s, base, b);
            const auto right = s.fermi(s.offset(base, 4., 0., 0., yaw));
            if (surveyed_floor(right[0], right[1]))
                yaw += pi;
            const auto floor = surface({q[0], q[1]});
            const double h = s.height(floor) - 1.2;
            const double top = std::clamp(survey_ceiling(q[0], q[1]), h + 24., source_height(602.326));
            const double scale = std::max(.3, length / panels / 15.8);
            double bottom = approach ? 12. : 0.;
            // Closed measured masonry owns the lower Troll enclosure. Do not
            // overlay its doors with a wall from a small floor-mask contour.
            for (const auto &panel : fidelity_fixtures)
                if (panel.recipe == "troll_facade" && !panel.roof &&
                    std::hypot(q[0] - panel.point[0], q[1] - panel.point[1]) < 9.)
                    bottom = std::max(bottom, 29.);
            for (double rise = bottom; rise < top - h; rise += 18. * scale) {
                const auto id =
                    place("wall_0", s.from_fermi(q[0], q[1], h + rise), yaw,
                          scale, -1, true, "Surveyed cavern wall");
                if (rise >= 12.)
                    roof.push_back(id);
            }
        }
    }
    // A solid procedural roof follows sampled source ceiling controls. Cutaway
    // diagnostics hide these objects only; normal play retains their collision.
    const auto ceiling = [&](double e, double n) -> std::optional<double> {
        if (!surveyed_floor(e, n) && liquid_kind(e, n) == 0)
            return {};
        const double low = s.height(surface({e, n}));
        return std::clamp(survey_ceiling(e, n), low + 18., source_height(602.326));
    };
    for (double e = -452.; e < 200.; e += 18.)
        for (double n = -449.; n <= 255.; n += 16.) {
            const auto h = ceiling(e, n);
            if (!h)
                continue;
            if (std::hypot(e, n) < 13.)
                continue;
            roof.push_back(place("vault_0", s.from_fermi(e, n, *h), 0., 1.08,
                                 -1, true, "Cavern roof and upper rock"));
            for (const Station step : {Station{18., 0.}, Station{0., 16.}}) {
                const auto next = ceiling(e + step[0], n + step[1]);
                if (!next || std::abs(*h - *next) < 8.)
                    continue;
                const Station middle{e + step[0] * .5, n + step[1] * .5};
                const double low = std::max(std::min(*h, *next) - 1., s.height(surface(middle)) + 12.),
                             high = std::max(*h, *next) + 1.;
                const auto base = s.from_fermi(middle[0], middle[1]);
                const auto end =
                    s.from_fermi(middle[0] + (step[0] ? 0. : 10.), middle[1] + (step[0] ? 10. : 0.));
                const double yaw = heading(s, base, end);
                for (double y = low + 9.8; y < high + 9.8; y += 19.5)
                    roof.push_back(place("roof_return", s.from_fermi(middle[0], middle[1], y), yaw, 1., -1,
                                         true, "Joined cavern ceiling levels"));
            }
        }
    // A separately reviewed model group continues the central rock below the
    // playable floor. Numeric radial sections preserve its vertical envelope;
    // they do not introduce an asserted player route into the underworld.
    for (const auto &rock : rock_fixtures)
        place(rock.recipe, s.from_fermi(rock.point[0], rock.point[1], rock.point[2]), 0., rock.scale, -1,
              true, "Measured underfloor rock extension");
}
void Battlefield::build_shaft() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    const auto center = surface({0., 0.});
    place("shaft_cage", center, 0., 1., -1, true, "Central octagonal shaft cage");
    for (double y = 10.7; y < 235.; y += 17.75) {
        const auto id =
            place("shaft_tower", s.from_fermi(0., 0., y), 0., 1., -1, true, "Central shaft upper frame");
        if (y > 28.)
            roof.push_back(id);
    }
    roof.push_back(place("vault_0", s.from_fermi(0., 0., source_height(602.326)), 0., 1., -1, true,
                         "High shaft enclosure"));
    // The asymmetric grate footprint is placed from regular measured cells
    // by dress_chambers, retaining its three distinct outward track mouths.
    // Native solid braces support the scenic rail level independently of the ground.
    for (double yaw : {.28, 1.9, 3.8, 5.2}) {
        const auto at = s.offset(center, 0., 73., 0.);
        roof.push_back(place("room_beam", at, pi - yaw, 2.1, -1, true, "Shaft overhead radial brace"));
    }
}
h3::Vec Battlefield::start_slot(std::size_t team, std::size_t slot) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &r = rooms[team];
    return terrain.space().offset(r.floor, 2.58 * (int(slot % 5) - 2), .025, slot < 5 ? 2.2 : -.84, r.yaw);
}
h3::Vec Battlefield::start_drop_launch(std::size_t team, double side) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    const auto &room = rooms.at(team);
    const auto &route = covered_routes[team * 2];
    const auto q = source_station(route.entrance[0], route.entrance[1]);
    const auto lower = s.from_fermi(q[0], q[1], source_height(route.entrance[2]));
    const double yaw = heading(s, room.gate, lower);
    const double length = s.dist(s.ground(room.gate), s.ground(lower));
    // The opening begins three metres before the lower gallery control. Stay
    // on the supported upper lip when approaching it under ordinary orders.
    return s.offset(room.gate, side, .12, std::max(.1, length - 3. - .45), yaw);
}
void Battlefield::build_rooms() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    static const auto gate_source = authored_landscape_table("cinderlock/authored/battlefield/gate_source", [] { return std::array{std::array{853.163086, 158.904694, 328.081726},
                                     std::array{635.255371, 208.181198, 327.966217}}; });
    static const auto gate_other = authored_landscape_table("cinderlock/authored/battlefield/gate_other", [] { return std::array{std::array{830.201294, 144.680389, 329.089783},
                                    std::array{652.855652, 227.672607, 329.003906}}; });
    for (std::size_t team = 0; team < team_count; ++team) {
        auto &r = rooms[team];
        r.floor = surface(starts[team]);
        const auto first = source_station(gate_source[team][0], gate_source[team][1]);
        r.gate = surface(first);
        r.yaw = heading(s, r.floor, r.gate);
        // Historical 8.1.5 WorldSafeLocs 4062/4061, qualified separately from
        // the current Retail geometry. These do not rotate room/gate geometry.
        r.facing = source_heading(s, starts[team], historical_facing_degrees[team] * pi / 180.);
        r.muster = surface(source_station(team ? 657. : 842., team ? 190. : 183.));
        r.release = s.offset(r.floor, 0., 1.7, -4.9, r.yaw);
        place("room_floor", r.floor, r.yaw, 1., int(team), true, "Raised faction room and graveyard");
        r.barrier = place("muster_gate", r.gate, r.yaw, 1., int(team), true, "First starting gate");
        const auto second = surface(source_station(gate_other[team][0], gate_other[team][1]));
        r.second_barrier = place("muster_gate", second, heading(s, r.floor, second), 1., int(team), true,
                                 "Second starting gate");
        for (double along : {-14., 0., 14.})
            place("room_beam", s.offset(r.floor, 0., 10.8, along, r.yaw), r.yaw + pi / 2, 1.9, -1, true,
                  "Starting-room crossbeam");
    }
}
void Battlefield::build_rail(const RailCurve &curve) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    const int count = std::max(1, int(std::ceil(curve.length() / 1.81)));
    const double step = curve.length() / count;
    for (int i = 0; i < count; ++i) {
        const auto a = curve.sample(s, i * step), b = curve.sample(s, (i + 1) * step),
                   p = curve.sample(s, (i + .5) * step);
        const double grade = (s.height(b.point) - s.height(a.point)) / step;
        const int index = std::clamp(int(std::round(grade / .1)) + 4, 0, 8);
        place("rail_" + std::to_string(index), p.point, p.yaw, step / 1.81, -1, true,
              "Surveyed rail segment");
    }
}
void Battlefield::build_chambers() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    for (std::size_t i = 0; i < terminals.size(); ++i)
        terminals[i] = surface(depots[i]);
    std::array<std::size_t, 4> caps{};
    const std::array<const RailCurve *, 4> approaches{&tracks.branches[0][0], &tracks.branches[0][1],
                                                      &tracks.branches[1][0], &tracks.stem[2]};
    for (std::size_t i = 0; i < depots.size(); ++i) {
        const auto &c = *approaches[i];
        const auto p = c.sample(s, c.length());
        const auto at = s.offset(p.point, 0., 0., 2., p.yaw);
        place("depot_base", at, p.yaw, 1., -1, true, "Rounded ore depot with twin exhausts");
        caps[i] = place("depot_shutter", at, p.yaw, 1., -1, true, "Mechanical depot lid");
    }
    shutters = {caps[0], caps[1], caps[2], caps[1], caps[3]};
    for (std::size_t i = 0; i < points.size(); ++i) {
        points[i] = surface(switches[i]);
        place("points_box", points[i], i ? pi / 2 : 0., 1., -1, true, switch_names[i]);
    }
    for (std::size_t i = 0; i < pickups.size(); ++i) {
        pickups[i] = surface(pickup_sites[i]);
        place("supply_stand", pickups[i]);
        pickup_models[i] =
            place(i < 2 ? "fury_capsule" : "renewal_capsule", pickups[i], 0., 1., -1, false, pickup_names[i]);
        props[pickup_models[i]].ground_effect = {i < 2 ? GroundEffectType::Fury : GroundEffectType::Renewal,
                                                 pickup_reach};
    }
    unsigned index = 0;
    for (const auto &q : survey::liquids)
        if (q.kind == 7) {
            bool exposed = false;
            for (double x : {q.east - q.width, q.east})
                for (double y : {q.north, q.north + q.width})
                    exposed |= s.height(surface({x, y})) < q.height;
            if (exposed)
                place("slag_" + std::to_string(index++ % 3),
                      s.from_fermi(q.east - q.width * .5, q.north + q.width * .5, q.height), 0.,
                      q.width / 3.84, -1, true, "Measured lava mask clipped by its bank");
        }
    scenic_track = {tracks.overhead[0].points().front(), tracks.overhead[0].points().back()};
}
void Battlefield::build_bridges() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    for (const auto &deck : surveyed_bridges) {
        const auto &a = deck.ends[0], &b = deck.ends[1];
        const auto from = s.from_fermi(a.east, a.north, a.height),
                   to = s.from_fermi(b.east, b.north, b.height);
        const double length = s.dist(s.ground(from), s.ground(to)), scale = deck.width / 7.6;
        const int panels = std::max(1, int(std::ceil(length / (4.05 * scale))));
        const int grade = std::clamp(int(std::round((b.height - a.height) / length / .1)) + 4, 0, 8);
        for (int i = 0; i < panels; ++i) {
            const auto at = s.interpolate(from, to, (i + .5) / panels);
            place("bridge_" + std::to_string(grade), at, heading(s, at, to), scale, -1, true,
                  "Measured grate deck with native independent support");
        }
    }
}
void Battlefield::build_covered_routes() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    for (std::size_t route_index = 0; route_index < covered_routes.size(); ++route_index) {
        const auto &c = covered_routes[route_index];
        const auto from = source_station(c.entrance[0], c.entrance[1]),
                   to = source_station(c.exit[0], c.exit[1]);
        const auto a = s.from_fermi(from[0], from[1], source_height(c.entrance[2])),
                   b = s.from_fermi(to[0], to[1], source_height(c.exit[2]));
        const auto &room = rooms[route_index / 2];
        const auto gate = props[route_index % 2 ? room.second_barrier : room.barrier].position;
        const double gate_yaw = heading(s, gate, a);
        const double gate_distance = s.dist(s.ground(gate), s.ground(a));
        // An independent short upper slab reaches just beyond the cut's
        // surface opening. Walking off its edge enters normal native fall
        // simulation; the lower gallery is a separate storey below it.
        const double lip_center = std::max(-1., gate_distance - 3. - 2.025 + .35);
        place("gallery_0", s.offset(gate, 0., .12, lip_center, gate_yaw), gate_yaw, 1., -1, true,
              "Upper starting-room drop lip");
        const double length = s.dist(a, b);
        const auto direction = s.log(a, b);
        const auto start = s.exp(a, direction * (-4. / length)),
                   end = s.exp(a, direction * (1. + 4. / length));
        const int count = std::max(1, int(std::ceil((length + 8.) / 3.6)));
        for (int i = 0; i < count; ++i) {
            const auto p = s.interpolate(start, end, (i + .5) / count);
            const auto q = s.interpolate(start, end, (i + 1.) / count);
            const double grade = s.dot(s.log(p, q), s.up(p)) / std::max(.1, s.dist(p, q));
            const int index = std::clamp(int(std::round(-grade / .1)), 0, 4);
            place("gallery_" + std::to_string(index), p, heading(s, p, q), 1., -1, true,
                  "Supported covered start approach");
            const double along = (length + 8.) * (i + .5) / count - 4.;
            if (along > -1. && along < length + 1.)
                place("gallery_lining", p, heading(s, p, q), 1., -1, true,
                      "Procedural rock lining for the covered approach");
            // Keep the entire jump and fall lane open above the player. A
            // short roof is only placed at the far end of a long approach.
            if (along > 14. && along < length - 1.)
                place("gallery_roof", p, heading(s, p, q), 1., -1, true,
                      "Procedural roof beyond the start-room drop");
        }
    }
}
void Battlefield::dress_chambers() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &s = terrain.space();
    for (const auto &p : detail_fixtures)
        place(p.recipe, s.from_fermi(p.point[0], p.point[1], p.point[2]), p.yaw, p.scale, -1, true,
              std::string(p.source_id));
    for (const auto &p : fidelity_fixtures) {
        auto at = s.from_fermi(p.point[0], p.point[1], p.point[2]);
        if (p.ground)
            at = s.offset(surface({p.point[0], p.point[1]}), 0., .075, 0.);
        const auto id = place(p.recipe, at, p.yaw, p.scale, -1, true, std::string(p.source_id));
        if (p.roof)
            roof.push_back(id);
    }
    const auto &a = broad_stair[0], &b = broad_stair[1];
    const auto from = s.from_fermi(a[0], a[1], a[2]), to = s.from_fermi(b[0], b[1], b[2]);
    for (unsigned i = 0; i < 2; ++i) {
        const auto center = s.interpolate(from, to, (i + .5) / 2.);
        place("ruin_stairs", center, heading(s, center, to), 1., -1, true,
              "ruin.broad-stair.segment." + std::to_string(i));
    }
}
} // namespace curved::cinderlock
