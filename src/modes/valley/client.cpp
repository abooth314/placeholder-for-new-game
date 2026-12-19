#include "app/combat_session.hpp"
#include "view/character_aim.hpp"
#include "app/runtime.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "audio/scene.hpp"
#include "core/path.hpp"
#include "modes/valley/atlas.hpp"
#include "modes/valley/client.hpp"
#include "content/matches_content.hpp"
#include "modes/valley/hud.hpp"
#include "modes/valley/landform.hpp"
#include "modes/valley/source_survey_view.hpp"
#include "modes/valley/source_hall_view.hpp"
#include "modes/valley/source_candidate_view.hpp"
#include "sim/weapon.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/picking.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <nlohmann/json.hpp>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace curved::valley {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr double pi = std::numbers::pi;

std::optional<int> reinforcement_amount(std::string_view text) {
    if (text.empty())
        return {};
    int amount = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), amount);
    if (error != std::errc{} || end != text.data() + text.size() || amount < unlimited_reinforcements)
        return {};
    return amount;
}

struct Options {
    fs::path assets = "assets", output = "out/valley", settings, candidate_pack;
    bool capture = false, fidelity_views = false, mine_views = false, source_survey_views = false, source_hall_views = false,
         source_candidate_views = false,
         atlas = false, from_title = false, no_vsync = false;
    unsigned simulate = 0, profile_seconds = 0;
    std::optional<unsigned> warmup_seconds{};
    std::string_view profile_view = "battle";
    std::array<int, team_count> reinforcements{initial_reinforcements, initial_reinforcements};
    CombatAiOptions adaptive_combat;
};

Options parse_options(int argc, char **argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const auto next = [&]() {
            if (++i == argc)
                throw std::invalid_argument("Missing argument for " + std::string(arg));
            return argv[i];
        };
        if (arg == "--assets")
            options.assets = fs::path(reinterpret_cast<const char8_t *>(next()));
        else if (arg == "--output")
            options.output = fs::path(reinterpret_cast<const char8_t *>(next()));
        else if (arg == "--settings")
            options.settings = fs::path(reinterpret_cast<const char8_t *>(next()));
        else if (arg == "--candidate-pack")
            options.candidate_pack = fs::path(reinterpret_cast<const char8_t *>(next()));
        else if (arg == "--capture")
            options.capture = true;
        else if (arg == "--fidelity-views")
            options.capture = options.fidelity_views = true;
        else if (arg == "--mine-views")
            options.capture = options.mine_views = true;
        else if (arg == "--source-survey-views")
            options.capture = options.source_survey_views = true;
        else if (arg == "--source-hall-views")
            options.capture = options.source_hall_views = true;
        else if (arg == "--source-candidate-views")
            options.capture = options.source_candidate_views = true;
        else if (arg == "--atlas")
            options.atlas = true;
        else if (arg == "--no-vsync")
            options.no_vsync = true;
        else if (arg == "--combat-ai") {
            options.adaptive_combat.mode = combat_ai_mode(next());
            if (!options.adaptive_combat.mode)
                throw std::invalid_argument("--combat-ai expects off, frozen, or learn");
        } else if (arg == "--combat-ai-checkpoint")
            options.adaptive_combat.checkpoint = fs::path(reinterpret_cast<const char8_t *>(next()));
        else if (arg == "--combat-ai-cpu")
            options.adaptive_combat.cpu = true;
        else if (arg == "--combat-ai-cpu-los")
            options.adaptive_combat.cpu_los = true;
        else if (arg == "--profile-view")
            options.profile_view = next();
        else if (arg == "--warmup-seconds") {
            const int seconds = std::stoi(next());
            if (seconds < 0 || seconds > 900)
                throw std::invalid_argument("Warmup duration must be 0 to 900 seconds");
            options.warmup_seconds = static_cast<unsigned>(seconds);
        }
        else if (arg == "--profile-seconds") {
            const int seconds = std::stoi(next());
            if (seconds < 1 || seconds > 120)
                throw std::invalid_argument("Profile duration must be 1 to 120 seconds");
            options.profile_seconds = static_cast<unsigned>(seconds);
        } else if (arg == "--reinforcements") {
            for (auto &stock : options.reinforcements) {
                const auto amount = reinforcement_amount(next());
                if (!amount)
                    throw std::invalid_argument("Reinforcements must be -1 or a nonnegative integer for each team");
                stock = *amount;
            }
        } else if (arg == "--simulate") {
            const int seconds = std::stoi(next());
            if (seconds < 1 || seconds > 900)
                throw std::invalid_argument("Simulation duration must be 1 to 900 seconds");
            options.simulate = static_cast<unsigned>(seconds);
        } else
            throw std::invalid_argument("Unknown argument " + std::string(arg));
    }
    if (options.profile_view != "battle" && options.profile_view != "ford" && options.profile_view != "ridge" &&
        options.profile_view != "third")
        throw std::invalid_argument("Profile view must be battle, ford, ridge or third");
    if (options.profile_seconds && (options.capture || options.atlas || options.simulate))
        throw std::invalid_argument("The real-time profile runs on its own");
    if (options.warmup_seconds && !options.profile_seconds)
        throw std::invalid_argument("--warmup-seconds requires --profile-seconds");
    return options;
}

Json timing_stats(std::vector<double> samples) {
    if (samples.empty())
        return nullptr;
    std::ranges::sort(samples);
    const auto at = [&](std::size_t percent) { return samples[(samples.size() - 1) * percent / 100]; };
    return {{"samples", samples.size()}, {"p50", at(50)}, {"p95", at(95)}, {"p99", at(99)}, {"max", samples.back()}};
}

Json match_receipt(const Battlefield &field, const Match &match) {
    Json teams = Json::array(), sites = Json::array(), failed_routes = Json::array(), back_passages = Json::array();
    const auto &world = match.world();
    for (int i = 0; i < team_count; ++i) {
        const auto &team = match.teams()[i];
        const auto *general = world.inspect(team.general);
        teams.push_back({{"name", world.catalog().factions[i].name},
                         {"field_alive", match.field_alive(i)},
                         {"guard_faction", world.catalog().factions[guard_faction(i)].name},
                         {"guards_alive", world.factions()[guard_faction(i)].alive},
                         {"losses", world.factions()[i].losses},
                         {"reinforcements", team.reinforcements},
                         {"reinforcement_cap", team.reinforcement_cap},
                         {"captain_alive", world.inspect(team.captain) != nullptr},
                         {"general", match.general_definition(i).name},
                         {"general_alive", general != nullptr},
                         {"general_health", general ? general->values.health() : 0},
                         {"towers", team.standing_towers}});
    }
    for (std::size_t i = 0; i < match.sites().size(); ++i) {
        const auto &site = match.sites()[i];
        const auto guards = std::count_if(site.guards.begin(), site.guards.end(),
            [&](const auto &guard) { return world.inspect(guard.body) != nullptr; });
        sites.push_back({{"name", field.sites[i].name},
                         {"owner", site.owner},
                         {"assault", site.assault},
                         {"destroyed", site.destroyed},
                         {"guards_alive", guards}});
    }
    const auto &space = field.terrain.space();
    for (const auto &failure : world.path_failure_details())
        failed_routes.push_back({{"tick", failure.tick},
                                 {"actor", std::to_string(failure.actor)},
                                 {"reason", failure.reason},
                                 {"radius", failure.radius},
                                 {"from_fermi", space.fermi(failure.from)},
                                 {"requested_fermi", space.fermi(failure.requested)},
                                 {"admitted_fermi", space.fermi(failure.admitted)},
                                 {"start_connectors", failure.search.starts.size()},
                                 {"end_connectors", failure.search.finishes.size()},
                                 {"reached_nodes", failure.search.reached_nodes}});
    const auto result = match.result();
    const auto &stats = world.stats();
    const auto measure = field.measure_routes();
    for (const auto &passage : passages()) {
        const auto route = field.measure_passage(passage);
        back_passages.push_back({{"name", passage.name}, {"surface_m", route.distance},
                                 {"max_grade", route.max_grade}, {"road_separation_m", route.road_separation},
                                 {"walkable", route.walkable}});
    }
    return Json{{"map", map_name},
                {"seconds", world.time()},
                {"actors_peak", stats.peak_actors},
                {"prop_count", field.props.size()},
                {"paths", stats.paths},
                {"path_failures", stats.path_failures},
                {"path_failure_details", std::move(failed_routes)},
                {"winner", result.winner},
                {"result", static_cast<int>(result.reason)},
                {"route_metrics", {{"curvature_radius_m", space.radius()},
                                   {"footprint_area_m2", measure.footprint_area},
                                   {"north_south_m", measure.length},
                                   {"transverse_m", measure.width},
                                   {"general_to_general_geodesic_m", measure.keep_distance},
                                   {"road_surface_m", measure.road_distance},
                                   {"road_fermi_chart_m", measure.road_chart_distance},
                                   {"shortest_terrain_route_m", measure.shortest_ground_route},
                                   {"road_max_grade", measure.max_road_grade},
                                   {"road_elevation_span_m", measure.road_rise},
                                   {"highest_ridge_m", measure.highest_ridge},
                                   {"blocked_straight_samples", measure.blocked_direct_samples},
                                   {"road_walkable", measure.road_walkable}}},
                {"teams", std::move(teams)},
                {"back_passages", std::move(back_passages)},
                {"sites", std::move(sites)}};
}

void write_receipt(const Options &options, const Json &data) {
    fs::create_directories(options.output);
    std::ofstream receipt(options.output / "receipt.json");
    receipt << data.dump(2) << '\n';
    if (!receipt)
        throw std::runtime_error("Could not write Valley receipt");
}

class Client {
  public:
    Client(const Options &options, const Catalog &catalog, const Battlefield &field, AppRuntime &runtime)
        : options_(options), catalog_(catalog), field_(field), runtime_(runtime), console_(runtime.console),
          variables_{reinforcement_variable(0, "valley.iron.reinforcements"),
                     reinforcement_variable(1, "valley.ashen.reinforcements")},
          console_policy_{.fixed_roster = true,
                          .possess = [this](Handle body) { return take_control(body); },
                          .release = [this] { enter_observer(); },
                          .can_spectate = [this] {
                              return match_->player_team() < 0 && match_->result().reason == EndReason::Running;
                          },
                          .variables = variables_, .destinations = runtime.destinations} {}

    void initialize() {
        const auto load = options_.settings.empty() ? SettingsLoad::Missing : settings_.load(options_.settings, input_);
        saved_input_ = input_;
        saved_combat_mode_ = settings_.combat_ai_mode;
        if (!runtime_.window())
            runtime_.initialize({.width = settings_.width, .height = settings_.height,
                                 .hidden = options_.capture || options_.profile_seconds,
                                 .silent_audio = options_.capture || options_.profile_seconds,
                                 .fullscreen = settings_.fullscreen}, options_.assets);
        if (!options_.capture && !options_.profile_seconds)
            runtime_.initialize_graphics_settings(settings_, load, options_.settings, input_);
        if (options_.adaptive_combat.mode)
            settings_.combat_ai_mode = *options_.adaptive_combat.mode;
        window_ = runtime_.window();
        if (!options_.settings.empty())
            runtime_.feedback.configure(options_.assets, options_.settings.parent_path());
        runtime_.set_presentation(settings_.graphics, options_.capture || options_.profile_seconds, options_.no_vsync);
        focused_ = options_.capture || (window_flags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
        ensure_activate_binding();
        renderer_ = std::make_unique<Renderer>(catalog_, field_.terrain, false, field_.props);
        renderer_->set_weather(Weather::Snow);
        audio_ = std::make_unique<Audio>(catalog_, options_.assets, runtime_.battle_audio_bank());
        reset();
    }

    bool run() {
        if (options_.profile_seconds) {
            prepare_profile();
            profile_camera(0.);
            begin_frame();
            draw_frame();
            runtime_.swap();
        }
        auto previous = Clock::now();
        const auto measure_at = previous + std::chrono::seconds(1);
        const auto stop_at = measure_at + std::chrono::seconds(options_.profile_seconds);
        auto measured_from = measure_at, measured_until = measure_at;
        std::vector<double> frames, advance_times, scene_times, draw_times, swap_times, gpu_times, triangles, draws;
        std::vector<double> terrain_times, prop_times, actor_times, effect_times, batch_times, weather_times,
                            camera_times, hud_times, audio_times, visible_actors;
        auto start_ticks = match_->world().stats().ticks;
        auto start_paths = match_->world().stats().paths, start_hits = match_->world().stats().hits;
        std::uint64_t gpu_sample = 0, clamped_frames = 0;
        double camera_path = 0., actor_path = 0.;
        h3::Vec previous_camera{}, previous_actor{};
        Handle previous_body{};
        while (!quit_) {
            const auto now = Clock::now();
            if (options_.profile_seconds && now >= stop_at)
                break;
            const bool measure = options_.profile_seconds && now >= measure_at;
            const double raw_delta = std::chrono::duration<double>(now - previous).count();
            const double delta = std::min(.10, raw_delta);
            previous = now;
            if (options_.profile_seconds)
                profile_camera(std::chrono::duration<double>(now - measure_at).count());
            if (measure && frames.empty()) {
                measured_from = now;
                profile_tick_times_.clear();
                simulation_budget_yields_ = 0;
                start_ticks = match_->world().stats().ticks;
                start_paths = match_->world().stats().paths;
                start_hits = match_->world().stats().hits;
            }
            const bool fast_forward = poll();
            if (quit_)
                break;
            if (fast_forward) {
                clear_controls();
                auto &world = match_->world();
                quit_ = !runtime_.fast_forward(input_, *audio_, world, combat_session_, [&] {
                    if (match_->result().reason != EndReason::Running)
                        return false;
                    match_->step();
                    return true;
                });
                if (!quit_) {
                    accumulator_ = 0;
                    previous = Clock::now();
                    focused_ = (window_flags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0;
                    motion_.clear();
                    audio_scene_.reset(world);
                    signal_cursor_ = match_->objective_signals().sequence();
                    announced_result_ = match_->result().reason;
                    synchronize_player();
                }
                continue;
            }
            runtime_.observe_frame(raw_delta * 1000, match_->world().stats().ticks, match_->world().stats().last_tick_ms);
            runtime_.team_chat.advance(match_->world());
            begin_frame();
            const auto before_advance = measure ? Clock::now() : now;
            advance(delta);
            const auto before_draw = measure ? Clock::now() : now;
            apply(draw_frame());
            const auto before_swap = measure ? Clock::now() : now;
            runtime_.swap();
            if (!measure)
                continue;
            measured_until = Clock::now();
            const auto ms = [](auto duration) { return std::chrono::duration<double, std::milli>(duration).count(); };
            const auto &stats = renderer_->stats();
            const auto &space = field_.terrain.space();
            if (!frames.empty())
                camera_path += space.dist(previous_camera, profile_camera_position_);
            previous_camera = profile_camera_position_;
            if (const auto *actor = match_->world().inspect(match_->world().possessed())) {
                if (previous_body == actor->handle)
                    actor_path += space.dist(previous_actor, actor->position);
                previous_actor = actor->position;
                previous_body = actor->handle;
            } else
                previous_body = {};
            frames.push_back(ms(measured_until - now));
            advance_times.push_back(ms(before_draw - before_advance));
            scene_times.push_back(stats.submit_ms);
            terrain_times.push_back(stats.terrain_ms);
            prop_times.push_back(stats.props_ms);
            actor_times.push_back(stats.actors_ms);
            effect_times.push_back(stats.effects_ms);
            batch_times.push_back(stats.batches_ms);
            weather_times.push_back(stats.weather_ms);
            camera_times.push_back(profile_camera_ms_);
            hud_times.push_back(profile_hud_ms_);
            audio_times.push_back(profile_audio_ms_);
            draw_times.push_back(ms(before_swap - before_draw));
            swap_times.push_back(ms(measured_until - before_swap));
            triangles.push_back(stats.triangles);
            draws.push_back(stats.draw_calls);
            visible_actors.push_back(stats.visible_actors);
            if (stats.gpu_samples != gpu_sample) {
                gpu_sample = stats.gpu_samples;
                gpu_times.push_back(stats.gpu_ms);
            }
            clamped_frames += raw_delta > .10;
        }
        combat_session_.finish();
        runtime_.team_chat.finish();
        if (options_.profile_seconds) {
            if (frames.empty())
                throw std::runtime_error("Valley profile ended before sampling");
            const double wall = std::chrono::duration<double>(measured_until - measured_from).count();
            const auto &stats = renderer_->stats();
            const auto &world = match_->world().stats();
            int swap_interval = 0;
            const bool has_interval = runtime_.swap_interval(&swap_interval);
            auto receipt = match_receipt(field_, *match_);
            receipt["adaptive_combat_ai"] = combat_session_.report(match_->world());
            receipt["profile"] = {{"view", options_.profile_view}, {"width", width_}, {"height", height_},
                                  {"gpu", stats.gpu}, {"gl_version", stats.version},
                                  {"gpu_terrain_rebase", stats.gpu_terrain_rebase},
                                  {"swap_interval", has_interval ? Json(swap_interval) : Json(nullptr)},
                                  {"wall_seconds", wall}, {"ticks", world.ticks - start_ticks},
                                  {"simulation_budget_yields", simulation_budget_yields_},
                                  {"simulated_seconds", (world.ticks - start_ticks) * limits::step},
                                  {"frames", frames.size()}, {"fps", frames.size() / wall},
                                  {"clamped_frames", clamped_frames}, {"paths", world.paths - start_paths},
                                  {"hits", world.hits - start_hits}, {"camera_path_m", camera_path},
                                  {"actor_path_m", actor_path}, {"frame_ms", timing_stats(std::move(frames))},
                                  {"advance_ms", timing_stats(std::move(advance_times))},
                                  {"world_tick_ms", timing_stats(std::move(profile_tick_times_))},
                                  {"scene_submit_ms", timing_stats(std::move(scene_times))},
                                  {"terrain_submit_ms", timing_stats(std::move(terrain_times))},
                                  {"props_ms", timing_stats(std::move(prop_times))},
                                  {"actors_ms", timing_stats(std::move(actor_times))},
                                  {"effects_ms", timing_stats(std::move(effect_times))},
                                  {"batches_ms", timing_stats(std::move(batch_times))},
                                  {"weather_ms", timing_stats(std::move(weather_times))},
                                  {"camera_ms", timing_stats(std::move(camera_times))},
                                  {"hud_ms", timing_stats(std::move(hud_times))},
                                  {"audio_ms", timing_stats(std::move(audio_times))},
                                  {"draw_ms", timing_stats(std::move(draw_times))},
                                  {"swap_ms", timing_stats(std::move(swap_times))},
                                  {"gpu_ms", timing_stats(std::move(gpu_times))},
                                  {"triangles", timing_stats(std::move(triangles))},
                                  {"draw_calls", timing_stats(std::move(draws))},
                                  {"visible_actors", timing_stats(std::move(visible_actors))}};
            write_receipt(options_, receipt);
            begin_frame();
            draw_frame();
            renderer_->screenshot(options_.output / "profile.bmp", width_, height_);
        }
        if (!options_.profile_seconds && !options_.capture && !options_.settings.empty())
            save_settings();
        return return_to_title_;
    }

    void capture() {
        std::vector<std::string> names;
        const auto shot = [&](const char *name) {
            // Give auto-sized ImGui windows one measured frame before capture.
            begin_frame();
            draw_frame();
            runtime_.swap();
            begin_frame();
            draw_frame();
            renderer_->screenshot(options_.output / (std::string(name) + ".bmp"), width_, height_);
            names.emplace_back(name);
            runtime_.swap();
        };
        if (options_.fidelity_views || options_.mine_views) {
            ui_.deployment = false;
            match_->observe();
            const auto &space = field_.terrain.space();
            const auto prop_view = [&](const PropPlacement &prop, const char *name, double x, double y, double z,
                                       double distance, double yaw, double pitch, bool interior = false) {
                camera_.focus(space.offset(prop.position, x * prop.scale, y * prop.scale, z * prop.scale, prop.yaw),
                              distance * prop.scale);
                if (interior)
                    camera_.toggle_first_person();
                camera_.yaw = prop.yaw + yaw;
                camera_.pitch = pitch;
                shot(name);
            };
            const auto find_prop = [&](std::string_view visual) -> const PropPlacement & {
                const auto prop = std::find_if(field_.props.begin(), field_.props.end(), [&](const PropPlacement &p) {
                    return p.visual == visual;
                });
                if (prop == field_.props.end())
                    throw std::runtime_error("Missing fidelity-view structure " + std::string(visual));
                return *prop;
            };
            if (options_.fidelity_views) {
                const auto &hall = find_prop("valley:southern_hall");
                prop_view(hall, "southern-hall-exterior", 0, 3.5, 0, 34, .35, .34);
                // Offset from the central general so this diagnostic sees the room.
                prop_view(hall, "southern-hall-interior", 3.0, 1.7, 4.5, 6, 0, .04, true);
                const auto &tower = find_prop("valley:southern_tower");
                prop_view(tower, "southern-tower-exterior", 0, 5, 0, 27, .4, .38);
                prop_view(tower, "southern-tower-stairs", 6.2, 2.6, 1, 5, 0, .08, true);
                prop_view(tower, "southern-tower-deck", -3., 8.9, 2.7, 5, 0, .05, true);
            }
            for (int team = 0; team < team_count; ++team) {
                const auto &site = field_.sites[field_.strongholds[team].mine];
                const auto found = std::find_if(field_.props.begin(), field_.props.end(), [&](const PropPlacement &p) {
                    return p.visual == "valley:mine_gallery" && p.name == site.name;
                });
                if (found == field_.props.end())
                    throw std::runtime_error("Missing mine fidelity view");
                if (options_.fidelity_views)
                    prop_view(*found, team == 0 ? "north-mine-exterior" : "south-mine-exterior", 0, 2, 2, 25, .25, .3);
                prop_view(*found, team == 0 ? "north-mine-interior" : "south-mine-interior", 0, 1.7, 3, 5, 0, .02, true);
            }
            if (options_.fidelity_views) {
                const auto &bunker = field_.props[field_.sites[field_.strongholds[0].towers[2]].tower];
                prop_view(bunker, "iron-bunker-exterior", 0, 3., 0, 24, .4, .4);
                prop_view(bunker, "iron-bunker-firing-room", 0, 4.35, 1., 5, 0, .03, true);
            }
            std::ofstream receipt(options_.output / "fidelity-views.json");
            receipt << Json({{"captures", names}, {"silent_audio", true}, {"simulation_advanced", false}}).dump(2) << '\n';
            return;
        }
        auto &setup_world = match_->world();
        const int iron_stock = match_->teams()[0].reinforcement_cap;
        if (!console_.buffer.submit(setup_world, "setvar valley.iron.reinforcements -1", {}, console_policy_).success ||
            match_->teams()[0].reinforcements != unlimited_reinforcements ||
            console_.buffer.submit(setup_world, "setvar valley.iron.reinforcements -2", {}, console_policy_).success)
            throw std::runtime_error("Valley reinforcement console variable failed validation");
        match_->set_reinforcements(0, iron_stock);
        console_.buffer.submit(setup_world, "clear", {}, console_policy_);
        shot("01-deployment");
        apply({.toggle_map = true});
        if (!ui_.objectives || !ui_.deployment)
            throw std::runtime_error("Valley deployment map did not open");
        shot("26-deployment-map");
        apply({.toggle_map = true});
        verify_controller_activation();
        reset();
        ui_.deployment = false;
        if (!match_->join(0, "core:swordsman"))
            throw std::runtime_error("Could not join a rendered cave deployment");
        synchronize_player();
        camera_.toggle_first_person();
        synchronize_player();
        shot("28-starting-cave");
        for (unsigned i = 0; i < battleground_preparation_ticks + 30; ++i) {
            motion_.begin_step(match_->world());
            match_->step();
            motion_.end_step(match_->world());
        }
        shot("29-cave-gate-open");
        const auto &start = field_.starts[0];
        const auto &cave_space = field_.terrain.space();
        const auto mouth = cave_space.offset(start.gate, 0, 4.2, 0);
        match_->observe();
        camera_.focus(mouth, 39.);
        camera_.yaw = start.heading(field_.terrain, mouth) + .16;
        camera_.pitch = .25;
        shot("30-cave-entrance");
        reset();
        ui_.deployment = false;
        const auto bridge = std::find_if(field_.props.begin(), field_.props.end(), [](const PropPlacement &prop) {
            return prop.visual == "valley:bridge_deck";
        });
        if (bridge == field_.props.end())
            throw std::runtime_error("Frostbrook bridge is missing from the battlefield");
        camera_.focus(field_.terrain.space().offset(bridge->position, 0, -.65, 0), 18);
        camera_.yaw = -1.08;
        camera_.pitch = .36;
        shot("13-frostbrook-bridge");
        camera_.focus(field_.point(0, 93.8), 35);
        camera_.yaw = pi + .33;
        camera_.pitch = .58;
        shot("02-northwatch-keep");
        camera_.focus(field_.sites[field_.strongholds[0].mine].flag, 19.);
        camera_.yaw = -pi / 2 + .64;
        camera_.pitch = .31;
        shot("03-coppervein-mine");
        for (int team = 0; team < team_count; ++team) {
            const auto &site = field_.sites[field_.strongholds[team].towers.front()];
            camera_.focus(field_.props[site.tower].position, 26);
            camera_.yaw = team == 0 ? 2.42 : 2.42 + pi;
            camera_.pitch = .52;
            shot(team == 0 ? "04-whitecap-tower" : "31-blackfrost-tower");
        }
        const auto &space = field_.terrain.space();
        for (const auto &[index, name] : {std::pair{2, "32-slatewall-bunker"}, std::pair{3, "33-northwatch-redoubt"}}) {
            const auto &bunker = field_.props[field_.sites[field_.strongholds.front().towers[index]].tower];
            camera_.focus(space.offset(bunker.position, 1.4, 1.6, 4.6, bunker.yaw), 18);
            camera_.yaw = bunker.yaw + .48;
            camera_.pitch = .54;
            shot(name);
        }
        const auto shelf = field_.road_point(382);
        const auto behind = space.log(shelf, field_.road_point(360));
        const auto axes = space.frame(shelf);
        camera_.focus(space.offset(shelf, 0, 3., 0), 51);
        camera_.yaw = std::atan2(space.dot(behind, axes.east), space.dot(behind, axes.north));
        camera_.pitch = .43;
        shot("16-pine-shelf-road");
        camera_.focus(field_.road_point(-713), 246);
        camera_.yaw = -.35;
        camera_.pitch = 1.12;
        shot("17-long-ridge-switchbacks");
        struct LandmarkView {
            Landmark landmark;
            const char *name;
            double distance, yaw, pitch;
        };
        constexpr std::array views{
            LandmarkView{Landmark::Postern, "18-cinderhold-postern", 31., -.36, .49},
            LandmarkView{Landmark::WinterCamp, "19-emberpine-camp", 34., 2.65, .52},
            LandmarkView{Landmark::FrostglassGrotto, "20-frostglass-grotto", 33., 2.91, .32},
            LandmarkView{Landmark::MirrorTarn, "22-mirror-tarn", 42., .92, .64},
            LandmarkView{Landmark::StonewakeRuins, "23-stonewake-ruins", 43., .63, .69},
            LandmarkView{Landmark::Watergate, "24-northwatch-watergate", 27., -2.65, .49}};
        for (const auto &view : views) {
            const auto routes = passages();
            const auto found = std::ranges::find(routes, view.landmark, &Passage::landmark);
            if (found == routes.end())
                throw std::runtime_error("A landmark capture is missing its passage");
            const auto &passage = *found;
            const auto landmark = passage.landmark == Landmark::MirrorTarn
                                      ? space.from_fermi(mirror_tarn[0], mirror_tarn[1], 4.5)
                                      : space.offset(field_.landmark_point(passage), 0, 1.65, 0);
            camera_.focus(landmark, view.distance);
            camera_.yaw = view.yaw;
            camera_.pitch = view.pitch;
            shot(view.name);
            if (passage.landmark == Landmark::FrostglassGrotto) {
                const auto floor = field_.passage_point(passage, passage.station - 6.9, 1.2);
                const auto look = space.log(floor, field_.passage_point(passage, passage.station + 6.));
                const auto frame = space.frame(floor);
                camera_.focus(space.offset(floor, 0, 1.71, 0), 7);
                camera_.toggle_first_person();
                camera_.yaw = std::atan2(space.dot(look, frame.east), space.dot(look, frame.north)) + pi;
                camera_.pitch = .08;
                shot("21-frostglass-interior");
            }
        }
        camera_.focus(field_.road_point(9.), 236.);
        camera_.yaw = .17;
        camera_.pitch = 1.21;
        shot("25-frostbrook-back-passages");
        const auto &world = match_->world();
        const auto chapel = std::find_if(field_.props.begin(), field_.props.end(), [](const PropPlacement &prop) {
            return prop.name == "Frostbrook chapel";
        });
        if (chapel == field_.props.end())
            throw std::runtime_error("Frostbrook chapel is missing from the battlefield");
        camera_.focus(space.offset(chapel->position, 0, 1.64, -.8, chapel->yaw), 8);
        camera_.toggle_first_person();
        camera_.yaw = chapel->yaw + pi;
        camera_.pitch = .01;
        shot("15-chapel-doorway");
        for (int team = 0; team < team_count; ++team) {
            const auto &general = *world.inspect(match_->teams()[team].general);
            camera_.focus(space.offset(general.position, 0, 1.79, 0), 5.25);
            camera_.yaw = general.yaw + .26;
            camera_.pitch = .14;
            shot(team == 0 ? "08-castellan-halvek" : "09-cinder-warden-sereva");
        }
        const unsigned seconds = options_.simulate ? options_.simulate : 110;
        for (unsigned i = 0; i < seconds * 30 && match_->result().reason == EndReason::Running; ++i) {
            motion_.begin_step(world);
            match_->step();
            motion_.end_step(world);
        }
        camera_.focus(field_.sites[field_.middle].flag, 34);
        camera_.yaw = -.94;
        camera_.pitch = .59;
        shot("05-frostbrook-battle");
        if (match_->join(0, "core:swordsman")) {
            synchronize_player();
            camera_.toggle_first_person();
            synchronize_player();
            shot("06-character");
            auto &active = match_->world();
            const auto actor = active.possessed();
            const double health = active.inspect(actor)->values.health();
            active.damage_value(actor, Value::HealthCurrent, health - 8);
            shot("06b-character-low-health");
            active.restore_value(actor, Value::HealthCurrent, health);
        }
        apply({.toggle_map = true});
        shot("07-objectives");
        ui_.atlas_region = 1;
        shot("27-frostbrook-map");
        if (const auto body = world.possessed(); body && match_->result().reason == EndReason::Running) {
            ui_.objectives = false;
            ui_.paused = true;
            shot("10-battle-menu");
            apply({.console = true});
            const auto tick = world.stats().ticks;
            advance(.1);
            if (world.stats().ticks != tick)
                throw std::runtime_error("Valley console did not pause the match");
            const auto command = [&](const char *line, Handle selection = {}) {
                return console_.buffer.submit(match_->world(), line, selection, console_policy_);
            };
            if (command("spawn core:swordsman 2").success ||
                command("possess", match_->teams()[0].general).success || !command("release").success ||
                match_->player_team() != -1 || !command("possess", body).success || world.possessed() != body ||
                match_->player_team() != world.inspect(body)->faction)
                throw std::runtime_error("Valley console bypassed the field roster or lost player assignment");
            command("clear");
            command("stats");
            command("player.getav health");
            command("var valley.iron.reinforcements");
            command("help setstealth");
            overlays_.selected = body;
            shot("11-native-console");
            command("release");
            set_console(false);
            camera_.focus(field_.sites[field_.middle].flag, 34);
            camera_.yaw = -.94;
            camera_.pitch = .59;
            shot("12-observer");
        }
        auto receipt = match_receipt(field_, *match_);
        const auto prior_general = match_->teams().front().general;
        apply({.restart = true});
        const auto &restarted = match_->world();
        if (restarted.epoch() == prior_general.epoch || restarted.inspect(prior_general) ||
            restarted.stats().ticks != 0 || match_->player_team() != -1 || !ui_.deployment)
            throw std::runtime_error("Valley restart retained state from the previous match");
        shot("14-restarted-match");
        receipt["captures"] = std::move(names);
        receipt["restart_verified"] = true;
        receipt["runtime_reinforcements_verified"] = true;
        receipt["controller_flag_verified"] = true;
        write_receipt(options_, receipt);
    }

  private:
    void prepare_profile() {
        settings_.speed = 1;
        enter_observer();
        const auto warmup = options_.warmup_seconds.value_or(options_.profile_view == "ridge" ? 0U : 110U);
        // Let the armies march and establish contact before measuring the normal frame loop.
        for (unsigned tick = 0; tick < warmup * 30 && match_->result().reason == EndReason::Running; ++tick)
            match_->step();
        match_->world().clear_sounds();
        if (options_.profile_view == "third") {
            auto &world = match_->world();
            if (!match_->join(0, "core:swordsman") ||
                !world.teleport(world.possessed(), field_.road_point(108.)))
                throw std::runtime_error("Could not deploy the Valley profile character");
            resume_session();
        } else if (options_.profile_view == "battle")
            camera_.focus(field_.sites[field_.middle].flag, 34);
        else
            camera_.toggle_first_person();
    }

    void profile_camera(double seconds) {
        if (options_.profile_view == "third")
            return;
        if (options_.profile_view == "battle") {
            camera_.yaw = -.94 + .36 * std::sin(seconds * .17);
            camera_.pitch = .59 + .08 * std::sin(seconds * .21);
            return;
        }
        const auto &space = field_.terrain.space();
        const bool ford = options_.profile_view == "ford";
        const double north = (ford ? 6.8 : -752.) + (ford ? 1.8 : 12.) * std::sin(seconds * .18);
        const double east = ford ? -24. : 1.4;
        const auto feet = field_.road_point(north, east);
        const auto look = field_.road_point(north + (ford ? -7. : 16.), east + (ford ? 17. : -5.));
        const auto heading = space.log(feet, look);
        const auto axes = space.frame(feet);
        camera_.target = space.offset(feet, 0, 1.68, 0);
        camera_.yaw = pi + std::atan2(space.dot(heading, axes.east), space.dot(heading, axes.north));
        camera_.pitch = ford ? -.035 : -.025;
    }

    void verify_controller_activation() {
        SDL_VirtualJoystickDesc descriptor{};
        SDL_INIT_INTERFACE(&descriptor);
        descriptor.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        descriptor.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        descriptor.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        descriptor.name = "Valley flag validation";
        const auto id = SDL_AttachVirtualJoystick(&descriptor);
        std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> joystick(id ? SDL_OpenJoystick(id) : nullptr,
                                                                            SDL_CloseJoystick);
        if (!joystick)
            throw std::runtime_error("Could not open the virtual controller for flag validation");
        diagnostic_gamepad_ = std::make_unique<Gamepad>(id);
        auto &world = match_->world();
        const std::array stocks{match_->teams()[0].reinforcement_cap, match_->teams()[1].reinforcement_cap};
        for (int team = 0; team < team_count; ++team)
            match_->set_reinforcements(team, unlimited_reinforcements);
        world.ai = world.combat = false;
        while (match_->countdown() > 0)
            match_->step();
        world.combat = false;
        const auto &space = field_.terrain.space();
        const auto flag = field_.sites[field_.middle].flag;
        if (!match_->join(0, "core:swordsman") ||
            !world.teleport(world.possessed(), field_.terrain.surface(space.offset(flag, 0, 0, -1.8))) ||
            match_->nearby_flag() != field_.middle)
            throw std::runtime_error("Could not position the controller flag witness");
        resume_session();
        if (!SDL_SetJoystickVirtualButton(joystick.get(), SDL_GAMEPAD_BUTTON_WEST, true))
            throw std::runtime_error("Could not press the virtual Activate button");
        SDL_UpdateJoysticks();
        advance(limits::step);
        SDL_SetJoystickVirtualButton(joystick.get(), SDL_GAMEPAD_BUTTON_WEST, false);
        SDL_UpdateJoysticks();
        for (std::uint64_t tick = 1; tick < channel_ticks; ++tick)
            advance(limits::step);
        if (match_->sites()[field_.middle].assault != 0)
            throw std::runtime_error("Controller Activate did not start the flag assault");
        for (std::uint64_t tick = 0; tick < assault_duration(SiteKind::Graveyard); ++tick)
            match_->step();
        if (match_->sites()[field_.middle].active_owner() != 0)
            throw std::runtime_error("The controller-started graveyard assault did not finish");
        diagnostic_gamepad_.reset();
        joystick.reset();
        SDL_DetachVirtualJoystick(id);
        for (int team = 0; team < team_count; ++team)
            match_->set_reinforcements(team, stocks[team]);
    }

    ConsoleVariable reinforcement_variable(int team, std::string_view name) {
        return {name, "Set current stock and the starting cap. -1 is unlimited.",
                [this, team](const World &) { return std::to_string(match_->teams()[team].reinforcements); },
                [this, team](World &, std::string_view text) {
                    const auto amount = reinforcement_amount(text);
                    return amount && match_->set_reinforcements(team, *amount);
                }};
    }

    bool frozen() const {
        return ui_.deployment || ui_.paused || console_.open || match_->result().reason != EndReason::Running;
    }

    bool input_blocked() const {
        return camera_.death_hold || frozen() || ui_.objectives || !focused_ || input_.binding() || chat_.open() || runtime_.feedback.open();
    }

    void clear_controls() {
        input_.clear();
        match_->world().player_intent({.cancelled = true});
        match_->cancel_interaction();
        primary_tap_ = ability_tap_ = secondary_tap_ = pad_aim_ = false;
        class_taps_ = 0;
    }

    void set_console(bool open) {
        console_.set_open(open);
        clear_controls();
    }

    void toggle_menu() {
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            return;
        if (chat_.open()) {
            chat_.close();
            clear_controls();
            return;
        }
        if (console_.open) {
            set_console(false);
            return;
        }
        if (ui_.objectives)
            ui_.objectives = false;
        else if ((ui_.paused || ui_.deployment) && ui_.menu_navigation.back()) {
            // Return to the parent page before closing the menu.
        } else if (!ui_.deployment && match_->result().reason == EndReason::Running) {
            ui_.paused = !ui_.paused;
            ui_.menu_navigation.show(GameMenuPage::Root);
        }
        clear_controls();
    }

    void toggle_objectives() {
        if (ui_.objectives || (!console_.open && (ui_.deployment || ui_.paused || !frozen()))) {
            ui_.objectives = !ui_.objectives;
            clear_controls();
        }
    }

    void resume_session() {
        ui_.deployment = ui_.paused = ui_.objectives = false;
        ui_.menu_navigation.show(GameMenuPage::Root);
        ui_.message.clear();
        const auto role = std::find(playable_roles.begin(), playable_roles.end(), match_->player_role());
        if (role != playable_roles.end())
            ui_.role = static_cast<int>(role - playable_roles.begin());
        clear_controls();
        accumulator_ = 0;
        synchronize_player();
    }

    bool take_control(Handle body) {
        if (!match_->take_control(body))
            return false;
        resume_session();
        return true;
    }

    void enter_observer() {
        overlays_.spectated = {};
        match_->observe();
        resume_session();
    }

    void configure_combat_ai() {
        const auto user = options_.settings.empty() ? options_.output / "user" : options_.settings.parent_path();
        runtime_.combat_models.use_profile(options_.assets, user);
        combat_session_.configure(match_->world(), options_.assets, user, settings_, options_.adaptive_combat,
                                  options_.capture ? 0 : team_count);
        if (!combat_session_.error().empty())
            ui_.message = combat_session_.error();
        else if (ui_.message.starts_with("Adaptive combat AI"))
            ui_.message.clear();
    }

    void ensure_activate_binding() {
        if (input_.binding(Action::Activate) == SDL_SCANCODE_UNKNOWN) {
            for (const auto key : {SDL_SCANCODE_E, SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9}) {
                bool occupied = false;
                for (unsigned i = 0; i < static_cast<unsigned>(Action::Count); ++i) {
                    const auto action = static_cast<Action>(i);
                    occupied |= input_.binding(action) == key && action != Action::OrbitRight;
                }
                if (!occupied && input_.set_binding(Action::Activate, key))
                    break;
            }
        }
    }

    void save_settings() {
        runtime_.remember_window_settings(settings_);
        auto saved = settings_;
        if (options_.adaptive_combat.mode)
            saved.combat_ai_mode = saved_combat_mode_;
        saved.save(options_.settings, saved_input_);
    }

    void reset() {
        chat_.close();
        auto stocks = options_.reinforcements;
        if (match_)
            for (int team = 0; team < team_count; ++team)
                stocks[team] = match_->teams()[team].reinforcement_cap;
        combat_session_.finish();
        match_ = std::make_unique<Match>(catalog_, field_, settings_.spawn_rosters(catalog_.factions));
        runtime_.team_chat.attach(match_->world(), options_.settings.empty() ? options_.output : options_.settings.parent_path());
        for (int team = 0; team < team_count; ++team)
            match_->set_reinforcements(team, stocks[team]);
        audio_->clear_world();
        audio_scene_.reset(match_->world());
        signal_cursor_ = 0;
        announced_result_ = EndReason::Running;
        motion_.clear();
        overlays_ = UiState{};
        console_.set_open(false);
        clear_controls();
        ui_ = HudState{.from_title = options_.from_title};
        configure_combat_ai();
        camera_.map_radius = field_.terrain.playable_radius();
        camera_.far_distance = 1920;
        camera_.focus(field_.point(2.2, 3.), 66.);
        camera_.yaw = -.84;
        camera_.pitch = .54;
        camera_.aim_zoom = 0;
        accumulator_ = 0;
        possessed_ = {};
    }

    void begin_frame() {
        drawable_size(window_, &width_, &height_);
        width_ = std::max(1, width_);
        height_ = std::max(1, height_);
        runtime_.icons.prepare(catalog_);
        runtime_.new_frame();
        const auto display = ImGui::GetIO().DisplaySize;
        const float scale = hud_viewport_scale(display.x, display.y, settings_.ui_scale);
        if (scale != hud_scale_) {
            style_hud(scale);
            hud_scale_ = scale;
        }
        ImGui::NewFrame();
    }

    bool poll() {
        input_.begin_frame();
        float look_x = 0, look_y = 0, zoom = 0;
        SDL_Event event;
        auto &io = ImGui::GetIO();
        const auto &world = match_->world();
        while (runtime_.poll(event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                quit_ = true;
                break;
            }
            if (input_.fast_forward_requested(event) && !ui_.deployment &&
                match_->result().reason == EndReason::Running)
                return true;
            const auto route = runtime_.route_event(event, input_);
            if (route != AppRuntime::EventRoute::Scene) {
                if (route == AppRuntime::EventRoute::ConsoleToggle || route == AppRuntime::EventRoute::FeedbackToggle) {
                    chat_.close();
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
            if (chat_.shortcut(event, input_, !input_blocked() && world.possessed() && !io.WantTextInput)) {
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
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && focused_) {
                const auto key = event.key.scancode;
                if (key == SDL_SCANCODE_ESCAPE || key == input_.binding(Action::Pause) ||
                         key == input_.binding(Action::Menu))
                    toggle_menu();
                else if (key == input_.binding(Action::Atlas) && !io.WantTextInput)
                    toggle_objectives();
            }
            const bool blocked = input_blocked();
            input_.event(event, blocked || io.WantTextInput);
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT &&
                focused_ && !io.WantCaptureMouse && (console_.open || (!blocked && match_->player_team() < 0))) {
                const double aspect = static_cast<double>(width_) / height_;
                const auto close = obstructed_view(aspect);
                const auto spectator = spectator_view(world, overlays_.spectated, camera_,
                    settings_.character_first_person, aspect, &motion_, alpha());
                const auto view = spectator ? spectator->camera : close ? *close : camera_view(aspect);
                const auto hidden = spectator ? spectator->hidden :
                    camera_.first_person || camera_.collision_distance < 3 ? world.possessed() : Handle{};
                overlays_.selected = pick_object(world, view, event.button.x, event.button.y, io.DisplaySize.x,
                                                 io.DisplaySize.y, hidden);
                if (console_.open)
                    console_.select_target(world, overlays_.selected);
                console_.focus = console_.open;
            }
            if (blocked || input_.down(Action::HudCursor) || (io.WantCaptureMouse && !window_relative_mouse(window_)))
                continue;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_RIGHT && world.possessed())
                secondary_tap_ = true;
            if (event.type == SDL_EVENT_MOUSE_MOTION &&
                (world.possessed() || (event.motion.state & SDL_BUTTON_RMASK))) {
                look_x += event.motion.xrel;
                look_y += event.motion.yrel;
            }
            if (event.type == SDL_EVENT_MOUSE_WHEEL)
                zoom += event.wheel.y;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
                primary_tap_ = true;
        }
        if (!input_blocked() && !overlays_.spectated) {
            camera_.orbit(look_x, look_y, world.player_noclip(), settings_.mouse_aim_sensitivity);
            camera_.zoom(zoom * .10, 4.8);
        }
        mouse_aim_ = look_x != 0 || look_y != 0;
        return false;
    }

    void synchronize_player() {
        const auto &world = match_->world();
        if (hold_death_camera(camera_, world, possessed_, alpha())) return;
        overlays_.sync_spectator(world);
        const auto &space = field_.terrain.space();
        if (const auto *actor = world.inspect(world.possessed())) {
            if (possessed_ != actor->handle) {
                camera_.focus(actor->position, 7.2);
                camera_.yaw = actor->yaw + pi;
                camera_.pitch = .34;
                if (match_->countdown() > 0) {
                    camera_.yaw = field_.starts[actor->faction].heading(field_.terrain, actor->position) + pi;
                    camera_.pitch = .16;
                }
                if (settings_.character_first_person && !options_.profile_seconds)
                    camera_.toggle_first_person();
                possessed_ = actor->handle;
            }
            camera_.set_mounted(actor->mount.phase != MountPhase::Foot);
            const auto observed = motion_.pose(world, actor->handle, alpha());
            const auto feet = observed ? observed->position : actor->position;
            const auto &unit = world.catalog().units.at(actor->base);
            const double crouch = unit.has(Capability::Sneak)
                ? motion_.art(world, *actor, WeaponStyle::Blade, feet, alpha()).crouch : 0.;
            const double eye = (camera_.first_person ? CameraRig::eye_height : CameraRig::orbit_height) -
                               sneak_crouch * crouch;
            const double art_time = world.time() - (1 - alpha()) * limits::step;
            camera_.track(space, activity_camera_target(space, *actor, feet, eye, art_time, camera_.first_person), true);
        } else if (possessed_) {
            camera_.set_mounted(false);
            if (camera_.first_person)
                camera_.toggle_first_person();
            if (const int team = match_->player_team(); team >= 0) {
                auto yard = field_.strongholds[team].muster;
                double nearest = std::numeric_limits<double>::infinity();
                for (std::size_t i = 0; i < field_.sites.size(); ++i) {
                    const auto &site = field_.sites[i];
                    if (site.kind != SiteKind::Graveyard || match_->sites()[i].active_owner() != team) continue;
                    const auto distance = space.dist(space.ground(camera_.target), space.ground(site.flag));
                    if (distance < nearest) { nearest = distance; yard = site.flag; }
                }
                camera_.focus(yard, 21);
            }
            camera_.pitch = .62;
            possessed_ = {};
        }
    }

    void cycle_soldier() {
        const auto &world = match_->world();
        const auto actors = world.actors();
        auto cursor = std::find(actors.begin(), actors.end(), overlays_.selected);
        for (std::size_t i = 0; i < actors.size(); ++i) {
            if (cursor == actors.end() || ++cursor == actors.end())
                cursor = actors.begin();
            if (match_->can_control(*cursor)) {
                overlays_.selected = *cursor;
                camera_.focus(world.inspect(*cursor)->position, 15);
                return;
            }
        }
    }

    void advance(double delta) {
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        const bool has_player = static_cast<bool>(world.possessed());
        const auto &io = ImGui::GetIO();
        auto &gamepad = diagnostic_gamepad_ ? *diagnostic_gamepad_ : runtime_.gamepad;
        auto pad = gamepad.sample(input_blocked() || io.WantTextInput, has_player, camera_.free);
        overlays_.controller = gamepad.name();
        if (pad.hit(Action::Menu) && focused_ && !input_.binding() && !runtime_.feedback.open())
            toggle_menu();
        if (pad.hit(Action::Atlas) && focused_ && !input_.binding() && !io.WantTextInput && !runtime_.feedback.open())
            toggle_objectives();
        if (pad_connected_ && !pad.connected)
            clear_controls();
        pad_connected_ = pad.connected;
        const bool admitted = !options_.profile_seconds && !input_blocked() && !io.WantTextInput;
        const bool hud_cursor = admitted && input_.down(Action::HudCursor);
        const bool relative = has_player && admitted && !hud_cursor;
        if (window_relative_mouse(window_) != relative)
            set_window_relative_mouse(window_, relative);
        if (!admitted)
            clear_controls();
        if (frozen() || runtime_.feedback.open()) {
            accumulator_ = 0;
            motion_.clear();
            return;
        }
        const auto down = [&](Action action) {
            return admitted && (input_.down(action) || pad.down[static_cast<unsigned>(action)]);
        };
        const auto pressed = [&](Action action) {
            return admitted && (input_.pressed(action) || pad.hit(action));
        };
        if (admitted && (input_.pressed(Action::Possess) || (match_->player_team() < 0 && pad.hit(Action::Possess)))) {
            if (match_->player_team() >= 0) {
                enter_observer();
                return;
            }
            if (!match_->can_control(overlays_.selected))
                cycle_soldier();
            if (take_control(overlays_.selected))
                return;
        }
        const double x = admitted ? input_.down(Action::Right) - input_.down(Action::Left) + pad.x : 0.;
        const double z =
            admitted ? input_.down(Action::Forward) - input_.down(Action::Back) + pad.forward : 0.;
        if (admitted && !overlays_.spectated) {
            camera_.orbit(pad.look_x * delta * 230, pad.look_y * delta * 190, world.player_noclip(),
                          settings_.controller_aim_sensitivity);
            camera_.zoom(pad.zoom * delta, 4.8);
        }
        if (pressed(Action::FirstPerson) && (has_player || overlays_.spectated)) {
            if (has_player) {
                if (camera_.toggle_first_person())
                    settings_.character_first_person = camera_.first_person;
            } else
                settings_.character_first_person = !settings_.character_first_person;
            if (!options_.settings.empty() && !options_.capture)
                save_settings();
        }
        if (has_player) {
            if (pressed(Action::Mount))
                world.queue_player_mount(world.possessed());
            if (pressed(Action::Jump))
                world.jump(world.possessed());
            if (pressed(Action::Activate) && !match_->interact())
                world.interact_amenity(world.possessed());
            ability_tap_ |= pressed(Action::Ability);
            secondary_tap_ |= pressed(Action::Secondary);
            class_taps_ |= class_ability_taps(input_, pad);
        } else if (match_->player_team() < 0 && admitted) {
            if (pressed(Action::Freecam) || pressed(Action::Overview) || pressed(Action::Focus))
                overlays_.spectated = {};
            if (!overlays_.spectated) {
                if (pressed(Action::Freecam))
                    camera_.toggle_free(space, static_cast<double>(width_) / height_);
                if (camera_.free)
                    fly_camera(camera_, space, input_, pad, 27 * delta);
                else if (x || z) {
                    const double step = (down(Action::Sprint) ? 45 : 27) * delta;
                    camera_.move(space, x * step, 0, z * step);
                    camera_.track(space, field_.terrain.surface(camera_.target));
                }
                const auto orbit_right = input_.binding(Action::OrbitRight) == SDL_SCANCODE_UNKNOWN
                    ? Action::Activate : Action::OrbitRight;
                camera_.yaw += (input_.down(orbit_right) - input_.down(Action::OrbitLeft)) * delta;
                if (pressed(Action::Overview))
                    camera_.overview(field_.point(0, 0), space);
                else if (pressed(Action::Focus)) {
                    const auto selected = world.object(overlays_.selected);
                    camera_.focus(selected ? selected->position : field_.point(0, 0), selected ? 15 : 35);
                }
            }
            if (pressed(Action::SelectNext))
                cycle_soldier();
        }
        const auto buttons = window_mouse(nullptr, nullptr);
        const bool world_mouse = admitted && !hud_cursor && (relative || !io.WantCaptureMouse);
        const bool primary = world_mouse && (buttons & SDL_BUTTON_LMASK);
        const bool secondary = down(Action::Secondary) || (world_mouse && (buttons & SDL_BUTTON_RMASK));
        if (!pad.connected || !admitted || mouse_aim_ || primary || (buttons & SDL_BUTTON_RMASK) ||
            input_.down(Action::Ability) || input_.down(Action::Secondary))
            pad_aim_ = false;
        else if (pad.aiming())
            pad_aim_ = true;
        const double speed = match_->countdown() > 0 ? 1. : settings_.speed;
        accumulator_ = std::min(.4, accumulator_ + delta * speed);
        const FrameStepBudget frame_budget;
        for (unsigned i = 0; accumulator_ + 1e-12 >= limits::step && i < limits::max_catchup &&
                             match_->result().reason == EndReason::Running;
             ++i) {
            if (frame_budget.should_yield(i)) {
                ++simulation_budget_yields_;
                break;
            }
            if (const auto *actor = world.inspect(world.possessed()); actor && options_.profile_seconds) {
                const auto feet = actor->position;
                const auto north = space.fermi(feet)[1];
                const auto heading = space.log(feet, field_.road_point(north - 2.5));
                const auto axes = space.frame(feet);
                const double yaw = std::atan2(space.dot(heading, axes.east), space.dot(heading, axes.north));
                camera_.yaw = yaw + pi;
                world.player_intent({.east = std::sin(yaw), .north = std::cos(yaw),
                                     .facing_yaw = yaw, .facing = true});
            } else if (actor && admitted) {
                const auto &unit = catalog_.units.at(actor->base);
                const auto style = weapon_style(unit, catalog_.attacks.at(unit.attack));
                const auto yaw = camera_.yaw_at(space, actor->position);
                world.player_intent({CameraRig::movement_east(yaw, x, z),
                                     CameraRig::movement_north(yaw, x, z),
                                     primary || primary_tap_,
                                     down(Action::Ability) || ability_tap_,
                                     {},
                                     yaw + pi,
                                     true,
                                     camera_.aim_elevation(style == WeaponStyle::Siege),
                                     down(Action::Sprint),
                                     secondary || secondary_tap_,
                                     false,
                                     pad_aim_, class_taps_, 0., character_aim::parallax(camera_,world)});
            }
            motion_.begin_step(world);
            match_->step();
            motion_.end_step(world);
            if (options_.profile_seconds)
                profile_tick_times_.push_back(world.stats().last_tick_ms);
            const auto listener = spectator_listener(world, overlays_.spectated,
                camera_view(static_cast<double>(width_) / height_));
            audio_scene_.step(*audio_, world, motion_, listener);
            audio_->phase(match_->result().reason != EndReason::Running ? "complete" : match_->countdown() > 0 ? "preparation" : "battle");
            audio_->events(world.events());
            audio_->sounds(world.sounds());
            world.clear_sounds();
            primary_tap_ = ability_tap_ = secondary_tap_ = false;
            class_taps_ = 0;
            accumulator_ -= limits::step;
        }
        synchronize_player();
        const auto *player = world.inspect(world.possessed());
        const double zoom = player && player->weapon.phase == WeaponPhase::Draw && secondary ? 1. : 0.;
        camera_.aim_zoom = std::lerp(camera_.aim_zoom, zoom, 1 - std::exp(-16 * delta));
    }

    double alpha() const {
        return frozen() || runtime_.feedback.open() ? 1. : std::clamp(accumulator_ / limits::step, 0., 1.);
    }

    std::optional<Camera> obstructed_view(double aspect) const {
        if (camera_.collision_distance >= CameraRig::minimum_orbit_clearance)
            return {};
        const auto &world = match_->world();
        const auto *actor = world.inspect(world.possessed());
        if (!actor)
            return {};
        const auto &unit = catalog_.units.at(actor->base);
        const auto style = weapon_style(unit, catalog_.attacks.at(unit.attack));
        return camera_.obstructed_character_view(field_.terrain.space(), aspect, style == WeaponStyle::Siege);
    }

    Camera camera_view(double aspect) const {
        const auto &terrain = field_.terrain;
        const auto &space = terrain.space();
        auto view = character_aim::view(camera_,match_->world(),aspect);
        if (match_->world().possessed() || camera_.free || camera_.first_person)
            return view;
        auto orbit = camera_;
        while (orbit.pitch < 1.53 && space.height(view.position) < terrain.height(view.position) + .6) {
            orbit.pitch = std::min(1.53, orbit.pitch + .16);
            view = orbit.view(space, aspect);
        }
        return view;
    }

    HudRequest draw_frame() {
        const bool profiling = options_.profile_seconds != 0;
        auto phase = profiling ? Clock::now() : Clock::time_point{};
        const auto measure = [&](double &result) {
            if (profiling) {
                const auto now = Clock::now();
                result = std::chrono::duration<double, std::milli>(now - phase).count();
                phase = now;
            }
        };
        auto &world = match_->world();
        const auto &space = field_.terrain.space();
        const auto aspect = static_cast<double>(width_) / height_;
        camera_.collision_distance = 1000;
        if (world.possessed() && !camera_.first_person && !world.player_noclip() && !camera_.free) {
            const auto desired = camera_.view(space, aspect);
            camera_.collision_distance = world.camera_clearance(camera_.target, desired.position);
        }
        const auto close_view = obstructed_view(aspect);
        overlays_.sync_spectator(world);
        const auto spectator = spectator_view(world, overlays_.spectated, camera_, settings_.character_first_person,
                                               aspect, &motion_, alpha());
        const auto camera = spectator ? spectator->camera : close_view ? *close_view : camera_view(aspect);
        if (profiling)
            profile_camera_position_ = camera.position;
        const bool eye_view = spectator ? spectator->first_person : camera_.first_person || close_view.has_value();
        const auto hidden = spectator ? spectator->hidden :
            eye_view || camera_.collision_distance < 3 ? world.possessed() : Handle{};
        measure(profile_camera_ms_);
        renderer_->draw(world, camera, width_, height_, settings_.graphics.scene, hidden, &motion_, alpha(), eye_view, {},
                        match_->player_team());
        if (profiling)
            phase = Clock::now();
        overlays_.menu = frozen() || ui_.objectives;
        std::array<OverheadName, team_count * 2> officer_names;
        for (int team = 0; team < team_count; ++team) {
            const auto &army = match_->teams()[team];
            officer_names[team * 2] = {army.general, match_->general_definition(team).name};
            officer_names[team * 2 + 1] = {army.captain, "CAPTAIN"};
        }
        draw_world_overlays(overlays_, world, camera, runtime_.icons, settings_, console_.open, &motion_,
                            alpha(), match_->player_team(), &input_, false, spectator ? &*spectator : nullptr,
                            officer_names, &runtime_);
        const auto previous_graphics = settings_.graphics;
        auto request = draw_hud(ui_, settings_, field_, *match_, *renderer_, camera, overlays_, input_, runtime_,
                                !options_.capture);
        if (settings_.graphics != previous_graphics)
            runtime_.set_presentation(settings_.graphics, options_.capture || options_.profile_seconds, options_.no_vsync);
        chat_.draw_content(runtime_.content_ui(), world, input_, match_->player_team(), focused_ && !input_blocked());
        const bool console_was_open = console_.open;
        const auto console_request = draw_console(overlays_, world, settings_, console_, console_policy_);
        if (console_request.spectator_started) {
            if (ui_.deployment)
                match_->observe();
            resume_session();
        }
        request.quit |= console_request.quit;
        request.save |= console_request.save;
        request.restart |= console_request.restart;
        if (console_was_open && !console_.open)
            clear_controls();
        ImGui::Render();
        runtime_.draw_content_ui();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        runtime_.draw_feedback("RIMEGATE VALLEY", settings_.ui_scale, [&] {
            auto data = feedback_settings(settings_, input_);
            data["battle"] = feedback_battle(world, camera, renderer_->stats(), audio_->stats(), overlays_.selected);
            data["match"] = {{"deployment", ui_.deployment}, {"paused", ui_.paused}, {"objectives_open", ui_.objectives},
                             {"player_team", match_->player_team()}, {"countdown", match_->countdown()},
                             {"result", static_cast<int>(match_->result().reason)}};
            data["recent_signal"] = ui_.message;
            return data;
        });
        if (!console_request.destination.empty()) {
            runtime_.travel_request = console_request.destination;
            request.return_to_title = true;
        }
        measure(profile_hud_ms_);
        if (!options_.capture) {
            audio_->master = settings_.master;
            audio_->effects = settings_.effects;
            audio_->ambience = settings_.ambience;
            audio_->music = settings_.music;
            audio_->muted = settings_.mute;
            ui_.menu_navigation.sounds.play(*audio_);
            match_->objective_signals().since(signal_cursor_, [&](const ObjectiveSignal &signal) {
                audio_->emit_bound(signal.binding, {}, signal.alternate);
            });
            const auto result = match_->result();
            if (result.reason != EndReason::Running && announced_result_ == EndReason::Running)
                audio_->emit_bound(result.winner < 0 ? "valley:draw" : "valley:result", {}, result.winner == 1);
            announced_result_ = result.reason;
            audio_->pump(world, camera,
                         audio_scene_.sources(*audio_, world, motion_, camera, alpha(), frozen() || runtime_.feedback.open()));
        }
        measure(profile_audio_ms_);
        return request;
    }

    void apply(const HudRequest &request) {
        if (request.spawn_roster_changed) {
            if (ui_.deployment)
                reset();
            else
                match_->world().set_spawn_rosters(settings_.spawn_rosters(catalog_.factions));
        }
        if (request.combat_ai_changed)
            configure_combat_ai();
        if ((request.save || request.combat_ai_changed) && !options_.settings.empty() && !options_.capture)
            save_settings();
        combat_session_.checkpoint(match_->world());
        for (int team = 0; team < team_count; ++team)
            if (request.reinforcements[team])
                match_->set_reinforcements(team, *request.reinforcements[team]);
        if (request.quit || request.return_to_title) {
            return_to_title_ = request.return_to_title;
            quit_ = true;
        }
        if (request.restart) {
            reset();
            return;
        }
        if (request.resume)
            resume_session();
        if (request.watch)
            enter_observer();
        if (request.console)
            set_console(true);
        if (request.toggle_map)
            toggle_objectives();
        if (request.join >= 0) {
            if (match_->join(request.join, playable_roles[ui_.role]))
                resume_session();
            else
                ui_.message = "Could not take control of that class in this match.";
        }
        if (request.focus && match_->player_team() < 0) {
            overlays_.spectated = {};
            camera_.focus(*request.focus, 29);
        }
    }

    const Options &options_;
    const Catalog &catalog_;
    const Battlefield &field_;
    AppRuntime &runtime_;
    ConsoleOverlay &console_;
    const std::array<ConsoleVariable, team_count> variables_;
    const ConsolePolicy console_policy_;
    bool quit_ = false, focused_ = true;
    bool return_to_title_ = false;
    bool primary_tap_ = false, ability_tap_ = false, secondary_tap_ = false;
    unsigned class_taps_ = 0;
    bool mouse_aim_ = false, pad_aim_ = false, pad_connected_ = false;
    SDL_Window *window_ = nullptr;
    int width_ = 1440, height_ = 900;
    float hud_scale_ = 0.f;
    Input input_, saved_input_;
    std::unique_ptr<Gamepad> diagnostic_gamepad_;
    CombatSession combat_session_;
    std::unique_ptr<Match> match_;
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<Audio> audio_;
    AudioScene audio_scene_;
    std::uint64_t signal_cursor_ = 0;
    EndReason announced_result_ = EndReason::Running;
    MotionHistory motion_;
    CameraRig camera_;
    h3::Vec profile_camera_position_;
    double profile_camera_ms_ = 0, profile_hud_ms_ = 0, profile_audio_ms_ = 0;
    std::vector<double> profile_tick_times_;
    Handle possessed_;
    HudState ui_;
    TeamChatOverlay chat_;
    UiState overlays_;
    Settings settings_;
    combat_ai::Mode saved_combat_mode_ = combat_ai::Mode::Off;
    double accumulator_ = 0;
    std::uint64_t simulation_budget_yields_ = 0;
};
} // namespace

bool play_from_title(AppRuntime &runtime, const fs::path &assets, const fs::path &settings, const fs::path &output,
                     const std::string &scenario, bool no_vsync, const CombatAiOptions &combat_ai, const std::string &rules_id) {
    const Options options{.assets = assets, .output = output, .settings = settings, .from_title = true,
                          .no_vsync = no_vsync, .adaptive_combat = combat_ai};
    auto catalog = load_catalog(options.assets, settings.parent_path(), options.assets / "valley", scenario);
    select_match_rules(catalog, rules_id, "valley:rimegate");
    LandscapeEvaluation landscape_scope(catalog.landscape_content);
    const Battlefield field(catalog);
    Client client(options, catalog, field, runtime);
    client.initialize();
    return client.run();
}

int tool_main(int argc, char **argv) {
    Options options;
    try {
        options = parse_options(argc, argv);
        if (options.source_candidate_views != !options.candidate_pack.empty())
            throw std::invalid_argument("Candidate views require a candidate pack, and vice versa");
        if (options.atlas) {
            write_atlas(Battlefield{}, options.output / "rimegate-valley.svg");
            return 0;
        }
        const auto catalog = load_catalog(options.assets, {}, options.source_candidate_views ? options.candidate_pack :
                                                                                              options.assets / "valley",
                                          "valley:rimegate");
        LandscapeEvaluation landscape_scope(catalog.landscape_content);
        if (options.source_survey_views) {
            capture_source_survey(catalog, options.assets, options.output);
            return 0;
        }
        if (options.source_hall_views) {
            capture_source_halls(catalog, options.assets, options.output);
            return 0;
        }
        if (options.source_candidate_views) {
            capture_source_candidates(catalog, options.assets, options.output);
            return 0;
        }
        const Battlefield field(catalog);
        if (options.simulate && !options.capture) {
            CombatSession learner;
            Settings settings;
            if (!options.settings.empty()) {
                Input input;
                settings.load(options.settings, input);
            }
            if (options.adaptive_combat.mode)
                settings.combat_ai_mode = *options.adaptive_combat.mode;
            Match match(catalog, field, settings.spawn_rosters(catalog.factions));
            const auto user = options.settings.empty() ? options.output / "user" : options.settings.parent_path();
            learner.configure(match.world(), options.assets, user, settings, options.adaptive_combat, team_count);
            match.world().set_fast_forward(true);
            for (int team = 0; team < team_count; ++team)
                match.set_reinforcements(team, options.reinforcements[team]);
            for (unsigned i = 0; i < options.simulate * 30 && match.result().reason == EndReason::Running;
                 ++i) {
                match.step();
                learner.checkpoint(match.world());
            }
            learner.finish();
            auto receipt = match_receipt(field, match);
            receipt["adaptive_combat_ai"] = learner.report(match.world());
            receipt["captures"] = Json::array();
            write_receipt(options, receipt);
        } else {
            AppRuntime runtime;
            Client client(options, catalog, field, runtime);
            client.initialize();
            if (options.capture)
                client.capture();
            else
                client.run();
        }
        return 0;
    } catch (const std::exception &error) {
        std::error_code ec;
        std::filesystem::create_directories(options.output, ec);
        std::ofstream(options.output / "last-error.txt") << error.what() << '\n';
        if (!options.capture && !options.simulate && !options.atlas && !options.profile_seconds)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Rimegate Valley", error.what(), nullptr);
        return 1;
    }
}
} // namespace curved::valley
