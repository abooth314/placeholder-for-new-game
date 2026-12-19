#include "modes/tideglass/client.hpp"
#include "view/character_aim.hpp"
#include "content/matches_content.hpp"
#include "app/combat_session.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "audio/scene.hpp"
#include "modes/tideglass/hud.hpp"
#include "modes/tideglass/buildings.hpp"
#include "modes/tideglass/mine.hpp"
#include "modes/tideglass/ship.hpp"
#include "modes/tideglass/structure_fit.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/picking.hpp"
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <backends/imgui_impl_opengl3.h>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace curved::tideglass {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr auto pi = std::numbers::pi;

Json profile_distribution(std::vector<double> values) {
    if (values.empty()) return nullptr;
    const double mean = std::accumulate(values.begin(), values.end(), 0.) / values.size();
    std::ranges::sort(values);
    return {{"samples", values.size()}, {"mean", mean}, {"p50", values[(values.size() - 1) / 2]},
            {"p95", values[(values.size() - 1) * 95 / 100]}, {"p99", values[(values.size() - 1) * 99 / 100]}};
}

class Client {
  public:
    Client(AppRuntime &runtime, const Catalog &catalog, const Battlefield &field, const fs::path &assets,
           const fs::path &user, bool no_vsync, const CombatAiOptions &adaptive, bool cpu_terrain_rebase = false)
        : runtime_(runtime), catalog_(catalog), field_(field), assets_(assets), user_(user),
          adaptive_(adaptive), no_vsync_(no_vsync),
          renderer_(catalog, field.terrain, cpu_terrain_rebase, field.props), audio_(catalog, assets, runtime.battle_audio_bank()) {
        // The source chart's east is negative native Fermi X.
        camera_.reflected_chart = true;
        if (!user_.empty())
            settings_.load(user_ / "settings.json", input_);
        if (adaptive_.mode)
            settings_.combat_ai_mode = *adaptive_.mode;
        if (input_.binding(Action::Activate) == SDL_SCANCODE_UNKNOWN && !input_.uses_key(SDL_SCANCODE_B))
            input_.set_binding(Action::Activate, SDL_SCANCODE_B);
        runtime_.set_presentation(settings_.graphics, user_.empty(), no_vsync_);
        renderer_.set_weather(Weather::Rain);
        focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
        policy_.fixed_roster = true;
        policy_.destinations = runtime_.destinations;
        policy_.possess = [this](Handle body) {
            if (!match_->take_control(body))
                return false;
            resume();
            return true;
        };
        policy_.release = [this] { watch(); };
        policy_.can_spectate = [this] { return match_->player_team() < 0 && match_->phase() != Phase::Complete; };
        reset();
    }

    bool run(double profile_seconds = 0., const fs::path &profile_output = {}, bool native_cpu_profile = false) {
        profiling_ = profile_seconds > 0.;
        if (profiling_) {
            runtime_.set_presentation(settings_.graphics, true, true);
            match_->world().enable_native_timing(native_cpu_profile);
            watch();
            for (Tick tick = 0; tick < seconds(110) && match_->phase() != Phase::Complete; ++tick) match_->step();
            if (match_->phase() != Phase::Battle) throw std::runtime_error("Tideglass profile did not reach the battle");
            match_->world().clear_sounds();
            scene_.reset(match_->world());
            motion_.clear();
            camera_.focus(field_.terrain.space().offset(field_.posts[1].point, 0, 1.15, 0), 76);
            camera_.yaw = -.7;
            camera_.pitch = .56;
        }
        auto previous = Clock::now();
        const auto measure_at = previous + std::chrono::seconds(1);
        auto measured_from = measure_at;
        std::vector<double> frames, advances, scenes, gpu, triangles, terrain_triangles;
        std::uint64_t first_tick = 0, gpu_samples = renderer_.stats().gpu_samples;
        NativeCpuProfile initial_cpu{};
        double clamped_seconds = 0.;
        while (!quit_ && !title_) {
            auto now = Clock::now();
            if (profiling_ && !frames.empty() &&
                std::chrono::duration<double>(now - measured_from).count() >= profile_seconds) break;
            double elapsed = std::chrono::duration<double>(now - previous).count();
            previous = now;
            if (profiling_ && now >= measure_at && frames.empty()) {
                // Hidden swaps need not bound the driver's queue. Separate
                // warmup work, then include final GPU completion in throughput.
                glFinish();
                now = previous = Clock::now();
                elapsed = 0.;
                measured_from = now;
                first_tick = match_->now();
                initial_cpu = match_->world().stats().cpu;
            }
            poll();
            if (quit_)
                break;
            runtime_.observe_frame(elapsed * 1000., match_->now(), match_->world().stats().last_tick_ms);
            runtime_.team_chat.advance(match_->world());
            begin_frame();
            const auto before_advance = profiling_ ? Clock::now() : Clock::time_point{};
            advance(std::min(.10, elapsed));
            const auto before_draw = profiling_ ? Clock::now() : Clock::time_point{};
            apply(draw());
            runtime_.swap();
            if (profiling_ && now >= measure_at) {
                frames.push_back(elapsed * 1000.);
                clamped_seconds += std::max(0., elapsed - .10);
                advances.push_back(std::chrono::duration<double, std::milli>(before_draw - before_advance).count());
                const auto &render = renderer_.stats();
                scenes.push_back(render.submit_ms);
                triangles.push_back(render.triangles);
                terrain_triangles.push_back(render.terrain_triangles_submitted);
                if (render.gpu_samples != gpu_samples) { gpu.push_back(render.gpu_ms); gpu_samples = render.gpu_samples; }
            }
        }
        if (profiling_) {
            if (frames.empty()) throw std::runtime_error("Tideglass profile captured no measured frames");
            const auto drain_at = Clock::now();
            glFinish();
            const double gpu_drain_seconds = std::chrono::duration<double>(Clock::now() - drain_at).count();
            const double elapsed = std::chrono::duration<double>(Clock::now() - measured_from).count();
            const auto &render = renderer_.stats();
            const auto &world = match_->world();
            Json receipt{{"schema", 1}, {"mode", "real-time-tideglass-observer-profile"},
                {"view", "Waterworks district"}, {"frames", frames.size()}, {"wall_seconds", elapsed},
                {"simulation_seconds", (match_->now() - first_tick) * limits::step},
                {"average_fps", frames.size() / elapsed}, {"clamped_wall_seconds", clamped_seconds},
                {"gpu_completed", true}, {"gpu_drain_seconds", gpu_drain_seconds},
                {"frame_ms_scope", "loop submission intervals; FPS includes final GPU completion"},
                {"frame_ms", profile_distribution(frames)}, {"advance_cpu_ms", profile_distribution(advances)},
                {"scene_submit_ms", profile_distribution(scenes)}, {"scene_gpu_ms_async", profile_distribution(gpu)},
                {"triangles", profile_distribution(triangles)}, {"terrain_triangles", profile_distribution(terrain_triangles)},
                {"terrain_visibility_updates", render.terrain_visibility_updates},
                {"resolution", {render.scene_width, render.scene_height}}, {"gpu", render.gpu},
                {"catalog_fingerprint", catalog_.fingerprint}, {"world_digest", std::to_string(world.digest())},
                {"hits", world.stats().hits}, {"route_failures", world.stats().path_failures},
                {"scenery_lod", {{"enabled", render.scenery_lod_enabled}, {"instances", render.scenery_lod_instances},
                    {"full_triangles", render.scenery_triangles_full}, {"submitted_triangles", render.scenery_triangles_submitted}}},
                {"mesh_indexing", render.mesh_indexing_enabled}, {"success", true},
                {"hidden_window", true}, {"silent_audio", true}, {"moving_character", false}};
            if (native_cpu_profile) {
                const auto timing = [](const NativeTiming &end, const NativeTiming &start) {
                    return Json{{"calls", end.calls - start.calls}, {"total_ms", (end.microseconds - start.microseconds) / 1000.}};
                };
                const auto &cpu = world.stats().cpu;
                receipt["native_cpu"] = {{"scope", "measured ticks only; nested slices overlap"},
                    {"planning", timing(cpu.planning, initial_cpu.planning)},
                    {"movement", timing(cpu.movement, initial_cpu.movement)},
                    {"support_admission", timing(cpu.support_admission, initial_cpu.support_admission)},
                    {"static_collision", timing(cpu.static_collision, initial_cpu.static_collision)}};
            }
            fs::create_directories(profile_output);
            begin_frame();
            draw();
            Renderer::screenshot(profile_output / "profile.bmp", width_, height_);
            runtime_.swap();
            std::ofstream(profile_output / "profile.json") << receipt.dump(2) << '\n';
        }
        combat_.finish();
        runtime_.team_chat.finish();
        if (!profiling_) save();
        return title_;
    }

    void capture(const fs::path &output) {
        fs::create_directories(output);
        Json files = Json::array();
        const char *requested=std::getenv("CURVED_TIDEGLASS_CAPTURE_FILTER");
        const std::string filter=requested?","+std::string(requested)+",":"";
        const auto shot = [&](std::string name, bool scene_only = true) {
            if(!filter.empty()&&filter.find(","+name+",")==std::string::npos)return;
            for (int pass = 0; pass < 2; ++pass) {
                begin_frame();
                draw(scene_only);
                if (pass == 1)
                    Renderer::screenshot(output / (name + ".bmp"), width_, height_);
                runtime_.swap();
            }
            files.push_back(std::move(name));
        };
        const auto &space = field_.terrain.space();
        const auto orbit = [&](h3::Vec target, double distance, double yaw, double pitch) {
            camera_.focus(space.offset(target, 0, 1.15, 0), distance);
            camera_.yaw = yaw;
            camera_.pitch = pitch;
        };
        const auto eyes = [&](h3::Vec from, h3::Vec toward, double pitch = .04) {
            camera_.focus(space.offset(from, 0, 1.64, 0));
            camera_.first_person = true;
            camera_.yaw = field_.heading(from, toward) + pi;
            camera_.pitch = pitch;
        };

        hud_.menu.show(GameMenuPage::Character);runtime_.content_ui().enqueue({{"type","intent"},{"intent","deployment"}});
        shot("01-deployment", false);
        hud_.map = true;
        shot("02-map", false);
        hud_.map = false;
        orbit(field_.ground({-5, 55}), 415, pi, 1.54);
        shot("03-overview-north-up");
        Json projected=Json::array();
        const auto overview_view=camera_.view(space,aspect());
        const auto anchor=[&](std::string_view id,h3::Vec p){
            const auto screen=CameraRig::project(p,overview_view,width_,height_);
            projected.push_back({{"id",id},{"native_fermi_m",space.fermi(p)},{"pixel",{screen.x,screen.y}},{"visible",screen.visible}});
        };
        for(std::size_t i=0;i<site_count;++i)anchor(districts[i].name,field_.posts[i].point);
        anchor("Stronghold",field_.bases[0].start.gate);anchor("Landing",field_.bases[1].start.gate);
        anchor("Overlook",field_.ground(from_source(1120,1100)));
        anchor("Island lighthouse",field_.ground(from_source(1213,1358)));
        std::ofstream(output/"overview-anchors.json")<<projected.dump(2)<<'\n';

        for (std::size_t team = 0; team < team_count; ++team) {
            const auto &base = field_.bases[team];
            orbit(team==0?space.offset(base.room,0,10.,0):base.start.muster, team==0?83:105, base.start.yaw + (team==0?2.1:.67), .63);
            shot(team == 0 ? "04-stronghold-closed" : "05-landing-closed");
            const auto gate_inside=space.offset(base.start.gate,0.,0.,-12.,base.start.yaw);
            const auto gate_outside=space.offset(base.start.gate,0.,0.,12.,base.start.yaw);
            eyes(gate_inside,gate_outside);
            shot(team == 0 ? "stronghold-gate-inside-closed" : "landing-gate-inside-closed");
            if(team==0) {
                eyes(space.offset(base.room,0,1.2,3.3,base.start.yaw),space.offset(base.room,0,1.2,-3.6,base.start.yaw),-.055);
            } else {
                const auto ship=field_.fixed(ship_fit::site,camps[1].grade);
                const double yaw=space.transport_yaw(ship,base.room,ship_fit::yaw());
                eyes(space.offset(base.room,3.6,.035,-2.6,yaw),space.offset(base.room,-2.8,.035,-7.,yaw),-.02);
            }
            shot(team == 0 ? "06-stronghold-interior" : "07-landing-interior");
        }
        orbit(field_.posts[0].point, 58, -.78, .42);
        shot("08-lighthouse-yard");
        eyes(field_.loft_point(house_stair_x, house_gallery_rise+.01, house_gallery_z), field_.loft_point(0, house_gallery_rise+.01, 0), -.04);
        shot("house-c-upper-gallery");
        shot("09-waterworks-upper-gallery");
        eyes(field_.loft_point(0,house_rear_floor+.01,-12.5),field_.loft_point(0,house_rear_floor+.01,-8.0));
        shot("house-c-rear-bay");
        orbit(field_.posts[1].point, 76, -.7, .56);
        shot("10-waterworks-district");
        eyes(field_.ground(from_source(990.,950.)),field_.ground(from_source(960.6,977.7)),-.10);
        shot("polish-waterworks-ground");
        orbit(field_.posts[1].point,92.,2.2,.75);shot("polish-waterworks-reverse");
        orbit(field_.ground(from_source(1267.,919.)),22.,1.2,.65);shot("polish-mines-props");
        eyes(field_.ground(from_source(1248.,938.)),field_.ground(from_source(1275.,910.)),-.15);shot("polish-rail-ground");
        const auto house_c=field_.fixed(buildings[5].site,buildings[5].height);
        orbit(space.offset(house_c,0,-3.,-10.,buildings[5].yaw),38.,buildings[5].yaw+.7,.18);shot("detail-house-c-river");
        orbit(space.offset(house_c,0,10.,-3.,buildings[5].yaw),48.,buildings[5].yaw+pi+.4,.40);shot("detail-house-c-rear-roof");
        orbit(field_.posts[2].point, 82, 2.47, .57);
        shot("11-mines-district");
        orbit(field_.fixed(gallery,gallery_grade), 35, 2.78, .46);
        shot("12-mine-mouth");
        eyes(field_.fixed(mine_stations[2],mine_floor+.08),field_.fixed(mine_stations[3],mine_floor+.08));
        shot("13-covered-mine");
        for (std::size_t i = 0; i < crossings.size(); ++i) {
            orbit(field_.bridge_point(i, 0, 0), 32, .85 + i * .30, .32);
            shot(i == 0 ? "14-waterworks-west-bridge" : "15-waterworks-north-bridge");
            orbit(space.offset(field_.bridge_point(i,0,0),0,-2.5,0),33.,crossings[i].yaw-pi/2,.18);
            shot(i == 0 ? "west-bridge-side" : "north-bridge-side");
        }
        constexpr std::array rim_names{"16-nw-island-wrecks", "17-n-offshore-fleet", "18-ne-ruins", "19-e-mines-rim",
                                       "20-se-wall-rainbow", "21-s-waterworks-rim", "22-sw-stronghold", "23-w-broken-tower"};
        for (std::size_t i = 0; i < rim_sites.size(); ++i) {
            const auto site = rim_sites[i];
            const auto at = field_.ground(site);
            if(i==1)orbit(field_.fixed(from_source(1550,1040),15.),190.,pi,.64);
            else orbit(i==0?space.offset(at,0,32.,0):at,i==0?145:84,field_.heading(at,field_.ground({0,0})),i==2?.85:.58);
            shot(rim_names[i]);
        }
        // Close, source-fitted views of the waterway leading to the three
        // waterfall placements. Camera elevation follows the actual liquid
        // surface rather than an assumed global sea level.
        const auto water_eye=[&](Site site) {
            const auto base=field_.fixed(site,0.);
            return space.lift(space.ground(base),field_.terrain.water_level_at(base)-1.42);
        };
        const auto stream_bridge_site=from_source(1004.92448,883.72428);
        const auto stream_bridge=field_.fixed(stream_bridge_site,12.13648*.72);
        const double stream_bridge_yaw=fitted_heading(stream_bridge_site,13.*pi/180.+pi/2,12.13648*.72);
        constexpr double stream_bridge_scale=2.1425781*.72;
        eyes(space.offset(stream_bridge,0,.32*stream_bridge_scale,-7.4*stream_bridge_scale,stream_bridge_yaw),
             space.offset(stream_bridge,0,.32*stream_bridge_scale,7.4*stream_bridge_scale,stream_bridge_yaw),-.02);
        shot("waterfall-footbridge");
        eyes(water_eye({170.,-119.}),water_eye({176.,-144.}),.06);
        shot("waterfall-channel-approach");
        eyes(water_eye({175.,-140.}),field_.fixed({180.,-151.},18.),.25);
        shot("waterfall-lower-pool");
        eyes(water_eye({173.,-144.}),field_.fixed({181.,-154.},13.),.02);
        shot("waterfall-boulder-waterline");
        eyes(field_.fixed({168.,-135.},water_level(168.,-135.)-4.),field_.fixed({180.,-154.},7.5),.10);
        shot("waterfall-boulder-underwater");
        eyes(water_eye({170.,-119.}),field_.fixed({160.,-210.},65.),.64);
        shot("waterfall-rainbow-look");
        orbit(field_.fixed({190.,-160.},23.),64.,1.3,.42);
        shot("waterfall-two-tiers");
        eyes(water_eye({198.,-163.}),field_.fixed({190.,-171.},36.),.20);
        shot("waterfall-upper-pool");
        eyes(field_.fixed({174.,-140.},5.),field_.fixed({179.,-150.},5.));
        shot("waterfall-underwater");
        for(std::size_t i=0;i<std::size(mine_rooms);++i) {
            const auto origin=field_.fixed(mine_rooms[i],mine_floor);
            eyes(space.offset(origin,0,.08,-8.),space.offset(origin,4.,.08,12.),-.02);
            shot("mine-chamber-"+std::to_string(i+1));
        }
        orbit(field_.ground(from_source(1120,1100)),83.,.7,.58);shot("overlook-relief");
        for(const auto &prop:field_.props)if(prop.visual=="tideglass:waterwheel") {
            orbit(space.offset(prop.position,0,3.614*prop.scale,0),34.,prop.yaw+.2,.12);
            shot("waterworks-measured-wheel");
        }
        const auto ship=field_.fixed(ship_fit::site,camps[1].grade);const double ship_yaw=ship_fit::yaw();
        eyes(space.offset(ship,-2.3,ship_fit::hold_floor+.08,12.,ship_yaw),
             space.offset(ship,0.,ship_fit::hold_floor+.08,6.,ship_yaw),-.02);
        shot("landing-hold-muster");
        orbit(space.offset(ship,0,3.,30.,ship_yaw),44.,ship_yaw+.8,.26);shot("detail-ship-bow");
        orbit(space.offset(ship,-7.,0,-18.,ship_yaw),45.,ship_yaw-pi/2,.25);shot("detail-ship-port-aft");
        orbit(space.offset(ship,0,8.,0,ship_yaw),91.,ship_yaw+.8,.38);shot("polish-ship-silhouette");
        orbit(field_.bases[1].start.gate,50.,camps[1].yaw+1.3,.30);shot("detail-landing-boarding");
        eyes(space.offset(ship,-2.3,-4.65,10.,ship_yaw),space.offset(ship,-2.3,-4.65,-11.,ship_yaw));shot("ship-lower-hold");
        orbit(space.offset(ship,0,0,ship_fit::aft,ship_yaw),38.,-.4,.48);shot("ship-upper-quarterdeck");
        // Native camera samples from the actual source-fitted liquid columns,
        // below the western shore, fixed bridge and staging hull respectively.
        eyes(field_.fixed({-168.,-21.},-5.),field_.fixed({-156.,-21.},-5.));shot("water-coast-underwater");
        const auto bridge_water_side=[&](double x) {
            const auto at=field_.bridge_point(0,x,0.);
            return space.lift(space.ground(at),field_.terrain.water_level_at(at)-3.);
        };
        eyes(bridge_water_side(-8.),bridge_water_side(8.));shot("water-west-bridge-underwater");
        eyes(field_.fixed({60.,225.},-4.5),field_.fixed({84.,225.},-4.5));shot("water-landing-underwater");
        for(const auto &prop:field_.props) {
            if(prop.visual!="tideglass:cottage"&&prop.visual!="tideglass:house_e"&&prop.visual!="tideglass:house_c")continue;
            if(!field_.terrain.within_boundary(prop.position))continue;
            eyes(space.offset(prop.position,0,.08,3.,prop.yaw),space.offset(prop.position,-5.8,.08,-4.,prop.yaw));
            const auto index=&prop-field_.props.data();
            shot("house-interior-"+std::to_string(index));
        }
        // Stable building identities make roof joins and room dressing
        // reviewable even when an earlier scenery placement is added/removed.
        for(std::size_t i=0;i<buildings.size();++i) {
            const auto &b=buildings[i];const auto origin=field_.fixed(b.site,b.height);
            const auto local=[&](double x,double y,double z){return space.offset(origin,x,y,z,b.yaw);};
            const auto name="fidelity-house-"+std::to_string(i+1);
            const double wall=i==5||i==6?8.:4.25;
            const double center_y=std::string_view(b.visual)=="cottage"?12.5:10.5;
            orbit(local(0,center_y,0),i==6?70.:i==5?51.:49.,b.yaw+.65,.26);shot(name+"-exterior");
            orbit(local(0,center_y,0),i==6?70.:i==5?51.:49.,b.yaw+pi-.65,.26);shot(name+"-reverse");
            eyes(local(1.2,.08,b.body_z+2.5),local(-3.3,.08,b.body_z-b.depth*.33),-.055);shot(name+"-interior");
            eyes(local(-b.width*.78,wall-3.,b.body_z+b.depth*.70),
                 local(0,wall-3.,b.body_z),-.23);shot(name+"-eaves");
        }
        for(std::size_t i=0;i<std::size(mine_rooms);++i) {
            const auto origin=field_.fixed(mine_rooms[i],mine_floor);
            eyes(space.offset(origin,-4.,.08,4.),space.offset(origin,8.,.08,-12.),-.18);
            shot("fidelity-mine-"+std::to_string(i+1));
        }
        for(const auto &prop:field_.props)if(prop.visual=="tideglass:mine_entrance") {
            const auto at=[&](double x,double y,double z){return space.offset(prop.position,x,y,z,prop.yaw);};
            orbit(at(4.1,8.,-3.2),57.,prop.yaw+.65,.28);shot("fidelity-mine-entrance-exterior");
            orbit(at(4.1,8.,-3.2),57.,prop.yaw-.65,.28);shot("fidelity-mine-entrance-reverse");
            eyes(at(-.8,-.4,18.),at(4.1,2.0,-3.2),-.16);shot("fidelity-mine-entrance-ground");
            eyes(at(6.,4.75,-.7),at(-2.,4.75,-7.),-.04);shot("fidelity-mine-entrance-room");
            const auto entry=mine_entry(space);
            eyes(space.offset(entry.center,0,1.25,-8.,entry.yaw),space.offset(entry.center,0,-1.0,8.,entry.yaw),-.04);
            shot("fidelity-mine-undercroft");
        }

        match_->world().ai = false;
        apply({.join = 0});
        const auto body = match_->world().possessed();
        if (!body)
            throw std::runtime_error("Could not deploy a diagnostic player");
        shot("24-muster-hud", false);
        for (Tick i = 0; i < battleground_preparation_ticks; ++i)
            tick();
        for (std::size_t team = 0; team < team_count; ++team) {
            const auto &base = field_.bases[team];
            orbit(base.start.muster, 39, base.start.yaw + .40, .29);
            shot(team == 0 ? "25-stronghold-open" : "26-landing-open");
            const auto gate_inside=space.offset(base.start.gate,0.,0.,-12.,base.start.yaw);
            const auto gate_outside=space.offset(base.start.gate,0.,0.,12.,base.start.yaw);
            eyes(gate_inside,gate_outside);
            shot(team == 0 ? "stronghold-gate-inside-open" : "landing-gate-inside-open");
            eyes(base.exit,field_.posts[team==0?0:2].point);
            shot(team == 0 ? "stronghold-exit-to-lighthouse" : "landing-exit-to-mines");
        }
        for (std::size_t i = 0; i < site_count; ++i) {
            const auto near_post = field_.terrain.surface(space.offset(field_.posts[i].point, 1.35, 0, -2.6));
            if (!match_->world().teleport(body, near_post))
                throw std::runtime_error("Could not place the diagnostic player at " + std::string(districts[i].name));
            const double facing = field_.heading(near_post, field_.posts[i].point);
            match_->player_intent({.target = {}, .facing_yaw = facing, .facing = true});
            tick();
            if (!match_->interact())
                throw std::runtime_error("Could not stage tuning at " + std::string(districts[i].name));
            previous_body_ = {};
            sync_camera();
            camera_.yaw = facing + pi + .21;
            if (i == 0) {
                for (Tick j = 0; j < channel_time / 2; ++j)
                    tick();
                shot("27-player-tuning", false);
                for (Tick j = 0; j < channel_time / 2; ++j)
                    tick();
                shot("28-contested-hud", false);
            } else {
                for (Tick j = 0; j < channel_time; ++j)
                    tick();
            }
        }
        for (Tick i = 0; i < contention_time + seconds(3); ++i)
            tick();
        shot("29-held-hud", false);
        while (match_->phase() != Phase::Complete && match_->battle_remaining() > 0)
            tick();
        if (match_->rules().winner() != 0 || match_->rules().scores()[0] != score_cap)
            throw std::runtime_error("Tideglass diagnostic did not end at the score cap");
        shot("30-result", false);
        const Json result{
            {"session", scenario_id}, {"frames", files}, {"props", field_.props.size()},
            {"terrain_vertices", field_.terrain.nodes().size()}, {"curvature_m", curvature},
            {"actors", match_->world().actors().size()}, {"secured", match_->stats().secured},
            {"scores", match_->rules().scores()}, {"winner", match_->rules().winner()},
            {"last_award", match_->stats().last_awards}, {"ticks", match_->now()},
            {"source_build","12.1.5.70783"},{"queue","Blitz 8v8"},
            {"capture_filter",requested?requested:"all"},
            {"liquid_faces",field_.terrain.recipe().layout->liquid_triangles.size()},
            {"audio", {{"driver", audio_.stats().driver}, {"played", audio_.stats().played},
                       {"sample_count", audio_.stats().samples},
                       {"music", {{"playlist", audio_.stats().music.playlist},
                                  {"track", audio_.stats().music.track},
                                  {"title", audio_.stats().music.title},
                                  {"tracks", audio_.stats().music.tracks},
                                  {"position_frames", audio_.stats().music.position_frames},
                                  {"rendered_frames", audio_.stats().music.rendered_frames},
                                  {"error", audio_.stats().music.error}}}}},
        };
        std::ofstream file(output / "capture.json");
        file << result.dump(2) << '\n';
        if (!file)
            throw std::runtime_error("Could not write Tideglass capture receipt");
    }

  private:
    double aspect() const { return double(width_) / height_; }
    bool paused() const { return hud_.paused || runtime_.console.open || runtime_.feedback.open(); }
    bool captured() const {
        return camera_.death_hold || paused() || hud_.map || chat_.open() || input_.binding() || !focused_ ||
               match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete;
    }
    double alpha() const { return paused() ? 1. : std::clamp(accumulator_ / limits::step, 0., 1.); }

    void overview() {
        camera_.focus(field_.ground({0., 40.}), 320.);
        camera_.pitch = 1.07;
        camera_.yaw = pi + .14;
    }

    void clear_input() {
        input_.clear();
        primary_tap_ = secondary_tap_ = ability_tap_ = false;
        class_taps_ = 0;
        match_->player_intent({.target = {}, .cancelled = true});
    }

    void reset() {
        combat_.finish();
        match_ = std::make_unique<Match>(catalog_, field_, settings_.spawn_rosters(catalog_.factions));
        if (!user_.empty()) {
            runtime_.combat_models.use_profile(assets_, user_);
            runtime_.team_chat.attach(match_->world(), user_);
            combat_.configure(match_->world(), assets_, user_, settings_, adaptive_, team_count);
        }
        scene_.reset(match_->world());
        motion_.clear();
        audio_.clear_world();
        hud_ = {};
        overlay_ = {};
        chat_.close();
        previous_body_ = {};
        notice_at_ = 0;
        surf_at_ = 0;
        camera_.far_distance = 1250.;
        camera_.map_radius = field_.terrain.playable_radius();
        overview();
        accumulator_ = 0.;
        clear_input();
    }

    void resume() {
        hud_.paused = hud_.map = false;
        hud_.menu.show(GameMenuPage::Root);
        runtime_.console.set_open(false);
        accumulator_ = 0.;
        clear_input();
        sync_camera();
    }

    void watch() {
        overlay_.spectated = {};
        match_->watch();
        resume();
    }

    void menu_key() {
        if (chat_.open())
            chat_.close();
        else if (hud_.map)
            hud_.map = false;
        else if ((hud_.paused || match_->phase() == Phase::Deployment) && hud_.menu.back())
            return;
        else if (match_->phase() == Phase::Preparation || match_->phase() == Phase::Battle) {
            hud_.paused = !hud_.paused;
            hud_.menu.show(GameMenuPage::Root);
        }
        clear_input();
    }

    void poll() {
        input_.begin_frame();
        auto &world = match_->world();
        const auto mouse_relative = window_relative_mouse(runtime_.window());
        auto &io = ImGui::GetIO();
        double dx = 0, dy = 0, zoom = 0;
        SDL_Event event;
        while (runtime_.poll(event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                quit_ = true;
                return;
            }
            if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                focused_ = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
                if (!focused_)
                    clear_input();
            }
            const auto route = runtime_.route_event(event, input_);
            if (route != AppRuntime::EventRoute::Scene) {
                if (route != AppRuntime::EventRoute::Consumed)
                    clear_input();
                continue;
            }
            if (chat_.shortcut(event, input_, !captured() && world.possessed() && !io.WantTextInput)) {
                clear_input();
                continue;
            }
            if (input_.binding()) {
                if (input_.event(event, true))
                    save();
                continue;
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && focused_ && !io.WantTextInput) {
                const auto key = event.key.scancode;
                if (key == input_.binding(Action::Menu) || key == input_.binding(Action::Pause) ||
                    key == SDL_SCANCODE_ESCAPE)
                    menu_key();
                else if (key == input_.binding(Action::Atlas) && !runtime_.feedback.open()) {
                    hud_.map = !hud_.map;
                    clear_input();
                }
            }
            input_.event(event, captured() || io.WantTextInput);
            if (focused_ && !io.WantCaptureMouse && event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                event.button.button == SDL_BUTTON_LEFT && (runtime_.console.open ||
                    (!captured() && match_->player_team() < 0))) {
                const auto view = camera_.view(field_.terrain.space(), aspect());
                overlay_.selected = pick_object(world, view, event.button.x, event.button.y,
                                                io.DisplaySize.x, io.DisplaySize.y);
                if (runtime_.console.open)
                    runtime_.console.select_target(world, overlay_.selected);
            }
            if (captured() || input_.down(Action::HudCursor) || (io.WantCaptureMouse && !mouse_relative))
                continue;
            if (event.type == SDL_EVENT_MOUSE_MOTION &&
                (world.possessed() || (event.motion.state & SDL_BUTTON_RMASK))) {
                dx += event.motion.xrel;
                dy += event.motion.yrel;
            } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                zoom += event.wheel.y;
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                primary_tap_ |= event.button.button == SDL_BUTTON_LEFT;
                secondary_tap_ |= event.button.button == SDL_BUTTON_RIGHT;
            }
        }
        if (!captured() && !overlay_.spectated) {
            camera_.orbit(dx, dy, false, settings_.mouse_aim_sensitivity);
            camera_.zoom(.105 * zoom, 4.4);
        }
        if (dx || dy)
            controller_aim_ = false;
    }

    void sync_camera() {
        auto &world = match_->world();
        if (hold_death_camera(camera_, world, previous_body_, alpha())) return;
        const auto &space = field_.terrain.space();
        overlay_.sync_spectator(world);
        if (const auto *actor = world.inspect(world.possessed())) {
            if (previous_body_ != actor->handle) {
                previous_body_ = actor->handle;
                camera_.focus(actor->position, 6.7);
                camera_.yaw = actor->yaw + pi;
                camera_.pitch = .33;
                if (settings_.character_first_person)
                    camera_.toggle_first_person();
            }
            camera_.set_mounted(actor->mount.phase != MountPhase::Foot);
            const auto pose = motion_.pose(world, actor->handle, alpha());
            const auto feet = pose ? pose->position : actor->position;
            const auto art = motion_.art(world, *actor, WeaponStyle::Blade, feet, alpha());
            const auto eye = camera_.first_person ? CameraRig::eye_height : CameraRig::orbit_height;
            const double time = world.time() - (1 - alpha()) * limits::step;
            camera_.track(space, activity_camera_target(space, *actor, feet, eye - sneak_crouch * art.crouch,
                                                        time, camera_.first_person), true);
        } else if (previous_body_) {
            previous_body_ = {};
            camera_.focus(match_->waiting_at().value_or(camera_.target), 24.);
        } else if (const auto waiting = match_->waiting_at()) {
            camera_.track(space, *waiting);
        }
    }

    void tick() {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        motion_.begin_step(world);
        match_->step();
        motion_.end_step(world);
        combat_.checkpoint(world);
        scene_.step(audio_, world, motion_, spectator_listener(world, overlay_.spectated, camera_.view(space, aspect())));
        audio_.events(world.events());
        audio_.sounds(world.sounds());
        world.clear_sounds();
        if (match_->now() >= surf_at_) {
            static constexpr std::array sites{from_source(1060,1290),from_source(1360,1050),from_source(1220,1390)};
            const auto at = sites[(surf_at_ / seconds(2)) % sites.size()];
            audio_.emit_bound("tideglass:surf", field_.fixed(at,.23));
            surf_at_ = match_->now() + seconds(2);
        }
        if (notice_at_ == match_->notice_sequence())
            return;
        const auto &feed = match_->notices();
        const auto count = std::min<std::size_t>(feed.size(), match_->notice_sequence() - notice_at_);
        for (std::size_t i = feed.size() - count; i < feed.size(); ++i) {
            const auto &event = feed[i];
            if (event.cue == Cue::Result && event.team < 0)
                audio_.emit_bound("tideglass:draw");
            else
                audio_.emit_mode("tideglass", static_cast<unsigned>(event.cue), event.location.value_or(h3::Vec{}), event.team == 1);
        }
        notice_at_ = match_->notice_sequence();
    }

    void advance(double delta) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        const auto pad = runtime_.gamepad.sample(captured(), bool(world.possessed()), camera_.free);
        overlay_.controller = runtime_.gamepad.name();
        if (pad_connected_ && !pad.connected)
            clear_input();
        pad_connected_ = pad.connected;
        if (focused_ && pad.hit(Action::Menu) && !input_.binding() && !runtime_.feedback.open())
            menu_key();
        if (focused_ && pad.hit(Action::Atlas) && !runtime_.feedback.open()) {
            hud_.map = !hud_.map;
            clear_input();
        }
        const auto &io = ImGui::GetIO();
        const bool active = !captured() && !io.WantTextInput;
        const bool hud_cursor = active && input_.down(Action::HudCursor);
        const bool relative = active && world.possessed() && !hud_cursor;
        if (window_relative_mouse(runtime_.window()) != relative)
            set_window_relative_mouse(runtime_.window(), relative);
        if (!active)
            clear_input();
        if (paused() || match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete) {
            accumulator_ = 0.;
            return;
        }
        const auto hit = [&](Action a) { return active && (input_.pressed(a) || pad.hit(a)); };
        const auto down = [&](Action a) { return active && (input_.down(a) || pad.down[static_cast<unsigned>(a)]); };
        const double x = active ? input_.down(Action::Right) - input_.down(Action::Left) + pad.x : 0.;
        const double z = active ? input_.down(Action::Forward) - input_.down(Action::Back) + pad.forward : 0.;
        if (active && !overlay_.spectated) {
            camera_.orbit(pad.look_x * delta * 230., pad.look_y * delta * 190., false,
                          settings_.controller_aim_sensitivity);
            camera_.zoom(pad.zoom * delta, 4.4);
        }
        if (hit(Action::Possess)) {
            if (match_->player_team() >= 0)
                watch();
            else if (match_->take_control(overlay_.selected))
                resume();
        }
        if (world.possessed()) {
            if (hit(Action::FirstPerson) && camera_.toggle_first_person()) {
                settings_.character_first_person = camera_.first_person;
                save();
            }
            if (hit(Action::Jump))
                match_->player_jump();
            if (hit(Action::Mount))
                match_->player_mount();
            if (hit(Action::Activate) && !match_->interact())
                world.interact_amenity(world.possessed());
            ability_tap_ |= hit(Action::Ability);
            secondary_tap_ |= hit(Action::Secondary);
            if (active)
                class_taps_ |= class_ability_taps(input_, pad);
        } else if (active && match_->player_team() < 0) {
            if (hit(Action::Overview) || hit(Action::Freecam))
                overlay_.spectated = {};
            if (hit(Action::Overview))
                overview();
            if (hit(Action::Freecam))
                camera_.toggle_free(space, aspect());
            if (camera_.free)
                fly_camera(camera_, space, input_, pad, 52 * delta);
            else if (!overlay_.spectated && (x || z)) {
                camera_.move(space, x * 46. * delta, 0., z * 46. * delta);
                camera_.track(space, field_.terrain.surface(camera_.target));
            }
        }
        const bool mouse = active && !hud_cursor && (relative || !io.WantCaptureMouse);
        const auto buttons = window_mouse(nullptr, nullptr);
        const bool primary = mouse && (buttons & SDL_BUTTON_LMASK);
        const bool secondary = down(Action::Secondary) || (mouse && (buttons & SDL_BUTTON_RMASK));
        if (!pad.connected || !active || primary || input_.down(Action::Ability) || input_.down(Action::Secondary))
            controller_aim_ = false;
        else if (pad.aiming())
            controller_aim_ = true;
        accumulator_ = std::min(.4, accumulator_ + delta);
        const FrameStepBudget budget;
        for (unsigned i = 0; accumulator_ + 1e-12 >= limits::step && i < limits::max_catchup &&
                             match_->phase() != Phase::Complete && !budget.should_yield(i); ++i) {
            if (const auto *actor = world.inspect(world.possessed()); actor && active) {
                const double yaw = camera_.yaw_at(space, actor->position);
                match_->player_intent({.east = CameraRig::movement_east(yaw, x, z, camera_.reflected_chart),
                    .north = CameraRig::movement_north(yaw, x, z, camera_.reflected_chart), .primary = primary || primary_tap_,
                    .ability = down(Action::Ability) || ability_tap_, .target = {}, .facing_yaw = yaw + pi,
                    .facing = true, .facing_pitch = camera_.aim_elevation(false), .sprint = down(Action::Sprint),
                    .secondary = secondary || secondary_tap_, .controller_aim = controller_aim_,
                    .extra_ability_taps = class_taps_,
                    .swim_vertical = double(down(Action::Jump) || down(Action::Rise)) - double(down(Action::Descend)),
                    .blade_parallax = character_aim::parallax(camera_,world)});
            }
            tick();
            primary_tap_ = secondary_tap_ = ability_tap_ = false;
            class_taps_ = 0;
            accumulator_ -= limits::step;
        }
        sync_camera();
        const auto *actor = world.inspect(world.possessed());
        const double zoom = actor && actor->weapon.phase == WeaponPhase::Draw && secondary ? 1. : 0.;
        camera_.aim_zoom = std::lerp(camera_.aim_zoom, zoom, 1 - std::exp(-16 * delta));
    }

    void begin_frame() {
        drawable_size(runtime_.window(), &width_, &height_);
        width_ = std::max(1, width_);
        height_ = std::max(1, height_);
        runtime_.icons.prepare(catalog_);
        runtime_.new_frame();
        const auto screen = ImGui::GetIO().DisplaySize;
        configure_hud_scale(hud_viewport_scale(screen.x, screen.y, settings_.ui_scale));
        ImGui::NewFrame();
    }

    HudRequest draw(bool scene_only = false) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        camera_.collision_distance = 1000.;
        if (world.possessed() && !camera_.first_person && !scene_only)
            camera_.collision_distance = world.camera_clearance(camera_.target, camera_.view(space, aspect()).position);
        const auto close = world.possessed() && !scene_only ?
            camera_.obstructed_character_view(space, aspect(), false) : std::nullopt;
        const auto spectator = spectator_view(world, overlay_.spectated, camera_, settings_.character_first_person,
                                              aspect(), &motion_, alpha());
        const auto view = spectator ? spectator->camera : close ? *close : character_aim::view(camera_,world,aspect());
        const bool eye = spectator ? spectator->first_person : camera_.first_person || close.has_value();
        const Handle hidden = spectator ? spectator->hidden : eye ? world.possessed() : Handle{};
        // Weather is an observer. Do not draw airborne rain streaks through a
        // lens inside the same native water column used by swimming.
        const auto water=world.water_column(view.position);
        const double eye_height=space.height(view.position);
        renderer_.set_weather(water.present && eye_height<water.surface && eye_height>=water.bed ? Weather::Clear : Weather::Rain);
        renderer_.draw(world, view, width_, height_, settings_.graphics.scene, hidden, &motion_,
                       alpha(), eye && !scene_only, {}, match_->player_team());
        if (scene_only) {
            ImGui::EndFrame();
            return {};
        }
        overlay_.menu = paused() || hud_.map || match_->phase() == Phase::Deployment ||
                        match_->phase() == Phase::Complete;
        draw_world_overlays(overlay_, world, view, runtime_.icons, settings_, runtime_.console.open, &motion_,
                            alpha(), match_->player_team(), &input_, false, spectator ? &*spectator : nullptr, {}, &runtime_);
        HudRequest request;
        const auto graphics = settings_.graphics;
        if (!runtime_.console.open && !runtime_.feedback.open())
            request = draw_hud(hud_, *match_, field_, renderer_, view, overlay_, input_, settings_,
                               runtime_, combat_.error());
        if (graphics != settings_.graphics)
            runtime_.set_presentation(settings_.graphics, user_.empty(), no_vsync_);
        if (settings_.show_fps && !user_.empty())
            draw_fps(runtime_.frame_readout_ms(),0,&runtime_.content_ui());
        chat_.draw_content(runtime_.content_ui(), world, input_, match_->player_team(), !paused() && !hud_.map && focused_);
        const auto command = draw_console(overlay_, world, settings_, runtime_.console, policy_);
        if (command.spectator_started) {
            if (match_->phase() == Phase::Deployment)
                match_->watch();
            resume();
        }
        quit_ |= command.quit;
        request.restart |= command.restart;
        if (!command.destination.empty()) {
            runtime_.travel_request = command.destination;
            request.title = true;
        }
        ImGui::Render();
        runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!user_.empty())
            runtime_.draw_feedback(title, settings_.ui_scale, [&] {
                auto data = feedback_battle(world, view, renderer_.stats(), audio_.stats(), overlay_.selected);
                data["tideglass"] = {{"scores", match_->rules().scores()}, {"team", match_->player_team()}};
                return data;
            });
        audio_.master = settings_.master;
        audio_.effects = settings_.effects;
        audio_.ambience = settings_.ambience;
        audio_.music = settings_.music;
        audio_.muted = settings_.mute;
        hud_.menu.sounds.play(audio_);
        audio_.pump(world, view, scene_.sources(audio_, world, motion_, view, alpha(), paused()),
                    user_.empty() ? audio_rate / 30 : 0);
        return request;
    }

    void apply(const HudRequest &request) {
        if (request.roster_changed) {
            if (match_->phase() == Phase::Deployment)
                reset();
            else
                match_->world().set_spawn_rosters(settings_.spawn_rosters(catalog_.factions));
        }
        if (request.pauses)
            for (std::size_t i = 0; i < team_count; ++i)
                match_->world().set_team_spawn_paused(int(i), (*request.pauses)[i]);
        if (request.combat_changed && !user_.empty())
            combat_.configure(match_->world(), assets_, user_, settings_, adaptive_, team_count);
        if (request.join >= 0 && match_->join(request.join, hud_.role))
            resume();
        if (request.watch)
            watch();
        if (request.resume)
            resume();
        if (request.console) {
            runtime_.console.set_open(true);
            clear_input();
        }
        if (request.restart)
            reset();
        if (request.save)
            save();
        title_ |= request.title;
    }

    void save() {
        if (profiling_) return;
        if (user_.empty())
            return;
        runtime_.remember_window_settings(settings_);
        settings_.save(user_ / "settings.json", input_);
    }

    AppRuntime &runtime_;
    const Catalog &catalog_;
    const Battlefield &field_;
    fs::path assets_, user_;
    CombatAiOptions adaptive_;
    bool no_vsync_;
    Renderer renderer_;
    Audio audio_;
    AudioScene scene_;
    CombatSession combat_;
    MotionHistory motion_;
    std::unique_ptr<Match> match_;
    Settings settings_;
    Input input_;
    HudState hud_;
    UiState overlay_;
    CameraRig camera_;
    ConsolePolicy policy_;
    TeamChatOverlay chat_;
    Handle previous_body_{};
    Tick notice_at_ = 0, surf_at_ = 0;
    double accumulator_ = 0.;
    int width_ = 1, height_ = 1;
    unsigned class_taps_ = 0;
    bool focused_ = true, quit_ = false, title_ = false, pad_connected_ = false, controller_aim_ = false;
    bool primary_tap_ = false, secondary_tap_ = false, ability_tap_ = false;
    bool profiling_ = false;
};

} // namespace

void profile_match(const fs::path &assets, const fs::path &user, const fs::path &output, double duration,
                   int width, int height, const CombatAiOptions &adaptive, bool native_cpu_profile, bool cpu_terrain_rebase) {
    if (!std::isfinite(duration) || duration < 2. || duration > 60.)
        throw std::runtime_error("Tideglass profile duration must be between two and sixty seconds");
    const auto catalog = load_catalog(assets, user, assets / "tideglass", scenario_id);
    LandscapeEvaluation evaluation(catalog.landscape_content);
    const Battlefield field(catalog);
    AppRuntime runtime;
    runtime.initialize({.width = width, .height = height, .hidden = true, .silent_audio = true}, assets);
    Client client(runtime, catalog, field, assets, user, true, adaptive, cpu_terrain_rebase);
    client.run(duration, output, native_cpu_profile);
}

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &user, const fs::path &output,
                     const std::string &scenario, bool no_vsync, const CombatAiOptions &adaptive, bool diagnostic, const std::string &rules_id) {
    auto catalog = load_catalog(assets, user, assets / "tideglass", scenario);
    select_match_rules(catalog, rules_id, "tideglass:reach");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    Client client(runtime, catalog, field, assets, diagnostic ? fs::path{} : user, no_vsync, adaptive);
    if (!diagnostic)
        return client.run();
    client.capture(output);
    return false;
}

} // namespace curved::tideglass
