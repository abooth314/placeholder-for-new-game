#include "modes/cinderlock/diagnostics.hpp"
#include "modes/cinderlock/battlefield.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

namespace curved::cinderlock {
void write_placement_audit(const std::filesystem::path &output, const Battlefield &field, const World &world,
                           const Camera *view, int width, int height) {
    using Json = nlohmann::json;
    const auto &space = field.terrain.space();
    const auto position = [&](h3::Vec point) {
        const auto q = space.fermi(point);
        return Json::array({q[0], q[1], q[2]});
    };
    Json sites = Json::array();
    const auto add = [&](std::string id, std::string label, h3::Vec point, int owner, double yaw = 0.) {
        Json row{{"id", id},       {"label", label},
                 {"owner", owner}, {"native_fermi", position(point)},
                 {"yaw", yaw},     {"forward_fermi", position(space.offset(point, 0., 0., 1., yaw))}};
        if (view) {
            const auto p = CameraRig::project(point, *view, width, height);
            row["screen"] = {{"x", p.x}, {"y", p.y}, {"visible", p.visible}};
        }
        sites.push_back(std::move(row));
    };
    for (std::size_t i = 0; i < starts.size(); ++i) {
        const auto &faction = world.catalog().factions[i];
        add("start." + std::to_string(i), faction.name + " start", field.rooms[i].floor, int(i),
            field.rooms[i].facing);
        add("gate." + std::to_string(i), faction.name + " first gate", field.rooms[i].gate, int(i),
            field.rooms[i].yaw);
        add("exit." + std::to_string(i), faction.name + " lower approach", field.rooms[i].muster, int(i),
            field.rooms[i].yaw);
    }
    for (std::size_t i = 0; i < depots.size(); ++i)
        add("depot." + std::to_string(i), depot_names[i], field.terminals[i], -1);
    for (std::size_t i = 0; i < switches.size(); ++i)
        add("switch." + std::to_string(i), switch_names[i], field.points[i], -1);
    for (std::size_t i = 0; i < field.pickups.size(); ++i)
        add("pickup." + std::to_string(i), pickup_names[i], field.pickups[i], -1);
    add("shaft", "Central shaft / three cart origins", field.surface({0., 0.}), -1);
    Json factions = Json::array(), actors = Json::array(), routes = Json::array();
    for (std::size_t i = 0; i < world.catalog().factions.size(); ++i) {
        const auto &f = world.catalog().factions[i];
        factions.push_back({{"index", i}, {"id", f.id}, {"name", f.name}, {"color", f.color}});
    }
    for (const auto body : world.actors()) {
        const auto *a = world.inspect(body);
        actors.push_back({{"faction", a->faction},
                          {"class", a->base},
                          {"native_fermi", position(a->position)},
                          {"yaw", a->yaw}});
    }
    for (std::size_t i = 0; i < 2; ++i)
        for (std::size_t branch = 0; branch < 2; ++branch) {
            const auto &curve = field.tracks.branches[i][branch];
            routes.push_back({{"line", i},
                              {"branch", branch},
                              {"depot_index", branch_depots[i][branch]},
                              {"depot_label", depot_names[branch_depots[i][branch]]},
                              {"endpoint", position(curve.points().back())},
                              {"native_metres", field.tracks.stem[i].length() + curve.length()}});
        }
    routes.push_back({{"line", 2},
                      {"branch", -1},
                      {"depot_index", kiln_depot},
                      {"depot_label", depot_names[kiln_depot]},
                      {"endpoint", position(field.tracks.stem[2].points().back())},
                      {"native_metres", field.tracks.stem[2].length()}});
    Json result{{"schema", 1},
                {"curvature_radius", space.radius()},
                {"sites", sites},
                {"factions", factions},
                {"actors", actors},
                {"routes", routes},
                {"projection_pixels", {width, height}},
                {"note", "Native observed arrays and positions; compare independently with pinned source "
                         "records. Depots are neutral until a moving cart is controlled."}};
    std::ofstream(output / (view ? "audit-screen.json" : "audit-deployment.json")) << result.dump(2) << '\n';
    if (!view) {
        Json probes = Json::array();
        // Staggered observer probes deliberately avoid both the four-unit
        // legacy survey and the one-unit primary-floor authoring lattice.
        for (double x = 460.37; x < 1260.; x += 11.)
            for (double y = -23.71; y < 704.; y += 11.) {
                const auto p = source_station(x, y);
                if (!surveyed_floor(p[0], p[1]))
                    continue;
                probes.push_back({x, y, field.terrain.height(space.from_fermi(p[0], p[1]))});
            }
        std::ofstream(output / "terrain-floor-probes.json")
            << Json{{"method", "Staggered independent source-XY probes of the authoritative native normal-height field, including playable support guards."},
                    {"source_xyz_origin", source_origin}, {"source_scale", source_scale},
                    {"curvature_radius", space.radius()}, {"probes", probes}}.dump(2) << '\n';
    }
}
} // namespace curved::cinderlock
