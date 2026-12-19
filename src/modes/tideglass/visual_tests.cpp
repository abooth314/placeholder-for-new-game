#include "assets/mesh.hpp"
#include "modes/tideglass/battlefield.hpp"
#include "modes/tideglass/buildings.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>

using namespace curved;
namespace fs = std::filesystem;
namespace {
using V = std::array<double, 3>;
V minus(V a, V b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
V cross(V a, V b) { return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]}; }
double dot(V a, V b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
V point(const Vertex &v) { return {v.x,v.y,v.z}; }

// Query the actual rendered triangles, including their primitive expansion.
// Invisible collision helpers cannot make a missing soffit pass this test.
double first_hit(const std::vector<Vertex> &mesh, V origin,V direction) {
    double nearest=std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i+2<mesh.size();i+=3) {
        if(mesh[i].opacity<.9f)continue;
        const V a=point(mesh[i]),e1=minus(point(mesh[i+1]),a),e2=minus(point(mesh[i+2]),a);
        const auto h=cross(direction,e2);const double det=dot(e1,h);
        if(std::abs(det)<1e-9)continue;
        const auto s=minus(origin,a);const double u=dot(s,h)/det;
        if(u<-.00001||u>1.00001)continue;
        const auto q=cross(s,e1);const double v=dot(direction,q)/det;
        if(v<-.00001||u+v>1.00001)continue;
        const double t=dot(e2,q)/det;
        if(t>.00001)nearest=std::min(nearest,t);
    }
    return nearest;
}
double upward_hit(const std::vector<Vertex> &mesh,V origin) {
    return origin[1]+first_hit(mesh,origin,{0,1,0});
}

struct Room { const char *id; double w,d,z,wall,x=0.,floor=0.; };
struct Audit { unsigned rays=0,leaks=0;double worst=0; nlohmann::json examples=nlohmann::json::array(); };
Audit eaves(const VisualRecipe &recipe,const Room &room) {
    const auto mesh=evaluate_mesh(recipe);Audit result;
    for(int edge=0;edge<4;++edge)for(int sample=0;sample<32;++sample) {
        const double t=-.96+1.92*(sample+.5)/32.;
        const double x=room.x+(edge<2 ? (edge==0?-1.:1.)*(room.w/2+.24) : t*room.w/2);
        const double z=room.z+(edge<2?t*room.d/2:(edge==2?-1.:1.)*(room.d/2+.24));
        const double hit=upward_hit(mesh,{x,room.wall-.55,z});++result.rays;
        const double gap=hit-room.wall;
        if(!std::isfinite(hit)||gap>.08) {
            ++result.leaks;
            if(result.examples.size()<8)result.examples.push_back({{"x",x},{"z",z},{"hit_y",std::isfinite(hit)?nlohmann::json(hit):nlohmann::json(nullptr)}});
        }
        if(std::isfinite(gap))result.worst=std::max(result.worst,gap);
    }
    return result;
}
Audit horizontal_joins(const VisualRecipe &recipe,const Room &room) {
    const auto mesh=evaluate_mesh(recipe);Audit result;
    for(int edge=0;edge<4;++edge)for(int sample=0;sample<32;++sample)for(double rise:{.10,.25,.40}) {
        const double t=-.95+1.90*(sample+.5)/32.;
        const V origin{room.x+(edge<2?0.:t*room.w/2),room.wall+rise,room.z+(edge<2?t*room.d/2:0.)};
        const V direction=edge<2?V{edge==0?-1.:1.,0,0}:V{0,0,edge==2?-1.:1.};
        const double hit=first_hit(mesh,origin,direction);++result.rays;
        if(!std::isfinite(hit)||hit>40.) {
            ++result.leaks;
            if(result.examples.size()<8)result.examples.push_back({{"edge",edge},{"x",origin[0]},{"y",origin[1]},{"z",origin[2]}});
        }
    }
    return result;
}
} // namespace

int main(int argc,char **argv) try {
    using namespace curved::tideglass;
    const fs::path root=argc>1?fs::path(argv[1]):fs::current_path();
    const auto catalog=load_catalog(root/"assets",{},root/"src/modes/tideglass/content",scenario_id);
    VisualRecipe membrane;membrane.id="test:membrane";
    PartRecipe sheet{};sheet.primitive=Primitive::Triangle;sheet.center={0,0,0};sheet.end={2,0,0};sheet.tip={0,2,0};
    sheet.size={.01f,.01f,.01f};sheet.color={.3f,.2f,.1f};sheet.opacity=1.f;
    membrane.parts.push_back(sheet);
    const auto opaque=evaluate_mesh(membrane);
    membrane.parts[0].opacity=.4f;
    const auto transparent=evaluate_mesh(membrane);
    const bool membrane_ok=opaque.size()==3&&transparent.size()==6&&
        opaque[0].nz*transparent[3].nz<0;
    const std::array rooms{
        Room{"cottage",house_a_width,house_a_depth,0.,4.25},
        Room{"house_e",house_e_width,house_e_depth,0.,4.20},
        Room{"house_c",house_c_width,house_c_depth,house_c_body_z,8.0},
        Room{"stronghold_hall",18.9,29.7,0.,8.0},
        Room{"house_c",9.6,9.35,-10.825,8.65,0.,4.4},
        Room{"mine_entrance",18.4,12.7,-4.45,9.72,4.1,4.68}};
    nlohmann::json report={{"eaves",nlohmann::json::array()},{"horizontal_joins",nlohmann::json::array()},{"interior_roof_rays",0},{"interior_roof_leaks",0}};
    unsigned leaks=0,rays=0,horizontal_rays=0;
    for(const auto &room:rooms) {
        const auto &recipe=catalog.visuals.at(std::string("tideglass:")+room.id);
        const auto audit=eaves(recipe,room);rays+=audit.rays;leaks+=audit.leaks;
        report["eaves"].push_back({{"recipe",room.id},{"body_z",room.z},{"rays",audit.rays},{"leaks",audit.leaks},{"worst_open_height_m",audit.worst},{"examples",audit.examples}});
        const auto joins=horizontal_joins(recipe,room);leaks+=joins.leaks;horizontal_rays+=joins.rays;
        report["horizontal_joins"].push_back({{"recipe",room.id},{"body_z",room.z},{"rays",joins.rays},{"leaks",joins.leaks},{"examples",joins.examples}});
        const auto mesh=evaluate_mesh(recipe);
        for(int i=-5;i<=5;++i)for(int j=-5;j<=5;++j) {
            const auto origin=V{room.x+i*room.w*.075,room.floor+1.7,room.z+j*room.d*.075};
            const bool missing=!std::isfinite(upward_hit(mesh,origin));
            report["interior_roof_rays"]=report["interior_roof_rays"].get<unsigned>()+1;
            report["interior_roof_leaks"]=report["interior_roof_leaks"].get<unsigned>()+unsigned(missing);
            leaks+=unsigned(missing);
        }
    }
    // A missing underside must be detected even when the high exterior roof
    // and all native collision helpers remain present.
    auto opened=catalog.visuals.at("tideglass:cottage");
    std::erase_if(opened.parts,[](const auto &p) {
        return p.primitive==Primitive::Triangle&&std::abs(p.center[1]-3.82f)<.001f&&
               std::abs(p.end[1]-3.82f)<.001f&&std::abs(p.tip[1]-3.82f)<.001f;
    });
    const auto negative=eaves(opened,rooms[0]);
    report["missing_soffit_control_detected"]=negative.leaks>0;
    auto slit=catalog.visuals.at("tideglass:house_c");
    std::erase_if(slit.parts,[](const auto &p) {
        return p.primitive==Primitive::Box&&std::abs(p.center[1]-8.20f)<.001f&&std::abs(p.size[1]-.62f)<.001f;
    });
    const auto horizontal_negative=horizontal_joins(slit,rooms[2]);
    report["missing_fascia_control_detected"]=horizontal_negative.leaks>0;
    const Battlefield field(catalog);
    const auto detached=std::ranges::count_if(field.props,[](const auto &p){return p.visual=="tideglass:house_c_roof";});
    report["separately_transported_large_house_roofs"]=detached;
    report["opaque_membrane_without_coincident_reverse_face"]=membrane_ok;
    report["passed"]=leaks==0&&negative.leaks>0&&horizontal_negative.leaks>0&&detached==0&&membrane_ok;
    std::cout<<report.dump(2)<<'\n';
    if(argc>2)std::ofstream(argv[2])<<report.dump(2)<<'\n';
    if(!report["passed"].get<bool>())throw std::runtime_error("Rendered roof/wall enclosure audit failed");
    std::cout<<"Closed eaves: "<<rays<<" upward perimeter rays, "<<horizontal_rays<<" horizontal join rays and "<<report["interior_roof_rays"]<<" interior rays; both opening controls detected.\n";
} catch(const std::exception &e) {
    std::cerr<<"Tideglass visuals: "<<e.what()<<'\n';return 1;
}
