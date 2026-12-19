#include "modes/coppermere/battlefield.hpp"
#include <algorithm>
#include <cmath>

namespace curved::coppermere {
namespace {
enum class SceneryKind { Tree, Plant, Weed, Float, Prop };
constexpr unsigned landscape_enum_limit(std::type_identity<SceneryKind>) { return 4; }
struct SurveyScenery {
    const char *visual;
    Location at;
    double yaw, scale, ground_offset;
    SceneryKind kind;
};
#include "fidelity_placements.inc"
struct InteriorDetail {
    const char *visual, *name;
    std::size_t room;
    double x, y, z, yaw, scale;
};
#include "interior_placements.inc"
} // namespace

void Battlefield::place_upper_structures() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto place = [&](const char *visual, const char *name, h3::Vec parent, double yaw,
                            double x, double y, double z) {
        const auto at = space.offset(parent, x, y, z, yaw);
        add(visual, name, at, space.transport_yaw(parent, at, yaw));
    };
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &hall = camp_halls[team];
        const auto parent = camp_hall_origin(space, hall);
        const auto yaw = worksite_heading(space, hall);
        place(team == 0 ? "coppermere:watch_tower_shaft" : "coppermere:company_tower_shaft",
              "Closed upper tower", parent, yaw, -9.226, 7.9, 3.2096);
        place(team == 0 ? "coppermere:watch_tower_cap" : "coppermere:company_tower_cap",
              "Clock tower", parent, yaw, -9.226, 11.5, 3.2096);
    }
    place("coppermere:mill_upper", "Bent sawmill roof and open turret", worksites[mill].center.native(space),
          worksite_heading(space, worksites[mill]), -5.69, 6., -1.39);
    place("coppermere:forge_stack_upper", "Forge chimney", worksites[forge].center.native(space),
          worksite_heading(space, worksites[forge]), -11.3, 11.6, -.83);
}

void Battlefield::place_interior_details() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    struct Room { h3::Vec origin; double yaw; };
    std::array<Room, 6> rooms;
    rooms[0] = {worksites[forge].center.native(space), worksite_heading(space, worksites[forge])};
    rooms[1] = {mine_gallery.native(space), worksite_heading(space, worksites[mine])};
    for (std::size_t i = 0; i < mine_sections.size(); ++i) {
        const auto origin = mine_section_origin(space, mine_sections[i]);
        rooms[i + 2] = {origin, mine_section_heading(space, origin)};
    }
    for (const auto &item : interior_details) {
        const auto &room = rooms[item.room];
        const auto at = space.offset(room.origin, item.x, item.y, item.z, room.yaw);
        add(std::string("coppermere:") + item.visual, item.name, at,
            space.transport_yaw(room.origin, at, room.yaw + item.yaw), item.scale);
    }
}

void Battlefield::place_survey_scenery(bool trees) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const auto beside_building = [&](h3::Vec ground, double margin) {
        const auto near = [&](const Worksite &site) {
            const auto center = space.ground(site.center.native(space));
            if (space.dist(center, ground) > 40. + margin)
                return false;
            const auto axes = space.frame(center, worksite_heading(space, site));
            const auto offset = space.log(center, ground);
            const double x = space.dot(offset, axes.east), z = space.dot(offset, axes.north);
            const double reach = margin + site.scenery_margin;
            return std::abs(x) < site.half_width + reach && z > -site.back - reach && z < site.front + reach;
        };
        return std::any_of(worksites.begin(), worksites.end(), near) ||
               std::any_of(farm_outbuildings.begin(), farm_outbuildings.end(), near);
    };
    const auto beside_crossing = [&](h3::Vec ground, double margin) {
        for (const auto &crossing : crossings) {
            const auto center = crossing.center.native(space);
            if (space.dist(space.ground(center), ground) > 42.)
                continue;
            const auto at = space.lift(ground, space.height(center));
            const auto local = space.log(center, at);
            const auto axes = space.frame(center, crossing.yaw);
            if (std::abs(space.dot(local, axes.east)) < crossing.half_width() + margin &&
                std::abs(space.dot(local, axes.north)) < crossing.half_span() + 11.)
                return true;
        }
        return false;
    };
    const auto reserved = [&](h3::Vec ground, double clearance) {
        for (const auto &site : objectives)
            if (space.dist(ground, space.ground(site.flag)) < clearance ||
                space.dist(ground, space.ground(site.pickup)) < clearance ||
                space.dist(ground, space.ground(site.yard)) < clearance + 2.5)
                return true;
        for (const auto &start : starts) {
            if (space.dist(ground, space.ground(start.yard)) < clearance + 2.5)
                return true;
            // Preserve the actual roster lanes and the complete gate opening.
            if (space.dist(ground, space.ground(start.gate)) < 51.) {
                const auto offset = space.log(start.gate, terrain.surface(ground));
                const auto axes = space.frame(start.gate, start.yaw);
                const double x = space.dot(offset, axes.east), z = space.dot(offset, axes.north);
                if (std::abs(x) < 11. && z > -37. && z < 15.)
                    return true;
            }
        }
        return in_camp_hall(space, ground);
    };
    for (const auto &item : survey_scenery) {
        if ((item.kind == SceneryKind::Tree) != trees)
            continue;
        const auto kind = static_cast<std::size_t>(item.kind);
        const auto omit = [&] { ++omitted_scenery[kind]; };
        if (std::abs(item.at.east) > 423. || item.at.north < -280. || item.at.north > 290.) {
            omit();
            continue;
        }
        const auto ground = Location{item.at.east, item.at.north, 0.}.native(space);
        const auto sample = terrain.scenery_sample(ground);
        const double trail = terrain.trail(ground);
        auto position = space.lift(ground, sample.height);
        const char *name = "Upland shrub";
        if (item.kind == SceneryKind::Tree) {
            if (sample.water || trail > .20 || reserved(ground, 4.0) || beside_building(ground, 1.5) ||
                beside_crossing(ground, 1.5) ||
                in_crop_field(item.at.east, item.at.north)) {
                omit();
                continue;
            }
            name = "Hill oak";
            position = space.lift(ground, sample.height + item.ground_offset);
        } else if (item.kind == SceneryKind::Weed) {
            if (!terrain.flooded(ground, sample.height) ||
                terrain.water_level_at(ground) - sample.height < .18) {
                omit();
                continue;
            }
            if (!terrain.recipe().layout->grass_blades) {
                omit();
                continue;
            }
            name = "Waterweed";
            position = space.lift(ground, sample.height - .05);
        } else if (item.kind == SceneryKind::Float) {
            if (!terrain.flooded(ground, sample.height)) {
                omit();
                continue;
            }
            name = "Waterborne debris";
            position = space.lift(ground, terrain.water_level_at(ground) - .30 * item.scale);
        } else {
            const double plant_margin = std::min(6., 1.1 * item.scale + .75);
            if (sample.water || trail > (item.kind == SceneryKind::Prop ? .70 : .35) ||
                reserved(ground, item.kind == SceneryKind::Prop ? 2.2 : 1.5) ||
                (item.kind == SceneryKind::Plant && beside_building(ground, plant_margin)) ||
                beside_crossing(ground, item.kind == SceneryKind::Plant ? plant_margin : 1.5) ||
                in_crop_field(item.at.east, item.at.north) ||
                in_worksite(position, mill, 11., 9.) || in_worksite(position, mine, 9., 10.)) {
                omit();
                continue;
            }
            if (item.kind == SceneryKind::Plant) {
                const auto visual = std::string_view(item.visual);
                const bool grass = visual == "field_grass";
                if (grass && !terrain.recipe().layout->grass_blades) {
                    omit();
                    continue;
                }
                name = visual == "highland_fern" ? "Highland fern" : grass ? "Meadow growth" : "Upland shrub";
                position = space.lift(ground, sample.height - .06);
            } else {
                name = std::string_view(item.visual) == "field_plow" ? "Field plow" : "Work supplies";
            }
        }
        add(std::string("coppermere:") + item.visual, name, position, item.yaw, item.scale);
        ++surveyed_scenery[kind];
    }
}
} // namespace curved::coppermere
