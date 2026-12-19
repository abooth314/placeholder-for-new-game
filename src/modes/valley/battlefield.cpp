#include "modes/valley/battlefield.hpp"
#include "modes/valley/landform.hpp"
#include "modes/valley/scenery.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved::valley {
namespace {
constexpr double pi = std::numbers::pi;
constexpr std::array chapel_site{-24., -14.}, lodge_site{25., 26.5};
constexpr std::array castle_names{"Northwatch Keep", "Cinderhold"};
constexpr std::array captain_camps{"Iron Muster Hall", "Ashen Muster Hall"};
constexpr std::array mine_names{"Coppervein Mine", "Emberdeep Mine"};
constexpr std::array grave_names{
    std::array{"Icefall Cemetery", "Pinebreak Cemetery", "Northwatch Relief Yard"},
    std::array{"Ashdrift Cemetery", "Cinderwood Cemetery", "Cinderhold Relief Yard"}};
constexpr std::array tower_names{
    std::array{"Whitecap Tower", "Pinewatch Tower", "Slatewall Bunker", "Northwatch Redoubt"},
    std::array{"Blackfrost Tower", "Emberwatch Tower", "Coalwall Tower", "Cinderhold Redoubt"}};

h3::Vec frostbrook_culvert(const h3::Space &space) {
    return space.from_fermi(0, frostbrook_culvert_north, frostbrook_floor + .085);
}

} // namespace

h3::Vec Battlefield::point(double east, double north) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return road_point(station_north(north), east);
}

h3::Vec Battlefield::road_point(double north, double east) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.surface(terrain.space().from_fermi(road_center(north) + east, north));
}

h3::Vec Battlefield::march_toward(h3::Vec from, h3::Vec to, double lane) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &h = terrain.space();
    const double start = h.fermi(from)[1], finish = h.fermi(to)[1];
    if (std::abs(finish - start) <= 47 || h.dist(from, to) < 62)
        return to;
    const double direction = finish > start ? 1. : -1.;
    constexpr double interval = 24;
    const double next = direction * (std::floor(direction * start / interval) + 2) * interval;
    return road_point(next, lane);
}

RouteMetrics Battlefield::measure_routes() const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &h = terrain.space();
    RouteMetrics result;
    result.footprint_area = terrain.ground_area();
    result.length = 2 * north_limit;
    result.width = 2 * east_limit;
    const auto south = strongholds[1].general, north = strongholds[0].general;
    result.keep_distance = h.dist(south, north);
    const double from = h.fermi(south)[1], to = h.fermi(north)[1];
    const auto panels = static_cast<unsigned>(std::ceil(to - from));
    const auto culvert = frostbrook_culvert(h);
    const auto deck_axes = h.frame(culvert);
    const auto road_surface = [&](double north) -> std::pair<h3::Vec, bool> {
        const auto ground = road_point(north);
        if (std::abs(north - frostbrook_culvert_north) < frostbrook_culvert_half_length + .1) {
            // Intersect the normal column with the culvert's y=0 log
            // plane. The road receipt includes the actual stone crossing.
            const auto base = h.ground(ground);
            const double ratio = -h.dot(base, deck_axes.up) / deck_axes.up.y;
            const auto deck = h.lift(base, std::atanh(ratio) * h.radius());
            if (std::abs(h.dot(h.log(culvert, deck), deck_axes.north)) <= frostbrook_culvert_half_length)
                return {deck, true};
        }
        return {ground, terrain.legal(ground)};
    };
    auto previous = road_surface(from).first;
    double low = h.height(previous), high = low;
    for (unsigned i = 1; i <= panels; ++i) {
        const double t = static_cast<double>(i) / panels;
        const auto [p, walkable] = road_surface(std::lerp(from, to, t));
        const auto a = h.fermi(previous), b = h.fermi(p);
        const double step = h.dist(h.ground(previous), h.ground(p));
        result.road_distance += h.dist(previous, p);
        result.road_chart_distance += std::hypot(b[0] - a[0], b[1] - a[1]);
        result.max_road_grade = std::max(result.max_road_grade, std::abs(b[2] - a[2]) / step);
        result.road_walkable &= walkable;
        result.blocked_direct_samples += !terrain.legal(h.interpolate(h.ground(south), h.ground(north), t));
        low = std::min(low, b[2]);
        high = std::max(high, b[2]);
        previous = p;
    }
    result.road_rise = high - low;
    for (const auto &node : terrain.nodes())
        result.highest_ridge = std::max(result.highest_ridge, node.sample.height);
    result.shortest_ground_route = terrain.route_length(terrain.path(terrain.nearest(south), terrain.nearest(north)));
    return result;
}

Battlefield::Battlefield(std::shared_ptr<const LandscapeContent> content) : terrain(evaluate_landscape(content, [&] { return pass_recipe(); }), 41029, curvature_radius) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto add = [&](const char *visual, std::string name, h3::Vec position, double yaw = 0.,
                         double scale = 1., int faction = -1, bool enabled = true) {
        props.push_back({visual, std::move(name), position, yaw, scale, faction, enabled});
        return props.size() - 1;
    };
    const auto add_site = [&](SiteKind kind, const char *name, int owner, h3::Vec flag,
                              double yaw) -> Site & {
        const auto banner = add("valley:standard", std::string(name) + " standard", flag, yaw, 1., owner);
        sites.push_back({name, kind, owner, flag, banner});
        return sites.back();
    };
    const auto graveyard = [&](const char *name, h3::Vec at, double yaw, int owner, bool open_court = false) {
        const auto local = [&](double east, double north) {
            return terrain.surface(space.offset(at, east, 0, north, yaw));
        };
        const auto site = sites.size();
        const double fence_offset = open_court ? 8.4 : 5.6;
        const double grave_offset = open_court ? 5.5 : 3.3;
        add_site(SiteKind::Graveyard, name, owner, at, yaw);
        add("valley:grave_arch", "Memorial gate", local(open_court ? -7.8 : 0., open_court ? 7.7 : 6.1),
            yaw + (open_court ? -.63 : 0.));
        for (const int side : {-1, 1}) {
            add("core:spooky_fence", "Wrought cemetery fence", local(fence_offset * side, .5), yaw + pi / 2, .86);
            for (int row = -1; row <= 1; ++row)
                add(row == 1 ? "core:spooky_grave_cross" : "core:spooky_grave", "Frosted gravestone",
                    local((grave_offset + .35 * (row == -1)) * side, 2.5 * row), yaw + row * .10,
                    .82 + .09 * (row + 1));
        }
        return site;
    };

    middle = graveyard("Driftstone Cemetery", point(0, 0), 0, -1, true);
    for (int side : {-1, 1}) {
        // Both decks sit just above the dry shelf and carry the actors across
        // the channel on an authored support plane.
        const auto crossing = space.from_fermi(frostbrook_bridge_east * side, 0, frostbrook_floor + .085);
        add("valley:bridge_deck", "Frostbrook bridge", crossing);
        add("core:stepping_ruin", "Frostbrook boundary stones", point(9.5 * side, -6.3 * side), .37, .35);
    }
    add("valley:frostbrook_culvert", "Driftstone stone causeway", frostbrook_culvert(space));
    add("core:road_shrine", "Frostbrook chapel", point(chapel_site[0], chapel_site[1]), .8, .95);
    add("core:house", "Crossing keeper's lodge", point(lodge_site[0], lodge_site[1]), -1.1, .92);

    for (int team = 0; team < team_count; ++team) {
        const double side = team == 0 ? 1. : -1.;
        const double yaw = team == 0 ? pi : 0.;
        const auto at = [&](double x, double z) { return point(side * x, side * z); };
        auto &start = starts[team];
        const auto cave = starting_cave(team);
        const auto [east, north, height] = cave.site;
        start.muster = space.from_fermi(east, north, height);
        start.interior_floor = start.muster;
        start.floor_exit = 19.75;
        start.gate = space.offset(start.muster, 0, 0, 14., cave.yaw);
        start.yaw = space.transport_yaw(start.muster, start.gate, cave.yaw);
        add("valley:muster_cave", team == 0 ? "Northwatch cavern" : "Cinderhold cavern", start.muster,
            cave.yaw, 1., team);
        const auto apron = space.offset(start.muster, 0, 0, 23., cave.yaw);
        add("valley:cave_apron", "Rock-cut cave approach", apron,
            space.transport_yaw(start.muster, apron, cave.yaw));
        start.barrier = add("valley:cave_gate", "Starting gate", start.gate, start.yaw, 1., team);
        auto &home = strongholds[team];
        home.muster = at(0, 117);
        home.general = at(0, 100.8);
        home.gate = at(0, 90);
        home.captain = at(-15, 43);
        add(team == 0 ? "core:castle" : "valley:southern_hall", castle_names[team],
            at(0, 104), yaw, team == 0 ? 1.06 : 1., team);
        add("valley:gatehouse", "Pass gatehouse", at(0, 85.6), yaw, 1.0, team);
        add("core:frontier_hall", captain_camps[team], at(-17.8, 55.5), yaw, .87, team);
        add("core:wayhouse", "Barracks and stable", at(16, 81.5), yaw, .84, team);
        add("core:river_forge", "Garrison smithy", at(15.5, 102.5), yaw - .54, .81, team);
        add("core:caravan_lodge", "Supply lodge", at(17.7, 51), yaw + .17, .72, team);
        mounts.push_back({at(10.2, 79.2), yaw - .5});
        // Keep both porches off the crossing approaches, facing the road.
        add("core:house", "Valley farmstead", road_point(side * frostbrook_farm_north, side * frostbrook_farm_offset),
            yaw + pi / 2, .86);
        add("core:road_shrine", "Ridge wayshrine", at(-11.2, 85), yaw + .2, .77);
        add("core:stepping_ruin", "Old roadside walls", at(9.7, 49), yaw + .6, .73);

        const auto forward_yard = road_point(side * forward_graveyard_north, side * forward_graveyard_offset);
        home.graveyards[0] = graveyard(grave_names[team][0], forward_yard, yaw + (pi - 2.1), team);
        home.graveyards[1] = graveyard(grave_names[team][1], at(12, 67), yaw, team);
        home.graveyards[2] = graveyard(grave_names[team][2], at(-15.6, 111), yaw, team);

        const auto tower = [&](std::size_t index, const char *visual, double scale, h3::Vec position,
                               h3::Vec flag, double facing) {
            const char *name = tower_names[team][index];
            home.towers[index] = sites.size();
            auto &site = add_site(SiteKind::Tower, name, team, flag, yaw);
            site.tower = add(visual, name, position, facing, scale, team);
            site.ruin = add("valley:burned_tower", site.name + " ruins", position, facing, 1., team, false);
        };
        const double tower_north = side * frostbrook_tower_north;
        tower(0, team == 0 ? "core:watchtower" : "valley:southern_tower", .92,
              road_point(tower_north, -side * frostbrook_tower_offset),
              road_point(tower_north, -side * frostbrook_tower_flag_offset), yaw - pi / 2);
        // Aim the redoubt stairs past the barracks near the main gate.
        static const auto towers = authored_landscape_table("valley/authored/battlefield/towers", [] { return std::array<std::array<double, 5>, 3>{{
            {22, 37, 17.5, 29.5, -.28}, {-24, 73, -17, 71, .28}, {22, 93, 15.5, 93, -.72}}}; });
        for (std::size_t i = 0; i < towers.size(); ++i) {
            const auto [x, z, flag_x, flag_z, turn] = towers[i];
            auto position = at(x, z);
            auto flag = road_point(side * (station_north(z) + flag_z - z), side * flag_x);
            // The source's northern bunker pair is north/south; the southern
            // home pair is east/west, with the eastern one farther south.
            // Fit those local relationships without moving either general.
            if (team == 0 && i == 1) {
                position = road_point(850., 41.);
                flag = road_point(850., 30.);
            } else if (team == 1 && i == 1) {
                position = road_point(-962., 27.);
                flag = road_point(-962., 15.);
            } else if (team == 1 && i == 2) {
                position = road_point(-941., -27.);
                flag = road_point(-941., -15.);
            }
            const char *visual = team == 1 ? "valley:southern_tower" :
                                 i == 0 ? "core:watchtower" : "valley:bunker";
            tower(i + 1, visual, team == 1 || i == 0 ? .92 : 1., position, flag,
                  yaw + turn);
        }
        static const auto posts = authored_landscape_table("valley/authored/battlefield/posts", [] { return std::array<std::array<double, 2>, 4>{
            {{-5.8, 100}, {5.8, 100}, {-5.8, 106}, {5.8, 106}}}; });
        for (std::size_t i = 0; i < posts.size(); ++i)
            home.marshal_posts[i] = at(posts[i][0], posts[i][1]);

        const auto &mine = mine_terraces[team];
        const auto mine_position = terrain.surface(space.from_fermi(mine.east, mine.north));
        const auto toward_road = space.log(mine_position, road_point(mine.north));
        const auto mine_frame = space.frame(mine_position);
        const double mine_yaw = std::atan2(space.dot(toward_road, mine_frame.east),
                                           space.dot(toward_road, mine_frame.north));
        home.mine = sites.size();
        add_site(SiteKind::Mine, mine_names[team], -1,
                 terrain.surface(space.from_fermi(mine.flag_east, mine.north)), mine_yaw);
        add("valley:mine_gallery", mine_names[team], mine_position, mine_yaw);
    }

    for (const double side : {-1., 1.}) {
        // The southern shrine at -188 intersected Emberwatch's upper stair.
        // Keep the decoration on the shelf, clear of the tower and its route.
        const double shrine_station = side < 0. ? 235. : 188.;
        add("core:road_shrine", "Lantern at the lower shelf", road_point(side * shrine_station, side * 35), .4 * side);
        add("core:caravan_lodge", "Pine Shelf shelter", road_point(side * 207, side * -30), .21 * side, .84);
        add("core:stepping_ruin", "Old switchback wall", road_point(side * 377, side * 25), -.37 * side, 1.3);
        add("core:house", "High Pass lodge", road_point(side * 477, side * 34), 1.4 * side, .92);
        add("core:road_shrine", "Snowline wayshrine", road_point(side * 637, side * -22), -.7 * side, 1.03);
        add("core:wayhouse", "Long Ridge shelter", road_point(side * 752, side * 34), .64 * side, .78);
        add("core:stepping_ruin", "Pass marker stones", road_point(side * 861, side * -28), .83 * side, .84);
    }

    place_landmarks();
    scenery::DressPass(*this).place();
}

} // namespace curved::valley
