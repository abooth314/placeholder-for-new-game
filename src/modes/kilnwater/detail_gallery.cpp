#include "modes/kilnwater/detail_gallery.hpp"
#include "modes/kilnwater/battlefield.hpp"
#include "app/runtime.hpp"
#include "assets/mesh.hpp"
#include "view/renderer.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <imgui.h>

namespace curved::kilnwater {
namespace {
double flat(double,double){return 0.;}
MapRecipe gallery_field() {
    MapRecipe recipe;
    recipe.id="kilnwater:detail-fixture";recipe.name="Isolated recipe validation fixture";
    recipe.radius=100.;recipe.curvature_radius=curvature;recipe.generate_scenery=false;
    recipe.daylight_sky=true;recipe.grass={.25f,.29f,.22f};
    std::vector<double> axis;for(int i=-32;i<=32;++i)axis.push_back(i*2.);
    recipe.layout=TerrainLayout{.homes={{-48.,0.},{48.,0.}},.height=flat,.trail=flat,
        .strip=FermiStrip{[](double){return 0.;},axis,axis},.water_region=flat,.grass_blades=false};
    return recipe;
}
Camera aim(const h3::Space &space,h3::Vec eye,h3::Vec target,double aspect) {
    const auto axes=space.frame(eye);const auto direction=space.log(eye,target);
    CameraRig rig;rig.target=eye;rig.first_person=true;rig.far_distance=300.;rig.reflected_chart=true;
    const double east=space.dot(direction,axes.east),north=space.dot(direction,axes.north);
    rig.yaw=std::atan2(-east,-north);rig.pitch=std::atan2(space.dot(direction,axes.up),std::hypot(east,north));
    return rig.view(space,aspect);
}
}
std::vector<DetailGalleryFrame> capture_detail_gallery(AppRuntime &runtime,const Catalog &catalog,
    const std::filesystem::path &output,int width,int height,const std::function<bool(const std::string &)> &selected) {
    const Terrain terrain(gallery_field(),720083,curvature);const auto &space=terrain.space();
    std::vector<DetailGalleryFrame> frames;
    for(const auto *family:{"forge","sawmill","greenhouse","prison_longhouse","church_pew","rug",
                            "painting","chandelier","candelabra","candelabra_tipped","cloth_roll"}) {
        const auto key=std::string("kilnwater:")+family;
        const auto name=std::string("detail-gallery-")+family;
        const bool building=key=="kilnwater:forge" || key=="kilnwater:sawmill" || key=="kilnwater:greenhouse" || key=="kilnwater:prison_longhouse";
        if(!selected(name) && !(building && selected(name+"-rear")))continue;
        const auto mesh=evaluate_mesh(catalog.visuals.at(key));
        std::array<double,3> lo{1.e9,1.e9,1.e9},hi{-1.e9,-1.e9,-1.e9};
        for(const auto &v:mesh) {
            const std::array<double,3> p{v.x,v.y,v.z};
            for(int i=0;i<3;++i){lo[i]=std::min(lo[i],p[i]);hi[i]=std::max(hi[i],p[i]);}
        }
        const double scale=building?source_scale/.35:1.;
        const double height_m=(hi[1]-lo[1])*scale,span=std::max(hi[0]-lo[0],hi[2]-lo[2])*scale;
        const auto position=space.offset(space.from_fermi(0.,0.),-(lo[0]+hi[0])*.5*scale,-lo[1]*scale,-(lo[2]+hi[2])*.5*scale);
        const std::array props{PropPlacement{key,"Isolated procedural recipe fixture",position,0.,scale}};
        World world(catalog,terrain,false,4,std::span(props),false);world.ai=world.combat=false;world.reinforce_rate=0;
        Renderer renderer(catalog,terrain,false,std::span(props));
        for(int side=0;side<(building?2:1);++side) {
            const auto frame=name+(side?"-rear":"");if(!selected(frame))continue;
            const double sign=(side || key=="kilnwater:painting")?-1.:1.,range=std::max(2.5,span*1.1);
            const auto eye=space.from_fermi(sign*range,-sign*range,std::max(2.,height_m*.75+span*.35));
            const auto camera=aim(space,eye,space.from_fermi(0.,0.,height_m*.48),double(width)/height);
            runtime.new_frame();ImGui::NewFrame();renderer.draw(world,camera,width,height);ImGui::EndFrame();
            Renderer::screenshot(output/(frame+".bmp"),width,height);runtime.swap();
            frames.push_back({frame,key,camera,scale});
        }
    }
    return frames;
}
}
