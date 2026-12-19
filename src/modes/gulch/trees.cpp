#include "modes/gulch/trees.hpp"
#include "modes/gulch/battlefield.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <string_view>

namespace curved::gulch {
namespace {
#include "tree_placements.inc"
bool replaced_visual(std::string_view id) {
    constexpr std::array ids{"gulch:wood_0", "gulch:wood_1", "gulch:wood_2", "gulch:ancient_tree",
                             "gulch:violet_tree", "gulch:gold_acacia", "gulch:stump_0", "gulch:stump_1", "gulch:snag",
                             "gulch:hollow_trunk"};
    return std::ranges::find(ids, id) != ids.end();
}
} // namespace

std::span<const ReferenceTree> reference_tree_layout() { return layout; }

std::vector<TreeDecision> place_reference_trees(Battlefield &field) {
    const auto &space = field.terrain.space();
    for (auto &prop : field.props)
        if (replaced_visual(prop.visual))
            prop.enabled = false;
    std::vector<TreeDecision> decisions;
    decisions.reserve(std::size(layout));
    const auto clearance = [&](const ReferenceTree &record, h3::Vec point) -> const char * {
        const auto base = space.ground(point);
        const double radius = record.trunk_radius + .45;
        if (!field.terrain.within_boundary(point))
            return "outside-native-boundary";
        for (int team = 0; team < team_count; ++team) {
            const auto local = field.hall_coordinates(team, point);
            if (local[0] > -25. - radius && local[0] < 17. + radius &&
                local[2] > -16. - radius && local[2] < 20. + radius)
                return "hall-footprint";
            if (space.dist(base, space.ground(field.yards[team])) < 9. + radius)
                return "resurrection-corridor";
        }
        for (const auto pickup : field.pickups)
            if (space.dist(base, space.ground(pickup)) < 6.1 + radius)
                return "pickup-or-hut-clearance";
        for (const auto &prop : field.props)
            if (prop.enabled && (prop.name == "Surveyed woodland gazebo" || prop.name == "Surveyed camp tent" ||
                                 prop.name == "Timber hoist" || prop.name == "Surveyed logging machine") &&
                space.dist(base, space.ground(prop.position)) < radius +
                    (prop.name == "Surveyed woodland gazebo" ? 7. : prop.name == "Timber hoist" ? 5. * prop.scale : 3.2 * prop.scale))
                return "surveyed-landmark-clearance";
        for (int i = -1; i < 12; ++i) {
            const double angle = i * std::numbers::pi / 6.;
            const auto sample = i < 0 ? point : space.offset(point, radius * std::cos(angle), 0., radius * std::sin(angle));
            const auto uv = space.fermi(sample);
            if (trail_at(uv[0], uv[1]) > .10)
                return "authored-route-clearance";
        }
        return nullptr;
    };
    for (const auto &record : layout) {
        const auto point = field.surface(record.west, record.north);
        if (const auto reason = clearance(record, point)) {
            decisions.push_back({record.source_id, reason, std::numeric_limits<std::size_t>::max()});
            continue;
        }
        // Settle the root footprint downhill. The chart fit can put a source
        // tree onto a prototype cliff; omit those instead of hanging roots in
        // space or shifting the surveyed origin to another patch of ground.
        const bool hollow = std::string_view(record.visual) == "hollow_trunk";
        const auto up = space.frame(point).up;
        double footing = -.20 * record.scale;
        const double root_radius = record.trunk_radius * (record.stump ? 1.6 : 3.1);
        for (int i = 0; !hollow && i < 16; ++i) {
            const double angle = i * std::numbers::pi / 8.;
            const auto sample = space.offset(point, root_radius * std::cos(angle), 0.,
                                              root_radius * std::sin(angle));
            const auto ground = field.terrain.surface(sample);
            footing = std::min(footing, space.dot(space.log(point, ground), up));
        }
        if (footing < -3. * record.scale) {
            decisions.push_back({record.source_id, "steep-bank-footing", std::numeric_limits<std::size_t>::max()});
            continue;
        }
        if (hollow)
            footing = record.source_ground_delta;
        const auto foot = space.offset(point, 0., footing, 0.);
        const char *name = hollow ? "Surveyed hollow felled trunk" : record.stump ? "Surveyed field stump" : "Surveyed woodland tree";
        decisions.push_back({record.source_id, "placed", field.props.size()});
        field.props.push_back({std::string("gulch:") + record.visual, name, foot, record.yaw, record.scale});
    }
    return decisions;
}
} // namespace curved::gulch
