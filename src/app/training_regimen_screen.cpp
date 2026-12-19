#include "app/training_regimen_screen.hpp"
#include "app/training_dashboard.hpp"
#include "ai/combat_models.hpp"
#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "app/training_regimen.hpp"
#include "sim/world.hpp"
#include "ui/menu_palette.hpp"
#include "ui/content_interface.hpp"
#include "view/camera.hpp"
#include "view/renderer.hpp"
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iterator>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <nlohmann/json.hpp>

namespace curved {
namespace {
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;
namespace fs = std::filesystem;

CombatModelId regimen_model(const Settings &settings) {
    if (!settings.combat_ai_model.field && combat_ai::autonomous_family(settings.combat_ai_model.weights))
        return settings.combat_ai_model;
    return {combat_ai::WeightSet::AutonomousComplex, {}};
}

void write_status(const fs::path &path, const Json &status) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path);
    file << status.dump(2) << '\n';
    file.close();
    if (!file) throw std::runtime_error("Could not write training receipt " + path.string());
}

class TrainingView {
  public:
    void clear() { renderer_.reset(); watched_ = {}; ready_ = false; }
    void next() { ++selection_; watched_ = {}; free_ = false; ready_ = false; }
    bool free() const { return free_; }

    void toggle_free(World &world, double aspect, int side) {
        synchronize(world, aspect, side);
        camera_.toggle_free(world.terrain().space(), aspect);
        free_ = camera_.free;
        if (!free_) watched_ = {};
    }

    void update(World &world, const Input &input, const PadFrame &pad, double elapsed,
                double dx, double dy, double wheel, const Settings &settings, double aspect, int side) {
        synchronize(world, aspect, side);
        camera_.orbit(dx, dy, false, settings.mouse_aim_sensitivity);
        camera_.zoom(wheel * .15 + pad.zoom * elapsed, 4.);
        camera_.orbit(pad.look_x * elapsed * 220, pad.look_y * elapsed * 190, false, settings.controller_aim_sensitivity);
        if (free_) fly_camera(camera_, world.terrain().space(), input, pad, 33 * elapsed);
    }

    Camera view(World &world, double aspect, int side) {
        synchronize(world, aspect, side);
        return camera_.view(world.terrain().space(), aspect);
    }

    void draw(World &world, const SceneQuality &quality, int width, int height, int side) {
        if (!renderer_) renderer_ = std::make_unique<Renderer>(world.catalog(), world.terrain());
        renderer_->draw(world, view(world, double(width) / std::max(1, height), side), width, height, quality);
    }
  private:
    void synchronize(World &world, double aspect, int side) {
        if (!ready_) {
            camera_ = {};
            camera_.map_radius = world.terrain().recipe().radius;
        }
        if (!world.inspect(watched_)) {
            std::vector<Handle> team;
            for (auto handle : world.actors()) {
                const auto *body = world.inspect(handle);
                if (body && body->faction == side && world.autonomous_policy(handle)) team.push_back(handle);
            }
            if (team.empty()) team = world.actors();
            if (!team.empty()) watched_ = team[selection_ % team.size()];
            if (const auto *body = world.inspect(watched_); body && (!ready_ || !free_)) camera_.focus(body->position, 20.);
        }
        if (!ready_ && free_) camera_.toggle_free(world.terrain().space(), aspect);
        if (!free_)
            if (const auto *body = world.inspect(world.combat_control_body(watched_).body))
                camera_.track(world.terrain().space(), body->position);
        ready_ = true;
    }
    std::unique_ptr<Renderer> renderer_;
    CameraRig camera_;
    Handle watched_{};
    std::size_t selection_ = 0;
    bool free_ = false, ready_ = false;
};

void push_key(SDL_Scancode key, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = key;
    event.key.down = down;
    if (!SDL_PushEvent(&event)) throw std::runtime_error(SDL_GetError());
}
void push_shortcut(SDL_Scancode key) {
    push_key(key, true); push_key(key, false);
}
} // namespace

ModeExit play_training_regimen(AppRuntime &runtime, const fs::path &assets, const fs::path &profile,
                               bool no_vsync, const fs::path &diagnostic_output, TrainingRegimenOptions options, bool start_fast) {
    const bool diagnostic = !diagnostic_output.empty();
    Settings settings;
    Input input;
    settings.load(profile / "settings.json", input);
    const auto model = regimen_model(settings);
    runtime.combat_models.use_profile(assets, profile);
    const auto *entry = runtime.combat_models.find(model);
    const auto model_label = model.copy.empty() || !entry ? combat_model_name(model.weights) : entry->name;
    runtime.set_presentation(settings.graphics, diagnostic, no_vsync);
    const auto diagnostic_lesson=options.diagnostic_lesson.value_or(TrainingLesson::SkillCombat);
    const double preview_seconds=diagnostic_lesson==TrainingLesson::SkillCombat?.8:
        diagnostic_lesson==TrainingLesson::SkillWater?9.:4.;
    const unsigned diagnostic_cap=diagnostic_lesson==TrainingLesson::SkillCombat?120:
        diagnostic_lesson==TrainingLesson::SkillWater?900:600;
    TrainingRegimen regimen(assets, profile, model, diagnostic ? diagnostic_cap : 0u,options);
    TrainingView scene;
    bool speed_changed = true, refresh_panel = true;
    regimen.before_episode_change = [&] { scene.clear(); speed_changed = true; refresh_panel = true; };
    bool fast = start_fast && !diagnostic, paused = false, leaving = false, quit = false;
    unsigned toggles = 0, diagnostic_phase = 0, watch_frames = 0;
    unsigned freecam_toggles = 0;
    h3::Vec freecam_start{};
    double freecam_metres = 0;
    bool freecam_preserved = false, freecam_while_paused = false;
    std::uint64_t freecam_pause_tick = 0;
    std::uint64_t advanced_steps = 0, return_step = 0;
    auto panel = regimen.status();
    TrainingDashboard dashboard;
    const auto start_cycle = panel.at("current").at("cycle").get<std::uint64_t>();
    auto last = Clock::now(), next_draw = last, next_status = last;
    const auto diagnostic_deadline = last + std::chrono::minutes(12);
    double accumulator = 0;
    const auto toggle = [&] {
        fast = !fast; paused = false; ++toggles;
        if (fast) scene.clear();
        else return_step = advanced_steps;
        speed_changed = true;
        accumulator = 0; last = next_draw = next_status = Clock::now();
    };
    const auto fast_key = input.binding(Action::FastForward);
    const auto free_key = input.binding(Action::Freecam);
    const std::string shortcut = SDL_GetScancodeName(fast_key);
    const std::string free_shortcut = SDL_GetScancodeName(free_key);
    const auto camera_side = [&] { return panel.at("current").at("side").get<int>(); };
    const auto advance = [&] {
        if (speed_changed) { regimen.world().set_fast_forward(fast); speed_changed = false; }
        regimen.step(); ++advanced_steps;
    };
    while (!leaving && !quit) {
        input.begin_frame();
        double dx = 0, dy = 0, wheel = 0;
        SDL_Event event;
        while (runtime.poll(event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) { quit = true; break; }
            if (runtime.route_event(event, input) != AppRuntime::EventRoute::Scene || runtime.console.open || runtime.feedback.open()) {
                input.clear(); continue;
            }
            const auto &io = ImGui::GetIO();
            input.event(event, fast || io.WantTextInput);
            if (!io.WantTextInput && input.fast_forward_requested(event)) toggle();
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode == SDL_SCANCODE_ESCAPE) leaving = true;
            if (!fast && !io.WantCaptureMouse) {
                if (event.type == SDL_EVENT_MOUSE_MOTION && (event.motion.state & SDL_BUTTON_RMASK)) {
                    dx += event.motion.xrel; dy += event.motion.yrel;
                }
                if (event.type == SDL_EVENT_MOUSE_WHEEL) wheel += event.wheel.y;
            }
        }
        if (quit || leaving) break;
        regimen.observe_playback(paused);
        const auto now = Clock::now();
        if (diagnostic && now > diagnostic_deadline) throw std::runtime_error("Training loop diagnostic did not return to rendered play in time");
        const double wall_elapsed = std::chrono::duration<double>(now - last).count();
        accumulator = paused || fast ? 0. : std::min(.2, accumulator + wall_elapsed);
        last = now;
        int width = 1, height = 1;
        const bool drawable = drawable_size(runtime.window(), &width, &height) && width > 0 && height > 0;
        const double aspect = double(std::max(1, width)) / std::max(1, height);
        const bool camera_captured = fast || runtime.console.open || runtime.feedback.open() ||
            ImGui::GetIO().WantTextInput || (!diagnostic && !(window_flags(runtime.window()) & SDL_WINDOW_INPUT_FOCUS));
        if (camera_captured) input.clear();
        const auto pad = runtime.gamepad.sample(camera_captured, false, scene.free());
        if (!fast && drawable) {
            if (input.pressed(Action::Freecam) || pad.hit(Action::Freecam)) {
                scene.toggle_free(regimen.world(), aspect, camera_side()); ++freecam_toggles;
            }
            scene.update(regimen.world(), input, pad, std::clamp(wall_elapsed, 0., .1),
                         camera_captured ? 0. : dx, camera_captured ? 0. : dy, camera_captured ? 0. : wheel,
                         settings, aspect, camera_side());
        }
        if (!paused) {
            if (fast) {
                const auto deadline = now + std::chrono::milliseconds(12);
                do { advance(); } while (Clock::now() < deadline);
            } else {
                while (accumulator >= limits::step) {
                    advance(); accumulator -= limits::step;
                }
            }
        }
        if (refresh_panel || now >= next_status) {
            panel = regimen.status();
            dashboard.observe(panel,now);
            refresh_panel = false;
            next_status = now + std::chrono::milliseconds(250);
        }
        if (now < next_draw) { if (!fast) SDL_Delay(2); continue; }
        if (!diagnostic && (window_flags(runtime.window()) & SDL_WINDOW_MINIMIZED)) {
            if (!fast) SDL_Delay(12);
            continue;
        }
        if (!drawable) { if (!fast) SDL_Delay(12); continue; }
        next_draw = now + std::chrono::milliseconds(fast ? 250 : 16);
        const auto &current = panel.at("current");
        const auto &progress = panel.at("progress");
        if (!fast) scene.draw(regimen.world(), settings.graphics.scene, width, height, current.at("side").get<int>());
        else { glViewport(0, 0, width, height); glClearColor(.04f, .07f, .12f, 1.f); glClear(GL_COLOR_BUFFER_BIT); }
        runtime.new_frame(); ImGui::NewFrame(); apply_menu_palette();
        const auto observe_training = [&] {
            Json classes=Json::object();
            for(const auto &[id,kit]:regimen.world().catalog().units)classes[id]=kit.name;
            Json bindings=Json::object();
            for(const auto &[name,action]:std::array<std::pair<const char *,Action>,10>{{
                {"fast",Action::FastForward},{"free",Action::Freecam},{"forward",Action::Forward},{"back",Action::Back},
                {"left",Action::Left},{"right",Action::Right},{"rise",Action::Rise},{"descend",Action::Descend},
                {"sprint",Action::Sprint},{"secondary",Action::Secondary}}})bindings[name]=SDL_GetScancodeName(input.binding(action));
            return Json{{"capabilities",Json::array({"training.fast","training.pause","training.next","training.camera","training.leave"})},
                {"panel",panel},{"trends",dashboard.snapshot()},{"classes",std::move(classes)},
                {"model_label",model_label},{"model_family",combat_ai::combat_model(model.weights).name},{"model_copy",model.copy},
                {"test_cell",options.test_cell},{"fast",fast},{"paused",paused},{"free",scene.free()},{"bindings",std::move(bindings)},
                {"lessons",{{"combat",training_lesson_name(TrainingLesson::SkillCombat)},{"navigation",training_lesson_name(TrainingLesson::SkillNavigation)},
                    {"riding",training_lesson_name(TrainingLesson::SkillRiding)},{"water",training_lesson_name(TrainingLesson::SkillWater)}}}};
        };
        const auto admit_training = [&](const Json &request) {
            const auto type=request.at("type").get<std::string>();
            if(type=="training.fast")toggle();
            else if(type=="training.pause") {
                paused=!paused;fast=false;speed_changed=true;if(paused)regimen.save();
                accumulator=0;last=next_draw=Clock::now();
            } else if(type=="training.next" && !fast)scene.next();
            else if(type=="training.camera" && !fast) {scene.toggle_free(regimen.world(),aspect,camera_side());++freecam_toggles;}
            else if(type=="training.leave")leaving=true;
            else return Json{{"accepted",false},{"message","Training control is unavailable"}};
            return Json{{"accepted",true},{"message",""}};
        };
        runtime.content_ui().widgets("training","training",observe_training,admit_training);
        const auto console = runtime.console.draw(nullptr, {}, {.destinations = runtime.destinations});
        quit |= console.quit;
        if (!console.destination.empty()) { runtime.travel_request = console.destination; leaving = true; }
        runtime.draw_feedback("Autonomous training", 1.f, [&] { return panel; });
        ImGui::Render(); runtime.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (diagnostic && diagnostic_phase == 0 && ++watch_frames >= 3 && regimen.world().time()>=preview_seconds) {
            fs::create_directories(diagnostic_output);
            Renderer::screenshot(diagnostic_output / "watch.bmp", width, height);
            freecam_start = scene.view(regimen.world(), aspect, camera_side()).position;
            paused = true; speed_changed = true; accumulator = 0;
            regimen.save(); freecam_pause_tick = regimen.world().stats().ticks;
            push_shortcut(free_key);
            push_key(input.binding(Action::Forward), true);
            diagnostic_phase = 1;
        } else if (diagnostic && diagnostic_phase == 1 && scene.free()) {
            freecam_metres = regimen.world().terrain().space().dist(freecam_start,
                scene.view(regimen.world(), aspect, camera_side()).position);
            if (freecam_metres >= 2.) {
                freecam_while_paused = paused && regimen.world().stats().ticks == freecam_pause_tick;
                if (!freecam_while_paused) throw std::runtime_error("Free camera movement advanced a paused training world");
                push_key(input.binding(Action::Forward), false);
                Renderer::screenshot(diagnostic_output / "freecam.bmp", width, height);
                push_shortcut(fast_key); diagnostic_phase = 2;
            }
        } else if (diagnostic && diagnostic_phase == 2 && fast && current.at("cycle").get<std::uint64_t>() > start_cycle) {
            Renderer::screenshot(diagnostic_output / "fast-forward.bmp", width, height);
            push_shortcut(fast_key); diagnostic_phase = 3;
        } else if (diagnostic && diagnostic_phase == 3 && !fast && advanced_steps - return_step >= 3 && regimen.world().time()>=preview_seconds) {
            if (toggles != 2) throw std::runtime_error("Training fast-forward toggle count failed");
            freecam_preserved = scene.free();
            if (!freecam_preserved) throw std::runtime_error("Training lost free camera mode across fast-forward and episode changes");
            Renderer::screenshot(diagnostic_output / "resumed.bmp", width, height);
            push_shortcut(free_key); diagnostic_phase = 4;
        } else if (diagnostic && diagnostic_phase == 4 && !scene.free()) {
            if (freecam_toggles != 2) throw std::runtime_error("Training free camera did not return to following a fighter");
            Renderer::screenshot(diagnostic_output / "follow-resumed.bmp", width, height);
            leaving = true;
        }
        runtime.swap();
        if (!fast) SDL_Delay(1);
    }
    regimen.save();
    if (diagnostic) {
        auto receipt = regimen.status(); receipt["fast_forward_toggles"] = toggles;
        receipt["resumed_rendering"] = diagnostic_phase == 4 && !fast;
        receipt["rendered_resume_ticks"] = advanced_steps - return_step;
        receipt["freecam"] = {{"toggles", freecam_toggles}, {"native_travel_metres", freecam_metres},
            {"moved_while_paused", freecam_while_paused},
            {"preserved_across_episodes_and_fast_forward", freecam_preserved}, {"returned_to_follow", !scene.free()}};
        write_status(diagnostic_output / "regimen.json", receipt);
    }
    return quit ? ModeExit::Quit : ModeExit::Title;
}

int run_training_episodes(const fs::path &assets, const fs::path &profile, const fs::path &output, unsigned episodes, TrainingRegimenOptions options) {
    Settings settings; Input input; settings.load(profile / "settings.json", input);
    TrainingRegimen regimen(assets, profile, regimen_model(settings),0,options);
    const auto completed = [&] { return regimen.status().at("progress").at("completed_episodes").get<std::uint64_t>(); };
    const auto target = completed() + episodes;
    unsigned boundaries = 0;
    bool new_world = true;
    regimen.before_episode_change = [&] { ++boundaries; new_world = true; };
    while (boundaries < episodes) {
        if (new_world) { regimen.world().set_fast_forward(true); new_world = false; }
        regimen.step();
    }
    regimen.save();
    if (completed() != target) throw std::runtime_error("Training ended without the requested completed exercises");
    write_status(output / "regimen.json", regimen.status());
    return 0;
}
} // namespace curved
