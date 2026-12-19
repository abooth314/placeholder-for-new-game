#include "modes/saltwake/client.hpp"
#include "view/character_aim.hpp"
#include "content/matches_content.hpp"
#include "app/combat_session.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "audio/scene.hpp"
#include "audio/synth.hpp"
#include "modes/saltwake/hud.hpp"
#include "modes/saltwake/map_atlas.hpp"
#include "modes/saltwake/scenery-survey.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/picking.hpp"
#include <backends/imgui_impl_opengl3.h>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <numbers>
#include <set>
#include <stdexcept>

namespace curved::saltwake {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr double pi = std::numbers::pi;

Camera look_at(const h3::Space &space, h3::Vec eye, h3::Vec aim, double aspect, double fov) {
    const auto frame = space.frame(eye);
    const auto forward = space.unit(space.log(eye, aim));
    const auto north = space.dot(forward, frame.north), east = space.dot(forward, frame.east);
    const auto right = std::hypot(east, north) < 1e-6 ? frame.east : space.unit(frame.east * north - frame.north * east);
    const auto up = space.unit(frame.up - forward * space.dot(forward, frame.up));
    return {eye, right, up, forward, fov, aspect, space, {}, false, 780.*world_scale};
}

class Client {
  public:
    Client(AppRuntime &runtime, const Catalog &catalog, const Battlefield &field, const fs::path &assets,
           const fs::path &user, bool no_vsync, const CombatAiOptions &adaptive, bool diagnostic)
        : runtime_(runtime), catalog_(catalog), field_(field), assets_(assets), user_(user),
          no_vsync_(no_vsync), diagnostic_(diagnostic), adaptive_(adaptive), renderer_(catalog, field.terrain, false, field.props),
          map_atlas_(field.terrain), audio_(catalog, assets, runtime.battle_audio_bank()) {
        if (!diagnostic_)
            settings_.load(user_ / "settings.json", saved_input_);
        input_ = saved_input_;
        setup_activate();
        if (!diagnostic_ && adaptive_.mode)
            settings_.combat_ai_mode = *adaptive_.mode;
        focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
        camera_.map_radius = field_.terrain.playable_radius();
        camera_.far_distance = 1100.;
        runtime_.set_presentation(settings_.graphics, diagnostic_, no_vsync_);
        console_.fixed_roster = true;
        console_.destinations = runtime_.destinations;
        console_.possess = [this](Handle body) {
            if (!match_->possess(body))
                return false;
            resume();
            return true;
        };
        console_.release = [this] { watch(); };
        console_.can_spectate = [this] { return match_->player_team() < 0 && match_->phase() != Phase::Complete; };
        reset();
    }

    bool run(const fs::path &output) {
        auto previous = Clock::now();
        while (!quit_ && !title_) {
            const auto current = Clock::now();
            const double delta = std::chrono::duration<double>(current - previous).count();
            previous = current;
            if (poll()) {
                clear_input();
                quit_ = !runtime_.fast_forward(input_, audio_, match_->world(), combat_, [&] {
                    if (match_->phase() == Phase::Complete)
                        return false;
                    match_->step();
                    return true;
                });
                previous = Clock::now();
                accumulator_ = 0.;
                motion_.clear();
                scene_.reset(match_->world());
                focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
            }
            if (quit_)
                break;
            runtime_.observe_frame(delta * 1000., match_->now(), match_->world().stats().last_tick_ms);
            runtime_.team_chat.advance(match_->world());
            begin_frame();
            advance(std::min(.10, delta));
            apply(draw());
            runtime_.swap();
        }
        write_report(output, Json::array());
        combat_.finish();
        runtime_.team_chat.finish();
        save();
        return title_;
    }

    bool capture(const fs::path &output);

  private:
    void setup_activate() {
        if (input_.binding(Action::Activate) != SDL_SCANCODE_UNKNOWN)
            return;
        for (const auto key : {SDL_SCANCODE_B, SDL_SCANCODE_J, SDL_SCANCODE_L})
            if (!input_.uses_key(key) && input_.set_binding(Action::Activate, key))
                break;
    }

    void overview() {
        camera_.focus(field_.surface(Site{0, 0}), 265.*world_scale);
        camera_.yaw = pi + .19;
        camera_.pitch = .71;
    }

    void configure_bots() {
        if (!diagnostic_) {
            runtime_.combat_models.use_profile(assets_, user_);
            combat_.configure(match_->world(), assets_, user_, settings_, adaptive_, teams);
        }
        hud_.bot_error = combat_.error();
    }

    void reset(Rules rules = {}) {
        combat_.finish();
        runtime_.team_chat.finish();
        match_ = std::make_unique<Match>(catalog_, field_, rules, settings_.spawn_rosters(catalog_.factions));
        if (!diagnostic_)
            runtime_.team_chat.attach(match_->world(), user_);
        scene_.reset(match_->world());
        audio_.clear_world();
        motion_.clear();
        hud_ = {};
        shell_ = {};
        last_body_ = {};
        accumulator_ = 0.;
        chat_.close();
        overview();
        configure_bots();
        clear_input();
    }

    double aspect() const { return static_cast<double>(width_) / height_; }
    bool paused() const { return hud_.menu || runtime_.console.open || runtime_.feedback.open(); }
    bool captured() const {
        return camera_.death_hold || paused() || hud_.map || input_.binding() || chat_.open() || !focused_ ||
               match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete;
    }
    double alpha() const { return paused() ? 1. : std::clamp(accumulator_ / limits::step, 0., 1.); }

    void clear_input() {
        input_.clear();
        primary_tap_ = secondary_tap_ = ability_tap_ = controller_aim_ = false;
        class_taps_ = 0;
        match_->world().player_intent({.target = {}, .cancelled = true});
    }

    void save() {
        if (!diagnostic_) {
            runtime_.remember_window_settings(settings_);
            settings_.save(user_ / "settings.json", saved_input_);
        }
    }

    void begin_frame() {
        drawable_size(runtime_.window(), &width_, &height_);
        width_ = std::max(1, width_);
        height_ = std::max(1, height_);
        runtime_.icons.prepare(catalog_);
        runtime_.new_frame();
        const auto size = ImGui::GetIO().DisplaySize;
        configure_hud_scale(hud_viewport_scale(size.x, size.y, settings_.ui_scale));
        ImGui::NewFrame();
    }

    void toggle_map() {
        hud_.map = !hud_.map;
        clear_input();
    }

    void menu() {
        if (hud_.map) {
            toggle_map();
        } else if (!hud_.navigation.back() || !hud_.menu) {
            hud_.menu = !hud_.menu;
            hud_.navigation.show(GameMenuPage::Root);
            clear_input();
        }
    }

    void resume() {
        hud_.menu = false;
        hud_.navigation.show(GameMenuPage::Root);
        sync_camera();
        clear_input();
    }

    void watch() {
        match_->watch();
        shell_.spectated = {};
        last_body_ = {};
        overview();
        resume();
    }

    bool poll() {
        input_.begin_frame();
        auto &world = match_->world();
        const auto window = runtime_.window();
        SDL_Event event;
        double dx = 0., dy = 0., wheel = 0.;
        while (runtime_.poll(event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                quit_ = true;
                return false;
            }
            if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                focused_ = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
                if (!focused_)
                    clear_input();
            }
            if (input_.fast_forward_requested(event) && match_->phase() != Phase::Deployment && match_->phase() != Phase::Complete)
                return true;
            const auto route = runtime_.route_event(event, input_);
            if (route != AppRuntime::EventRoute::Scene) {
                if (route != AppRuntime::EventRoute::Consumed) {
                    chat_.close();
                    clear_input();
                }
                continue;
            }
            const auto &io = ImGui::GetIO();
            if (chat_.shortcut(event, input_, !captured() && world.possessed() && !io.WantTextInput)) {
                clear_input();
                continue;
            }
            if (input_.binding()) {
                const auto result = input_.rebind_event(event, saved_input_);
                if (result != RebindResult::Waiting) {
                    if (result == RebindResult::Changed || result == RebindResult::Unchanged) {
                        input_ = saved_input_;
                        setup_activate();
                        save();
                    }
                    continue;
                }
            }
            if (focused_ && !io.WantTextInput && event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                const auto key = event.key.scancode;
                if (key == SDL_SCANCODE_ESCAPE || key == input_.binding(Action::Menu) || key == input_.binding(Action::Pause))
                    menu();
                else if (key == input_.binding(Action::Atlas) || key == input_.binding(Action::Council))
                    toggle_map();
            }
            input_.event(event, captured() || io.WantTextInput);
            if (!io.WantCaptureMouse && event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT &&
                (runtime_.console.open || (!captured() && match_->player_team() < 0))) {
                const auto camera = camera_.view(field_.terrain.space(), aspect());
                shell_.selected = pick_object(world, camera, event.button.x, event.button.y, io.DisplaySize.x, io.DisplaySize.y, {});
                if (runtime_.console.open)
                    runtime_.console.select_target(world, shell_.selected);
            }
            if (captured() || input_.down(Action::HudCursor) || (io.WantCaptureMouse && !window_relative_mouse(window)))
                continue;
            if (event.type == SDL_EVENT_MOUSE_MOTION && (world.possessed() || event.motion.state & SDL_BUTTON_RMASK)) {
                dx += event.motion.xrel;
                dy += event.motion.yrel;
            } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                wheel += event.wheel.y;
            } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                primary_tap_ |= event.button.button == SDL_BUTTON_LEFT;
                secondary_tap_ |= event.button.button == SDL_BUTTON_RIGHT;
            }
        }
        if (!captured() && !shell_.spectated) {
            camera_.orbit(dx, dy, false, settings_.mouse_aim_sensitivity);
            camera_.zoom(wheel * .104, 4.1);
            if (dx || dy)
                controller_aim_ = false;
        }
        return false;
    }

    void sync_camera() {
        auto &world = match_->world();
        if (hold_death_camera(camera_, world, last_body_, alpha())) return;
        shell_.sync_spectator(world);
        const auto &space = field_.terrain.space();
        if (const auto *actor = world.inspect(world.possessed())) {
            if (last_body_ != actor->handle) {
                last_body_ = actor->handle;
                camera_.focus(actor->position, 6.3);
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
            camera_.track(space, activity_camera_target(space, *actor, feet, eye - sneak_crouch * art.crouch,
                world.time() - (1. - alpha()) * limits::step, camera_.first_person), true);
        } else if (last_body_) {
            camera_.focus(match_->waiting_at().value_or(camera_.target), 21.);
            last_body_ = {};
        } else if (const auto waiting = match_->waiting_at()) {
            camera_.track(space, *waiting);
        }
    }

    void emit(std::size_t first = 0) {
        const auto pending = std::span(match_->events()).subspan(first);
        for (const auto &event : pending) {
            const bool alternate = event.cue == Cue::Result
                ? match_->player_team() >= 0 && event.team != match_->player_team()
                : event.team == 1;
            if (event.cue == Cue::Result && event.team < 0)
                audio_.emit_bound("saltwake:draw");
            else
                audio_.emit_mode("saltwake", static_cast<std::size_t>(event.cue), {}, alternate,
                                 match_->player_team() == event.team);
            if (auto notice = describe_event(*match_, event); !notice.empty()) {
                hud_.notice = std::move(notice);
                hud_.notice_until = match_->now() + ticks(4.5);
            }
        }
    }

    void step() {
        auto &world = match_->world();
        motion_.begin_step(world);
        match_->step();
        motion_.end_step(world);
        combat_.checkpoint(world);
        scene_.step(audio_, world, motion_, spectator_listener(world, shell_.spectated, camera_.view(field_.terrain.space(), aspect())));
        audio_.events(world.events());
        audio_.sounds(world.sounds());
        world.clear_sounds();
        emit();
    }

    void advance(double delta) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        const auto pad = runtime_.gamepad.sample(captured(), bool(world.possessed()), camera_.free);
        shell_.controller = runtime_.gamepad.name();
        if (pad_connected_ && !pad.connected)
            clear_input();
        pad_connected_ = pad.connected;
        if (focused_ && pad.hit(Action::Menu) && !input_.binding() && !runtime_.feedback.open())
            menu();
        if (focused_ && pad.hit(Action::Atlas) && !input_.binding())
            toggle_map();
        const bool active = !captured() && !ImGui::GetIO().WantTextInput;
        const bool cursor = active && input_.down(Action::HudCursor);
        const bool relative = active && world.possessed() && !cursor;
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
        if (active && !shell_.spectated) {
            camera_.orbit(pad.look_x * delta * 230., pad.look_y * delta * 190., false, settings_.controller_aim_sensitivity);
            camera_.zoom(pad.zoom * delta, 4.1);
        }
        if (hit(Action::Possess)) {
            if (match_->player_team() >= 0)
                watch();
            else if (match_->possess(shell_.selected))
                resume();
            return;
        }
        if (hit(Action::FirstPerson) && (world.possessed() || shell_.spectated)) {
            if (shell_.spectated)
                settings_.character_first_person = !settings_.character_first_person;
            else if (camera_.toggle_first_person())
                settings_.character_first_person = camera_.first_person;
            save();
        }
        if (const auto body = world.possessed()) {
            if (hit(Action::Jump))
                world.jump(body);
            if (hit(Action::Mount))
                world.queue_player_mount(body);
            if (hit(Action::Activate)) {
                const auto previous = match_->events().size();
                if (match_->interact(body))
                    emit(previous);
                else
                    world.interact_amenity(body);
            }
            ability_tap_ |= hit(Action::Ability);
            secondary_tap_ |= hit(Action::Secondary);
            if (active)
                class_taps_ |= class_ability_taps(input_, pad);
        } else if (match_->player_team() < 0 && active) {
            if (hit(Action::Freecam) || hit(Action::Overview))
                shell_.spectated = {};
            if (hit(Action::Freecam))
                camera_.toggle_free(space, aspect());
            if (hit(Action::Overview))
                overview();
            if (camera_.free)
                fly_camera(camera_, space, input_, pad, 58 * delta);
            else if (!shell_.spectated && (x || z))
                camera_.move(space, x * 67 * delta, 0, z * 67 * delta);
        }
        const auto buttons = active && !cursor && (relative || !ImGui::GetIO().WantCaptureMouse) ? window_mouse(nullptr, nullptr) : 0;
        const bool primary = (buttons & SDL_BUTTON_LMASK) != 0;
        const bool secondary = down(Action::Secondary) || (buttons & SDL_BUTTON_RMASK) != 0;
        if (!active || !pad.connected || primary || input_.down(Action::Ability) || input_.down(Action::Secondary))
            controller_aim_ = false;
        else if (pad.aiming())
            controller_aim_ = true;
        accumulator_ = std::min(.4, accumulator_ + delta);
        const FrameStepBudget frame_budget;
        for (unsigned i = 0; accumulator_ + 1e-12 >= limits::step && i < limits::max_catchup && match_->phase() != Phase::Complete; ++i) {
            if (frame_budget.should_yield(i))
                break;
            if (const auto *actor = world.inspect(world.possessed()); actor && active) {
                const double yaw = camera_.yaw_at(space, actor->position);
                world.player_intent({.east = CameraRig::movement_east(yaw, x, z),
                    .north = CameraRig::movement_north(yaw, x, z), .primary = primary || primary_tap_,
                    .ability = down(Action::Ability) || ability_tap_, .target = {}, .facing_yaw = yaw + pi,
                    .facing = true, .facing_pitch = camera_.aim_elevation(false), .sprint = down(Action::Sprint),
                    .secondary = secondary || secondary_tap_, .controller_aim = controller_aim_, .extra_ability_taps = class_taps_,
                    .blade_parallax = character_aim::parallax(camera_,world)});
            }
            step();
            primary_tap_ = secondary_tap_ = ability_tap_ = false;
            class_taps_ = 0;
            accumulator_ -= limits::step;
        }
        sync_camera();
        const auto *actor = world.inspect(world.possessed());
        const double zoom = actor && actor->weapon.phase == WeaponPhase::Draw && secondary ? 1. : 0.;
        camera_.aim_zoom = std::lerp(camera_.aim_zoom, zoom, 1. - std::exp(-16. * delta));
    }

    HudRequest draw(const Camera *shot = nullptr, bool scene_only = false) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        camera_.collision_distance = 1000.;
        if (world.possessed() && !camera_.first_person && !shot)
            camera_.collision_distance = world.camera_clearance(camera_.target, camera_.view(space, aspect()).position);
        const auto obstruction = world.possessed() && !shot ? camera_.obstructed_character_view(space, aspect(), false) : std::nullopt;
        shell_.sync_spectator(world);
        const auto spectator = spectator_view(world, shell_.spectated, camera_, settings_.character_first_person, aspect(), &motion_, alpha());
        const auto view = shot ? *shot : spectator ? spectator->camera : obstruction ? *obstruction : character_aim::view(camera_,world,aspect());
        const bool eye = !shot && (spectator ? spectator->first_person : camera_.first_person || obstruction.has_value());
        const auto hidden = spectator ? spectator->hidden : eye ? world.possessed() : Handle{};
        renderer_.draw(world, view, width_, height_, settings_.graphics.scene, hidden, &motion_, alpha(), eye, {},
                       match_->player_team(), diagnostic_visuals_);
        if (scene_only) {
            ImGui::EndFrame();
            return {};
        }
        shell_.menu = paused() || hud_.map || match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete;
        shell_.fallen = match_->player_team() >= 0 && !world.possessed();
        draw_world_overlays(shell_, world, view, runtime_.icons, settings_, runtime_.console.open, &motion_, alpha(),
                            match_->player_team(), &input_, false, spectator ? &*spectator : nullptr, {}, &runtime_);
        HudRequest request;
        const auto graphics = settings_.graphics;
        if (!runtime_.console.open)
            request = draw_hud(hud_, *match_, field_, map_atlas_.texture(), view, shell_, settings_, input_, runtime_);
        if (settings_.graphics != graphics)
            runtime_.set_presentation(settings_.graphics, diagnostic_, no_vsync_);
        if (settings_.show_fps && !diagnostic_)
            draw_fps(runtime_.frame_readout_ms(),0,&runtime_.content_ui());
        chat_.draw_content(runtime_.content_ui(), world, input_, match_->player_team(), !paused() && !hud_.map && focused_);
        const auto command = draw_console(shell_, world, settings_, runtime_.console, console_);
        if (command.spectator_started) {
            if (match_->phase() == Phase::Deployment)
                match_->watch();
            resume();
        }
        quit_ |= command.quit;
        request.restart |= command.restart;
        if (!command.destination.empty()) {
            runtime_.travel_request = command.destination;
            request.exit = true;
        }
        ImGui::Render();
        runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        runtime_.draw_feedback("SALTWAKE STRAIT", settings_.ui_scale, [&] {
            auto data = feedback_battle(world, view, renderer_.stats(), audio_.stats(), shell_.selected);
            data["settings"] = feedback_settings(settings_, input_);
            data["saltwake"] = {{"scores", match_->scores()}, {"phase", static_cast<int>(match_->phase())}};
            return data;
        });
        audio_.master = settings_.master;
        audio_.effects = settings_.effects;
        audio_.ambience = settings_.ambience;
        audio_.music = settings_.music;
        audio_.muted = settings_.mute;
        hud_.navigation.sounds.play(audio_);
        audio_.pump(world, view, scene_.sources(audio_, world, motion_, view, alpha(), paused()));
        return request;
    }

    void apply(const HudRequest &request) {
        if (request.roster_settings) {
            if (match_->phase() == Phase::Deployment)
                reset();
            else
                match_->world().set_spawn_rosters(settings_.spawn_rosters(catalog_.factions));
        }
        if (request.spawn_pauses)
            for (unsigned team = 0; team < teams; ++team)
                match_->world().set_team_spawn_paused(team, (*request.spawn_pauses)[team]);
        if (request.combat_settings)
            configure_bots();
        if (request.save)
            save();
        if (request.restart)
            reset();
        if (request.join >= 0 && match_->join(request.join, hud_.role))
            resume();
        if (request.watch)
            watch();
        if (request.resume)
            resume();
        if (request.map)
            toggle_map();
        if (request.exit)
            title_ = true;
    }

    void write_report(const fs::path &output, const Json &shots) const {
        fs::create_directories(output);
        const auto &s = match_->stats();
        std::ofstream receipt(output / "match.json");
        receipt << Json{{"mode", session_id}, {"curvature_m", field_.terrain.space().radius()},
            {"tick", match_->now()}, {"scores", match_->scores()}, {"winner", match_->winner()}, {"left_for_title", title_},
            {"captures", s.captures}, {"pickups", s.pickups},
            {"respawns", s.respawns}, {"departures", s.departed}, {"route_failures", match_->world().stats().path_failures},
            {"prop_count", field_.props.size()}, {"terrain_top_triangles", field_.terrain.triangles().size()},
            {"gpu", renderer_.stats().gpu}, {"audio_driver", audio_.stats().driver}, {"mixed_cues", audio_.stats().played},
            {"frames", shots}}.dump(2) << '\n';
        if (!receipt)
            throw std::runtime_error("Could not save Saltwake Strait match diagnostics");
    }

    AppRuntime &runtime_;
    const Catalog &catalog_;
    const Battlefield &field_;
    const fs::path &assets_, &user_;
    const bool no_vsync_, diagnostic_;
    const CombatAiOptions adaptive_;
    Renderer renderer_;
    MapAtlas map_atlas_;
    Audio audio_;
    CombatSession combat_;
    std::unique_ptr<Match> match_;
    AudioScene scene_;
    MotionHistory motion_;
    std::vector<SceneVisual> diagnostic_visuals_;
    CameraRig camera_;
    ConsolePolicy console_;
    Settings settings_;
    Input input_, saved_input_;
    UiState shell_;
    HudState hud_;
    TeamChatOverlay chat_;
    Handle last_body_{};
    double accumulator_ = 0.;
    int width_ = 1280, height_ = 800;
    bool focused_ = false, quit_ = false, title_ = false, pad_connected_ = false;
    bool primary_tap_ = false, secondary_tap_ = false, ability_tap_ = false, controller_aim_ = false;
    unsigned class_taps_ = 0;
};

bool Client::capture(const fs::path &output) {
    fs::create_directories(output);drawable_size(runtime_.window(),&width_,&height_);
    audio_.capture(true);
    const auto &space=field_.terrain.space();Json shots=Json::array();
    const char *requested=std::getenv("CURVED_ISLE_CAPTURE_FILTER");
    const std::string filter=requested?requested:"";
    const auto wanted=[&](std::string_view name) {
        if(filter.empty())return true;
        std::string_view remaining(filter);
        while(!remaining.empty()) {
            const auto end=remaining.find(',');const auto token=remaining.substr(0,end);
            if(!token.empty()&&name.find(token)!=std::string_view::npos)return true;
            if(end==std::string_view::npos)break;remaining.remove_prefix(end+1);
        }
        return false;
    };
    const auto shot=[&](std::string_view name,const Camera *camera=nullptr,bool scene_only=false) {
        const bool save=wanted(name);
        for(int pass=0;pass<(scene_only?1:2);++pass) {
            begin_frame();draw(camera,scene_only);
            if(save&&(scene_only||pass==1))Renderer::screenshot(output/(std::string(name)+".bmp"),width_,height_);runtime_.swap();
        }
        if(save)shots.push_back({{"name",name},{"tick",match_->now()},{"phase",int(match_->phase())},{"scores",match_->scores()}});
    };
    const auto at=[&](double e,double n,double h){return field_.authored_point(e,n,h);};
    const auto view=[&](std::string_view name,h3::Vec eye,h3::Vec aim,double fov=.95,bool below_grade=false) {
        if(!wanted(name))return;
        if(!below_grade)eye=space.lift(space.ground(eye),std::max(space.height(eye),field_.terrain.height(eye)+2.));
        const auto camera=look_at(space,eye,aim,aspect(),fov);shot(name,&camera,true);
        if(name=="04-north-up-overview") {
            Json labels=Json::array();
            const auto label=[&](std::string_view text,h3::Vec point,std::array<int,3> color) {
                const auto q=CameraRig::project(point,camera,width_,height_);
                labels.push_back({{"label",text},{"pixel",{q.x,q.y}},{"visible",q.visible},{"color",color},{"native_fermi",space.fermi(point)}});
            };
            label("Alliance Keep - SOUTH",field_.keeps[0].headquarters,{105,165,255});
            label("Horde Keep - NORTH",field_.keeps[1].headquarters,{255,105,95});
            for(unsigned i=0;i<field_nodes;++i)label(node_plan[i].name,field_.nodes[i].flag,{255,227,153});
            for(unsigned t=0;t<teams;++t)label(t?"Horde graveyard":"Alliance graveyard",field_.keeps[t].grave,t?std::array{255,130,110}:std::array{120,180,255});
            std::ofstream(output/"overview-labels.json")<<Json{{"width",width_},{"height",height_},{"projection","Actual native CameraRig projection, same camera and frame as 04-north-up-overview"},{"labels",labels}}.dump(2)<<'\n';
        }
    };
    const auto button=[&](unsigned id) {
        if(!id)throw std::runtime_error("Isle diagnostic menu button missing");
        ImGui::ActivateItemByID(id);begin_frame();apply(draw());runtime_.swap();
    };
    shot("01-default-deployment");
    Rules fixture;fixture.preparation=30;fixture.opening=30;fixture.capture=60;fixture.assembly=3;fixture.population_cap=12;
    reset(fixture);match_->world().ai=false;hud_.navigation.show(GameMenuPage::Character);runtime_.content_ui().enqueue({{"type","intent"},{"intent","deployment"}});shot("02-character-and-team");
    runtime_.content_ui().enqueue({{"action","deployment-team"},{"value",match_->world().catalog().factions[0].id}});
    begin_frame();apply(draw());runtime_.swap();while(match_->phase()==Phase::Preparation)step();
    match_->world().combat=false;hud_.map=true;shot("03-north-up-battle-map");hud_.map=false;
    if(wanted("normal-camera-north")||wanted("normal-first-person")) {
        const auto saved=camera_;
        camera_.yaw=pi;camera_.pitch=.55;camera_.distance=18.;sync_camera();
        const auto normal=camera_.view(space,aspect());
        const auto east=CameraRig::project(space.offset(camera_.target,4.,0.,8.),normal,width_,height_);
        const auto west=CameraRig::project(space.offset(camera_.target,-4.,0.,8.),normal,width_,height_);
        std::ofstream(output/"normal-camera-directions.json")<<Json{
            {"view","normal orbit, facing north"},{"east_pixel_x",east.x},{"west_pixel_x",west.x},
            {"east_visible",east.visible},{"west_visible",west.visible},
            {"east_appears_right",east.visible&&west.visible&&east.x>west.x}}.dump(2)<<'\n';
        if(wanted("normal-camera-north"))shot("normal-camera-north");
        if(wanted("normal-first-person")) {
            camera_.first_person=true;camera_.pitch=0.;sync_camera();shot("normal-first-person");
        }
        camera_=saved;sync_camera();
    }
    view("04-north-up-overview",at(0,-1,355),at(0,0,2),1.12);
    view("05-southern-island",at(-80,-235,75),at(0,-20,10),1.1);
    for(unsigned t=0;t<teams;++t) {
        const auto &k=field_.keeps[t];auto point=[&](double x,double y,double z){return field_.authored_local(k.anchor,k.yaw,x,y,z);};
        const std::string prefix=t?"horde":"alliance";
        view(prefix+"-front",point(-41,32,68),point(0,8,-10),1.02);
        const auto &gate=k.gates[0];
        const auto gate_view=[&](double x,double y,double z){return field_.authored_local(gate.point,gate.yaw,x,y,z);};
        view(prefix+"-gate-intact",gate_view(0,7.0,21.0),gate_view(0,6.7,0),1.0,true);
        view(prefix+"-gate-intact-rear",gate_view(0,7.0,-21.0),gate_view(0,6.7,0),1.0,true);
        view(prefix+"-courtyard-paving",point(-4,7,-3),point(0,.1,6),1.05,true);
        view(prefix+"-back-corner",point(44,27,-55),point(0,9,-14),1.04);
        const auto hq=[&](double x,double y,double z){return field_.authored_local(k.headquarters,k.hq_yaw,x,y,z);};
        view(prefix+"-commander-room",t?hq(-3.4,6.65,1.5):hq(.1,4.35,-3.4),
            t?hq(0,6.9,4.7):hq(0,3.9,-8.0),1.13,true);
        view(prefix+"-lower-left-room",field_.authored_local(k.lower_left,k.hq_yaw,0,1.65,1.0),
            field_.authored_local(k.lower_left,k.hq_yaw,.2,1.0,-1.3),1.12,true);
        view(prefix+"-lower-right-room",field_.authored_local(k.lower_right,k.hq_yaw,0,1.65,1.0),
            field_.authored_local(k.lower_right,k.hq_yaw,.2,1.0,-1.3),1.12,true);
        view(prefix+"-side-stairs",t?hq(-1.58,2.20,1.80):hq(4.93,1.95,3.80),
            t?hq(-1.58,3.0,-4.30):hq(4.93,3.10,7.80),1.08,true);
        view(prefix+"-stair-upper",t?hq(-.13,6.35,.6):hq(6.50,6.85,2.8),
            t?hq(-.13,3.6,-3.9):hq(5.8,3.2,8.05),1.08,true);
        if(t)view("horde-lower-hall-stair-approaches",hq(0,2.25,5.1),hq(0,2.1,-3.7),1.08,true);
        if(!t)view("alliance-inner-courtyard",hq(0,2.3,3.0),hq(0,3.0,-2.3),1.13);
    }
    for(unsigned i=0;i<field_.landmarks.size();++i) {
        const auto p=field_.landmarks[i];view(std::string("landmark-")+std::to_string(i),field_.authored_local(p,0,-30,29,35),field_.authored_local(p,0,0,4,0),1.04);
        view(std::string("rear-")+std::to_string(i),field_.authored_local(p,0,29,34,-31),field_.authored_local(p,0,0,4,0),1.02);
    }
    view("docks-hold",field_.authored_local(field_.landmarks[1],docks_heading,.1,3.80,-1.1),field_.authored_local(field_.landmarks[1],docks_heading,0,3.1,-5.8),1.1,true);
    view("docks-aft-cabin",field_.authored_local(field_.landmarks[1],docks_heading,.65,3.40,-8.35),field_.authored_local(field_.landmarks[1],docks_heading,.1,2.65,-9.65),1.22,true);
    view("docks-aft-cabin-door",field_.authored_local(field_.landmarks[1],docks_heading,0,3.45,-10.0),field_.authored_local(field_.landmarks[1],docks_heading,.63,3.1,-8.18),1.13,true);
    view("docks-furnished-hold",field_.authored_local(field_.landmarks[1],docks_heading,0,3.80,-1.9),field_.authored_local(field_.landmarks[1],docks_heading,.2,2.9,-5.9),1.15,true);
    view("docks-interior-stair",field_.authored_local(field_.landmarks[1],docks_heading,2.3,3.90,-1.2),field_.authored_local(field_.landmarks[1],docks_heading,2.3,4.0,-7.7),1.08,true);
    const auto dock_site=source_site(795.48503,-225.43099);
    const auto dock_root=field_.authored_point(dock_site[0],dock_site[1],-4.86606*.22);
    const auto dock=[&](double x,double y,double z){return field_.authored_local(dock_root,0.,x,y,z);};
    view("docks-major-overview",dock(-34,42,-32),dock(10,3.84,-2),1.08,true);
    view("docks-major-spine",dock(21.4,6.0,-24),dock(21.4,4.1,13),1.05,true);
    view("docks-major-lower-pier",dock(-20,5.2,-7.8),dock(4,4.1,-7.8),1.05,true);
    view("docks-major-ship-gangway",field_.authored_local(field_.landmarks[1],docks_heading,8,6.2,3),
        field_.authored_local(field_.landmarks[1],docks_heading,2,5,3),1.05,true);
    view("hangar-under-the-arches",field_.terrain.space().lift(space.ground(field_.authored_local(field_.landmarks[2],hangar_heading,0,0,8.)),
        field_.terrain.height(field_.authored_local(field_.landmarks[2],hangar_heading,0,0,8.))+2.0),
        field_.authored_local(field_.landmarks[2],hangar_heading,0,3.5,-8.),1.13);
    view("workshop-interior",field_.authored_local(field_.landmarks[0],workshop_heading,-2.3,2.45,1.5),
        field_.authored_local(field_.landmarks[0],workshop_heading,2.5,2.0,-1.8),1.13,true);
    view("refinery-control-hut",field_.authored_local(field_.landmarks[3],refinery_heading,4.2,3.55,1.3),
        field_.authored_local(field_.landmarks[3],refinery_heading,4.2,3.0,4.6),1.13,true);
    view("refinery-layered-decks",field_.authored_local(field_.landmarks[3],refinery_heading,2,17,-14),
        field_.authored_local(field_.landmarks[3],refinery_heading,0,-.3,0),1.10,true);
    view("refinery-hut-entry",field_.authored_local(field_.landmarks[3],refinery_heading,-.4,3.15,3.6),
        field_.authored_local(field_.landmarks[3],refinery_heading,4.25,3.2,3.6),1.05,true);
    const auto quarry=[&](double x,double y,double z){return field_.authored_local(field_.landmarks[4],2.28638,x,y,z);};
    view("quarry-banner-deck",quarry(-1.8,.15,-10.1),quarry(-1.6,.25,-2.0),1.10,true);
    view("quarry-basin",quarry(-20,17,-20),quarry(0,-1,0),1.04,true);
    view("quarry-major-port-pier",quarry(-13,3.5,5.5),quarry(-4.8,-1.5,3),1.05,true);
    view("quarry-major-starboard-pier",quarry(8,3.5,5.5),quarry(-1.7,-1.0,2),1.05,true);
    const auto bridge=space.interpolate(field_.bridge_west,field_.bridge_east,.5);
    view("goblin-bridge",field_.authored_local(bridge,0,-18,13,-17),bridge,1.05);
    for(unsigned t=0;t<teams;++t) {
        const auto ship=field_.ship_pose(t,match_->ship_time());const auto q=[&](double x,double y,double z){return field_.authored_local(ship.point,ship.yaw,x,y,z);};
        const std::string name=t?"horde-gunship":"alliance-gunship";
        view(name+"-exterior",q(-47,30,42),q(0,t?14.:3.,0),1.13);
        view(name+"-aft",q(36,23,-45),q(0,t?13.:3.,-1.),1.13);
        view(name+"-working-deck",q(0,ship_deck(t)+1.75,13.),q(0,ship_deck(t)+2.,-10.),1.13);
        if(!t)view("alliance-gunship-cockpit",q(0,5.85,-5.3),q(0,5.75,-10.3),1.12,true);
        else view("horde-gunship-crew-room",q(0,horde_crew_floor+1.6,-9.0),q(0,horde_crew_floor+.8,-13.3),1.12,true);
        view(name+"-plan",q(0,t?70.:53.,.2),q(0,t?12.:2.,0),1.02,true);
    }
    // Observer-only recipe review. The same immutable recipes are used by
    // native vehicle actors; these temporary visuals add no game outcomes.
    const auto review_point=field_.terrain.surface(space.offset(field_.nodes[Workshop].flag,-4.,0,-6.));
    if(wanted("normal-transparent")) {
        diagnostic_visuals_={{"saltwake:muster_shutter",review_point,0,{.18f,.46f,.94f}}};
        for(unsigned side=0;side<2;++side) {
            CameraRig rig;rig.target=field_.local(review_point,0,0,2.2,0);
            rig.yaw=side?pi:0.;rig.pitch=.20;rig.distance=7.;
            const auto normal=rig.view(space,aspect());
            const auto reference=look_at(space,normal.position,rig.target,aspect(),normal.fov);
            const auto name=std::string("normal-transparent-")+std::to_string(side);
            shot(name,&normal,true);shot(name+"-reference",&reference,true);
        }
        diagnostic_visuals_.clear();
    }
    for(unsigned i=0;i<RigCount;++i) {
        const std::string id="saltwake:"+std::string(arsenal[i].asset);
        diagnostic_visuals_={{id,review_point,0,{.18f,.46f,.94f}}};
        view(std::string("equipment-")+arsenal[i].asset,field_.local(review_point,0,-3.4,4.8,4.5),field_.local(review_point,0,0,.7,0),.90);
        view(std::string("equipment-rear-")+arsenal[i].asset,field_.local(review_point,0,3.4,3.8,-4.5),field_.local(review_point,0,0,.7,0),.90);
        diagnostic_visuals_.clear();
    }
    for(const auto recipe:{"powder_charge","heavy_charge","bomb_depot"}) {
        const std::string id="saltwake:"+std::string(recipe);diagnostic_visuals_={{id,review_point,0,{.18f,.46f,.94f}}};
        view(std::string("equipment-")+recipe,field_.local(review_point,0,-2.6,1.9,3.5),field_.local(review_point,0,0,.7,0),.85);
        diagnostic_visuals_.clear();
    }
    for(const auto recipe:{"glaive_projectile","plague_projectile","rocket_projectile","ember_boulder"}) {
        const std::string id="saltwake:"+std::string(recipe);
        const auto center=field_.local(review_point,0,0,2.2,0);
        diagnostic_visuals_={{id,center,0,{.53f,.48f,.38f}}};
        view(std::string("projectile-")+recipe,field_.local(review_point,0,1.2,2.9,2.0),center,.75,true);
        diagnostic_visuals_.clear();
    }
    std::set<std::string_view> coastal_shots;
    for(const auto &p:survey::scenery) {
        const std::string_view family(p.family);
        if(family!="prison_longhouse"&&family!="prison_headquarters"&&family!="prison_drain"&&family!="prison_pit"&&family!="orc_bridge"&&family!="radio")continue;
        if(!coastal_shots.insert(family).second)continue;
        const auto site=source_site(p.north,p.west);const auto origin=at(site[0],site[1],p.up*.22);
        const double yaw=pi-p.yaw*pi/180.;
        const auto q=[&](double x,double y,double z){return field_.authored_local(origin,yaw,x,y,z);};
        view(std::string(family)+"-exterior",q(13,10,15),q(0,1,0),1.06);
        if(family=="prison_longhouse") {
            view("prison-longhouse-interior",q(0,2.0,3.5),q(0,1.8,-3.0),1.13,true);
            view("prison-longhouse-entry",q(-4.3,1.65,2.67),q(-.2,1.5,2.67),1.05,true);
        }
        if(family=="prison_headquarters") {
            view("prison-upper-room",q(-.5,4.50,-2.5),q(-.5,4.0,2.5),1.13,true);
            view("prison-stair-lower",q(-2.58,2.35,1.75),q(-2.58,3.5,-2.3),1.08,true);
            view("prison-stair-upper",q(-1.2,4.55,-2.5),q(-2.58,2.0,.6),1.08,true);
        }
        if(family=="prison_drain")view("prison-drain-interior",q(0,-1.8,2.0),q(0,-2.0,14.5),1.1,true);
    }
    for(const auto &s:std::array{std::array{337.94206,-1138.85872},std::array{307.48112,-1193.53841},std::array{542.54753,-603.62630}}) {
        const auto p=field_.surface(source_site(s[0],s[1]));
        const std::string name="scatter-stone-"+std::to_string(int(s[0]));
        view(name,field_.authored_local(p,0,1.6,1.7,2.1),field_.authored_local(p,0,0,.25,0),.85,true);
    }
    for(unsigned i=0;i<8;++i) {
        const auto p=field_.perimeter[i];const auto base=space.ground(p);const auto outward=space.log(h3::origin(),base);
        const auto eye=space.lift(space.exp(base,space.transport(h3::origin(),base,space.unit(outward))*36.),space.height(p)+22.);
        view(std::string("coast-sector-")+std::to_string(i+1),eye,p,1.10);
    }
    auto &world=match_->world();const auto body=world.possessed();
    const auto flag=field_.nodes[Workshop].flag;
    if(!world.teleport(body,field_.terrain.surface(space.offset(flag,-1.8,0,0)))||!match_->interact(body))throw std::runtime_error("Banner interaction failed");
    sync_camera();shot("06-opening-banner");for(unsigned i=0;i<100;++i)step();shot("07-workshop-captured");
    if(wanted("scale-workshop")) {
        const auto root=field_.landmarks[0];
        const auto q=[&](double x,double y,double z){return field_.authored_local(root,workshop_heading,x,y,z);};
        const auto engine=match_->vehicles()[4].body;
        if(!engine)throw std::runtime_error("Scale review did not produce its Siege Engine");
        const auto assembled=world.inspect(engine)->position;
        const auto person=field_.local(assembled,workshop_heading,6.,0,3.0);
        if(const auto floor=world.walking_surface(person,person,.43))world.teleport(body,*floor);
        view("scale-workshop-exterior",q(-24,16,17),q(0,5,0),1.03,true);
        const auto apron=field_.terrain.surface(q(-12,0,1.839));
        view("scale-workshop-ground-approach",field_.local(apron,0,0,1.75,0),field_.local(assembled,0,0,1.5,0),1.05,true);
          view("scale-workshop-assembly-bay",q(3.15,4.05,-2.65),field_.local(assembled,0,0,1.15,0),1.13,true);
        view("scale-workshop-apron",q(-15,5,-2),q(-3,.8,1.6),1.04,true);
        Json frames=Json::array();
        const auto camera=look_at(space,field_.local(apron,0,0,1.75,0),field_.local(assembled,0,0,1.5,0),aspect(),1.05);
        for(unsigned i=0;i<36;++i) {
            const auto started=Clock::now();begin_frame();draw(&camera,true);runtime_.swap();
            if(i>=6) {
                const auto &r=renderer_.stats();
                frames.push_back({{"wall_ms",std::chrono::duration<double,std::milli>(Clock::now()-started).count()},
                    {"submit_ms",r.submit_ms},{"gpu_ms",r.gpu_ms},{"terrain_ms",r.terrain_ms},{"props_ms",r.props_ms},
                    {"actors_ms",r.actors_ms},{"terrain_triangles",r.terrain_triangles_submitted},
                    {"scenery_triangles",r.scenery_triangles_submitted},{"draw_calls",r.draw_calls}});
            }
        }
        std::ofstream(output/"scale-render-profile.json")<<Json{{"gpu",renderer_.stats().gpu},{"width",width_},{"height",height_},
            {"scene","Actual captured Workshop, paused simulation, native renderer and silent audio"},{"frames",frames}}.dump(2)<<'\n';
    }
    const auto ship=field_.ship_pose(0,match_->ship_time());
    const auto deck=field_.authored_local(ship.point,ship.yaw,0,ship_deck(0),-1.8);
    const bool boarded=world.teleport(body,deck);const auto before=world.inspect(body)->position;
    for(unsigned i=0;i<60;++i)step();const auto after=world.inspect(body)->position;
    if(!boarded||space.dist(before,after)<.1)throw std::runtime_error("Moving gunship support failed");
    sync_camera();shot("08-gunship-passenger");
    world.combat=true;
    const auto gate=match_->gates()[1][0].body;
    world.damage_prop(gate,fixture.gate_health,0);step();
    const auto &enemy=field_.keeps[1];view("09-breached-front-gate",field_.authored_local(enemy.anchor,enemy.yaw,-12,12,46),enemy.anchor,1.0);
    const auto &breach=enemy.gates[0];
    view("horde-gate-breached",field_.authored_local(breach.point,breach.yaw,0,7.0,21.),
        field_.authored_local(breach.point,breach.yaw,0,6.7,0),1.0,true);
    view("horde-gate-breached-rear",field_.authored_local(breach.point,breach.yaw,0,7.0,-21.),
        field_.authored_local(breach.point,breach.yaw,0,6.7,0),1.0,true);
    if(!match_->keep_open(1))throw std::runtime_error("Native gate breach did not unlock keep");
    const auto &alliance_gate=field_.keeps[0].gates[0];
    world.damage_prop(match_->gates()[0][0].body,fixture.gate_health,1);step();
    view("alliance-gate-breached",field_.authored_local(alliance_gate.point,alliance_gate.yaw,0,7.0,21.),
        field_.authored_local(alliance_gate.point,alliance_gate.yaw,0,6.7,0),1.0,true);
    view("alliance-gate-breached-rear",field_.authored_local(alliance_gate.point,alliance_gate.yaw,0,7.0,-21.),
        field_.authored_local(alliance_gate.point,alliance_gate.yaw,0,6.7,0),1.0,true);
    world.damage_actor(match_->commander(1),fixture.commander_health,0);step();shot("10-victory");
    button(hud_.return_button);
    const auto listener=camera_.view(space,aspect());
    for(std::size_t cue = 0; cue < 9; ++cue) {
        audio_.emit_mode("saltwake", cue);
        audio_.pump(world,listener,{},audio_rate);
    }
    // Keep a deterministic native audition of the actual attack sound IDs in
    // the diagnostic capture; ordinary play routes them from weapon events.
    for (const auto sound : {"saltwake:demolisher_launch", "saltwake:engine_ram",
             "saltwake:blade_throw", "saltwake:catapult_launch", "saltwake:keep_rocket",
             "saltwake:ship_cannon", "saltwake:turret_fire"}) {
        audio_.emit({.cue=sound, .audience=AudioAudience::Listener});
        audio_.pump(world,listener,{},audio_rate);
    }
    fs::create_directories(output/"audio");audio_.write_capture(output/"audio");
    write_report(output,shots);
    Json receipt{{"source_build","12.1.5.70783"},{"runtime_archive_input",false},{"default_roster_per_team",fighters},
        {"diagnostic_capture_filter",filter},{"saved_views",shots.size()},
        {"fixture_roster_per_team",fixture.population_cap},{"fixture_opening_ticks",fixture.opening},
        {"gunship_supported",boarded},{"gunship_passenger_travel_m",space.dist(before,after)},
        {"normal_menu_join",true},{"normal_menu_return",title_},{"winner",match_->winner()},
        {"gate_breaches",match_->stats().gates},{"captures",match_->stats().captures},
        {"audio_driver",audio_.stats().driver},{"audio_sample_frames",audio_.stats().samples},
        {"audio_fixture","Observed event mix followed by nine mode cues and seven vehicle launch cues through the native mixer; human listening not performed"},
        {"result_fixture","Native gate damage and commander damage commands; independent bounded bot match is a separate receipt"}};
    std::ofstream(output/"native-entry.json")<<receipt.dump(2)<<'\n';return title_;
}

} // namespace

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &user,
                     const fs::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &adaptive, bool diagnostic, const std::string &rules_id) {
    auto catalog = load_catalog(assets, user, assets / "saltwake", scenario);
    select_match_rules(catalog, rules_id, "saltwake:strait");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    Client client(runtime, catalog, field, assets, user, no_vsync, adaptive, diagnostic);
    return diagnostic ? client.capture(output) : client.run(output);
}

} // namespace curved::saltwake
