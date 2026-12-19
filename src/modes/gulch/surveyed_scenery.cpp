#include "modes/gulch/surveyed_scenery.hpp"
#include "modes/gulch/battlefield.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <string_view>

namespace curved::gulch {
namespace {
struct Record {
    std::uint32_t source_id;
    const char *visual;
    double west, north, yaw, scale, radius;
    bool landmark;
    double source_ground_delta;
};
#include "scenery_placements.inc"
}
std::vector<TreeDecision> place_surveyed_scenery(Battlefield &field) {
    const auto &space = field.terrain.space();
    std::vector<TreeDecision> decisions;
    for (const auto &record : records) {
        const auto point = field.surface(record.west, record.north);
        const auto base = space.ground(point);
        const auto visual = std::string_view(record.visual);
        const auto reason = [&]() -> const char * {
            if (!field.terrain.within_boundary(point))
                return "outside-native-boundary";
            for (int team = 0; team < team_count; ++team) {
                const auto p = field.hall_coordinates(team, point);
                if (p[0] > -25. - record.radius && p[0] < 17. + record.radius &&
                    p[2] > -16. - record.radius && p[2] < 20. + record.radius)
                    return "adapted-hall-footprint";
                if (space.dist(base, space.ground(field.yards[team])) < 8. + record.radius)
                    return "resurrection-corridor";
            }
            for (const auto pickup : field.pickups)
                if (space.dist(base, space.ground(pickup)) < 5.7 + record.radius)
                    return "pickup-or-hut-clearance";
            // Some surveyed bowls sit on original raised furnishings. Without
            // that original support, grounding the replacement cluster blocks
            // the small native tent aisle. Keep the source record and omission
            // rather than moving it or inventing a floating floor-level prop.
            if (!record.landmark && record.source_ground_delta > 1.)
                for (const auto &camp : records)
                    if ((std::string_view(camp.visual) == "moon_camp_tent" ||
                         std::string_view(camp.visual) == "ember_camp_tent") &&
                        space.dist(base, space.ground(field.surface(camp.west, camp.north))) < 3.1)
                        return "elevated-camp-furnishing-without-native-support";
            if (record.landmark)
                for (int team = 0; team < team_count; ++team)
                    for (const auto lane : {Lane::Ramp, Lane::Graveyard}) {
                        const auto path = approach(team, lane);
                        for (std::size_t leg = 1; leg < path.size(); ++leg) {
                            const auto a = space.ground(path[leg - 1].native(space));
                            const auto b = space.ground(path[leg].native(space));
                            const int count = std::max(1, static_cast<int>(std::ceil(space.dist(a, b) / 1.5)));
                            for (int i = 0; i <= count; ++i)
                                if (space.dist(base, space.interpolate(a, b, double(i) / count)) < record.radius + .9)
                                    return "adapted-route-footprint";
                        }
                    }
            if (!record.landmark)
                for (int i = -1; i < 8; ++i) {
                    const double angle = i * std::numbers::pi / 4.;
                    const auto sample = i < 0 ? point : space.offset(point, record.radius * std::cos(angle), 0.,
                                                                     record.radius * std::sin(angle));
                    const auto uv = space.fermi(sample);
                    if (trail_at(uv[0], uv[1]) > .10)
                        return "authored-route-clearance";
                }
            return nullptr;
        }();
        if (reason) {
            decisions.push_back({record.source_id, reason, std::numeric_limits<std::size_t>::max()});
            continue;
        }
        // Keep the fitted horizontal origin. A small buried footing is allowed;
        // never translate an origin to hide a terrain or adapted-room conflict.
        const auto up = space.frame(point).up;
        double low = 0.;
        for (int i = 0; i < 8; ++i) {
            const double angle = i * std::numbers::pi / 4.;
            const auto rim = field.terrain.surface(space.offset(point, record.radius * .65 * std::cos(angle), 0.,
                                                                 record.radius * .65 * std::sin(angle)));
            low = std::min(low, space.dot(space.log(point, rim), up));
        }
        const bool crane = visual == "crane";
        if (!crane && low < (record.landmark ? -4.5 : -1.0)) {
            decisions.push_back({record.source_id, "steep-bank-footing", std::numeric_limits<std::size_t>::max()});
            continue;
        }
        const bool tent = visual == "moon_camp_tent" || visual == "ember_camp_tent";
        const auto foot = space.offset(point, 0., (crane || tent) ? record.source_ground_delta : std::min(-.06, low + .12), 0.);
        const char *name = visual == "crane" ? "Timber hoist" : visual == "moon_gazebo" ? "Surveyed woodland gazebo" :
                           visual == "moon_camp_tent" || visual == "ember_camp_tent" ? "Surveyed camp tent" :
                           visual == "logging_machine" ? "Surveyed logging machine" : "Surveyed field furnishing";
        decisions.push_back({record.source_id, "placed", field.props.size()});
        field.props.push_back({"gulch:" + std::string(visual), name, foot, record.yaw, record.scale});
        if (crane)
            for (const double x : {-2.3, 2.3})
                for (const double z : {-2.4, 2.4}) {
                    const auto top = space.offset(foot, x * record.scale, .22 * record.scale, z * record.scale, record.yaw);
                    const auto ground = field.terrain.surface(top);
                    const double height = space.height(top) - space.height(ground);
                    if (height > .30 && height <= 40.)
                        field.props.push_back({"gulch:crane_pier", "Native bank footing under surveyed hoist",
                                               ground, record.yaw, height / 20.});
                }
    }
    return decisions;
}
}
