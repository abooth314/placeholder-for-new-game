#include "app/runtime.hpp"
#include "audio/scene.hpp"
#include "content/audio_content.hpp"
#include "content/visuals_content.hpp"
#include "ui/ui.hpp"
#include "view/motion.hpp"
#include <nlohmann/json.hpp>
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace curved;
namespace fs=std::filesystem;
using Json=nlohmann::json;
void check(bool condition,std::string_view message) {
    if(!condition) throw std::runtime_error(std::string(message));
}
void qualify(const fs::path &root,const fs::path &output) {
    fs::create_directories(output);
    const auto catalog=load_catalog(root/"assets",root/"tests/fixtures/content-qualification/user",{},
                                    "qualification:duel","qualification:field");
    const auto map=std::ranges::find(catalog.maps,"qualification:field",&MapRecipe::id);
    check(map!=catalog.maps.end(),"The independent map is loaded");
    Terrain terrain(*map,18011);
    auto storage=std::make_unique<World>(catalog,terrain,false);
    auto &world=*storage;
    world.ai=false; world.reinforce_rate=0;
    const auto at=[&](double x,double z){return terrain.surface(terrain.space().from_fermi(x,z));};
    const auto medic=world.spawn("qualification:medic",0,at(0,0));
    const auto patient=world.spawn("core:swordsman",0,at(0,4));
    check(medic&&patient&&world.teleport(medic,at(0,0))&&world.teleport(patient,at(0,4)),"Real supported render actors");
    check(world.possess(medic)&&world.set_actor_value(patient,Value::HealthCurrent,20)&&
          world.set_actor_value(patient,Value::HealthRegen,0),"Native possession and injured recipient");
    AppRuntime runtime;
    runtime.initialize({.width=1280,.height=800,.hidden=true,.silent_audio=true,.fullscreen=false},root/"assets");
    Settings settings;
    settings.show_fps=false;
    runtime.set_presentation(settings.graphics,true,true);
    runtime.icons.prepare(catalog);
    Renderer renderer(catalog,terrain);
    Audio audio(catalog,root/"assets");
    audio.capture(true);
    AudioScene scene;
    MotionHistory motion;
    Input input;
    UiState ui;
    ui.menu=false; ui.started=true; ui.message.clear();
    CameraRig camera;
    camera.map_radius=terrain.playable_radius();
    camera.track(terrain.space(),at(0,2));
    camera.distance=10; camera.pitch=.38; camera.yaw=1.2;
    Json receipt={{"schema",1},{"success",false},{"silent_device",true},{"listened_to",false},
                  {"catalog_fingerprint",catalog.fingerprint},{"frames",Json::array()}};
    const auto capture=[&](const char *name) {
        for(int i=0;i<3;++i) {
            runtime.new_frame();
            configure_hud_scale(hud_viewport_scale(1280,800,1));
            ImGui::NewFrame();
            draw_ui(ui,world,renderer,audio,camera,input,settings,runtime,1280,800,0);
            const auto view=camera.view(terrain.space(),1.6);
            renderer.draw(world,view,1280,800,settings.graphics.scene,{},&motion,1);
            draw_world_overlays(ui,world,view,runtime.icons,settings,false,nullptr,1,-1,&input,true);
            ImGui::Render();
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if(i==2) Renderer::screenshot(output/(std::string(name)+".bmp"),1280,800);
            runtime.swap();
        }
        Json effects=Json::array();
        for(const auto &effect:world.effects())
            if(effect.presentation_id.starts_with("qualification:"))
                effects.push_back({{"id",effect.presentation_id},{"stage",unsigned(effect.ability_stage)},
                                   {"age",effect.age},{"life",effect.life}});
        receipt["frames"].push_back({{"name",name},{"tick",world.stats().ticks},{"effects",effects},
            {"gesture",world.inspect(medic)->ability_gesture.presentation_id},{"triangles",renderer.stats().triangles},
            {"health",world.inspect(patient)->values.health()}});
    };
    check(catalog.visuals_content&&catalog.visuals_content->binding("qualification:regrowth")&&
          !catalog.visuals_content->icon("qualification:regrowth").empty(),"Independent effect, gesture and HUD bindings");
    check(world.use_ability(medic,AbilitySlot::RightBumper,patient),"Normal independent slot cast produces presentation");
    audio.sounds(world.sounds()); world.clear_sounds();
    audio.emit_bound("qualification:scored",at(12,8));
    for(unsigned tick=1;tick<=42;++tick) {
        motion.begin_step(world); world.step(); motion.end_step(world);
        audio.events(world.events()); audio.sounds(world.sounds()); world.clear_sounds();
        const auto view=camera.view(terrain.space(),1.6);
        scene.step(audio,world,motion,view);
        const auto sources=scene.sources(audio,world,motion,view,1,false);
        audio.pump(world,view,sources,audio_rate/30);
        if(tick==6) capture("independent-cast-and-hud");
        if(tick==12) capture("independent-gesture");
        if(tick==36) capture("independent-impact-and-hud");
    }
    world.release();
    camera.overview(at(0,-3),terrain.space());
    capture("independent-layout-and-prop");
    audio.write_capture(output);
    const auto &stats=audio.stats();
    check(stats.device&&stats.driver=="dummy"&&stats.samples>0&&stats.played>0,"The silent device mixed real voices");
    check(stats.music.track=="qualification:crossing"&&stats.music.rendered_frames>0,"The session selected and mixed the independent pack score");
    std::ifstream trace_file(output/"audio-emitters.json");
    const auto trace=Json::parse(trace_file);
    bool spatial=false,centered=false,prop=false;
    for(const auto &record:trace.at("records")) {
        const auto cue=record.at("cue").get<std::string>();
        const auto gains=record.at("gain").get<std::array<double,2>>();
        if(cue=="qualification:cast"||cue=="qualification:impact") spatial|=record.at("distance").get<double>()>0&&std::abs(gains[0]-gains[1])>1e-4;
        if(cue=="qualification:announcement") centered|=record.at("distance")==0&&std::abs(gains[0]-gains[1])<1e-7;
        if(cue=="qualification:platform") prop=true;
    }
    check(spatial&&centered&&prop,"Audio trace contains a spatial ability, centered announcement and object emitter");
    receipt["audio"]={{"spatial",spatial},{"centered",centered},{"prop",prop},{"driver",stats.driver},
        {"played",stats.played},{"samples",stats.samples},{"track",stats.music.track},{"music_frames",stats.music.rendered_frames}};
    receipt["gpu"]=renderer.stats().gpu;
    receipt["success"]=true;
    std::ofstream(output/"receipt.json")<<receipt.dump(2)<<'\n';
    std::cout<<"PASS independent native render and silent audio: "<<output.string()<<'\n';
}
}
int main(int argc,char **argv) {
    try {
        check(argc==3,"Expected project root and task-owned output directory");
        const auto root=fs::absolute(argv[1]),output=fs::absolute(argv[2]);
        check(output.generic_string().starts_with((root/"out").generic_string()+"/"),"Output stays under repository out");
        qualify(root,output);
        return 0;
    } catch(const std::exception &error) {
        std::cerr<<"FAIL independent native render: "<<error.what()<<'\n';
        return 1;
    }
}
