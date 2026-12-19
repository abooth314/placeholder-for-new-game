#include "modes/coppermere/client.hpp"
#include "view/character_aim.hpp"
#include "content/matches_content.hpp"
#include "app/combat_session.hpp"
#include "app/field_showcase.hpp"
#include "app/route_gpu.hpp"
#include "app/runtime.hpp"
#include "app/front_menu.hpp"
#include "ui/content_interface.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/settings.hpp"
#include "audio/scene.hpp"
#include "assets/mesh.hpp"
#include "core/path.hpp"
#include "modes/coppermere/hud.hpp"
#include "modes/coppermere/hydrology.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/picking.hpp"
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl3.h>
#include <algorithm>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <future>
#include <imgui.h>
#include <imgui_internal.h>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>

namespace curved::coppermere {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr double pi = std::numbers::pi;
struct TerrainProbe { const char *id; double east, north, expected; };
#include "fidelity_terrain_probes.inc"

struct Options {
    fs::path assets, output, settings;
    bool capture = false, no_vsync = false;
    double profile_seconds = 0;
    CombatAiOptions adaptive_combat{};
    std::string profile_camera{};
    bool native_cpu_profile = false, cpu_terrain_rebase = false;
    bool field_exhibition = false;
};

Json profile_distribution(std::vector<double> values) {
    if (values.empty()) return nullptr;
    double sum = 0.;
    for (double value : values) sum += value;
    std::sort(values.begin(), values.end());
    const auto percentile = [&](std::size_t p) { return values[(values.size() - 1) * p / 100]; };
    return {{"samples", values.size()}, {"mean", sum / values.size()},
            {"p50", percentile(50)}, {"p95", percentile(95)}, {"p99", percentile(99)}};
}

Json report(const Battlefield &field, const Match &match) {
    const auto &h = field.terrain.space();
    const auto &stats = match.world().stats();
    const auto &routes = match.world().route_field_stats();
    auto sites = Json::array(), teams = Json::array(), distances = Json::array(), notices = Json::array();
    auto chat = Json::array(), route_failures = Json::array();
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &point = field.objectives[i];
        const auto &state = match.rules().sites()[i];
        sites.push_back({{"name", districts[i].name},
                         {"flag_fermi_m", h.fermi(point.flag)},
                         {"graveyard_fermi_m", h.fermi(point.yard)},
                         {"pickup_fermi_m", h.fermi(point.pickup)},
                         {"owner", state.secured()},
                         {"contesting", state.attacker}});
        for (std::size_t j = i + 1; j < site_count; ++j)
            distances.push_back({{"from", districts[i].name},
                                 {"to", districts[j].name},
                                 {"ambient_m", h.dist(point.flag, field.objectives[j].flag)}});
    }
    for (std::size_t i = 0; i < team_count; ++i) {
        const auto &score = match.rules().scores()[i];
        const auto &team = match.world().factions()[i];
        teams.push_back({{"name", match.world().catalog().factions[i].name},
                         {"resources", score.resources},
                         {"bases", score.bases},
                         {"most_bases", score.most_bases},
                         {"honor_bonuses", score.honor},
                         {"reputation", score.reputation},
                         {"marks", score.marks},
                         {"alive", team.alive},
                         {"eliminations", team.kills},
                         {"casualties", team.losses}});
    }
    for (const auto &notice : match.notices())
        notices.push_back({{"tick", notice.time}, {"message", notice.message}});
    for (std::size_t team = 0; team < team_count; ++team)
        for (const auto &message : match.world().team_chat(static_cast<int>(team)))
            chat.push_back({{"team", team}, {"tick", message.tick}, {"sender", message.sender}, {"text", message.text}});
    for (const auto &failure : match.world().path_failure_details())
        route_failures.push_back({{"from", h.fermi(failure.from)}, {"to", h.fermi(failure.requested)},
                                  {"reason", failure.reason}});
    return {{"geometry", "hyperbolic"},
            {"selected_rules", std::string(bound_match_id(match.world().catalog(), "coppermere:field"))},
            {"rules_cap", match.rules().content().cap},
            {"rules_error", match.rules().script_error()},
            {"catalog_fingerprint", match.world().catalog().fingerprint},
            {"terrain_vertices", field.terrain.nodes().size()}, {"props", field.props.size()},
            {"curvature_radius_m", h.radius()},
            {"ticks", stats.ticks},
            {"complete", match.rules().complete()},
            {"winner", match.rules().winner()},
            {"routes", stats.paths},
            {"route_fields", {{"device", routes.gpu_graphs ? routes.device : "CPU"},
                {"graphs", routes.graphs}, {"gpu_graphs", routes.gpu_graphs}, {"goals", routes.goals},
                {"nodes", routes.nodes}, {"edges", routes.edges}, {"fallback", routes.fallback},
                {"setup_seconds", routes.setup_seconds}, {"solve_seconds", routes.solve_seconds},
                {"searches", routes.lookups}, {"guided", routes.guided}, {"estimates", routes.estimates},
                {"joins", routes.joins}, {"reused_edges", routes.reused_edges}}},
            {"route_failures", stats.path_failures},
            {"route_failure_details", route_failures},
            {"incoming_calls", match.incoming_calls()},
            {"relief_orders", match.relief_orders()},
            {"team_chat", chat},
            {"hits", stats.hits},
            {"judgments", stats.judgments},
            {"sites", sites},
            {"teams", teams},
            {"flag_distances", distances},
            {"notices", notices}};
}

void save_report(const fs::path &output, const Json &data) {
    fs::create_directories(output);
    std::ofstream stream(output / "match.json");
    stream << data.dump(2) << '\n';
    if (!stream)
        throw std::runtime_error("Could not write match report");
}

class Client {
  public:
    Client(const Options &options, const Catalog &catalog, const Battlefield &field, AppRuntime &runtime)
        : options_(options), catalog_(catalog), field_(field), runtime_(runtime), console_(runtime.console),
          console_policy_{.fixed_roster = true,
                          .possess = [this](Handle body) {
                              if (!match_->take_control(body))
                                  return false;
                              resume_play();
                              return true;
                          },
                          .release = [this] {
                              overlays_.spectated = {};
                              match_->watch();
                              resume_play();
                          },
                          .can_spectate = [this] {
                              return match_->player_team() < 0 && match_->phase() != Phase::Complete;
                          },
                          .variables = {}, .destinations = runtime.destinations} {}

    void initialize() {
        auto routes = load_route_device(std::getenv("CURVED_CPU_ROUTES") == nullptr);
        camera_.reflected_chart = true;
        if (!options_.settings.empty() && !options_.capture)
            settings_.load(options_.settings, input_);
        saved_input_ = input_;
        saved_combat_mode_ = settings_.combat_ai_mode;
        saved_speed_ = settings_.speed;
        settings_.speed = 1.;
        if (options_.adaptive_combat.mode)
            settings_.combat_ai_mode = *options_.adaptive_combat.mode;
        if (options_.field_exhibition) {
            saved_teams_ = settings_;
            field_teams(settings_,catalog_);
        }
        ensure_activate_binding();
        // Prepare a private, unstepped world while the game worker builds
        // the renderer. Only immutable terrain and catalog data are shared.
        // Publications, UI, audio, settings and all simulation steps stay
        // on the game worker after get(). A deferred launch is safe too.
        // Windows thread defaults can use different x87 precision. Match
        // the game thread when computing spawn points and navigation costs.
        std::fenv_t serial{};
        if (std::fegetenv(&serial)) throw std::runtime_error("Cannot capture world arithmetic settings");
        auto preparation = std::async(std::launch::async | std::launch::deferred,
            [this, serial, device=std::move(routes), rosters=settings_.spawn_rosters(catalog_.factions)]() mutable {
                if (std::fesetenv(&serial)) throw std::runtime_error("Cannot apply world arithmetic settings");
                LandscapeEvaluation scope(catalog_.landscape_content);
                RouteDevice loaded;
                if (device.valid()) loaded = device.get();
                auto match = std::make_unique<Match>(catalog_, field_, false, std::move(rosters),
                                                     RouteOptions{.compute=loaded.compute.get()});
                return std::pair{std::move(loaded), std::move(match)};
            });
        if (!runtime_.window())
            runtime_.initialize({.width = settings_.width, .height = settings_.height,
                                 .hidden = options_.capture || options_.profile_seconds,
                                 .silent_audio = options_.capture || options_.profile_seconds}, options_.assets);
        window_ = runtime_.window();
        if (!options_.settings.empty())
            runtime_.feedback.configure(options_.assets, options_.settings.parent_path());
        runtime_.set_presentation(settings_.graphics, options_.capture || options_.profile_seconds, options_.no_vsync);
        focused_ = (window_flags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
        if (options_.capture) std::cerr << "Coppermere entry: build renderer" << std::endl;
        const auto loading_started = Clock::now();
        unsigned loading_frames = 0;
        const auto loading = [&] {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - loading_started).count();
            show_battlefield_loading(runtime_, std::string(title), "Preparing scenery" + std::string(1 + (elapsed / 250) % 3, '.') +
                                      " " + std::to_string(elapsed / 1000) + " s");
            if (++loading_frames == 2 && options_.capture) {
                fs::create_directories(options_.output);
                int width = 0, height = 0;
                drawable_size(window_, &width, &height);
                Renderer::screenshot(options_.output / "loading-live.bmp", width, height);
            }
        };
        renderer_ = std::make_unique<Renderer>(catalog_, field_.terrain, options_.cpu_terrain_rebase, field_.props, loading);
        renderer_->set_weather(Weather::Clear);
        if (options_.capture) std::cerr << "Coppermere entry: prepare audio" << std::endl;
        audio_ = std::make_unique<Audio>(catalog_, options_.assets, runtime_.battle_audio_bank());
        audio_->master = settings_.master;
        audio_->effects = settings_.effects;
        audio_->ambience = settings_.ambience;
        audio_->muted = settings_.mute;
        if (options_.capture) std::cerr << "Coppermere entry: create match" << std::endl;
        const auto wait_start = Clock::now();
        auto [loaded, prepared] = preparation.get();
        routes_ = std::move(loaded);
        route_wait_ = std::chrono::duration<double>(Clock::now() - wait_start).count();
        reset(std::move(prepared));
        match_->world().enable_native_timing(options_.native_cpu_profile);
        if (options_.field_exhibition) {
            if (!combat_session_.error().empty() || !match_->world().adaptive_combat(0) || match_->world().adaptive_combat(1))
                throw std::runtime_error("Could not start trained Blue against scripted Red. "+combat_session_.error());
            if (!options_.profile_seconds) match_->watch();
        }
        if (options_.capture) std::cerr << "Coppermere entry: match ready" << std::endl;
    }

    bool run() {
        if (options_.profile_seconds) {
            match_->watch();
            // Measure the regular frame loop with field soldiers already at the objectives.
            for (Tick tick = 0; tick < seconds(110) && match_->phase() != Phase::Complete; ++tick)
                match_->step();
            match_->world().clear_sounds();
            camera_.focus(field_.objectives[forge].flag, 38);
            camera_.yaw = -1.6;
            camera_.pitch = .52;
            if (!options_.profile_camera.empty()) {
                bool possessed = false;
                for (const auto actor : match_->world().actors())
                    if (match_->take_control(actor)) { possessed = true; break; }
                if (!possessed) throw std::runtime_error("Moving Coppermere profile could not possess a living roster actor");
                auto &world = match_->world();
                const auto *actor = world.inspect(world.possessed());
                if (!world.set_god(world.possessed(), true))
                    throw std::runtime_error("Moving Coppermere profile could not protect its actor");
                profile_start_ = profile_last_ = actor->position;
                profile_heading_ = actor->yaw;
                profile_start_tick_ = match_->now();
                synchronize_player();
                camera_.yaw = profile_heading_ + pi;
                camera_.pitch = .33;
                if (camera_.first_person != (options_.profile_camera == "first")) camera_.toggle_first_person();
            }
        }
        auto previous = Clock::now();
        const auto started = previous;
        const auto start_tick = match_->now();
        const auto initial_cpu = match_->world().stats().cpu;
        std::vector<double> frame_times, advance_times, draw_times, swap_times, gpu_times, triangles, draws,
                            submit_times, terrain_times, prop_times, actor_times, terrain_submitted, terrain_ranges,
                            overlay_times, audio_times;
        std::uint64_t last_gpu_samples = renderer_->stats().gpu_samples;
        while (!quit_) {
            const auto now = Clock::now();
            const double elapsed = std::chrono::duration<double>(now - previous).count();
            const double delta = std::min(.10, elapsed);
            previous = now;
            const bool fast_forward = poll();
            if (quit_)
                break;
            if (fast_forward) {
                clear_controls();
                match_->cancel_interaction();
                auto &world = match_->world();
                quit_ = !runtime_.fast_forward(input_, *audio_, world, combat_session_, [&] {
                    if (match_->phase() == Phase::Complete)
                        return false;
                    match_->step();
                    return true;
                });
                if (!quit_) {
                    accumulator_ = 0;
                    previous = Clock::now();
                    focused_ = (window_flags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
                    motion_.clear();
                    scene_.reset(world);
                    if (!match_->notices().empty())
                        last_notice_ = match_->notices().back().sequence;
                    synchronize_player();
                }
                continue;
            }
            runtime_.observe_frame(elapsed * 1000, match_->world().stats().ticks, match_->world().stats().last_tick_ms);
            runtime_.team_chat.advance(match_->world());
            begin_frame();
            const auto before_advance = options_.profile_seconds ? Clock::now() : Clock::time_point{};
            const auto moved_before = profile_moved_steps_;
            const auto steps_before = profile_steps_;
            advance(delta);
            if (!options_.profile_camera.empty() && profile_steps_ > steps_before && profile_moved_steps_ == moved_before)
                ++profile_blocked_frames_;
            const auto before_draw = options_.profile_seconds ? Clock::now() : Clock::time_point{};
            apply(draw_frame());
            const auto before_swap = options_.profile_seconds ? Clock::now() : Clock::time_point{};
            runtime_.swap();
            const auto after_swap = options_.profile_seconds ? Clock::now() : Clock::time_point{};
            if (options_.profile_seconds) {
                frame_times.push_back(elapsed * 1000.);
                advance_times.push_back(std::chrono::duration<double, std::milli>(before_draw - before_advance).count());
                draw_times.push_back(std::chrono::duration<double, std::milli>(before_swap - before_draw).count());
                swap_times.push_back(std::chrono::duration<double, std::milli>(after_swap - before_swap).count());
                const auto &render = renderer_->stats();
                triangles.push_back(render.triangles);
                draws.push_back(render.draw_calls);
                terrain_submitted.push_back(render.terrain_triangles_submitted);
                terrain_ranges.push_back(render.terrain_draw_ranges);
                submit_times.push_back(render.submit_ms);
                terrain_times.push_back(render.terrain_ms);
                prop_times.push_back(render.props_ms);
                actor_times.push_back(render.actors_ms);
                overlay_times.push_back(profile_overlay_ms_);
                audio_times.push_back(profile_audio_ms_);
                if (render.gpu_samples != last_gpu_samples) {
                    gpu_times.push_back(render.gpu_ms);
                    last_gpu_samples = render.gpu_samples;
                }
                if (std::chrono::duration<double>(now - started).count() >= options_.profile_seconds)
                    break;
            }
        }
        combat_session_.finish();
        runtime_.team_chat.finish();
        auto data = report(field_, *match_);
        data["adaptive_combat_ai"] = combat_session_.report(match_->world());
        data["route_fields"].update({{"startup_seconds", routes_.startup_seconds},
            {"wait_seconds", route_wait_}, {"device_error", routes_.error}});
        if (options_.profile_seconds && !frame_times.empty()) {
            std::sort(frame_times.begin(), frame_times.end());
            data["profile"] = {{"frames", frame_times.size()}, {"ticks", match_->now() - start_tick},
                               {"simulation_budget_yields", simulation_budget_yields_},
                               {"wall_seconds", std::chrono::duration<double>(Clock::now() - started).count()},
                               {"frame_p95_ms", frame_times[(frame_times.size() - 1) * 95 / 100]},
                               {"gpu", renderer_->stats().gpu}};
            const auto &render = renderer_->stats();
            auto &profile = data["profile"];
            profile["frame_ms"] = profile_distribution(frame_times);
            profile["advance_cpu_ms"] = profile_distribution(advance_times);
            profile["draw_cpu_ms"] = profile_distribution(draw_times);
            profile["renderer_submit_cpu_ms"] = profile_distribution(submit_times);
            profile["terrain_cpu_ms"] = profile_distribution(terrain_times);
            profile["props_cpu_ms"] = profile_distribution(prop_times);
            profile["actors_cpu_ms"] = profile_distribution(actor_times);
            profile["overlay_cpu_ms"] = profile_distribution(overlay_times);
            profile["audio_cpu_ms"] = profile_distribution(audio_times);
            profile["swap_cpu_ms"] = profile_distribution(swap_times);
            profile["scene_gpu_ms_async"] = profile_distribution(gpu_times);
            profile["scene_gpu_samples_total"] = render.gpu_samples;
            profile["triangles"] = profile_distribution(triangles);
            profile["scenery_lod"] = {{"enabled", render.scenery_lod_enabled}, {"instances", render.scenery_lod_instances},
                {"full_triangles", render.scenery_triangles_full}, {"submitted_triangles", render.scenery_triangles_submitted},
                {"switches", render.scenery_lod_switches}};
            profile["terrain_triangles_total"] = render.terrain_triangles_total;
            profile["terrain_triangles_submitted"] = profile_distribution(terrain_submitted);
            profile["terrain_draw_ranges"] = profile_distribution(terrain_ranges);
            profile["draw_calls"] = profile_distribution(draws);
            profile["terrain_rebase"] = {{"gpu", render.gpu_terrain_rebase}, {"note", render.terrain_rebase_note},
                {"cpu_rebases", render.terrain_rebases}, {"uploads", render.terrain_uploads},
                {"camera_updates", render.terrain_camera_updates}};
            profile["resolution"] = {render.scene_width, render.scene_height};
            profile["simulation_seconds"] = (match_->now() - start_tick) * limits::step;
            if (options_.native_cpu_profile) {
                const auto &cpu = match_->world().stats().cpu;
                const auto timing = [](const NativeTiming &end, const NativeTiming &start) {
                    return Json{{"calls", end.calls - start.calls},
                                {"total_ms", (end.microseconds - start.microseconds) / 1000.}};
                };
                profile["native_cpu"] = {{"scope", "measured ticks only; nested slices overlap"},
                    {"planning", timing(cpu.planning, initial_cpu.planning)},
                    {"routing", timing(cpu.routing, initial_cpu.routing)},
                    {"search", timing(cpu.search, initial_cpu.search)},
                    {"movement", timing(cpu.movement, initial_cpu.movement)},
                    {"terrain_movement", timing(cpu.terrain_movement, initial_cpu.terrain_movement)},
                    {"structure_movement", timing(cpu.structure_movement, initial_cpu.structure_movement)},
                    {"combat", timing(cpu.combat, initial_cpu.combat)},
                    {"static_collision", timing(cpu.static_collision, initial_cpu.static_collision)},
                    {"body_collision", timing(cpu.body_collision, initial_cpu.body_collision)},
                    {"support_queries", timing(cpu.support_queries, initial_cpu.support_queries)}};
            }
            if (!options_.profile_camera.empty()) {
                const auto *actor = match_->world().inspect(match_->world().possessed());
                const double displacement = actor ? field_.terrain.space().dist(profile_start_, actor->position) : 0.;
                profile["movement"] = {{"view", options_.profile_camera}, {"actor_path_m", profile_actor_path_},
                    {"actor_displacement_m", displacement}, {"camera_path_m", profile_camera_path_},
                    {"start_fermi_m", field_.terrain.space().fermi(profile_start_)},
                    {"last_fermi_m", field_.terrain.space().fermi(profile_last_)},
                    {"native_steps", profile_steps_}, {"moved_steps", profile_moved_steps_},
                    {"blocked_steps", profile_blocked_steps_}, {"blocked_frames", profile_blocked_frames_},
                    {"scripted_frames", profile_scripted_frames_},
                    {"suppressed_frames", profile_suppressed_frames_},
                    {"motion_observed", profile_actor_path_ > .01 && profile_camera_path_ > .01}};
            }
            fs::create_directories(options_.output);
            begin_frame();
            draw_frame();
            Renderer::screenshot(options_.output / "profile.bmp", width_, height_);
        }
        save_report(options_.output, data);
        if (!options_.settings.empty() && !options_.profile_seconds)
            save_settings();
        return return_to_title_;
    }

    bool capture_entry() {
        fs::create_directories(options_.output);
        const auto frame = [&] {
            begin_frame();
            apply(draw_frame());
            runtime_.swap();
        };
        const auto capture = [&](const char *name) {
            std::cerr << "Coppermere entry: capture " << name << std::endl;
            frame();
            begin_frame();
            apply(draw_frame());
            Renderer::screenshot(options_.output / (std::string(name) + ".bmp"), width_, height_);
            runtime_.swap();
            std::cerr << "Coppermere entry: captured " << name << std::endl;
        };
        const auto activate = [&](const char *label, bool content) {
            (void)content;const std::string_view action=label;
            if(action=="Character and team")runtime_.content_ui().enqueue({{"action","navigate"},{"value","deployment"}});
            else if(action=="Back")runtime_.content_ui().enqueue({{"type","back"}});
            else if(action=="Watch battle")runtime_.content_ui().enqueue({{"action","watch"}});
            else if(action=="Return to title") {
                runtime_.content_ui().enqueue({{"action","leave"}});frame();
                runtime_.content_ui().enqueue({{"action","confirm-leave"}});
            } else throw std::runtime_error("Unknown external interface diagnostic action");
            frame();
        };
        capture("deployment");
        activate("Character and team", true);
        if (runtime_.content_ui().document() != "deployment")
            throw std::runtime_error("Coppermere deployment did not open character and team");
        capture("deployment-character");
        activate("Back", false);
        if (bound_match_id(catalog_, "coppermere:field") != "coppermere:field") {
            activate("Watch battle", true);
            if (match_->phase() == Phase::Deployment) throw std::runtime_error("Alternate rules did not start through Watch battle");
            for (unsigned tick = 0; tick < 900 && match_->phase() != Phase::Complete; ++tick) {
                motion_.begin_step(match_->world());
                match_->step();
                motion_.end_step(match_->world());
            }
            if (!match_->rules().complete() || !match_->rules().script_error().empty())
                throw std::runtime_error("Alternate rules did not finish through the physical control adapter");
            capture("rules-result");
            auto *results = ImGui::FindWindowByName("##results");
            if (!results) throw std::runtime_error("Alternate rules result view was not rendered");
            ImGui::ActivateItemByID(results->GetID("Return to title"));
            frame();
        } else activate("Return to title", true);
        if (!return_to_title_)
            throw std::runtime_error("Coppermere deployment did not activate Return to title");
        auto data = report(field_, *match_);
        data["normal_menu_entry"] = true;
        data["loading_frames"] = renderer_->stats().loading_frames;
        data["ui_activation"] = "External presentation events and native admission; no physical mouse/controller claim";
        data["return_to_title"] = true;
        save_report(options_.output, data);
        return true;
    }

    void capture(bool hud_only = false, bool camera_only = false, bool water_only = false,
                 const std::string &fidelity_batch = {}) {
        fs::create_directories(options_.output);
        auto files = Json::array();
        auto poses = Json::array();
        const auto &space = field_.terrain.space();
        const auto shot = [&](const char *name, bool scene_only = false) {
            for (int i = 0; i < 2; ++i) {
                begin_frame();
                draw_frame(scene_only);
                if (i == 1)
                    Renderer::screenshot(options_.output / (std::string(name) + ".bmp"), width_, height_);
                runtime_.swap();
            }
            files.push_back(std::string(name) + ".bmp");
            if (!fidelity_batch.empty()) {
                const auto camera = camera_.view(space, aspect());
                const auto raw = [](h3::Vec v) { return std::array{v.t, v.x, v.y, v.z}; };
                poses.push_back({{"capture", std::string(name) + ".bmp"},
                                  {"target_fermi", space.fermi(camera_.target)},
                                  {"yaw", camera_.yaw}, {"pitch", camera_.pitch}, {"distance", camera_.distance},
                                  {"position_hyperboloid", raw(camera.position)}, {"right_tangent", raw(camera.right)},
                                  {"up_tangent", raw(camera.up)}, {"forward_tangent", raw(camera.forward)}});
            }
        };
        if (!fidelity_batch.empty()) {
            match_->watch();
            auto &world = match_->world();
            world.ai = world.combat = false;
            for (Tick tick = 0; tick < preparation_time; ++tick)
                match_->step();
            const auto native_view = [&](const char *name, h3::Vec target, double range, double yaw, double pitch) {
                camera_.first_person = false;
                camera_.focus(target, range);
                camera_.yaw = yaw;
                camera_.pitch = pitch;
                shot(name, true);
            };
            const auto view = [&](const char *name, Location target, double range, double yaw, double pitch) {
                native_view(name, field_.surface(target), range, yaw, pitch);
            };
            const auto layout_views = [&] {
                view("north-up-overview", {0., 4., 0.}, 374., pi, pi / 2 - .015);
                fidelity_labels_ = true;
                shot("north-up-labelled", true);
                fidelity_labels_ = false;
                hud_.map = true;
                shot("battle-map");
                hud_.map = false;
                for (std::size_t team = 0; team < team_count; ++team) {
                    const auto &hall = camp_halls[team];
                    native_view(team == 0 ? "blue-compound" : "red-compound",
                                space.offset(camp_hall_origin(space, hall), 0., 9., 0.), 64.,
                                worksite_heading(space, hall) + .4, .36);
                }
                constexpr std::array names{"stables", "blacksmith", "farm", "lumber-mill", "gold-mine"};
                constexpr std::array yaws{-1.90, -2.65, .72, 2.73, -.87};
                constexpr std::array ranges{48., 55., 48., 60., 43.};
                for (std::size_t i = 0; i < site_count; ++i) {
                    if (i == mill)
                        native_view(names[i], space.offset(worksites[i].center.native(space), 0., 8., 0.),
                                    66., worksite_heading(space, worksites[i]) - .72, .36);
                    else
                        view(names[i], districts[i].flag, ranges[i], yaws[i], i == mine ? .66 : .46);
                }
                const auto &portal = worksites[mine];
                const auto portal_yaw = worksite_heading(space, portal);
                native_view("mine-portal-exterior", space.offset(portal.center.native(space), 0., 3., 0., portal_yaw),
                            45., portal_yaw + .48, .43);
            };
            if (fidelity_batch == "handedness") {
                view("north-up-overview", {0., 4., 0.}, 374., pi, pi / 2 - .015);
                fidelity_labels_ = true;
                shot("north-up-labelled", true);
                fidelity_labels_ = false;
                hud_.map = true;
                shot("battle-map");
                hud_.map = false;
                const auto approach = field_.terrain.surface(space.interpolate(
                    crossings[1].center.native(space), field_.objectives[farm].flag, .55));
                camera_.focus(space.offset(approach, 0., CameraRig::eye_height, 0.), 0.);
                camera_.first_person = true;
                camera_.yaw = field_.heading(approach, field_.objectives[forge].flag) + pi;
                camera_.pitch = -.03;
                shot("company-forge-approach", true);
            } else if (fidelity_batch == "layout") {
                layout_views();
            } else if (fidelity_batch == "perimeter") {
                struct Sector { const char *name; Location at; double range, yaw, pitch = .58; };
                constexpr std::array sectors{
                    Sector{"perimeter-north", {-52., 190., 0.}, 100., pi,},
                    Sector{"perimeter-northeast", {181., 149., 0.}, 145., -2.2, .94},
                    Sector{"perimeter-east", {230., 33., 0.}, 145., -pi / 2, .96},
                    Sector{"perimeter-southeast", {300., -171., 0.}, 80., -.58},
                    Sector{"perimeter-south", {90., -208., 0.}, 100., 0.},
                    Sector{"perimeter-southwest", {-181., -181., 0.}, 94., .70},
                    Sector{"perimeter-west", {-235., -25., 0.}, 105., pi / 2},
                    Sector{"perimeter-northwest", {-290., 200., 0.}, 90., 2.45},
                };
                for (const auto &sector : sectors)
                    view(sector.name, sector.at, sector.range, sector.yaw, sector.pitch);
            } else if (fidelity_batch == "routes") {
                for (std::size_t i = 0; i < crossings.size(); ++i) {
                    const auto &bridge = crossings[i];
                    const auto name = "crossing-" + std::to_string(i);
                    view(name.c_str(), bridge.center, 37., bridge.yaw - .9, .38);
                }
                view("mill-climb", {-211., -46., 0.}, 75., .24, .80);
                view("mine-descent", mine_descent[2], 50., -1.3, .53);
                view("north-road", {-71., 153., 0.}, 93., pi, .50);
                view("south-road", {54., -162., 0.}, 93., 0., .50);
            } else if (fidelity_batch == "bridges-forge") {
                for (std::size_t i = 0; i < 2; ++i) {
                    const auto &bridge = crossings[i];
                    const auto name = i == 0 ? "north-island-bridge" : "south-island-bridge";
                    native_view(name, space.offset(bridge.center.native(space), 0., 2., 0.),
                                i == 0 ? 44. : 58., bridge.yaw + (i == 0 ? -.78 : 2.36),
                                i == 0 ? .55 : .90);
                }
                const auto &site = worksites[forge];
                const auto origin = site.center.native(space);
                const auto yaw = worksite_heading(space, site);
                const auto point = [&](double x, double y, double z) { return space.offset(origin, x, y, z, yaw); };
                const auto look = [&](const char *name, h3::Vec from, h3::Vec toward) {
                    camera_.focus(from, 0.);
                    camera_.first_person = true;
                    camera_.yaw = field_.heading(from, toward) + pi;
                    camera_.pitch = -.04;
                    shot(name, true);
                };
                look("forge-centered-inside", point(0., 2.1, 3.), point(0., 2.1, 8.75));
                look("forge-centered-outside", point(0., 2.1, 14.), point(0., 2.1, 8.75));
                look("forge-offset-inside", point(-3.78, 2.1, -3.), point(-3.78, 2.1, -8.75));
                look("forge-offset-outside", point(-3.78, 2.1, -14.), point(-3.78, 2.1, -8.75));
                const auto mine_origin = worksites[mine].center.native(space);
                const auto mine_yaw = worksite_heading(space, worksites[mine]);
                look("mine-entry", space.offset(mine_origin, 2.8, 2.1, 3.5, mine_yaw),
                     space.offset(mine_origin, -2., 1.9, -6., mine_yaw));
                const auto rear = mine_section_origin(space, mine_sections.back());
                const auto rear_yaw = mine_section_heading(space, rear);
                look("mine-rear", space.offset(rear, -7., 1.65, 6., rear_yaw),
                     space.offset(rear, 6., 1.65, -5., rear_yaw));
                for (std::size_t team = 0; team < team_count; ++team) {
                    const auto &hall = camp_halls[team];
                    const auto hall_origin = camp_hall_origin(space, hall);
                    const auto hall_yaw = worksite_heading(space, hall);
                    const auto hall_point = [&](double x, double y, double z) {
                        return space.offset(hall_origin, x * 1.40, y - hall_recipe_origin_lift, z * 1.18, hall_yaw);
                    };
                    look(team == 0 ? "blue-hall-entry" : "red-hall-entry",
                         hall_point(.65, 2.9, 6.15), hall_point(-3.68, 2.9, 3.61));
                    look(team == 0 ? "blue-hall-main" : "red-hall-main",
                         hall_point(-7.1, 3.1, -.8), hall_point(4.7, 3.1, -4.3));
                    if (team == 1)
                        look("red-hall-rear", hall_point(-6.8, 3.1, -2.4),
                             space.offset(hall_origin, 0., 3.1 - hall_recipe_origin_lift, -10.8, hall_yaw));
                }
                // Reuse the same renderer for all five sites and both starts.
                layout_views();
            } else if (fidelity_batch == "exteriors") {
                for (std::size_t team = 0; team < team_count; ++team) {
                    const auto &hall = camp_halls[team];
                    native_view(team == 0 ? "watch-hall-envelope" : "company-den-envelope",
                                space.offset(camp_hall_origin(space, hall), -4., 9., 0.), 62.,
                                worksite_heading(space, hall) - .68, .29);
                }
                constexpr std::array names{"stable-envelope", "forge-envelope", "farm-envelope", "mill-envelope"};
                constexpr std::array ranges{43., 68., 48., 66.};
                constexpr std::array lifts{5., 12., 7., 8.};
                for (std::size_t i = 0; i < names.size(); ++i) {
                    const auto &site = worksites[i];
                    native_view(names[i], space.offset(site.center.native(space), 0., lifts[i], 0.),
                                ranges[i], worksite_heading(space, site) - .72, .31);
                }
                for (std::size_t i = 0; i < crossings.size(); ++i) {
                    const auto &bridge = crossings[i];
                    const auto name = "bridge-envelope-" + std::to_string(i);
                    native_view(name.c_str(), space.offset(bridge.center.native(space), 0., 2., 0.),
                                i == 1 ? 58. : 44., bridge.yaw + (i == 1 ? 2.36 : -.78),
                                i == 1 ? .90 : .55);
                }
            } else if (fidelity_batch == "fine-review") {
                // One bounded pass reviews the four worksite shells, rooms,
                // the new mill doorway and representative map-edge sectors.
                constexpr std::array names{"stable", "forge", "farm", "mill"};
                constexpr std::array ranges{43., 68., 48., 66.};
                constexpr std::array lifts{5., 12., 7., 8.};
                constexpr std::array eyes{std::array{3.6,1.65,2.8}, std::array{-6.9,2.10,3.3},
                                          std::array{4.4,2.0,3.3}, std::array{-7.,2.2,4.5}};
                constexpr std::array targets{std::array{-3.4,1.65,-1.8}, std::array{4.8,2.10,-3.2},
                                             std::array{-4.6,2.0,-2.8}, std::array{5.,2.2,-2.4}};
                const auto interior = [&](const char *name, const Worksite &site,
                                          std::array<double,3> eye, std::array<double,3> target) {
                    const auto origin = site.center.native(space);
                    const auto yaw = worksite_heading(space, site);
                    const auto from = space.offset(origin, eye[0], eye[1], eye[2], yaw);
                    const auto toward = space.offset(origin, target[0], target[1], target[2], yaw);
                    camera_.focus(from, 0.);
                    camera_.first_person = true;
                    camera_.yaw = field_.heading(from, toward) + pi;
                    camera_.pitch = -.04;
                    shot(name, true);
                };
                for (std::size_t i = 0; i < names.size(); ++i) {
                    const auto &site = worksites[i];
                    const auto outside = std::string(names[i]) + "-exterior";
                    native_view(outside.c_str(), space.offset(site.center.native(space), 0., lifts[i], 0.),
                                ranges[i], worksite_heading(space, site) - .72, .31);
                    const auto inside = std::string(names[i]) + "-interior";
                    interior(inside.c_str(), site, eyes[i], targets[i]);
                }
                renderer_->set_weather(Weather::Rain);
                interior("farm-interior-rain", worksites[farm], eyes[farm], targets[farm]);
                renderer_->set_weather(Weather::Clear);
                interior("mill-rear-door", worksites[mill], {0.,2.65,-4.9}, {0.,2.65,-8.});
                view("stable-paddock-fences", {-148.,132.,0.}, 54., -1.9, .65);
                view("farm-field-fences", {149.8,-123.1,0.}, 58., .72, .70);
                for (std::size_t team = 0; team < team_count; ++team)
                    native_view(team == 0 ? "blue-gate-fences" : "red-gate-fences",
                                space.offset(field_.starts[team].gate, 0., 3., 0.), 48.,
                                field_.starts[team].yaw + .40, .56);
                view("perimeter-northwest", {-290.,200.,0.}, 90., 2.45, .58);
                view("perimeter-southeast", {300.,-171.,0.}, 80., -.58, .58);
            } else if (fidelity_batch == "fence-light" || fidelity_batch == "lighting") {
                if (fidelity_batch == "fence-light") {
                    view("stable-paddock-fences", {-148.,132.,0.}, 54., -1.9, .65);
                    view("farm-field-fences", {149.8,-123.1,0.}, 58., .72, .70);
                    for (std::size_t team = 0; team < team_count; ++team)
                        native_view(team == 0 ? "blue-gate-fences" : "red-gate-fences",
                                    space.offset(field_.starts[team].gate, 0., 3., 0.), 48.,
                                    field_.starts[team].yaw + .40, .56);
                }
                const auto interior = [&](const char *name, std::size_t site_index,
                                          std::array<double,3> eye, std::array<double,3> target) {
                    const auto &site = worksites[site_index];
                    const auto origin = site.center.native(space);
                    const auto yaw = worksite_heading(space, site);
                    const auto from = space.offset(origin, eye[0], eye[1], eye[2], yaw);
                    const auto toward = space.offset(origin, target[0], target[1], target[2], yaw);
                    camera_.focus(from, 0.);
                    camera_.first_person = true;
                    camera_.yaw = field_.heading(from, toward) + pi;
                    camera_.pitch = -.04;
                    shot(name, true);
                };
                interior("stable-interior", stable, {3.6,1.65,2.8}, {-3.4,1.65,-1.8});
                interior("forge-interior", forge, {-6.9,2.10,3.3}, {4.8,2.10,-3.2});
                interior("farm-interior", farm, {4.4,2.,3.3}, {-4.6,2.,-2.8});
                renderer_->set_weather(Weather::Rain);
                interior("farm-interior-rain", farm, {4.4,2.,3.3}, {-4.6,2.,-2.8});
                renderer_->set_weather(Weather::Clear);
            } else {
                const auto interior = [&](const char *name, h3::Vec origin, double yaw,
                                          std::array<double, 3> eye, std::array<double, 3> target, double pitch) {
                    const auto from = space.offset(origin, eye[0], eye[1], eye[2], yaw);
                    const auto toward = space.offset(origin, target[0], target[1], target[2], yaw);
                    camera_.focus(from, 0.);
                    camera_.first_person = true;
                    camera_.yaw = field_.heading(from, toward) + pi;
                    camera_.pitch = pitch;
                    shot(name, true);
                };
                for (std::size_t team = 0; team < team_count; ++team) {
                    const auto &hall = camp_halls[team];
                    const auto origin = camp_hall_origin(space, hall);
                    const auto yaw = worksite_heading(space, hall);
                    interior(team == 0 ? "blue-entry" : "red-entry", origin, yaw,
                             {.65, 2.9 - hall_recipe_origin_lift, 6.15},
                             {-3.68, 2.9 - hall_recipe_origin_lift, 3.61}, -.02);
                    interior(team == 0 ? "blue-hall" : "red-hall", origin, yaw,
                             {-7.1, 3.1 - hall_recipe_origin_lift, -.8},
                             {4.7, 3.1 - hall_recipe_origin_lift, -4.3}, -.055);
                }
                for (std::size_t i = 0; i < worksites.size(); ++i) {
                    const auto &site = worksites[i];
                    constexpr std::array names{"stable-room", "forge-room", "farm-room", "mill-room", "mine-entry"};
                    constexpr std::array eyes{
                        std::array{3.6, 1.65, 2.8}, std::array{-6.9, 2.10, 3.3},
                        std::array{4.4, 2.0, 3.3}, std::array{-7., 2.2, 4.5}, std::array{2.8, 2.1, 3.5}};
                    constexpr std::array targets{
                        std::array{-3.4, 1.65, -1.8}, std::array{4.8, 2.10, -3.2},
                        std::array{-4.6, 2.0, -2.8}, std::array{5., 2.2, -2.4}, std::array{-2.0, 1.9, -6.0}};
                    interior(names[i], site.center.native(space), worksite_heading(space, site),
                             eyes[i], targets[i], -.04);
                }
                const auto &rear = mine_sections.back();
                interior("mine-rear", mine_section_origin(space, rear),
                         mine_section_heading(space, mine_section_origin(space, rear)),
                         {-7., 1.65, 6.}, {6., 1.65, -5.}, -.05);
            }
            auto data = report(field_, *match_);
            data["batch"] = fidelity_batch;
            data["captures"] = files;
            data["gpu"] = renderer_->stats().gpu;
            data["simulation_warmup_seconds"] = 10;
            data["overview_convention"] = "native 3D overview and battle map: north up, east right; other views use the recorded native pose";
            data["poses"] = poses;
            data["changed_pose_notes"] = {
                {"blue-compound", "Prior layout target was terrain at the hall centre, range 47 m, pitch .40; final compact silhouette uses target 9 m above the recipe origin and range 64 m. The superseded full-height trial used 21 m / 97 m."},
                {"red-compound", "Same deliberate framing change as blue-compound; the north-up overview and other layout poses are retained."},
                {"perimeter-northeast", "Raised oblique orbit clears the previous foreground canopy and reveals the upper pools and Mine sector."},
                {"perimeter-east", "Raised oblique orbit clears the previous foreground ridge and reveals the eastern pool rim."},
                {"mill-room", "Moved to the opposite clear aisle because the former eye was blocked by the saw wheel."}};
            data["surveyed_scenery"] = field_.surveyed_scenery;
            data["omitted_scenery"] = field_.omitted_scenery;
            auto height_probes = Json::array();
            for (const auto &probe : fidelity_terrain_probes) {
                const auto point = field_.surface(probe.east, probe.north);
                const double actual = space.height(point);
                height_probes.push_back({{"id", probe.id}, {"east", probe.east}, {"north", probe.north},
                                         {"source_normal_height", probe.expected}, {"native_normal_height", actual},
                                         {"residual_m", actual - probe.expected},
                                         {"water_region", water_region(-probe.east, probe.north)},
                                         {"within_boundary", field_.terrain.within_boundary(point)}});
            }
            data["terrain_probes"] = height_probes;
            auto mesh_bounds = Json::object();
            constexpr std::array measured_visuals{
                "coppermere:watch_hall", "coppermere:company_den", "coppermere:stable", "coppermere:forge",
                "coppermere:farmhouse", "coppermere:mill", "coppermere:mine_portal", "coppermere:mine_chamber",
                "coppermere:mine_elbow", "coppermere:mine_passage", "coppermere:mine_rear",
                "coppermere:farm_silo", "coppermere:farm_windpump", "coppermere:bridge", "coppermere:island_bridge",
                "coppermere:survey_oak_tall", "coppermere:survey_oak_broad", "coppermere:survey_oak_small",
                "coppermere:watch_tower_shaft", "coppermere:watch_tower_cap", "coppermere:company_tower_shaft",
                "coppermere:company_tower_cap", "coppermere:mill_upper", "coppermere:forge_stack_upper"};
            for (const auto id : measured_visuals) {
                const auto mesh = evaluate_mesh(catalog_.visuals.at(id));
                std::array low{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                               std::numeric_limits<float>::max()};
                std::array high{-low[0], -low[1], -low[2]};
                for (const auto &vertex : mesh) {
                    const std::array point{vertex.x, vertex.y, vertex.z};
                    for (std::size_t axis = 0; axis < 3; ++axis) {
                        low[axis] = std::min(low[axis], point[axis]);
                        high[axis] = std::max(high[axis], point[axis]);
                    }
                }
                mesh_bounds[id] = {{"low_local_xyz", low}, {"high_local_xyz", high},
                                    {"size_local_xyz", std::array{high[0]-low[0], high[1]-low[1], high[2]-low[2]}},
                                    {"axes", "native recipe x right, y up, z forward; physical metres before instance scale"},
                                    {"vertices", mesh.size()}};
            }
            data["native_mesh_bounds"] = mesh_bounds;
            auto composite_bounds = Json::object();
            const auto composite = [&](const char *name, const char *primary,
                                       std::initializer_list<std::string_view> members) {
                const auto origin = std::find_if(field_.props.begin(), field_.props.end(),
                    [&](const auto &prop) { return prop.visual == primary; });
                if (origin == field_.props.end())
                    throw std::runtime_error("Missing measured Coppermere exterior");
                const auto axes = space.frame(origin->position, origin->yaw);
                std::array low{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                               std::numeric_limits<double>::max()};
                std::array high{-low[0], -low[1], -low[2]};
                std::size_t vertices = 0, instances = 0;
                for (const auto &prop : field_.props) {
                    if (std::find(members.begin(), members.end(), prop.visual) == members.end())
                        continue;
                    ++instances;
                    for (const auto &vertex : evaluate_mesh(catalog_.visuals.at(prop.visual))) {
                        const auto placed = space.offset(prop.position, vertex.x * prop.scale,
                                                         vertex.y * prop.scale, vertex.z * prop.scale, prop.yaw);
                        const auto delta = space.log(origin->position, placed);
                        const std::array point{space.dot(delta, axes.east), space.dot(delta, axes.up),
                                               space.dot(delta, axes.north)};
                        for (std::size_t axis = 0; axis < 3; ++axis) {
                            low[axis] = std::min(low[axis], point[axis]);
                            high[axis] = std::max(high[axis], point[axis]);
                        }
                        ++vertices;
                    }
                }
                composite_bounds[name] = {
                    {"primary_visual", primary}, {"low_tangent_xyz", low}, {"high_tangent_xyz", high},
                    {"size_tangent_xyz", std::array{high[0]-low[0], high[1]-low[1], high[2]-low[2]}},
                    {"axes", "Physical log-frame x right, y up, z forward at the placed primary recipe origin; all instance scales and transported module frames evaluated"},
                    {"instances", instances}, {"vertices", vertices}};
            };
            composite("watch-hall", "coppermere:watch_hall",
                      {"coppermere:watch_hall", "coppermere:watch_tower_shaft", "coppermere:watch_tower_cap"});
            composite("company-den", "coppermere:company_den",
                      {"coppermere:company_den", "coppermere:company_tower_shaft", "coppermere:company_tower_cap"});
            composite("mill", "coppermere:mill", {"coppermere:mill", "coppermere:mill_upper"});
            composite("forge", "coppermere:forge", {"coppermere:forge", "coppermere:forge_stack_upper"});
            composite("mine", "coppermere:mine_portal", {"coppermere:mine_portal", "coppermere:mine_chamber",
                      "coppermere:mine_elbow", "coppermere:mine_passage", "coppermere:mine_rear"});
            data["native_composite_bounds"] = composite_bounds;
            auto bridge_dimensions = Json::array();
            for (std::size_t i = 0; i < crossings.size(); ++i) {
                const auto &bridge = crossings[i];
                const auto visual = bridge.visual;
                const auto size = mesh_bounds.at(visual).at("size_local_xyz").get<std::array<double, 3>>();
                bridge_dimensions.push_back({{"crossing", i}, {"name", bridge.name}, {"visual", visual},
                    {"recipe_width_m", size[0]}, {"instance_scale", bridge.scale},
                    {"placed_width_m", size[0] * bridge.scale},
                    {"recipe_length_m", size[2]}, {"placed_length_m", size[2] * bridge.scale},
                    {"deck_half_span_m", bridge.half_span()},
                    {"clear_walk_width_m", 2. * bridge.half_width()},
                    {"source_visible_recipe_width_m", 16.082},
                    {"source_visible_recipe_length_m", i < 2 ? 35.895 : 36.364},
                    {"qualification", "Source model dimensions before placed-instance scale; native deck elevation and measured submerged bed retained"}});
            }
            data["bridge_dimensions"] = bridge_dimensions;
            auto camps = Json::array();
            for (std::size_t team = 0; team < team_count; ++team)
                camps.push_back({{"team", team}, {"name", camp_halls[team].name},
                                  {"gate_fermi", space.fermi(field_.starts[team].gate)},
                                  {"graveyard_fermi", space.fermi(field_.starts[team].yard)},
                                  {"first_site", districts[coppermere::camps[team].first_site].name}});
            data["camps"] = camps;
            std::ofstream stream(options_.output / "fidelity.json");
            stream << data.dump(2) << '\n';
            if (!stream)
                throw std::runtime_error("Could not write fidelity diagnostic receipt");
            return;
        }
        if (water_only) {
            match_->watch();
            auto bodies = Json::array();
            unsigned id = 0;
            for (const auto &body : water_bodies()) {
                ++id;
                const auto &bounds = body.bounds;
                const auto center = Location{(bounds[0] + bounds[1]) * .5, (bounds[2] + bounds[3]) * .5,
                                             body.level}.native(space);
                const double diagonal = space.dist(Location{bounds[0], bounds[2], body.level}.native(space),
                                                    Location{bounds[1], bounds[3], body.level}.native(space));
                camera_.focus(center, std::max(35., diagonal * .72));
                camera_.yaw = pi;
                camera_.pitch = 1.52;
                double view_triangle_area = 0.;
                if (id == 19) {
                    // The depth maximum is almost exactly a source cell
                    // corner. Aim inside the actual clipped liquid face;
                    // an edge target puts the nearby tall cliff in the lens.
                    for (const auto &triangle : field_.terrain.recipe().layout->liquid_triangles) {
                        if (std::abs(triangle.level - body.level) > 1e-7)
                            continue;
                        const auto sum = triangle.bases[0] + triangle.bases[1] + triangle.bases[2];
                        const auto centroid = space.ground(sum * (1. / std::sqrt(-space.dot(sum, sum))));
                        const auto chart = space.fermi(centroid);
                        if (water_region(chart[0], chart[1]) != id)
                            continue;
                        const auto a = space.log(triangle.bases[0], triangle.bases[1]);
                        const auto b = space.log(triangle.bases[0], triangle.bases[2]);
                        const double ab = space.dot(a, b);
                        const double area = .5 * std::sqrt(std::max(0., space.dot(a, a) * space.dot(b, b) - ab * ab));
                        if (area > view_triangle_area) {
                            view_triangle_area = area;
                            camera_.focus(space.lift(centroid, body.level), 5.);
                        }
                    }
                    if (view_triangle_area == 0.)
                        throw std::runtime_error("Tiny water fragment has no exposed diagnostic triangle");
                    camera_.pitch = pi / 2;
                }
                const auto name = "water-body-" + std::to_string(id);
                shot(name.c_str(), true);
                const auto probe = field_.surface(body.deep_probe[0], body.deep_probe[1]);
                const double depth = field_.terrain.water_level_at(probe) - space.height(probe);
                bodies.push_back({{"id", id}, {"name", body.name}, {"normal_surface_m", body.level},
                                  {"source_maximum_depth_m", body.maximum_depth},
                                  {"native_probe_depth_m", depth}, {"probe_fermi", space.fermi(probe)},
                                  {"rendered_triangles", renderer_->stats().triangles},
                                  {"view_target_fermi", space.fermi(camera_.target)},
                                  {"view_range_m", camera_.distance}, {"view_yaw", camera_.yaw},
                                  {"view_pitch", camera_.pitch}, {"view_uses_deep_probe", false},
                                  {"view_position_fermi", space.fermi(camera_.view(space, aspect()).position)},
                                  {"view_target_method", id == 19 ? "largest exposed liquid triangle centroid" : "body bounds midpoint"},
                                  {"view_triangle_ground_tangent_area_m2", view_triangle_area},
                                  {"has_exposed_water", body.exposed}, {"capture", name + ".bmp"}});
            }
            camera_.focus(Location{0., 5., 15.}.native(space), 374.);
            camera_.yaw = pi;
            camera_.pitch = 1.49;
            shot("water-overview", true);
            for (const auto &bridge : crossings) {
                const auto center = bridge.center.native(space);
                camera_.focus(space.offset(center, 0, 1.3, 0), 32.);
                camera_.yaw = bridge.yaw - 1.05;
                camera_.pitch = .42;
                const auto name = "water-bridge-" + std::to_string(&bridge - crossings.data());
                shot(name.c_str(), true);
            }
            unsigned fall_id = 0;
            for (const auto &fall : cascades) {
                const auto center = fall.pool.native(space);
                camera_.focus(space.offset(center, 0, 5. * fall.scale, 0), std::max(22., 19. * fall.scale));
                camera_.yaw = field_.heading(space.ground(center), space.ground(fall.toward.native(space))) - .35;
                camera_.pitch = .42;
                const auto name = "water-fall-" + std::to_string(++fall_id);
                shot(name.c_str(), true);
            }
            for (const unsigned body_id : {3u, 1u}) {
                const auto &body = water_bodies()[body_id - 1];
                const auto bed = field_.surface(body.deep_probe[0], body.deep_probe[1]);
                camera_.focus(space.lift(space.ground(bed), space.height(bed) + 1.6), 0.);
                camera_.yaw = pi * .6;
                camera_.pitch = .04;
                const auto name = "water-bed-" + std::to_string(body_id);
                shot(name.c_str(), true);
            }
            std::ofstream stream(options_.output / "water.json");
            stream << Json{{"geometry", "native hyperboloid"}, {"bodies", bodies}, {"captures", files},
                           {"gpu", renderer_->stats().gpu},
                           {"swimming_movement_changed", false},
                           {"liquid_triangles", field_.terrain.recipe().layout->liquid_triangles.size()}}.dump(2) << '\n';
            if (!stream)
                throw std::runtime_error("Could not write water diagnostic receipt");
            return;
        }
        if (camera_only) {
            if (!match_->join(0, 1))
                throw std::runtime_error("Could not join the Archer camera diagnostic");
            auto &world = match_->world();
            world.ai = world.combat = false;
            while (match_->phase() == Phase::Preparation)
                match_->step();
            const auto body = world.possessed();
            const auto footing = field_.terrain.surface(space.offset(field_.objectives[stable].flag, 7, 0, 0));
            if (!world.teleport(body, footing))
                throw std::runtime_error("Could not place the Archer camera diagnostic outdoors");
            settings_.character_first_person = false;
            synchronize_player();
            camera_.orbit(0, -200);
            const double elevation = camera_.aim_elevation(false);
            match_->player_intent({.primary = true, .target = {}, .facing_yaw = camera_.yaw + pi,
                                   .facing = true, .facing_pitch = elevation, .secondary = true});
            for (unsigned tick = 0; tick < 28; ++tick)
                match_->step();
            synchronize_player();
            if (camera_.first_person || elevation < .7 ||
                std::abs(world.inspect(body)->facing_pitch - elevation) > 1e-6)
                throw std::runtime_error("Third-person upward aim did not reach the native Archer");
            shot("camera-01-third-upward");
            match_->player_intent({.target = {}, .facing_yaw = camera_.yaw + pi,
                                   .facing = true, .facing_pitch = elevation});
            match_->step();
            if (world.stats().shots == 0 || world.projectiles().empty())
                throw std::runtime_error("Third-person upward draw did not release a native arrow");
            camera_.toggle_first_person();
            settings_.character_first_person = true;
            camera_.pitch = elevation;
            synchronize_player();
            shot("camera-02-first-upward");
            // Let the native combat flag expire before requesting the mount.
            for (unsigned tick = 0; tick < 181; ++tick)
                match_->step();
            world.queue_player_mount(body);
            match_->step();
            synchronize_player();
            if (!world.inspect(body)->mount.casting() || camera_.first_person || !settings_.character_first_person ||
                camera_.toggle_first_person())
                throw std::runtime_error("Mount casting did not force third person and retain the view preference");
            camera_.pitch = .22;
            shot("camera-03-mount-cast-third");
            for (unsigned tick = 0; tick < 91; ++tick)
                match_->step();
            synchronize_player();
            if (!world.inspect(body)->mount.riding() || camera_.first_person)
                throw std::runtime_error("Mounted Archer did not retain third person");
            shot("camera-04-mounted-third");
            world.queue_player_mount(body);
            match_->step();
            synchronize_player();
            if (camera_.first_person || world.inspect(body)->mount.phase != MountPhase::Dismount)
                throw std::runtime_error("Dismount animation entered first person before the rider was back on foot");
            for (unsigned tick = 0; tick < 120 && world.inspect(body)->mount.phase == MountPhase::Dismount; ++tick)
                match_->step();
            synchronize_player();
            if (!camera_.first_person || !settings_.character_first_person ||
                world.inspect(body)->mount.phase != MountPhase::Foot)
                throw std::runtime_error("Dismount did not restore first person");
            shot("camera-05-dismount-first-restored");
            camera_.toggle_first_person();
            settings_.character_first_person = false;
            world.queue_player_mount(body);
            match_->step();
            synchronize_player();
            if (!world.inspect(body)->mount.casting())
                throw std::runtime_error("Third-person mount cancellation did not begin its native cast");
            world.queue_player_mount(body);
            match_->step();
            synchronize_player();
            if (camera_.first_person || world.inspect(body)->mount.traveling())
                throw std::runtime_error("Cancelling a mount cast did not retain third person");
            std::ofstream stream(options_.output / "camera.json");
            stream << Json{{"class", "core:archer"}, {"map", "coppermere:field"},
                           {"upward_aim_radians", elevation}, {"native_arrows_fired", world.stats().shots},
                           {"mount_forces_third_person", true}, {"mounted_first_person_blocked", true},
                           {"dismount_animation_retains_third_person", true},
                           {"dismount_restores_first_person", true}, {"cast_cancel_retains_third_person", true},
                           {"captures", files}}.dump(2) << '\n';
            if (!stream)
                throw std::runtime_error("Could not write the camera diagnostic receipt");
            return;
        }
        if (hud_only) {
            if (!match_->join(0, 0))
                throw std::runtime_error("Could not join the Coppermere HUD diagnostic");
            synchronize_player();
            auto states = Json::object();
            const auto capture_score = [&](const char *name) {
                shot(name);
                const auto state = report(field_, *match_);
                states[name] = {{"tick", match_->now()}, {"teams", state.at("teams")}, {"sites", state.at("sites")}};
            };
            capture_score("hud-player");

            auto &world = match_->world();
            world.ai = false;
            const auto advance = [&](Tick duration) {
                for (Tick tick = 0; tick < duration; ++tick)
                    match_->step();
            };
            advance(preparation_time);
            world.combat = false;
            std::array<std::vector<Handle>, team_count> soldiers;
            for (const auto handle : world.actors()) {
                const auto *actor = world.inspect(handle);
                if (actor && actor->faction >= 0 && actor->faction < int(team_count) && handle != world.possessed())
                    soldiers[actor->faction].push_back(handle);
            }
            const auto claim = [&](Handle body, std::size_t site, h3::Vec at) {
                if (!world.teleport(body, at) || !match_->request_channel(body, site))
                    throw std::runtime_error("Could not stage the HUD capture at " + std::string(districts[site].name));
            };
            constexpr std::array teams{0, 1, 1, 0, 1};
            std::array<std::size_t, team_count> assigned{};
            for (std::size_t site = 0; site < site_count; ++site) {
                const auto team = teams[site];
                claim(soldiers[team].at(assigned[team]++), site, field_.objectives[site].flag);
            }
            advance(channel_time + banner_delay);
            for (std::size_t site = 0; site < site_count; ++site)
                if (match_->rules().sites()[site].attacker != teams[site])
                    throw std::runtime_error("The HUD diagnostic did not contest all five flags");
            capture_score("hud-contested");

            advance(claim_time - banner_delay + seconds(360));
            const auto &score = match_->rules().scores();
            if (score[0].bases != 2 || score[1].bases != 3 || score[0].resources != 400 || score[1].resources != 600)
                throw std::runtime_error("The HUD diagnostic did not reach the expected 2–3 hold");
            capture_score("hud-scoring");

            const auto near_stables = field_.terrain.surface(space.offset(field_.objectives[stable].flag, 0, 0, -2));
            claim(soldiers[1].back(), stable, near_stables);
            advance(channel_time + banner_delay);
            if (match_->rules().sites()[stable].owner != 0 || match_->rules().sites()[stable].attacker != 1 ||
                score[0].bases != 1 || score[1].bases != 3)
                throw std::runtime_error("The HUD diagnostic did not distinguish a held base from an assault");
            capture_score("hud-assault");

            const auto claimant = world.possessed();
            const auto flag_approach = field_.terrain.surface(space.offset(field_.objectives[stable].flag, 2, 0, 0));
            if (!world.teleport(claimant, flag_approach) || !world.set_god(claimant, true))
                throw std::runtime_error("Could not stage blocked flag feedback");
            synchronize_player();
            capture_score("hud-flag-blocked-god");
            if (match_->flag_interaction_hint().empty() || !world.set_god(claimant, false) || !match_->interact())
                throw std::runtime_error("Blocked flag feedback did not recover into a legal channel");
            advance(30);
            const auto progress = match_->channel_fraction();
            if (!match_->interact() || match_->channel_fraction() != progress)
                throw std::runtime_error("Repeated flag activation reset capture progress");
            capture_score("hud-flag-channel-retry");
            match_->cancel_interaction();

            std::ofstream stream(options_.output / "score-hud.json");
            stream << states.dump(2) << '\n';
            if (!stream)
                throw std::runtime_error("Could not write the HUD diagnostic report");
            return;
        }
        const auto route_view = [&](const char *name, h3::Vec target, Location approach, double range,
                                    double pitch) {
            camera_.focus(target, range);
            camera_.yaw = field_.heading(target, field_.surface(approach));
            camera_.pitch = pitch;
            shot(name);
        };
        const auto interior_view = [&](h3::Vec from, h3::Vec toward, double pitch, const char *name) {
            camera_.focus(from, 0.);
            camera_.toggle_first_person();
            camera_.yaw = field_.heading(from, toward) + pi;
            camera_.pitch = pitch;
            shot(name, true);
        };
        const auto camp_view = [&](std::size_t team, const char *name) {
            const auto &start = field_.starts[team];
            const auto approach = start.point(field_.terrain, -6., 20.);
            camera_.focus(space.offset(start.gate, 0, 2.05, 0), 28.5);
            camera_.yaw = field_.heading(start.gate, approach);
            camera_.pitch = .17;
            shot(name, true);
        };
        const auto hall_views = [&](std::size_t team, const char *facade, const char *entry, const char *room,
                                    const char *outward, const char *tower_room) {
            const auto &hall = camp_halls[team];
            const auto origin = camp_hall_origin(space, hall);
            const double yaw = worksite_heading(space, hall);
            const auto point = [&](double x, double y, double z) {
                return space.offset(origin, x * 1.40, y - hall_recipe_origin_lift, z * 1.18, yaw);
            };
            camera_.focus(point(-1.65, 11.0, .15), 36.5);
            camera_.yaw = yaw + (team == 0 ? .32 : .53);
            camera_.pitch = -.13;
            shot(facade, true);
            interior_view(point(.65, 2.9, 6.15), point(-3.68, 2.9, 3.61), -.02, entry);
            interior_view(point(-7.1, 3.1, -.8), point(4.7, 3.1, -4.3), -.055, room);
            interior_view(point(-1.34, 2.91, 2.52), point(.28, 2.91, 7.2), -.065, outward);
            interior_view(point(-5.5, 2.91, 4.65), point(-6.56, 2.91, .35), -.05, tower_room);
        };
        shot("deployment");
        camp_view(0, "blue-camp-closed");
        camp_view(1, "red-camp-closed");
        hall_views(0, "blue-hall-exterior", "blue-hall-entry", "blue-hall-main", "blue-hall-exit", "blue-hall-store");
        hall_views(1, "red-den-exterior", "red-den-entry", "red-den-main", "red-den-exit", "red-den-store");
        if (!match_->join(0, 0))
            throw std::runtime_error("Could not join a rendered deployment");
        synchronize_player();
        shot("starting-gate");
        auto &world = match_->world();
        const auto body = world.possessed();
        const double health = world.inspect(body)->values.health();
        world.damage_value(body, Value::HealthCurrent, health - 8);
        shot("starting-gate-low-health");
        world.restore_value(body, Value::HealthCurrent, health);
        console_.set_open(true);
        const auto tick = world.stats().ticks;
        advance(.1);
        if (world.stats().ticks != tick || !console_.buffer.submit(world, "player.getav health", {}, console_policy_).success ||
            console_.buffer.submit(world, "spawn core:swordsman 0", {}, console_policy_).success)
            throw std::runtime_error("Coppermere console did not preserve the paused fixed-roster session");
        shot("native-console");
        console_.set_open(false);
        for (Tick i = 0; i < preparation_time; ++i)
            match_->step();
        shot("starting-gate-open");
        constexpr std::array pickup_sites{stable, forge, farm};
        constexpr std::array pickup_views{"powerup-fury", "powerup-renewal", "powerup-swiftness"};
        for (std::size_t i = 0; i < pickup_sites.size(); ++i) {
            const auto p = field_.objectives[pickup_sites[i]].pickup;
            const auto feet = field_.terrain.surface(space.offset(p, 2.4, 0., 3.2));
            camera_.focus(space.offset(feet, 0., 1.66, 0.));
            camera_.first_person = true;
            camera_.yaw = field_.heading(feet, p) + pi;
            camera_.pitch = -.21;
            shot(pickup_views[i], true);
        }
        camera_.first_person = false;
        match_->watch();
        camp_view(0, "blue-camp-open");
        camp_view(1, "red-camp-open");
        for (const auto handle : world.actors())
            if (const auto *horse = world.inspect(handle); horse && horse->faction == mounts_faction) {
                camera_.focus(space.offset(horse->position, 0, 1.18, 0), 6.0);
                camera_.yaw = horse->yaw - 1.05;
                camera_.pitch = .22;
                shot("camp-horse");
                break;
            }
        for (Tick i = 0; i < seconds(175); ++i)
            match_->step();
        battle_overview();
        shot("overview");
        camera_.focus(field_.surface(0, 4.), 374.);
        camera_.yaw = pi;
        camera_.pitch = pi / 2 - .015;
        shot("north-up-overview", true);
        route_view("outer-ridge", field_.surface(-217., -72.), {-166., -72., 0.}, 68., .42);
        route_view("mine-descent", field_.surface(mine_descent[2]), mine_descent[0], 35., .35);
        route_view("blacksmith-downhill", field_.surface(-62., -43.), {-43., -22., 0.}, 32., .32);
        hud_.map = true;
        shot("battle-map");
        hud_.map = false;
        constexpr std::array names{"stables", "blacksmith", "farm", "lumber-mill", "gold-mine"};
        constexpr std::array yaws{-1.90, -2.65, .72, 2.73, -.87};
        constexpr std::array zooms{38., 55., 48., 54., 27.};
        for (std::size_t i = 0; i < site_count; ++i) {
            camera_.focus(field_.objectives[i].flag, zooms[i]);
            camera_.yaw = yaws[i];
            camera_.pitch = i == mine ? .66 : i == mill ? .55 : .46;
            shot(names[i]);
        }
        route_view("north-bridge-approach", field_.surface(0, 96), {1.3, 145, 0}, 41, .26);
        route_view("south-bridge-profile", crossings[1].center.native(space), {48., -116., 0}, 40, .30);
        route_view("east-bridge-approach", crossings[3].center.native(space), {188., -128., 0}, 37, .30);
        const auto west_bridge = stable_crossing.center.native(space);
        route_view("west-bridge-from-mill", west_bridge, {-196.9, 74.1, 0}, 28, .18);
        route_view("west-bridge-from-stables", west_bridge, {-202.7, 110.1, 0}, 29, .24);
        route_view("west-bridge-bank", west_bridge, {-159., 92., 0}, 37, .17);
        camera_.focus(west_bridge, 72);
        camera_.yaw = 0.;
        camera_.pitch = 1.49;
        shot("west-bridge-overhead");
        route_view("mill-cleft", field_.surface(-190, -59), {-192., -26., 0}, 37, .20);
        route_view("mill-stables-hillside", field_.surface(-211, -46), {-216., -83., 0}, 75, .85);
        route_view("mine-bench", field_.surface(139, 122), {113., 101., 0}, 36, .31);
        route_view("mine-apron", space.offset(field_.surface(143, 125), 0, 3.3, 0), {114., 99., 0}, 45, .35);
        route_view("mine-cliff-top", field_.surface(100.5, 69), {76., 56., 0}, 34, .39);
        route_view("mine-cliff-profile", field_.surface(100.5, 69), {123., 94., 0}, 36, .55);
        route_view("east-pools", Location{196., -12., 1.}.native(space), {141., -26., 0}, 113, .92);
        route_view("farm-bridge-inlet", Location{218., -77., 8.}.native(space), {171., -120., 0}, 62, .56);
        route_view("mill-lake-face", field_.surface(-145., -83.), {-75., -66., 0}, 82, .27);
        route_view("stable-paddock", field_.surface(-179.5, 122.2), {-175., 103., 0}, 37, .64);
        route_view("stable-graveyard", field_.objectives[stable].yard, {-137.5, 142., 0}, 25, .58);
        route_view("farm-field", field_.surface(farm_field), {176., -132., 0}, 45, .59);
        route_view("farm-backyard", field_.surface(178., -150.), {149., -174., 0}, 43, .55);
        route_view("farm-graveyard", field_.objectives[farm].yard, {178., -102., 0}, 32, .55);
        route_view("forge-graveyard", field_.objectives[forge].yard, {58., 30., 0}, 30, .49);
        route_view("mill-graveyard", field_.objectives[mill].yard, {-183., -183., 0}, 29, .50);
        route_view("mine-graveyard", field_.objectives[mine].yard, {180., 172., 0}, 31, .55);
        route_view("mill-cutting-ground", field_.surface(-170., -171.), {-129., -164., 0}, 52, .48);
        route_view("mine-water-wagon", field_.surface(172., 108.), {158., 87., 0}, 22, .39);
        for (std::size_t i = 0; i < 3; ++i) {
            const auto &fall = cascades[i == 0 ? 3 : i == 1 ? 12 : 15];
            const auto pool = fall.pool.native(space);
            camera_.focus(space.offset(pool, 0, 5.0 * fall.scale, 0), i == 2 ? 43. : 74.);
            camera_.yaw = field_.heading(space.ground(pool), space.ground(fall.toward.native(space))) - .22;
            camera_.pitch = .17;
            constexpr std::array names{"northwest-falls", "southeast-falls", "east-pool-falls"};
            shot(names[i]);
            if (i == 2) {
                for (Tick tick = 0; tick < seconds(1) / 2; ++tick)
                    match_->step();
                shot("east-pool-falls-flow");
                shot("east-pool-falls-paused");
            }
        }
        for (std::size_t team = 0; team < camp_tunnels.size(); ++team) {
            const auto &mouth = camp_tunnels[team];
            const auto center = mouth.floor.native(space);
            camera_.focus(space.offset(center, 0, 3.2, 0), 23.);
            camera_.yaw = mouth.yaw - .30;
            camera_.pitch = .19;
            shot(team == 0 ? "blue-rear-tunnel" : "red-rear-tunnel");
            route_view(team == 0 ? "blue-camp-graves" : "red-camp-graves", field_.starts[team].yard,
                       camps[team].gate, 29., .52);
        }
        route_view("farm-windpump", space.offset(farm_windpump.center.native(space), 0, 9., 0),
                   {150., -126., 0}, 29., .22);
        route_view("mill-overlook", space.offset(field_.objectives[mill].flag, 0, 1.65, 0),
                   {-160., -138., 0}, 22, .37);
        route_view("forge-banner", space.offset(field_.objectives[forge].flag, 0, 3.8, 0),
                   {-57., -28., 0}, 27, .13);
        route_view("mine-handcart", space.offset(field_.surface(mine_cart_bench), 0, .84, 0),
                   {119.5, 121.9, 0}, 16, .36);
        constexpr std::array facades{"stable-facade", "forge-facade", "farm-facade", "mill-facade",
                                     "mine-facade"};
        constexpr std::array ranges{26., 38., 35., 35., 42.};
        constexpr std::array angles{-.55, -.53, .42, .66, -.51};
        for (std::size_t i = 0; i < worksites.size(); ++i) {
            const auto &site = worksites[i];
            const auto center = site.center.native(space);
            const auto yaw = worksite_heading(space, site);
            const auto focus = i == mine ? space.offset(center, 0, .4, 6.1, yaw)
                                         : space.offset(center, 0, i == farm ? 4.0 : 3.2, 0);
            camera_.focus(focus, ranges[i]);
            camera_.yaw = yaw + angles[i];
            camera_.pitch = i == mine || i == farm ? .22 : .14;
            shot(facades[i]);
        }
        const auto mill_center = worksites[mill].center.native(space);
        const auto mill_yaw = worksite_heading(space, worksites[mill]);
        camera_.focus(space.offset(mill_center, -2., .7, 2.3, mill_yaw), 13.);
        camera_.yaw = mill_yaw - .57;
        camera_.pitch = .19;
        shot("mill-slanted-deck");
        const auto hoist = field_.terrain.surface(space.offset(mill_center, 13.6, 0., -.75, mill_yaw));
        route_view("mill-hoist", space.offset(hoist, 0, 3.0, 0), districts[mill].flag, 21., .21);
        const auto gallery = mine_gallery.native(space);
        const auto gallery_yaw = worksite_heading(space, worksites[mine]);
        camera_.focus(space.offset(gallery, 0., -.35, -12.5, gallery_yaw), 9.7);
        camera_.yaw = gallery_yaw - .16;
        camera_.pitch = .14;
        shot("mine-entry-ramp");
        camera_.focus(space.offset(gallery, .8, -.86, -17., gallery_yaw), 0.);
        camera_.toggle_first_person();
        camera_.yaw = gallery_yaw + .12;
        camera_.pitch = -.03;
        shot("mine-inner-chamber");
        const auto inner_point = [&](std::size_t section, double x, double z) {
            const auto center = mine_section_origin(space, mine_sections[section]);
            return space.offset(center, x, 1.58, z, mine_section_heading(space, center));
        };
        interior_view(inner_point(1, 3.15, -1.4), inner_point(1, -4., -2.4), -.035, "mine-elbow");
        interior_view(inner_point(2, .45, 2.1), inner_point(3, 0., -4.4), -.035, "mine-deep-passage");
        interior_view(inner_point(3, -2.35, 8.5), inner_point(3, 2.1, -6.5), -.015, "mine-rear-chamber");
        const auto smith = worksites[forge].center.native(space);
        const auto smith_yaw = worksite_heading(space, worksites[forge]);
        const auto smith_eye = [&](double x, double z) { return space.offset(smith, x, 2.12, z, smith_yaw); };
        interior_view(smith_eye(-3.55, -9.3), smith_eye(-1.5, 2.9), -.05, "forge-rear-entry");
        interior_view(smith_eye(4.0, 2.5), smith_eye(-4.2, -7.1), -.03, "forge-interior");

        auto data = report(field_, *match_);
        // Use the ordinary key/text event path while the local match keeps
        // running. Stage the sighting away from the gate and the flag props.
        reset();
        if (!match_->join(0, 0))
            throw std::runtime_error("Could not join the perception capture");
        for (Tick i = 0; i < preparation_time; ++i)
            match_->step();
        auto &scene_world = match_->world();
        scene_world.ai = false;
        const auto observer = scene_world.possessed();
        const auto at = field_.surface(-184.6, 126.9);
        const auto ahead = field_.terrain.surface(space.offset(at, -1.3, 0, -4.7, 0.));
        Handle infiltrator;
        for (const auto handle : scene_world.actors())
            if (const auto *actor = scene_world.inspect(handle); actor && actor->faction == 1 &&
                catalog_.units.at(actor->base).has(Capability::Sneak)) {
                infiltrator = handle;
                break;
            }
        if (!scene_world.teleport(observer, at) || !scene_world.teleport(infiltrator, ahead) ||
            !scene_world.use_secondary(infiltrator))
            throw std::runtime_error("Could not stage the rendered stealth encounter");
        const auto *enemy = scene_world.inspect(infiltrator);
        if (!enemy || shows_nameplate(scene_world, *enemy, 0) || !shows_nameplate(scene_world, *enemy, 1))
            throw std::runtime_error("Sneak did not distinguish enemy and ally nameplates");
        settings_.nameplates = true;
        focused_ = true;
        synchronize_player();
        const double aim = field_.heading(at, ahead);
        camera_.yaw = field_.heading(at, field_.terrain.surface(space.offset(at, 0, 0, -5.))) - pi;
        camera_.pitch = .22;
        camera_.distance = 6.1;
        const auto has_plate = [&] {
            return std::find(overlays_.nameplates_drawn.begin(), overlays_.nameplates_drawn.end(), infiltrator) !=
                   overlays_.nameplates_drawn.end();
        };
        match_->player_intent({.target = {}, .facing_yaw = aim + pi, .facing = true});
        match_->step();
        if (scene_world.visible_to_player(*scene_world.inspect(infiltrator)))
            throw std::runtime_error("The player could see the hidden enemy before turning toward it");
        shot("sneak-unseen");
        const auto before_glimpse = renderer_->stats().visible_actors;
        match_->player_intent({.target = {}, .facing_yaw = aim, .facing = true});
        match_->step();
        if (!scene_world.visible_to_player(*scene_world.inspect(infiltrator)))
            throw std::runtime_error("The player did not acquire the rendered enemy shimmer on the next tick");
        if (shows_nameplate(scene_world, *scene_world.inspect(infiltrator), 0))
            throw std::runtime_error("The detected enemy shimmer exposed its nameplate");
        shot("sneak-spotted");
        if (has_plate() || renderer_->stats().visible_actors != before_glimpse + 1)
            throw std::runtime_error("The renderer did not draw just the enemy shimmer");
        if (!scene_world.damage_actor(infiltrator, 2, 0))
            throw std::runtime_error("Could not reveal the rendered Infiltrator");
        for (Tick tick = 0; tick < 12; ++tick)
            match_->step();
        if (!shows_nameplate(scene_world, *scene_world.inspect(infiltrator), 0))
            throw std::runtime_error("The revealed enemy did not regain its nameplate");
        shot("sneak-revealed");
        if (!has_plate())
            throw std::runtime_error("The renderer did not draw the revealed enemy nameplate");
        if (!match_->take_control(infiltrator))
            throw std::runtime_error("Could not capture the player's own Sneak");
        for (Tick tick = 0; tick < seconds(2); ++tick)
            match_->step();
        if (!scene_world.use_secondary(infiltrator))
            throw std::runtime_error("Could not re-enter Sneak for the player view");
        for (Tick tick = 0; tick < 12; ++tick)
            match_->step();
        synchronize_player();
        const auto look_back = field_.heading(ahead, at);
        camera_.yaw = look_back - pi;
        camera_.pitch = .175;
        camera_.distance = 5.1;
        shot("sneak-self");
        if (scene_world.detection_threat(infiltrator).exposure != StealthExposure::Spotted)
            throw std::runtime_error("The frontal observer did not produce the player's Spotted indicator");
        const auto farther = field_.terrain.surface(space.exp(at, space.log(at, ahead) * 1.35));
        if (!scene_world.teleport(infiltrator, farther))
            throw std::runtime_error("Could not stage the warning distance for the Sneak indicator");
        match_->step();
        synchronize_player();
        if (scene_world.detection_threat(infiltrator).exposure != StealthExposure::NearDetection)
            throw std::runtime_error("The player's Sneak indicator skipped the near-detection warning");
        shot("sneak-warning");
        const auto behind = field_.terrain.surface(space.exp(at, space.log(at, ahead) * -.8));
        if (!scene_world.teleport(infiltrator, behind))
            throw std::runtime_error("Could not stage the observer's blind side");
        for (Tick tick = 0; tick < seconds(4); ++tick)
            match_->step();
        synchronize_player();
        camera_.yaw = aim - pi;
        if (scene_world.detection_threat(infiltrator).exposure != StealthExposure::Hidden)
            throw std::runtime_error("The Sneak indicator did not return to Hidden");
        shot("sneak-hidden");

        const auto push_event = [](SDL_Event &event) {
            if (!SDL_PushEvent(&event))
                throw std::runtime_error("Could not queue a diagnostic chat event");
        };
        const auto key_event = [&](bool down) {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.windowID = SDL_GetWindowID(window_);
            event.key.scancode = SDL_SCANCODE_RETURN;
            event.key.key = SDLK_RETURN;
            push_event(event);
        };
        const auto frame = [&] {
            poll();
            begin_frame();
            advance(limits::step);
            apply(draw_frame());
            runtime_.swap();
        };
        // The diagnostic uses a hidden window. Queue synthetic focus after
        // earlier platform events so the chat runs through normal routing.
        SDL_Event focus{};
        focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        focus.window.windowID = SDL_GetWindowID(window_);
        push_event(focus);
        const auto type_message = [&](const char *message, const char *compose_capture = nullptr) {
            const auto previous = scene_world.team_chat(1).size();
            key_event(true);
            frame();
            key_event(false);
            frame();
            if (!chat_.open())
                throw std::runtime_error("Could not focus the team chat input");
            SDL_Event typed{};
            typed.type = SDL_EVENT_TEXT_INPUT;
            typed.text.windowID = SDL_GetWindowID(window_);
            typed.text.text = message;
            push_event(typed);
            frame();
            if (compose_capture)
                shot(compose_capture);
            key_event(true);
            frame();
            key_event(false);
            frame();
            const auto lines = scene_world.team_chat(1);
            if (chat_.open() || lines.size() != previous + 1 || lines.back().text != message ||
                !scene_world.team_chat(0).empty())
                throw std::runtime_error(std::string("Team chat input did not deliver: ") + message);
        };
        type_message("Watching the Stables road", "team-chat-compose");
        shot("team-chat-sent");
        data["stealth_and_chat"] = {{"player_detected_enemy", true}, {"player_sneak_indicators", true},
                                    {"chat_enter_and_text", true},
                                    {"concealed_enemy_name_hidden", true}, {"revealed_enemy_name_restored", true},
                                    {"other_team_messages", scene_world.team_chat(0).size()}};
        if (scene_world.chat_model_enabled()) {
            const auto *speaker = scene_world.inspect(scene_world.possessed());
            const auto bodies = scene_world.actors();
            const auto bot = std::find_if(bodies.begin(), bodies.end(), [&](Handle body) {
                const auto *actor = scene_world.inspect(body);
                return actor && actor->faction == speaker->faction && body != speaker->handle;
            });
            if (bot == bodies.end() || !scene_world.send_team_chat(*bot, "3 inc Lumber Mill"))
                throw std::runtime_error("Could not submit the diagnostic NPC chat");
            const auto deadline = Clock::now() + std::chrono::seconds(45);
            const auto heard_bot = [&] {
                return std::any_of(scene_world.chat_signals(speaker->faction).begin(),
                                   scene_world.chat_signals(speaker->faction).end(), [&](const auto &signal) {
                    return signal.source == *bot && signal.site == "lumber_mill" && signal.kind == ChatKind::Incoming;
                });
            };
            while (!heard_bot() && scene_world.chat_model_enabled() && Clock::now() < deadline) {
                runtime_.team_chat.advance(scene_world);
                SDL_Delay(10);
            }
            if (!heard_bot() || !scene_world.chat_signals(0).empty())
                throw std::runtime_error("Frozen model missed the diagnostic NPC line or crossed team boundaries");
            data["stealth_and_chat"]["npc_inference"] = true;
            data["stealth_and_chat"]["logs"] = utf8_path(runtime_.team_chat.log_directory());
            shot("team-chat-npc");
            const auto report_at = [&](Handle author, std::string_view site) {
                const auto signals = scene_world.chat_signals(speaker->faction);
                return std::any_of(signals.begin(), signals.end(), [&](const auto &signal) {
                    return signal.source == author && signal.kind == ChatKind::Incoming && signal.site == site;
                });
            };
            const auto report_step = [&](const char *text, std::string_view area, bool expected) {
                type_message(text);
                const auto until = Clock::now() + std::chrono::seconds(8);
                while (report_at(speaker->handle, area) != expected &&
                       scene_world.chat_model_enabled() && Clock::now() < until) {
                    runtime_.team_chat.advance(scene_world);
                    SDL_Delay(10);
                }
                if (report_at(speaker->handle, area) != expected)
                    throw std::runtime_error(std::string("Chat report did not update after ") + text);
            };
            report_step("inc 5 lm", "lumber_mill", true);
            const auto call = scene_world.chat_reading(speaker->faction);
            if (!call || call->text != "5 incoming at Lumber Mill" || scene_world.chat_reading(0))
                throw std::runtime_error("Incoming interpretation note is missing or visible to the wrong team");
            shot("team-chat-interpreted");
            report_step("I mean GM", "gold_mine", true);
            const auto correction = scene_world.chat_reading(speaker->faction);
            if (!correction || correction->text != "Corrected Lumber Mill to Gold Mine")
                throw std::runtime_error("Correction interpretation note is missing");
            shot("team-chat-corrected");
            report_step("nvm", "gold_mine", false);
            const auto withdrawn = scene_world.chat_reading(speaker->faction);
            if (!withdrawn || withdrawn->text != "Withdrew report at Gold Mine")
                throw std::runtime_error("Withdrawal interpretation note is missing");
            shot("team-chat-withdrawn");
            data["stealth_and_chat"]["player_report_corrected_and_withdrawn"] = true;
            data["stealth_and_chat"]["interpretation_note"] = true;
        } else {
            type_message("inc 1 bs");
            type_message("nvm");
        }
        const auto lines = scene_world.team_chat(1);
        const auto first = lines.size() - 3;
        if (lines.back().tick - lines[first].tick >= seconds(1))
            throw std::runtime_error("The rapid chat diagnostic took too many simulation ticks");
        data["stealth_and_chat"]["rapid_followup_ticks"] = lines.back().tick - lines[first].tick;
        shot("team-chat-rapid-followups");
        data["captures"] = files;
        data["gpu"] = renderer_->stats().gpu;
        data["grass_tufts"] = renderer_->stats().grass_tufts;
        data["frame_width"] = width_;
        data["frame_height"] = height_;
        save_report(options_.output, data);
    }

  private:
    bool paused() const {
        return console_.open || hud_.paused || match_->phase() == Phase::Complete;
    }
    bool blocked() const {
        return camera_.death_hold || paused() || hud_.map || hud_.scores || match_->phase() == Phase::Deployment || !focused_ || input_.binding() || chat_.open() ||
               runtime_.feedback.open();
    }
    double alpha() const {
        return paused() || runtime_.feedback.open() ? 1. : std::clamp(accumulator_ / limits::step, 0., 1.);
    }

    void clear_controls() {
        input_.clear();
        match_->player_intent({.target = {}, .cancelled = true});
        primary_tap_ = ability_tap_ = secondary_tap_ = controller_aim_ = false;
        class_taps_ = 0;
    }

    void battle_overview() {
        camera_.focus(field_.surface(0, -12), 373);
        camera_.yaw = pi + .035;
        camera_.pitch = 1.18;
    }

    void configure_combat_ai() {
        const auto user = options_.settings.empty() ? options_.output / "user" : options_.settings.parent_path();
        runtime_.combat_models.use_profile(options_.assets, user);
        combat_session_.configure(match_->world(), options_.assets, user, settings_, options_.adaptive_combat,
                                  options_.capture ? 0 : team_count);
        hud_.combat_ai_error = combat_session_.error();
    }

    void ensure_activate_binding() {
        if (input_.binding(Action::Activate) == SDL_SCANCODE_UNKNOWN) {
            constexpr std::array actions{
                Action::Forward, Action::Back,     Action::Left,      Action::Right,   Action::Rise,
                Action::Descend, Action::Pause,    Action::Freecam,   Action::Possess, Action::Ability,
                Action::Focus,   Action::Overview, Action::Council,   Action::Menu,    Action::FirstPerson,
                Action::Jump,    Action::Sprint,   Action::Secondary, Action::Atlas, Action::FastForward,
                Action::Mount};
            for (int code = SDL_SCANCODE_E; code < SDL_SCANCODE_COUNT; ++code)
                if (code != SDL_SCANCODE_F11 && SDL_GetScancodeName(static_cast<SDL_Scancode>(code))[0] != '\0' &&
                    std::none_of(actions.begin(), actions.end(),
                                 [&](Action action) { return input_.binding(action) == code; })) {
                    input_.set_binding(Action::Activate, code);
                    break;
                }
        }
    }

    void save_settings() {
        runtime_.remember_window_settings(settings_);
        auto saved = settings_;
        saved.speed = saved_speed_;
        if (options_.adaptive_combat.mode)
            saved.combat_ai_mode = saved_combat_mode_;
        if (saved_teams_) restore_field_teams(saved,*saved_teams_);
        saved.save(options_.settings, saved_input_);
    }

    void reset(std::unique_ptr<Match> prepared = {}) {
        const bool bonus_weekend = match_ && match_->rules().bonus_weekend();
        combat_session_.finish();
        if (prepared) match_ = std::move(prepared);
        else match_ = std::make_unique<Match>(catalog_, field_, bonus_weekend, settings_.spawn_rosters(catalog_.factions),
                                              RouteOptions{.compute = routes_.compute.get()});
        runtime_.team_chat.attach(match_->world(), options_.settings.empty() ? options_.output : options_.settings.parent_path());
        audio_->clear_world();
        scene_.reset(match_->world());
        motion_.clear();
        overlays_ = {};
        chat_.close();
        console_.set_open(false);
        hud_ = {};
        configure_combat_ai();
        previous_player_ = selected_ = {};
        last_notice_ = 0;
        camera_.map_radius = field_.terrain.playable_radius();
        camera_.far_distance = 1080;
        battle_overview();
        clear_controls();
        accumulator_ = 0;
    }

    void menu() {
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            return;
        if (chat_.open()) {
            chat_.close();
            clear_controls();
            return;
        }
        if (console_.open) {
            console_.set_open(false);
            clear_controls();
            return;
        }
        if (hud_.map || hud_.scores)
            hud_.map = hud_.scores = false;
        else if ((hud_.paused || match_->phase() == Phase::Deployment) && hud_.menu_navigation.back()) {
            // Return to the parent page before closing the menu.
        } else if (match_->phase() == Phase::Deployment || match_->phase() == Phase::Complete)
            return;
        else {
            hud_.paused = !hud_.paused;
            hud_.menu_navigation.show(GameMenuPage::Root);
        }
        clear_controls();
    }

    void toggle_panel(bool score) {
        if (console_.open || match_->phase() == Phase::Complete)
            return;
        if (score) {
            hud_.scores = !hud_.scores;
            hud_.map = false;
        } else {
            hud_.map = !hud_.map;
            hud_.scores = false;
        }
        clear_controls();
    }

    void begin_frame() {
        drawable_size(window_, &width_, &height_);
        width_ = std::max(1, width_);
        height_ = std::max(1, height_);
        runtime_.icons.prepare(catalog_);
        runtime_.new_frame();
        const auto display = ImGui::GetIO().DisplaySize;
        const float scale = hud_viewport_scale(display.x, display.y, settings_.ui_scale);
        if (scale != scale_) {
            style_hud(scale);
            scale_ = scale;
        }
        ImGui::NewFrame();
    }

    bool poll() {
        input_.begin_frame();
        double dx = 0, dy = 0, zoom = 0;
        SDL_Event event;
        const auto &io = ImGui::GetIO();
        while (runtime_.poll(event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                quit_ = true;
                break;
            }
            if (!options_.capture && input_.fast_forward_requested(event) && match_->phase() != Phase::Deployment &&
                match_->phase() != Phase::Complete)
                return true;
            const auto route = runtime_.route_event(event, input_);
            if (route != AppRuntime::EventRoute::Scene) {
                if (route == AppRuntime::EventRoute::ConsoleToggle || route == AppRuntime::EventRoute::FeedbackToggle) {
                    chat_.close();
                    match_->cancel_interaction();
                    clear_controls();
                }
                continue;
            }
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
                focused_ = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
                if (!focused_) {
                    chat_.close();
                    clear_controls();
                }
            }
            if (chat_.shortcut(event, input_, !blocked() && match_->world().possessed() && !io.WantTextInput)) {
                clear_controls();
                continue;
            }
            if (input_.binding()) {
                const auto result = input_.rebind_event(event, saved_input_);
                if (result != RebindResult::Waiting) {
                    if (result != RebindResult::Cancelled) {
                        input_ = saved_input_;
                        ensure_activate_binding();
                        if (result == RebindResult::Changed && !options_.settings.empty() &&
                            !options_.capture && !options_.profile_seconds)
                            save_settings();
                    }
                    continue;
                }
            }
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && focused_ && !io.WantTextInput) {
                const auto key = event.key.scancode;
                if (key == SDL_SCANCODE_ESCAPE || key == input_.binding(Action::Menu) ||
                    key == input_.binding(Action::Pause))
                    menu();
                else if (key == input_.binding(Action::Atlas))
                    toggle_panel(false);
                else if (key == input_.binding(Action::Council))
                    toggle_panel(true);
            }
            input_.event(event, blocked() || io.WantTextInput);
            if (focused_ && !io.WantCaptureMouse && event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                event.button.button == SDL_BUTTON_LEFT &&
                (console_.open || (!blocked() && match_->player_team() < 0))) {
                const auto &world = match_->world();
                const auto spectator = spectator_view(world, overlays_.spectated, camera_,
                    settings_.character_first_person, aspect(), &motion_, alpha());
                const auto view = spectator ? spectator->camera : camera_.view(field_.terrain.space(), aspect());
                const auto hidden = spectator ? spectator->hidden : camera_.first_person ? world.possessed() : Handle{};
                selected_ = pick_object(world, view, event.button.x, event.button.y, io.DisplaySize.x,
                                        io.DisplaySize.y, hidden);
                if (console_.open) {
                    console_.select_target(world, selected_);
                    console_.focus = true;
                }
            }
            if (blocked() || input_.down(Action::HudCursor) || (io.WantCaptureMouse && !window_relative_mouse(window_)))
                continue;
            const auto &world = match_->world();
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_RIGHT && world.possessed())
                secondary_tap_ = true;
            if (event.type == SDL_EVENT_MOUSE_MOTION &&
                (world.possessed() || (event.motion.state & SDL_BUTTON_RMASK))) {
                dx += event.motion.xrel;
                dy += event.motion.yrel;
            }
            if (event.type == SDL_EVENT_MOUSE_WHEEL)
                zoom += event.wheel.y;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
                primary_tap_ = true;
        }
        if (!blocked() && !overlays_.spectated) {
            camera_.orbit(dx, dy, false, settings_.mouse_aim_sensitivity);
            camera_.zoom(zoom * .10, 4.4);
        }
        if (dx != 0 || dy != 0)
            controller_aim_ = false;
        return false;
    }

    void synchronize_player() {
        const auto &world = match_->world();
        if (hold_death_camera(camera_, world, previous_player_, alpha())) return;
        overlays_.sync_spectator(world);
        const auto &space = field_.terrain.space();
        if (const auto *actor = world.inspect(world.possessed())) {
            if (previous_player_ != actor->handle) {
                camera_.focus(actor->position, 7.3);
                camera_.yaw = pi + (match_->phase() == Phase::Preparation
                                        ? field_.starts[actor->faction].heading(field_.terrain, actor->position)
                                        : actor->yaw);
                camera_.pitch = .33;
                if (settings_.character_first_person)
                    camera_.toggle_first_person();
                previous_player_ = actor->handle;
            }
            camera_.set_mounted(actor->mount.phase != MountPhase::Foot);
            const auto pose = motion_.pose(world, actor->handle, alpha());
            const auto feet = pose ? pose->position : actor->position;
            const auto eye = camera_.first_person ? CameraRig::eye_height : CameraRig::orbit_height;
            const auto crouch = motion_.art(world, *actor, WeaponStyle::Blade, feet, alpha()).crouch;
            const double art_time = world.time() - (1 - alpha()) * limits::step;
            camera_.track(space, activity_camera_target(space, *actor, feet, eye - sneak_crouch * crouch,
                                                       art_time, camera_.first_person), true);
        } else if (const auto yard = match_->waiting_at()) {
            if (!previous_player_ && space.dist(camera_.target, *yard) < .01)
                return;
            camera_.focus(*yard, 18);
            camera_.pitch = .66;
            previous_player_ = {};
        } else if (previous_player_) {
            camera_.focus(camera_.target, 28);
            previous_player_ = {};
        }
    }

    void announce() {
        for (const auto &notice : match_->notices())
            if (notice.sequence > last_notice_) {
                if (notice.cue == Cue::Victory && notice.team < 0)
                    audio_->emit_bound("coppermere:draw");
                else
                    audio_->emit_mode("coppermere", static_cast<std::size_t>(notice.cue), {}, notice.team == 1);
                last_notice_ = notice.sequence;
            }
    }

    void advance(double delta) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        const auto pad = runtime_.gamepad.sample(blocked(), bool(world.possessed()), camera_.free);
        overlays_.controller = runtime_.gamepad.name();
        if (hud_.controller && !pad.connected)
            clear_controls();
        hud_.controller = pad.connected;
        if (focused_ && pad.hit(Action::Menu) && !input_.binding() && !runtime_.feedback.open())
            menu();
        if (focused_ && pad.hit(Action::Atlas) && !input_.binding())
            toggle_panel(false);
        const bool scripted = !options_.profile_camera.empty();
        const bool profile_blocked = paused() || hud_.map || hud_.scores || match_->phase() == Phase::Deployment ||
                                     input_.binding() || chat_.open() || runtime_.feedback.open() || ImGui::GetIO().WantTextInput;
        const bool admitted = scripted ? !profile_blocked : !blocked() && !ImGui::GetIO().WantTextInput;
        const bool hud_cursor = admitted && input_.down(Action::HudCursor);
        // Generated profile motion must not capture the user's physical mouse.
        const bool relative = admitted && !scripted && bool(world.possessed()) && !hud_cursor;
        if (window_relative_mouse(window_) != relative)
            set_window_relative_mouse(window_, relative);
        if (!admitted)
            clear_controls();
        if (paused() || runtime_.feedback.open() || match_->phase() == Phase::Deployment) {
            accumulator_ = 0;
            return;
        }
        const auto down = [&](Action action) {
            return admitted && !scripted && (input_.down(action) || pad.down[static_cast<std::size_t>(action)]);
        };
        const auto pressed = [&](Action action) {
            return admitted && !scripted && (input_.pressed(action) || pad.hit(action));
        };
        double x = admitted && !scripted ? input_.down(Action::Right) - input_.down(Action::Left) + pad.x : 0.;
        double z =
            admitted ? input_.down(Action::Forward) - input_.down(Action::Back) + pad.forward : 0.;
        if (scripted) {
            x = z = 0.;
            if (admitted && world.possessed()) {
                const double phase = (match_->now() - profile_start_tick_) * limits::step;
                x = .16 * std::sin(phase * .75);
                z = .85;
                camera_.yaw = profile_heading_ + pi + .24 * phase + .22 * std::sin(phase * .7);
                camera_.pitch = (camera_.first_person ? .04 : .33) + .07 * std::sin(phase * .4);
                ++profile_scripted_frames_;
            } else ++profile_suppressed_frames_;
        }
        if (admitted && !scripted && !overlays_.spectated) {
            camera_.orbit(pad.look_x * delta * 230., pad.look_y * delta * 190., false,
                          settings_.controller_aim_sensitivity);
            camera_.zoom(pad.zoom * delta, 4.4);
        }
        if (admitted &&
            (input_.pressed(Action::Possess) || (match_->player_team() < 0 && pad.hit(Action::Possess)))) {
            if (match_->player_team() >= 0)
                match_->watch();
            else if (world.inspect(selected_))
                match_->take_control(selected_);
            else {
                const auto actors = world.actors();
                if (!actors.empty())
                    match_->take_control(actors.front());
            }
            clear_controls();
            synchronize_player();
            return;
        }
        if (pressed(Action::FirstPerson) && (world.possessed() || overlays_.spectated)) {
            if (world.possessed()) {
                if (camera_.toggle_first_person())
                    settings_.character_first_person = camera_.first_person;
            } else
                settings_.character_first_person = !settings_.character_first_person;
            if (!options_.settings.empty() && !options_.profile_seconds && !options_.capture)
                save_settings();
        }
        if (world.possessed()) {
            if (pressed(Action::Mount))
                world.queue_player_mount(world.possessed());
            if (pressed(Action::Jump))
                match_->player_jump();
            if (pressed(Action::Activate) && !match_->interact() && !match_->flag_in_reach())
                world.interact_amenity(world.possessed());
            ability_tap_ |= pressed(Action::Ability);
            secondary_tap_ |= pressed(Action::Secondary);
            class_taps_ |= class_ability_taps(input_, pad);
        } else if (match_->player_team() < 0 && admitted) {
            if (pressed(Action::Freecam) || pressed(Action::Overview) || pressed(Action::Focus))
                overlays_.spectated = {};
            if (!overlays_.spectated) {
                if (pressed(Action::Freecam))
                    camera_.toggle_free(space, aspect());
                if (camera_.free)
                    fly_camera(camera_, space, input_, pad, 58 * delta);
                else if (x || z) {
                    const double step = (down(Action::Sprint) ? 106 : 58) * delta;
                    camera_.move(space, x * step, 0, z * step);
                    camera_.track(space, field_.terrain.surface(camera_.target));
                }
                if (pressed(Action::Overview))
                    battle_overview();
                if (pressed(Action::Focus))
                    if (const auto *actor = world.inspect(selected_))
                        camera_.focus(actor->position, 24);
            }
        }
        const auto buttons = window_mouse(nullptr, nullptr);
        const bool mouse_input = admitted && !scripted && !hud_cursor && (relative || !ImGui::GetIO().WantCaptureMouse);
        const bool primary = mouse_input && (buttons & SDL_BUTTON_LMASK);
        const bool secondary = down(Action::Secondary) || (mouse_input && (buttons & SDL_BUTTON_RMASK));
        if (!pad.connected || !admitted || primary || input_.down(Action::Ability) ||
            input_.down(Action::Secondary))
            controller_aim_ = false;
        else if (pad.aiming())
            controller_aim_ = true;
        const double speed = match_->phase() == Phase::Preparation ? 1. : settings_.speed;
        accumulator_ = std::min(.4, accumulator_ + delta * speed);
        const FrameStepBudget frame_budget;
        for (unsigned i = 0; accumulator_ + 1e-12 >= limits::step && i < limits::max_catchup &&
                             match_->phase() != Phase::Complete;
             ++i) {
            if (frame_budget.should_yield(i)) {
                ++simulation_budget_yields_;
                break;
            }
            if (const auto *actor = world.inspect(world.possessed()); actor && admitted) {
                const auto yaw = camera_.yaw_at(space, actor->position);
                match_->player_intent({.east = CameraRig::movement_east(yaw, x, z, camera_.reflected_chart),
                                       .north = CameraRig::movement_north(yaw, x, z, camera_.reflected_chart),
                                       .primary = primary || primary_tap_,
                                       .ability = down(Action::Ability) || ability_tap_,
                                       .target = {},
                                       .facing_yaw = yaw + pi,
                                       .facing = true,
                                       .facing_pitch = camera_.aim_elevation(false),
                                       .sprint = down(Action::Sprint),
                                       .secondary = secondary || secondary_tap_,
                                       .controller_aim = controller_aim_, .extra_ability_taps = class_taps_,
                                       .blade_parallax = character_aim::parallax(camera_,world)});
            }
            const auto profile_actor = scripted ? world.possessed() : Handle{};
            const auto *profile_body = profile_actor ? world.inspect(profile_actor) : nullptr;
            const auto profile_before = profile_body ? profile_body->position : h3::origin();
            motion_.begin_step(world);
            match_->step();
            if (scripted) {
                ++profile_steps_;
                const auto *after = profile_actor == world.possessed() ? world.inspect(profile_actor) : nullptr;
                if (after && profile_body) {
                    const double distance = space.dist(profile_before, after->position);
                    profile_actor_path_ += distance;
                    profile_last_ = after->position;
                    if (distance > 1e-6) ++profile_moved_steps_;
                    else if (admitted) ++profile_blocked_steps_;
                }
            }
            motion_.end_step(world);
            scene_.step(*audio_, world, motion_, spectator_listener(world, overlays_.spectated, camera_.view(space, aspect())));
            audio_->events(world.events());
            audio_->sounds(world.sounds());
            world.clear_sounds();
            announce();
            primary_tap_ = ability_tap_ = secondary_tap_ = false;
            class_taps_ = 0;
            accumulator_ -= limits::step;
        }
        synchronize_player();
        const auto *actor = world.inspect(world.possessed());
        const double zoom = actor && actor->weapon.phase == WeaponPhase::Draw && secondary ? 1. : 0.;
        camera_.aim_zoom = std::lerp(camera_.aim_zoom, zoom, 1 - std::exp(-16 * delta));
    }

    double aspect() const {
        return double(width_) / height_;
    }

    HudRequest draw_frame(bool scene_only = false) {
        auto &world = match_->world();
        const auto &terrain = field_.terrain;
        const auto &space = terrain.space();
        camera_.collision_distance = 1000;
        if (world.possessed() && !camera_.first_person) {
            const auto desired = camera_.view(space, aspect());
            auto anchor = camera_.target;
            if (terrain.underground(anchor) || terrain.ground_hole(anchor))
                anchor = space.offset(anchor, 0., CameraRig::eye_height - CameraRig::orbit_height, 0.);
            camera_.collision_distance = world.camera_clearance(anchor, desired.position);
        }
        const auto close =
            world.possessed() ? camera_.obstructed_character_view(space, aspect(), false) : std::nullopt;
        auto view = close ? *close : character_aim::view(camera_,world,aspect());
        if (!world.possessed() && !terrain.underground(view.position) && !terrain.ground_hole(view.position) &&
            space.height(view.position) < terrain.height(view.position) + .5) {
            camera_.keep_above(space, terrain.height(view.position) + .6, aspect());
            view = camera_.view(space, aspect());
        }
        overlays_.sync_spectator(world);
        const auto spectator = spectator_view(world, overlays_.spectated, camera_, settings_.character_first_person,
                                               aspect(), &motion_, alpha());
        if (spectator)
            view = spectator->camera;
        if (!options_.profile_camera.empty()) {
            if (profile_have_camera_) profile_camera_path_ += space.dist(profile_last_camera_, view.position);
            profile_last_camera_ = view.position;
            profile_have_camera_ = true;
        }
        const bool eye = spectator ? spectator->first_person : camera_.first_person || close.has_value();
        const auto hidden = spectator ? spectator->hidden : eye ? world.possessed() : Handle{};
        renderer_->draw(world, view, width_, height_, settings_.graphics.scene, hidden,
                        &motion_, alpha(), eye, {}, match_->player_team());
        const auto after_scene = options_.profile_seconds ? Clock::now() : Clock::time_point{};
        if (scene_only && fidelity_labels_) {
            auto *draw = ImGui::GetForegroundDrawList();
            const auto label = [&](h3::Vec at, const char *name, ImU32 color) {
                const auto xy = CameraRig::project(at, view, width_, height_);
                if (!xy.visible)
                    return;
                const ImVec2 p{static_cast<float>(xy.x), static_cast<float>(xy.y)};
                const auto size = ImGui::CalcTextSize(name);
                draw->AddCircleFilled(p, 5.f, color);
                draw->AddRectFilled({p.x + 7, p.y - size.y * .5f - 3},
                                    {p.x + 15 + size.x, p.y + size.y * .5f + 3}, IM_COL32(12, 18, 16, 225));
                draw->AddText({p.x + 11, p.y - size.y * .5f}, color, name);
            };
            for (std::size_t i = 0; i < site_count; ++i)
                label(field_.objectives[i].flag, districts[i].name, IM_COL32(244, 224, 155, 255));
            label(field_.starts[0].gate, "Blue Watch / Watch Hall", IM_COL32(117, 178, 255, 255));
            label(field_.starts[1].gate, "Red Company / Company Den", IM_COL32(255, 132, 113, 255));
            draw->AddText({20, 20}, IM_COL32(245, 245, 225, 255), "NORTH UP | east right | native 3D overview");
            ImGui::Render();
            runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            return {};
        }
        if (scene_only) {
            ImGui::EndFrame();
            return {};
        }
        // A lost window focus suppresses input but does not hide the player HUD.
        overlays_.menu = paused() || hud_.map || hud_.scores || match_->phase() == Phase::Deployment ||
                         runtime_.feedback.open();
        overlays_.selected = selected_;
        draw_world_overlays(overlays_, world, view, runtime_.icons, settings_, console_.open, &motion_,
                            alpha(), match_->player_team(), &input_, false, spectator ? &*spectator : nullptr, {}, &runtime_);
        HudRequest request;
        const auto previous_graphics = settings_.graphics;
        if (!console_.open)
            request = draw_hud(hud_, settings_, *match_, field_, *renderer_, view, overlays_, input_, runtime_);
        if (settings_.graphics != previous_graphics)
            runtime_.set_presentation(settings_.graphics, options_.capture || options_.profile_seconds, options_.no_vsync);
        if (settings_.show_fps && !options_.capture)
            draw_fps(runtime_.frame_readout_ms(),0,&runtime_.content_ui());
        chat_.draw_content(runtime_.content_ui(), world, input_, match_->player_team(),
                   focused_ && !paused() && !hud_.map && !hud_.scores && !runtime_.feedback.open(),
                   [&](std::string_view message) { return match_->player_chat(message); }, "Message or inc lm 3");
        const auto console_request = draw_console(overlays_, world, settings_, console_, console_policy_);
        if (console_request.spectator_started) {
            if (match_->phase() == Phase::Deployment)
                match_->watch();
            resume_play();
        }
        quit_ |= console_request.quit;
        request.restart |= console_request.restart;
        if (!console_request.destination.empty()) {
            runtime_.travel_request = console_request.destination;
            request.return_to_title = true;
        }
        if (console_request.save && !options_.settings.empty() && !options_.profile_seconds)
            save_settings();
        selected_ = overlays_.selected;
        ImGui::Render();
        runtime_.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        runtime_.draw_feedback("COPPERMERE", settings_.ui_scale, [&] {
            auto data = feedback_settings(settings_, input_);
            data["battle"] = feedback_battle(world, view, renderer_->stats(), audio_->stats(), selected_);
            data["match"] = {{"phase", static_cast<int>(match_->phase())}, {"paused", hud_.paused}, {"map_open", hud_.map},
                             {"scores_open", hud_.scores}, {"player_team", match_->player_team()}, {"tick", match_->now()}};
            return data;
        });
        const auto before_audio = options_.profile_seconds ? Clock::now() : Clock::time_point{};
        if (!options_.capture) {
            audio_->master = settings_.master;
            audio_->effects = settings_.effects;
            audio_->ambience = settings_.ambience;
            audio_->music = settings_.music;
            audio_->muted = settings_.mute;
            hud_.menu_navigation.sounds.play(*audio_);
            audio_->pump(world, view, scene_.sources(*audio_, world, motion_, view, alpha(), paused() || runtime_.feedback.open()));
        }
        if (options_.profile_seconds) {
            profile_overlay_ms_ = std::chrono::duration<double, std::milli>(before_audio - after_scene).count();
            profile_audio_ms_ = std::chrono::duration<double, std::milli>(Clock::now() - before_audio).count();
        }
        return request;
    }

    void apply(const HudRequest &request) {
        if (request.spawn_roster_changed) {
            if (match_->phase() == Phase::Deployment)
                reset();
            else
                match_->world().set_spawn_rosters(settings_.spawn_rosters(catalog_.factions));
        }
        if (request.combat_ai_changed)
            configure_combat_ai();
        if ((request.save || request.combat_ai_changed) && !options_.settings.empty() && !options_.profile_seconds && !options_.capture)
            save_settings();
        combat_session_.checkpoint(match_->world());
        if (request.return_to_title) {
            return_to_title_ = true;
            quit_ = true;
            return;
        }
        if (request.restart) {
            reset();
            return;
        }
        if (request.focus && match_->player_team() < 0) {
            overlays_.spectated = {};
            camera_.focus(*request.focus, 38);
        }
        if (request.bonus_weekend)
            match_->set_bonus_weekend(*request.bonus_weekend);
        if (request.watch) {
            overlays_.spectated = {};
            match_->watch();
        }
        if (request.join >= 0 && !match_->join(request.join, static_cast<std::size_t>(hud_.role)))
            return;
        if (request.watch || request.resume || request.join >= 0)
            resume_play();
    }

    void resume_play() {
        hud_.paused = hud_.map = hud_.scores = false;
        hud_.menu_navigation.show(GameMenuPage::Root);
        clear_controls();
        synchronize_player();
    }

    const Options &options_;
    const Catalog &catalog_;
    const Battlefield &field_;
    AppRuntime &runtime_;
    ConsoleOverlay &console_;
    const ConsolePolicy console_policy_;
    SDL_Window *window_ = nullptr;
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<Audio> audio_;
    CombatSession combat_session_;
    RouteDevice routes_;
    double route_wait_{};
    std::unique_ptr<Match> match_;
    AudioScene scene_;
    Input input_, saved_input_;
    Settings settings_;
    std::optional<Settings> saved_teams_;
    double saved_speed_ = 1.;
    combat_ai::Mode saved_combat_mode_ = combat_ai::Mode::Off;
    HudState hud_;
    TeamChatOverlay chat_;
    UiState overlays_;
    CameraRig camera_;
    bool fidelity_labels_ = false;
    MotionHistory motion_;
    Handle previous_player_, selected_;
    std::uint64_t last_notice_ = 0;
    int width_ = 1440, height_ = 900;
    float scale_ = 0;
    double accumulator_ = 0;
    std::uint64_t simulation_budget_yields_ = 0;
    h3::Vec profile_start_{}, profile_last_{}, profile_last_camera_{};
    double profile_heading_ = 0., profile_actor_path_ = 0., profile_camera_path_ = 0.;
    double profile_overlay_ms_ = 0., profile_audio_ms_ = 0.;
    Tick profile_start_tick_ = 0;
    std::uint64_t profile_steps_ = 0, profile_moved_steps_ = 0, profile_blocked_steps_ = 0,
                  profile_scripted_frames_ = 0, profile_suppressed_frames_ = 0, profile_blocked_frames_ = 0;
    bool profile_have_camera_ = false;
    bool focused_ = true, quit_ = false, return_to_title_ = false;
    unsigned class_taps_ = 0;
    bool primary_tap_ = false, ability_tap_ = false, secondary_tap_ = false,
         controller_aim_ = false;
};
} // namespace

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &settings, const fs::path &output,
                     const std::string &scenario, bool no_vsync, const CombatAiOptions &combat_ai, bool entry_diagnostic,
                     const std::string &rules_id, bool field_exhibition) {
    const Options options{.assets = assets, .output = output, .settings = settings,
                          .capture = entry_diagnostic, .no_vsync = no_vsync,
                          .adaptive_combat = combat_ai, .field_exhibition = field_exhibition};
    if (entry_diagnostic) std::cerr << "Coppermere entry: load selected catalog" << std::endl;
    auto catalog = load_catalog(assets, settings.parent_path(), assets / "coppermere", scenario);
    select_match_rules(catalog, rules_id, "coppermere:field");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    if (entry_diagnostic) std::cerr << "Coppermere entry: build field" << std::endl;
    const auto loading_started = Clock::now();
    std::fenv_t serial{};
    if (std::fegetenv(&serial)) throw std::runtime_error("Cannot capture terrain arithmetic settings");
    auto preparation = std::async(std::launch::async, [&catalog, serial] {
        if (std::fesetenv(&serial)) throw std::runtime_error("Cannot apply terrain arithmetic settings");
        return std::make_unique<Battlefield>(catalog);
    });
    while (preparation.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - loading_started).count();
        show_battlefield_loading(runtime, std::string(title), "Preparing battlefield" + std::string(1 + (elapsed / 250) % 3, '.') +
                                  " " + std::to_string(elapsed / 1000) + " s");
    }
    const auto field = preparation.get();
    Client client(options, catalog, *field, runtime);
    client.initialize();
    return entry_diagnostic ? client.capture_entry() : client.run();
}

void profile_match(const fs::path &assets, const fs::path &user, const fs::path &output, double seconds,
                   const CombatAiOptions &combat_ai, const std::string &profile_camera,
                   bool native_cpu_profile, bool cpu_terrain_rebase, bool field_exhibition) {
    const Options options{.assets = assets, .output = output, .settings = user / "settings.json", .no_vsync = true,
                          .profile_seconds = seconds, .adaptive_combat = combat_ai, .profile_camera = profile_camera,
                          .native_cpu_profile = native_cpu_profile, .cpu_terrain_rebase = cpu_terrain_rebase,
                          .field_exhibition = field_exhibition};
    const auto catalog = load_catalog(assets, user, assets / "coppermere", "coppermere:field");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    AppRuntime runtime;
    Client client(options, catalog, field, runtime);
    client.initialize();
    client.run();
}

void capture_diagnostic(const fs::path &assets, const fs::path &output, bool grass_blades, const fs::path &team_chat_model,
                        bool hud_only, bool camera_only, bool water_only, const std::string &fidelity_batch) {
    const Options options{.assets = assets, .output = output, .settings = {}, .capture = true};
    const auto catalog = load_catalog(assets, {}, assets / "coppermere", "coppermere:field");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog, grass_blades);
    AppRuntime runtime;
    runtime.team_chat.configure(team_chat_model);
    Client client(options, catalog, field, runtime);
    client.initialize();
    client.capture(hud_only, camera_only, water_only, fidelity_batch);
}

void run_match_diagnostic(const fs::path &assets, const fs::path &output) {
    const auto catalog = load_catalog(assets, {}, assets / "coppermere", "coppermere:field");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    Match match(catalog, field);
    match.watch();
    for (Tick i = 0; i < seconds(3600) && match.phase() != Phase::Complete; ++i)
        match.step();
    save_report(output, report(field, match));
}

} // namespace curved::coppermere
