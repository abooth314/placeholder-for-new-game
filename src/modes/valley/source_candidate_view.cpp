#include "modes/valley/source_candidate_view.hpp"
#include "modes/valley/source_bunkers.hpp"
#include "modes/valley/source_south_bridge.hpp"
#include "modes/valley/source_towers.hpp"
#include "app/runtime.hpp"
#include "content/catalog.hpp"
#include "sim/world.hpp"
#include "view/camera.hpp"
#include "view/renderer.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <span>
#include <stdexcept>

namespace curved::valley {
namespace {
constexpr int width=1280,height=720;
Camera aim_at(const h3::Space &space,h3::Vec eye,h3::Vec target) {
    const auto axes=space.frame(eye);
    const auto direction=space.log(eye,target);
    const double east=space.dot(direction,axes.east), north=space.dot(direction,axes.north);
    const double up=space.dot(direction,axes.up);
    CameraRig rig; rig.target=eye; rig.first_person=true;
    rig.yaw=std::atan2(-east,-north); rig.pitch=std::atan2(up,std::hypot(east,north));
    rig.far_distance=1000.;
    return rig.view(space,double(width)/height);
}
void pair(AppRuntime &runtime,const Catalog &catalog,const Terrain &terrain,
          const std::vector<PropPlacement> &props,const std::filesystem::path &output,
          const char *first,const char *second,h3::Vec eye1,h3::Vec target1,h3::Vec eye2,h3::Vec target2) {
    const std::span<const PropPlacement> placements(props);
    World world(catalog,terrain,false,4,placements,false);
    world.ai=world.combat=false; world.reinforce_rate=0;
    Renderer renderer(catalog,terrain,false,placements); renderer.set_weather(Weather::Snow);
    const auto draw=[&](const char *name,h3::Vec eye,h3::Vec target) {
        const auto camera=aim_at(terrain.space(),eye,target);
        runtime.new_frame(); ImGui::NewFrame(); renderer.draw(world,camera,width,height);
        ImGui::EndFrame(); Renderer::screenshot(output/name,width,height); runtime.swap();
    };
    draw(first,eye1,target1); draw(second,eye2,target2);
}
}
void capture_source_candidates(const Catalog &catalog,const std::filesystem::path &assets,
                               const std::filesystem::path &output) {
    std::filesystem::create_directories(output);
    AppRuntime runtime; RuntimeOptions options;
    options.width=width; options.height=height; options.hidden=true; options.silent_audio=true;
    runtime.initialize(options,assets);
    {
        const SourceBunkers bunker(catalog.landscape_content);
        pair(runtime,catalog,bunker.terrain,bunker.props,output,
             "candidate-north-bunker-exterior.bmp","candidate-north-bunker-upper.bmp",
             bunker.local(0,55,38,65),bunker.local(0,0,9,-10),
             bunker.local(0,-14,14.3,-12),bunker.local(0,0,8,-20));
    }
    {
        const SourceSouthBridge bridge(catalog.landscape_content);
        const auto &space=bridge.terrain.space();
        pair(runtime,catalog,bridge.terrain,bridge.props,output,
             "candidate-south-bridge-exterior.bmp","candidate-south-bridge-deck.bmp",
             bridge.local(35,24,32),bridge.local(0,0,0),
             space.offset(bridge.deck(-9),0,1.7,0),space.offset(bridge.deck(9),0,1.7,0));
    }
    {
        const SourceTowers towers(catalog.landscape_content);
        pair(runtime,catalog,towers.terrain,towers.props,output,
             "candidate-west-tower-exterior.bmp","candidate-west-tower-banner.bmp",
             towers.local(0,40,30,45),towers.local(0,0,15,0),
             towers.local(0,7,23.5,8),towers.local(0,0,23.5,-8));
    }
    const nlohmann::json receipt{
        {"diagnostic","isolated source candidate fixtures; not the active battlefield"},
        {"source_build","2.5.6.69546 map30"},
        {"image_size",{width,height}},
        {"images",{"candidate-north-bunker-exterior.bmp","candidate-north-bunker-upper.bmp",
                    "candidate-south-bridge-exterior.bmp","candidate-south-bridge-deck.bmp",
                    "candidate-west-tower-exterior.bmp","candidate-west-tower-banner.bmp"}},
        {"limitations","Actor-free diagnostic views; terrain pads and structure geometry are procedural adaptations. Bunker and tower entrance directions are inferred. No authentic road, source collision or live traversal is established; images do not verify navigation or collision."}};
    std::ofstream file(output/"source-candidate-frames.json");
    if(!file) throw std::runtime_error("Could not write source candidate frame receipt");
    file<<receipt.dump(2)<<'\n';
    if(!file) throw std::runtime_error("Could not finish source candidate frame receipt");
}
}
