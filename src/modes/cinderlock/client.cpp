#include "modes/cinderlock/client.hpp"
#include "view/character_aim.hpp"
#include "content/matches_content.hpp"
#include "app/combat_session.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/runtime.hpp"
#include "modes/cinderlock/diagnostics.hpp"
#include "modes/cinderlock/hud.hpp"
#include "modes/cinderlock/presentation.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/picking.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <map>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace curved::cinderlock {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr double pi = std::numbers::pi;

Camera from_eye(const h3::Space &space, h3::Vec point, h3::Vec toward, double aspect) {
    // Source XYZ registration preserves full 3D chirality. Use the ordinary
    // native camera handedness; a reflected camera cannot mask a mirrored world.
    const auto axes = space.frame(point);
    const auto ray = space.unit(space.log(point, toward));
    const double east = space.dot(ray, axes.east), north = space.dot(ray, axes.north);
    const auto right = (axes.north * east - axes.east * north) * (1. / std::hypot(east, north));
    const auto up = space.unit(axes.up - ray * space.dot(ray, axes.up));
    Camera view{point, right, up, ray, pi / 3., aspect, space};
    view.far_distance = 650.;
    return view;
}

class Client {
  public:
    Client(AppRuntime &runtime, const Catalog &catalog, const Battlefield &field, const fs::path &assets,
           const fs::path &user, bool no_vsync, const CombatAiOptions &adaptive, bool capture)
        : runtime_(runtime), catalog_(catalog), field_(field), assets_(assets), user_(user),
          no_vsync_(no_vsync), adaptive_(adaptive), diagnostic_(capture),
          renderer_(catalog, field.terrain, false, field.props),
          audio_(catalog, assets, runtime.battle_audio_bank(), assets / "cinderlock") {
        if (settings_.load(user_ / "settings.json", input_) == SettingsLoad::Missing)
            apply_preset(settings_.graphics, runtime_.recommended_graphics());
        if (adaptive_.mode)
            settings_.combat_ai_mode = *adaptive_.mode;
        saved_input_ = input_;
        ensure_activate_binding();
        runtime_.set_presentation(settings_.graphics, diagnostic_, no_vsync_);
        renderer_.set_weather(Weather::Clear);
        focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
        policy_.fixed_roster = true;
        policy_.destinations = runtime_.destinations;
        policy_.possess = [&](Handle body) {
            if (!match_->take_control(body))
                return false;
            resume();
            return true;
        };
        policy_.release = [&] {
            overlays_.spectated = {};
            match_->watch();
            resume();
        };
        policy_.can_spectate = [&] {
            return match_->player_team() < 0 && match_->phase() != Phase::Complete;
        };
        reset();
    }

    bool run(const fs::path &output) {
        auto then = Clock::now();
        while (!quit_ && !title_) {
            const auto now = Clock::now();
            const double delta = std::chrono::duration<double>(now - then).count();
            then = now;
            if (poll() && !quit_) {
                run_fast_forward();
                then = Clock::now();
            }
            if (quit_)
                break;
            auto &world = match_->world();
            runtime_.observe_frame(delta * 1000, match_->now(), world.stats().last_tick_ms);
            runtime_.team_chat.advance(world);
            begin();
            advance(std::min(.10, delta));
            apply(draw());
            runtime_.swap();
        }
        write_report(output, Json::array());
        combat_.finish();
        runtime_.team_chat.finish();
        save_settings();
        return title_;
    }

    void capture(const fs::path &output);

  private:
    const h3::Space &space() const {
        return field_.terrain.space();
    }
    double alpha() const {
        return std::clamp(accumulator_ / limits::step, 0., 1.);
    }
    double aspect() const {
        return static_cast<double>(width_) / height_;
    }
    bool captured() const {
        return camera_.death_hold || !focused_ || hud_.paused || hud_.atlas || hud_.scores || input_.binding() ||
               runtime_.console.open || runtime_.feedback.open() || chat_.open() ||
               match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete || match_->fallen();
    }
    bool paused() const {
        return hud_.paused;
    }
    void begin();
    void reset();
    void overview();
    void resume();
    void menu();
    void toggle(bool scores);
    void clear_input();
    bool poll();
    void advance(double elapsed);
    void sync_camera();
    void fixed_step(bool emit_audio);
    void run_fast_forward();
    Request draw(const Camera *override = nullptr, bool only_scene = false, unsigned audio_frames = 0);
    void apply(const Request &request);
    void configure_combat();
    void ensure_activate_binding();
    void save_settings();
    void write_report(const fs::path &output, Json files);

    AppRuntime &runtime_;
    const Catalog &catalog_;
    const Battlefield &field_;
    fs::path assets_, user_;
    bool no_vsync_;
    CombatAiOptions adaptive_;
    bool diagnostic_;
    Renderer renderer_;
    Audio audio_;
    Presentation presentation_;
    CombatSession combat_;
    MotionHistory motion_;
    std::unique_ptr<Match> match_;
    Settings settings_;
    Input input_, saved_input_;
    CameraRig camera_;
    Hud hud_;
    UiState overlays_;
    TeamChatOverlay chat_;
    ConsolePolicy policy_;
    Handle previous_body_{};
    double accumulator_ = 0.;
    int width_ = 1, height_ = 1;
    bool focused_ = true, quit_ = false, title_ = false, hall_camera_ = false, pad_connected_ = false;
    bool primary_tap_ = false, secondary_tap_ = false, ability_tap_ = false, controller_aim_ = false;
    unsigned class_taps_ = 0;
};

void Client::begin() {
    drawable_size(runtime_.window(), &width_, &height_);
    width_ = std::max(1, width_);
    height_ = std::max(1, height_);
    runtime_.icons.prepare(catalog_);
    runtime_.new_frame();
    const auto size = ImGui::GetIO().DisplaySize;
    configure_hud_scale(hud_viewport_scale(size.x, size.y, settings_.ui_scale));
    ImGui::NewFrame();
}

void Client::configure_combat() {
    runtime_.combat_models.use_profile(assets_, user_);
    combat_.configure(match_->world(), assets_, user_, settings_, adaptive_, team_count);
    hud_.combat_error = combat_.error();
}

void Client::reset() {
    combat_.finish();
    match_ = std::make_unique<Match>(catalog_, field_, settings_.spawn_rosters(catalog_.factions));
    runtime_.team_chat.attach(match_->world(), user_);
    hud_ = {};
    overlays_ = {};
    motion_.clear();
    audio_.clear_world();
    presentation_.reset(match_->world());
    chat_.close();
    previous_body_ = {};
    hall_camera_ = false;
    accumulator_ = 0.;
    configure_combat();
    overview();
    clear_input();
}

void Client::overview() {
    camera_.map_radius = field_.terrain.playable_radius();
    camera_.far_distance = 650.;
    camera_.focus(field_.surface({0., 0.}), 57.);
    camera_.yaw = 3.7;
    camera_.pitch = .32;
}

void Client::resume() {
    hud_.paused = hud_.atlas = hud_.scores = false;
    hud_.menu.show(GameMenuPage::Root);
    runtime_.console.set_open(false);
    sync_camera();
    clear_input();
}

void Client::menu() {
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        return;
    if (chat_.open())
        chat_.close();
    else if (hud_.atlas || hud_.scores)
        hud_.atlas = hud_.scores = false;
    else if ((hud_.paused || match_->phase() == Phase::Deployment) && hud_.menu.back()) {
        // Handled by shared menu navigation.
    } else if (match_->phase() != Phase::Deployment && match_->phase() != Phase::Complete) {
        hud_.paused = !hud_.paused;
        hud_.menu.show(GameMenuPage::Root);
    }
    clear_input();
}

void Client::toggle(bool scores) {
    if (runtime_.console.open || runtime_.feedback.open() || match_->phase() == Phase::Complete ||
        match_->phase() == Phase::Deployment)
        return;
    if (scores) {
        hud_.scores = !hud_.scores;
        hud_.atlas = false;
    } else {
        hud_.atlas = !hud_.atlas;
        hud_.scores = false;
    }
    clear_input();
}

void Client::clear_input() {
    input_.clear();
    primary_tap_ = secondary_tap_ = ability_tap_ = false;
    class_taps_ = 0;
    match_->world().player_intent({.target = {}, .cancelled = true});
}

bool Client::poll() {
    auto &world = match_->world();
    input_.begin_frame();
    const auto &io = ImGui::GetIO();
    double dx = 0., dy = 0., wheel = 0.;
    SDL_Event event;
    while (runtime_.poll(event)) {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            quit_ = true;
            break;
        }
        if (input_.fast_forward_requested(event) && match_->phase() != Phase::Deployment &&
            match_->phase() != Phase::Complete)
            return true;
        if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED || event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            focused_ = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
            if (!focused_)
                clear_input();
        }
        const auto routing = runtime_.route_event(event, input_);
        if (routing != AppRuntime::EventRoute::Scene) {
            if (routing != AppRuntime::EventRoute::Consumed) {
                chat_.close();
                clear_input();
            }
            continue;
        }
        if (chat_.shortcut(event, input_, !captured() && world.possessed() && !io.WantTextInput)) {
            clear_input();
            continue;
        }
        if (input_.binding()) {
            const auto result = input_.rebind_event(event, saved_input_);
            if (result != RebindResult::Waiting) {
                if (result != RebindResult::Cancelled) {
                    input_ = saved_input_;
                    ensure_activate_binding();
                    if (result == RebindResult::Changed)
                        save_settings();
                }
                continue;
            }
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && focused_ && !io.WantTextInput) {
            const auto code = event.key.scancode;
            if (code == SDL_SCANCODE_ESCAPE || code == input_.binding(Action::Menu) ||
                code == input_.binding(Action::Pause))
                menu();
            else if (code == input_.binding(Action::Atlas))
                toggle(false);
            else if (code == input_.binding(Action::Council))
                toggle(true);
        }
        input_.event(event, captured() || io.WantTextInput);
        if (focused_ && event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT &&
            !io.WantCaptureMouse && (runtime_.console.open || (!captured() && match_->player_team() < 0))) {
            const auto spectator =
                spectator_view(world, overlays_.spectated, camera_, settings_.character_first_person,
                               aspect(), &motion_, alpha());
            const auto view = spectator ? spectator->camera : camera_.view(space(), aspect());
            overlays_.selected = pick_object(world, view, event.button.x, event.button.y, io.DisplaySize.x,
                                             io.DisplaySize.y, spectator ? spectator->hidden : Handle{});
            if (runtime_.console.open) {
                runtime_.console.select_target(world, overlays_.selected);
                runtime_.console.focus = true;
            }
        }
        if (captured() || input_.down(Action::HudCursor) ||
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
    }
    if (!captured() && !overlays_.spectated) {
        camera_.orbit(dx, dy, false, settings_.mouse_aim_sensitivity);
        camera_.zoom(.105 * wheel, 4.4);
    }
    if (dx != 0. || dy != 0.)
        controller_aim_ = false;
    return false;
}

void Client::sync_camera() {
    auto &world = match_->world();
    if (hold_death_camera(camera_, world, previous_body_, alpha())) return;
    overlays_.sync_spectator(world);
    if (const auto *actor = world.inspect(world.possessed())) {
        if (actor->handle != previous_body_) {
            camera_.focus(actor->position, 6.6);
            camera_.yaw = actor->yaw + pi;
            camera_.pitch = .34;
            if (settings_.character_first_person)
                camera_.toggle_first_person();
            previous_body_ = actor->handle;
            hall_camera_ = false;
        }
        camera_.set_mounted(actor->mount.phase != MountPhase::Foot);
        const auto pose = motion_.pose(world, actor->handle, alpha());
        const auto feet = pose ? pose->position : actor->position;
        const auto art = motion_.art(world, *actor, WeaponStyle::Blade, feet, alpha());
        const double eye = camera_.first_person ? CameraRig::eye_height : CameraRig::orbit_height;
        const double time = world.time() - (1 - alpha()) * limits::step;
        camera_.track(space(),
                      activity_camera_target(space(), *actor, feet, eye - sneak_crouch * art.crouch, time,
                                             camera_.first_person),
                      true);
    } else if (match_->fallen() && match_->released() && !hall_camera_) {
        const auto &room = field_.rooms[match_->player_team()];
        camera_.focus(room.release, 1.);
        camera_.yaw = room.yaw + pi;
        camera_.toggle_first_person();
        camera_.pitch = -.14;
        hall_camera_ = true;
    } else if (previous_body_ && !match_->fallen()) {
        overview();
        previous_body_ = {};
    }
}

void Client::fixed_step(bool emit_audio) {
    auto &world = match_->world();
    if (emit_audio)
        motion_.begin_step(world);
    match_->step();
    if (emit_audio)
        motion_.end_step(world);
    combat_.checkpoint(world);
    if (emit_audio)
        presentation_.step(audio_, *match_, motion_, camera_.view(space(), aspect()));
}

void Client::run_fast_forward() {
    clear_input();
    controller_aim_ = false;
    auto &world = match_->world();
    quit_ = !runtime_.fast_forward(input_, audio_, world, combat_, [&] {
        if (match_->phase() == Phase::Complete)
            return false;
        match_->step();
        return true;
    });
    accumulator_ = 0.;
    focused_ = (window_flags(runtime_.window()) & SDL_WINDOW_INPUT_FOCUS) != 0;
    motion_.clear();
    presentation_.reset(world);
    sync_camera();
}

void Client::advance(double elapsed) {
    auto &world = match_->world();
    const auto pad = runtime_.gamepad.sample(captured(), bool(world.possessed()), camera_.free);
    overlays_.controller = runtime_.gamepad.name();
    if (pad_connected_ && !pad.connected)
        clear_input();
    pad_connected_ = pad.connected;
    if (focused_ && pad.hit(Action::Menu) && !input_.binding() && !runtime_.feedback.open())
        menu();
    if (focused_ && pad.hit(Action::Atlas) && !input_.binding())
        toggle(false);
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
    const auto down = [&](Action a) {
        return active && (input_.down(a) || pad.down[static_cast<unsigned>(a)]);
    };
    const auto hit = [&](Action a) { return active && (input_.pressed(a) || pad.hit(a)); };
    const double x = active ? input_.down(Action::Right) - input_.down(Action::Left) + pad.x : 0.;
    const double z = active ? input_.down(Action::Forward) - input_.down(Action::Back) + pad.forward : 0.;
    if (active && !overlays_.spectated) {
        camera_.orbit(pad.look_x * elapsed * 230., pad.look_y * elapsed * 190., false,
                      settings_.controller_aim_sensitivity);
        camera_.zoom(pad.zoom * elapsed, 4.4);
    }
    if (hit(Action::Possess)) {
        if (world.possessed())
            match_->watch();
        else if (world.inspect(overlays_.selected))
            match_->take_control(overlays_.selected);
        overlays_.spectated = {};
        resume();
        return;
    }
    if (hit(Action::FirstPerson) && (world.possessed() || overlays_.spectated)) {
        if (world.possessed() && camera_.toggle_first_person())
            settings_.character_first_person = camera_.first_person;
        else if (overlays_.spectated)
            settings_.character_first_person = !settings_.character_first_person;
        save_settings();
    }
    if (const auto body = world.possessed()) {
        if (hit(Action::Mount))
            world.queue_player_mount(body);
        if (hit(Action::Jump))
            world.jump(body);
        if (hit(Action::Activate) && !match_->interact(body))
            world.interact_amenity(body);
        ability_tap_ |= hit(Action::Ability);
        secondary_tap_ |= hit(Action::Secondary);
        class_taps_ |= class_ability_taps(input_, pad);
    } else if (match_->player_team() < 0 && active) {
        if (hit(Action::Freecam) || hit(Action::Overview))
            overlays_.spectated = {};
        if (!overlays_.spectated) {
            if (hit(Action::Freecam))
                camera_.toggle_free(space(), aspect());
            if (camera_.free)
                fly_camera(camera_, space(), input_, pad, 33 * elapsed);
            else if (x || z) {
                const double speed = (down(Action::Sprint) ? 33. : 18.) * elapsed;
                camera_.move(space(), x * speed, 0., z * speed);
                camera_.track(space(), field_.terrain.surface(camera_.target));
            }
            if (hit(Action::Overview))
                overview();
        }
    }
    const bool mouse = active && !cursor && (relative || !ImGui::GetIO().WantCaptureMouse);
    const auto buttons = window_mouse(nullptr, nullptr);
    const bool primary = mouse && (buttons & SDL_BUTTON_LMASK);
    const bool secondary = down(Action::Secondary) || (mouse && (buttons & SDL_BUTTON_RMASK));
    if (!pad.connected || !active || primary || down(Action::Ability) || down(Action::Secondary))
        controller_aim_ = false;
    else if (pad.aiming())
        controller_aim_ = true;
    accumulator_ = std::min(.4, accumulator_ + elapsed * settings_.speed);
    const FrameStepBudget budget;
    for (unsigned i = 0; accumulator_ + 1e-12 >= limits::step && i < limits::max_catchup &&
                         match_->phase() != Phase::Complete;
         ++i) {
        if (budget.should_yield(i))
            break;
        if (const auto *actor = world.inspect(world.possessed()); actor && active) {
            const double yaw = camera_.yaw_at(space(), actor->position);
            world.player_intent(
                {.east = CameraRig::movement_east(yaw, x, z),
                 .north = CameraRig::movement_north(yaw, x, z),
                 .primary = primary || primary_tap_,
                 .ability = down(Action::Ability) || ability_tap_,
                 .target = {},
                 .facing_yaw = yaw + pi,
                 .facing = true,
                 .facing_pitch = camera_.aim_elevation(false),
                 .sprint = down(Action::Sprint),
                 .secondary = secondary || secondary_tap_,
                 .controller_aim = controller_aim_,
                 .extra_ability_taps = class_taps_,
                 .swim_vertical = double(down(Action::Jump) || down(Action::Rise)) - down(Action::Descend),
                 .blade_parallax = character_aim::parallax(camera_,world)});
        }
        fixed_step(true);
        primary_tap_ = secondary_tap_ = ability_tap_ = false;
        class_taps_ = 0;
        accumulator_ -= limits::step;
    }
    sync_camera();
    const auto *actor = world.inspect(world.possessed());
    const double zoom = actor && actor->weapon.phase == WeaponPhase::Draw && secondary ? 1. : 0.;
    camera_.aim_zoom = std::lerp(camera_.aim_zoom, zoom, 1 - std::exp(-16 * elapsed));
}

Request Client::draw(const Camera *override, bool only_scene, unsigned audio_frames) {
    auto &world = match_->world();
    camera_.collision_distance = 1000.;
    if (world.possessed() && !camera_.first_person && !override)
        camera_.collision_distance =
            world.camera_clearance(camera_.target, camera_.view(space(), aspect()).position);
    const auto close = world.possessed() && !override
                           ? camera_.obstructed_character_view(space(), aspect(), false)
                           : std::nullopt;
    overlays_.sync_spectator(world);
    const auto spectator = spectator_view(world, overlays_.spectated, camera_,
                                          settings_.character_first_person, aspect(), &motion_, alpha());
    const auto view = override    ? *override
                      : spectator ? spectator->camera
                      : close     ? *close
                                  : character_aim::view(camera_,world,aspect());
    const bool eye =
        !override && (spectator ? spectator->first_person : camera_.first_person || close.has_value());
    const auto hidden = !override && spectator ? spectator->hidden : eye ? world.possessed() : Handle{};
    renderer_.draw(world, view, width_, height_, settings_.graphics.scene, hidden, &motion_, alpha(), eye, {},
                   match_->player_team(), presentation_.visuals(*match_, field_, view, alpha()));
    if (only_scene) {
        ImGui::EndFrame();
        return {};
    }
    overlays_.menu = hud_.paused || hud_.atlas || hud_.scores || match_->phase() == Phase::Deployment ||
                     match_->phase() == Phase::Complete || match_->fallen();
    overlays_.fallen = match_->fallen();
    draw_world_overlays(overlays_, world, view, runtime_.icons, settings_, runtime_.console.open, &motion_,
                        alpha(), match_->player_team(), &input_, false,
                        spectator && !override ? &*spectator : nullptr, {}, &runtime_);
    const auto graphics = settings_.graphics;
    Request request;
    if (!runtime_.console.open)
        request = draw_hud(hud_, settings_, *match_, field_, input_, runtime_);
    if (settings_.graphics != graphics)
        runtime_.set_presentation(settings_.graphics, diagnostic_, no_vsync_);
    if (settings_.show_fps && !diagnostic_)
        draw_fps(runtime_.frame_readout_ms(),0,&runtime_.content_ui());
    chat_.draw_content(runtime_.content_ui(), world, input_, match_->player_team(), !paused() && !hud_.atlas && !hud_.scores && focused_);
    const auto command = draw_console(overlays_, world, settings_, runtime_.console, policy_);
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
    runtime_.draw_feedback(title, settings_.ui_scale, [&] {
        auto data = feedback_battle(world, view, renderer_.stats(), audio_.stats(), overlays_.selected);
        data["settings"] = feedback_settings(settings_, input_);
        data["cinderlock"] = {{"score", match_->score().totals}, {"team", match_->player_team()}};
        return data;
    });
    audio_.master = settings_.master;
    audio_.effects = settings_.effects;
    audio_.ambience = settings_.ambience;
    audio_.music = settings_.music;
    audio_.muted = settings_.mute;
    hud_.menu.sounds.play(audio_);
    audio_.pump(world, view, presentation_.sources(audio_, *match_, field_, motion_, view, alpha(), paused()),
                audio_frames);
    return request;
}

void Client::ensure_activate_binding() {
    if (input_.binding(Action::Activate) == SDL_SCANCODE_UNKNOWN)
        for (const auto fallback : {SDL_SCANCODE_B, SDL_SCANCODE_J, SDL_SCANCODE_L})
            if (!input_.uses_key(fallback)) {
                input_.set_binding(Action::Activate, fallback);
                break;
            }
}

void Client::save_settings() {
    if (!diagnostic_) {
        runtime_.remember_window_settings(settings_);
        settings_.save(user_ / "settings.json", saved_input_);
    }
}

void Client::apply(const Request &request) {
    if (request.roster) {
        if (match_->phase() == Phase::Deployment)
            reset();
        else
            match_->world().set_spawn_rosters(settings_.spawn_rosters(catalog_.factions));
    }
    if (request.combat_ai)
        configure_combat();
    if (request.settings)
        save_settings();
    if (request.join >= 0) {
        if (match_->join(request.join, hud_.role)) {
            hud_.deployment_error.clear();
            resume();
        } else {
            hud_.deployment_error = "That class has no living soldier available.";
        }
    }
    if (request.watch) {
        overlays_.spectated = {};
        match_->watch();
        resume();
    }
    if (request.resume)
        resume();
    if (request.release && match_->release_to_hall())
        sync_camera();
    if (request.restart)
        reset();
    title_ |= request.title;
}

void Client::write_report(const fs::path &output, Json files) {
    fs::create_directories(output);
    Json placements = Json::array();
    std::map<std::string, unsigned> ordinals;
    for (const auto &p : field_.props) {
        const auto station = space().fermi(p.position);
        const bool dynamic = p.name.starts_with("dynamic.");
        const bool indexed = p.name.starts_with("prop.") || dynamic;
        const auto stable =
            indexed ? p.name : p.visual + ".placement." + std::to_string(++ordinals[p.visual]);
        placements.push_back(
            {{"id", stable},
             {"recipe_id", p.visual},
             {"label", p.name},
             {"native_fermi", {station[0], station[1], station[2]}},
             {"yaw", p.yaw},
             {"scale", p.scale},
             {"source_ids", dynamic   ? Json::array({"src.trinity-sql", p.name})
                            : indexed ? Json::array({"src.client-12.1.5.70961", p.name})
                                      : Json::array({"src.client-12.1.5.70961", "src.trinity-sql"})},
             {"source_input", indexed ? "src/modes/cinderlock/detail_placements.inc"
                                      : "src/modes/cinderlock/battlefield.cpp"},
             {"copyright_sensitive", true},
             {"distribution_review_required", true},
             {"consumers",
              {"src/modes/cinderlock/client.cpp", "src/world/objects.cpp", "src/view/renderer.cpp"}},
             {"replacement", "Replace this indexed fixture or generated recipe placement and its native "
                             "collision/support together; regenerate authoring and recheck its approach."}});
    }
    std::ofstream(output / "placement-manifest.json")
        << Json{{"schema", 1}, {"build", "12.1.5.70961"}, {"placements", std::move(placements)}}.dump()
        << '\n';
    std::ofstream stream(output / "session.json");
    const auto &stats = match_->stats();
    const auto &world = match_->world();
    stream << Json{{"mode", session_id},
                   {"ticks", match_->now()},
                   {"score", match_->score().totals},
                   {"complete", match_->score().complete},
                   {"winner", match_->score().winner},
                   {"departures", stats.departures},
                   {"berth_arrivals", stats.berth_arrivals},
                   {"owned_arrivals", stats.owned_arrivals},
                   {"throws", stats.throws},
                   {"hall_exits", stats.escapes},
                   {"escort_contacts", stats.bot_escorts},
                   {"respawns", stats.respawns},
                   {"pickups", stats.pickups},
                   {"death_swings", stats.death_swings},
                   {"path_failures", world.stats().path_failures},
                   {"combat_ai", combat_.report(world)},
                   {"audio_device", audio_.stats().driver},
                   {"audio_cues", audio_.stats().cues},
                   {"audio_samples", audio_.stats().samples},
                   {"gpu", renderer_.stats().gpu},
                   {"rendered_files", std::move(files)}}
                  .dump(2)
           << '\n';
    if (!stream)
        throw std::runtime_error("Could not write Cinderlock session receipt.");
}

void Client::capture(const fs::path &output) {
    fs::create_directories(output);
    // Filtered capture sets may construct several cameras before their first
    // selected shot calls begin(). Establish the actual lens aspect first.
    drawable_size(runtime_.window(), &width_, &height_);
    width_ = std::max(1, width_);
    height_ = std::max(1, height_);
    Json files = Json::array(), views = Json::array();
    const bool view_only = std::getenv("CURVED_CINDERLOCK_VIEW_ONLY") != nullptr;
    const std::string capture_set =
        std::getenv("CURVED_CINDERLOCK_CAPTURE_SET") ? std::getenv("CURVED_CINDERLOCK_CAPTURE_SET") : "";
    const auto shot = [&](std::string_view name, std::optional<Camera> view = {}, bool overlay = false,
                          unsigned samples = 0) {
        if (!capture_set.empty()) {
            bool selected = false;
            std::size_t at = 0;
            while (at <= capture_set.size()) {
                const auto end = capture_set.find(',', at);
                const auto token = capture_set.substr(at, end - at);
                selected |= !token.empty() && name.starts_with(token);
                if (end == std::string::npos)
                    break;
                at = end + 1;
            }
            if (!selected)
                return;
        }
        if (overlay) {
            begin();
            draw(view ? &*view : nullptr);
            runtime_.swap();
        }
        begin();
        draw(view ? &*view : nullptr, !overlay, samples);
        const auto file = std::string(name) + ".bmp";
        Renderer::screenshot(output / file, width_, height_);
        runtime_.swap();
        files.push_back(file);
        if (view) {
            const auto eye = space().fermi(view->position);
            views.push_back({{"file", file}, {"native_eye", {eye[0], eye[1], eye[2]}}});
        }
    };
    const auto src = [&](double x, double y, double z) {
        const auto p = source_station(x, y);
        return space().from_fermi(p[0], p[1], source_height(z));
    };
    Json source_camera_checks = Json::array();
    const auto source_view = [&](std::array<double, 3> eye, std::array<double, 3> target) {
        const auto view =
            from_eye(space(), src(eye[0], eye[1], eye[2]), src(target[0], target[1], target[2]), aspect());
        const double x = target[1] - eye[1], y = eye[0] - target[0], length = std::hypot(x, y);
        const auto center = CameraRig::project(src(target[0], target[1], target[2]), view, width_, height_);
        const auto right = CameraRig::project(
            src(target[0] + x * 5. / length, target[1] + y * 5. / length, target[2]), view, width_, height_);
        const auto axes = space().frame(view.position);
        const auto components = [&](h3::Vec p) {
            return std::array{space().dot(p, axes.east), space().dot(p, axes.up), space().dot(p, axes.north)};
        };
        const auto r = components(view.right), u = components(view.up), f = components(view.forward);
        const double determinant = r[0] * (u[1] * f[2] - u[2] * f[1]) - r[1] * (u[0] * f[2] - u[2] * f[0]) +
                                   r[2] * (u[0] * f[1] - u[1] * f[0]);
        if (determinant > -.999999)
            throw std::runtime_error("A reflected source camera cannot qualify world chirality.");
        if (!center.visible || !right.visible || right.x <= center.x)
            throw std::runtime_error("Source-view right-axis registration failed.");
        source_camera_checks.push_back({{"source_eye", eye},
                                        {"source_target", target},
                                        {"vertical_fov_degrees", 60.},
                                        {"projection_pixels", {width_, height_}},
                                        {"aspect", view.aspect},
                                        {"native_camera_frame_determinant", determinant},
                                        {"source_right_moves_image_right", right.x > center.x},
                                        {"target_x", center.x},
                                        {"right_marker_x", right.x}});
        return view;
    };
    const auto preset_view = [&](std::array<double, 3> target, double distance, double yaw, double pitch) {
        return source_view({target[0] + distance * std::cos(pitch) * std::cos(yaw),
                            target[1] + distance * std::cos(pitch) * std::sin(yaw),
                            target[2] + distance * std::sin(pitch)},
                           target);
    };
    const auto advance = [&](Tick count) {
        for (Tick i = 0; i < count && match_->phase() != Phase::Complete; ++i)
            fixed_step(false);
        motion_.clear();
        sync_camera();
    };
    audio_.capture(true);
    write_placement_audit(output, field_, match_->world());
    shot("01-deployment", {}, true, 1200);
    if (!match_->join(0, 0))
        throw std::runtime_error("Cinderlock diagnostic could not join the roster.");
    auto &world = match_->world();
    world.ai = false;
    world.combat = false;
    sync_camera();
    shot("02-preparation", {}, true);
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &room = field_.rooms[team];
        shot(team ? "gate-ochre-closed" : "gate-verdigris-closed",
             from_eye(space(), space().offset(room.gate, 0., 2.1, -6., room.yaw),
                      space().offset(room.gate, 0., 2.1, 0., room.yaw), aspect()));
    }
    advance(Rules::prepare);
    shot("03-gates-open", {}, true, 2400);
    advance(seconds(4));
    const auto body = world.possessed();
    const auto cart = match_->carts()[0].pose;
    if (!world.teleport(body, field_.terrain.surface(space().offset(cart.point, 2.7, 0., -2., cart.yaw))))
        throw std::runtime_error("Diagnostic could not approach a source-aligned cart.");
    advance(seconds(3));
    shot("04-cart-control",
         from_eye(space(), space().offset(world.inspect(body)->position, 0., 3.2, 0.),
                  space().offset(match_->carts()[0].pose.point, 0., .6, 0.), aspect()),
         true, 4800);
    const auto fork = space().offset(field_.points[0], 1.3, 0., 0.);
    if (!world.teleport(body, field_.terrain.surface(fork)) || !match_->interact(body))
        throw std::runtime_error("Diagnostic could not operate the northern points.");
    advance(25);
    shot("05-switch-channel", source_view({837., 313., 354.}, {845.55, 307.55, 349.}), true, 2400);
    advance(Rules::points_cast);
    hud_.atlas = true;
    shot("06-survey-route-map", {}, true);
    hud_.atlas = false;
    match_->watch();
    shot("07-shaft-ground", source_view({716., 223., 324.}, {748., 195., 352.}));
    shot("08-shaft-upper-rails", source_view({736., 232., 350.}, {748., 195., 403.}));
    for (std::size_t team = 0; team < team_count; ++team) {
        const auto &room = field_.rooms[team];
        shot(team ? "10-ochre-room" : "09-verdigris-room",
             from_eye(space(), space().offset(room.floor, -3., 2.1, -9., room.yaw),
                      space().offset(room.floor, 2., 1.7, 10., room.yaw), aspect()));
        shot(team ? "12-ochre-rear-furniture" : "11-verdigris-rear-furniture",
             from_eye(space(), space().offset(room.floor, 4., 2.1, 7., room.yaw),
                      space().offset(room.floor, -2., 1.4, -11., room.yaw), aspect()));
    }
    shot("13-troll-facade", source_view({790., 492., 363.}, {770., 548., 368.}));
    shot("detail-troll-frieze", source_view({779., 541., 368.}, {771.3, 560.2, 367.}));
    shot("detail-shaft-grate", source_view({727., 215., 325.}, {748., 195., 328.}));
    shot("14-crystal-depot", source_view({864., 45., 366.5}, {912., 23., 371.}));
    shot("15-lava-bowl", source_view({628., 104., 306.}, {569., 89., 290.5}), true, 4800);
    shot("16-lava-restoration", source_view({620., 106., 298.5}, {613.9, 119.4, 296.}));
    shot("17-waterfall-depot", source_view({587., 346., 351.}, {550., 350., 350.}));
    shot("18-behind-waterfall", source_view({541., 373., 349.}, {539., 397., 347.}));
    shot("flora-waterfall-wide", source_view({552., 346., 373.}, {509., 374., 390.}));
    shot("flora-western-curtain", source_view({506., 383., 374.}, {480., 394., 382.}));
    shot("flora-upper-moss", source_view({552., 330., 408.}, {551., 316., 420.}));
    shot("19-water-bridges", source_view({850., 354., 353.}, {831., 407., 346.}));
    shot("20-northern-pickup", source_view({802., 283., 357.}, {789.7, 282.3, 356.8}));
    shot("21-eastern-pickup", source_view({822., 48., 370.}, {810.2, 36.4, 369.8}));
    constexpr std::array passage_views{"covered-verdigris-approach", "covered-verdigris-second",
                                       "covered-ochre-approach", "covered-ochre-second"};
    std::array<Camera, 4> passage_cameras{};
    for (std::size_t i = 0; i < covered_routes.size(); ++i) {
        const auto &route = covered_routes[i];
        const auto entrance = src(route.entrance[0], route.entrance[1], route.entrance[2]);
        const auto exit = src(route.exit[0], route.exit[1], route.exit[2]);
        const auto a = world.walking_surface(entrance, entrance, .53),
                   b = world.walking_surface(exit, exit, .53);
        if (!a || !b)
            throw std::runtime_error("A diagnostic start passage has no supported camera floor.");
        passage_cameras[i] = from_eye(space(), space().offset(*a, 0., 1.55, 0.),
                                     space().offset(*b, 0., 1.55, 0.), aspect());
    }
    const auto underwater_camera = source_view({821.731, 385.805, 330.}, {830., 389., 330.});
    const bool terrain_only = std::getenv("CURVED_CINDERLOCK_HIDE_SCENERY") != nullptr;
    std::vector<Handle> hidden_scenery;
    if (terrain_only) {
        for (const auto &object : world.objects()) {
            if (!object.enabled) continue;
            const auto p = space().fermi(object.position);
            const auto near = [&](const Camera &camera) {
                const auto q = space().fermi(camera.position);
                return std::hypot(p[0] - q[0], p[1] - q[1]) < 35. && std::abs(p[2] - q[2]) < 30.;
            };
            if (near(underwater_camera) || std::ranges::any_of(passage_cameras, near))
                hidden_scenery.push_back(object.handle);
        }
        for (const auto handle : hidden_scenery) world.set_prop_enabled(handle, false);
    }
    for (std::size_t i = 0; i < passage_cameras.size(); ++i)
        shot(terrain_only ? std::string("terrain-only-") + passage_views[i] : passage_views[i], passage_cameras[i]);
    shot(terrain_only ? "terrain-only-under-water-bridge" : "under-water-bridge", underwater_camera);
    for (const auto handle : hidden_scenery) world.set_prop_enabled(handle, true);
    shot("upper-rock-above-approach", source_view({837., 173., 352.}, {845., 177., 340.}));
    constexpr std::array sector_views{
        std::array{std::array{976., 315., 359.}, std::array{1007., 319., 370.}},
        std::array{std::array{924., 35., 372.}, std::array{940., -5., 382.}},
        std::array{std::array{805., 52., 373.}, std::array{794., 28., 381.}},
        std::array{std::array{584., 69., 298.}, std::array{547., 54., 306.}},
        std::array{std::array{514., 373., 350.}, std::array{486., 378., 362.}},
        std::array{std::array{745., 518., 364.}, std::array{729., 547., 377.}},
        std::array{std::array{620., 249., 332.}, std::array{603., 250., 337.}},
        std::array{std::array{1005., 448., 359.}, std::array{1048., 491., 377.}}};
    constexpr std::array sector_names{"north",     "northeast", "east",  "southeast",
                                      "southwest", "west",      "south", "northwest"};
    for (std::size_t i = 0; i < sector_views.size(); ++i) {
        shot("perimeter-" + std::to_string(i + 1), source_view(sector_views[i][0], sector_views[i][1]));
        if (!views.empty() && views.back()["file"] == "perimeter-" + std::to_string(i + 1) + ".bmp") {
            views.back()["coverage_sector"] = sector_names[i];
            views.back()["source_eye"] = sector_views[i][0];
            views.back()["source_target"] = sector_views[i][1];
        }
    }
    for (auto id : field_.roof)
        world.set_prop_enabled(world.objects()[id].handle, false);
    renderer_.set_terrain_cut(source_height(348.));
    shot("plan-center", preset_view({748., 195., 331.}, 165., 2.7, 1.15));
    renderer_.set_terrain_cut(source_height(365.));
    shot("plan-bridges", preset_view({843., 330., 348.}, 190., .2, 1.1));
    renderer_.set_terrain_cut(source_height(372.));
    shot("plan-troll", preset_view({780., 499., 359.}, 130., 1.3, 1.05));
    renderer_.set_terrain_cut(source_height(378.));
    shot("plan-diamond", preset_view({896., 25., 368.}, 170., 2.5, 1.1));
    renderer_.set_terrain_cut(source_height(325.));
    shot("plan-lava", preset_view({590., 80., 300.}, 170., 2., 1.1));
    renderer_.set_terrain_cut(source_height(363.));
    shot("plan-waterfall", preset_view({570., 340., 347.}, 170., 2.9, 1.1));
    renderer_.set_terrain_cut(source_height(290.));
    shot("underfloor-extension", preset_view({750., 200., 160.}, 280., .3, .5));
    shot("detail-underfloor-ribs", source_view({915., 210., 170.}, {750., 195., 170.}));
    renderer_.set_terrain_cut(source_height(378.));
    const auto eye = space().from_fermi(-130., -100., 1080.);
    const auto axes = space().frame(eye);
    Camera plan{eye, axes.east, axes.north * -1., axes.up * -1., .70, aspect(), space()};
    plan.far_distance = 2200.;
    shot("22-north-up-cutaway", plan);
    renderer_.set_terrain_cut(std::nullopt);
    write_placement_audit(output, field_, match_->world(), &plan, width_, height_);
    for (auto id : field_.roof)
        world.set_prop_enabled(world.objects()[id].handle, true);
    std::ofstream(output / "views.json") << Json{{"source_build", "12.1.5.70961"},
                                                 {"source_queue", "Retail normal 10v10"},
                                                 {"view_only", view_only},
                                                 {"source_camera_checks", source_camera_checks},
                                                 {"views", views}}
                                                .dump(2)
                                         << '\n';
    if (!view_only) {
        match_->world().set_fast_forward(true);
        world.ai = true;
        world.combat = true;
        advance(seconds(180));
        world.set_fast_forward(false);
        shot("23-bounded-match", source_view({721., 224., 329.}, {750., 195., 332.}), true, 4800);
        world.set_fast_forward(true);
        advance(seconds(900));
        world.set_fast_forward(false);
        if (match_->phase() == Phase::Complete)
            shot("24-completed-result", {}, true, 4800);
    }
    audio_.write_capture(output);
    write_report(output, std::move(files));
    if (!view_only && match_->phase() == Phase::Complete) {
        const auto old_epoch = match_->world().epoch();
        const auto final_score = match_->score().totals;
        const auto winner = match_->score().winner;
        apply(Request{.restart = true});
        shot("25-new-match", {}, true);
        const bool clean = match_->world().epoch() != old_epoch && match_->phase() == Phase::Deployment &&
                           match_->score().totals == std::array{0, 0} && match_->world().population() == 20;
        std::ofstream(output / "lifecycle.json") << Json{{"natural_bot_completion", true},
                                                         {"score", final_score},
                                                         {"winner", winner},
                                                         {"new_match_request", "shared HUD Request::restart"},
                                                         {"new_match_clean", clean},
                                                         {"result_frame", "24-completed-result.bmp"},
                                                         {"new_match_frame", "25-new-match.bmp"}}
                                                        .dump(2)
                                                 << '\n';
        if (!clean)
            throw std::runtime_error("Cinderlock New match did not reset the native world.");
    }
    combat_.finish();
    runtime_.team_chat.finish();
}

} // namespace

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &user,
                     const fs::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &adaptive, bool capture, const std::string &rules_id) {
    auto catalog = load_catalog(assets, user, assets / "cinderlock", scenario);
    select_match_rules(catalog, rules_id, "cinderlock:works");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    Client client(runtime, catalog, field, assets, user, no_vsync, adaptive, capture);
    if (capture) {
        client.capture(output);
        return false;
    }
    return client.run(output);
}

} // namespace curved::cinderlock
