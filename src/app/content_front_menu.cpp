#include "app/content_front_menu.hpp"
#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/window_thread.hpp"
#include "audio/audio.hpp"
#include "content/catalog.hpp"
#include "net/lan_lobby.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface_settings.hpp"
#include "ui/interface_models.hpp"
#include "ui/file_picker.hpp"
#include "ui/ui.hpp"
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace curved {
namespace {
using Json=nlohmann::json;
int bounded_integer(const Json &value,int minimum,int maximum) {
    if(!value.is_number_integer() || value<minimum || value>maximum)throw std::runtime_error("Integer command value is outside native bounds");
    return value.get<int>();
}
class ContentFrontMenu {
  public:
    ContentFrontMenu(AppRuntime &runtime,const FrontMenuOptions &options,std::span<const SessionDef> modes,ArenaModeLibrary &arena)
        : runtime_(runtime),options_(options),modes_(modes),arena_(arena) {
        const auto load=settings_.load(options.settings,input_);
        runtime_.combat_models.use_profile(options.assets,options.settings.parent_path());
        model_view_=observe_interface_models(runtime_.combat_models,settings_.combat_ai_model,true);
        if(load==SettingsLoad::Missing && !options.capture.empty()) apply_preset(settings_.graphics,runtime_.recommended_graphics());
        runtime_.set_presentation(settings_.graphics,!options.capture.empty(),options.no_vsync);
        if(options.capture.empty() || options.capture_audio) try {
            audio_=std::make_unique<Audio>(options.assets); audio_->capture(options.capture_audio);
        } catch(const std::exception &e) { if(options.capture_audio) throw; SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO,"Title audio: %s",e.what()); }
    }
    std::optional<FrontMenuSelection> run() {
        if(options_.return_to_arena && std::ranges::find(modes_,arena_session_id,&SessionDef::id)!=modes_.end()) {
            prepare(session(arena_session_id));frame();ui_event({{"type","intent"},{"intent","prepared-session"}});frame();
        }
        // Existing native diagnostics use semantic presentation events, the same
        // owner admission and real selected-session result as ordinary input.
        if(options_.title_return_frame) { frame();frame();capture("title-return.bmp");return {}; }
        if(!options_.battlefield_diagnostic.empty()) {
            frame(); ui_event({{"type","intent"},{"intent","sessions"}}); frame();
            capture("battlefields-entry.bmp");
            ui_event({{"type","intent"},{"intent","launch-session"},{"session",options_.battlefield_diagnostic}});
            frame();
            if(!selection_ || modes_[selection_->mode].id!=options_.battlefield_diagnostic)
                throw std::runtime_error("The authored interface did not admit the requested battlefield");
            finish(); return selection_;
        }
        if(!options_.travel_diagnostic.empty()) {
            frame(); runtime_.console.set_open(true);
            runtime_.console.buffer.submit(nullptr,"coc "+std::string(options_.travel_diagnostic),{}, {.destinations=runtime_.destinations});
            runtime_.travel_request=std::string(options_.travel_diagnostic);
            frame();capture("title-coc-"+std::string(options_.travel_diagnostic)+".bmp");return {};
        }
        if(!options_.capture.empty()) {
            frame();capture("01-title.bmp");
            for(const auto &[intent,file]:std::array{
                std::pair{"sessions","02-battlefields.bmp"},std::pair{"lobby","03-lan.bmp"},
                std::pair{"settings","04-settings.bmp"},std::pair{"graphics","05-graphics.bmp"},
                std::pair{"controls","10-controls.bmp"},std::pair{"models","07-bot-models.bmp"}}) {
                ui_event({{"type","intent"},{"intent",intent}}); frame();frame();capture(file);
            }
            if(options_.capture_audio && audio_) audio_->write_capture(options_.capture);
            return {};
        }
        while(!quit_ && !selection_ && runtime_.travel_request.empty()) {
            SDL_Event event;
            while(runtime_.poll(event)) {
                if(event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit_=true;
                runtime_.route_event(event,input_);
            }
            if(quit_) break;
            lobby_.pump();
            const auto now=SDL_GetTicksNS(); runtime_.observe_frame(previous_?(now-previous_)*1e-6:0); previous_=now;
            frame(); runtime_.swap();
            if(settings_.graphics.frame_limit==0) SDL_Delay(4);
        }
        finish(); return quit_ ? std::nullopt : selection_;
    }
  private:
    void ui_event(Json event) { runtime_.content_ui().enqueue(std::move(event)); }
    const SessionDef &session(std::string_view id) const {
        const auto found=std::ranges::find(modes_,id,&SessionDef::id);
        if(found==modes_.end()) throw std::runtime_error("The selected session is no longer installed");
        return *found;
    }
    std::string setup(const SessionDef &entry) const {
        return entry.id==arena_session_id ? "arena" : entry.map.empty() && entry.native_rules.empty() ? "map" : "direct";
    }
    void prepare(const SessionDef &entry) {
        auto catalog=load_catalog(options_.assets,options_.settings.parent_path(),entry.bundled_pack,entry.scenario);
        std::vector<MapRecipe> maps;
        const auto kind=setup(entry);
        const auto prefix=entry.id.substr(0,entry.id.find(':')+1);
        for(auto &map:catalog.maps) if(kind!="arena" || map.id.starts_with(prefix)) maps.push_back(std::move(map));
        if(maps.empty()) throw std::runtime_error("This session has no compatible maps");
        maps_=std::move(maps); prepared_ = entry.id;
        const auto saved=kind=="arena"?arena_.selected_map():maps_[std::clamp(settings_.map,0,int(maps_.size())-1)].id;
        auto selected=std::ranges::find(maps_,saved,&MapRecipe::id);
        selected_map_=selected==maps_.end()?maps_[0].id:selected->id;
        if(kind=="arena") arena_.select_map(selected_map_);
    }
    Json observe() const {
        auto view=observe_interface_settings(settings_,input_,runtime_);
        view["capabilities"]={"settings.apply","controls.bind","session.prepare","session.launch","application.quit","geometry.set",
            "map.select","arena.select","arena.update","arena.save","arena.discard","model.select","model.edit","model.copy","model.copy_backup","model.copy_path","model.updates","model.backups","model.browse","model.backup","model.restore","model.import",
            "lobby.host","lobby.join","lobby.ready","lobby.leave","console.submit","feedback.open"};
        auto &sessions=view["sessions"]=Json::array();
        for(const auto &entry:modes_) sessions.push_back({{"id",entry.id},{"label",entry.name},{"description",entry.description},{"rules",entry.rules_id},{"setup",setup(entry)}});
        view["session"]={{"id",prepared_},{"label",prepared_.empty()?"":session(prepared_).name},{"started",false},{"seed",settings_.seed}};
        view["seed"]=settings_.seed;
        auto &maps=view["maps"]=Json::array();
        for(const auto &map:maps_) maps.push_back({{"id",map.id},{"label",map.name},{"description",map.description}});
        view["prepared"]={{"session",prepared_},{"map",selected_map_},{"setup",prepared_.empty()?"direct":setup(session(prepared_))}};
        view["curvature"]={{"position",settings_.curvature.slider_position()},{"default",settings_.curvature.mode==CurvatureMode::MapDefault},
            {"label",settings_.curvature.mode==CurvatureMode::MapDefault?"Map defaults":geometry_label(settings_.curvature.for_map(MapRecipe{}).geometry,settings_.curvature.radius)}};
        view.update(model_view_);
        view["model_updates"]=model_updates_;
        view["model_backups"]=model_backups_;
        view["model_file"]={{"sequence",file_sequence_},{"busy",file_picker_.busy()},{"path",file_result_.path},{"error",file_result_.error}};
        view["selected_model"]=interface_model_key(settings_.combat_ai_model);
        const auto &r=arena_.draft().rules;
        view["arena"]={{"selected",arena_.draft().id},{"name",arena_.draft().name},{"description",arena_.draft().description},{"dirty",arena_.dirty()},
            {"issue",std::string(r.launch_issue())},{"error",arena_.error()},
            {"rules",{{"fighters_per_team",r.fighters_per_team},{"round_seconds",r.round_seconds},{"lives_per_fighter",r.lives_per_fighter},
                {"round_limit",r.round_limit},{"respawn_seconds",r.respawn_seconds},{"score_limit",r.score_limit},{"kill_points",r.kill_points},
                {"death_points",r.death_points},{"control_points",r.control_points},{"survival_wins",r.survival_wins},{"randomize_team_spawns",r.randomize_team_spawns}}},
            {"modes",Json::array()}};
        for(const auto &entry:arena_.entries()) view["arena"]["modes"].push_back({{"id",entry.id},{"label",entry.name},{"description",entry.description}});
        const auto &room=lobby_.room();
        view["lobby"]={{"status",lobby_.phase()==net::LobbyPhase::Offline?"Offline":lobby_.status()},
            {"members",std::to_string(room.members)+" / "+std::to_string(net::lobby_capacity)+" connected · "+std::to_string(room.ready)+" ready"},
            {"ready",lobby_.ready()},{"port",net::default_lan_port}};
        view["console"]=Json::array();
        for(const auto &line:runtime_.console.buffer.lines) view["console"].push_back({{"text",line}});
        view["notice"]=options_.notice.empty()?settings_.error:options_.notice;
        return view;
    }
    Json admit(const Json &request) {
        const auto type=request.at("type").get<std::string>();
        bool close=false;
        if(type=="settings.apply") {
            auto candidate=settings_; apply_interface_settings(request.at("values"),candidate,runtime_);
            if(!options_.settings.empty()) candidate.save(options_.settings,input_);
            settings_=std::move(candidate); runtime_.set_presentation(settings_.graphics,!options_.capture.empty(),options_.no_vsync);
        } else if(type=="controls.bind") {
            auto candidate=input_; apply_interface_binding(request,candidate);
            if(!options_.settings.empty()) settings_.save(options_.settings,candidate); input_=candidate;
        } else if(type=="application.quit") { quit_=true; close=true; }
        else if(type=="session.prepare") prepare(session(request.at("session").get<std::string>()));
        else if(type=="map.select") {
            const auto id=request.at("map").get<std::string>();
            const auto found=std::ranges::find(maps_,id,&MapRecipe::id);
            if(found==maps_.end()) throw std::runtime_error("The map is unavailable for this session");
            selected_map_=id; settings_.map=static_cast<int>(found-maps_.begin());
            if(setup(session(prepared_))=="arena") arena_.select_map(id);
        } else if(type=="geometry.set") {
            if(request.value("default",false)) settings_.curvature={};
            else settings_.curvature.set_slider_position(bounded_integer(request.at("position"),-64,64));
        } else if(type=="session.launch") {
            const auto &entry=session(request.at("session").get<std::string>());
            const auto seed=bounded_integer(request.value("seed",Json(settings_.seed)),0,1000000);
            const auto kind=setup(entry);
            if(kind!="direct" && (prepared_!=entry.id || selected_map_.empty())) throw std::runtime_error("Choose a compatible map first");
            if(kind=="arena" && !arena_.draft().rules.launch_issue().empty()) throw std::runtime_error(std::string(arena_.draft().rules.launch_issue()));
            settings_.seed=seed;
            selection_=FrontMenuSelection{static_cast<std::size_t>(&entry-modes_.data()),kind=="direct"?std::string{}:selected_map_,kind=="arena"?std::optional{arena_.draft()}:std::nullopt};
            close=true;
        } else if(type=="arena.select") {
            if(arena_.dirty()) throw std::runtime_error("Save or discard changed rules before selecting another mode");
            const auto id=request.at("mode").get<std::string>(); if(!arena_.find(id)) throw std::runtime_error("This Arena mode is unavailable"); arena_.select(id);
        } else if(type=="arena.discard") arena_.select(arena_.draft().id);
        else if(type=="arena.update") {
            auto candidate=arena_.draft().rules;
            const auto &values=request.at("values");
            if(!values.is_object() || values.empty()) throw std::runtime_error("Empty Arena rules patch");
            for(const auto &[key,value]:values.items()) {
                if(key=="survival_wins") { if(!value.is_boolean()) throw std::runtime_error("Invalid rule type"); candidate.survival_wins=value; }
                else if(key=="randomize_team_spawns") { if(!value.is_boolean()) throw std::runtime_error("Invalid rule type"); candidate.randomize_team_spawns=value; }
                else {
                    if(!value.is_number_integer()) throw std::runtime_error("Arena rule requires a whole number");
                    const int number=value.get<int>();
                    if(key=="fighters_per_team") candidate.fighters_per_team=number;
                    else if(key=="round_seconds") candidate.round_seconds=number;
                    else if(key=="lives_per_fighter") candidate.lives_per_fighter=number;
                    else if(key=="round_limit") candidate.round_limit=number;
                    else if(key=="respawn_seconds") candidate.respawn_seconds=number;
                    else if(key=="score_limit") candidate.score_limit=number;
                    else if(key=="kill_points") candidate.kill_points=number;
                    else if(key=="death_points") candidate.death_points=number;
                    else if(key=="control_points") candidate.control_points=number;
                    else throw std::runtime_error("Unknown Arena rule");
                }
            }
            if(!candidate.in_range()) throw std::runtime_error("Arena rules are outside native bounds");
            arena_.edit_rules()=candidate;
        } else if(type=="arena.save") {
            const auto name=request.value("name",std::string{});
            if(!(name.empty()?arena_.save():arena_.save_as(name))) throw std::runtime_error(arena_.error());
        } else if(type=="model.browse") {
            std::vector<FilePicker::Filter> filters;
            const auto &rows=request.at("filters");if(!rows.is_array() || rows.size()>8)throw std::runtime_error("Invalid file chooser filters");
            for(const auto &row:rows)filters.push_back({row.at("label").get<std::string>(),row.at("pattern").get<std::string>()});
            file_picker_.open(runtime_.window(),std::move(filters));
        } else if(type=="model.copy_path") {
            const auto path=interface_model_checkpoint_path(runtime_.combat_models,request);
            post_window_command([path]{SDL_SetClipboardText(path.c_str());});
        } else if(type=="model.backups")model_backups_=observe_interface_model_backups(runtime_.combat_models,request);
        else if(type=="model.updates")model_updates_=observe_interface_model_updates(runtime_.combat_models,request);
        else if(type.starts_with("model.")) {
            auto selected=settings_.combat_ai_model;apply_interface_model(request,runtime_.combat_models,selected);
            const bool created=type=="model.copy" || type=="model.copy_backup" || type=="model.import";
            if(type=="model.select")settings_.combat_ai_model=selected;
            model_view_=observe_interface_models(runtime_.combat_models,settings_.combat_ai_model,true);
            model_backups_=Json::object();
            model_updates_={{"model",""},{"checkpoint",0},{"rows",Json::array()}};
            if(created)return {{"accepted",true},{"message",""},{"created_model",interface_model_key(selected)}};
        } else if(type=="lobby.host" || type=="lobby.join") {
            const auto port=bounded_integer(request.value("port",Json(net::default_lan_port)),1,65535);
            bool success=false;
            if(type=="lobby.host") {
                const auto &entry=session(request.value("session",modes_.empty()?std::string{}:modes_[0].id));
                success=lobby_.host(entry.id,static_cast<unsigned>(settings_.seed),static_cast<std::uint16_t>(port));
            } else success=lobby_.join(request.at("address").get<std::string>(),static_cast<std::uint16_t>(port));
            if(!success) throw std::runtime_error(lobby_.status());
        } else if(type=="lobby.ready") { if(!lobby_.set_ready(!lobby_.ready())) throw std::runtime_error(lobby_.status()); }
        else if(type=="lobby.leave") lobby_.leave();
        else if(type=="console.submit") {
            const auto line=request.at("text").get<std::string>(); if(line.empty() || line.size()>4095) throw std::runtime_error("Invalid console command length");
            const auto result=runtime_.console.buffer.submit(nullptr,line,{}, {.destinations=runtime_.destinations});
            quit_|=result.quit; runtime_.travel_request=result.destination;
        } else if(type=="feedback.open") {
            SDL_Event event{}; event.type=SDL_EVENT_KEY_DOWN; event.key.scancode=SDL_SCANCODE_F10;
            runtime_.feedback.event(runtime_.window(),event,runtime_.gamepad.id());
        } else throw std::runtime_error("Unknown front-end command");
        return {{"accepted",true},{"message",""},{"dismiss",close}};
    }
    void frame() {
        if(auto result=file_picker_.poll()) {
            file_result_=std::move(*result);++file_sequence_;
            if(file_result_.path.size()>2048){file_result_.path.clear();file_result_.error="The selected path is too long.";}
        }
        runtime_.new_frame();
        const auto display=ImGui::GetIO().DisplaySize;
        configure_ui_scale(std::clamp(std::min(display.x/1280.f,display.y/800.f),.75f,1.6f)*settings_.ui_scale);
        ImGui::NewFrame();
        runtime_.content_ui().frame("front-end","frontend",[&]{return observe();},[&](const Json &r){return admit(r);},settings_.ui_scale);
        const auto command=runtime_.console.draw(nullptr,{}, {.destinations=runtime_.destinations});
        quit_|=command.quit; if(!command.destination.empty()) runtime_.travel_request=command.destination;
        if(audio_) {
            audio_->master=settings_.master; audio_->effects=settings_.effects; audio_->music=settings_.music; audio_->muted=settings_.mute;
            audio_->pump_title(options_.capture_audio?audio_rate/30:0);
        }
        ImGui::Render(); int width=0,height=0;drawable_size(runtime_.window(),&width,&height);
        glViewport(0,0,width,height);glClearColor(.04f,.07f,.05f,1);glClear(GL_COLOR_BUFFER_BIT);
        runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        runtime_.draw_feedback("FRONT END",settings_.ui_scale,[&]{return feedback_settings(settings_,input_);});
    }
    void capture(const std::string &name) {
        std::filesystem::create_directories(options_.capture);int width=0,height=0;drawable_size(runtime_.window(),&width,&height);
        Renderer::screenshot(options_.capture/name,width,height);runtime_.swap();
    }
    void finish() {
        arena_.remember(); runtime_.remember_window_settings(settings_);
        if(!options_.settings.empty()) settings_.save(options_.settings,input_);
        runtime_.content_ui().dismiss();
    }
    AppRuntime &runtime_; const FrontMenuOptions &options_; std::span<const SessionDef> modes_; ArenaModeLibrary &arena_;
    Settings settings_; Input input_; net::LanLobby lobby_; std::unique_ptr<Audio> audio_;
    std::vector<MapRecipe> maps_; std::string prepared_,selected_map_; Json model_view_;
    FilePicker file_picker_;FilePicker::Result file_result_;unsigned file_sequence_=0;
    Json model_backups_=Json::object();
    Json model_updates_={{"model",""},{"checkpoint",0},{"rows",Json::array()}};
    std::optional<FrontMenuSelection> selection_; bool quit_=false;std::uint64_t previous_=0;
};
} // namespace
std::optional<FrontMenuSelection> choose_content_play_mode(AppRuntime &runtime,const FrontMenuOptions &options,
    std::span<const SessionDef> modes,ArenaModeLibrary &arena) {
    return ContentFrontMenu(runtime,options,modes,arena).run();
}
} // namespace curved
