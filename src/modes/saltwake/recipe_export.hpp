#pragma once
#include "content/catalog.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
namespace curved::saltwake {
void author_catalog_art(Catalog &catalog);
inline void export_recipes(const Catalog &catalog,const std::filesystem::path &path,const std::filesystem::path &root = {}, bool workshop_only = false) {
    using J=nlohmann::json;
    constexpr std::array primitives{"box","cone","roof","beam","ellipsoid","canopy","leaf","flame","beacon","triangle","gourd"};
    constexpr std::array finishes{"plain","masonry","boards","shingles","weave","mineral","bark","birch","foliage","plain","plain","slate","setts","plain","candle","waterfall","filaments"};
    constexpr std::array materials{"grass","road","mud","water","bridge","rubble","leaves","stone","paving","stairs","wood","furniture","barrel","rail","grave","crypt"};
    constexpr std::array emitters{"","torch","candle","lantern"};
    J out={{"schema",1},{"visuals",J::array()}};
    for(const auto &[id,r]:catalog.visuals)if(id.starts_with("saltwake:") &&
        (!workshop_only || id=="saltwake:copperworks" || id=="saltwake:workshop_access_0")) {
        J rec={{"id",id},{"parts",J::array()}};
        for(const auto &p:r.parts) {
            J part={{"primitive",primitives[unsigned(p.primitive)]},{"center",p.center},{"size",p.size},{"color",p.color},
                {"tint",p.tint},{"motion",p.motion},{"sides",p.sides},{"finish",finishes[unsigned(p.finish)]},
                {"opacity",p.opacity},{"collision_only",p.collision_only},{"solid",p.solid},{"walkable",p.walkable},{"material",materials[unsigned(p.material)]}};
            if(p.primitive==Primitive::Beam||p.primitive==Primitive::Leaf||p.primitive==Primitive::Triangle)part["end"]=p.end;
            if(p.primitive==Primitive::Triangle)part["tip"]=p.tip;
            if(p.latitude_bands!=4)part["latitude_bands"]=p.latitude_bands;
            if(p.primitive==Primitive::Box&&(p.rise_x!=std::array<float,2>{}||p.rise_z!=std::array<float,2>{})) {part["rise_x"]=p.rise_x;part["rise_z"]=p.rise_z;}
            if(p.gable_color)part["gable_color"]=*p.gable_color;
            if(p.gable_finish)part["gable_finish"]=finishes[unsigned(*p.gable_finish)];
            if(p.lining_color)part["lining_color"]=*p.lining_color;
            rec["parts"].push_back(std::move(part));
        }
        if(!r.surfaces.empty()) {rec["surfaces"]=J::array();for(const auto &s:r.surfaces)rec["surfaces"].push_back({{"center",s.center},{"size",s.size},{"rise_x",s.rise_x},{"rise_z",s.rise_z},{"material",materials[unsigned(s.material)]}});}
        if(!r.interiors.empty()){rec["interiors"]=J::array();for(const auto &v:r.interiors)rec["interiors"].push_back({{"center",v.center},{"size",v.size}});}
        if(!r.route_points.empty())rec["route_points"]=r.route_points;
        if(!r.lights.empty()){rec["lights"]=J::array();for(const auto &l:r.lights)rec["lights"].push_back({{"center",l.center},{"color",l.color},{"radius",l.radius},{"intensity",l.intensity},{"flicker",l.flicker},{"emitter",emitters[unsigned(l.emitter)]}});}
        out["visuals"].push_back(std::move(rec));
    }
    if(workshop_only) {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path)<<out.dump(2)<<'\n';return;
    }
    std::vector<std::string> files;
    for(std::size_t first=0;first<out["visuals"].size();first+=64) {
        const auto name=first?"visuals-"+std::to_string(first/64+1)+".json":path.filename().string();
        J chunk={{"schema",1},{"visuals",J::array()}};
        for(std::size_t i=first;i<std::min(first+64,out["visuals"].size());++i)chunk["visuals"].push_back(out["visuals"][i]);
        std::ofstream(path.parent_path()/name)<<chunk.dump(2)<<'\n';files.push_back(name);
    }
    J pack;{std::ifstream stream(path.parent_path()/"pack.json");stream>>pack;}
    std::erase_if(pack["files"].get_ref<J::array_t&>(),[](const J &file){return file.get<std::string>().starts_with("visuals");});
    for(const auto &file:files)pack["files"].push_back(file);
    std::ofstream(path.parent_path()/"pack.json")<<pack.dump(2)<<'\n';
    const auto module_path=path.parent_path()/"modules/landscape.json";
    if(std::filesystem::exists(module_path)) {
        J module;{std::ifstream stream(module_path);stream>>module;}
        auto definitions=module.value("definitions",std::vector<std::string>{});
        std::erase_if(definitions,[](const auto &name){return name.starts_with("landscape/generated-art-");});
        module["definitions"]=definitions;std::ofstream(module_path)<<module.dump(2)<<'\n';
    }
    if(!root.empty())export_landscape_control_files(root);
}
} // namespace curved::saltwake
