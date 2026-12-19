#pragma once
#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/furnishing-survey.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

namespace curved::saltwake {
inline void write_detail_report(const Battlefield &field,const std::filesystem::path &output) {
    using J=nlohmann::json;const auto &space=field.terrain.space();J rows=J::array(),models=J::array(),ships=J::array();
    unsigned placed=0,omitted=0;double maximum_plan_error=0,maximum_floor_adaptation=0;
    for(const auto &row:field.furnishing_audit) {
        const double error=space.dist(space.ground(row.source),space.ground(row.native));
        maximum_plan_error=std::max(maximum_plan_error,error);maximum_floor_adaptation=std::max(maximum_floor_adaptation,std::abs(row.floor_adjustment));
        row.placed?++placed:++omitted;
        rows.push_back({{"id",row.id},{"placed",row.placed},{"source_native_fermi",space.fermi(row.source)},
            {"actual_native_fermi",space.fermi(row.native)},{"plan_error_m",error},{"height_adaptation_m",row.floor_adjustment},{"qualification",row.reason}});
    }
    for(const auto &m:furnishing::models)models.push_back({{"file_data_id",m.id},{"asset",m.asset},{"family",m.family},
        {"uniform_scale_native_size_m",m.size},{"uniform_scale_native_center_m",m.center},{"back_sign",m.back},{"native_authoring_basis",m.basis}});
    for(unsigned t=0;t<teams;++t) {
        J fittings=J::array();const auto parts=ship_art_parts(t);const auto &pose=field.props[field.ships[t]];
        double maximum_offset_error=0;
        for(unsigned i=0;i<parts.size();++i) {
            const auto &part=parts[i];const auto &actual=field.props[field.ship_details[t][i]];
            const auto expected=field.authored_local(pose.position,pose.yaw,part.offset[0],part.offset[1],part.offset[2]);
            const double error=space.dist(actual.position,expected);maximum_offset_error=std::max(maximum_offset_error,error);
            fittings.push_back({{"asset",part.asset},{"local_offset_m",part.offset},{"scale",part.scale},{"local_yaw",part.yaw},{"placement_error_m",error}});
        }
        ships.push_back({{"team",t},{"parts",fittings},{"maximum_offset_error_m",maximum_offset_error}});
    }
    std::filesystem::create_directories(output.parent_path());
    std::ofstream(output)<<J{{"source_build","12.1.5.70783"},{"uniform_source_scale",metres_per_source_unit},{"model_count",models.size()},
        {"static_placed",placed},{"static_omitted_no_nearby_native_floor",omitted},{"maximum_static_plan_error_m",maximum_plan_error},
        {"maximum_static_floor_adaptation_m",maximum_floor_adaptation},{"models",models},{"static_fittings",rows},{"moving_ship_fittings",ships},
        {"horde_aft_crew_floor_m",horde_crew_floor},{"docks_captain_plan_z_m",{-10.4629,-8.1720}},
        {"qualification","Numeric bounds and selected attachment poses only. All art is native procedural. Uniform prop dimensions retained; source floors shifted vertically to native supports, with omitted unsupported poses retained in the survey. Yaw-only instances omit unsupported source tilt. Docks ceiling/door/ramp are native full-size-body access adaptations. Native source-scale furniture is smaller than the native character."}}.dump(2)<<'\n';
    if(maximum_plan_error>1e-5)throw std::runtime_error("Furnishing plan placement changed the uniform source coordinates");
}
}
