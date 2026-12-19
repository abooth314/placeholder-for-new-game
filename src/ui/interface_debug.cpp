#include "ui/interface_debug.hpp"
#include "ui/content_interface.hpp"
#include "ui/ui.hpp"
#include "ui/ref_id.hpp"
#include "app/runtime.hpp"
#include <algorithm>
#include <numbers>
#include <stdexcept>

namespace curved {
namespace {
using Json=nlohmann::json;
int index(const Json &value,int size) {
    if(!value.is_number_integer() || value<0 || value>=size)throw std::runtime_error("Unavailable interface identity");
    return value.get<int>();
}
Json bindings(const Input &input) {
    Json result=Json::array();
    for(unsigned i=0;i<static_cast<unsigned>(Action::Count);++i) {
        const auto action=static_cast<Action>(i);const auto key=input.binding(action);
        result.push_back({{"id",i},{"label",action_name(action)},{"key",key==SDL_SCANCODE_UNKNOWN?"Unbound":SDL_GetScancodeName(key)}});
    }
    return result;
}
}
void draw_content_native_inspector(UiState &ui,World &world,const Renderer &renderer,const Camera &view,CameraRig &camera,const Input &input,AppRuntime &runtime,float top,double frame_ms) {
    const auto &terrain=world.terrain();const auto &space=terrain.space();
    const auto observe=[&] {
        const auto &stats=renderer.stats();Json objects=Json::array({Json::array()}),values=Json::array(),modifiers=Json::array();
        const auto append=[&](Handle handle,std::string_view name) {
            if(objects.back().size()>=128)objects.push_back(Json::array());
            objects.back().push_back({{"id",format_ref_id(handle.ref)},{"name",name},{"selected",ui.selected==handle}});
        };
        for(const auto &fortress:world.fortresses())if(fortress.body.handle)append(fortress.handle,world.catalog().factions[fortress.faction].name);
        for(const auto &object:world.objects())append(object.handle,object.name);
        Json object=nullptr;
        if(const auto selected=world.object(ui.selected)) {
            object={{"name",selected->name},{"base",selected->base},{"ref",format_ref_id(selected->handle.ref)},
                {"generation",selected->handle.generation},{"epoch",selected->handle.epoch},{"kind",static_cast<int>(selected->kind)},
                {"faction",selected->faction},{"position",{selected->position.t,selected->position.x,selected->position.y,selected->position.z}},
                {"radius",selected->radius},{"height",selected->height},{"distance",space.dist(selected->position,view.position)},
                {"health",selected->health},{"max_health",selected->max_health},{"actor",nullptr}};
            if(const auto *actor=world.inspect(ui.selected)) {
                for(unsigned i=0;i<static_cast<unsigned>(Value::Count);++i) {
                    const auto value=static_cast<Value>(i);if(!actor->values.supports(value))continue;
                    values.push_back({{"name",ActorValues::name(value)},{"effective",actor->values.effective(value)},
                        {"writable",ActorValues::writable(value)},{"base",ActorValues::writable(value)?actor->values.base(value):0}});
                }
                for(const auto &modifier:actor->values.modifiers())modifiers.push_back({{"source",modifier.source},{"name",ActorValues::name(modifier.value)},
                    {"additive",modifier.additive},{"multiplier",modifier.multiplier},{"expires",modifier.expires}});
                object["actor"]={{"human",actor->controller==Controller::Player},{"squad",actor->squad},{"valid_faction",world.valid_faction(actor->faction)},
                    {"values",std::move(values)},{"modifiers",std::move(modifiers)}};
            }
        }
        return Json{{"capabilities",Json::array({"inspect.close","inspect.reference","inspect.select","inspect.route","inspect.possess","inspect.paths","inspect.console"})},
            {"object",std::move(object)},{"objects",std::move(objects)},{"reference",ui.ref_input},{"nav_length",ui.nav_length},{"possessed",bool(world.possessed())},
            {"top",top},{"scenery",terrain.recipe().generate_scenery},{"show_paths",ui.show_paths},
            {"bindings",{{"possess",SDL_GetScancodeName(input.binding(Action::Possess))},{"console",SDL_GetScancodeName(input.binding(Action::Console))}}},
            {"diagnostics",{{"geometry",geometry_label(space.geometry(),space.radius())},{"curvature",space.curvature()},
                {"perimeter",space.flat()?40*std::numbers::pi:2*std::numbers::pi*space.radius()*space.sine(20/space.radius())},{"camera_height",space.height(view.position)},{"free",camera.free},
                {"nodes",terrain.nodes().size()},{"population",world.population()},{"population_limit",world.population_limit},{"projectiles",world.projectiles().size()},
                {"tick_ms",world.stats().last_tick_ms},{"frame_ms",frame_ms},{"draw_calls",stats.draw_calls},{"triangles",stats.triangles},
                {"meshes",stats.models},{"buffers",stats.buffers},{"textures",stats.textures},{"lua_calls",world.stats().lua_calls},{"lua_errors",world.stats().lua_errors},{"gpu",stats.gpu}}},
            {"errors",world.errors()},{"packs",world.catalog().packs}};
    };
    runtime.content_ui().widgets("native-inspector","native-inspector",observe,[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();
        if(type=="inspect.close")ui.inspector=false;
        else if(type=="inspect.paths")ui.show_paths=request.at("value").get<bool>();
        else if(type=="inspect.console")runtime.console.set_open(true);
        else if(type=="inspect.possess")toggle_possession(ui,world,camera);
        else if(type=="inspect.route") {
            const auto *actor=world.inspect(ui.selected);
            if(!actor || !world.valid_faction(actor->faction))throw std::runtime_error("No route endpoint is available");
            const auto path=terrain.path(terrain.nearest(actor->position),world.deployment_node(actor->faction));
            ui.nav_length=path.empty()?-1:terrain.route_length(path);
        } else if(type=="inspect.reference" || type=="inspect.select") {
            const auto text=request.at("value").get<std::string>();
            if(text.size()>=sizeof(ui.ref_input))throw std::runtime_error("Native reference exceeds its bounds");
            RefId ref;if(!parse_ref_id(text,ref))throw std::runtime_error("Invalid native reference");
            const auto selected=world.resolve_object(ref);
            if(type=="inspect.select" && !world.object(selected))throw std::runtime_error("Object is no longer live");
            SDL_strlcpy(ui.ref_input,text.c_str(),sizeof(ui.ref_input));
            ui.selected=selected;ui.nav_length=-1;
        } else throw std::runtime_error("Unknown inspector request");
        return Json{{"accepted",true}};
    });
}
void draw_content_diplomacy(UiState &ui,World &world,Audio &audio,AppRuntime &runtime) {
    const auto observe=[&] {
        Json teams=Json::array(),relations=Json::array(),presets=Json::array();
        for(int from=0;from<static_cast<int>(world.faction_count());++from) {
            const auto &faction=world.catalog().factions[from];teams.push_back({{"label",faction.short_name},{"color",faction.color}});
            Json row=Json::array();for(int to=0;to<static_cast<int>(world.faction_count());++to)row.push_back(world.relation(from,to));relations.push_back(std::move(row));
        }
        for(const auto &preset:world.catalog().presets)presets.push_back({{"id",preset.id},{"label",preset.name}});
        return Json{{"capabilities",Json::array({"diplomacy.close","diplomacy.preset","diplomacy.relation","diplomacy.mirror"})},
            {"teams",std::move(teams)},{"relations",std::move(relations)},{"presets",std::move(presets)},{"mirror",ui.mirror}};
    };
    runtime.content_ui().widgets("diplomacy","diplomacy",observe,[&](const Json &request) {
        const auto type=request.at("type").get<std::string>();
        if(type=="diplomacy.close")ui.diplomacy=false;
        else if(type=="diplomacy.mirror")ui.mirror=request.at("value").get<bool>();
        else if(type=="diplomacy.preset") {
            if(!world.set_preset(request.at("id").get<std::string>()))throw std::runtime_error("Diplomacy preset is unavailable");
            audio.emit({"menu-confirm",{},.7f});
        } else if(type=="diplomacy.relation") {
            const auto from=index(request.at("from"),static_cast<int>(world.faction_count()));
            const auto to=index(request.at("to"),static_cast<int>(world.faction_count()));
            const auto &value=request.at("value");
            if(!value.is_number_integer() || value<-1 || value>1 || from==to)throw std::runtime_error("Invalid diplomacy relation");
            const auto relation=value.get<int>();
            if(!world.set_relation(from,to,relation,ui.mirror))throw std::runtime_error("Diplomacy edit was rejected");
            audio.emit({"diplomacy-change",{},.82f,0,relation>0?0.f:relation==0?.72f:1.44f,.65f});
        } else throw std::runtime_error("Unknown diplomacy request");
        return Json{{"accepted",true}};
    });
}
void draw_content_field_guide(UiState &ui,const Input &input,AppRuntime &runtime) {
    runtime.content_ui().widgets("field-guide","field-guide",[&]{return Json{{"capabilities",Json::array({"guide.close"})},{"bindings",bindings(input)}};},[&](const Json &request) {
        if(request.at("type")!="guide.close")return Json{{"accepted",false}};
        ui.help=false;return Json{{"accepted",true}};
    });
}
}
