#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface_hud.hpp"
#include "ui/character_hud.hpp"
#include "ui/interface/immediate.hpp"
#include "ui/interface/immediate_host.hpp"
#include "ui/team_chat.hpp"
#include "ui/interface_score.hpp"
#include "ui/interface_debug.hpp"
#include "ui/interface_council.hpp"
#include "ui/interface_models.hpp"
#include "ui/interface_spectator.hpp"
#include "ui/interface_sandbox.hpp"
#include "ui/interface_actor.hpp"
#include "ui/interface_combat.hpp"
#include "ui/ui.hpp"
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_opengl3.h>
#include <filesystem>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <cstdio>
#include <iostream>
#include <stdexcept>

using namespace curved;
namespace fs=std::filesystem;
using Json=nlohmann::json;
namespace {
unsigned checks=0;
void require(bool value,const char *message) { ++checks;if(!value)throw std::runtime_error(message); }
void write(const fs::path &path,std::string_view bytes) { std::ofstream out(path,std::ios::binary);out<<bytes; }
void contained(const fs::path &root,const fs::path &path) {
    const auto base=fs::absolute(root).lexically_normal().generic_string()+"/";
    const auto candidate=fs::absolute(path).lexically_normal().generic_string();
    if(!candidate.starts_with(base))throw std::runtime_error("Test path escaped its output owner");
}
void key(AppRuntime &runtime,const Input &input,SDL_Scancode code) {
    SDL_Event event{};event.type=SDL_EVENT_KEY_DOWN;event.key.scancode=code;
    event.key.windowID=SDL_GetWindowID(runtime.window());
    event.key.key=SDL_GetKeyFromScancode(code,SDL_KMOD_NONE,false);runtime.route_event(event,input);
    event.type=SDL_EVENT_KEY_UP;runtime.route_event(event,input);
}
void pointer(AppRuntime &runtime,const Input &input,std::string_view id) {
    const auto geometry=runtime.content_ui().geometry();
    for(const auto &node:geometry.at("elements"))if(node.at("id")==id) {
        SDL_Event event{};event.type=SDL_EVENT_MOUSE_BUTTON_DOWN;event.button.button=SDL_BUTTON_LEFT;
        event.button.x=node.at("x").get<float>()+node.at("width").get<float>()*.5f;
        event.button.y=node.at("y").get<float>()+node.at("height").get<float>()*.5f;
        runtime.route_event(event,input);event.type=SDL_EVENT_MOUSE_BUTTON_UP;runtime.route_event(event,input);return;
    }
    throw std::runtime_error("Native pointer test control is missing");
}
} // namespace
int main(int argc,char **argv) {
    try {
        if(argc!=3 && argc!=4)throw std::runtime_error("Expected repository, evidence and optional C-local state paths");
        const fs::path root=fs::absolute(argv[1]),base=fs::absolute(argv[2]);
        const auto output=base/std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        contained(root,output);fs::create_directories(output);
        const auto state=argc==4?fs::absolute(argv[3])/output.filename():output;
        contained(argc==4?fs::absolute(argv[3]):root,state);fs::create_directories(state);
        const auto reject_widgets=[&](Json operations,const char *message) {
            bool rejected=false;
            try{interface_ui::validate_immediate_plan({{"ops",std::move(operations)},{"requests",Json::array()}});}
            catch(const std::exception &){rejected=true;}
            require(rejected,message);
        };
        reject_widgets(Json::array({{{"op","window_begin"},{"id","unfinished"}}}),"Unbalanced external widget scopes are rejected");
        reject_widgets(Json::array({{{"op","table_column"},{"index",3}}}),"External table operations require an active table");
        reject_widgets(Json::array({{{"op","slider"},{"id","number"},{"value",1},{"min",0},{"max",2},{"format","%n"}}}),"External numeric widgets reject unsafe format conversions");
        reject_widgets(Json::array({{{"op","hit_target"},{"id","empty"},{"size",{0,0}}}}),"External hit targets reject invalid dimensions");
        reject_widgets(Json::array({{{"op","draw"},{"kind","text"},{"value","Invalid"},{"font",-1}}}),"External drawing rejects invalid font sizes");
        reject_widgets(Json::array({{{"op","cursor"},{"anchor","missing"}}}),"External geometry rejects undefined anchors before drawing");
        reject_widgets(Json::array({{{"op","data_table"},{"id","unsafe"},{"source","values"},{"columns",Json::array({{{"label","Value"},{"field","value"},{"format","%n"}}})}}}),"External virtual tables reject unsafe cell formats");
        const auto profile=state/"profile";
        const auto package=state/"active-interface";
        if(fs::exists(package))throw std::runtime_error("Use a fresh interface test output directory");
        fs::copy(root/"assets/ui/interface",package,fs::copy_options::recursive);
        SDL_SetEnvironmentVariable(SDL_GetEnvironment(),"CURVED_UI_PACKAGE",package.string().c_str(),true);
        const auto dimension=[](const char *name,int fallback){const auto *value=std::getenv(name);return value?std::stoi(value):fallback;};
        const int width=dimension("CURVED_INTERFACE_TEST_WIDTH",1280),height=dimension("CURVED_INTERFACE_TEST_HEIGHT",800);
        AppRuntime runtime;Input input;Settings settings;
        if(const auto *value=std::getenv("CURVED_INTERFACE_TEST_SCALE"))settings.ui_scale=std::stof(value);
        runtime.feedback.configure(root/"assets",profile);
        runtime.initialize({.width=width,.height=height,.hidden=true,.silent_audio=true},root/"assets");
        runtime.combat_models.use_profile(root/"assets",profile);
        const auto catalog=load_catalog(root/"assets",{});
        const Terrain terrain(catalog.maps.front(),8147);
        World world(catalog,terrain,true,40);world.ai=world.combat=false;world.reinforce_rate=0;
        UiState ui;ui.front_menu_available=true;CameraRig camera;TeamChatOverlay chat;bool show_chat=false;
        const auto begin_native=[&] {
            runtime.new_frame();configure_hud_scale(hud_viewport_scale(static_cast<float>(width),static_cast<float>(height),settings.ui_scale));ImGui::NewFrame();
        };
        const auto frame=[&] {
            begin_native();
            const auto request=draw_shell(ui,world,camera,settings,input,runtime);
            if(!ui.menu && world.possessed())draw_content_character_hud(runtime,world,world.possessed(),input,settings,false,true);
            runtime.console.draw(&world,ui.selected);
            if(show_chat)chat.draw_content(runtime.content_ui(),world,input,world.inspect(world.possessed())->faction,true);
            if(request.save)settings.save(profile/"settings.json",input);
            ImGui::Render();glViewport(0,0,width,height);glClearColor(.05f,.09f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);
            runtime.draw_content_ui();ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            runtime.draw_feedback("INTERFACE QUALIFICATION",settings.ui_scale,[&]{return Json{{"settings",{{"master",settings.master}}}};});
            return request;
        };
        const auto cast_checks=[&] {
            World casting(catalog,terrain,false,8,std::span<const PropPlacement>{},false);
            casting.ai=false;casting.reinforce_rate=0;
            const auto point=terrain.surface(h3::origin());
            const auto archer=casting.spawn("core:archer",0,point);
            require(archer && casting.teleport(archer,point) && casting.possess(archer),"Cast HUD fixture uses native spawn and possession");
            const auto cast_frame=[&] {
                begin_native();draw_content_character_hud(runtime,casting,archer,input,settings,false,true);
                ImGui::Render();glClearColor(.05f,.09f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);
                runtime.draw_content_ui();ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                require(runtime.content_ui().error().empty(),"The shared cast bar mounts through the stock retained package");
                return runtime.content_ui().geometry();
            };
            const auto node=[&](const Json &geometry,std::string_view id)->Json {
                for(const auto &item:geometry.at("elements"))if(item.at("id")==id)return item;
                return Json::object();
            };
            require(casting.use_mount(archer),"Native cast HUD fixture starts a legal mount cast");
            for(unsigned tick=0;tick<45;++tick)casting.step();
            auto geometry=cast_frame();
            const auto observed=observe_actor_cast(casting,*casting.inspect(archer));
            require(observed.at("active") && observed.at("kind")=="mount" && observed.at("elapsed")==1.5 && observed.at("duration")==3.,
                "Mount cast observation uses the exact simulation deadline");
            require(node(geometry,"cast-stage").at("inner")=="Mounting" && node(geometry,"cast-time").at("inner")=="1.5 s",
                "The mounting bar shows its action and remaining native seconds");
            const auto bar=node(geometry,"cast-bar"),actions=node(geometry,"ability-bar");
            require(bar.at("x").get<float>()>=0 && bar.at("x").get<float>()+bar.at("width").get<float>()<=width+.5f &&
                    bar.at("y").get<float>()>=0 && bar.at("y").get<float>()+bar.at("height").get<float>()<=actions.at("y").get<float>()+.5f,
                "The cast bar stays inside the selected viewport above the action bar");
            const auto resources=node(geometry,"character-panel");
            require(bar.at("x").get<float>()>=resources.at("x").get<float>()+resources.at("width").get<float>() ||
                    bar.at("x").get<float>()+bar.at("width").get<float>()<=resources.at("x").get<float>() ||
                    bar.at("y").get<float>()+bar.at("height").get<float>()<=resources.at("y").get<float>()+.5f,
                "The cast bar clears the character resources at compact sizes and enlarged text");
            const auto fill=node(geometry,"cast-fill"),track=node(geometry,"cast-track");
            require(std::abs(fill.at("width").get<float>()/track.at("client_width").get<float>()-.5f)<.02f,
                "The retained gold fill reflects native half-cast progress");
            write(output/"cast-mount-bounds.json",geometry.dump(2));Renderer::screenshot(output/"cast-mount.bmp",width,height);
            for(unsigned tick=0;tick<45;++tick)casting.step();
            geometry=cast_frame();
            require(casting.inspect(archer)->mount.riding() && node(geometry,"cast-stage").at("inner")=="Complete",
                "Native mount completion flashes the completed cast");
            for(unsigned tick=0;tick<18;++tick)casting.step();
            geometry=cast_frame();
            require(node(geometry,"cast-bar").empty(),"A completed cast clears after its short presentation hold");
            require(casting.use_mount(archer),"Cast HUD fixture dismounts through native admission");
            for(unsigned tick=0;tick<60;++tick)casting.step();
            require(casting.use_mount(archer),"Cast HUD fixture starts another real cast");
            casting.step();cast_frame();
            casting.player_intent({.north=1,.target={},.facing=true});casting.step();
            geometry=cast_frame();
            require(!casting.inspect(archer)->mount.casting() && node(geometry,"cast-name").at("inner")=="Interrupted",
                "Moving interrupts the native mount and shows the stopped cast");
            Renderer::screenshot(output/"cast-interrupted.bmp",width,height);
            casting.player_intent({.primary=true,.target={},.facing=true});casting.step();
            for(unsigned tick=0;tick<15;++tick)casting.step();
            geometry=cast_frame();
            require(casting.inspect(archer)->weapon.phase==WeaponPhase::Draw && node(geometry,"cast-time").at("inner")=="Ready",
                "A fully drawn held bow keeps its cast bar ready until native release");
            Renderer::screenshot(output/"cast-bow-ready.bmp",width,height);
            casting.player_intent({.target={},.facing=true});casting.step();
            geometry=cast_frame();
            require(casting.inspect(archer)->weapon.phase==WeaponPhase::Recover && node(geometry,"cast-stage").at("inner")=="Complete",
                "A native shot release completes the preparation bar");
            unsigned site=0;
            for(const auto &[role,kind]:std::array<std::pair<const char *,const char *>,2>{{{"core:arcanist","charge"},{"core:catapult","load"}}}) {
                const auto at=terrain.surface(terrain.space().offset(point,5+5*site++,0,0));
                const auto body=casting.spawn(role,0,at);
                require(body && casting.teleport(body,at) && casting.possess(body),"Another timed weapon uses native spawn and possession");
                casting.player_intent({.target={},.facing=true});
                for(unsigned tick=0;tick<20;++tick)casting.step();
                casting.player_intent({.primary=true,.target={},.facing=true});casting.step();
                const auto cast=observe_actor_cast(casting,*casting.inspect(body));
                require(cast.at("active") && cast.at("kind")==kind && cast.at("duration").get<double>()>0,
                    "Spell charge and siege loading share bounded native cast observations");
            }
        };
        if(std::getenv("CURVED_INTERFACE_TEST_CASTS_ONLY")) {
            cast_checks();
            write(output/"result.json",Json{{"success",true},{"checks",checks},{"casts_only",true},{"physical_devices",false}}.dump(2));
            std::cout<<"PASS: "<<checks<<" cast HUD checks with native mount, bow, spell and siege actions\n";
            return 0;
        }
        const auto event=[&](Json value){runtime.content_ui().enqueue(std::move(value));return frame();};
        {
            unsigned loading_requests=0;
            const auto loading=[&](const std::string &name,const std::string &message,const char *capture) {
                begin_native();
                runtime.content_ui().frame("loading-check","loading",[&] {
                    return Json{{"capabilities",Json::array()},{"loading",{{"label",name},{"message",message}}}};
                },[&](const Json &) {++loading_requests;return Json{{"accepted",false},{"message","Loading is observational"}};},settings.ui_scale);
                ImGui::Render();glViewport(0,0,width,height);glClearColor(.04f,.07f,.05f,1);glClear(GL_COLOR_BUFFER_BIT);
                runtime.draw_content_ui();ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                require(runtime.content_ui().document()=="loading" && runtime.content_ui().error().empty(),"The package loading role renders without a native bridge fault");
                const auto geometry=runtime.content_ui().geometry();
                bool label=false,backdrop=false,compact=false,back=false,heading=false,progress=false,text_fits=true;
                for(const auto &node:geometry.at("elements")) {
                    const auto id=node.at("id").get<std::string>();
                    if(id=="loading-label")label=node.at("inner")=="Loading "+name;
                    if(id=="menu-backdrop")backdrop=!node.at("image_source").get<std::string>().empty();
                    if(id=="back")back=true;
                    if(id=="page-title")heading=true;
                    if(id=="loading-message")progress=node.at("inner")==message;
                    if(id=="loading-label" || id=="loading-message")text_fits &= node.at("client_width").get<float>()+.5f>=node.at("scroll_width").get<float>();
                    if(id=="frame") {
                        const float x=node.at("x"),y=node.at("y"),w=node.at("width"),h=node.at("height");
                        compact=w<width*.75f && h<height*.3f && std::abs(x+w*.5f-width*.5f)<2 && std::abs(y+h*.5f-height*.5f)<2;
                    }
                }
                write(output/(std::string(capture)+".json"),geometry.dump(2));Renderer::screenshot(output/(std::string(capture)+".bmp"),width,height);
                if(!compact || back || heading || !text_fits)std::cerr<<geometry.dump(2)<<'\n';
                require(label && backdrop,"Loading retains the original name caption and procedural chart backdrop");
                require(compact && !back && !heading,"Loading uses a compact centered card without menu chrome or a Back button");
                require(text_fits,"Loading captions and progress fit inside their status card");
                require(message.empty()?!progress:progress,"Loading preserves progress messages while hiding the empty message row");
            };
            loading("Tideglass Reach","","loading-native");
            runtime.content_ui().enqueue({{"type","back"}});
            loading("Tideglass Reach","Preparing scenery...\nPlease wait while the battlefield is built.","loading-progress-native");
            require(loading_requests==0,"Loading navigation cannot submit a native command");
            runtime.content_ui().dismiss();
            if(std::getenv("CURVED_INTERFACE_LOADING_ONLY")) {
                write(output/"result.json",Json{{"success",true},{"checks",checks},{"case","loading"},{"width",width},{"height",height},{"ui_scale",settings.ui_scale}}.dump(2));
                std::cout<<"PASS: "<<checks<<" focused loading interface checks\n";return 0;
            }
        }
        frame();
        require(runtime.content_ui().active(),"Normal native session owns an active external interface");
        require(runtime.content_ui().document()=="pause","External entrypoint selects the native session menu");
        {
            const auto visible_control=[&](std::string_view id) {
                const auto layout=runtime.content_ui().geometry();
                const Json *body=nullptr,*control=nullptr;
                for(const auto &node:layout.at("elements")) {
                    if(node.at("id")=="content")body=&node;
                    if(node.at("id")==id)control=&node;
                }
                if(!body || !control || body->at("height").get<float>()<24 || control->at("height").get<float>()<20)return false;
                const float x=control->at("x"),y=control->at("y"),w=control->at("width"),h=control->at("height");
                const float bx=body->at("x"),by=body->at("y"),bw=body->at("width"),bh=body->at("height");
                return x>=bx-1 && y>=by-1 && x+w<=bx+bw+1 && y+h<=by+bh+1 && x>=0 && y>=0 && x+w<=width+1 && y+h<=height+1;
            };
            write(output/"session-entry.json",runtime.content_ui().geometry().dump(2));
            Renderer::screenshot(output/"session-entry.bmp",width,height);
            require(visible_control("pause-character"),"A loaded battleground exposes an unclipped Character and team button instead of a title-only card");
            pointer(runtime,input,"pause-character");frame();
            require(runtime.content_ui().document()=="deployment","A real pointer click opens deployment from the initial battle menu");
            require(visible_control("join-1"),"The initial deployment flow exposes an unclipped native Join control");
            write(output/"entry-deployment.json",runtime.content_ui().geometry().dump(2));
            Renderer::screenshot(output/"entry-deployment.bmp",width,height);
            event({{"type","back"}});
            require(runtime.content_ui().document()=="pause","Deployment returns to the session menu without starting the world");
            if(std::getenv("CURVED_INTERFACE_ENTRY_ONLY")) {
                write(output/"result.json",Json{{"success",true},{"checks",checks},{"case","session-entry"},{"width",width},{"height",height},{"ui_scale",settings.ui_scale}}.dump(2));
                std::cout<<"PASS: "<<checks<<" focused battleground entry interface checks\n";return 0;
            }
        }
        event({{"action","resume"}});
        require(ui.menu,"An unavailable Resume capability cannot start the world");
        event({{"action","navigate"},{"value","audio"}});
        require(runtime.content_ui().document()=="audio","Native session reaches authored Audio settings");
        event({{"action","setting-number"},{"field","master"},{"value","0.81"}});
        require(settings.master<.5f,"Settings drafts do not change native preferences before Apply");
        const auto applied=event({{"action","settings-apply"}});
        require(applied.save && std::abs(settings.master-.81f)<.001f,"Apply updates the actual native settings owner");
        Settings loaded;Input saved;
        require(loaded.load(profile/"settings.json",saved)==SettingsLoad::Loaded && std::abs(loaded.master-.81f)<.001f,
            "The normal save path persists interface changes to the isolated profile");
        event({{"action","setting-number"},{"field","master"},{"value","4"}});
        event({{"action","settings-apply"}});
        require(std::abs(settings.master-.81f)<.001f,"An invalid script preference cannot bypass native bounds");
        event({{"action","settings-discard"}});
        const bool mute_before=settings.mute;
        pointer(runtime,input,"checkbox-mute");frame();
        require(settings.mute==mute_before,"A checkbox draft waits for Apply");
        event({{"action","settings-apply"}});
        require(settings.mute!=mute_before,"The restored checkbox changes the actual native preference");
        event({{"action","navigate"},{"value","controls"}});
        event({{"action","bind"},{"value",std::to_string(static_cast<unsigned>(Action::Forward))}});
        require(runtime.content_ui().captures_key(),"Authored controls can request a next-key capture");
        key(runtime,input,SDL_SCANCODE_S);frame();
        require(input.binding(Action::Forward)==SDL_SCANCODE_S && input.binding(Action::Back)==SDL_SCANCODE_W,
            "Native input conflict handling swaps real saved bindings");
        event({{"action","bind"},{"value","4294967296"}});key(runtime,input,SDL_SCANCODE_Q);frame();
        require(input.binding(Action::Forward)==SDL_SCANCODE_S && input.binding(Action::Back)==SDL_SCANCODE_W,
            "An overflowing content action identity cannot alias a real input binding");
        event({{"action","navigate"},{"value","audio"}});
        event({{"action","setting-number"},{"field","master"},{"value","0.37"}});
        key(runtime,input,SDL_SCANCODE_F10);frame();
        require(runtime.feedback.open(),"Feedback opens over the retained external settings page");
        Renderer::screenshot(output/"feedback-over-interface.bmp",width,height);
        key(runtime,input,SDL_SCANCODE_ESCAPE);frame();
        require(!runtime.feedback.open() && runtime.content_ui().document()=="audio","Closing feedback restores the same interface page");
        event({{"action","settings-apply"}});
        require(std::abs(settings.master-.37f)<.001f,"The covered settings draft survives native feedback lifecycle");
        Renderer::screenshot(output/"settings-applied.bmp",width,height);
        event({{"action","navigate"},{"value","teams"}});
        event({{"action","team-select"},{"value",catalog.factions.front().id}});
        runtime.content_ui().edit("team-mode-1","Learn");frame();
        require(settings.teams.at(catalog.factions.front().id).mode==combat_ai::Mode::Learn,
            "The authored direct mode selector reaches native team settings");
        pointer(runtime,input,"team-mode-1");frame();
        write(output/"mode-before-keys.json",runtime.content_ui().geometry().dump(2));
        Renderer::screenshot(output/"restored-mode-choices.bmp",width,height);
        key(runtime,input,SDL_SCANCODE_UP);frame();key(runtime,input,SDL_SCANCODE_UP);frame();
        key(runtime,input,SDL_SCANCODE_RETURN);frame();
        write(output/"mode-after-keys.json",runtime.content_ui().geometry().dump(2));
        require(settings.teams.at(catalog.factions.front().id).mode==combat_ai::Mode::Off,
            "Scripted is directly selectable without cycling through Frozen or Learn");
        Renderer::screenshot(output/"restored-teams.bmp",width,height);
        write(output/"restored-teams.json",runtime.content_ui().geometry().dump(2));
        const auto none=event({{"action","team-none"}});
        require(none.spawn_roster_changed && settings.teams.at(catalog.factions.front().id).classes &&
            settings.teams.at(catalog.factions.front().id).classes->empty(),"Authored team roster controls update the actual native roster preference");
        const auto all=event({{"action","team-all"}});
        require(all.spawn_roster_changed && !settings.teams.at(catalog.factions.front().id).classes,"All classes restores the scenario-owned roster default");
        event({{"action","navigate"},{"value","models"}});
        require(runtime.content_ui().document()=="models","The session observes the real installed model library");
        const auto model_buttons=[&] {
            unsigned count=0;const auto layout=runtime.content_ui().geometry();
            for(const auto &node:layout.at("elements")) {
                const auto id=node.at("id").get<std::string>();
                if(id.starts_with("model-") && id.size()>6 && id[6]>='0' && id[6]<='9')++count;
            }
            return count;
        };
        const auto all_models=model_buttons();event({{"action","model-search"},{"value","Grokfast"}});
        require(model_buttons()>0 && model_buttons()<all_models,"Restored model search filters the real installed family list");
        event({{"action","model-search"},{"value",""}});require(model_buttons()==all_models,"Clearing model search restores the complete list");
        event({{"action","navigate"},{"value","deployment"}});
        require(runtime.content_ui().document()=="deployment","Authored deployment consumes actual catalog choices");
        event({{"action","deployment-faction"},{"value",catalog.factions[1].id}});
        require(ui.spawn_faction==1 && !world.possessed(),"The interface selects a kingdom for deployment sites before spawning a body");
        event({{"action","deployment-faction"},{"value",catalog.factions[0].id}});
        event({{"action","deployment-role"},{"value","core:archer"}});
        const auto &faction=catalog.factions.front();
        event({{"action","deployment-team"},{"value",faction.id}});
        require(world.possessed() && !ui.menu && ui.started,"The interface deploys through World::start_player");
        const auto body=world.possessed();
        require(world.inspect(body)!=nullptr,"The admitted player identity is live in native World storage");
        require(runtime.content_ui().document()=="hud","The shared possessed-character HUD is supplied by the external package");
        auto hud_geometry=runtime.content_ui().geometry();
        unsigned pictures=0;
        for(const auto &node:hud_geometry.at("elements"))
            if(node.at("id").get<std::string>().starts_with("ability-picture-") && node.at("width").get<float>()>0 &&
                node.at("image_source").get<std::string>().starts_with("interface-vector:"))++pictures;
        require(pictures>=3,"External action buttons retain visible image elements for the actor's abilities");
        for(const auto &node:hud_geometry.at("elements"))if(node.at("id").get<std::string>().starts_with("ability-"))
            require(node.at("x").get<float>()>=-.5f && node.at("x").get<float>()+node.at("width").get<float>()<=width+.5f,
                "The icon action bar stays within the viewport at the selected text size");
        write(output/"restored-hud.json",hud_geometry.dump(2));
        // Compare the migrated layout with the retained original composer, using
        // the same actor, actual font metrics and viewport; no simulation step.
        begin_native();draw_character_hud(world,body,input,runtime.icons,false,false);
        Json original=Json::object();
        for(const auto &[id,window]:std::array<std::pair<const char *,const char *>,2>{{
            {"character-panel","##shared-character-resources"},{"ability-bar","##shared-character-abilities"}}}) {
            const auto *native=ImGui::FindWindowByName(window);
            require(native!=nullptr,"The original native HUD exposes its reference window");
            original[id]={{"x",native->Pos.x},{"y",native->Pos.y},{"width",native->Size.x},{"height",native->Size.y}};
        }
        ImGui::Render();glClearColor(.05f,.09f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        Renderer::screenshot(output/"character-original-reference.bmp",width,height);
        for(const auto &node:hud_geometry.at("elements"))if(original.contains(node.at("id").get<std::string>()))
            for(const auto *axis:{"x","y","width","height"})
                require(std::abs(node.at(axis).get<float>()-original.at(node.at("id").get<std::string>()).at(axis).get<float>())<2,
                    "External HUD panels retain the original rendered bounds at this viewport and text scale");
        write(output/"original-hud-bounds.json",original.dump(2));
        cast_checks();
        frame();
        {
            auto &actor=*const_cast<Actor *>(world.inspect(body));const auto before=actor;
            actor.ward_until=world.time()+10;actor.ward_health=25;actor.ward_faction=actor.faction;
            actor.debuffs.push_back({.id=dazed_effect,.expires=world.stats().ticks+60});frame();
            const auto statuses=runtime.content_ui().geometry();bool dazed=false,ward_amount=false,ward_art=false;
            for(const auto &node:statuses.at("elements")) {
                if(node.at("id")=="character-status")dazed=node.at("inner").get<std::string>().starts_with("Dazed ");
                if(node.at("id")=="pool-1-amount")ward_amount=node.at("inner").get<std::string>().find("+25")!=std::string::npos;
                if(node.at("id")=="pool-1-overflow-image")ward_art=node.at("image_source").get<std::string>().starts_with("data:image/svg+xml,");
            }
            require(dazed && ward_amount && ward_art,"Native Dazed and ward facts retain the original status, absorption amount and striped overflow art");
            Renderer::screenshot(output/"character-status-ward.bmp",width,height);
            actor.ward_until=before.ward_until;actor.ward_health=before.ward_health;actor.ward_faction=before.ward_faction;actor.debuffs=before.debuffs;
        }
        frame();
        world.combat=true;
        for(unsigned tick=0;tick<16;++tick)world.step();
        frame();pointer(runtime,input,"ability-2");frame();world.step();
        require(world.inspect(body)->camouflage_until>world.time(),"An authored ability button reaches the native command queue and admits the real camouflage effect");
        frame();
        Renderer::screenshot(output/"character-native.bmp",width,height);
        runtime.console.set_open(true);frame();
        runtime.content_ui().widget_event("console",{{"type","change"},{"action","command"},{"value","hel"}});frame();
        frame();
        key(runtime,input,SDL_SCANCODE_TAB);frame();frame();
        if(std::string(runtime.console.command)!="help") {
            Renderer::screenshot(output/"console-failure.bmp",width,height);
            std::cerr<<"Console draft after Tab: ["<<runtime.console.command<<"] bridge: "<<runtime.content_ui().error()<<'\n';
        }
        require(std::string(runtime.console.command)=="help","The external console retains native Tab completion");
        key(runtime,input,SDL_SCANCODE_RETURN);frame();
        require(!runtime.console.buffer.history.empty() && runtime.console.buffer.history.back()=="help",
            "The external console editor submits through the existing native command owner");
        frame();frame();key(runtime,input,SDL_SCANCODE_UP);frame();frame();
        require(std::string(runtime.console.command)=="help","The external console retains native history recall");
        Renderer::screenshot(output/"console-native.bmp",width,height);
        key(runtime,input,SDL_SCANCODE_ESCAPE);frame();
        require(!runtime.console.open,"The external console preserves the normal close shortcut");
        SDL_Event chat_key{};chat_key.type=SDL_EVENT_KEY_DOWN;chat_key.key.scancode=input.binding(Action::Chat);
        show_chat=true;require(chat.shortcut(chat_key,input,true),"The normal chat shortcut opens the external editor");frame();
        runtime.content_ui().widget_event("team-chat",{{"type","submit"},{"action","draft"},{"value","Interface integration message"}});frame();
        const int chat_team=world.inspect(body)->faction;
        require(!chat.open() && !world.team_chat(chat_team).empty() && world.team_chat(chat_team).back().text=="Interface integration message",
            "External team chat reaches the actual native speaker and faction channel");
        const auto messages_before=world.team_chat(chat_team).size();chat.shortcut(chat_key,input,true);frame();
        runtime.content_ui().widget_event("team-chat",{{"type","submit"},{"action","draft"},{"value","Invalid\nmessage"}});frame();frame();
        require(chat.open() && world.team_chat(chat_team).size()==messages_before,"The external editor preserves rejected drafts and cannot bypass native chat text validation");
        Renderer::screenshot(output/"chat-native.bmp",width,height);chat.close();show_chat=false;frame();
        {
            world.release();require(spectatable_actor(world,body)!=nullptr,"Watch mode exposes the existing live actor as a native spectator target");
            ui.spectated=body;
            const auto spectator_frame=[&] {
                begin_native();const auto result=draw_content_spectator_hud(runtime,ui,world,settings,input);
                ImGui::Render();glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());return result;
            };
            spectator_frame();spectator_frame();require(runtime.content_ui().error().empty(),"Package spectator controls observe a real live native actor");
            Renderer::screenshot(output/"spectator-package.bmp",width,height);
            const bool first_person=settings.character_first_person;
            runtime.content_ui().widget_event("spectator-hud",{{"type","activate"},{"action","camera"}});
            require(spectator_frame().save && settings.character_first_person!=first_person,"The authored spectator camera control preserves the native preference and save request");
            runtime.content_ui().widget_event("spectator-hud",{{"type","activate"},{"action","stop"}});spectator_frame();
            require(!ui.spectated && !world.possessed() && world.inspect(body),"Stopping external spectating preserves the live actor and native Watch state");
            require(world.possess(body) && world.possessed()==body,"The same native player body remains available after the spectator controls close");
        }
        {
            const auto original=settings.combat_ai_model;auto copied=original;
            apply_interface_model({{"type","model.copy"},{"model",interface_model_key(original)},{"checkpoint",0},{"name","Interface checkpoint copy"}},runtime.combat_models,copied);
            require(copied!=original && settings.combat_ai_model==original,"Copying through the model adapter preserves the chosen active default until Use is requested");
            const auto query=Json{{"model",interface_model_key(copied)},{"checkpoint",0}};
            const auto path=interface_model_checkpoint_path(runtime.combat_models,query);
            require(!path.empty() && fs::is_regular_file(fs::path(std::u8string(reinterpret_cast<const char8_t *>(path.data()),path.size()))),"Copy path resolves the actual profile-owned checkpoint");
            auto backup_request=query;backup_request["type"]="model.backup";
            apply_interface_model(backup_request,runtime.combat_models,copied);
            auto copied_backup=copied;auto copy_request=query;copy_request["type"]="model.copy_backup";copy_request["backup"]=0;copy_request["name"]="Interface backup copy";
            apply_interface_model(copy_request,runtime.combat_models,copied_backup);
            require(copied_backup!=copied && copied_backup.weights==copied.weights,"Copy backup as model creates an independent model in the same validated family");
            const auto updates=observe_interface_model_updates(runtime.combat_models,query);
            const auto &copied_entry=interface_model(runtime.combat_models,interface_model_key(copied));
            const auto checkpoint=runtime.combat_models.checkpoints(copied_entry.id).front();const auto saved_backups=runtime.combat_models.backups(checkpoint);
            for(unsigned i=0;i<67;++i){char name[24]{};std::snprintf(name,sizeof(name),"%016x.bin",1000000+i);fs::create_hard_link(saved_backups.front().path,saved_backups.front().path.parent_path()/name);}
            auto page_query=query;page_query["offset"]=0;const auto first_page=observe_interface_model_backups(runtime.combat_models,page_query);
            page_query["offset"]=64;const auto next_page=observe_interface_model_backups(runtime.combat_models,page_query);
            require(first_page.at("rows").size()==64 && first_page.at("total").get<unsigned>()>64,"Model backups expose a bounded first page and their complete inventory");
            require(!next_page.at("rows").empty() && next_page.at("rows")[0].at("index")==64,"Older backups retain their actual native selection indices beyond the first page");
            require(!updates.at("rows").empty(),"Restored training-update inspection reads the native checkpoint's class counters");
            const auto details=observe_interface_models(runtime.combat_models,copied,true);
            require(!details.at("models").empty(),"The expanded model metadata preserves the installed model catalog");
        }
        {
            UiState sandbox;sandbox.menu=false;sandbox.started=true;sandbox.selected=body;
            const auto saved_camera=camera;const auto saved_speed=settings.speed;const bool saved_first=settings.character_first_person;
            camera.first_person=settings.character_first_person;
            const auto sandbox_frame=[&] {
                begin_native();const auto result=draw_content_sandbox(sandbox,world,camera,settings,input,runtime,
                    {{"counter",{0,0}},{"arena_height",0},{"aspect",double(width)/height}},[](const Json &node){ImGui::Dummy({node.at("size")[0].get<float>(),node.at("size")[1].get<float>()});});
                ImGui::Render();glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                require(runtime.content_ui().error().empty(),"The live sandbox view renders through its external presenter");return result;
            };
            sandbox_frame();const auto control_frame=sandbox_frame();
            require(control_frame.output.at("metrics").contains("controls"),"The package reports its actual character-control rectangle for native score placement");
            Renderer::screenshot(output/"sandbox-character-package.bmp",width,height);
            runtime.content_ui().widget_event("sandbox",{{"type","activate"},{"action","camera"}});
            require(sandbox_frame().requests.save && settings.character_first_person!=saved_first,"The package character camera control preserves the native preference and save command");
            world.release();sandbox_frame();sandbox_frame();Renderer::screenshot(output/"sandbox-observer-package.bmp",width,height);
            runtime.content_ui().widget_event("sandbox",{{"type","activate"},{"action","speed"},{"value",2.}});
            require(sandbox_frame().requests.save && settings.speed==2.,"The external sandbox speed control reaches the existing preference owner");
            runtime.content_ui().widget_event("sandbox",{{"type","activate"},{"action","speed"},{"value",8.}});sandbox_frame();
            require(settings.speed==2.,"A replacement presenter cannot admit unsupported sandbox speeds");
            runtime.content_ui().widget_event("sandbox",{{"type","activate"},{"action","atlas"}});sandbox_frame();sandbox_frame();
            require(sandbox.atlas,"The external sandbox opens the tactical map with the native roster");
            Renderer::screenshot(output/"sandbox-tactical-package.bmp",width,height);
            runtime.content_ui().widget_event("sandbox",{{"type","activate"},{"action","atlas-close"}});sandbox_frame();
            runtime.content_ui().widget_event("sandbox",{{"type","activate"},{"action","maps"}});sandbox_frame();sandbox_frame();
            require(sandbox.maps,"The restored battlefield editor is available through the package");
            runtime.content_ui().widget_event("sandbox",{{"type","change"},{"action","seed"},{"value",12345}});sandbox_frame();
            runtime.content_ui().widget_event("sandbox",{{"type","activate"},{"action","map-enter"},{"value",0}});
            const auto rebuild=sandbox_frame().requests;
            require(rebuild.rebuild && rebuild.map==0 && rebuild.seed==12345 && !sandbox.maps,"The package battlefield control preserves the validated map and seed rebuild request");
            require(world.possess(body),"Sandbox view checks preserve the existing live body");camera=saved_camera;settings.speed=saved_speed;settings.character_first_person=saved_first;
        }
        const auto isolated_widgets=[&](std::string_view key,std::string_view role,Json observed,const interface_ui::ImmediateServices &services=interface_ui::ImmediateServices{}) {
            begin_native();
            runtime.content_ui().widgets(key,role,[&]{return observed;},[](const Json &){return Json{{"accepted",false}};},services);
            ImGui::Render();glViewport(0,0,width,height);glClearColor(.05f,.09f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            require(runtime.content_ui().error().empty(),"The external tool plan renders without a native bridge error");
        };
        {
            std::ifstream file(root/"tests/fixtures/interface-coppermere.json");auto copper=Json::parse(file);
            interface_ui::ImmediateServices services;services.canvases["map"]=[](const Json &node){ImGui::Dummy({node.at("size")[0].get<float>(),node.at("size")[1].get<float>()});};
            isolated_widgets("copper-fixture","coppermere",copper,services);isolated_widgets("copper-fixture","coppermere",copper,services);
            Renderer::screenshot(output/"coppermere-hud-fixture.bmp",width,height);
            copper["map"]=true;isolated_widgets("copper-fixture","coppermere",copper,services);isolated_widgets("copper-fixture","coppermere",copper,services);
            Renderer::screenshot(output/"coppermere-map-fixture.bmp",width,height);
            copper["phase"]=3;copper["winner"]=0;
            isolated_widgets("copper-fixture","coppermere",copper,services);isolated_widgets("copper-fixture","coppermere",copper,services);
            Renderer::screenshot(output/"coppermere-results-fixture.bmp",width,height);
        }
        {
            const auto team=[&](std::string label,unsigned score,unsigned flag,std::array<float,3> color) {
                return Json{{"name",label},{"label",label},{"score",score},{"flag",flag},{"color",color},{"kills",7}};
            };
            Json gulch={{"capabilities",Json::array()},{"phase",2},{"paused",false},{"map",false},{"scores",false},{"spectator",false},{"actor",true},{"player_team",0},
                {"teams",Json::array({team("Iron",1,0,{.18f,.48f,.86f}),team("Ashen",2,1,{.85f,.2f,.14f})})},{"goal",3},{"buffs",{10.,0.,0.}},
                {"respawn",0},{"countdown",0},{"message","The Iron Banner has the flag"},{"recent",true},{"flag_action",3},{"own_away",false},
                {"bindings",{{"atlas","Tab"},{"activate","E"}}},{"aspect",.645},{"map_hints",Json::array()},{"map_halls",Json::array()}, {"reading",nullptr}};
            interface_ui::ImmediateServices services;services.canvases["map"]=[](const Json &node){ImGui::Dummy({node.at("size")[0].get<float>(),node.at("size")[1].get<float>()});};
            isolated_widgets("gulch-fixture","gulch",gulch,services);isolated_widgets("gulch-fixture","gulch",gulch,services);
            Renderer::screenshot(output/"gulch-hud-fixture.bmp",width,height);
            gulch["map"]=true;isolated_widgets("gulch-fixture","gulch",gulch,services);isolated_widgets("gulch-fixture","gulch",gulch,services);
            Renderer::screenshot(output/"gulch-map-fixture.bmp",width,height);
            gulch["phase"]=3;gulch["goal"]=-1;
            isolated_widgets("gulch-fixture","gulch",gulch,services);isolated_widgets("gulch-fixture","gulch",gulch,services);
            Renderer::screenshot(output/"gulch-results-fixture.bmp",width,height);
        }
        {
            Json labels={{"capabilities",Json::array()},{"prompt","E   Sit and eat"},{"plates",Json::array({
                {{"id",0},{"name",true},{"bar",true},{"label","Archer 11"},{"x",width*.5},{"size",1.},{"font",21.},{"name_origin",{width*.5-40,height*.30}},
                    {"bar_top",height*.30+24},{"opacity",1.},{"relation",1},{"color",{.18,.48,.86}},{"pools",observe_actor_pool_rows(*world.inspect(body))}}})},{"texts",Json::array()}};
            for(unsigned kind=0;kind<6;++kind)labels["texts"].push_back({{"kind",kind},{"amount",25.},{"age",.2},{"font",18.},{"pos",{width*.2+kind*width*.1,height*.6}}});
            isolated_widgets("world-labels-fixture","world-labels",labels);isolated_widgets("world-labels-fixture","world-labels",labels);
            Renderer::screenshot(output/"world-labels-fixture.bmp",width,height);
            require(runtime.content_ui().widget_output("world-labels-fixture").at("names")==Json::array({0}),"The external annotation recipe reports the names it actually draws");
            UiState annotations;annotations.menu=false;Settings annotation_settings=settings;annotation_settings.nameplates=annotation_settings.overhead_resource_bars=true;
            const auto saved_camera=camera;camera.focus(world.inspect(body)->position,20);const auto view=camera.view(terrain.space(),double(width)/height);
            const auto tick=world.stats().ticks;begin_native();draw_world_overlays(annotations,world,view,runtime.icons,annotation_settings,false,nullptr,1.,-1,nullptr,false,nullptr,{},&runtime);ImGui::Render();
            require(runtime.content_ui().error().empty() && world.stats().ticks==tick,"External world labels observe native projection and visibility without advancing the simulation");camera=saved_camera;
        }
        {
            Json isle={{"capabilities",Json::array()},{"phase",2},{"map",false},{"menu",false},{"title","Saltwake Strait"},
                {"teams",Json::array({{{"name","West"},{"label","West"},{"color",{.2,.5,.8}},{"score",600}},{{"name","East"},{"label","East"},{"color",{.8,.2,.1}},{"score",400}}})},
                {"nodes",Json::array({{{"name","Quarry"},{"owner",0},{"claim",-1}},{{"name","Docks"},{"owner",1},{"claim",0}},{{"name","Workshop"},{"owner",-1},{"claim",-1}}})},
                {"gates",Json::array({{{"team",0},{"kind",0},{"pos",{.2,.5}},{"name","West keep"},{"health",800}}})},{"channels",{.6}},
                {"target",1200},{"gate_health",1000},{"winner",-1},{"countdown",0},{"respawn",0},{"player_team",0},{"actor",true},{"carrying",true},
                {"prompt","Open banner"},{"activate","E"},{"notice","West controls Workshop"},{"stats",{{"captures",3},{"gates",1},{"deaths",{4,5}}}}};
            interface_ui::ImmediateServices services;services.canvases["map"]=[](const Json &node){ImGui::Dummy({node.at("size")[0].get<float>(),node.at("size")[1].get<float>()});};
            isolated_widgets("isle-fixture","saltwake",isle,services);isolated_widgets("isle-fixture","saltwake",isle,services);Renderer::screenshot(output/"saltwake-hud-fixture.bmp",width,height);
            isle["map"]=true;isolated_widgets("isle-fixture","saltwake",isle,services);isolated_widgets("isle-fixture","saltwake",isle,services);Renderer::screenshot(output/"saltwake-map-fixture.bmp",width,height);
            isle["map"]=false;isle["phase"]=3;isle["winner"]=0;
            isolated_widgets("isle-fixture","saltwake",isle,services);isolated_widgets("isle-fixture","saltwake",isle,services);Renderer::screenshot(output/"saltwake-results-fixture.bmp",width,height);
            require(runtime.content_ui().widget_output("isle-fixture").at("metrics").at("return").at("id").get<unsigned>()!=0,"The external result menu reports its actual Return button for existing native input diagnostics");
        }
        {
            Json reach={{"capabilities",Json::array()},{"phase",2},{"map",false},{"paused",false},
                {"teams",Json::array({{{"name","West"},{"color",{.2,.5,.8}},{"score",600},{"bases",1}},{{"name","East"},{"color",{.8,.2,.1}},{"score",400},{"bases",1}}})},
                {"sites",Json::array({{{"name","Lighthouse"},{"owner",0},{"challenger",-1},{"remaining",0},{"fraction",0}},{{"name","Waterworks"},{"owner",1},{"challenger",0},{"remaining",15},{"fraction",.5}},{{"name","Mines"},{"owner",1},{"challenger",-1},{"remaining",0},{"fraction",0}}})},
                {"notices",Json::array({{{"text","West is claiming Waterworks"},{"team",0}}})},{"cap",1500},{"remaining",300},{"winner",-1},{"end",0},{"countdown",0},{"waiting",false},
                {"respawn",0},{"channel",1},{"fraction",.6},{"nearby",nullptr},{"mounted",false},{"player_team",0},{"activate","E"},{"buffs",{10.,0.,20.}},
                {"buff_names",{"Swiftness","Renewal","Fury"}},{"breath",15.}};
            interface_ui::ImmediateServices services;services.canvases["map"]=[](const Json &node){ImGui::Dummy({node.at("size")[0].get<float>(),node.at("size")[1].get<float>()});};
            isolated_widgets("reach-fixture","tideglass",reach,services);isolated_widgets("reach-fixture","tideglass",reach,services);Renderer::screenshot(output/"tideglass-hud-fixture.bmp",width,height);
            reach["map"]=true;isolated_widgets("reach-fixture","tideglass",reach,services);isolated_widgets("reach-fixture","tideglass",reach,services);Renderer::screenshot(output/"tideglass-map-fixture.bmp",width,height);
            reach["map"]=false;reach["phase"]=3;reach["winner"]=0;reach["end"]=2;
            isolated_widgets("reach-fixture","tideglass",reach,services);isolated_widgets("reach-fixture","tideglass",reach,services);Renderer::screenshot(output/"tideglass-results-fixture.bmp",width,height);
        }
        {
            Json carts={{"capabilities",Json::array()},{"phase",2},{"atlas",false},{"paused",false},{"scores",false},
                {"teams",Json::array({{{"name","Verdigris"},{"label","Verdigris"},{"color",{.2,.6,.4}},{"score",400},{"kills",6}},{{"name","Ochre"},{"label","Ochre"},{"color",{.8,.5,.2}},{"score",300},{"kills",4}}})},
                {"carts",Json::array({{{"name","North line"},{"active",true},{"owner",0},{"occupants",{2,1}}},{{"name","South line"},{"active",true},{"owner",1},{"occupants",{0,2}}},{{"name","East line"},{"active",false},{"owner",-1},{"occupants",{0,0}}}})},
                {"cap",1500},{"winner",-1},{"countdown",0},{"message","Verdigris captured the north cart"},{"recent",true},{"actor",true},
                {"local_control",{{"name","North line"},{"occupants",{2,1}},{"pressure",.4}}},
                {"points",{{"name","Northern points"},{"operating",true},{"progress",.6},{"cooldown",0},{"mounted",false},{"destination","Crystal depot"}}},
                {"breath",nullptr},{"fallen",false},{"released",false},{"wave",12},{"bindings",{{"atlas","M"},{"activate","E"}}}};
            interface_ui::ImmediateServices services;services.canvases["map"]=[](const Json &node){ImGui::Dummy({node.at("size")[0].get<float>(),node.at("size")[1].get<float>()});};
            isolated_widgets("carts-fixture","cinderlock",carts,services);isolated_widgets("carts-fixture","cinderlock",carts,services);Renderer::screenshot(output/"cinderlock-hud-fixture.bmp",width,height);
            carts["atlas"]=true;isolated_widgets("carts-fixture","cinderlock",carts,services);isolated_widgets("carts-fixture","cinderlock",carts,services);Renderer::screenshot(output/"cinderlock-map-fixture.bmp",width,height);
            carts["atlas"]=false;carts["phase"]=3;carts["winner"]=0;
            isolated_widgets("carts-fixture","cinderlock",carts,services);isolated_widgets("carts-fixture","cinderlock",carts,services);Renderer::screenshot(output/"cinderlock-results-fixture.bmp",width,height);
        }
        {
            // Saved-data rendering fixtures only: no inference, optimizer step,
            // checkpoint load/save or training worker is started here.
            combat_ai::Learner learner(combat_ai::load_profiles(root/"assets/core/combat_ai.lua"),{}, {},{.weights=combat_ai::WeightSet::Standard});
            unsigned model=0;const auto *profile=learner.profile(world.inspect(body)->base,model);require(profile!=nullptr,"The rendering fixture uses the native class-profile identity");
            const auto &layout=combat_ai::network_layout(combat_ai::combat_model(learner.weight_set()).size);
            combat_ai::DecisionTrace decision{};decision.layers.components=layout.components();decision.layers.dense_input.resize(layout.encoded_features*layout.components());decision.layers.encoded.resize(layout.width*layout.components());decision.layers.decision=decision.layers.encoded;decision.layers.residual.resize(layout.residual_width*layout.components());
            for(auto *values:{&decision.layers.previous_hidden,&decision.layers.previous_cell,&decision.layers.input_gate,&decision.layers.forget_gate,&decision.layers.candidate,&decision.layers.output_gate,&decision.layers.hidden,&decision.layers.cell})values->resize(layout.memory_words());
            decision.action=0;decision.mask=1;decision.sense=0;decision.focus=0;decision.terrain_sensing=true;decision.perception=combat_ai::PerceptionDecision{};decision.complex_aim=combat_ai::ComplexAimTrace{};
            decision.contacts[0]=body.ref;decision.input.observation[combat_ai::contact_offset(0)+combat_ai::Present]=1;
            decision.input.observation[combat_ai::contact_offset(0)+combat_ai::Forward]=.5f;
            decision.input.observation[combat_ai::contact_offset(0)+combat_ai::Right]=.25f;
            const auto source_path=package/"widgets/combat-inspector.lua";std::ifstream source_file(source_path);const std::string original{std::istreambuf_iterator<char>(source_file),{}};source_file.close();
            const auto snapshot_tick=world.stats().ticks;CombatInspectorState inspection;inspection.select(body);
            const auto render=[&](const std::string &name) {
                for(unsigned pass=0;pass<3;++pass){begin_native();draw_content_combat_inspector(inspection,world,*world.inspect(body),profile,&decision,&learner,runtime,0);ImGui::Render();}
                glViewport(0,0,width,height);glClearColor(.05f,.09f,.06f,1);glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());Renderer::screenshot(output/("combat-"+name+"-fixture.bmp"),width,height);
                require(runtime.content_ui().error().empty(),"The saved neural snapshot renders through its actual bounded native table services");
            };
            const auto select_tab=[&](std::string_view tab,bool trees) {
                write(source_path,"local original=(function()\n"+original+"\nend)()\nreturn function(view,event,manifest) local p=original(view,event,manifest);for _,batch in ipairs(p.batches) do for _,node in ipairs(batch) do if node.op=='tab_begin' then node.selected=node.id=='"+std::string(tab)+"' end;"+(trees?std::string("if node.op=='tree_begin' or node.op=='collapsing_begin' then node.default_open=true end;"):std::string{})+"end end;return p end");
                require(runtime.content_ui().reload(),"An external presenter selects inspector tabs without native screen changes");
            };
            for(const auto &tab:{"outputs","target","inputs","layers"}){select_tab(tab,true);render(tab);}
            auto valid_layers=std::move(decision.layers);decision.layers={};render("missing-layers");decision.layers=std::move(valid_layers);
            auto autonomous=std::make_shared<combat_ai::AutonomousTrace>();autonomous->output.typed_clocked=true;autonomous->observation.self[combat_ai::AutoEffectiveSideSpeed]=.5f;decision.autonomous=autonomous;
            autonomous->observation.objects[0][combat_ai::AutoPresent]=1;autonomous->observation.objects[0][combat_ai::AutoFocusEligible]=1;autonomous->ids[0]=body.ref;
            for(const auto &tab:{"controls","objects","self","memory","typed","activations"}){select_tab(tab,false);render(std::string("autonomous-")+tab);}
            select_tab("typed",false);runtime.content_ui().widget_event("combat-inspector",{{"type","change"},{"action","filter"},{"value","yaw,-previous"}});render("typed-filtered");
            runtime.content_ui().widget_event("combat-inspector",{{"type","activate"},{"action","debug"}});render("debug-toggle");require(inspection.drawing,"The package debug button changes only the native inspector's drawing flag");
            write(source_path,original);require(runtime.content_ui().reload(),"The stock inspector presenter restores after rendering fixtures");
            require(world.possessed()==body && world.inspect(body) && world.stats().ticks==snapshot_tick,"Saved-data inspector checks preserve the actual player and world without advancing simulation");
        }
        for(const auto &role:{"kilnwater","stormglass","valley"}) {
            std::ifstream file(root/"tests/fixtures"/(std::string("interface-")+role+".json"));auto data=Json::parse(file);
            interface_ui::ImmediateServices services;services.canvases["map"]=[](const Json &node){ImGui::Dummy({node.at("size")[0].get<float>(),node.at("size")[1].get<float>()});};
            const auto key=std::string(role)+"-fixture";
            for(unsigned scene=0;scene<3;++scene) {
                if(std::string_view(role)=="kilnwater"){data["atlas"]=scene==1;if(scene==2){data["phase"]=3;data["winner"]=0;data["decision"]=1;}}
                else if(std::string_view(role)=="stormglass"){data["map"]=scene==1;if(scene==2){data["phase"]=3;data["winner"]=0;}}
                else {data["objectives"]=scene==1;if(scene==2)data["result"]={{"reason",2},{"winner",0}};}
                isolated_widgets(key,role,data,services);isolated_widgets(key,role,data,services);
                Renderer::screenshot(output/(key+"-"+std::to_string(scene)+".bmp"),width,height);
            }
        }
        {
            begin_native();runtime.content_ui().widgets("reload-widget","world-labels",[] {
                return Json{{"capabilities",Json::array()},{"plates",Json::array()},{"texts",Json::array()},{"prompt",nullptr}};
            },[](const Json &){return Json{{"accepted",false}};});
            require(!runtime.content_ui().active(),"A widget-only screen does not require an active primary DOM");
            SDL_Event reload{};reload.type=SDL_EVENT_KEY_DOWN;reload.key.scancode=SDL_SCANCODE_F5;reload.key.mod=SDL_KMOD_CTRL|SDL_KMOD_SHIFT;
            reload.key.windowID=SDL_GetWindowID(runtime.window());
            require(runtime.content_ui().event(reload) && runtime.content_ui().error().empty(),"The normal reload shortcut stages the whole package while only Lua widgets are visible");ImGui::Render();
        }
        {
            auto fault_package=interface_ui::Package::load(root/"assets/ui/interface");
            fault_package.immediate["fault-test"]=R"(local broken=false
return function(view,event,manifest)
  if event.type=="activate" then broken=true end
  return {requests={},ops=broken and {{op="unsupported"}} or {
    {op="window_begin",id="fault-window",label="Fallback",size={400,200}},
    {op="text",value="Last valid presentation"},{op="window_end"}}}
end)";
            fault_package.manifest["immediate_entrypoints"]["fault-test"]="fault-test";
            interface_ui::ImmediateHost host(std::move(fault_package));unsigned commands=0;
            const auto observed=[] {return Json{{"capabilities",Json::array()}};};
            const auto admit=[&](const Json &){++commands;return Json{{"accepted",false}};};
            for(unsigned i=0;i<2;++i){begin_native();host.begin_frame();host.frame("faulted","fault-test",observed,admit,{});ImGui::Render();}
            host.enqueue("faulted",{{"type","activate"}});begin_native();host.begin_frame();host.frame("faulted","fault-test",observed,admit,{});
            auto *window=ImGui::FindWindowByName("Fallback###fault-window");
            require(window && window->Active && !host.error().empty(),"A malformed live presenter retains its last valid rendered panel");
            host.frame("healthy","fault-test",observed,admit,{});
            require(!host.error().empty() && commands==0,"An unrelated valid view cannot erase another view's fault or issue a native command");ImGui::Render();
        }
        {
            std::size_t fetched=0,largest=0;
            interface_ui::ImmediateServices services;
            services.tables["wide-inputs"]={[](const Json &){return std::size_t(13590);},[&](std::size_t first,std::size_t count,const Json &) {
                fetched+=count;largest=std::max(largest,count);auto rows=Json::array();
                for(std::size_t i=first;i<first+count;++i)rows.push_back({{"name","Feature "+std::to_string(i)},{"real",static_cast<double>(i)/100},{"imaginary",0.}});
                return rows;
            }};
            const Json plan={{"requests",Json::array()},{"ops",Json::array({
                {{"op","window_begin"},{"id","wide-input-fixture"},{"label","Virtual input table"},{"size",{600,500}}},
                {{"op","data_table"},{"id","inputs"},{"source","wide-inputs"},{"size",{0,350}},
                    {"columns",Json::array({{{"label","Feature"},{"field","name"}},{{"label","Real"},{"field","real"},{"format","%+.5f"}},{{"label","Imaginary"},{"field","imaginary"},{"format","%+.5f"}}})}},
                {{"op","window_end"}}})}};
            for(unsigned frame_index=0;frame_index<2;++frame_index){begin_native();interface_ui::draw_immediate_plan(plan,"wide-input-fixture",services);ImGui::Render();}
            require(fetched>0 && largest<=128 && fetched<512,"A 13,590-row input table fetches only bounded visible native rows");
        }
        {
            std::ifstream file(root/"tests/fixtures/interface-test-cell.json");auto test_cell=Json::parse(file);
            isolated_widgets("test-cell-preview","test-cell",test_cell);isolated_widgets("test-cell-preview","test-cell",test_cell);
            Renderer::screenshot(output/"test-cell-package-fixture.bmp",width,height);
            test_cell["abilities"]=true;test_cell["requested_abilities"]=true;
            isolated_widgets("test-cell-preview","test-cell",test_cell);isolated_widgets("test-cell-preview","test-cell",test_cell);
            Renderer::screenshot(output/"test-cell-abilities-fixture.bmp",width,height);
        }
        Json training_panel={{"guided",true},{"current",{{"lesson","Combat"},{"phase","Frozen validation"},{"held_out",true},{"side",0},{"cycle",3},
            {"simulation_seconds",12.},{"duration_seconds",30.},{"metrics",{{"hits",3},{"attempts",5},{"per_class",{{"core:archer",{{"level",1},{"success",false}}}}}}}}},
            {"progress",{{"completed_episodes",12},{"training_updates",24}}},{"pacing",{{"combat",{{"archer",{{"class","core:archer"},{"level",1},{"validation",Json::array({true,false,true})}}}}}}},
            {"skills",Json::object()},{"recent",Json::array({{{"lesson","Combat"},{"phase","Independent practice"},{"metrics",{{"hits",2},{"attempts",4},
                {"per_class",{{"core:archer",{{"level",1},{"hits",2},{"attempts",4},{"success",true}}}}}}}}})}};
        Json training_view={{"capabilities",Json::array()},{"panel",training_panel},{"trends",{{"update_rate",12.},{"simulation_rate",4.},
                {"practice",Json::array({20.,40.,50.})},{"frozen",Json::array({10.,25.,60.})},{"updates",Json::array({2.,8.,12.})},{"last_hits",{2,3}},{"last_attempts",{4,5}}}},
            {"classes",{{"core:archer","Archer"}}},{"model_label","Interface rendering fixture"},{"model_family","Autonomous Complex"},{"model_copy",""},{"test_cell",true},
            {"fast",true},{"paused",false},{"free",false},{"lessons",{{"combat","Combat"}}},
            {"bindings",{{"fast","F"},{"free","V"},{"forward","W"},{"back","S"},{"left","A"},{"right","D"},{"rise","E"},{"descend","Q"},{"sprint","Shift"},{"secondary","Mouse2"}}}};
        isolated_widgets("training-preview","training",training_view);isolated_widgets("training-preview","training",training_view);
        Renderer::screenshot(output/"training-package-fixture.bmp",width,height);
        training_view["fast"]=false;training_view["free"]=true;training_view["paused"]=true;
        isolated_widgets("training-preview","training",training_view);
        Renderer::screenshot(output/"training-watch-fixture.bmp",width,height);
        {
            auto score_catalog=load_catalog(root/"assets",{},root/"assets/arena",{},std::string(arena_waypost_id));
            Terrain score_terrain(score_catalog.maps.front(),8147);SpawnPauses pauses{};SpawnRosters rosters{};
            for(int team=0;team<static_cast<int>(max_factions);++team){pauses[team]=team>=2;rosters[team]=std::vector<std::string>{"core:swordsman"};}
            auto rules=ArenaRules::domination();rules.fighters_per_team=1;rules.round_seconds=1;rules.round_limit=1;
            World score_world(score_catalog,score_terrain,false,10,std::nullopt,false,rosters,std::nullopt,rules,pauses);
            score_world.ai=score_world.combat=false;
            const auto score_frame=[&] {
                begin_native();
                const auto result=draw_content_arena_score(runtime.content_ui(),score_world,false,{},static_cast<float>(width-14),true);
                ImGui::Render();glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());return result;
            };
            score_frame();score_frame();require(runtime.content_ui().error().empty(),"The external Arena score strip observes the actual native match");
            Renderer::screenshot(output/"arena-score-package.bmp",width,height);
            runtime.content_ui().widget_event("battle-score",{{"type","activate"},{"action","control"},{"value",0}});
            require(score_frame().control==0,"External capture-yard focus returns the validated live native objective identity");
            runtime.content_ui().widget_event("battle-score",{{"type","activate"},{"action","control"},{"value",10000}});
            require(score_frame().control==-1,"The scoreboard cannot focus an unavailable objective identity");
            runtime.content_ui().widget_event("battle-score",{{"type","activate"},{"action","details"}});score_frame();score_frame();
            Renderer::screenshot(output/"arena-standings-package.bmp",width,height);
            for(unsigned tick=0;tick<40;++tick)score_world.step();
            require(score_world.arena_match()->complete(),"The native Arena fixture reaches its actual completed match state");
            const auto result_frame=[&] {
                begin_native();const auto result=draw_content_arena_results(ui,score_world,runtime);
                ImGui::Render();glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());return result;
            };
            result_frame();result_frame();require(runtime.content_ui().error().empty(),"The external Arena result page renders the actual native final standings");
            Renderer::screenshot(output/"arena-results-package.bmp",width,height);
            runtime.content_ui().widget_event("arena-results",{{"type","activate"},{"action","again"}});
            require(result_frame().restart,"The authored Arena result page preserves Play again");
            runtime.content_ui().widget_event("arena-results",{{"type","activate"},{"action","leave"}});
            const auto lobby_request=result_frame();require(lobby_request.return_to_title && !lobby_request.quit,"The authored Arena result page preserves Return to Arena lobby");
        }
        {
            Renderer inspector_renderer(catalog,terrain);ui.selected=body;ui.inspector=true;
            const auto inspector_frame=[&] {
                begin_native();
                const auto inspected_view=camera.view(terrain.space(),static_cast<double>(width)/height);
                draw_content_native_inspector(ui,world,inspector_renderer,inspected_view,camera,input,runtime,20,16.);
                ImGui::Render();glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            };
            inspector_frame();inspector_frame();require(runtime.content_ui().error().empty(),"The package inspector observes the actual native actor, geometry and renderer");
            Renderer::screenshot(output/"native-inspector-package.bmp",width,height);
            runtime.content_ui().widget_event("native-inspector",{{"type","change"},{"action","paths"},{"value",true}});inspector_frame();
            require(ui.show_paths,"External inspector controls change the existing native debug flag");
            ui.inspector=false;
            ui.help=true;begin_native();draw_content_field_guide(ui,input,runtime);ImGui::Render();
            require(runtime.content_ui().error().empty(),"The package field guide opens its modal and copies actual bindings");
            runtime.content_ui().widget_event("field-guide",{{"type","activate"},{"action","close"}});
            begin_native();draw_content_field_guide(ui,input,runtime);ImGui::Render();
            require(!ui.help,"The authored field guide returns to the live scene");
        }
        {
            Audio ui_audio(catalog,root/"assets");ui_audio.muted=true;ui.council=true;
            const auto council_frame=[&] {
                begin_native();const auto result=draw_content_council(ui,world,ui_audio,settings,input,runtime,20);
                ImGui::Render();glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());return result;
            };
            council_frame();council_frame();require(runtime.content_ui().error().empty(),"The package War council renders against actual World, preferences and model-library owners");
            Renderer::screenshot(output/"war-council-package.bmp",width,height);
            runtime.content_ui().widget_event("war-council",{{"type","change"},{"action","world"},{"field","reinforce"},{"value",.42}});
            require(council_frame().save && std::abs(world.reinforce_rate-.42)<.001 && std::abs(settings.reinforce_rate-.42)<.001,
                "The external War council admits and persists native reinforcement changes");
            const auto team_id=catalog.factions.front().id;
            runtime.content_ui().widget_event("war-council",{{"type","change"},{"action","team-mode"},{"field",team_id},{"value","Frozen"}});
            require(council_frame().combat_ai_changed && settings.teams.at(team_id).mode==combat_ai::Mode::Frozen,
                "War council and the restored team menu share native team-policy validation");
            runtime.content_ui().widget_event("war-council",{{"type","change"},{"action","world"},{"field","reinforce"},{"value",50.}});council_frame();
            require(std::abs(world.reinforce_rate-.42)<.001,"An external council cannot bypass the native reinforcement bound");
            runtime.content_ui().widget_event("war-council",{{"type","close"}});council_frame();require(!ui.council,"The authored council closes without modifying player possession");
            ui.diplomacy=true;
            const auto diplomacy_frame=[&] {
                begin_native();draw_content_diplomacy(ui,world,ui_audio,runtime);
                ImGui::Render();glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            };
            diplomacy_frame();diplomacy_frame();require(runtime.content_ui().error().empty(),"The package diplomacy modal observes actual native relations");
            const auto before=world.relation(0,1);const int expected=before<0?1:before>0?0:-1;
            runtime.content_ui().widget_event("diplomacy",{{"type","activate"},{"action","relation"},{"value",{{"from",0},{"to",1}}}});diplomacy_frame();
            require(world.relation(0,1)==expected,"The authored diplomacy table submits through World::set_relation");
            Renderer::screenshot(output/"diplomacy-package.bmp",width,height);
            runtime.content_ui().widget_event("diplomacy",{{"type","activate"},{"action","close"}});diplomacy_frame();require(!ui.diplomacy,"The authored diplomacy modal returns to the current world");
        }
        ui.menu=true;frame();frame();frame();
        require(!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopupId|ImGuiPopupFlags_AnyPopupLevel),"Hidden package tool views release their native modal capture");
        {
            const auto report_file=package/"report/feedback.rml";std::ifstream stream(report_file);const std::string original{std::istreambuf_iterator<char>(stream),{}};stream.close();auto invalid=original;
            const auto field=invalid.find("<input id=\"feedbackTitle\"");require(field!=std::string::npos,"The report editor contract is present in the package");invalid.replace(field,6,"<div");write(report_file,invalid);
            require(!runtime.content_ui().reload(),"A report binding with the wrong native editor type is rejected before replacing the package");frame();require(runtime.content_ui().active(),"The current interface survives a failed report stage");
            write(report_file,original);require(runtime.content_ui().reload(),"Restoring the report editor accepts the complete package again");
        }
        const auto old_package=state/"retired-field";contained(state,old_package);contained(state,package);
        fs::rename(package,old_package);fs::create_directories(package);
        write(package/"interface.json","{\"schema\":999}");
        require(!runtime.content_ui().reload(),"Invalid replacement files are rejected without destroying the current view");
        frame();require(runtime.content_ui().active(),"The previous interface remains usable after a failed reload");
        const auto bad=state/"invalid-replacement";contained(state,bad);fs::rename(package,bad);
        fs::copy(root/"assets/ui/interface",package,fs::copy_options::recursive);
        write(package/"screens/pause.rml","<div id=\"unrelated\">Missing the presenter's required controls</div>");
        require(!runtime.content_ui().reload(),"A syntactically valid replacement with broken DOM targets is rejected transactionally");
        frame();require(runtime.content_ui().active(),"The retained native session interface survives a failed DOM mount");
        const auto bad_dom=state/"invalid-dom";contained(state,bad_dom);fs::rename(package,bad_dom);
        fs::copy(root/"experiments/interface-workshop/packages/live-replacement",package,fs::copy_options::recursive);
        require(runtime.content_ui().reload(),"A wholly different external package loads in the running native client");
        frame();require(runtime.content_ui().document()=="station","Replacement screen identities have no compiled field-page dependency");
        pointer(runtime,input,"attenuate");frame();
        require(std::abs(settings.master-.25f)<.001f,"A new replacement widget controls the same validated native preference");
        Renderer::screenshot(output/"replacement-native.bmp",width,height);
        require(world.possessed()==body && world.inspect(body),"Replacing interface files preserves the native world and player identity");
        key(runtime,input,SDL_SCANCODE_F10);frame();
        require(runtime.feedback.open(),"The shared report host still opens after old interface contexts are retired");
        Renderer::screenshot(output/"feedback-after-replacement.bmp",width,height);
        require(runtime.content_ui().report()->bindings.at("controls").at("feedbackTitle")=="replacement-feedbackTitle","The replacement report binds different actual editor identities");
        key(runtime,input,SDL_SCANCODE_TAB);key(runtime,input,SDL_SCANCODE_SPACE);frame();
        key(runtime,input,SDL_SCANCODE_TAB);key(runtime,input,SDL_SCANCODE_TAB);
        SDL_Event report_text{};report_text.type=SDL_EVENT_TEXT_INPUT;report_text.text.windowID=SDL_GetWindowID(runtime.window());report_text.text.text="Package-owned report control verification.";runtime.route_event(report_text,input);frame();
        for(unsigned i=0;i<4;++i)key(runtime,input,SDL_SCANCODE_TAB);key(runtime,input,SDL_SCANCODE_RETURN);
        for(unsigned i=0;i<300 && runtime.feedback.open();++i){frame();SDL_Delay(5);}
        require(!runtime.feedback.open() && std::abs(settings.master-.25f)<.001f,"The renamed report saves through Lua controls while preserving the replacement's native preference result");
        unsigned reports=0;for(const auto &entry:fs::directory_iterator(profile/"feedback-inbox"))if(entry.is_directory())++reports;
        require(reports>0,"The package report writes a local test report through the existing native writer");
        require(runtime.content_ui().error().empty(),"Final interface frame has no unresolved native bridge error");
        write(output/"result.json",Json{{"success",true},{"checks",checks},{"world_player",body.ref},{"profile",profile.string()},
            {"live_package_replacement",true},{"actual_native_settings",true},{"feedback_shared_host",true},{"physical_devices",false}}.dump(2));
        SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(),"CURVED_UI_PACKAGE");
        std::cout<<"PASS: "<<checks<<" integrated interface checks with native World, settings, bindings, feedback and live package replacement\n";
        return 0;
    } catch(const std::exception &error){std::cerr<<"FAIL after "<<checks<<" checks: "<<error.what()<<'\n';return 1;}
}
