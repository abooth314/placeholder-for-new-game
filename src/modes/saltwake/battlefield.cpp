#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/recipe.hpp"
#include "modes/saltwake/ship-survey.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved::saltwake {

Battlefield::Battlefield(Catalog &catalog, std::uint32_t seed) : terrain(evaluate_landscape(catalog, [] { return terrain_recipe(); }), seed, curvature) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    build_keeps(catalog);
    build_landmarks(catalog);
    dress_perimeter(catalog);
    dress_furnishings(catalog);
    for (unsigned team = 0; team < teams; ++team) {
        const auto pose = ship_pose(team, 0.);
        ships[team] = place(team ? "horde_gunship" : "cutter", team ? "Horde Gunship" : "Alliance Gunship", pose.point, pose.yaw, 1., team, true, true);
        for(const auto &part:ship_art_parts(team)) {
            const auto p=authored_local(pose.point,pose.yaw,part.offset[0],part.offset[1],part.offset[2]);
            ship_details[team].push_back(place(part.asset,"Gunship fitting",p,terrain.space().transport_yaw(pose.point,p,pose.yaw+part.yaw),part.scale,team,true,true));
        }
    }
}

h3::Vec Battlefield::surface(Site site) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.surface(authored_point(site[0], site[1]));
}

h3::Vec Battlefield::authored_point(double east, double north, double height) const {
    return authoring_space().from_fermi(east, north, height);
}

h3::Vec Battlefield::authored_local(h3::Vec anchor, double yaw, double x, double y, double z) const {
    return local(anchor, yaw, x * world_scale, y * world_scale, z * world_scale);
}

h3::Vec Battlefield::local(h3::Vec anchor, double yaw, double x, double y, double z) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.space().offset(anchor, x, y, z, yaw);
}

h3::Vec Battlefield::start_slot(unsigned team, unsigned slot) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &keep = keeps.at(team);
    return local(keep.anchor, keep.yaw, (int(slot % 8) - 3.5) * 2.12, .16, 7.0 * world_scale + (slot / 8) * 2.18);
}

ShipPose Battlefield::ship_pose(unsigned team, double elapsed) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto space = authoring_space();
    const auto route = team ? std::span<const std::array<double,3>>(survey::horde_route) : std::span<const std::array<double,3>>(survey::alliance_route);
    const auto at = [&](unsigned i) {
        const auto p = route[i % route.size()];
        const auto chart = source_site(p[0],p[1]);
        return space.from_fermi(chart[0], chart[1], p[2]*.22);
    };
    // Routes use the compressed authoring chart; travel speed stays in
    // physical metres per second when the island is enlarged.
    const double authored_speed=6.5/world_scale;
    double period=10.;
    for(unsigned i=0;i<route.size();++i) period+=std::max(.2,space.dist(at(i),at(i+1))/authored_speed);
    double time=std::fmod(std::max(0.,elapsed),period);
    unsigned i=0;double leg=0.;
    for(;i<route.size();++i) {
        if(i==1) { if(time<10.) return {at(i),heading(space,at(i),at(i+1)),true}; time-=10.; }
        leg=std::max(.2,space.dist(at(i),at(i+1))/authored_speed);if(time<leg)break;time-=leg;
    }
    i=std::min(i,unsigned(route.size()-1));const double t=std::clamp(time/leg,0.,1.);
    // Cubic interpolation is made with native points, with a fixed dock knot.
    const auto a = at(i), b = at(i + 1);
    const auto forward = space.log(a, b);
    const auto back = space.log(b, a);
    const auto prev = at(i + route.size() - 1), next = at(i + 2);
    const auto c = space.exp(a, (i ? forward - space.log(a, prev) : forward) * .15);
    const auto d = space.exp(b, ((i + 1) % route.size() ? back - space.log(b, next) : back) * .15);
    const auto curve = [&](double s) {
        const auto ac = space.interpolate(a, c, s), cd = space.interpolate(c, d, s), db = space.interpolate(d, b, s);
        return space.interpolate(space.interpolate(ac, cd, s), space.interpolate(cd, db, s), s);
    };
    const auto p = curve(t);
    const auto lead = curve(std::min(t + .003, 1.));
    return {p, heading(space, p, lead), false};
}

std::size_t Battlefield::place(std::string_view asset, std::string_view name, h3::Vec p, double yaw,
                               double scale, int team, bool enabled, bool kinematic) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    // Interaction fixtures were authored against a full-size native person.
    const bool fixture = asset == "signal_mast" || asset == "wave_lantern" || asset == "crew_postern" ||
        asset == "powder_charge" || asset == "heavy_charge" || asset == "bomb_depot";
    props.push_back({"saltwake:" + std::string(asset), std::string(name), p, yaw, scale * (fixture ? 1. : world_scale), team, enabled,
                     {}, kinematic});
    return props.size() - 1;
}

} // namespace curved::saltwake
