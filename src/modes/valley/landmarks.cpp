#include "modes/valley/battlefield.hpp"
#include "modes/valley/landform.hpp"
#include <cmath>
#include <numbers>

namespace curved::valley {

h3::Vec Battlefield::passage_point(const Passage &passage, double north, double east_offset) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.surface(terrain.space().from_fermi(passage_section(passage, north).east + east_offset, north));
}

h3::Vec Battlefield::landmark_point(const Passage &passage) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return passage_point(passage, passage.station, passage.landmark_offset);
}

PassageMetrics Battlefield::measure_passage(const Passage &passage) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space = terrain.space();
    const double start = passage.knots.front().north, end = passage.knots.back().north;
    const auto panels = static_cast<unsigned>(std::ceil((end - start) * 4));
    auto previous = passage_point(passage, start);
    PassageMetrics result;
    for (unsigned i = 1; i <= panels; ++i) {
        const double north = std::lerp(start, end, static_cast<double>(i) / panels);
        const auto point = passage_point(passage, north);
        const double run = space.dist(space.ground(previous), space.ground(point));
        result.distance += space.dist(previous, point);
        result.max_grade = std::max(result.max_grade, std::abs(space.height(point) - space.height(previous)) / run);
        result.road_separation = std::max(result.road_separation, std::abs(space.fermi(point)[0] - road_center(north)));
        result.walkable &= terrain.legal(point);
        previous = point;
    }
    return result;
}

void Battlefield::place_landmarks() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    constexpr double pi = std::numbers::pi;
    const auto &space = terrain.space();
    const auto heading = [&](const Passage &passage, double north) {
        const auto base = space.ground(passage_point(passage, north));
        const auto forward = space.log(base, space.ground(passage_point(passage, north + 1.)));
        const auto axes = space.frame(base);
        return std::atan2(space.dot(forward, axes.east), space.dot(forward, axes.north));
    };
    for (const auto &passage : passages()) {
        const auto origin = landmark_point(passage);
        const auto yaw = heading(passage, passage.station);
        const auto add = [&](const char *visual, std::string_view name, double east = 0., double north = 0.,
                             double facing = 0., double scale = 1., int faction = -1) {
            const auto base = space.offset(origin, east, 0, north, yaw);
            props.push_back({visual, std::string(name), terrain.surface(base), yaw + facing, scale, faction});
        };
        switch (passage.landmark) {
        case Landmark::Postern:
            add("valley:cinderhold_postern", passage.name, 0, 0, pi, 1., 1);
            add("valley:supply_sled", "Postern supplies", -8.6, -3.1, .37, .9);
            for (const double side : {-1., 1.}) {
                add("valley:split_rail", "Postern stockade", side * 7.2, 2.6, .17 * side);
                add("valley:drystone_wall", "Postern retaining wall", side * 8.3, -5.1, pi * .5);
            }
            break;
        case Landmark::WinterCamp:
            add("valley:winter_pavilion", "Emberpine west shelter", -11.1, 4.5, pi * .42, 1.18);
            add("valley:winter_pavilion", "Emberpine east shelter", 12.2, -6.7, -pi * .36, 1.1);
            add("valley:winter_pavilion", "Emberpine supply tent", 12.5, 8.7, -pi * .55, .92);
            add("valley:camp_hearth", passage.name, -8.2, -3.8);
            add("valley:supply_sled", "Emberpine firewood", -14.2, -7.8, -.5);
            add("valley:split_rail", "Emberpine windbreak", 16.1, 1.5, pi * .45, 1.18);
            add("valley:split_rail", "Emberpine windbreak", -15.4, 2.4, pi * .62, 1.13);
            break;
        case Landmark::FrostglassGrotto:
            add("valley:frostglass_grotto", passage.name);
            for (const double side : {-1., 1.}) {
                add("valley:granite_ledge", "Frostglass fractured rock", side * 10.5, side * 8.3, .4 * side, 1.2);
                add("valley:scree", "Frostglass ice-crusted stones", side * 8.1, -side * 15.3, .8 * side, .85);
            }
            break;
        case Landmark::MirrorTarn:
            add("valley:tarn_overlook", "Mirror Tarn overlook");
            add("valley:scree", "Mirror Tarn shore stones", -2.2, 6.2, .48, .72);
            add("core:bank_rushes", "Tarn shore reeds", -5.8, -3.2, .29, 1.32);
            add("core:bank_rushes", "Tarn shore reeds", -6.3, 7.7, -.78, 1.15);
            break;
        case Landmark::StonewakeRuins:
            add("valley:stonewake_court", passage.name);
            add("core:stepping_ruin", "Stonewake fallen curtain wall", 16.7, 4.8, 1.26, 1.18);
            add("core:stepping_ruin", "Stonewake foundations", -16.3, 9.1, -.36, 1.08);
            add("core:spooky_grave_cross", "Stonewake memorial", 7.7, -6.8, -.15);
            add("valley:drystone_wall", "Stonewake outer wall", 11.6, -15.4, -.28, 1.23);
            break;
        case Landmark::Watergate:
            add("valley:northwatch_watergate", passage.name, 0, 0, 0, 1., 0);
            add("valley:drystone_wall", "Watergate retaining wall", -8.4, 2.9, pi * .45, 1.28);
            add("core:stepping_ruin", "Broken aqueduct footing", 8.2, -6.7, .39, .82);
            add("valley:supply_sled", "Aqueduct supplies", 7.8, 13.2, -.25, .80);
            break;
        }
        for (const double north : {passage.knots.front().north + 14., passage.knots.back().north - 14.}) {
            const auto lane = passage_point(passage, north);
            const double outside = std::copysign(1., space.fermi(lane)[0] - road_center(north));
            const auto sign = space.offset(lane, outside * (passage.half_width + 1.9), 0, 0, heading(passage, north));
            props.push_back({"valley:waypost", "Trail to " + std::string(passage.name), terrain.surface(sign),
                             heading(passage, north), 1.22});
        }
    }
}

} // namespace curved::valley
