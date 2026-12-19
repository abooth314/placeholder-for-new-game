#include "ui/interface_settings.hpp"
#include "app/runtime.hpp"
#include "app/settings.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace curved {
namespace {
using Json=nlohmann::json;
constexpr std::array details{"Low","Medium","High"};
const Json &definition(const Json &definitions,std::string_view id) {
    for(const auto &entry:definitions) if(entry.at("id")==id) return entry;
    throw std::runtime_error("Unknown preference identity");
}
Json definitions() {
    Json result=Json::array();
    const auto number=[&](const char *id,const char *category,double min,double max,double step) {
        result.push_back({{"id",id},{"label",id},{"category",category},{"kind","number"},{"min",min},{"max",max},{"step",step}});
    };
    const auto choice=[&](const char *id,const char *category,Json choices) {
        result.push_back({{"id",id},{"label",id},{"category",category},{"kind","choice"},{"choices",std::move(choices)}});
    };
    const auto boolean=[&](const char *id,const char *category) {
        result.push_back({{"id",id},{"label",id},{"category",category},{"kind","bool"}});
    };
    choice("display","graphics",{"Windowed","Borderless fullscreen"});
    choice("preset","graphics",graphics_preset_names); number("resolution","graphics",50,100,1);
    for(const auto *id:{"scenery","actors","effects"}) choice(id,"graphics",details);
    choice("camera","graphics",{"Third person","First person"});
    choice("frame_rate","graphics",{"Uncapped","30 FPS","60 FPS","90 FPS","120 FPS","144 FPS","165 FPS","240 FPS","Match display"});
    boolean("show_fps","graphics");
    for(const auto *id:{"master","sound_effects","ambience","music"}) number(id,"audio",0,1,.01);
    boolean("mute","audio"); number("ui_scale","interface",.75,2,.05);
    boolean("resource_bars","interface"); boolean("nameplates","interface");
    number("mouse_aim","controls",Settings::minimum_aim_sensitivity,Settings::maximum_aim_sensitivity,.05);
    number("controller_aim","controls",Settings::minimum_aim_sensitivity,Settings::maximum_aim_sensitivity,.05);
    choice("combat_mode","gameplay",{"Off","Learn","Frozen"});
    number("battle_speed","gameplay",.5,4,.5);
    return result;
}
std::string frame_label(int value) { return value==match_display ? "Match display" : value==0 ? "Uncapped" : std::to_string(value)+" FPS"; }
} // namespace
nlohmann::json observe_interface_settings(const Settings &s,const Input &input,const AppRuntime &runtime) {
    Json values={{"display",runtime.fullscreen()?"Borderless fullscreen":"Windowed"},
        {"preset",graphics_preset_names[static_cast<unsigned>(matching_preset(s.graphics))]},
        {"resolution",s.graphics.scene.resolution_percent},{"scenery",details[static_cast<unsigned>(s.graphics.scene.scenery)]},
        {"actors",details[static_cast<unsigned>(s.graphics.scene.actors)]},{"effects",details[static_cast<unsigned>(s.graphics.scene.effects)]},
        {"camera",s.character_first_person?"First person":"Third person"},{"frame_rate",frame_label(s.graphics.frame_limit)},
        {"show_fps",s.show_fps},{"master",s.master},{"sound_effects",s.effects},{"ambience",s.ambience},{"music",s.music},{"mute",s.mute},
        {"ui_scale",s.ui_scale},{"resource_bars",s.overhead_resource_bars},{"nameplates",s.nameplates},
        {"mouse_aim",s.mouse_aim_sensitivity},{"controller_aim",s.controller_aim_sensitivity},
        {"combat_mode",s.combat_ai_mode==combat_ai::Mode::Learn?"Learn":s.combat_ai_mode==combat_ai::Mode::Frozen?"Frozen":"Off"},
        {"battle_speed",s.speed}};
    Json bindings=Json::array();
    for(unsigned i=0;i<static_cast<unsigned>(Action::Count);++i) {
        const auto action=static_cast<Action>(i);
        bindings.push_back({{"id",std::to_string(i)},{"label",action_name(action)},{"key",SDL_GetScancodeName(input.binding(action))}});
    }
    return {{"settings",std::move(values)},{"setting_definitions",definitions()},{"bindings",std::move(bindings)},
        {"graphics_renderer",runtime.graphics_renderer()},
        {"recommended_graphics",graphics_preset_names[static_cast<unsigned>(runtime.recommended_graphics())]}};
}
void apply_interface_settings(const Json &values,Settings &settings,AppRuntime &runtime) {
    if(!values.is_object() || values.empty() || values.size()>32) throw std::runtime_error("Invalid preferences patch");
    const auto schema=definitions();
    auto candidate=settings;
    for(const auto &[id,value]:values.items()) {
        const auto &def=definition(schema,id);
        if(def.at("kind")=="number") {
            if(!value.is_number() || !std::isfinite(value.get<double>()) || value<def.at("min") || value>def.at("max"))
                throw std::runtime_error("Preference is outside native bounds: "+id);
        } else if(def.at("kind")=="bool") {
            if(!value.is_boolean()) throw std::runtime_error("Preference requires a boolean: "+id);
        } else if(std::find(def.at("choices").begin(),def.at("choices").end(),value)==def.at("choices").end())
            throw std::runtime_error("Preference choice is unavailable: "+id);
        if(id=="master") candidate.master=value;
        else if(id=="sound_effects") candidate.effects=value;
        else if(id=="ambience") candidate.ambience=value;
        else if(id=="music") candidate.music=value;
        else if(id=="mute") candidate.mute=value;
        else if(id=="ui_scale") candidate.ui_scale=value;
        else if(id=="resource_bars") candidate.overhead_resource_bars=value;
        else if(id=="nameplates") candidate.nameplates=value;
        else if(id=="mouse_aim") candidate.mouse_aim_sensitivity=value;
        else if(id=="controller_aim") candidate.controller_aim_sensitivity=value;
        else if(id=="show_fps") candidate.show_fps=value;
        else if(id=="camera") candidate.character_first_person=value=="First person";
        else if(id=="display") {
            if(!runtime.can_set_fullscreen()) throw std::runtime_error("Display mode is fixed for this launch");
            candidate.fullscreen=value=="Borderless fullscreen";
        } else if(id=="resolution") candidate.graphics.scene.resolution_percent=static_cast<int>(std::lround(value.get<double>()));
        else if(id=="preset") {
            const auto name=value.get<std::string>();
            const auto found=std::ranges::find(graphics_preset_names,name);
            const auto preset=static_cast<GraphicsPreset>(found-graphics_preset_names.begin());
            if(preset!=GraphicsPreset::Custom) apply_preset(candidate.graphics,preset);
        } else if(id=="scenery" || id=="actors" || id=="effects") {
            const auto selected=static_cast<Detail>(std::ranges::find(details,value.get<std::string>())-details.begin());
            if(id=="scenery") candidate.graphics.scene.scenery=selected;
            if(id=="actors") candidate.graphics.scene.actors=selected;
            if(id=="effects") candidate.graphics.scene.effects=selected;
        } else if(id=="frame_rate") {
            for(int limit:frame_limits) if(frame_label(limit)==value.get<std::string>()) candidate.graphics.frame_limit=limit;
        } else if(id=="combat_mode") candidate.combat_ai_mode=value=="Learn"?combat_ai::Mode::Learn:value=="Frozen"?combat_ai::Mode::Frozen:combat_ai::Mode::Off;
        else if(id=="battle_speed") candidate.speed=value;
    }
    settings=std::move(candidate);
    if(values.contains("display")) runtime.request_fullscreen(settings.fullscreen);
}
void apply_interface_binding(const Json &request,Input &input) {
    const auto id=request.at("action").get<std::string>();
    unsigned index=0;
    const auto parsed=std::from_chars(id.data(),id.data()+id.size(),index);
    if(parsed.ec!=std::errc{} || parsed.ptr!=id.data()+id.size())throw std::runtime_error("Invalid native input action");
    if(index>=static_cast<unsigned>(Action::Count)) throw std::runtime_error("Unknown native input action");
    const auto name=request.at("key").get<std::string>();
    const auto code=SDL_GetScancodeFromName(name.c_str());
    if(code==SDL_SCANCODE_UNKNOWN || !input.set_binding(static_cast<Action>(index),code))
        throw std::runtime_error("This keyboard binding is unavailable or reserved");
}
} // namespace curved
