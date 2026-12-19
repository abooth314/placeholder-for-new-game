#pragma once
#include "modes/saltwake/battlefield.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

namespace curved::saltwake {
inline void write_layout_report(const Battlefield &field,const std::filesystem::path &path) {
    using J=nlohmann::json;
    struct Anchor {const char *name;double north,west,up;h3::Vec native;};
    const auto prop=[&](std::string_view base) {
        const auto found=std::ranges::find(field.props,base,&PropPlacement::visual);
        if(found==field.props.end())throw std::runtime_error("Missing survey landmark");return found->position;
    };
    const std::array anchors{
        Anchor{"Workshop banner",776.229,-804.283,6.45052,field.nodes[Workshop].flag},
        Anchor{"Docks banner",726.385,-360.205,17.8153,field.nodes[Docks].flag},
        Anchor{"Hangar banner",807.78,-1000.07,132.381,field.nodes[Hangar].flag},
        Anchor{"Quarry banner",251.016,-1159.32,17.2376,field.nodes[Quarry].flag},
        Anchor{"Refinery banner",1269.5,-400.809,37.6253,field.nodes[Refinery].flag},
        Anchor{"Alliance headquarters",255.05339,-831.92904,48.9162,prop("saltwake:pearl_works")},
        Anchor{"Horde headquarters",1319.38932,-765.0306,48.04024,prop("saltwake:cinder_works")},
        Anchor{"Lighthouse",1045.04948,-219.51497,26.90782,prop("saltwake:fog_siren")}};
    const auto &space=field.terrain.space();J pairs=J::array();double maximum=0.;
    for(std::size_t a=0;a<anchors.size();++a)for(std::size_t b=a+1;b<anchors.size();++b) {
        const auto &p=anchors[a],&q=anchors[b];
        const double source=std::hypot(p.north-q.north,p.west-q.west),expected=source*metres_per_source_unit;
        const double actual=space.dist(space.ground(p.native),space.ground(q.native));
        const double error=std::abs(actual/expected-1.);maximum=std::max(maximum,error);
        pairs.push_back({{"from",p.name},{"to",q.name},{"source_plan_units",source},{"scaled_source_m",expected},
            {"native_ground_geodesic_m",actual},{"relative_error_percent",100.*error}});
    }
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path)<<J{{"mode",session},{"display_name",title},{"source_build","12.1.5.70783"},
        {"uniform_metres_per_source_unit",metres_per_source_unit},{"curvature_radius_m",space.radius()},
        {"metric","Native H2 ground geodesics, not Fermi subtraction or induced terrain walking lengths"},
        {"anchors",anchors.size()},{"pairs",pairs},{"maximum_relative_error_percent",maximum*100.},
        {"within_one_percent",maximum<.01}}.dump(2)<<'\n';
    if(maximum>=.01)throw std::runtime_error("Landmark spacing differs by more than one percent");
}
} // namespace curved::saltwake
