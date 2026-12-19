#include "modes/stormglass/client.hpp"
#include "view/character_aim.hpp"
#include "content/matches_content.hpp"
#include "app/combat_session.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "audio/scene.hpp"
#include "modes/stormglass/hud.hpp"
#include "modes/stormglass/map_projection.hpp"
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
#include <numeric>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace curved::stormglass {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr double pi = std::numbers::pi;

Json profile_times(std::vector<double> samples) {
    if (samples.empty()) return nullptr;
    const auto total = std::accumulate(samples.begin(), samples.end(), 0.);
    std::ranges::sort(samples);
    const auto at = [&](double p) { return samples[static_cast<std::size_t>(p * (samples.size() - 1))]; };
    return {{"samples", samples.size()}, {"mean", total / samples.size()},
            {"p50", at(.50)}, {"p95", at(.95)}, {"p99", at(.99)}, {"max", samples.back()}};
}

Camera look_at(const h3::Space &space, h3::Vec eye, h3::Vec aim, double aspect, double fov) {
    const auto frame = space.frame(eye);
    const auto forward = space.unit(space.log(eye, aim));
    const auto north = space.dot(forward, frame.north), east = space.dot(forward, frame.east);
    const auto right = std::hypot(east, north) < 1e-6 ? frame.east : space.unit(frame.east * north - frame.north * east);
    const auto up = space.unit(frame.up - forward * space.dot(forward, frame.up));
    return {eye, right, up, forward, fov, aspect, space, {}, false, 1100.};
}

class Client {
  public:
    Client(AppRuntime &runtime, const Catalog &catalog, const Battlefield &field, const fs::path &assets,
           const fs::path &user, bool no_vsync, const CombatAiOptions &adaptive, bool diagnostic)
        : runtime_(runtime), catalog_(catalog), field_(field), assets_(assets), user_(user),
          no_vsync_(no_vsync), diagnostic_(diagnostic), adaptive_(adaptive), renderer_(catalog, field.terrain, false, field.props),
          audio_(catalog, assets, runtime.battle_audio_bank()) {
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
    bool profile(const fs::path &output, double duration, bool moving);

  private:
    void setup_activate() {
        if (input_.binding(Action::Activate) != SDL_SCANCODE_UNKNOWN)
            return;
        for (const auto key : {SDL_SCANCODE_B, SDL_SCANCODE_J, SDL_SCANCODE_L})
            if (!input_.uses_key(key) && input_.set_binding(Action::Activate, key))
                break;
    }

    void overview() {
        camera_.focus(field_.surface(0, -12.), 485.);
        camera_.yaw = pi + .12;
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
                audio_.emit_bound("stormglass:draw");
            else
                audio_.emit_mode("stormglass", static_cast<std::size_t>(event.cue), {}, alternate,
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
        if (profiling_ && profile_collect_ && profile_ticks_.size() < 40000)
            profile_ticks_.push_back(world.stats().last_tick_ms);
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
        const bool generated = profiling_ && profile_moving_ && match_->phase() == Phase::Battle && !paused() && !hud_.map;
        const bool active = (!captured() || generated) && !ImGui::GetIO().WantTextInput;
        const bool cursor = active && input_.down(Action::HudCursor);
        const bool relative = active && world.possessed() && !cursor && !profiling_;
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
        const double x = generated ? 0. : active ? input_.down(Action::Right) - input_.down(Action::Left) + pad.x : 0.;
        const double z = generated ? 1. : active ? input_.down(Action::Forward) - input_.down(Action::Back) + pad.forward : 0.;
        if (active && !shell_.spectated) {
            camera_.orbit(pad.look_x * delta * 230., pad.look_y * delta * 190., false, settings_.controller_aim_sensitivity);
            camera_.zoom(pad.zoom * delta, 4.1);
            if (generated)
                camera_.orbit(3. * delta, 0.);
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
            if (frame_budget.should_yield(i)) {
                if (profiling_ && profile_collect_) ++profile_budget_yields_;
                break;
            }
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
        if (diagnostic_)
            diagnostic_view_ = view;
        const auto &flag = match_->flag();
        const bool showing_flag = match_->phase() != Phase::Deployment && match_->phase() != Phase::Preparation &&
                                  flag.state != FlagState::Resetting;
        SceneVisual pennant{"stormglass:signal_pennant", flag.point, 0., {.89f, .70f, .35f}};
        if (const auto *carrier = world.inspect(flag.carrier)) {
            const auto pose = motion_.pose(world, carrier->handle, alpha());
            pennant.yaw = pose ? pose->yaw : carrier->yaw;
            pennant.point = space.offset(pose ? pose->position : carrier->position, -.48, .74, -.42, pennant.yaw);
            pennant.tint = catalog_.factions[carrier->faction].color;
        }
        const bool eye = !shot && (spectator ? spectator->first_person : camera_.first_person || obstruction.has_value());
        const auto hidden = spectator ? spectator->hidden : eye ? world.possessed() : Handle{};
        renderer_.draw(world, view, width_, height_, settings_.graphics.scene, hidden, &motion_, alpha(), eye, {},
                       match_->player_team(), showing_flag ? std::span<const SceneVisual>(&pennant, 1) : std::span<const SceneVisual>{});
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
            request = draw_hud(hud_, *match_, field_, renderer_, view, shell_, settings_, input_, runtime_);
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
        if (diagnostic_ && camera_marks_) {
            // These are projected reference points, not occlusion tests. Draw
            // them over the real player view to compare CPU projection with
            // the silhouettes produced by the GPU.
            auto *overlay = ImGui::GetForegroundDrawList();
            const auto display = ImGui::GetIO().DisplaySize;
            constexpr std::array labels{"Mage", "Draenei", "Fel Reaver", "Blood Elf"};
            for (std::size_t i = 0; i < landmarks.size(); ++i) {
                const auto point = field_.buildings[i].point(space, 0., i == 2 ? 7. : 22., i == 0 ? mage_center : 0.);
                const auto projected = CameraRig::project(point, view, width_, height_);
                if (!projected.visible)
                    continue;
                const ImVec2 at(static_cast<float>(projected.x * display.x / width_),
                                static_cast<float>(projected.y * display.y / height_));
                overlay->AddCircle(at, 7., IM_COL32(255, 240, 75, 255), 16, 2.);
                overlay->AddText(ImVec2(at.x + 9., at.y - 7.), IM_COL32(255, 255, 225, 255), labels[i]);
            }
            overlay->AddText(ImVec2(16., 72.), IM_COL32(255, 255, 225, 255),
                             "Projected landmarks; terrain can hide the objects");
        }
        ImGui::Render();
        runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        runtime_.draw_feedback("STORMGLASS REACH", settings_.ui_scale, [&] {
            auto data = feedback_battle(world, view, renderer_.stats(), audio_.stats(), shell_.selected);
            data["settings"] = feedback_settings(settings_, input_);
            data["stormglass"] = {{"scores", match_->scores()}, {"flag_state", static_cast<int>(flag.state)}};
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
            for (int team = 0; team < teams; ++team)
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
        const auto &space=field_.terrain.space();
        const auto xyz=[&](h3::Vec p) { return space.fermi(p); };
        Json anchors=Json::array(),crossings=Json::array(),factions=Json::array(),annexes=Json::array();
        const PaperMap paper(field_.terrain);
        constexpr std::array source_names{"Mage Tower", "Draenei Ruins", "Fel Reaver Ruins", "Blood Elf Tower"};
        constexpr std::array source_enum{3,2,0,1}, source_grave{1108,1107,1105,1106};
        for(std::size_t i=0;i<landmarks.size();++i) {
            const auto &p=landmarks[i];
            const auto fitted=space.from_fermi(p.court.east,p.court.north,p.court.height);
            Json standards=Json::array();
            for(const auto index:field_.masts[i]) {
                const auto &object=match_->world().objects()[index];
                standards.push_back({{"prop_index",index},{"name",object.name},{"owner",object.faction},
                    {"native_fermi",xyz(object.position)},{"native_heading",object.yaw}});
            }
            anchors.push_back({{"site",p.id},{"display_name",p.name},{"native_index",i},
                {"source_name",source_names[i]},{"historical_source_enum",source_enum[i]},{"source_graveyard_id",source_grave[i]},
                {"root_native_fermi",xyz(field_.buildings[i].origin)},{"root_native_heading",field_.buildings[i].yaw},
                {"map_uv",paper.project(space,field_.courts[i])},{"mast_prop_indices",field_.masts[i]},
                {"standards",standards},
                {"grave_prop_index",field_.waystones[i]},
                {"capture_native_fermi",xyz(field_.courts[i])},{"graveyard_native_fermi",xyz(field_.yards[i])},
                {"capture_fit_ground_displacement_m",space.dist(space.ground(fitted),space.ground(field_.courts[i]))},
                {"capture_fit_normal_height_change_m",space.height(field_.courts[i])-p.court.height},
                {"flag_ground_ambient_distance_m",space.dist(space.ground(field_.flag_home),space.ground(field_.courts[i]))}});
            if(i!=2)anchors.back()["entry_native_fermi"]=xyz(field_.buildings[i].point(space,0.,i==0?-.9:i==1?1.65:.95,i==0?-6.:-12.));
        }
        for(std::size_t i=0;i<2;++i) {
            const auto &plan=annex_plans[i];const auto &pose=field_.annexes[i];
            annexes.push_back({{"id",plan.id},{"source_fdid",i==0?1560126:1559614},
                {"root_native_fermi",xyz(pose.origin)},{"root_native_heading",pose.yaw},
                {"entry_native_fermi",xyz(pose.point(space,0.,plan.floor-1.5,-plan.radius-4.))}});
        }
        for(int team=0;team<teams;++team) {
            const auto &f=catalog_.factions[team];
            factions.push_back({{"native_index",team},{"id",f.id},{"name",f.name},{"color",f.color},
                {"source_name",team==0?"Alliance":"Horde"},{"home_courts",home_courts[team]},
                {"start_native_fermi",xyz(field_.starts[team].origin)},{"start_native_heading",field_.starts[team].yaw},
                {"home_graveyard_native_fermi",xyz(field_.starts[team].point(space,0.,launch_floor,0.))},
                {"previous_fallback_landing_native_fermi",xyz(field_.landings[team])},
                {"map_uv",paper.project(space,field_.starts[team].origin)}});
        }
        for(std::size_t i=0;i<spans.size();++i) {
            const auto &b=field_.bridges[i];
            crossings.push_back({{"id",spans[i].id},{"first_native_fermi",xyz(b.deck(space,-b.half_length))},
                {"last_native_fermi",xyz(b.deck(space,b.half_length))},{"physical_deck_length_m",2*b.half_length*std::hypot(1.,b.pitch)},
                {"physical_width_m",spans[i].width},{"native_log_pitch",b.pitch}});
        }
        std::ofstream receipt(output / "match.json");
        receipt << Json{{"mode", session_id}, {"curvature_m", field_.terrain.space().radius()},
            {"tick", match_->now()}, {"scores", match_->scores()}, {"winner", match_->winner()}, {"left_for_title", title_},
            {"flag_deliveries", s.deliveries}, {"flag_takes", s.takes}, {"captures", s.captures}, {"pickups", s.pickups},
            {"respawns", s.respawns}, {"departures", s.departed}, {"route_failures", match_->world().stats().path_failures},
            {"prop_count", field_.props.size()}, {"terrain_top_triangles", field_.terrain.triangles().size()},
            {"reference_build","12.1.5.70783"},{"reference_map",566},{"reference_queue","normal 15v15"},
            {"source_unit_fit_m",source_scale},{"native_sites",anchors},{"native_bridges",crossings},
            {"native_annexes",annexes},
            {"native_factions",factions},{"paper_map_aspect",paper.aspect()},{"paper_map_atlas_u",paper.atlas_u()},
            {"supply_clearance_displacement_m",field_.supply_adjustments},{"flag_home_native_fermi",xyz(field_.flag_home)},
            {"gpu", renderer_.stats().gpu}, {"audio_driver", audio_.stats().driver}, {"mixed_cues", audio_.stats().played},
            {"frames", shots}}.dump(2) << '\n';
        if (!receipt)
            throw std::runtime_error("Could not save Stormglass match diagnostics");
    }

    AppRuntime &runtime_;
    const Catalog &catalog_;
    const Battlefield &field_;
    const fs::path &assets_, &user_;
    const bool no_vsync_, diagnostic_;
    const CombatAiOptions adaptive_;
    Renderer renderer_;
    Audio audio_;
    CombatSession combat_;
    std::unique_ptr<Match> match_;
    AudioScene scene_;
    MotionHistory motion_;
    CameraRig camera_;
    std::optional<Camera> diagnostic_view_;
    ConsolePolicy console_;
    Settings settings_;
    Input input_, saved_input_;
    UiState shell_;
    HudState hud_;
    TeamChatOverlay chat_;
    Handle last_body_{};
    std::vector<double> profile_ticks_;
    unsigned profile_budget_yields_ = 0;
    double accumulator_ = 0.;
    int width_ = 1280, height_ = 800;
    bool focused_ = false, quit_ = false, title_ = false, pad_connected_ = false, camera_marks_ = false;
    bool profiling_ = false, profile_collect_ = false, profile_moving_ = false;
    bool primary_tap_ = false, secondary_tap_ = false, ability_tap_ = false, controller_aim_ = false;
    unsigned class_taps_ = 0;
};

bool Client::capture(const fs::path &output) {
    fs::create_directories(output);
    if (const auto *raw = std::getenv("CURVED_STORMGLASS_PROFILE_SECONDS")) {
        char *end = nullptr;
        const double duration = std::strtod(raw, &end);
        if (end == raw || *end != '\0' || !std::isfinite(duration) || duration < 2. || duration > 60.)
            throw std::runtime_error("Stormglass profile duration must be between 2 and 60 seconds");
        const auto *view = std::getenv("CURVED_STORMGLASS_PROFILE_VIEW");
        const std::string_view name = view ? view : "moving";
        if (name != "moving" && name != "overview")
            throw std::runtime_error("Stormglass profile view must be moving or overview");
        return profile(output, duration, name == "moving");
    }
    drawable_size(runtime_.window(), &width_, &height_);
    const auto &space = field_.terrain.space();
    Json shots = Json::array();
    const bool focused_capture=std::getenv("CURVED_STORMGLASS_FOCUSED_CAPTURE")!=nullptr;
    const bool camera_capture=std::getenv("CURVED_STORMGLASS_CAMERA_CAPTURE")!=nullptr;
    const auto shot = [&](std::string_view name, const Camera *camera = nullptr, bool scene_only = false) {
        const bool save_image=camera_capture || !focused_capture || name=="01-deployment" || name=="03-countdown" ||
            name=="04-north-up-battle-map" || name=="launch-aurora" || name=="launch-cinder" ||
            name=="launch-aurora-outlook" || name=="launch-cinder-outlook" ||
            name=="archive-lower-room" || name=="archive-upper-gallery" || name=="saffron-vestibule" ||
            name=="shattercourt-open-room" || name=="ruin-hut-interior-1" || name=="ruin-hut-interior-2" ||
            name=="copperwake-wreck-field" || name=="landmark-copperwake" || name=="rear-copperwake";
        for (int pass = 0; pass < (scene_only ? 1 : 2); ++pass) {
            begin_frame();
            draw(camera, scene_only);
            if (save_image && (scene_only || pass == 1))
                Renderer::screenshot(output / (std::string(name) + ".bmp"), width_, height_);
            runtime_.swap();
        }
        Json frame{{"name", name}, {"tick", match_->now()}, {"phase", static_cast<int>(match_->phase())},
                   {"flag", static_cast<int>(match_->flag().state)}, {"scores", match_->scores()},
                   {"image_saved",save_image}};
        std::array<int,4> owners{};
        for(std::size_t i=0;i<owners.size();++i)owners[i]=match_->courts()[i].owner;
        frame["court_owners"]=owners;
        frame["lightning_active"]=std::ranges::count_if(match_->world().objects(),[](const auto &p){return p.enabled&&p.base.starts_with("stormglass:rift_arc");});
        if(name=="01-deployment") {
            Json roster=Json::array();
            for(int team=0;team<teams;++team)for(std::size_t slot=0;slot<roster_size;++slot) {
                const auto *actor=match_->world().inspect(match_->fighter(team,slot));
                if(actor)roster.push_back({{"team",actor->faction},{"slot",slot},{"fermi",space.fermi(actor->position)}});
            }
            frame["roster"]=roster;
        }
        const auto *actual_camera = camera ? camera : camera_capture && diagnostic_view_ ? &*diagnostic_view_ : nullptr;
        if (actual_camera) {
            frame["eye"] = space.fermi(actual_camera->position);
            if (camera_capture) {
                frame["source"] = camera ? "override" : "possessed-player view";
                frame["first_person"] = camera_.first_person;
                frame["camera_yaw"] = camera_.yaw;
                frame["camera_pitch"] = camera_.pitch;
                frame["right_dot_east"] = space.dot(actual_camera->right, space.frame(actual_camera->position).east);
                if (const auto *actor = match_->world().inspect(match_->world().possessed())) {
                    frame["actor_team"] = actor->faction;
                    frame["actor_position"] = space.fermi(actor->position);
                }
            }
            Json points=Json::object();
            const auto project=[&](std::string key,h3::Vec point) {
                const auto p=CameraRig::project(point,*actual_camera,width_,height_);
                points[std::move(key)]={{"pixel",{p.x,p.y}},{"visible",p.visible},{"fermi",space.fermi(point)}};
            };
            project("flag",field_.flag_home);
            project("north_probe",space.from_fermi(0.,70.));project("east_probe",space.from_fermi(70.,0.));
            project("east_near_probe",space.from_fermi(10.,0.));
            project("west_near_probe",space.from_fermi(-10.,0.));
            for(std::size_t i=0;i<landmarks.size();++i) {
                project(landmarks[i].id,field_.courts[i]);
                project(std::string("root-")+landmarks[i].id,field_.buildings[i].origin);
                if (camera_capture)
                    project(std::string("marker-")+landmarks[i].id,
                            field_.buildings[i].point(space,0.,i==2?7.:22.,i==0?mage_center:0.));
                if(i!=2)project(std::string("entry-")+landmarks[i].id,field_.buildings[i].point(space,0.,1.,i==0?-6.:-12.));
            }
            for(std::size_t i=0;i<2;++i) {
                project(std::string("root-")+annex_plans[i].id,field_.annexes[i].origin);
                project(std::string("entry-")+annex_plans[i].id,field_.annexes[i].point(space,0.,annex_plans[i].floor,-annex_plans[i].radius-4.));
            }
            for(int team=0;team<teams;++team)project(team==0?"alliance_start":"horde_start",field_.starts[team].origin);
            if(name=="windcut-side-profile"||name=="detail-windcut-no-effects") {
                for(const auto &prop:field_.props)if(prop.visual.starts_with("stormglass:rift_")) {
                    const auto &recipe=catalog_.visuals.at(prop.visual);
                    for(std::size_t i=0;i<recipe.parts.size();++i) {
                        const auto &part=recipe.parts[i];
                        if(part.primitive!=Primitive::Beam)continue;
                        const auto point=[&](const auto &p){return space.offset(prop.position,p[0]*prop.scale,p[1]*prop.scale,p[2]*prop.scale,prop.yaw);};
                        project(prop.name+"/"+std::to_string(i)+"/start",point(part.center));
                        project(prop.name+"/"+std::to_string(i)+"/end",point(part.end));
                    }
                }
            }
            frame["projections"]=points;
        }
        shots.push_back(std::move(frame));
    };
    const auto view = [&](std::string_view label, h3::Vec eye, h3::Vec aim, double fov = .87) {
        const auto camera = look_at(space, eye, aim, aspect(), fov);
        shot(label, &camera, true);
    };
    const auto activate_button = [&](unsigned button) {
        if (!button)
            throw std::runtime_error("Stormglass diagnostic could not find the expected menu control");
        ImGui::ActivateItemByID(button);
        begin_frame();
        apply(draw());
        runtime_.swap();
    };
    const auto at = [&](double e, double n, double h) { return space.from_fermi(e, n, h); };
    if (camera_capture) {
        for (int team = 0; team < teams; ++team) {
            Rules quick;
            quick.preparation = 1;
            reset(quick);
            match_->world().ai = false;
            if (!match_->join(team, 0))
                throw std::runtime_error("Camera diagnostic could not possess the starting fighter");
            step();
            resume();
            const std::string prefix = team == 0 ? "camera-alliance" : "camera-horde";
            const auto capture_player = [&](const std::string &name) {
                camera_marks_ = false;
                shot(name);
                camera_marks_ = true;
                shot(name + "-marked");
                const auto &view = *diagnostic_view_;
                const auto project_x = [&](std::size_t i) {
                    return CameraRig::project(field_.buildings[i].origin, view, width_, height_).x;
                };
                const bool correct = team == 0 ? project_x(0) > project_x(1) && project_x(2) > project_x(3)
                                               : project_x(0) < project_x(1) && project_x(2) < project_x(3);
                if (!correct)
                    throw std::runtime_error("Possessed camera reverses the battlefield's east-west order");
            };
            for (int eye = 0; eye < 2; ++eye) {
                if (eye) {
                    if (!camera_.toggle_first_person())
                        throw std::runtime_error("Camera diagnostic could not enter first person");
                    sync_camera();
                }
                capture_player(prefix + (eye ? "-first-person" : "-third-person"));
            }
            const auto body = match_->world().possessed();
            const auto edge = field_.starts[team].point(space, 0., launch_floor, 13.0);
            if (!match_->world().teleport(body, edge))
                throw std::runtime_error("Camera diagnostic could not reach the supported spawn edge");
            motion_.clear();
            sync_camera();
            camera_.orbit(0., 55.); // Ordinary look input tilts the first-person lens down.
            capture_player(prefix + "-edge-first-person");
            if (!camera_.toggle_first_person())
                throw std::runtime_error("Camera diagnostic could not return to third person");
            sync_camera();
            camera_.orbit(0., -25.);
            capture_player(prefix + "-edge-third-person");

            // Feed the same camera-relative right input used by advance() to
            // the possessed actor, and measure physical displacement in the
            // original rendered view. This does not synthesize OS key events.
            const auto before = match_->world().inspect(body)->position;
            const auto before_view = *diagnostic_view_;
            for (Tick tick = 0; tick < ticks(1.); ++tick) {
                const auto *actor = match_->world().inspect(body);
                if (!actor)
                    throw std::runtime_error("Camera movement diagnostic lost the possessed fighter");
                const auto yaw = camera_.yaw_at(space, actor->position);
                match_->world().player_intent({.east = CameraRig::movement_east(yaw, 1., 0.),
                    .north = CameraRig::movement_north(yaw, 1., 0.), .target = {}, .facing_yaw = yaw + pi, .facing = true});
                step();
                sync_camera();
            }
            match_->world().player_intent({.target = {}, .cancelled = true});
            const auto *actor = match_->world().inspect(body);
            if (!actor)
                throw std::runtime_error("Camera movement diagnostic lost the moving fighter");
            const auto delta = space.log(before, actor->position);
            const auto east = space.dot(delta, space.frame(before).east);
            const auto from = CameraRig::project(space.offset(before, 0., 1., 0.), before_view, width_, height_);
            const auto to = CameraRig::project(space.offset(actor->position, 0., 1., 0.), before_view, width_, height_);
            if ((team == 0 ? east >= -.5 : east <= .5) || to.x <= from.x + 5.)
                throw std::runtime_error("Physical right strafe disagrees with the rendered camera");
            shots.push_back({{"name", prefix + "-right-strafe"}, {"actor_team", team},
                             {"start", space.fermi(before)}, {"finish", space.fermi(actor->position)},
                             {"east_metres", east}, {"screen_x_before", from.x}, {"screen_x_after", to.x},
                             {"physical_distance", space.dist(before, actor->position)}});
        }
        camera_marks_ = false;
        write_report(output, shots);
        return true;
    }
    shot("01-deployment");
    hud_.navigation.show(GameMenuPage::Character);runtime_.content_ui().enqueue({{"type","intent"},{"intent","deployment"}});
    shot("02-character-and-team");
    match_->world().ai = false;
    runtime_.content_ui().enqueue({{"action","deployment-team"},{"value",match_->world().catalog().factions[0].id}});
    begin_frame();apply(draw());runtime_.swap();
    if (!match_->world().possessed())
        throw std::runtime_error("Stormglass deployment did not possess a rostered fighter");
    for (Tick i = 0; i < match_->rules().preparation - ticks(3.); ++i)
        step();
    shot("03-countdown");
    while (match_->phase() == Phase::Preparation)
        step();
    match_->world().combat = false;
    hud_.map = true;
    shot("04-north-up-battle-map");
    hud_.map = false;

    // Exercise the ordinary orbit rig separately from the fixed look_at
    // survey cameras, so a projection reflection cannot hide in the atlas.
    CameraRig orientation;
    orientation.focus(field_.surface(0., -30.), 22.);
    orientation.yaw = pi;
    orientation.pitch = .33;
    orientation.far_distance = 1100.;
    const auto normal_north = orientation.view(space, aspect());
    shot("normal-camera-facing-north", &normal_north, true);

    view("05-north-up-overview", at(0, -12, 530), at(0, -11, 0), 1.04);
    view("05b-central-layout",at(0,-12,345),at(0,-11,0),1.04);
    for(std::size_t i=0;i<landmarks.size();++i) {
        const auto p=landmarks[i].building;
        view(std::string("compound-north-up-")+landmarks[i].id,at(p.east,p.north-1.,150.),at(p.east,p.north,p.height),.98);
    }
    view("06-south-horizon", at(-202, -420, 160), at(0, 8, 7), 1.01);
    view("07-underside", at(-4, -25, -295), at(0, 5, -35), 1.28);
    for (std::size_t i = 0; i < landmarks.size(); ++i) {
        const auto &b = field_.buildings[i];
        const double z=i==0?mage_center:0.;
        const double height=i==2?7.:25.;
        view(std::string("landmark-") + landmarks[i].id, b.point(space, -53, 46, z-65), b.point(space, 0, height, z), .88);
        view(std::string("rear-") + landmarks[i].id, b.point(space, 48, 39, z+61), b.point(space, 0, height, z), .82);
    }
    const auto &archive = field_.buildings[0];
    view("detail-archive-front",archive.point(space,0.,28.,mage_center-102.),archive.point(space,0.,25.,mage_center),.55);
    view("detail-archive-roof",archive.point(space,0.,87.,mage_center-1.),archive.point(space,0.,28.,mage_center),.91);
    view("archive-entry",archive.point(space,0,2.,-3.5),archive.point(space,0,2.4,15.),1.05);
    view("archive-lower-room", archive.point(space, 1.3, 2.0, 12.5), archive.point(space, -3.0, 4.8, 27.), 1.09);
    view("archive-upper-gallery", archive.point(space, 5.6, 23.2, 10.4), archive.point(space, -1.0, 24.5, 29.), 1.14);
    view("archive-library-window",archive.point(space,2.,23.4,20.),archive.point(space,0.,25.,6.),1.1);
    const auto &ruin = field_.buildings[1];
    view("detail-shattercourt-front",ruin.point(space,0.,32.,-112.),ruin.point(space,0.,31.,0.),.61);
    view("detail-shattercourt-fracture",ruin.point(space,-48.,22.,-34.),ruin.point(space,0.,22.,0.),.77);
    view("shattercourt-open-room", ruin.point(space, .8, 3.65, -7.6), ruin.point(space, -2, 5.1, 3.8), 1.0);
    for(std::size_t i=0;i<2;++i) {
        const auto &hut=field_.annexes[i];const double floor=annex_plans[i].floor;
        view(std::string("ruin-hut-")+std::to_string(i+1),hut.point(space,-18,12.,-22),hut.point(space,0,floor+4.,0),.94);
        view(std::string("ruin-hut-interior-")+std::to_string(i+1),hut.point(space,0,floor+1.8,-4.5),hut.point(space,0,floor+4.,3.),1.12);
    }
    const auto &spire = field_.buildings[3];
    view("detail-saffron-foot",spire.point(space,-19.,6.,-24.),spire.point(space,0.,4.,0.),.81);
    view("saffron-vestibule", spire.point(space, 0, 2.0, -6.0), spire.point(space, -.13, 3.0, 3.5), 1.13);
    const auto &wreck = field_.buildings[2];
    const auto wreck_eye=space.offset(field_.terrain.surface(wreck.point(space,-21,0,-21)),0,7.5,0);
    view("copperwake-wreck-field", wreck_eye, wreck.point(space, 1.6, 5.1, 3.4), 1.06);
    view("flag-neck",at(-28,-34,16),at(0,3,1),1.0);
    for(std::size_t i=0;i<landmarks.size();++i) {
        const auto p=field_.yards[i];
        view(std::string("graveyard-")+landmarks[i].id,space.offset(p,-10,8,-12),space.offset(p,0,1,1),.99);
    }
    for (std::size_t i = 0; i < field_.bridges.size(); ++i) {
        const auto &bridge = field_.bridges[i];
        const auto &p = bridge.pose;
        const std::string name = spans[i].id;
        view(name + "-south-bank", p.point(space, -13., -bridge.half_length*bridge.pitch+12., -bridge.half_length-13.),
             bridge.deck(space,-9.),1.02);
        view(name + "-north-bank", p.point(space, 13., bridge.half_length*bridge.pitch+12., bridge.half_length+13.),
             bridge.deck(space,9.),1.02);
        view(name + "-below", p.point(space, -17, -15, -11), p.point(space, 0, -3.2, 0), 1.20);
        view(name + "-side-profile",p.point(space,i==0?-150.:150.,-22.,0.),p.point(space,0.,-22.,0.),.82);
        if(i==0) {
            std::vector<Handle> effects;
            for(const auto &object:match_->world().objects())if(object.enabled&&object.base.starts_with("stormglass:rift_"))effects.push_back(object.handle);
            for(const auto handle:effects)if(!match_->world().set_prop_enabled(handle,false))throw std::runtime_error("Effect-isolation capture could not hide a prop");
            view("detail-windcut-no-effects",p.point(space,-150.,-22.,0.),p.point(space,0.,-22.,0.),.82);
            for(const auto handle:effects)if(!match_->world().set_prop_enabled(handle,true))throw std::runtime_error("Effect-isolation capture could not restore a prop");
        }
    }
    for(const auto &prop:field_.props)if(prop.visual=="stormglass:road_pillar") {
        view("detail-road-pillar",space.offset(prop.position,-8.,4.,-11.,prop.yaw),space.offset(prop.position,0.,.2,0.),.83);
        break;
    }
    for(const auto family:{"troll_urn","tiki_mask","bowl","sacks"})for(const auto &prop:field_.props)
        if(prop.visual==std::string("stormglass:")+family) {
            const bool mask=std::string_view(family)=="tiki_mask";
            view(std::string("detail-prop-")+family,space.offset(prop.position,mask?0.:-3.8,mask?.35:3.2,mask?-2.7:-4.6,prop.yaw),prop.position,.76);
            break;
        }
    for (int team = 0; team < teams; ++team) {
        const auto &start = field_.starts[team];
        view(team == 0 ? "launch-aurora" : "launch-cinder", start.point(space, -32, 24, 45),
             start.point(space, 0, 2.5, 5), .95);
        view(team == 0 ? "launch-aurora-outlook" : "launch-cinder-outlook",
             start.point(space, 0., launch_floor+1.8, 13.), field_.landings[team], 1.02);
    }
    constexpr std::array sectors{"north", "northeast", "east", "southeast", "south", "southwest", "west", "northwest"};
    for (std::size_t i = 0; i < sectors.size(); ++i) {
        const double angle = double(i) * pi * .25, e = std::sin(angle), n = std::cos(angle);
        const auto eye=i==6?at(-300,25,135):at(e*285,n*395,76);
        const auto aim=i==6?at(-110,0,16):at(e*149,n*264,24);
        view(std::string("rim-") + sectors[i],eye,aim,1.12);
        // A second view from inside the rim avoids a large source-positioned
        // floating rock obscuring the entire terrain in an outside view.
        double edge=0.;
        for(double r=2.;r<315.;r+=2.)
            if(land_rim(e*r,n*r*1.45)>3.)edge=r;
        if(edge>1.) {
            const auto foot=field_.terrain.surface(at(e*edge*.82,n*edge*1.45*.82,0.));
            const auto outward=at(e*(edge+16.),n*(edge+16.)*1.45,space.height(foot)+1.5);
            view(std::string("rim-walk-")+sectors[i],space.offset(foot,0.,8.5,0.),outward,1.10);
        }
    }

    auto &world = match_->world();
    std::size_t nearest_lightning=world.objects().size();double nearest_distance=1e9;
    for(std::size_t i=0;i<world.objects().size();++i)if(world.objects()[i].base.starts_with("stormglass:rift_arc")) {
        const double distance=space.dist(world.objects()[i].position,field_.bridges[0].pose.origin);
        if(distance<nearest_distance){nearest_distance=distance;nearest_lightning=i;}
    }
    if(nearest_lightning==world.objects().size())throw std::runtime_error("Lightning capture found no retained source binding");
    for(Tick t=0;t<ticks(8.5)&&!world.objects()[nearest_lightning].enabled;++t)step();
    if(!world.objects()[nearest_lightning].enabled)throw std::runtime_error("Native lightning did not flash within its bounded cycle");
    const auto &west=field_.bridges[0].pose;
    view("detail-lightning-flash",west.point(space,-150.,-22.,0.),west.point(space,0.,-22.,0.),.82);
    shots.back()["observed_lightning"]={{"name",world.objects()[nearest_lightning].name},{"enabled",true}};
    for(Tick t=0;t<ticks(.3)&&world.objects()[nearest_lightning].enabled;++t)step();
    if(world.objects()[nearest_lightning].enabled)throw std::runtime_error("Native lightning did not clear after its flash");
    view("detail-lightning-cleared",west.point(space,-150.,-22.,0.),west.point(space,0.,-22.,0.),.82);
    shots.back()["observed_lightning"]={{"name",world.objects()[nearest_lightning].name},{"enabled",false}};
    const auto body = world.possessed();
    const auto claim=world.walking_surface(space.offset(field_.flag_home,-2.1,0,.15),field_.flag_home,.58);
    if (!claim || !world.teleport(body,*claim) || !match_->interact(body))
        throw std::runtime_error("Stormglass flag channel fixture failed admission");
    sync_camera();
    for (Tick i = 0; i < match_->rules().pickup / 2; ++i)
        step();
    shot("08-player-channel");
    for (Tick i = 0; i <= match_->rules().pickup / 2; ++i)
        step();
    if (match_->flag().carrier != body)
        throw std::runtime_error("Stormglass flag channel fixture did not finish");
    shot("09-player-carrier");

    Rules finish;
    finish.preparation = 1;
    finish.target = 2;
    finish.population_cap = 1;
    finish.seconds_to_capture = .4;
    reset(finish);
    match_->world().ai = false;
    hud_.navigation.show(GameMenuPage::Character);runtime_.content_ui().enqueue({{"type","intent"},{"intent","deployment"}});
    begin_frame();
    draw();
    runtime_.swap();
    runtime_.content_ui().enqueue({{"action","deployment-team"},{"value",match_->world().catalog().factions[0].id}});
    begin_frame();apply(draw());runtime_.swap();
    step();
    if (!match_->world().teleport(match_->world().possessed(), field_.courts[0]))
        throw std::runtime_error("Stormglass result fixture could not enter the court");
    for (Tick i = 0; i < finish.resource_period; ++i)
        step();
    if (match_->phase() != Phase::Complete || match_->winner() != 0)
        throw std::runtime_error("Stormglass result fixture did not end at the native score cap");
    overview();
    shot("10-victory");
    activate_button(hud_.return_button);
    write_report(output, shots);
    return title_;
}

bool Client::profile(const fs::path &output, double duration, bool moving) {
    profiling_ = true;
    profile_moving_ = moving;
    Rules quick;
    quick.preparation = 1;
    reset(quick);
    auto &world = match_->world();
    const auto &space = field_.terrain.space();
    const bool native_timing = std::getenv("CURVED_STORMGLASS_PROFILE_CPU") != nullptr;
    const bool scripted_ai = std::getenv("CURVED_STORMGLASS_PROFILE_NO_AI") == nullptr;
    world.enable_native_timing(native_timing);
    world.ai = scripted_ai;
    if (moving) {
        if (!match_->join(0, 0))
            throw std::runtime_error("Stormglass profile could not possess the starting fighter");
    } else {
        match_->watch();
    }
    step();
    if (match_->phase() != Phase::Battle)
        throw std::runtime_error("Stormglass profile could not start the battle");
    if (moving) {
        const auto body = world.possessed();
        if (!world.teleport(body, field_.starts[0].point(space, -6., launch_floor, 13.0)))
            throw std::runtime_error("Stormglass profile could not reach the supported starting rock");
        motion_.clear();
        resume();
        if (!world.jump(body))
            throw std::runtime_error("Stormglass profile could not jump from the starting rock");
    } else {
        overview();
    }
    world.clear_sounds();
    begin_frame();
    apply(draw());
    runtime_.swap();

    auto previous = Clock::now();
    const auto measure_at = previous + std::chrono::seconds(1);
    const auto stop_at = measure_at + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(duration));
    auto measured_from = measure_at, measured_until = measure_at;
    std::vector<double> frames, advance_times, draw_times, swap_times, scene_times, terrain_times,
                        prop_times, actor_times, gpu_times, triangles, draw_calls;
    std::uint64_t initial_ticks = 0, initial_paths = 0, initial_failures = 0, initial_lua = 0,
                  initial_lua_errors = 0, gpu_sample = 0, clamped = 0;
    NativeCpuProfile initial_cpu{};
    double camera_path = 0., actor_path = 0., clamped_seconds = 0.;
    h3::Vec previous_camera{}, previous_actor{};
    Handle previous_body{};
    bool have_camera = false;
    const auto ms = [](auto elapsed) { return std::chrono::duration<double, std::milli>(elapsed).count(); };
    while (!quit_ && !title_) {
        const auto now = Clock::now();
        if (now >= stop_at || match_->phase() == Phase::Complete)
            break;
        const bool measure = now >= measure_at;
        const double raw_delta = std::chrono::duration<double>(now - previous).count();
        previous = now;
        if (measure && frames.empty()) {
            measured_from = now;
            profile_ticks_.clear();
            profile_budget_yields_ = 0;
            initial_ticks = world.stats().ticks;
            initial_paths = world.stats().paths;
            initial_failures = world.stats().path_failures;
            initial_lua = world.stats().lua_calls;
            initial_lua_errors = world.stats().lua_errors;
            initial_cpu = world.stats().cpu;
            gpu_sample = renderer_.stats().gpu_samples;
        }
        profile_collect_ = measure;
        if (poll())
            throw std::runtime_error("Unexpected fast-forward during Stormglass profile");
        runtime_.observe_frame(raw_delta * 1000., match_->now(), world.stats().last_tick_ms);
        runtime_.team_chat.advance(world);
        begin_frame();
        const auto before_advance = Clock::now();
        advance(std::min(.10, raw_delta));
        const auto before_draw = Clock::now();
        apply(draw());
        const auto before_swap = Clock::now();
        runtime_.swap();
        if (!measure)
            continue;
        measured_until = Clock::now();
        const auto &render = renderer_.stats();
        if (diagnostic_view_) {
            if (have_camera) camera_path += space.dist(previous_camera, diagnostic_view_->position);
            previous_camera = diagnostic_view_->position;
            have_camera = true;
        }
        if (const auto *actor = world.inspect(world.possessed())) {
            if (previous_body == actor->handle) actor_path += space.dist(previous_actor, actor->position);
            previous_actor = actor->position;
            previous_body = actor->handle;
        } else previous_body = {};
        frames.push_back(ms(measured_until - now));
        advance_times.push_back(ms(before_draw - before_advance));
        draw_times.push_back(ms(before_swap - before_draw));
        swap_times.push_back(ms(measured_until - before_swap));
        scene_times.push_back(render.submit_ms);
        terrain_times.push_back(render.terrain_ms);
        prop_times.push_back(render.props_ms);
        actor_times.push_back(render.actors_ms);
        triangles.push_back(render.triangles);
        draw_calls.push_back(render.draw_calls);
        if (render.gpu_samples != gpu_sample) {
            gpu_sample = render.gpu_samples;
            gpu_times.push_back(render.gpu_ms);
        }
        clamped += raw_delta > .10;
        clamped_seconds += std::max(0., raw_delta - .10);
    }
    profile_collect_ = false;
    if (frames.empty())
        throw std::runtime_error("Stormglass profile ended before collecting frames");
    const double wall = std::chrono::duration<double>(measured_until - measured_from).count();
    const auto &render = renderer_.stats();
    const auto &sim = world.stats();
    Json policies = Json::object();
    for (const auto body : world.actors())
        if (const auto report = world.actor_control_report(body); report && !report->policy.empty())
            policies[report->policy] = policies.value(report->policy, 0) + 1;
    int interval = 0;
    const bool has_interval = runtime_.swap_interval(&interval);
    Json receipt{{"view", moving ? "moving-player" : "overview"}, {"width", width_}, {"height", height_},
        {"gpu", render.gpu}, {"gl_version", render.version}, {"gpu_terrain_rebase", render.gpu_terrain_rebase},
        {"scripted_ai", scripted_ai}, {"native_timing", native_timing},
        {"swap_interval", has_interval ? Json(interval) : Json(nullptr)}, {"wall_seconds", wall},
        {"simulated_seconds", (sim.ticks - initial_ticks) * limits::step}, {"ticks", sim.ticks - initial_ticks},
        {"frames", frames.size()}, {"fps", frames.size() / wall}, {"clamped_frames", clamped},
        {"clamped_seconds", clamped_seconds}, {"simulation_budget_yields", profile_budget_yields_},
        {"camera_path_m", camera_path}, {"actor_path_m", actor_path}, {"actors", world.population()},
        {"peak_actors", sim.peak_actors}, {"props", field_.props.size()},
        {"terrain_triangles", field_.terrain.triangles().size()}, {"paths", sim.paths - initial_paths},
        {"path_failures", sim.path_failures - initial_failures}, {"lua_calls", sim.lua_calls - initial_lua},
        {"lua_errors", sim.lua_errors - initial_lua_errors}, {"bot_policies", std::move(policies)},
        {"frame_ms", profile_times(std::move(frames))},
        {"advance_ms", profile_times(std::move(advance_times))}, {"world_tick_ms", profile_times(std::move(profile_ticks_))},
        {"draw_ms", profile_times(std::move(draw_times))}, {"swap_ms", profile_times(std::move(swap_times))},
        {"scene_submit_ms", profile_times(std::move(scene_times))}, {"terrain_submit_ms", profile_times(std::move(terrain_times))},
        {"prop_submit_ms", profile_times(std::move(prop_times))}, {"actor_submit_ms", profile_times(std::move(actor_times))},
        {"gpu_ms", profile_times(std::move(gpu_times))}, {"triangles", profile_times(std::move(triangles))},
        {"draw_calls", profile_times(std::move(draw_calls))}, {"audio_driver", audio_.stats().driver}};
    if (native_timing) {
        const auto slice = [&](const NativeTiming &end, const NativeTiming &start) {
            return Json{{"calls", end.calls - start.calls}, {"total_ms", (end.microseconds - start.microseconds) / 1000.},
                        {"ms_per_tick", (end.microseconds - start.microseconds) / (1000. * std::max<std::uint64_t>(1, sim.ticks - initial_ticks))}};
        };
        const auto &cpu = sim.cpu;
        receipt["native_cpu_slices_overlap"] = {
            {"planning", slice(cpu.planning, initial_cpu.planning)}, {"routing", slice(cpu.routing, initial_cpu.routing)},
            {"graph_build", slice(cpu.graph_build, initial_cpu.graph_build)}, {"connectors", slice(cpu.connectors, initial_cpu.connectors)},
            {"search", slice(cpu.search, initial_cpu.search)}, {"static_segments", slice(cpu.static_segments, initial_cpu.static_segments)},
            {"static_collision", slice(cpu.static_collision, initial_cpu.static_collision)},
            {"body_collision", slice(cpu.body_collision, initial_cpu.body_collision)},
            {"support_queries", slice(cpu.support_queries, initial_cpu.support_queries)},
            {"movement", slice(cpu.movement, initial_cpu.movement)}, {"terrain_movement", slice(cpu.terrain_movement, initial_cpu.terrain_movement)},
            {"structure_movement", slice(cpu.structure_movement, initial_cpu.structure_movement)},
            {"combat", slice(cpu.combat, initial_cpu.combat)}};
    }
    fs::create_directories(output);
    std::ofstream stream(output / "profile.json");
    stream << receipt.dump(2) << '\n';
    if (!stream) throw std::runtime_error("Could not write Stormglass performance receipt");
    begin_frame();
    apply(draw());
    Renderer::screenshot(output / "profile.bmp", width_, height_);
    runtime_.swap();
    write_report(output, Json::array());
    profiling_ = false;
    return true;
}

} // namespace

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &user,
                     const fs::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &adaptive, bool diagnostic, const std::string &rules_id) {
    auto catalog = load_catalog(assets, user, assets / "stormglass", scenario);
    select_match_rules(catalog, rules_id, "stormglass:reach");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    Client client(runtime, catalog, field, assets, user, no_vsync, adaptive, diagnostic);
    return diagnostic ? client.capture(output) : client.run(output);
}

} // namespace curved::stormglass
