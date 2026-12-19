#include "assets/mesh.hpp"
#include "modes/stormglass/battlefield.hpp"
#include "world/structure.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace curved;
namespace fs=std::filesystem;
void require(bool pass,const char *message) { if(!pass)throw std::runtime_error(message); }
using PointKey=std::array<std::int64_t,3>;
using EdgeKey=std::array<PointKey,2>;
using FaceKey=std::array<PointKey,3>;
PointKey key(const std::array<float,3> &v) {return {std::llround(v[0]*100000.),std::llround(v[1]*100000.),std::llround(v[2]*100000.)};}
void closed_skin(const VisualRecipe &recipe,std::optional<double> open_rim={}) {
    std::set<FaceKey> faces;std::map<EdgeKey,int> edges;
    // The evaluator adaptively subdivides large faces and can introduce
    // collinear T-junctions. Inspect the authored surface edges before that
    // tessellation; evaluate_mesh and real renders are checked separately.
    for(const auto &p:recipe.parts)if(p.primitive==Primitive::Triangle&&!p.collision_only) {
        FaceKey face{key(p.center),key(p.end),key(p.tip)};std::sort(face.begin(),face.end());
        // Check unique geometric faces, independently of normals/colors/order.
        if(face[0]==face[1]||face[1]==face[2]||!faces.insert(face).second)continue;
        for(int e=0;e<3;++e) {EdgeKey edge{face[e],face[(e+1)%3]};std::sort(edge.begin(),edge.end());++edges[edge];}
    }
    require(!faces.empty(),"Seam check needs real visible faces");
    for(const auto &[edge,count]:edges)if(count!=2) {
        const bool rim=count==1&&open_rim&&std::abs(edge[0][1]/100000.-*open_rim)<.00003&&std::abs(edge[1][1]/100000.-*open_rim)<.00003;
        if(!rim) {std::cerr<<recipe.id<<" open/nonmanifold edge incidence "<<count<<" at "<<edge[0][0]/100000.<<' '<<edge[0][1]/100000.<<' '<<edge[0][2]/100000.<<'\n';throw std::runtime_error("Native authored skin has an unintended open seam");}
    }
}
nlohmann::json section(const std::vector<Vertex> &mesh,double height,double scale) {
    std::array<double,3> low{1e20,1e20,1e20},high{-1e20,-1e20,-1e20};int hits=0;
    for(std::size_t i=0;i+2<mesh.size();i+=3)for(int e=0;e<3;++e) {
        const auto &p=mesh[i+e],&q=mesh[i+(e+1)%3];const double py=p.y*scale,qy=q.y*scale;
        if(!((py<=height&&qy>height)||(qy<=height&&py>height)))continue;
        const double t=(height-py)/(qy-py);
        const std::array value{std::lerp(p.x*scale,q.x*scale,t),height,std::lerp(p.z*scale,q.z*scale,t)};
        for(int axis=0;axis<3;++axis){low[axis]=std::min(low[axis],value[axis]);high[axis]=std::max(high[axis],value[axis]);}++hits;
    }
    return hits?nlohmann::json{{"height_m",height},{"minimum",low},{"maximum",high},{"intersections",hits}}:nlohmann::json{{"height_m",height},{"intersections",0}};
}
int main(int argc,char **argv) {
    try {
        const auto root=argc>1?fs::path(argv[1]):fs::current_path();
        const auto output=argc>2?fs::path(argv[2]):root/"out/stormglass-validation";
        const auto scratch=output/"recipe-fixture";
        fs::create_directories(scratch);
        std::ofstream(scratch/"pack.json")<<R"({"schema":1,"api":1,"id":"shelltest","dependencies":["core"],"replace":false,"files":["shell.json"]})";
        const auto write=[&](bool solid) {
            std::ofstream(scratch/"shell.json")<<R"({"schema":1,"visuals":[{"id":"shelltest:wall","parts":[{"primitive":"box","center":[0,1,0],"size":[2,2,2],"color":[0.5,0.5,0.5],"solid":)"
                <<(solid?"true":"false")<<R"(,"walkable":true,"collision_only":true}]}]})";
        };
        write(true);
        auto catalog=load_catalog(root/"assets",{},scratch);
        const auto &hidden=catalog.visuals.at("shelltest:wall");
        require(evaluate_mesh(hidden).empty(),"Collision-only wall contributes no render vertices");
        WorldObject object;const h3::Space space(256.);
        object.position=space.from_fermi(0.,0.,4.);object.scale=1.;
        object.colliders=recipe_colliders(hidden,1.);
        object.walk_surfaces=recipe_walk_surfaces(hidden,1.);
        require(object.colliders.size()==1&&object.walk_surfaces.size()==1,"Collision-only wall retains collider and paving");
        require(object_body_overlap(object,space,space.offset(object.position,0.,.2,0.),.58,1.9,true),"Native body still hits hidden wall collider");
        const auto support=structure_supports(object,space,object.position);
        require(support.size()==1&&std::abs(space.height(support[0])-6.)<1e-6,"Native ray still finds hidden wall's top support");
        write(false);bool rejected=false;
        try { (void)load_catalog(root/"assets",{},scratch); }catch(const std::exception &e) { rejected=std::string_view(e.what()).find("collision_only requires")!=std::string_view::npos; }
        require(rejected,"Non-solid collision-only recipe is rejected transactionally");
        write(true);
        auto mode=load_catalog(root/"assets",{},root/"src/modes/stormglass/content",stormglass::session_id);
        const stormglass::Battlefield field(mode);
        std::size_t closed_rocks=0;
        for(const auto &[id,recipe]:mode.visuals) {
            if(id.starts_with("stormglass:floater_")||id.starts_with("stormglass:overhang_")||id.starts_with("stormglass:rock_")) {closed_skin(recipe);++closed_rocks;}
            if(id.starts_with("stormglass:rift_"))require(recipe_colliders(recipe,1.).empty()&&recipe_walk_surfaces(recipe,1.).empty(),"Scenery effects do not create native collision/support");
        }
        const auto &start_rock=mode.visuals.at("stormglass:launch_deck");
        closed_skin(start_rock);
        require(!recipe_walk_surfaces(start_rock,stormglass::building_recipe_scale).empty(),
                "Start rock keeps native walking support under its visible skin");
        const auto &particles=mode.visuals.at("stormglass:rift_particles");
        require(std::none_of(particles.parts.begin(),particles.parts.end(),[](const auto &p){return p.primitive==Primitive::Beam;}),"Floating particles must not regress to lightning beams");
        for(std::size_t i=0;i<field.bridges.size();++i)for(double side:{-1.,1.}) {
            const auto &bridge=field.bridges[i];const double py=side*(bridge.half_length-18.2)*bridge.pitch;
            const auto &recipe=mode.visuals.at(std::string("stormglass:")+stormglass::spans[i].id);auto pod=recipe;pod.parts.clear();
            for(const auto &p:recipe.parts)if(p.primitive==Primitive::Triangle) {
                const double high=std::max({p.center[1],p.end[1],p.tip[1]})*stormglass::building_recipe_scale;
                if(high<=py-2.99&&side*p.center[2]>0&&side*p.end[2]>0&&side*p.tip[2]>0)pod.parts.push_back(p);
            }
            closed_skin(pod,(py-3.)/stormglass::building_recipe_scale);
        }
        std::cout<<"Verified closed authored skins for "<<closed_rocks<<" rock recipes and four bridge pendants; effect families remain non-colliding\n";
        std::size_t vertices=0,recipes=0;
        nlohmann::json bounds=nlohmann::json::object();
        for(const auto &[id,recipe]:mode.visuals)if(id.starts_with("stormglass:")) {
            require(recipe.parts.size()<=640,"Stormglass recipe exceeds part budget");
            const auto mesh=evaluate_mesh(recipe);require(!mesh.empty(),"Mode recipe must retain visible authored art");
            require(mesh.size()<=120000,"Mode mesh exceeds bounded per-recipe upload budget");
            std::array<float,3> low{1e20f,1e20f,1e20f},high{-1e20f,-1e20f,-1e20f};
            for(const auto &v:mesh) {
                const std::array p{v.x,v.y,v.z};
                for(int axis=0;axis<3;++axis) { low[axis]=std::min(low[axis],p[axis]);high[axis]=std::max(high[axis],p[axis]); }
            }
            bounds[id]={{"recipe_local_min",low},{"recipe_local_max",high},{"parts",recipe.parts.size()},{"vertices",mesh.size()}};
            vertices+=mesh.size();++recipes;
            std::cout<<id<<" parts "<<recipe.parts.size()<<" vertices "<<mesh.size()<<'\n';
        }
        std::ofstream(output/"recipe-bounds.json")
            <<nlohmann::json{{"coordinate_class","Physical recipe-local metres before instance scale; X east, Y up, Z forward"},
                             {"visuals",bounds},{"total_vertices",vertices},{"recipes",recipes}}.dump(2)<<'\n';
        nlohmann::json sections=nlohmann::json::object();
        for(const auto &[name,ids]:std::array{
            std::pair{"mage",std::vector<std::string>{"archive","archive_shell_lower","archive_shell_upper"}},
            std::pair{"draenei",std::vector<std::string>{"shattercourt"}},std::pair{"blood-elf",std::vector<std::string>{"saffron"}}}) {
            std::vector<Vertex> combined;
            for(const auto &id:ids){const auto mesh=evaluate_mesh(mode.visuals.at("stormglass:"+id));combined.insert(combined.end(),mesh.begin(),mesh.end());}
            for(double height:{21.38,23.5,27.,29.5,33.2,37.,41.,43.5,47.,53.,58.,60.1})sections[name].push_back(section(combined,height,stormglass::building_recipe_scale));
        }
        nlohmann::json effects=nlohmann::json::object();
        for(const auto &[id,recipe]:mode.visuals)if(id.starts_with("stormglass:rift_arc")) {
            effects[id]=nlohmann::json::array();
            for(const auto &p:recipe.parts)if(p.primitive==Primitive::Beam)effects[id].push_back({{"start",p.center},{"end",p.end},{"opacity",p.opacity}});
        }
        std::ofstream(output/"native-sections.json")<<nlohmann::json{{"coordinate_class","Evaluated native recipe-local physical metres before H3 placement; not source vertices or a pixel-similarity score"},
            {"profiles",sections},{"effect_strokes",effects},{"closed_rock_recipes",closed_rocks},{"closed_bridge_pendants",4}}.dump(2)<<'\n';
        std::cout<<"Verified collision-only parsing, native contact/support, "<<recipes<<" mode meshes ("<<vertices<<" vertices total), "
                 <<mode.visuals.size()<<" catalog visuals\n";
        return 0;
    }catch(const std::exception &e) { std::cerr<<e.what()<<'\n';return 1; }
}
