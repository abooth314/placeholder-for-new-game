#pragma once
#include "modes/saltwake/match.hpp"
#include "modes/saltwake/map_view.hpp"
#include <fstream>
#include <nlohmann/json.hpp>

namespace curved::saltwake {
inline void write_placement_report(const Catalog &catalog,const Battlefield &field,const std::filesystem::path &controls,const std::filesystem::path &output) {
    using J=nlohmann::json;J source;{std::ifstream stream(controls);stream>>source;}
    const auto &space=field.terrain.space();J rows=J::array();unsigned mismatches=0;
    std::vector<h3::Vec> native_points;std::vector<std::array<double,3>> source_points;std::vector<std::string> labels;
    const auto source_point=[&](const J &row){const auto p=row.at("source_xyz").get<std::array<double,3>>();return space.from_fermi((-p[1]-800)*metres_per_source_unit,(p[0]-800)*metres_per_source_unit,p[2]*metres_per_source_unit);};
    const auto site=[&](std::string_view id)->const J &{for(const auto &r:source["sites"])if(r["id"]==id)return r;throw std::runtime_error("Missing source site control");};
    const auto spawn=[&](std::string_view slot)->const J &{for(const auto &r:source["historical_spawns"])if(r["slot"]==slot)return r;throw std::runtime_error("Missing source spawn control");};
    const auto compare=[&](std::string_view name,const J &expected,h3::Vec actual) {
        const auto target=source_point(expected);const double error=space.dist(space.ground(actual),space.ground(target));
        native_points.push_back(actual);source_points.push_back(expected.at("source_xyz").get<std::array<double,3>>());labels.emplace_back(name);
        const auto p=space.fermi(actual);const std::array actual_source{p[1]/metres_per_source_unit+800,-p[0]/metres_per_source_unit-800,p[2]/metres_per_source_unit};
        const auto &assignment=source["ui_map_assignment"];
        const double nmax=std::stod(assignment["Region_3"].get<std::string>()),nmin=std::stod(assignment["Region_0"].get<std::string>());
        const double wmax=std::stod(assignment["Region_4"].get<std::string>()),wmin=std::stod(assignment["Region_1"].get<std::string>());
        rows.push_back({{"label",name},{"source_id",expected["id"]},{"source_ids",expected["source_ids"]},
            {"expected_source_xyz",expected["source_xyz"]},{"actual_source_xyz",actual_source},{"actual_native_fermi",p},
            {"paper_uv",{(wmax-actual_source[1])/(wmax-wmin),(nmax-actual_source[0])/(nmax-nmin)}},
            {"native_atlas_xy",field.terrain.overview_coordinates(actual)},{"ground_error_m",error},{"within_025m",error<.25}});
        if(error>=.25)++mismatches;
    };
    compare("Alliance headquarters",site("site.alliance-keep"),field.keeps[0].headquarters);
    compare("Horde headquarters",site("site.horde-keep"),field.keeps[1].headquarters);
    for(const auto pair:{std::pair{"site.lighthouse","saltwake:fog_siren"},std::pair{"site.goblin-bridge","saltwake:tidal_span"}}) {
        const auto it=std::ranges::find(field.props,pair.second,&PropPlacement::visual);
        if(it==field.props.end())throw std::runtime_error("Missing coastal distance control");
        compare(pair.first,site(pair.first),it->position);
    }
    const auto dock=std::ranges::find(field.props,"saltwake:docks_major_complex",&PropPlacement::visual);
    if(dock==field.props.end())throw std::runtime_error("Missing source-positioned Docks pier complex");
    compare("Docks pier complex",site("site.docks"),dock->position);
    constexpr std::array site_ids{"site.workshop","site.docks","site.hangar","site.refinery","site.quarry-ship"};
    for(unsigned i=0;i<site_ids.size();++i) {
        // The Docks root includes the dock network; its ship is a separately
        // recentered authored subassembly, so report that adaptation explicitly.
        if(i!=1)compare(std::string(node_plan[i<3?i:i==3?Refinery:Quarry].name)+" building",site(site_ids[i]),field.landmarks[i]);
    }
    constexpr std::array banner_slots{"BG_IC_GO_WORKSHOP_BANNER","BG_IC_GO_DOCKS_BANNER","BG_IC_GO_HANGAR_BANNER","BG_IC_GO_QUARRY_BANNER","BG_IC_GO_REFINERY_BANNER","BG_IC_GO_ALLIANCE_BANNER","BG_IC_GO_HORDE_BANNER"};
    for(unsigned i=0;i<NodeCount;++i)compare(std::string(node_plan[i].name)+" banner",spawn(banner_slots[i]),field.nodes[i].flag);
    constexpr std::array grave_sites{"site.alliance-graveyard","site.horde-graveyard","site.workshop-graveyard","site.docks-graveyard","site.hangar-graveyard","site.alliance-fallback-graveyard","site.horde-fallback-graveyard"};
    const std::array grave_points{field.keeps[0].grave,field.keeps[1].grave,field.nodes[Workshop].grave,field.nodes[Docks].grave,field.nodes[Hangar].grave,field.keeps[0].fallback,field.keeps[1].fallback};
    for(unsigned i=0;i<grave_sites.size();++i)compare(grave_sites[i],site(grave_sites[i]),grave_points[i]);
    constexpr std::array bomb_slots{"BG_IC_GO_HUGE_SEAFORIUM_BOMBS_A_1","BG_IC_GO_HUGE_SEAFORIUM_BOMBS_A_2","BG_IC_GO_HUGE_SEAFORIUM_BOMBS_H_1","BG_IC_GO_HUGE_SEAFORIUM_BOMBS_H_2"};
    for(unsigned i=0;i<bomb_slots.size();++i)compare(bomb_slots[i],spawn(bomb_slots[i]),field.supplies[3+i].point);
    Rules rules;rules.population_cap=40;rules.preparation=1;Match match(catalog,field,rules);match.world().ai=false;
    compare("Alliance commander",spawn("BG_IC_NPC_HIGH_COMMANDER_HALFORD_WYRMBANE"),match.world().inspect(match.commander(0))->position);
    compare("Horde commander",spawn("BG_IC_NPC_OVERLORD_AGMAR"),match.world().inspect(match.commander(1))->position);
    J distances=J::array();double maximum_ratio_error=0.;
    for(unsigned a=0;a<native_points.size();++a)for(unsigned b=a+1;b<native_points.size();++b) {
        const auto &p=source_points[a],&q=source_points[b];
        const double reference=std::hypot(p[0]-q[0],p[1]-q[1])*metres_per_source_unit;
        if(reference<.25)continue; // Coincident controls have no useful ratio.
        const double actual=space.dist(space.ground(native_points[a]),space.ground(native_points[b]));
        const double error=std::abs(actual/reference-1.);maximum_ratio_error=std::max(maximum_ratio_error,error);
        distances.push_back({{"from",labels[a]},{"to",labels[b]},{"scaled_source_plan_m",reference},{"native_ground_geodesic_m",actual},{"relative_error_percent",error*100.}});
    }
    J team_rows=J::array();bool team_bindings=true;
    constexpr std::array faction_ids{"saltwake:alliance","saltwake:horde"};
    for(unsigned t=0;t<teams;++t) {
        J roster=J::array();bool roster_correct=true;
        for(unsigned i=0;i<fighters;++i)if(const auto *actor=match.world().inspect(match.fighter(t,i))) {
            const auto p=space.fermi(actor->position);roster.push_back({{"slot",i},{"faction",actor->faction},{"native_fermi",p}});
            roster_correct&=actor->faction==int(t)&&(t?p[1]>60:p[1]<-60);
        } else roster_correct=false;
        const auto *commander=match.world().inspect(match.commander(t));
        const bool correct=catalog.factions[t].id==faction_ids[t]&&match.nodes()[WestGrave+t].owner==int(t)&&commander&&commander->faction==int(t)&&roster_correct;
        team_bindings&=correct;
        team_rows.push_back({{"team",t},{"faction_id",catalog.factions[t].id},{"name",catalog.factions[t].name},{"color",catalog.factions[t].color},
            {"keep_node_owner",match.nodes()[WestGrave+t].owner},{"commander_faction",commander?commander->faction:-1},{"roster",roster},{"bindings_correct",correct}});
    }
    const auto center=space.from_fermi(0,0);const auto origin=field.terrain.overview_coordinates(center),north=field.terrain.overview_coordinates(space.from_fermi(0,1)),east=field.terrain.overview_coordinates(space.from_fermi(1,0));
    const auto map_center=map_coordinates(field.terrain,center),map_north=map_coordinates(field.terrain,space.from_fermi(0,1)),map_east=map_coordinates(field.terrain,space.from_fermi(1,0));
    const bool north_up=north[1]>origin[1]&&east[0]>origin[0]&&map_north[1]<map_center[1]&&map_east[0]>map_center[0];
    const auto crop=map_texture_crop(field.terrain);double raster_error=0.;
    for(const auto point:native_points) {
        const auto uv=atlas_uv(field.terrain,point),expected=map_coordinates(field.terrain,point);
        const std::array observed{(uv[0]-crop[0][0])/(crop[1][0]-crop[0][0]),(uv[1]-crop[0][1])/(crop[1][1]-crop[0][1])};
        raster_error=std::max(raster_error,std::hypot(observed[0]-expected[0],observed[1]-expected[1]));
    }
    // This audit owns the native fallback's team/home binding. Scripted and
    // learned controllers own their own commands and do not set tactical_order.
    match.world().set_actor_control_source({});
    match.world().ai=true;match.watch();
    // Allow ordinary support settling and the first periodic native order.
    // Airborne actors correctly defer tactical decisions on their opening tick.
    for(unsigned i=0;i<30;++i)match.step();
    J ai=J::array();bool ai_home=true;
    for(unsigned t=0;t<teams;++t)for(unsigned i=0;i<fighters;++i) {
        const auto *actor=match.world().inspect(match.fighter(t,i));const bool correct=actor&&actor->tactical_order&&space.dist(actor->tactical_order->destination,field.keeps[t].sally_in)<.05;
        ai_home&=correct;ai.push_back({{"team",t},{"slot",i},{"home_exit_correct",correct},
            {"airborne",actor&&actor->airborne},{"ai",actor&&actor->ai},
            {"external_controls",actor&&match.world().externally_controlled(actor->handle)},
            {"position",actor?space.fermi(actor->position):std::array<double,3>{}},
            {"order",actor&&actor->tactical_order?space.fermi(actor->tactical_order->destination):std::array<double,3>{}}});
    }
    std::filesystem::create_directories(output.parent_path());
    std::ofstream(output)<<J{{"mode",session},{"source_build","12.1.5.70783"},{"queue_id",source["queue_id"]},{"map_id",628},
        {"rows",rows},{"mismatches",mismatches},{"teams",team_rows},{"team_bindings_correct",team_bindings},{"north_up_east_right",north_up},
        {"maximum_map_marker_raster_error_normalized",raster_error},{"main_island_map_half_extent_m",map_half_extent},
        {"distance_pairs",distances},{"maximum_distance_ratio_error_percent",maximum_ratio_error*100.},{"distance_ratios_within_one_percent",maximum_ratio_error<.01},
        {"distance_metric","Native H2 ground geodesics against a yard-calibrated source plan. Hills, stairs and routed walking lengths are separate."},
        {"ai_ownership_contract","home=keeps[t], enemy=keeps[1-t]; keep marker owner and resurrection node use the same team index"},
        {"ai_opening_home_exit_checked",ai_home},{"ai_opening_orders",ai},
        {"ai_opening_controller","Native fallback fixture with external scripted controls disabled; does not qualify Lua or learned objective choices."},
        {"qualification","WMO origins/client labels are pinned authored evidence. Banner/grave anchors are explicitly qualified historical server implementation coordinates. Heights/support and roster-grid offsets are native adaptations."}}.dump(2)<<'\n';
    if(mismatches||!team_bindings||!north_up||!ai_home||maximum_ratio_error>=.01||raster_error>1e-10)throw std::runtime_error("Faction, projection, spacing or AI home binding audit failed");
}
}
