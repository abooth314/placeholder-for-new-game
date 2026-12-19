#include "modes/gulch/audit.hpp"
#include "modes/gulch/battlefield.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include "view/renderer.hpp"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

namespace curved::gulch {
namespace {
using Json = nlohmann::json;
Json anchors(const Battlefield &field, const World &world) {
    Json result = Json::array();
    const auto &space = field.terrain.space();
    const auto add = [&](std::string label, int team, std::string kind, h3::Vec point) {
        result.push_back({{"label", label}, {"team", team}, {"kind", kind},
                          {"fermi_m", space.fermi(point)}, {"raw", {point.t, point.x, point.y, point.z}}});
    };
    for (int team = 0; team < team_count; ++team) {
        const auto &faction = world.catalog().factions[team];
        add(faction.short_name + " flag", team, "flag", field.flags[team]);
        add(faction.short_name + " graveyard", team, "graveyard", field.yards[team]);
        add(faction.short_name + " tunnel mouth", team, "tunnel", field.tunnel_mouths[team]);
        add(faction.short_name + " roof", team, "roof", field.roofs[team]);
        add(faction.short_name + " ramp foot", team, "ramp", field.approach_point(team, Lane::Ramp, ramp_entry_leg));
    }
    constexpr std::array names{"Speed", "Restoration", "Fury"};
    for (std::size_t i = 0; i < supplies.size(); ++i)
        add(world.catalog().factions[supplies[i].team].short_name + " " + names[static_cast<unsigned>(supplies[i].type)],
            supplies[i].team, "pickup", field.pickups[i]);
    return result;
}
void save(const std::filesystem::path &path, const Json &data) {
    std::ofstream stream(path);
    stream << data.dump(2) << '\n';
    if (!stream)
        throw std::runtime_error("Could not write Gulch placement audit: " + path.string());
}
} // namespace

AuditCapture::AuditCapture() {
    if (const auto value = std::getenv("CURVED_GULCH_CAPTURE_VIEWS"); value && *value)
        filter_ = "," + std::string(value) + ",";
}
bool AuditCapture::wants(std::string_view name) const {
    return filter_.empty() || filter_.find("," + std::string(name) + ",") != std::string::npos ||
           filter_.find("," + std::string(name.substr(0, 2)) + ",") != std::string::npos;
}
void AuditCapture::record(std::string_view name, const Battlefield &field, const World &world,
                          const Camera &camera, int width, int height, const RenderStats &stats) {
    auto labels = anchors(field, world);
    const double focal = 1. / std::tan(camera.fov * .5);
    for (auto &label : labels) {
        const auto &r = label["raw"];
        const h3::Vec point{r[0].get<double>(), r[1].get<double>(), r[2].get<double>(), r[3].get<double>()};
        const auto c = camera.coordinates(point);
        if (c[3] > 1e-8) {
            const double x = .5 + .5 * focal * c[1] / (c[3] * camera.aspect);
            const double y = .5 - .5 * focal * c[2] / c[3];
            label["pixel"] = {x * width, y * height};
            label["in_frame"] = x >= 0. && x <= 1. && y >= 0. && y <= 1.;
        } else
            label["in_frame"] = false;
    }
    views_[std::string(name)] = {{"width", width}, {"height", height}, {"fov_radians", camera.fov},
                                {"camera_fermi_m", field.terrain.space().fermi(camera.position)},
                                {"labels", std::move(labels)},
                                {"render", {{"draw_calls", stats.draw_calls}, {"triangles", stats.triangles},
                                  {"mesh_bytes", stats.mesh_bytes}, {"models", stats.models},
                                  {"submit_ms", stats.submit_ms}, {"gpu_ms", stats.gpu_ms},
                                  {"gpu_samples", stats.gpu_samples},
                                  {"qualification", "Observed counters. GPU timings are asynchronous and not a per-view frame-rate benchmark."}}}};
}
void AuditCapture::write(const std::filesystem::path &output, const Battlefield &field, const World &world) const {
    const auto &space = field.terrain.space();
    Json teams = Json::array(), props = Json::array(), actors = Json::array(), terrain = Json::array();
    for (int team = 0; team < team_count; ++team) {
        const auto &faction = world.catalog().factions[team];
        teams.push_back({{"index", team}, {"id", faction.id}, {"name", faction.name}, {"color", faction.color},
                         {"flag_fermi_m", space.fermi(field.flags[team])}, {"yard_fermi_m", space.fermi(field.yards[team])},
                         {"hall_yaw_radians", bases[team].yaw}, {"gate_fermi_m", space.fermi(field.gates[team])},
                         {"balcony_fermi_m", space.fermi(field.balconies[team])}, {"roof_fermi_m", space.fermi(field.roofs[team])}});
    }
    for (const auto &prop : field.props)
        if (prop.enabled)
            props.push_back({{"visual", prop.visual}, {"name", prop.name}, {"team", prop.faction},
                             {"fermi_m", space.fermi(prop.position)}, {"yaw_radians", prop.yaw}, {"scale", prop.scale}});
    for (const auto body : world.actors())
        if (const auto actor = world.inspect(body))
            actors.push_back({{"base", actor->base}, {"team", actor->faction}, {"fermi_m", space.fermi(actor->position)},
                              {"yaw_radians", actor->yaw}});
    for (double n = -half_length; n <= half_length + .1; n += 18.)
        for (double w = -half_width; w <= half_width + .1; w += 18.)
            terrain.push_back({w, n, space.height(field.surface(w, n))});
    save(output / "views.json", views_);
    Json scenery = Json::array();
    for (const auto &decision : field.reference_scenery) {
        Json row{{"source_id", decision.source_id}, {"reason", decision.reason}};
        if (std::string_view(decision.reason) == "placed") {
            const auto &prop = field.props.at(decision.prop_index);
            row["visual"] = prop.visual;
            row["fermi_m"] = space.fermi(prop.position);
            row["scale"] = prop.scale;
        }
        scenery.push_back(std::move(row));
    }
    save(output / "scenery.json", scenery);
    save(output / "layout.json", {{"schema", 1}, {"map", field.terrain.recipe().id},
                                 {"curvature_radius_m", space.radius()}, {"teams", teams},
                                 {"anchors", anchors(field, world)}, {"enabled_props", props}, {"actors", actors},
                                 {"terrain_samples_wnh_m", terrain},
                                 {"qualification", "Fermi is the flag-aligned authoring chart; native hyperboloid points own physical positions."}});
}
} // namespace curved::gulch
