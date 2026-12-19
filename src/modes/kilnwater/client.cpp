#include "modes/kilnwater/client.hpp"
#include "view/character_aim.hpp"
#include "content/matches_content.hpp"

#include "app/combat_session.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "audio/scene.hpp"
#include "modes/kilnwater/hud.hpp"
#include "modes/kilnwater/detail_gallery.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/picking.hpp"

#include <algorithm>
#include <backends/imgui_impl_opengl3.h>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <utility>

namespace curved::kilnwater {
namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;

class Client {
  public:
    Client(AppRuntime &runtime, const Catalog &catalog, const Battlefield &field, const fs::path &assets,
           const fs::path &user, bool no_vsync, const CombatAiOptions &combat_ai, Rules rules = {})
        : runtime_(runtime), catalog_(catalog), field_(field), assets_(assets), user_(user), no_vsync_(no_vsync),
          combat_ai_(combat_ai), renderer_(catalog, field.terrain, false, field.props),
          audio_(catalog, assets, runtime.battle_audio_bank(), assets / "kilnwater") {
        // Source west is positive native Fermi X; the atlas draws east right.
        camera_.reflected_chart = true;
        if (!user.empty())
            settings_.load(user / "settings.json", input_);
        profile_input_ = input_;
        ensure_activate_binding();
        if (combat_ai.mode)
            settings_.combat_ai_mode = *combat_ai.mode;
        runtime_.combat_models.use_profile(assets_, user_);
        renderer_.set_weather(Weather::Clear);
        runtime_.set_presentation(settings_.graphics, user.empty(), no_vsync_);
        focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
        policy_.fixed_roster = true;
        policy_.destinations = runtime_.destinations;
        policy_.possess = [&](Handle handle) {
            if (!match_->possess(handle))
                return false;
            resume();
            return true;
        };
        policy_.release = [&] { watch(); };
        policy_.can_spectate = [&] { return match_->player_team() < 0 && match_->phase() != Phase::Complete; };
        reset(rules);
    }

    bool run(const fs::path &output, double duration = 0) {
        profiling_ = duration > 0;
        if (profiling_) {
            runtime_.set_presentation(settings_.graphics, true, true);
            watch();
            for (Tick i = 0; i < seconds(100); ++i)
                match_->step();
            camera_.focus(field_.source_surface(2230.,1000.), 94.);
            camera_.pitch = .64;
            camera_.yaw = -.55;
            match_->world().clear_sounds();
        }
        const auto started = Clock::now();
        const auto measured_from = match_->now();
        auto previous = started;
        while (!quit_ && !title_) {
            const auto now = Clock::now();
            const double delta = std::chrono::duration<double>(now - previous).count();
            previous = now;
            if (poll()) {
                auto &world = match_->world();
                clear_input();
                quit_ = !runtime_.fast_forward(input_, audio_, world, combat_, [&] {
                    if (match_->phase() == Phase::Complete)
                        return false;
                    match_->step();
                    return true;
                });
                previous = Clock::now();
                scene_.reset(world);
                motion_.clear();
                accumulator_ = 0;
                continue;
            }
            if (quit_)
                break;
            runtime_.observe_frame(delta * 1000, match_->now(), match_->world().stats().last_tick_ms);
            runtime_.team_chat.advance(match_->world());
            begin_frame();
            advance(std::min(.10, delta));
            const auto requests = draw(camera_view());
            apply(requests);
            const auto elapsed = std::chrono::duration<double>(now - started).count();
            if (profiling_ && frames_.size() < 40000)
                frames_.push_back(delta * 1000.);
            const bool finished = profiling_ && (elapsed >= duration || match_->phase() == Phase::Complete);
            if (finished) {
                fs::create_directories(output);
                Renderer::screenshot(output / "profile.bmp", width_, height_);
            }
            runtime_.swap();
            if (finished)
                break;
        }
        set_window_relative_mouse(runtime_.window(), false);
        combat_.finish();
        runtime_.team_chat.finish();
        if (profiling_ || match_->now() > 0)
            write_report(output, report(measured_from, std::chrono::duration<double>(Clock::now() - started).count()));
        if (!profiling_)
            save_settings();
        return title_;
    }

    bool capture(const fs::path &output) {
        fs::create_directories(output);
        const auto &space = field_.terrain.space();
        Json captures = Json::array();
        const char *capture_filter=std::getenv("CURVED_KILNWATER_CAPTURE_FILTER");
        const auto selected=[&](const std::string &name) {
            if(!capture_filter || !*capture_filter)return true;
            std::string_view list(capture_filter);
            while(!list.empty()) {
                const auto comma=list.find(',');const auto token=list.substr(0,comma);
                if(name.starts_with(token))return true;
                if(comma==list.npos)break;
                list.remove_prefix(comma+1);
            }
            return false;
        };
        const auto shot = [&](std::string name, const Camera &camera, bool hud = false) {
            const bool save=selected(name);
            // UI diagnostic frames still resolve ImGui controls and lifecycle
            // state when their image is omitted from a bounded capture set.
            if(!save && !hud)return;
            for (int i = 0; i < (hud ? 2 : 1); ++i) {
                begin_frame();
                draw(camera, hud);
                if (save && (!hud || i == 1))
                    Renderer::screenshot(output / (name + ".bmp"), width_, height_);
                runtime_.swap();
            }
            if(save) {
                const auto uv=space.fermi(camera.position);
                const auto cardinal=space.frame(camera.position,native_heading(space,{uv[0],uv[1]},0.));
                captures.push_back({{"frame",name+".bmp"},{"eye_fermi_m",uv},
                    {"vertical_fov_radians",camera.fov},{"aspect",camera.aspect},
                    {"north_screen",{space.dot(cardinal.north,camera.right),space.dot(cardinal.north,camera.up)}},
                    {"east_screen",{-space.dot(cardinal.east,camera.right),-space.dot(cardinal.east,camera.up)}},
                    {"view_forward_lorentz",{camera.forward.t,camera.forward.x,camera.forward.y,camera.forward.z}}});
            }
        };
        const auto activate = [&](unsigned button) {
            if (!button)
                throw std::runtime_error("Kilnwater diagnostic menu item not found");
            ImGui::ActivateItemByID(button);
            begin_frame();
            apply(draw(camera_view()));
            runtime_.swap();
        };
        const auto aim = [&](h3::Vec eye, h3::Vec target) {
            const auto axes = space.frame(eye);
            const auto ray = space.log(eye, target);
            const double x = space.dot(ray, axes.east), z = space.dot(ray, axes.north);
            CameraRig rig;
            rig.reflected_chart = camera_.reflected_chart;
            rig.target = eye;
            rig.first_person = true;
            rig.yaw = std::atan2(-x, -z);
            rig.pitch = std::atan2(space.dot(ray, axes.up), std::hypot(x, z));
            rig.far_distance = 1800.;
            return rig.view(space, aspect());
        };
        const auto outside_eye=[&](h3::Vec eye) {
            // Keep a real exterior view above terrain/water. Crown envelopes
            // are much more conservative than the separated visible fronds;
            // lifting over every envelope turned street views into plan views.
            auto uv=space.fermi(eye);
            eye=space.from_fermi(std::clamp(uv[0],-510.,510.),std::clamp(uv[1],-510.,510.),uv[2]);
            const auto ground=space.ground(eye);
            eye=space.lift(ground,std::max({space.height(eye),field_.terrain.height(eye)+3.,
                                         field_.terrain.water_level_at(eye)+3.}));
            // Diagnostic cameras may start inside a crown. Move sideways out
            // of that conservative volume without changing the world or
            // converting the requested exterior into an aerial plan.
            for(int sweep=0;sweep<3;++sweep)for(const auto &prop:field_.foliage) {
                const auto delta=space.log(prop.position,eye);
                const auto axes=space.frame(prop.position);
                const double y=space.dot(delta,axes.up);
                if(y<0 || y>prop.height*.91)continue;
                const double east=space.dot(delta,axes.east),north=space.dot(delta,axes.north);
                const double distance=std::hypot(east,north);
                const double crown=y>prop.height*.25?prop.radius*.88:0.;
                const double clearance=std::max({.45,prop.radius*.12,crown})+.6;
                if(distance<clearance) {
                    const auto direction=distance>.001?(axes.east*east+axes.north*north)*(1./distance):axes.east;
                    eye=space.exp(eye,space.transport(prop.position,eye,direction*(clearance-distance)));
                    eye=space.lift(space.ground(eye),std::max({space.height(eye),field_.terrain.height(eye)+3.,
                                                            field_.terrain.water_level_at(eye)+3.}));
                }
            }
            uv=space.fermi(eye);
            eye=space.from_fermi(std::clamp(uv[0],-510.,510.),std::clamp(uv[1],-510.,510.),uv[2]);
            return space.lift(space.ground(eye),std::max({space.height(eye),field_.terrain.height(eye)+3.,
                                                        field_.terrain.water_level_at(eye)+3.}));
        };
        begin_frame();
        ImGui::EndFrame();
        shot("01-deployment", camera_view(), true);
        hud_.menu.show(GameMenuPage::Character);runtime_.content_ui().enqueue({{"type","intent"},{"intent","deployment"}});
        shot("02-class-team", camera_view(), true);
        const auto high = space.from_fermi(0., 0., 330.);
        const auto axes = space.frame(high);
        const Camera overview{high, axes.east * -1., axes.north, axes.up * -1., 1.134, aspect(), space, {}, false, 1800., {}, true};
        shot("03-north-up", overview);
        hud_.atlas = true;
        shot("04-atlas", overview, true);
        hud_.atlas = false;
        runtime_.content_ui().enqueue({{"action","deployment-team"},{"value",match_->world().catalog().factions[0].id}});
        begin_frame();apply(draw(camera_view()));runtime_.swap();
        if (!match_->world().possessed() || match_->player_team() != 0)
            throw std::runtime_error("Kilnwater deployment button did not possess a rostered fighter");
        shot("05-staging-hud", camera_view(), true);
        for (int team = 0; team < teams; ++team) {
            const auto &start = field_.starts[team];
            shot(team == 0 ? "06-glaziers-gate" : "07-sounders-gate",
                 aim(outside_eye(space.offset(start.muster,-35.,20.,38.,start.yaw)),space.offset(start.muster,0.,1.2,0.)));
            shot("staging-dome-"+std::to_string(team),
                 aim(outside_eye(space.offset(start.muster,-72.,48.,-64.,start.yaw)),
                     space.offset(start.muster,0.,18.,0.,start.yaw)));
        }
        while (match_->phase() == Phase::Staging)
            tick(camera_view());
        shot("08-gates-released", camera_view(), true);

        const auto top=[&](Site at,double lift) {
            const auto foot=field_.surface(at);
            const auto uv=space.fermi(foot);
            const auto eye=space.from_fermi(uv[0],uv[1],uv[2]+lift);
            const auto axes=space.frame(eye,native_heading(space,{uv[0],uv[1]},0.));
            return Camera{eye,axes.east*-1.,axes.north,axes.up*-1.,1.134,aspect(),space,{},false,1800.,{},true};
        };
        shot("source-fit-full-overview",top({0.,0.},330.));
        shot("source-fit-southshore-plan",top(survey_site(1870.,1070.),125.));
        shot("source-fit-tarren-mill-plan",top(survey_site(2590.,710.),125.));
        shot("northern-snow-plan",top(survey_site(3120.,1200.),125.));
        for(const auto &s:structures()) {
            if(!s.detailed || std::string_view(s.visual).ends_with(":open_grave"))continue;
            const auto point=structure_origin(space,s);
            const auto yaw=structure_heading(space,s);
            const double center_height=s.source_id==10268972 || s.source_id==9871686?11.:
                                       s.source_id==9861239?14.:4.2;
            const auto at=space.offset(point,0.,center_height,0.,yaw);
            const auto name=std::to_string(s.source_id);
            const bool front_x=s.source_id==9860326 || s.source_id==9871686 || s.source_id==10268972;
            auto exterior_eye=s.source_id==9860327?space.offset(point,s.width*.8+6.,12.,0.,yaw):
                space.offset(point,s.width*.70,15.,(front_x?-1.:1.)*(s.depth*.75+9.),yaw);
            auto exterior_target=at;
            if(s.source_id==9860326) {
                exterior_eye=field_.landmark_point(s.source_id,20.,-55.,34.);
                exterior_target=field_.landmark_point(s.source_id,-9.,2.,11.);
            } else if(s.source_id==10268972) {
                exterior_eye=field_.landmark_point(s.source_id,44.,-44.,46.);
                exterior_target=field_.landmark_point(s.source_id,6.5,0.,20.);
            } else if(s.source_id==9871686) {
                exterior_eye=field_.landmark_point(s.source_id,45.,-45.,49.);
                exterior_target=field_.landmark_point(s.source_id,0.,0.,18.);
            } else if(s.source_id==9861238 || s.source_id==10268971) {
                exterior_eye=field_.landmark_point(s.source_id,35.,-35.,30.);
                exterior_target=field_.landmark_point(s.source_id,7.,3.,4.5);
            } else if(s.source_id==9865495) {
                exterior_eye=field_.dock_point(35.,35.,18.);
                exterior_target=field_.dock_point(0.,26.,.35);
            }
            shot("structure-"+name,aim(outside_eye(exterior_eye),exterior_target));
            if(s.source_id==9865495 || s.source_id==9856985)continue;
            double x=0.,y=0.,z=s.floor+3.0;
            if(s.source_id==9860326){x=7.;y=8.;z=3.5;}
            if(s.source_id==9860327){x=0.;y=-6.;}
            if(s.source_id==9861239){x=-50.;y=6.;}
            if(s.source_id==10268972){x=19.;y=0.;}
            if(s.source_id==9861238 || s.source_id==10268971){x=11.7;y=-5.;}
            shot("inside-"+name,aim(field_.landmark_point(s.source_id,x,y,z),
                field_.landmark_point(s.source_id,s.source_id==9860327?0.:x-6.,
                    s.source_id==9860327?6.:y+4.,z-.3)));
        }
        const auto room=[&](const char *name,unsigned id,std::array<double,3> eye,std::array<double,3> target) {
            shot(name,aim(field_.landmark_point(id,eye[0],eye[1],eye[2]),field_.landmark_point(id,target[0],target[1],target[2])));
        };
        room("inn-common-room",9860326,{7.,8.,3.5},{-7.,10.,5.5});
        room("inn-return-stairs",9860326,{-2.,10.,4.3},{-10.5,9.3,5.2});
        room("inn-upper-rooms",9860326,{10.,.5,10.2},{-20.,-4.4,10.});
        room("inn-upper-gallery",9860326,{1.,10.9,10.3},{-9.,10.,5.2});
        room("inn-cellar",9860326,{-33.,-4.,-3.3},{-20.,7.,-3.8});
        room("southshore-house-upper",9861238,{11.,1.,7.4},{11.,12.,7.0});
        room("mill-inn-upper",10268971,{11.,1.,7.4},{11.,12.,7.0});
        room("north-tower-upper-lookout",9871686,{0.,-7.,37.3},{0.,13.,34.5});
        room("chapel-long-interior",10268972,{18.,0.,5.2},{-4.,0.,7.});
        room("chapel-entry-ground",10268972,{30.,0.,2.4},{19.,0.,9.});
        room("tower-stair-lower",9871686,{-11.,0.,3.1},{-6.,8.,6.});
        shot("street-ground-southshore",aim(space.offset(field_.starts[0].muster,-4.,1.66,0.),
            field_.landmark_point(9860326,12.,-2.,3.)));
        shot("street-ground-tarren-mill",aim(space.offset(field_.starts[1].muster,0.,1.66,0.),
            field_.landmark_point(10268972,23.,0.,9.)));
        room("cemetery-open-graves",10293403,{8.,9.,7.},{0.,0.,-1.});
        // Detail comparisons use fixed source-local camera controls. They are
        // observer views; source textures/geometry never enter this runtime.
        const auto detail=[&](const char *name,unsigned id,std::array<double,3> eye,std::array<double,3> target) {
            shot(name,aim(outside_eye(field_.landmark_point(id,eye[0],eye[1],eye[2])),
                          field_.landmark_point(id,target[0],target[1],target[2])));
        };
        detail("detail-inn-front-gable",9860326,{-7.,-45.,14.},{-7.,-8.,12.});
        detail("detail-inn-rear-wings",9860326,{-21.,42.,16.},{-15.,7.,12.});
        detail("detail-inn-front-close",9860326,{-8.,-27.,14.},{-5.,-8.,13.});
        detail("detail-inn-rear-close",9860326,{-3.,34.,18.},{0.,12.,15.});
        detail("detail-house-front-tier",9861238,{12.,-31.,7.},{11.,-7.,5.});
        detail("detail-house-rear-wing",9861238,{15.,36.,14.},{12.,12.,7.});
        detail("detail-chapel-nave-windows",10268972,{3.,-31.,8.},{3.,-8.5,6.});
        detail("detail-tower-terrace",9871686,{47.,-28.,11.},{14.,-1.,6.});
        detail("detail-tower-slit-crown",9871686,{36.,-27.,42.},{0.,0.,31.});
        room("detail-cemetery-pits",10293403,{-12.,-8.,10.},{0.,0.,-1.});
        room("detail-cemetery-pits-east",10293403,{12.,-8.,10.},{0.,0.,-1.});
        for(const unsigned id:{9855393u,9865473u,9855561u,9860819u,9855562u,9855584u,9855558u,
                               9860817u,9860818u,9857314u,9860600u,9860601u,9860334u,9861230u,9861231u,9861232u}) {
            const auto &s=structure(id);
            const auto target=field_.landmark_point(id,s.source_center_x,s.source_center_y,8.);
            const auto origin=structure_origin(space,s);const auto yaw=structure_heading(space,s);
            auto eye=space.offset(origin,s.width*.85+8.,std::max(9.,std::max(s.width,s.depth)*.8),-s.depth*.85-8.,yaw);
            const bool backdrop=std::max(std::abs(s.site.west),std::abs(s.site.north))>495.;
            if(backdrop) {
                const auto uv=space.fermi(origin);
                const auto foot=field_.surface({std::clamp(uv[0],-490.,490.),std::clamp(uv[1],-490.,490.)});
                eye=space.lift(space.ground(foot),std::max(space.height(foot)+22.,space.height(target)+28.));
            }
            auto view=aim(outside_eye(eye),target);if(backdrop)view.fov=.45;
            shot("detail-outbuilding-"+std::to_string(id),view);
            if(!backdrop && (id==9855393 || id==9855561 || id==9865473))
                shot("detail-outbuilding-rear-"+std::to_string(id),
                     aim(outside_eye(space.offset(origin,-s.width*.85-8.,std::max(9.,std::max(s.width,s.depth)*.8),s.depth*.85+8.,yaw)),target));
        }
        shot("river-bridge-deck",aim(outside_eye(field_.landmark_point(9856985,-17.,-6.,6.)),
            field_.landmark_point(9856985,6.,0.,1.)));
        room("southshore-docks",9865495,{20.,38.,12.},{-1.,23.,.7});
        for(const auto &s:structures()) {
            const std::string_view key(s.visual);
            if((key.ends_with(":mine") || key.ends_with(":cave")) && s.scale*s.unit>.30) {
                const double yaw=structure_heading(space,s);
                const auto origin=structure_origin(space,s);
                shot("buried-gallery-"+std::to_string(s.source_id),aim(space.offset(origin,0.,1.7,1.5,yaw),
                    space.offset(origin,0.,1.3,-7.,yaw)));
                if(key.ends_with(":mine"))break;
            }
        }
        for(const auto &[name,site]:std::array{
            std::pair{"hillsbrad-farms",survey_site(2200.,1650.)},
            std::pair{"western-enclosing-woods",survey_site(2390.,1770.)},
            std::pair{"eastern-river-banks",survey_site(2410.,550.)},
            std::pair{"river-mouth-and-water-depth",survey_site(1760.,900.)},
            std::pair{"durnholde-outer-walls",survey_site(2100.,200.)},
            std::pair{"northern-snow-and-ruins",survey_site(3120.,1200.)}}) {
            const auto at=field_.surface(site);
            shot(name,aim(outside_eye(space.offset(at,24.,24.,-30.)),space.offset(at,0.,3.,0.)));
        }
        for(int i=0;i<12;++i) {
            const auto at=field_.surface(perimeter_site(i,.92));
            const auto raw_out=field_.surface(perimeter_site(i,1.08));
            const auto out=space.lift(space.ground(raw_out),std::max(space.height(raw_out),field_.terrain.water_level_at(raw_out)));
            const auto eye=outside_eye(space.offset(at,0.,30.,0.));
            shot("perimeter-out-"+std::to_string(i+1),aim(eye,out));
            shot("perimeter-in-"+std::to_string(i+1),aim(eye,field_.surface(perimeter_site(i,.72))));
        }
        // Use the native lifecycle for a reproducible result frame. Free play is profiled separately.
        auto &world = match_->world();
        match_->world().ai = false;
        world.kill(world.possessed());
        tick(camera_view());
        sync_camera();
        shot("respawn-countdown", camera_view(), true);
        for (unsigned i = 0; i < match_->rules().target; ++i)
            world.damage_actor(match_->body(1, i), 1.e6, 0);
        tick(overview);
        if (match_->decision() != Decision::Cap || match_->winner() != 0)
            throw std::runtime_error("Kilnwater capture did not reach its configured limit");
        shot("result", overview, true);
        activate(hud_.return_button);
        for(const auto &view:capture_detail_gallery(runtime_,catalog_,output,width_,height_,selected)) {
            captures.push_back({{"frame",view.name+".bmp"},{"isolated_recipe_fixture",true},{"recipe",view.recipe},
                {"recipe_scale",view.scale},{"eye_fermi_m",space.fermi(view.camera.position)},
                {"vertical_fov_radians",view.camera.fov},{"aspect",view.camera.aspect},
                {"qualification","Neutral flat-field procedural recipe fixture; no claim of normal-map visibility, placement, traversal or source-server access."}});
        }
        auto receipt = report(0, 0.);
        receipt["frames"] = std::move(captures);
        if(capture_filter)receipt["capture_filter"]=capture_filter;
        receipt["return_to_title"] = title_;
        write_report(output, receipt);
        return title_;
    }

  private:
    void reset(Rules rules) {
        combat_.finish();
        match_ = std::make_unique<Match>(catalog_, field_, rules, settings_.spawn_rosters(catalog_.factions));
        runtime_.team_chat.attach(match_->world(), user_);
        configure_combat();
        scene_.reset(match_->world());
        audio_.clear_world();
        motion_.clear();
        overlays_ = {};
        hud_ = {};
        chat_.close();
        body_ = {};
        camera_.map_radius = field_.terrain.playable_radius();
        camera_.far_distance = 1800.;
        overview();
        accumulator_ = 0;
        next_score_cue_ = 0;
        clear_input();
    }

    void ensure_activate_binding() {
        if (input_.binding(Action::Activate) != SDL_SCANCODE_UNKNOWN)
            return;
        for (const auto key : {SDL_SCANCODE_B, SDL_SCANCODE_J, SDL_SCANCODE_L})
            if (!input_.uses_key(key)) {
                input_.set_binding(Action::Activate, key);
                return;
            }
    }

    void configure_combat() {
        if (!user_.empty())
            combat_.configure(match_->world(), assets_, user_, settings_, combat_ai_, teams);
    }

    void overview() {
        camera_.focus(field_.source_surface(2240.,1000.), 360.);
        camera_.yaw = half_turn + .12;
        camera_.pitch = 1.04;
    }

    void save_settings() {
        if (user_.empty() || profiling_)
            return;
        runtime_.remember_window_settings(settings_);
        settings_.save(user_ / "settings.json", profile_input_);
    }

    void clear_input() {
        input_.clear();
        primary_tap_ = secondary_tap_ = ability_tap_ = false;
        class_taps_ = 0;
        match_->world().player_intent({.target = {}, .cancelled = true});
    }

    void watch() {
        match_->watch();
        overlays_.spectated = {};
        resume();
    }

    void resume() {
        hud_.paused = hud_.atlas = hud_.scores = false;
        hud_.menu.show(GameMenuPage::Root);
        runtime_.console.set_open(false);
        clear_input();
        sync_camera();
    }

    bool paused() const { return hud_.paused || runtime_.console.open || runtime_.feedback.open(); }
    bool blocking() const {
        return camera_.death_hold || paused() || hud_.atlas || hud_.scores || chat_.open() || input_.binding() ||
               match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete;
    }
    double alpha() const { return paused() ? 1. : std::clamp(accumulator_ / limits::step, 0., 1.); }
    double aspect() const { return double(width_) / height_; }

    void toggle_menu() {
        if (chat_.open())
            chat_.close();
        else if (hud_.atlas || hud_.scores)
            hud_.atlas = hud_.scores = false;
        else if (!(hud_.paused || match_->phase() == Phase::Deployment) || !hud_.menu.back()) {
            hud_.paused = !hud_.paused && match_->phase() != Phase::Deployment && match_->phase() != Phase::Complete;
            hud_.menu.show(GameMenuPage::Root);
        }
        clear_input();
    }

    void open_panel(bool map) {
        if (match_->phase() != Phase::Complete) {
            hud_.atlas = map && !hud_.atlas;
            hud_.scores = !map && !hud_.scores;
        }
        clear_input();
    }

    bool poll() {
        input_.begin_frame();
        auto &world = match_->world();
        SDL_Event event;
        double dx = 0, dy = 0, wheel = 0;
        while (runtime_.poll(event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                quit_ = true;
                break;
            }
            if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                focused_ = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
                if (!focused_)
                    clear_input();
            }
            if (runtime_.route_event(event, input_) != AppRuntime::EventRoute::Scene) {
                clear_input();
                continue;
            }
            if (input_.fast_forward_requested(event) && match_->phase() != Phase::Deployment &&
                match_->phase() != Phase::Complete)
                return true;
            const auto &io = ImGui::GetIO();
            if (chat_.shortcut(event, input_, !blocking() && world.possessed() && !io.WantTextInput)) {
                clear_input();
                continue;
            }
            if (input_.binding()) {
                const auto result = input_.rebind_event(event, profile_input_);
                if (result == RebindResult::Changed) {
                    input_ = profile_input_;
                    ensure_activate_binding();
                    save_settings();
                }
                continue;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && focused_ && !io.WantTextInput) {
                const auto key = event.key.scancode;
                if (key == SDL_SCANCODE_ESCAPE || key == input_.binding(Action::Pause) || key == input_.binding(Action::Menu))
                    toggle_menu();
                else if (key == input_.binding(Action::Atlas))
                    open_panel(true);
                else if (key == input_.binding(Action::Council))
                    open_panel(false);
            }
            const bool captured = blocking() || !focused_ || io.WantTextInput;
            input_.event(event, captured);
            if (captured || input_.down(Action::HudCursor) ||
                (io.WantCaptureMouse && !window_relative_mouse(runtime_.window())))
                continue;
            if (event.type == SDL_EVENT_MOUSE_MOTION &&
                (world.possessed() || (event.motion.state & SDL_BUTTON_RMASK))) {
                dx += event.motion.xrel;
                dy += event.motion.yrel;
            }
            if (event.type == SDL_EVENT_MOUSE_WHEEL)
                wheel += event.wheel.y;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && world.possessed()) {
                primary_tap_ |= event.button.button == SDL_BUTTON_LEFT;
                secondary_tap_ |= event.button.button == SDL_BUTTON_RIGHT;
            }
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT && !world.possessed())
                overlays_.selected = pick_object(world, camera_view(), event.button.x, event.button.y,
                                                 io.DisplaySize.x, io.DisplaySize.y, {});
        }
        if (focused_ && !blocking() && !overlays_.spectated) {
            camera_.orbit(dx, dy, false, settings_.mouse_aim_sensitivity);
            camera_.zoom(wheel * .106, 4.4);
        }
        if (dx != 0. || dy != 0.)
            controller_aim_ = false;
        return false;
    }

    void sync_camera() {
        auto &world = match_->world();
        if (hold_death_camera(camera_, world, body_, alpha())) return;
        overlays_.sync_spectator(world);
        const auto &space = field_.terrain.space();
        if (const auto *actor = world.inspect(world.possessed())) {
            if (body_ != actor->handle) {
                camera_.focus(actor->position, 6.4);
                camera_.yaw = actor->yaw + half_turn;
                camera_.pitch = .33;
                if (settings_.character_first_person)
                    camera_.toggle_first_person();
                body_ = actor->handle;
            }
            camera_.set_mounted(actor->mount.phase != MountPhase::Foot);
            const auto pose = motion_.pose(world, actor->handle, alpha());
            const auto feet = pose ? pose->position : actor->position;
            const auto art = motion_.art(world, *actor, WeaponStyle::Blade, feet, alpha());
            const double eye = camera_.first_person ? CameraRig::eye_height : CameraRig::orbit_height;
            camera_.track(space, activity_camera_target(space, *actor, feet, eye - sneak_crouch * art.crouch,
                          world.time() - (1. - alpha()) * limits::step, camera_.first_person), true);
        } else if (body_) {
            if (match_->player_team() >= 0)
                camera_.focus(field_.graves[match_->player_team()], 18.);
            else
                overview();
            body_ = {};
        }
    }

    Camera camera_view() {
        const auto &space = field_.terrain.space();
        auto &world = match_->world();
        close_eye_ = false;
        camera_.collision_distance = 1000.;
        if (world.inspect(world.possessed()) && !camera_.first_person) {
            camera_.collision_distance = world.camera_clearance(camera_.target, camera_.view(space, aspect()).position);
            if (const auto eye = camera_.obstructed_character_view(space, aspect(), false)) {
                close_eye_ = true;
                return *eye;
            }
        }
        return character_aim::view(camera_,world,aspect());
    }

    void tick(const Camera &listener) {
        auto &world = match_->world();
        motion_.begin_step(world);
        match_->step();
        motion_.end_step(world);
        if (profiling_ && ticks_.size() < 40000)
            ticks_.push_back(world.stats().last_tick_ms);
        combat_.checkpoint(world);
        scene_.step(audio_, world, motion_, listener);
        audio_.events(world.events());
        audio_.sounds(world.sounds());
        world.clear_sounds();
        const auto &event = match_->events();
        if (event.gates)
            audio_.emit_mode("kilnwater", 0);
        if (event.rank)
            audio_.emit_mode("kilnwater", 1);
        else if (event.score && match_->now() >= next_score_cue_) {
            // No routine kill chime is asserted for the reference Brawl.
            next_score_cue_ = match_->now() + 12;
        }
        if (event.respawn)
            audio_.emit_mode("kilnwater", 2);
        if (event.supply)
            audio_.emit_mode("kilnwater", 3);
        if (event.result) {
            if (match_->winner() < 0)
                audio_.emit_bound("kilnwater:draw");
            else
                audio_.emit_mode("kilnwater", 4, {}, match_->winner() == 1);
        }
    }

    void advance(double delta) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        const auto pad = runtime_.gamepad.sample(blocking() || !focused_, bool(world.possessed()), camera_.free);
        overlays_.controller = runtime_.gamepad.name();
        if (pad.hit(Action::Menu) && focused_ && !input_.binding() && !runtime_.feedback.open())
            toggle_menu();
        if (pad.hit(Action::Atlas) && focused_)
            open_panel(true);
        const bool active = focused_ && !blocking() && !ImGui::GetIO().WantTextInput;
        const bool cursor = input_.down(Action::HudCursor);
        const bool relative = active && world.possessed() && !cursor;
        const auto window = runtime_.window();
        if (window_relative_mouse(window) != relative)
            set_window_relative_mouse(window, relative);
        if (!active)
            clear_input();
        if (paused() || match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete) {
            accumulator_ = 0.;
            return;
        }
        const auto down = [&](Action a) { return active && (input_.down(a) || pad.down[static_cast<unsigned>(a)]); };
        const auto pressed = [&](Action a) { return active && (input_.pressed(a) || pad.hit(a)); };
        const double x = active ? input_.down(Action::Right) - input_.down(Action::Left) + pad.x : 0.;
        const double z = active ? input_.down(Action::Forward) - input_.down(Action::Back) + pad.forward : 0.;
        if (active && !overlays_.spectated) {
            camera_.orbit(pad.look_x * delta * 230., pad.look_y * delta * 190., false,
                          settings_.controller_aim_sensitivity);
            camera_.zoom(pad.zoom * delta, 4.4);
        }
        if (pressed(Action::Possess)) {
            if (world.possessed())
                watch();
            else if (match_->possess(overlays_.selected))
                resume();
        }
        if (auto handle = world.possessed(); world.inspect(handle)) {
            if (pressed(Action::Mount))
                world.queue_player_mount(handle);
            if (pressed(Action::Jump))
                world.jump(handle);
            if (pressed(Action::Activate))
                world.interact_amenity(handle);
            if (pressed(Action::FirstPerson) && camera_.toggle_first_person()) {
                settings_.character_first_person = camera_.first_person;
                save_settings();
            }
            ability_tap_ |= pressed(Action::Ability);
            secondary_tap_ |= pressed(Action::Secondary);
            if (active)
                class_taps_ |= class_ability_taps(input_, pad);
        } else if (match_->player_team() < 0 && active) {
            if (pressed(Action::Freecam) || pressed(Action::Overview))
                overlays_.spectated = {};
            if (!overlays_.spectated) {
                if (pressed(Action::Overview))
                    overview();
                if (pressed(Action::Freecam))
                    camera_.toggle_free(space, aspect());
                if (camera_.free)
                    fly_camera(camera_, space, input_, pad, 54. * delta);
                else if (x || z) {
                    camera_.move(space, x * 50. * delta, 0., z * 50. * delta);
                    camera_.track(space, field_.terrain.surface(camera_.target));
                }
            }
        }
        const auto buttons = window_mouse(nullptr, nullptr);
        const bool mouse = active && !cursor && (relative || !ImGui::GetIO().WantCaptureMouse);
        const bool primary = mouse && (buttons & SDL_BUTTON_LMASK);
        const bool secondary = down(Action::Secondary) || (mouse && (buttons & SDL_BUTTON_RMASK));
        if (!active || !pad.connected || primary || input_.down(Action::Ability) || input_.down(Action::Secondary))
            controller_aim_ = false;
        else if (pad.aiming())
            controller_aim_ = true;
        accumulator_ = std::min(.4, accumulator_ + delta);
        const FrameStepBudget budget;
        const auto listener = spectator_listener(world, overlays_.spectated, camera_.view(space, aspect()));
        for (unsigned count = 0; accumulator_ >= limits::step && count < limits::max_catchup &&
                                 match_->phase() != Phase::Complete; ++count) {
            if (budget.should_yield(count)) {
                ++budget_yields_;
                break;
            }
            if (const auto *actor = world.inspect(world.possessed()); actor && active) {
                const auto yaw = camera_.yaw_at(space, actor->position);
                world.player_intent({.east = CameraRig::movement_east(yaw, x, z, camera_.reflected_chart),
                                     .north = CameraRig::movement_north(yaw, x, z, camera_.reflected_chart),
                                     .primary = primary || primary_tap_,
                                     .ability = down(Action::Ability) || ability_tap_,
                                     .target = {}, .facing_yaw = yaw + half_turn, .facing = true,
                                     .facing_pitch = camera_.aim_elevation(false), .sprint = down(Action::Sprint),
                                     .secondary = secondary || secondary_tap_, .controller_aim = controller_aim_,
                                     .extra_ability_taps = class_taps_,
                                     .swim_vertical = double(down(Action::Jump) || down(Action::Rise)) - down(Action::Descend),
                                     .blade_parallax = character_aim::parallax(camera_,world)});
            }
            tick(listener);
            primary_tap_ = secondary_tap_ = ability_tap_ = false;
            class_taps_ = 0;
            accumulator_ -= limits::step;
        }
        sync_camera();
        const auto *actor = world.inspect(world.possessed());
        camera_.aim_zoom = std::lerp(camera_.aim_zoom, actor && actor->weapon.phase == WeaponPhase::Draw && secondary ? 1. : 0.,
                                    1. - std::exp(-16. * delta));
    }

    void begin_frame() {
        drawable_size(runtime_.window(), &width_, &height_);
        width_ = std::max(width_, 1);
        height_ = std::max(height_, 1);
        runtime_.icons.prepare(catalog_);
        runtime_.new_frame();
        const auto display = ImGui::GetIO().DisplaySize;
        configure_hud_scale(hud_viewport_scale(display.x, display.y, settings_.ui_scale));
        ImGui::NewFrame();
    }

    HudRequests draw(const Camera &view, bool hud = true) {
        HudRequests requests;
        auto &world = match_->world();
        const auto spectator = hud ? spectator_view(world, overlays_.spectated, camera_, settings_.character_first_person,
                                                    aspect(), &motion_, alpha()) : std::nullopt;
        const auto &camera = spectator ? spectator->camera : view;
        const bool eye = hud && (spectator ? spectator->first_person : camera_.first_person || close_eye_);
        const auto hidden = spectator ? spectator->hidden : eye ? world.possessed() : Handle{};
        renderer_.draw(world, camera, width_, height_, settings_.graphics.scene, hidden, &motion_, alpha(), eye,
                       {}, match_->player_team());
        if (!hud) {
            ImGui::EndFrame();
            return requests;
        }
        overlays_.menu = blocking();
        overlays_.fallen = match_->awaiting_wave();
        draw_world_overlays(overlays_, world, camera, runtime_.icons, settings_, runtime_.console.open,
                            &motion_, alpha(), match_->player_team(), &input_, false, spectator ? &*spectator : nullptr, {}, &runtime_);
        const auto graphics = settings_.graphics;
        if (!runtime_.console.open)
            requests = draw_hud(hud_, settings_, *match_, field_, renderer_, camera, overlays_, input_, runtime_, combat_.error());
        if (settings_.graphics != graphics)
            runtime_.set_presentation(settings_.graphics, profiling_, no_vsync_);
        if (settings_.show_fps && !user_.empty())
            draw_fps(runtime_.frame_readout_ms(),0,&runtime_.content_ui());
        chat_.draw_content(runtime_.content_ui(), world, input_, match_->player_team(), !blocking() && focused_);
        const auto command = draw_console(overlays_, world, settings_, runtime_.console, policy_);
        if (command.spectator_started) {
            if (match_->phase() == Phase::Deployment)
                match_->watch();
            resume();
        }
        if (!command.destination.empty()) {
            runtime_.travel_request = command.destination;
            requests.title = true;
        }
        quit_ |= command.quit;
        requests.restart |= command.restart;
        ImGui::Render();
        runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        runtime_.draw_feedback(title, settings_.ui_scale, [&] {
            auto snapshot = feedback_battle(world, camera, renderer_.stats(), audio_.stats(), overlays_.selected);
            snapshot["settings"] = feedback_settings(settings_, input_);
            snapshot["kilnwater"] = {{"score", match_->score()}, {"clock", match_->match_time()},
                                      {"phase", static_cast<int>(match_->phase())}, {"winner", match_->winner()}};
            return snapshot;
        });
        audio_.master = settings_.master;
        audio_.effects = settings_.effects;
        audio_.ambience = settings_.ambience;
        audio_.music = settings_.music;
        audio_.muted = settings_.mute;
        hud_.menu.sounds.play(audio_);
        const auto sources = scene_.sources(audio_, world, motion_, camera, alpha(), paused());
        std::array<AudioEmitter, 14> emitters{};
        auto count = std::min(sources.size(), std::size_t(10));
        std::copy_n(sources.begin(), count, emitters.begin());
        const auto shore=survey_site(1735.,1078.);
        if (const auto emitter = audio_.bound_emitter("kilnwater:estuary",
            field_.terrain.space().from_fermi(shore.west, shore.north, .18), 32008413)) emitters[count++] = *emitter;
        if (const auto emitter = audio_.bound_emitter("kilnwater:forest", camera.position, 32008414,
            world.indoors(camera.position) ? .10f : .28f)) emitters[count++] = *emitter;
        audio_.pump(world, camera, std::span(emitters).first(count));
        return requests;
    }

    void apply(const HudRequests &request) {
        if (request.supplies)
            match_->set_field_supplies(*request.supplies);
        if (request.restart || (request.roster_changed && match_->phase() == Phase::Deployment))
            reset(match_->rules());
        else if (request.roster_changed)
            match_->world().set_spawn_rosters(settings_.spawn_rosters(catalog_.factions));
        if (request.combat_changed)
            configure_combat();
        if (request.watch)
            watch();
        if (request.join >= 0 && match_->join(request.join, hud_.role))
            resume();
        if (request.resume)
            resume();
        if (request.save)
            save_settings();
        title_ |= request.title;
    }

    Json report(Tick measured_from, double wall_seconds) const {
        const auto &stats = match_->stats();
        const auto &sim = match_->world().stats();
        const auto percentile = [](std::vector<double> values, double p) {
            if (values.empty())
                return 0.;
            const auto position = values.begin() + static_cast<std::ptrdiff_t>(p * (values.size() - 1));
            std::nth_element(values.begin(), position, values.end());
            return *position;
        };
        return {{"map", id}, {"fighters_per_side", fighters}, {"guards_per_side", guards},
                {"peak_actors", sim.peak_actors}, {"current_actors", match_->world().population()},
                {"wall_seconds", wall_seconds}, {"running_seconds", (match_->now() - measured_from) * limits::step},
                {"sim_seconds", match_->now() * limits::step}, {"target", match_->rules().target},
                {"score", match_->score()}, {"winner", match_->winner()}, {"decision", static_cast<int>(match_->decision())},
                {"fighter_kills", stats.fighter_kills}, {"guard_kills", stats.guard_kills}, {"rank_credits", stats.rank_credits},
                {"rank_advances", stats.rank_advances}, {"waves", stats.waves}, {"respawns", stats.respawns},
                {"guard_returns", stats.guard_returns}, {"player_returns", stats.player_returns},
                {"pickup_player", stats.pickup_player}, {"pickup_bot", stats.pickup_bot},
                {"paths", sim.paths}, {"path_failures", sim.path_failures}, {"hits", sim.hits}, {"shots", sim.shots},
                {"melee", sim.melee}, {"heals", sim.heals}, {"actor_overflow", sim.actor_overflow},
                {"frame_ms_median", percentile(frames_, .50)}, {"frame_ms_p95", percentile(frames_, .95)},
                {"tick_ms_median", percentile(ticks_, .50)}, {"tick_ms_p95", percentile(ticks_, .95)},
                {"frame_samples", frames_.size()}, {"sim_budget_yields", budget_yields_},
                {"gpu", renderer_.stats().gpu}, {"scene", {width_, height_}}, {"props", field_.props.size()},
                {"source_build","12.1.5.70783"},{"source_map",1280},{"structures",field_.structure_count},
                {"scenery",field_.scenery_count},{"furnishings",field_.furnishing_count},
                {"clearance_omissions",field_.clearance_omissions},
                {"clearance_omission_ids",field_.clearance_omission_ids},
                {"audio_driver", audio_.stats().driver}, {"audio_played", audio_.stats().played},
                {"music", audio_.stats().music.track}, {"music_frames", audio_.stats().music.rendered_frames},
                {"music_error", audio_.stats().music.error}};
    }

    static void write_report(const fs::path &output, const Json &data) {
        fs::create_directories(output);
        std::ofstream stream(output / "match.json");
        stream << data.dump(2) << '\n';
        if (!stream)
            throw std::runtime_error("Could not write Kilnwater receipt");
    }

    AppRuntime &runtime_;
    const Catalog &catalog_;
    const Battlefield &field_;
    fs::path assets_, user_;
    bool no_vsync_;
    CombatAiOptions combat_ai_;
    Renderer renderer_;
    Audio audio_;
    AudioScene scene_;
    MotionHistory motion_;
    std::unique_ptr<Match> match_;
    CombatSession combat_;
    Input input_, profile_input_;
    Settings settings_;
    CameraRig camera_;
    UiState overlays_;
    HudState hud_;
    ConsolePolicy policy_;
    TeamChatOverlay chat_;
    std::vector<double> frames_, ticks_;
    Handle body_{};
    double accumulator_ = 0;
    Tick next_score_cue_ = 0;
    unsigned budget_yields_ = 0, class_taps_ = 0;
    int width_ = 1, height_ = 1;
    bool focused_ = false, quit_ = false, title_ = false, profiling_ = false, close_eye_ = false;
    bool primary_tap_ = false, secondary_tap_ = false, ability_tap_ = false, controller_aim_ = false;
};

} // namespace

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &user, const fs::path &output,
                     const std::string &scenario, bool no_vsync, const CombatAiOptions &combat_ai, bool diagnostic, const std::string &rules_id) {
    auto catalog = load_catalog(assets, user, assets / "kilnwater", scenario);
    select_match_rules(catalog, rules_id, "kilnwater:narrows");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    if (diagnostic) {
        Client client(runtime, catalog, field, assets, {}, true, {}, {.target = 3, .staging = seconds(2), .field_supplies = true});
        return client.capture(output);
    }
    Client client(runtime, catalog, field, assets, user, no_vsync, combat_ai);
    return client.run(output);
}

void profile_match(const fs::path &assets, const fs::path &user, const fs::path &output, double duration,
                   int width, int height, const CombatAiOptions &combat_ai) {
    const auto catalog = load_catalog(assets, user, assets / "kilnwater", id);
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    AppRuntime runtime;
    runtime.initialize({.width = width, .height = height, .hidden = true, .silent_audio = true}, assets);
    Client client(runtime, catalog, field, assets, user, true, combat_ai);
    client.run(output, duration);
}

} // namespace curved::kilnwater
