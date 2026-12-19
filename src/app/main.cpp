#include "app/ai_test_cell.hpp"
#include "view/character_aim.hpp"
#include "app/field_showcase.hpp"
#include "app/field_camera.hpp"
#include "app/training_regimen_screen.hpp"
#include "app/arena_session.hpp"
#include "app/combat_session.hpp"
#include "ai/combat_profiles.hpp"
#include "app/front_menu.hpp"
#include "app/feedback_snapshot.hpp"
#include "app/frame_step_budget.hpp"
#include "app/testing_room.hpp"
#include <cctype>
#include "app/gamepad.hpp"
#include "app/input.hpp"
#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "audio/audio.hpp"
#include "audio/scene.hpp"
#include "content/catalog.hpp"
#include "content/matches_content.hpp"
#include "modes/pack_match.hpp"
#include "ui/match_hud.hpp"
#include "core/path.hpp"
#ifdef CURVED_HAS_CINDERLOCK
#include "modes/cinderlock/client.hpp"
#endif
#include "modes/gulch/client.hpp"
#ifdef CURVED_HAS_SALTWAKE
#include "modes/saltwake/client.hpp"
#endif
#ifdef CURVED_HAS_KILNWATER
#include "modes/kilnwater/client.hpp"
#endif
#ifdef CURVED_HAS_TIDEGLASS
#include "modes/tideglass/client.hpp"
#endif
#ifdef CURVED_HAS_STORMGLASS
#include "modes/stormglass/client.hpp"
#endif
#include "modes/valley/atlas.hpp"
#include "modes/valley/battlefield.hpp"
#include "modes/valley/client.hpp"
#ifdef CURVED_HAS_COPPERMERE
#include "modes/coppermere/client.hpp"
#endif
#include "sim/world.hpp"
#include "sim/weapon.hpp"
#include "ui/ref_id.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include "view/actor_rig.hpp"
#include "view/motion.hpp"
#include "view/picking.hpp"
#include "view/renderer.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include <numbers>
#include <numeric>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
// clang-format off
#include <windows.h>
#include <psapi.h>
// clang-format on
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace curved {
namespace fs = std::filesystem;
struct Options {
    fs::path assets, user, output;
    fs::path team_chat_model, bundled_pack;
    std::string profile_camera, start_session, start_map, scenario, rules_id;
    std::string pack_match_diagnostic;
    std::optional<ArenaMode> arena;
    std::string sandbox_map;
    CombatAiOptions adaptive_combat;
    CombatDrillOptions ai_test;
    std::optional<unsigned> field_lesson;
    bool ai_test_seed_explicit = false;
    int ai_test_seconds = 0;
    int training_regimen_episodes = 0;
    bool training_regimen_diagnostic = false;
    TrainingRegimenOptions training_options{true,true,true};
    bool training_start_fast = false;
    int frames = 0, warmup = 0, population = -1, map = -1, width = 0, height = 0;
    double seconds = 0;
    bool diagnostic = false, polish = false, structures = false, frontier = false, no_vsync = false, mute = false,
         fill_population = false, menu = false, native_cpu_profile = false, cpu_terrain_rebase = false,
         spooky = false, weapons = false, globe = false, runes = false, classes = false, movement = false,
         amenities = false,
         capture_audio = false, hidden = false, title_capture = false, valley_atlas = false, from_title = false;
    bool coppermere_diagnostic = false, coppermere_match_diagnostic = false, gulch_diagnostic = false, hud_only = false;
    bool coppermere_water_diagnostic = false;
    bool coppermere_entry_diagnostic = false;
    bool gulch_entry_diagnostic = false;
    std::string coppermere_fidelity_batch;
    bool cinderlock_diagnostic = false;
    bool kilnwater_diagnostic = false;
    bool tideglass_diagnostic = false;
    bool stormglass_diagnostic = false;
    bool saltwake_diagnostic = false;
    bool camera_diagnostic = false;
    bool travel_diagnostic = false;
    FieldShowcase showcase=FieldShowcase::None;
    bool coppermere_grass_blades = true;
};
static Options options(int argc, char **argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string key = argv[i];
        auto value = [&]() {
            if (i + 1 >= argc)
                throw std::runtime_error("Missing value for " + key);
            return std::string(argv[++i]);
        };
        const auto path = [&]() {
            const auto bytes = value();
            return fs::path(std::u8string(bytes.begin(), bytes.end()));
        };
        if (key == "--assets")
            o.assets = path();
        else if (key == "--user")
            o.user = path();
        else if (key == "--output")
            o.output = path();
        else if (key == "--team-chat-model")
            o.team_chat_model = path();
        else if (key == "--frames")
            o.frames = std::stoi(value());
        else if (key == "--warmup-ticks")
            o.warmup = std::stoi(value());
        else if (key == "--population")
            o.population = std::stoi(value());
        else if (key == "--session")
            o.start_session = value();
        else if (key == "--pack-match-diagnostic")
            o.pack_match_diagnostic = value();
        else if (key == "--map")
            o.map = std::stoi(value());
        else if (key == "--width")
            o.width = std::stoi(value());
        else if (key == "--height")
            o.height = std::stoi(value());
        else if (key == "--profile-seconds")
            o.seconds = std::stod(value());
        else if (key == "--ai-test-seconds")
            o.ai_test_seconds = std::stoi(value());
        else if (key == "--field-lesson") {
            const auto lesson=value();
            if (lesson.size()!=1 || lesson[0]<'0' || lesson[0]>'4')
                throw std::runtime_error("--field-lesson expects 0 through 4");
            o.field_lesson=static_cast<unsigned>(lesson[0]-'0');
        }
        else if (key == "--training-diagnostic-lesson") {
            const auto lesson=value();
            if(lesson=="combat") o.training_options.diagnostic_lesson=TrainingLesson::SkillCombat;
            else if(lesson=="navigation") o.training_options.diagnostic_lesson=TrainingLesson::SkillNavigation;
            else if(lesson=="riding") o.training_options.diagnostic_lesson=TrainingLesson::SkillRiding;
            else if(lesson=="water") o.training_options.diagnostic_lesson=TrainingLesson::SkillWater;
            else throw std::runtime_error("Unknown diagnostic skill lesson");
        } else if (key == "--training-context") {
            const auto context=value();
            if(context!="test-cell" && context!="battles") throw std::runtime_error("Training context must be test-cell or battles");
            o.training_options.test_cell=context=="test-cell";
        } else if (key == "--training-curriculum") {
            const auto curriculum=value();
            if(curriculum!="guided" && curriculum!="practice-only" && curriculum!="legacy")
                throw std::runtime_error("Training curriculum must be guided, practice-only or legacy");
            o.training_options.guided=curriculum!="legacy";o.training_options.demonstrations=curriculum=="guided";
        } else if(key=="--training-start-fast") o.training_start_fast=true;
        else if (key == "--training-regimen-diagnostic")
            o.training_regimen_diagnostic = true;
        else if (key == "--training-regimen-episodes") {
            o.training_regimen_episodes = std::stoi(value());
            if (o.training_regimen_episodes < 1) throw std::runtime_error("A training run needs at least one episode");
        }
        else if (key == "--ai-test-optimizer")
            o.adaptive_combat.training_trial = ai_test_optimizer(value());
        else if (key == "--ai-test-model") {
            const auto model = value();
            o.adaptive_combat.ai_test_model = combat_ai::weight_set_from_name(model);
            if (!o.adaptive_combat.ai_test_model)
                throw std::runtime_error("Unknown --ai-test-model " + model);
        } else if (key == "--ai-test-fresh")
            o.adaptive_combat.ai_test_fresh = true;
        else if (key == "--ai-test-single-action")
            o.adaptive_combat.ai_test_single_action = true;
        else if (key == "--ai-test-aim-objective") {
            o.adaptive_combat.ai_test_aim_objective = combat_ai::aim_objective_from_name(value());
            if (!o.adaptive_combat.ai_test_aim_objective)
                throw std::runtime_error("--ai-test-aim-objective expects alignment, fixed, combat, fourier, or complex");
        } else if (key == "--ai-test-classes")
            o.ai_test.classes = ai_test_classes(value());
        else if (key == "--ai-test-copies")
            o.ai_test.copies = std::stoi(value());
        else if (key == "--ai-test-seed") {
            const auto seed = std::stoull(value());
            if (seed > UINT32_MAX)
                throw std::runtime_error("--ai-test-seed expects an unsigned 32-bit number");
            o.ai_test.seed = static_cast<std::uint32_t>(seed);
            o.ai_test_seed_explicit = true;
        } else if (key == "--ai-test-targets") {
            const auto targets = value();
            if (targets == "stationary")
                o.ai_test.targets = DrillTargets::Stationary;
            else if (targets == "moving")
                o.ai_test.targets = DrillTargets::Moving;
            else if (targets == "mixed")
                o.ai_test.targets = DrillTargets::Mixed;
            else
                throw std::runtime_error("--ai-test-targets expects mixed, stationary, or moving");
        } else if (key == "--ai-test-unshaped")
            o.ai_test.shaped = false;
        else if (key == "--ai-test-setup")
            o.ai_test.setup = ai_test_setup(value());
        else if (key == "--ai-test-distractions")
            o.ai_test.distractions = ai_test_distractions(value());
        else if (key == "--profile-camera")
            o.profile_camera = value();
        else if (key == "--native-cpu-profile")
            o.native_cpu_profile = true;
        else if (key == "--combat-ai") {
            o.adaptive_combat.mode = combat_ai_mode(value());
            if (!o.adaptive_combat.mode)
                throw std::runtime_error("--combat-ai expects off, frozen, or learn");
        } else if (key == "--combat-ai-cpu")
            o.adaptive_combat.cpu = true;
        else if (key == "--combat-ai-checkpoint")
            o.adaptive_combat.checkpoint = path();
        else if (key == "--field-policy") {
            o.adaptive_combat.field_policy = path();
            if (o.adaptive_combat.field_policy.empty())
                throw std::runtime_error("--field-policy requires a model directory");
        }
        else if (key == "--combat-ai-cpu-los")
            o.adaptive_combat.cpu_los = true;
        else if (key == "--cpu-terrain-rebase")
            o.cpu_terrain_rebase = true;
        else if (key == "--diagnostic")
            o.diagnostic = true;
        else if (key == "--polish-diagnostic")
            o.diagnostic = o.polish = true;
        else if (key == "--structure-diagnostic")
            o.diagnostic = o.structures = true;
        else if (key == "--frontier-diagnostic")
            o.diagnostic = o.frontier = true;
        else if (key == "--spooky-diagnostic")
            o.diagnostic = o.spooky = true;
        else if (key == "--weapons-diagnostic")
            o.diagnostic = o.weapons = true;
        else if (key == "--rune-diagnostic")
            o.diagnostic = o.runes = true;
        else if (key == "--class-diagnostic")
            o.diagnostic = o.classes = true;
        else if (key == "--movement-diagnostic")
            o.diagnostic = o.movement = true;
        else if (key == "--amenity-diagnostic")
            o.diagnostic = o.amenities = true;
        else if (key == "--globe-diagnostic")
            o.diagnostic = o.globe = true;
        else if (key == "--capture-audio")
            o.capture_audio = true;
        else if (key == "--hidden")
            o.hidden = true;
        else if (key == "--no-vsync")
            o.no_vsync = true;
        else if (key == "--mute")
            o.mute = true;
        else if (key == "--fill-population")
            o.fill_population = true;
        else if (key == "--menu")
            o.menu = true;
        else if (key == "--title-capture")
            o.title_capture = true;
        else if (key == "--travel-diagnostic")
            o.travel_diagnostic = true;
        else if (key == "--valley-atlas")
            o.valley_atlas = true;
        else if (key == "--gulch-diagnostic")
            o.gulch_diagnostic = true;
        else if (key == "--gulch-entry-diagnostic")
            o.gulch_entry_diagnostic = true;
#ifdef CURVED_HAS_SALTWAKE
        else if (key == "--isle-diagnostic")
            o.saltwake_diagnostic = true;
#endif
#ifdef CURVED_HAS_CINDERLOCK
        else if (key == "--cinderlock-diagnostic")
            o.cinderlock_diagnostic = true;
#endif
#ifdef CURVED_HAS_KILNWATER
        else if (key == "--kilnwater-diagnostic")
            o.kilnwater_diagnostic = true;
#endif
#ifdef CURVED_HAS_TIDEGLASS
        else if (key == "--tideglass-diagnostic")
            o.tideglass_diagnostic = true;
#endif
#ifdef CURVED_HAS_STORMGLASS
        else if (key == "--stormglass-diagnostic")
            o.stormglass_diagnostic = true;
#endif
        else if (key == "--hud-only")
            o.hud_only = true;
#ifdef CURVED_HAS_COPPERMERE
        else if (key == "--coppermere-diagnostic")
            o.coppermere_diagnostic = true;
        else if (key == "--coppermere-camera-diagnostic")
            o.coppermere_diagnostic = o.camera_diagnostic = true;
        else if (key == "--coppermere-water-diagnostic")
            o.coppermere_diagnostic = o.coppermere_water_diagnostic = true;
        else if (key == "--coppermere-entry-diagnostic")
            o.coppermere_entry_diagnostic = true;
        else if (key == "--coppermere-fidelity-diagnostic") {
            o.coppermere_diagnostic = true;
            o.coppermere_fidelity_batch = value();
            if (o.coppermere_fidelity_batch != "layout" && o.coppermere_fidelity_batch != "perimeter" &&
                o.coppermere_fidelity_batch != "interiors" && o.coppermere_fidelity_batch != "routes" &&
                o.coppermere_fidelity_batch != "exteriors" && o.coppermere_fidelity_batch != "fine-review" &&
                o.coppermere_fidelity_batch != "fence-light" && o.coppermere_fidelity_batch != "lighting" &&
                o.coppermere_fidelity_batch != "bridges-forge" && o.coppermere_fidelity_batch != "handedness")
                throw std::runtime_error("Coppermere fidelity batch must be layout, perimeter, interiors, routes, exteriors, fine-review, fence-light, lighting, bridges-forge, or handedness");
        }
        else if (key == "--coppermere-no-grass")
            o.coppermere_grass_blades = false;
        else if (key == "--coppermere-match-diagnostic")
            o.coppermere_match_diagnostic = true;
#endif
        else
            throw std::runtime_error("Unknown argument: " + key);
    }
    if (o.frames < 0 || o.frames > 1000000 || o.warmup < 0 || o.warmup > 10000 ||
        (o.population != -1 && (o.population < 40 || o.population > 384)) || !std::isfinite(o.seconds) ||
        o.seconds < 0 || o.seconds > 600)
        throw std::runtime_error("CLI value outside bounds");
    if (o.ai_test_seconds < 0 || o.ai_test_seconds > 7200 || (o.ai_test_seconds &&
        (o.diagnostic || o.frames || o.seconds || (!o.start_session.empty() && o.start_session != ai_test_cell_id))))
        throw std::runtime_error("--ai-test-seconds runs the headless AI Test Cell on its own, up to 7200 seconds");
    if (o.field_lesson) {
        if (o.adaptive_combat.field_policy.empty() || (!o.ai_test_seconds && o.start_session!=ai_test_cell_id))
            throw std::runtime_error("--field-lesson requires --field-policy in the AI Test Cell");
        o.ai_test.lesson_levels.assign(o.ai_test.classes.size(),*o.field_lesson);
        o.ai_test.interactive_setup=!o.ai_test_seconds;
        o.ai_test.shaped=false;
        o.ai_test.supervised_demonstration=false;
    }
    if (!o.adaptive_combat.field_policy.empty()) {
        auto &ai = o.adaptive_combat;
        if (o.training_regimen_episodes || o.training_regimen_diagnostic || o.start_session == training_regimen_id ||
            (ai.mode && *ai.mode != combat_ai::Mode::Frozen) || !ai.checkpoint.empty() ||
            ai.ai_test_model || ai.training_trial || ai.ai_test_fresh || ai.ai_test_single_action || ai.ai_test_aim_objective)
            throw std::runtime_error("--field-policy is a frozen roster and cannot select a checkpoint or trainer");
        ai.mode = combat_ai::Mode::Frozen;
    }
    if (o.adaptive_combat.training_trial && !o.ai_test_seconds)
        throw std::runtime_error("--ai-test-optimizer requires --ai-test-seconds");
    if ((o.adaptive_combat.ai_test_model || o.adaptive_combat.ai_test_fresh) && !o.ai_test_seconds)
        throw std::runtime_error("--ai-test-model and --ai-test-fresh require --ai-test-seconds");
    if (o.adaptive_combat.ai_test_single_action && !o.ai_test_seconds)
        throw std::runtime_error("--ai-test-single-action requires --ai-test-seconds");
    if (o.adaptive_combat.ai_test_aim_objective && (!o.ai_test_seconds || o.adaptive_combat.ai_test_single_action))
        throw std::runtime_error("--ai-test-aim-objective requires headless independent aiming");
    if (!o.profile_camera.empty() && ((o.profile_camera != "first" && o.profile_camera != "third") ||
                                      o.seconds <= 0 || o.diagnostic || o.menu))
        throw std::runtime_error(
            "--profile-camera first|third requires --profile-seconds > 0 without --diagnostic/--menu");
    if (static_cast<int>(o.frontier) + o.polish + o.structures + o.spooky + o.weapons + o.globe + o.runes +
            o.classes + o.movement + o.amenities > 1)
        throw std::runtime_error("Select one scripted render diagnostic");
    if (o.spooky && o.map == -1)
        o.map = 2;
    if (o.globe && o.map == -1)
        o.map = 3;
    if (!o.coppermere_grass_blades && !o.coppermere_diagnostic)
        throw std::runtime_error("--coppermere-no-grass requires --coppermere-diagnostic");
    if (o.hud_only && !o.gulch_diagnostic && !o.coppermere_diagnostic)
        throw std::runtime_error("--hud-only requires a Gulch or Coppermere diagnostic");
    if ((o.capture_audio || o.hidden) &&
        !(!o.pack_match_diagnostic.empty() || o.diagnostic || o.frames || o.seconds || o.title_capture || o.valley_atlas ||
          o.coppermere_diagnostic || o.coppermere_entry_diagnostic || o.coppermere_match_diagnostic || o.gulch_diagnostic || o.gulch_entry_diagnostic || o.tideglass_diagnostic ||
          o.kilnwater_diagnostic || o.cinderlock_diagnostic || o.stormglass_diagnostic || o.saltwake_diagnostic ||
          o.training_regimen_diagnostic || o.training_regimen_episodes))
        throw std::runtime_error("--capture-audio and --hidden require a bounded playtest");
    return o;
}

struct AmenityPreview {
    std::string_view building;
    PostActivity activity;
    const char *capture;
    double side, forward;
};
constexpr std::array amenity_previews{
    AmenityPreview{"core:castle_cellar_upper", PostActivity::Sit, "bench-seated", 2.5, 2.1},
    AmenityPreview{"core:hearth_inn", PostActivity::Eat, "inn-meal", 2.55, .55},
    AmenityPreview{"core:hearth_inn", PostActivity::Sleep, "inn-bed", .25, -2.13},
    AmenityPreview{"core:wayhouse", PostActivity::Drink, "wayhouse-drink", 1.96, -.70},
    AmenityPreview{"core:wayhouse", PostActivity::Read, "wayhouse-ledger", 1.8, 1.9},
    AmenityPreview{"core:river_forge", PostActivity::Smith, "forge-anvil", 2.35, .85},
    AmenityPreview{"core:hearth_inn", PostActivity::TendFire, "inn-hearth", -1.90, -1.40},
    AmenityPreview{"core:road_shrine", PostActivity::Pray, "shrine-prayer", 1.90, -2.20},
    AmenityPreview{"core:castle_cellar", PostActivity::Stock, "cellar-supplies", 2.30, -1.62},
};
constexpr int amenity_preview_frames = 230;
static bool same_point(h3::Vec a, h3::Vec b) {
    return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z;
}
static double percentile(std::vector<double> v, double p) {
    if (v.empty())
        return 0;
    std::sort(v.begin(), v.end());
    return v[static_cast<std::size_t>((v.size() - 1) * p)];
}
static double memory_peak() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS info{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &info, sizeof(info)))
        return info.PeakWorkingSetSize / 1048576.0;
#endif
    return 0;
}
class Application {
  public:
    Options options;
    fs::path assets, user, output;
    SDL_Window *window = nullptr;
    AppRuntime &runtime;
    ConsoleOverlay &console;
    Input input;
    Settings settings;
    UiState ui;
    TeamChatOverlay chat;
    CameraRig camera;
    Catalog catalog;
    std::unique_ptr<Terrain> terrain;
    CombatSession combat_session;
    ArenaSession arena_session;
    std::unique_ptr<World> world;
    std::unique_ptr<PackMatchSession> pack_match;
    std::unique_ptr<Renderer> renderer;
    std::unique_ptr<Audio> audio;
    AudioScene audio_scene;
    nlohmann::json audio_reference = nlohmann::json::array();
    std::optional<CameraRig> siege_audio_view;
    MotionHistory motion;
    std::vector<double> frame_times, tick_times, render_times, motion_capture_times;
    std::vector<double> frame_simulation_times;
    std::vector<double> gpu_times, ui_times, overlay_times, swap_times, audio_times;
    std::uint64_t gpu_sample = 0;
    std::vector<std::string> captures;
    bool restored = false, terrain_rollback = false, settings_roundtrip = false, capture_input = false;
    bool window_icon_installed = false;
    bool return_to_title = false;
    bool pack_result_rendered = false;
    int width = 1440, height = 900;
    std::uint64_t dropped_steps = 0;
    std::uint64_t stalled_window_pumps = 0;
    bool travel_hold_frame = false;
    Handle travel_restart_actor;
    std::chrono::steady_clock::time_point travel_save_wait{};
    Handle diagnostic_tree, diagnostic_player, weapon_opponent, plate_archer, plate_target;
    const BuildingAmenity *amenity_preview = nullptr;
    bool siege_minimum_rejected = false;
    double rune_ground_rise = 0;
    Handle class_ally, class_hostile;
    struct MovementReceipt {
        h3::Vec seat, landing, run_start, run_side;
        double health = 0, run_distance = 0, run_drift = 0;
        bool jumped = false, landed = false, walked = false, left_edge = false, on_floor = false;
    } movement;
    bool antipode_in_view = false, antipode_edge_in_view = false;
    bool picked_tree = false, console_read = false, respawned = false, qqq_requested = false;
    bool tactical_map_opened = false, tactical_map_closed = false;
    bool death_camera_held = false, respawn_view_restored = false, watch_view_restored = false;
    h3::Vec death_position;
    std::array<h3::Vec, 3> atlas_drag_positions;
    double atlas_drag_pitch = 0, atlas_drag_zoom = 0;
    bool atlas_drag_followed = false, atlas_drag_released = false;
    double structure_highest = 0;
    double jump_start_height = 0, jump_height_gain = 0;
    bool jumped_through_input = false, jump_landed = false, hud_jump_uncaptured = false;
    struct StructureHealReceipt {
        Handle patient;
        bool key_queued = false, key_seen = false, key_captured = false, input_admitted = false,
             intent_submitted = false, native_healed = false, healing_link_seen = false,
             window_focused = false, scripted_focus = false;
        double health_before = 0, health_after = 0, mana_before = 0, mana_after = 0;
        std::uint64_t heals_before = 0, heal_tick = 0;
    } structure_heal;
    double clamped_wall_seconds = 0;
    struct MovingCameraProfile {
        Handle actor;
        h3::Vec start_position{};
        Camera last_view{};
        std::vector<std::string> refs;
        std::vector<double> clearance_times;
        double start_time = 0, start_heading = 0, actor_path = 0, camera_path = 0;
        std::uint64_t native_steps = 0, moved_steps = 0, camera_frames = 0, camera_moved_frames = 0,
                      camera_rotated_frames = 0, scripted_frames = 0, suppressed_frames = 0,
                      possession_changes = 0, camera_mode_changed_frames = 0, clearance_calls = 0;
        bool camera_seen = false;
    } moving_profile;
    Application(Options o, AppRuntime &app) : options(std::move(o)), runtime(app), console(app.console) {}
    void configure_combat_ai(std::optional<std::array<int, 2>> learn_teams = {}) {
        if (options.start_map == testing_room_id)
            return;
        if (options.start_map == ai_test_cell_id) {
            if (!world->combat_drill()) {
                start_ai_test_cell(*world, combat_session, assets, user, options.adaptive_combat, options.ai_test,
                                   settings.combat_ai_model);
            } else {
                settings.combat_ai_model = configure_ai_test_cell(*world, combat_session, assets, user,
                                                                   options.adaptive_combat, settings.combat_ai_model);
                if (!combat_session.error().empty())
                    ui.message = combat_session.error();
            }
            return;
        }
        if (options.diagnostic || (!world->arena_match() && !combat_ai::sandbox_map(terrain->recipe().id)))
            return;
        combat_session.configure(*world, assets, user, settings, options.adaptive_combat, max_factions, learn_teams);
        if (!combat_session.error().empty())
            ui.message = combat_session.error();
        else if (ui.message.starts_with("Adaptive combat AI"))
            ui.message.clear();
    }

    void save_settings() {
        runtime.remember_window_settings(settings);
        if (options.start_map.empty() && !options.adaptive_combat.mode) {
            settings.save(user / "settings.json", input);
        } else {
            Settings previous;
            Input ignored;
            previous.load(user / "settings.json", ignored);
            auto shared = settings;
            if (!options.start_map.empty()) {
                shared.map = previous.map;
                shared.curvature = previous.curvature;
                shared.seed = previous.seed;
            }
            if (options.adaptive_combat.mode)
                shared.combat_ai_mode = previous.combat_ai_mode;
            if(options.showcase!=FieldShowcase::None)restore_field_teams(shared,previous);
            shared.save(user / "settings.json", input);
        }
    }
    void rebuild(int map, bool restart = false, std::optional<SpawnPauses> override_pauses = {}) {
        map = std::clamp(map, 0, static_cast<int>(catalog.maps.size()) - 1);
        const auto &map_recipe = catalog.maps[map];
        const bool testing = map_recipe.id == testing_room_id;
        const bool ai_test = map_recipe.id == ai_test_cell_id;
        std::unique_ptr<Terrain> candidate;
        if (!restart) {
            if (ai_test && !options.ai_test_seed_explicit)
                options.ai_test.seed = std::random_device{}();
            auto recipe = map_recipe;
            const auto geometry = ai_test ? MapGeometry{recipe.geometry, recipe.curvature_radius, recipe.closed_ground} :
                (testing ? WorldCurvature{} : settings.curvature).for_map(recipe);
            recipe.geometry = geometry.geometry;
            recipe.closed_ground = geometry.closed_ground;
            recipe.curvature_radius = geometry.radius;
            const auto seed = ai_test ? options.ai_test.seed : static_cast<std::uint32_t>(settings.seed);
            candidate = std::make_unique<Terrain>(std::move(recipe), seed, geometry.radius);
        }
        const auto &ground = candidate ? *candidate : *terrain;
        const bool populate = !testing && !ai_test && !options.weapons && !options.runes && !options.classes &&
                              !options.movement && !options.amenities;
        if (testing && !renderer)
            author_testing_room(catalog, ground);
        auto props = testing ? testing_room_props(ground) :
                     ai_test ? combat_drill_props(ground, options.ai_test) : std::vector<PropPlacement>{};
        const auto match_props = pack_match_props(catalog, ground, options.rules_id);
        if (match_props) props = *match_props;
        std::optional<unsigned> per_team_limit;
        if (!testing && !ai_test && !options.diagnostic && (options.population < 0 || override_pauses))
            per_team_limit = settings.population_per_team.value_or(
                static_cast<unsigned>(settings.population) / static_cast<unsigned>(catalog.factions.size()));
        auto spawn_pauses = override_pauses.value_or(
            world && ground.recipe().id == terrain->recipe().id ? world->spawn_pauses() : SpawnPauses{});
        if(field_match(options.showcase) && !world && !override_pauses) {
            spawn_pauses.fill(true);
            spawn_pauses[0]=spawn_pauses[1]=false;
        }
        std::optional<std::uint32_t> spawn_seed;
        if (options.arena && options.arena->rules.randomize_team_spawns)
            spawn_seed = std::random_device{}();
        auto battle = std::make_unique<World>(catalog, ground, populate, ai_test ? 64 : settings.population,
            testing || ai_test || match_props ? std::optional{std::span<const PropPlacement>{props}} : std::nullopt, !testing && !ai_test,
            testing || ai_test || options.diagnostic ? SpawnRosters{} : settings.spawn_rosters(catalog.factions),
            per_team_limit, options.arena ? std::optional{options.arena->rules} : std::nullopt,
            spawn_pauses, spawn_seed);
        if (options.arena)
            battle->set_combat_battlefield(options.arena->id);
        if (override_pauses)
            for (unsigned team = 0; team < battle->faction_count(); ++team)
                if (!spawn_pauses[team] && battle->factions()[team].alive != 12)
                    throw std::runtime_error("The Arena could not deploy 12 fighters on both teams.");
        battle->enable_native_timing(options.native_cpu_profile);
        battle->reinforce_rate = settings.reinforce_rate;
        battle->combat = options.arena.has_value() || settings.combat;
        if (testing)
            populate_testing_room(*battle);
        if (options.fill_population && !ai_test && !options.arena && !override_pauses) {
            std::vector<std::string> units;
            for (auto &[id, u] : catalog.units)
                if (u.spawn && u.reinforce && u.weight > 0)
                    units.push_back(id);
            if (units.empty())
                throw std::runtime_error("No population fixture definitions");
            const auto count = static_cast<int>(battle->faction_count());
            for (int faction = 0; faction < count; ++faction) {
                std::vector<std::string> allowed;
                for (const auto &id : units)
                    if (battle->spawn_class_allowed(faction, id))
                        allowed.push_back(id);
                if (allowed.empty())
                    continue;
                const auto quota = battle->reinforcement_quota(faction);
                for (unsigned i = battle->factions()[faction].alive; i < quota; ++i)
                    if (!battle->spawn_reinforcement(allowed[i % allowed.size()], faction))
                        throw std::runtime_error("Population fixture could not fill requested budget");
            }
            battle->replan();
        }
        if (world && !restart && !testing && !ai_test && !options.arena)
            for (int a = 0; a < static_cast<int>(world->faction_count()); ++a)
                for (int b = 0; b < static_cast<int>(world->faction_count()); ++b)
                    if (a != b)
                        battle->set_relation(a, b, world->relation(a, b));
        std::unique_ptr<PackMatchSession> next_match;
        if (!options.rules_id.empty()) {
            const auto *rules = match_definition(catalog, options.rules_id);
            if (!rules) throw std::runtime_error("Missing match rules: " + options.rules_id);
            next_match = std::make_unique<PackMatchSession>(*battle, *rules);
        }
        AudioScene next_audio_scene;
        next_audio_scene.reset(*battle);
        if (renderer && candidate)
            renderer->set_terrain(*candidate, props);
        arena_session.cancel_alternation("Arena alternation ended when the match restarted.");
        combat_session.finish();
        motion.clear();
        chat.close();
        pack_match.reset();
        world = std::move(battle);
        pack_match = std::move(next_match);
        if (candidate)
            terrain = std::move(candidate);
        runtime.team_chat.attach(*world, user);
        audio_scene = std::move(next_audio_scene);
        if (audio)
            audio->clear_world();
        if (options.capture_audio) {
            nlohmann::json flames = nlohmann::json::array();
            for (const auto &object : world->objects())
                for (const auto &light : catalog.visuals.at(object.base).lights)
                    if (light.emitter == VisualRecipe::Light::Emitter::Torch)
                        flames.push_back(audio_point(light_position(object, terrain->space(), light)));
            const auto &space = terrain->space();
            audio_reference.push_back({{"kind", "map"}, {"epoch", world->epoch()},
                                       {"geometry", space.flat() ? "flat" : space.spherical() ? "spherical" : "hyperbolic"},
                                       {"curvature", space.flat() ? nlohmann::json(nullptr) : nlohmann::json(space.radius())},
                                       {"flames", std::move(flames)}});
        }
        settings.map = map;
        if (restart) {
            const bool practice = testing || ai_test;
            ui = UiState{.menu = !practice, .started = practice, .front_menu_available = options.from_title};
            camera = CameraRig{};
        }
        ui.selected = {};
        ui.player_target = {};
        ui.spawn_site = {};
        ui.fallen = false;
        ui.nav_length = -1;
        ui.deployment_label = testing ? "Practice entrance" :
                              terrain->recipe().generate_scenery ? nullptr : "Deployment area";
        camera.map_radius = terrain->playable_radius();
        const auto center = terrain->surface(h3::origin());
        if (terrain->space().spherical() || !terrain->recipe().arena_controls.empty())
            camera.overview(center, terrain->space());
        else
            camera.focus(center, ai_test ? 86. : 52.);
        camera.yaw = .35;
        if (ai_test)
            camera.pitch = .88;
        ui.message = field_match(options.showcase) ? catalog.factions[0].name+" (Field) vs "+catalog.factions[1].name+" (scripted)"
                   : testing ? "Testing Room. Damage targets ahead, heal target on the right, jump course on the left."
                   : ai_test || options.arena ? "" :
                     catalog.maps[map].name + " loaded. Select a unit to inspect or possess.";
        configure_combat_ai();
        if (ai_test && !options.adaptive_combat.field_policy.empty() && world->combat_drill() &&
            !world->combat_drill()->lanes().empty())
            frame_field_lane(camera, *world, world->combat_drill()->lanes().front().trainee);
        else if (field_match(options.showcase))
            frame_field_match(camera, *world);
        input.clear();
    }
    void restart_arena(ArenaRestart preset, bool fast_forward) {
        if (!combat_session.save_now()) {
            arena_session.acknowledge(std::move(preset.id), false, combat_session.error());
            arena_session.publish(*world, settings, combat_session, fast_forward ? "fast_forward" : "running");
            return;
        }
        const auto previous = settings;
        const auto previous_rules = options.arena->rules;
        SpawnPauses pauses;
        pauses.fill(true);
        for (const int team : preset.teams) {
            pauses[team] = false;
            auto &entry = settings.teams[catalog.factions[team].id];
            entry.mode = combat_ai::Mode::Learn;
            if (entry.classes && std::ranges::none_of(*entry.classes, [&](const std::string &base) {
                    const auto unit = catalog.units.find(base);
                    return unit != catalog.units.end() && unit->second.spawn && unit->second.reinforce;
                }))
                entry.classes.reset();
        }
        options.arena->rules.fighters_per_team = 12;
        try {
            rebuild(settings.map, true, pauses);
        } catch (const std::exception &error) {
            settings = previous;
            options.arena->rules = previous_rules;
            arena_session.acknowledge(std::move(preset.id), false, error.what());
            arena_session.publish(*world, settings, combat_session, fast_forward ? "fast_forward" : "running");
            return;
        }
        ui.started = true;
        ui.menu = false;
        runtime.reset_scene_input();
        save_settings();
        arena_session.acknowledge(std::move(preset.id), true, "Started a 12-vs-12 Learn match.");
        arena_session.publish(*world, settings, combat_session, fast_forward ? "fast_forward" : "running");
    }
    void verify_terrain_rollback() {
        struct RejectedTerrain {};
        static bool reject_sample = false;
        MapRecipe fixture;
        fixture.radius = 30;
        fixture.layout = TerrainLayout{
            .height = [](double, double) {
                if (reject_sample)
                    throw RejectedTerrain{};
                return 3.;
            },
            .trail = [](double, double) { return 0.; }};
        const auto atlas = renderer->atlas_texture();
        bool rejected = false;
        {
            const Terrain candidate(fixture, 1, 48, 23);
            reject_sample = true;
            try {
                renderer->set_terrain(candidate);
            } catch (const RejectedTerrain &) {
                rejected = true;
            }
            reject_sample = false;
        }
        if (!rejected || renderer->atlas_texture() != atlas)
            throw std::runtime_error("Terrain replacement rollback did not retain the previous atlas");
        const auto view = camera.view(terrain->space(), static_cast<double>(width) / height);
        renderer->draw(*world, view, width, height, settings.graphics.scene);
        terrain_rollback = true;
    }
    void initialize() {
        const char *base_path = SDL_GetBasePath();
        if (!base_path)
            throw std::runtime_error(SDL_GetError());
        const fs::path base(reinterpret_cast<const char8_t *>(base_path));
        assets = options.assets.empty() ? base / "assets" : fs::absolute(options.assets);
        user = options.user.empty() ? base / "user" : fs::absolute(options.user);
        output = options.output.empty() ? base / "diagnostics" : fs::absolute(options.output);
        runtime.combat_models.use_profile(assets, user);
        settings.load(user / "settings.json", input);
        if (input.binding(Action::Activate) == SDL_SCANCODE_UNKNOWN)
            for (const auto key : {SDL_SCANCODE_B, SDL_SCANCODE_J, SDL_SCANCODE_L})
                if (!input.uses_key(key)) {
                    input.set_binding(Action::Activate, key);
                    break;
                }
        if (options.adaptive_combat.mode)
            settings.combat_ai_mode = *options.adaptive_combat.mode;
        if (options.width)
            settings.width = std::clamp(options.width, 960, 3840);
        if (options.height)
            settings.height = std::clamp(options.height, 640, 2160);
        if (options.mute)
            settings.mute = true;
        if (options.population >= 0)
            settings.population = options.population;
        const bool testing = options.start_map == testing_room_id;
        const bool ai_test = options.start_map == ai_test_cell_id;
        const auto bundled_pack = testing || ai_test ? assets / "testingroom" : options.bundled_pack;
        catalog = load_catalog(assets, user, bundled_pack, options.scenario,
                               testing || ai_test ? std::string{} : options.start_map);
        if(field_match(options.showcase))field_teams(settings,catalog);
        if (options.arena && options.population > 0)
            options.arena->rules.fighters_per_team = std::clamp(
                options.population / static_cast<int>(catalog.factions.size()), 1,
                std::min(ArenaRules::max_team_size, static_cast<int>(limits::actors / catalog.factions.size())));
        if (testing)
            catalog.maps = {testing_room_recipe(catalog.factions.size())};
        if (ai_test) {
            author_combat_drill(catalog);
            catalog.maps = {combat_drill_recipe(catalog.factions.size(), options.ai_test)};
        }
        if (!options.start_map.empty()) {
            settings.map = 0;
            settings.curvature.mode = CurvatureMode::MapDefault;
        } else if (!options.sandbox_map.empty()) {
            const auto chosen = std::ranges::find(catalog.maps, options.sandbox_map, &MapRecipe::id);
            if (chosen == catalog.maps.end())
                throw std::runtime_error("Sandbox map is unavailable: " + options.sandbox_map);
            settings.map = static_cast<int>(chosen - catalog.maps.begin());
        } else if (options.map >= 0)
            settings.map = options.map;
        settings.map = std::clamp(settings.map, 0, static_cast<int>(catalog.maps.size()) - 1);
        if (!runtime.window())
            runtime.initialize({.width = settings.width, .height = settings.height, .hidden = options.hidden,
                                .silent_audio = options.hidden}, assets);
        window = runtime.window();
        runtime.feedback.configure(assets, user);
        window_icon_installed = runtime.icon_installed();
        drawable_size(window, &width, &height);
        runtime.set_presentation(settings.graphics, options.diagnostic || options.seconds > 0, options.no_vsync);
        rebuild(settings.map);
        auto props = testing ? testing_room_props(*terrain) : std::vector<PropPlacement>{};
        if (const auto match_props = pack_match_props(catalog, *terrain, options.rules_id)) props = *match_props;
        renderer = std::make_unique<Renderer>(catalog, *terrain, options.cpu_terrain_rebase, props);
        audio = std::make_unique<Audio>(catalog, assets, runtime.battle_audio_bank());
        audio->capture(options.capture_audio);
        ui.front_menu_available = options.from_title;
        ui.menu = options.menu || options.diagnostic || (!testing && !ai_test && !(options.frames || options.seconds));
        ui.started = !ui.menu;
        for (int i = 0; i < options.warmup; ++i)
            world->step();
        world->clear_sounds();
        if (!options.profile_camera.empty())
            start_camera_profile();
        if (!settings.error.empty())
            ui.message = "Settings were rejected: " + settings.error;
        frame_times.reserve(30000);
        render_times.reserve(30000);
        motion_capture_times.reserve(3000);
        tick_times.reserve(3000);
        if (options.diagnostic) {
            fs::create_directories(output);
            write_audio_demo(catalog, output / "synthesized-battlefield.wav");
            SDL_Event key{};
            key.type = SDL_EVENT_KEY_DOWN;
            key.key.scancode = SDL_SCANCODE_W;
            input.event(key, true);
            capture_input = !input.down(Action::Forward);
        }
    }
    void start_camera_profile() {
        const auto actor = world->start_player("core:swordsman", 0);
        if (!actor || !world->set_god(actor, true))
            throw std::runtime_error("Moving camera profile could not start a native character");
        const auto *body = world->inspect(actor);
        moving_profile.actor = actor;
        moving_profile.refs.push_back(std::to_string(actor.ref));
        moving_profile.start_position = body->position;
        moving_profile.start_time = world->time();
        moving_profile.start_heading = body->yaw;
        moving_profile.clearance_times.reserve(30000);
        ui.selected = actor;
        ui.player_target = {};
        ui.menu = false;
        ui.started = true;
        ui.message = "Scripted moving camera profile; generated native intents, no physical-device claim.";
        camera.focus(body->position, 9);
        camera.yaw = body->yaw + std::numbers::pi;
        camera.pitch = .33;
        if (options.profile_camera == "first")
            camera.toggle_first_person();
        input.clear();
        ImGui::SetWindowFocus(nullptr);
    }
    void observe_profile_step(Handle previous_actor, h3::Vec previous_position) {
        if (options.profile_camera.empty())
            return;
        ++moving_profile.native_steps;
        const auto actor = world->possessed();
        if (actor != moving_profile.actor) {
            moving_profile.actor = actor;
            ++moving_profile.possession_changes;
            if (actor) {
                if (moving_profile.refs.size() < limits::actors)
                    moving_profile.refs.push_back(std::to_string(actor.ref));
                world->set_god(actor, true);
            }
        }
        if (actor && actor == previous_actor)
            if (const auto *body = world->inspect(actor);
                body && !same_point(previous_position, body->position)) {
                moving_profile.actor_path += terrain->space().dist(previous_position, body->position);
                ++moving_profile.moved_steps;
            }
    }
    void observe_profile_camera(const Camera &view) {
        if (options.profile_camera.empty())
            return;
        ++moving_profile.camera_frames;
        moving_profile.camera_mode_changed_frames +=
            camera.first_person != (options.profile_camera == "first");
        if (moving_profile.camera_seen) {
            if (!same_point(moving_profile.last_view.position, view.position)) {
                moving_profile.camera_path +=
                    terrain->space().dist(moving_profile.last_view.position, view.position);
                ++moving_profile.camera_moved_frames;
            }
            moving_profile.camera_rotated_frames +=
                !same_point(moving_profile.last_view.forward, view.forward) ||
                !same_point(moving_profile.last_view.right, view.right);
        }
        moving_profile.last_view = view;
        moving_profile.camera_seen = true;
    }
    Handle pick(float x, float y, const Camera &view) {
        const auto size = ImGui::GetIO().DisplaySize;
        return pick_object(*world, view, x, y, size.x, size.y,
                           camera.first_person || camera.collision_distance < 3 ? world->possessed() : Handle{});
    }
    std::optional<Camera> obstructed_view(double aspect) const {
        if (camera.collision_distance >= CameraRig::minimum_orbit_clearance)
            return {};
        const auto *actor = world->inspect(world->possessed());
        if (!actor)
            return {};
        const auto &unit = catalog.units.at(actor->base);
        const auto style = weapon_style(unit, catalog.attacks.at(unit.attack));
        return camera.obstructed_character_view(terrain->space(), aspect, style == WeaponStyle::Siege);
    }
    void select_swordsman() {
        for (auto handle : world->actors())
            if (world->inspect(handle)->base == "core:swordsman") {
                ui.selected = handle;
                return;
            }
        throw std::runtime_error("Swordsman missing from the diagnostic population");
    }
    void travel_diagnostic(int frame) {
        const auto push_key = [&](SDL_Scancode code, SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.windowID = SDL_GetWindowID(window);
            event.key.scancode = code;
            event.key.key = key;
            event.key.mod = modifiers;
            SDL_PushEvent(&event);
        };
        const auto type = [&](const char *value) {
            SDL_Event event{};
            event.type = SDL_EVENT_TEXT_INPUT;
            event.text.windowID = SDL_GetWindowID(window);
            event.text.text = value;
            SDL_PushEvent(&event);
        };
        if (frame == 20 || frame == 46) {
            // Keep drawing until the real async writer closes the form. Large
            // PNGs can take more wall time than a fixed number of frames.
            const auto now = std::chrono::steady_clock::now();
            if (runtime.feedback.open()) {
                if (travel_save_wait == std::chrono::steady_clock::time_point{})
                    travel_save_wait = now;
                if (now - travel_save_wait > std::chrono::seconds(10))
                    throw std::runtime_error("The feedback diagnostic report did not finish saving.");
                travel_hold_frame = true;
            } else
                travel_save_wait = {};
        }
        if (frame == 1) {
            if (terrain->recipe().id != testing_room_id || !world->possessed())
                throw std::runtime_error("Testing Room did not admit its native player.");
            const auto before = window_pumps();
            if (has_window_thread()) {
                int w, h;
                window_size(window, &w, &h);
                on_window_thread([&] {
                    SDL_SetWindowSize(window, w + 12, h + 8);
                    SDL_SetWindowSize(window, w, h);
                });
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                stalled_window_pumps = window_pumps() - before;
            }
            Handle regenerating, immune, heal;
            for (const auto handle : world->actors()) {
                const auto &base = world->inspect(handle)->base;
                if (base == "core:practice_target") regenerating = handle;
                if (base == "core:immune_target") immune = handle;
                if (base == "core:heal_target") heal = handle;
            }
            if (!regenerating || !immune || !heal ||
                !world->damage_actor(regenerating, 2000, 0) || world->inspect(regenerating)->values.health() != 1 ||
                !world->damage_actor(immune, 2000, 0) || world->inspect(immune)->values.health() != 1000 ||
                world->inspect(heal)->values.health() != 1 || !world->restore_value(heal, Value::HealthCurrent, 65))
                throw std::runtime_error("Testing Room targets failed their health policy.");
            for (const auto &[handle, visual] : {std::pair{regenerating, "core:practice_pell"},
                                                 std::pair{immune, "core:iron_pell"},
                                                 std::pair{heal, "core:mending_pell"}}) {
                const auto &unit = catalog.units.at(world->inspect(handle)->base);
                if (unit.appearance != visual || unit.rigged || unit.attack != "core:unarmed" ||
                    catalog.visuals.at(visual).parts.empty())
                    throw std::runtime_error("Testing Room actor did not load its practice dummy model.");
            }
            for (unsigned tick = 0; tick < 250; ++tick)
                world->step();
            if (world->inspect(regenerating)->values.health() < 600 || world->inspect(heal)->values.health() != 1)
                throw std::runtime_error("Testing Room targets failed automatic health recovery or drain.");
            const auto player = world->possessed();
            const auto healer = world->start_player("core:cleric", 0);
            const auto &space = terrain->space();
            const auto *patient = world->inspect(heal);
            if (!healer || !world->teleport(healer, terrain->surface(space.offset(patient->position, 0, 0, 3., patient->yaw))))
                throw std::runtime_error("Testing Room could not deploy a healer.");
            for (unsigned tick = 0; tick < 16; ++tick)
                world->step();
            if (!world->use_primary(healer, heal) || world->healing_links().empty() || patient->values.health() <= 1)
                throw std::runtime_error("Cleric's native heal did not reach the Testing Room dummy.");
            for (unsigned tick = 0; tick < 250; ++tick)
                world->step();
            if (patient->values.health() != 1 || !world->possess(player) || !world->withdraw_actor(healer))
                throw std::runtime_error("Testing Room could not reset after the healing check.");

            const auto tower = std::find_if(world->objects().begin(), world->objects().end(),
                                             [](const auto &o) { return o.base == "core:testing_drop"; });
            if (tower == world->objects().end() || tower->walk_surfaces.size() < 6)
                throw std::runtime_error("Testing Room is missing walkable drop platforms.");
            const auto local = [&](double x, double y, double z) {
                return space.offset(tower->position, x, y, z, tower->yaw);
            };
            const auto entry = world->inspect(player)->position;
            const double health = world->inspect(player)->values.health();
            for (std::size_t i = 0; i < 3; ++i) {
                const auto &ramp = tower->walk_surfaces[i];
                const auto approach = terrain->surface(local(ramp.center[0], 0, ramp.center[2] + ramp.half[2] + .8));
                const auto deck = local(ramp.center[0], 4. * (i + 1), -.75);
                if (!world->teleport(player, approach))
                    throw std::runtime_error("Could not stage the Testing Room stair approach.");
                for (unsigned tick = 0; tick < 450; ++tick) {
                    const auto *a = world->inspect(player);
                    if (!a || (!a->airborne && space.dist(a->position, deck) < .35))
                        break;
                    const auto heading = space.frame(a->position);
                    const auto toward = space.log(a->position, deck);
                    const double x = space.dot(toward, heading.east), z = space.dot(toward, heading.north);
                    const double length = std::max(.001, std::hypot(x, z));
                    world->player_intent({.east = x / length, .north = z / length,
                                          .facing_yaw = std::atan2(x, z), .facing = true});
                    world->step();
                }
                const auto *a = world->inspect(player);
                world->player_intent({});
                if (!a || a->airborne || space.dist(a->position, deck) >= .35) {
                    if (a) {
                        const auto axes = space.frame(tower->position, tower->yaw);
                        const auto delta = space.log(tower->position, a->position);
                        std::cerr << "Drop stair stopped at " << space.dot(delta, axes.east) << ','
                                  << space.dot(delta, axes.up) << ',' << space.dot(delta, axes.north)
                                  << " airborne=" << a->airborne << " contact=" << a->contact_support << '\n';
                    }
                    throw std::runtime_error("Player could not climb to Testing Room drop platform " + std::to_string(i + 1));
                }
                const auto outside = local(ramp.center[0], 0, -3.7);
                const auto drop = space.lift(space.ground(outside), space.height(a->position));
                if (!world->relocate_actor(player, drop))
                    throw std::runtime_error("Could not stage a fall from the Testing Room deck.");
                for (unsigned tick = 0; tick < 90; ++tick)
                    world->step();
                a = world->inspect(player);
                const double fall = space.height(drop) - space.height(terrain->surface(drop));
                const double damage = limits::fall_damage_scale * std::max(0.,
                    2 * limits::body_gravity * (fall - limits::safe_fall_height));
                if (!a || a->airborne || std::abs(a->values.health() - (health - damage)) > .03 ||
                    !world->set_actor_value(player, Value::HealthCurrent, health))
                    throw std::runtime_error("Testing Room deck fall did not produce the expected damage.");
            }
            if (!world->teleport(player, entry))
                throw std::runtime_error("Could not return to the Testing Room entrance.");
        }
        if (frame == 4 || frame == 24 || frame == 55)
            push_key(SDL_SCANCODE_F10, SDLK_F10);
        if (frame == 9)
            push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, SDL_KMOD_CTRL);
        if (frame == 12) {
            type("Testing Room feedback smoke · teh");
            push_key(SDL_SCANCODE_F10, SDLK_F10, SDL_KMOD_SHIFT);
        }
        if (frame == 15) {
            push_key(SDL_SCANCODE_RETURN, SDLK_RETURN);
            push_key(SDL_SCANCODE_Z, SDLK_Z, SDL_KMOD_CTRL);
            push_key(SDL_SCANCODE_Y, SDLK_Y, SDL_KMOD_CTRL);
            type(" first capture.");
        }
        if (frame == 17)
            push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, SDL_KMOD_CTRL);
        if (frame == 27) {
            push_key(SDL_SCANCODE_TAB, SDLK_TAB);
            push_key(SDL_SCANCODE_SPACE, SDLK_SPACE);
            push_key(SDL_SCANCODE_TAB, SDLK_TAB);
            push_key(SDL_SCANCODE_TAB, SDLK_TAB);
        }
        if (frame == 29) {
            type("A suggestion with attachment defaults.");
            push_key(SDL_SCANCODE_RETURN, SDLK_RETURN, SDL_KMOD_CTRL);
        }
        if (frame == 57) {
            int w, h;
            window_size(window, &w, &h);
            if (w == 1280 && h == 800) {
                for (const auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP}) {
                    SDL_Event event{};
                    event.type = type;
                    event.button.windowID = SDL_GetWindowID(window);
                    event.button.button = SDL_BUTTON_LEFT;
                    event.button.x = 973;
                    event.button.y = 689;
                    SDL_PushEvent(&event);
                }
            } else
                push_key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        }
        if (frame == 59 && runtime.feedback.open())
            throw std::runtime_error("Feedback form did not close from its Cancel button or Escape.");
        if (frame >= 4 && frame <= 60)
            SDL_Delay(15);
        if (frame == 69) {
            travel_restart_actor = world->possessed();
            const auto key = input.console_key();
            push_key(key, SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false));
            type("`");
        }
        if (frame == 71)
            type("restart");
        if (frame == 72)
            push_key(SDL_SCANCODE_RETURN, SDLK_RETURN);
        if (frame == 73) {
            const auto *player = world->inspect(world->possessed());
            if (!travel_restart_actor || world->epoch() == travel_restart_actor.epoch || world->inspect(travel_restart_actor) ||
                world->stats().ticks != 0 || world->population() != 5 || !player || player->base != "core:swordsman" ||
                ui.menu || console.open || console.buffer.history.empty() || console.buffer.history.back() != "restart")
                throw std::runtime_error("Console restart did not restore the opening Testing Room setup.");
        }
    }
    void stage(int frame) {
        if (!options.diagnostic)
            return;
        if (options.amenities) {
            amenity_stage(frame);
            return;
        }
        if (options.globe) {
            globe_stage(frame);
            return;
        }
        if (options.frontier) {
            frontier_stage(frame);
            return;
        }
        if (options.spooky) {
            spooky_stage(frame);
            return;
        }
        if (options.weapons) {
            weapons_stage(frame);
            return;
        }
        if (options.runes) {
            rune_stage(frame);
            return;
        }
        if (options.classes) {
            class_stage(frame);
            return;
        }
        if (options.movement) {
            movement_stage(frame);
            return;
        }
        if (options.structures) {
            structure_stage(frame);
            return;
        }
        if (options.polish) {
            polish_stage(frame);
            return;
        }
        if (frame == 10) {
            ui.menu = false;
            ui.started = true;
        }
        if (frame == 40) {
            select_swordsman();
            camera.focus(world->inspect(ui.selected)->position, 25);
        }
        if (frame == 70) {
            toggle_possession(ui, *world, camera);
            if (!world->possessed())
                throw std::runtime_error("Diagnostic possession failed");
        }
        if (frame == 130) {
            world->release();
            camera.toggle_free(terrain->space(), static_cast<double>(width) / height);
            camera.move(terrain->space(), 2, 3, 1);
            camera.look(.2, -.05);
        }
        if (frame == 170) {
            verify_terrain_rollback();
            rebuild(1);
        }
        if (frame == 210)
            ui.diplomacy = true;
        if (frame == 217)
            world->set_relation(0, 1, 0);
        if (frame == 230)
            ui.diplomacy = false;
        if (frame == 242) {
            select_swordsman();
            ui.inspector = true;
            ui.council = false;
        }
        if (frame == 270)
            SDL_SetWindowSize(window, 960, 640);
        if (frame == 277) {
            ui.inspector = false;
            ui.menu = true;
        }
        if (frame == 284)
            ui.menu = false;
        if (frame == 290) {
            SDL_SetWindowSize(window, 1440, 900);
            ui.inspector = false;
        }
        if (frame == 300) {
            const auto before = renderer->stats();
            renderer.reset();
            runtime.recreate_graphics();
            renderer = std::make_unique<Renderer>(catalog, *terrain, options.cpu_terrain_rebase);
            restored = before.models == renderer->stats().models &&
                       before.buffers == renderer->stats().buffers &&
                       before.textures == renderer->stats().textures;
        }
        if (frame == 330) {
            console.open = true;
            console.focus = true;
            console.buffer.submit(*world, "help");
            console.buffer.submit(*world, "stats");
        }
        if (frame == 340) {
            console.open = false;
            save_settings();
            Settings readback;
            Input bindings;
            readback.load(user / "settings.json", bindings);
            settings_roundtrip = readback.error.empty() && readback.speed == settings.speed &&
                                 readback.map == settings.map && readback.curvature == settings.curvature &&
                                 readback.graphics == settings.graphics && readback.show_fps == settings.show_fps &&
                                 bindings.binding(Action::Possess) == input.binding(Action::Possess);
        }
    }
    static CameraRig audio_eye(const h3::Space &space, h3::Vec eye, h3::Vec source, double turn = 0) {
        const auto direction = space.log(eye, source);
        const auto axes = space.frame(eye);
        CameraRig rig;
        rig.focus(eye);
        rig.toggle_first_person();
        rig.yaw = std::atan2(-space.dot(direction, axes.east), -space.dot(direction, axes.north)) + turn;
        rig.pitch = std::asin(std::clamp(space.dot(direction, axes.up) / space.norm(direction), -.9, .9));
        return rig;
    }
    void amenity_stage(int frame) {
        const auto &preview = amenity_previews.at(frame / amenity_preview_frames);
        const int local_frame = frame % amenity_preview_frames;
        if (frame == 0) {
            world->ai = world->combat = false;
            world->reinforce_rate = 0;
            diagnostic_player = world->spawn("core:swordsman", 0);
            ui.menu = false;
            ui.started = true;
            if (!diagnostic_player || !world->possess(diagnostic_player))
                throw std::runtime_error("Could not possess the amenity preview actor");
        }
        if (local_frame == 0) {
            const auto &stations = world->amenities();
            const auto found = std::ranges::find_if(stations, [&](const auto &station) {
                return station.building->base == preview.building && station.pose.activity == preview.activity;
            });
            if (found == stations.end())
                throw std::runtime_error("Could not find station for " + std::string(preview.capture));
            if (!world->teleport(diagnostic_player, found->approach))
                throw std::runtime_error("Player does not fit the approach for " + std::string(preview.capture));
            if (world->nearby_amenity(diagnostic_player) != &*found)
                throw std::runtime_error("No nearby interaction for " + std::string(preview.capture));
            amenity_preview = &*found;
            camera.focus(found->approach, 5);
        }
        if (preview.activity == PostActivity::Read && local_frame == 40) {
            camera.toggle_first_person();
            camera.yaw = amenity_preview->pose.yaw + std::numbers::pi;
            camera.pitch = -.78;
        }
        if (preview.activity == PostActivity::Read && local_frame == 43)
            camera.toggle_first_person();
        if (local_frame == 2 || frame == 29) {
            const auto key = input.binding(Action::Activate);
            for (const bool down : {true, false}) {
                SDL_Event e{};
                e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                e.key.down = down;
                e.key.scancode = key;
                e.key.key = SDL_GetKeyFromScancode(key, SDL_KMOD_NONE, false);
                e.key.windowID = SDL_GetWindowID(window);
                if (!SDL_PushEvent(&e))
                    throw std::runtime_error("Could not queue the station interaction");
            }
        }
    }
    Camera diagnostic_view(int frame, Camera view) {
        const auto &h = terrain->space();
        if (options.amenities && amenity_preview && !camera.first_person) {
            const auto &preview = amenity_previews.at(frame / amenity_preview_frames);
            const auto p = amenity_preview->approach;
            const auto yaw = amenity_preview->pose.yaw;
            const auto aim = preview.activity == PostActivity::Sleep
                ? h.offset(amenity_preview->pose.position, 0, .14, -.12, yaw)
                : h.offset(p, 0, .87, -.43, yaw);
            const auto eye = h.offset(p, preview.side, 1.72, preview.forward, yaw);
            auto close = audio_eye(h, eye, aim).view(h, view.aspect);
            close.fov = .83;
            return close;
        }
        if (options.classes && frame >= 446)
            if (const auto *actor = world->inspect(diagnostic_player)) {
                auto focus = actor->position;
                if (frame >= 455 && frame < 464)
                    if (const auto *ally = world->inspect(class_ally))
                        focus = h.interpolate(actor->position, ally->position, .5);
                CameraRig rig;
                rig.focus(h.offset(focus, 0, .60, 0), frame >= 464 && frame < 473 ? 6.4 : 9.2);
                rig.yaw = .72;
                rig.pitch = frame >= 464 && frame < 473 ? .48 : .82;
                return rig.view(h, view.aspect);
            }
        if (options.runes && frame == 4)
            if (const auto &preview = world->rune_aim(); preview && preview->footing) {
                CameraRig rig;
                rig.focus(preview->footing->position, 12.);
                rig.yaw = camera.yaw;
                rig.pitch = .90;
                return rig.view(h, view.aspect);
            }
        if (options.travel_diagnostic && (frame == 66 || frame == 67)) {
            const auto base = frame == 66 ? "core:immune_target" : "core:heal_target";
            for (const auto handle : world->actors())
                if (const auto *a = world->inspect(handle); a && a->base == base) {
                    const auto eye = h.offset(a->position, frame == 66 ? 0. : .85, 1.46,
                                              frame == 66 ? 9.5 : 3.9, a->yaw);
                    const auto aim = h.offset(a->position, 0, .98, 0);
                    auto close = audio_eye(h, eye, aim).view(h, view.aspect);
                    close.fov = frame == 66 ? .95 : .71;
                    return close;
                }
        }
        if (options.weapons && frame == 102)
            if (const auto *actor = world->inspect(diagnostic_player)) {
                CameraRig rig;
                rig.focus(h.offset(actor->position, 0, 1.12, 0), 3.5);
                rig.yaw = actor->yaw + 1.06;
                rig.pitch = .22;
                return rig.view(h, view.aspect);
            }
        if (!(options.capture_audio && options.weapons && frame >= 168 && frame < 209))
            return view;
        if (!siege_audio_view)
            for (const auto &shot : world->projectiles())
                if (shot.siege) {
                    constexpr double t = .26;
                    const auto base = h.exp(shot.from_base, shot.flight * t);
                    const auto point = h.lift(base, std::lerp(shot.from_height, shot.to_height, t) +
                                                   4 * shot.arc * t * (1 - t));
                    auto eye = h.offset(point, -2.8, .15, 0);
                    eye = h.lift(h.ground(eye), std::max(h.height(eye), terrain->height(eye) + 1.35));
                    siege_audio_view = audio_eye(h, eye, point);
                    break;
                }
        return siege_audio_view ? siege_audio_view->view(h, view.aspect) : view;
    }
    void class_stage(int frame) {
        const auto &h = terrain->space();
        const auto spawn = [&](const char *role, int faction, double x, double z) {
            const auto position = terrain->surface(h.from_fermi(x, z));
            const auto handle = world->spawn(role, faction, position);
            if (!handle || !world->teleport(handle, position))
                throw std::runtime_error(std::string("Class diagnostic could not stage ") + role);
            return handle;
        };
        const auto player = [&](const char *role, double x, double z, bool eye) {
            diagnostic_player = spawn(role, 0, x, z);
            if (!world->possess(diagnostic_player))
                throw std::runtime_error("Class diagnostic could not possess its staged role");
            ui.selected = diagnostic_player;
            camera.focus(world->inspect(diagnostic_player)->position, 7.1);
            if (eye)
                camera.toggle_first_person();
        };
        const auto key = [&](Action action, bool down) {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.down = down;
            event.key.scancode = input.binding(action);
            event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
            event.key.windowID = SDL_GetWindowID(window);
            if (!SDL_PushEvent(&event))
                throw std::runtime_error("Class diagnostic input did not queue");
        };
        const auto reset_actors = [&] {
            world->release();
            for (const auto handle : world->actors())
                if (!world->withdraw_actor(handle))
                    throw std::runtime_error("Class diagnostic could not clear its staged actor");
            diagnostic_player = class_ally = class_hostile = {};
        };
        const auto effect_active = [&](AbilityKind kind, AbilityStage stage) {
            return std::any_of(world->effects().begin(), world->effects().end(), [&](const auto &effect) {
                return effect.kind == Feedback::Ability && effect.ability == kind &&
                       effect.ability_stage == stage && effect.source == diagnostic_player;
            });
        };
        if (frame == 0) {
            ui.menu = false;
            ui.started = true;
            world->ai = false;
            world->combat = true;
            world->reinforce_rate = 0;
            player("core:oathkeeper", 0, 0, false);
            class_hostile = spawn("core:archer", 1, 0, 2.05);
        }
        if (frame < 54) {
            camera.yaw = std::numbers::pi;
            camera.pitch = .58;
        }
        if (frame == 14 || frame == 15)
            key(Action::Ability, frame == 14);
        if (frame == 43) {
            const auto *keeper = world->inspect(diagnostic_player);
            const auto *target = world->inspect(class_hostile);
            if (!keeper || keeper->aegis || keeper->guard_raise > 0 || !target ||
                target->values.health() >= target->values.effective(Value::MaxHealth))
                throw std::runtime_error("Class diagnostic did not land the shieldless Oathkeeper's aimed hammer");
        }
        if (frame == 54) {
            player("core:cleric", -10, -15, true);
            class_ally = spawn("core:swordsman", 0, -6.3, -9.5);
            class_hostile = spawn("core:swordsman", 1, -10, -9);
            world->damage_actor(class_ally, 49);
        }
        if (frame >= 54 && frame < 184) {
            const auto *actor = world->inspect(diagnostic_player);
            const auto *target = world->inspect(frame < 140 ? class_hostile : class_ally);
            const auto origin = h.offset(actor->position, 0, 1.40, 0);
            const auto ray = h.transport(origin, actor->position, h.log(origin, h.offset(target->position, 0, 1.05, 0)));
            const auto axis = h.frame(actor->position);
            const double x = h.dot(ray, axis.east), z = h.dot(ray, axis.north);
            camera.yaw = h.transport_yaw(actor->position, camera.target, std::atan2(x, z) + std::numbers::pi);
            camera.pitch = std::atan2(h.dot(ray, axis.up), std::hypot(x, z));
        }
        if (frame == 74 || frame == 75 || frame == 148 || frame == 149 || frame == 223 || frame == 224)
            key(Action::Ability, frame == 74 || frame == 148 || frame == 223);
        if (frame == 150 || frame == 151)
            key(Action::Secondary, frame == 150);
        if (frame == 175) {
            const auto *ally = world->inspect(class_ally);
            if (!ally || !ally->ward_active(world->time()))
                throw std::runtime_error("Class diagnostic needs a live Ward on the ally");
            const double health = ally->values.health();
            if (!world->damage_actor(class_ally, ally->ward_health + 10., 1) ||
                ally->ward_active(world->time()) || std::abs(ally->values.health() - (health - 10.)) > 1e-8)
                throw std::runtime_error("Class diagnostic could not break Ward with ten points of overflow damage");
        }
        if (frame == 184)
            player("core:infiltrator", 0, 9, false);
        if (frame >= 184 && frame < 263) {
            camera.yaw = 0.;
            camera.pitch = .38;
        }
        if (frame == 199 || frame == 200)
            key(Action::Secondary, frame == 199);
        if (frame == 209) {
            class_hostile = spawn("core:archer", 2, 0, 7.3);
            spawn("core:swordsman", 3, 3.6, 14.2);
        }
        if (frame == 249 || frame == 250)
            key(Action::Secondary, frame == 249);
        if (frame == 263) {
            player("core:infiltrator", 9, 9, true);
            class_hostile = spawn("core:archer", 2, 9, 11.35);
        }
        if (frame >= 263 && frame < 326) {
            camera.yaw = std::numbers::pi;
            camera.pitch = -.13;
        }
        if (frame == 281 || frame == 282 || frame == 309 || frame == 310)
            key(Action::Ability, frame == 281 || frame == 309);
        if (frame == 291 || frame == 319) {
            const auto *rogue = world->inspect(diagnostic_player);
            if (!rogue || rogue->weapon.contact != BladeContact::Body || rogue->weapon.left_hand != (frame == 319))
                throw std::runtime_error("Class diagnostic did not land with the expected Infiltrator blade");
        }
        if (frame == 326) {
            player("core:oathkeeper", -5, 10, false);
            class_hostile = spawn("core:archer", 1, -5, 16.8);
        }
        if (frame >= 326 && frame < 446) {
            const auto *caster = world->inspect(diagnostic_player);
            const auto *target = world->inspect(class_hostile);
            const auto eye = h.offset(caster->position, 0, character_eye_height, 0);
            const auto ray = h.log(eye, h.offset(target->position, 0, 1.15, 0));
            const auto axes = h.frame(eye);
            const double x = h.dot(ray, axes.east), z = h.dot(ray, axes.north);
            camera.yaw = h.transport_yaw(eye, camera.target, std::atan2(x, z) + std::numbers::pi);
            camera.pitch = .33 - std::atan2(h.dot(ray, axes.up), std::hypot(x, z));
            camera.distance = 5.7;
        }
        if (frame == 350 || frame == 351)
            key(Action::Secondary, frame == 350);
        if (frame == 354 || frame == 443) {
            const auto *target = world->inspect(class_hostile);
            const double expected = target ? target->values.base(Value::MoveSpeed) * (frame == 354 ? judgment_slow : 1.) : 0.;
            if (!target || world->stats().judgments != 1 ||
                std::abs(target->values.effective(Value::MoveSpeed) - expected) > 1e-7 ||
                target->values.health() >= target->values.effective(Value::MaxHealth))
                throw std::runtime_error("Class diagnostic did not verify Judgment's damage and temporary slow");
        }
        // The original class sequence has completed. Reuse its proven clear
        // terrain positions for four native class-ability presentation checks.
        if (frame == 446) {
            reset_actors();
            player("core:oathkeeper", 0, 0, false);
        }
        if (frame == 447 && !world->use_ability(diagnostic_player, AbilitySlot::RightBumper))
            throw std::runtime_error("Class diagnostic could not cast Consecration");
        if (frame == 452 && !effect_active(AbilityKind::Consecration, AbilityStage::Impact))
            throw std::runtime_error("Class diagnostic did not retain the active Consecration visual");
        if (frame == 455) {
            reset_actors();
            player("core:oathkeeper", 0, 0, false);
            class_ally = spawn("core:swordsman", 0, 0, 2.05);
        }
        if (frame == 456 && !world->use_ability(diagnostic_player, AbilitySlot::LeftBumper, class_ally))
            throw std::runtime_error("Class diagnostic could not cast Blessing of Sacrifice");
        if (frame == 461 && !effect_active(AbilityKind::BlessingOfSacrifice, AbilityStage::Impact))
            throw std::runtime_error("Class diagnostic did not publish the Sacrifice link");
        if (frame == 464) {
            reset_actors();
            player("core:archer", 0, 0, false);
        }
        if (frame == 465 && !world->use_ability(diagnostic_player, AbilitySlot::BothBumpers))
            throw std::runtime_error("Class diagnostic could not enter Camouflage");
        if (frame == 470) {
            const auto *archer = world->inspect(diagnostic_player);
            if (!archer || !archer->sneaking || !effect_active(AbilityKind::Camouflage, AbilityStage::Cast) ||
                !world->visible_to_player(*archer, 0) || world->visible_to_player(*archer, 1))
                throw std::runtime_error("Class diagnostic did not preserve Camouflage visibility");
        }
        if (frame == 473) {
            reset_actors();
            player("core:arcanist", 0, 0, false);
            class_hostile = spawn("core:archer", 1, 0, 2.05);
        }
        if (frame == 474 && !world->use_ability(diagnostic_player, AbilitySlot::RightBumper))
            throw std::runtime_error("Class diagnostic could not cast Frost Nova");
        if (frame == 486) {
            const auto *target = world->inspect(class_hostile);
            if (!target || target->values.effective(Value::MoveSpeed) > 1e-8 ||
                !effect_active(AbilityKind::FrostNova, AbilityStage::Impact))
                throw std::runtime_error("Class diagnostic did not retain Frost Nova's root and visual");
        }
    }
    void movement_stage(int frame) {
        const auto &h = terrain->space();
        const auto key = [&](Action action, bool down) {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.down = down;
            event.key.scancode = input.binding(action);
            event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
            event.key.windowID = SDL_GetWindowID(window);
            if (!SDL_PushEvent(&event))
                throw std::runtime_error("Movement diagnostic input did not queue");
        };
        constexpr double radius = .58;
        if (frame == 0) {
            ui.menu = false;
            ui.started = true;
            world->ai = world->combat = false;
            world->reinforce_rate = 0;
            for (const auto &house : world->objects()) {
                if (house.base != "core:house")
                    continue;
                const auto start = h.offset(house.position, .8, .11, -2.65, house.yaw);
                const auto seat = h.offset(house.position, 2.85, .615, -2.65, house.yaw);
                if (!world->position_clear(start, radius) || !world->position_clear(seat, radius))
                    continue;
                diagnostic_player = world->spawn("core:swordsman", 0, start);
                if (!diagnostic_player || !world->teleport(diagnostic_player, start) || !world->possess(diagnostic_player))
                    throw std::runtime_error("Movement diagnostic could not stage the Swordsman");
                movement.seat = seat;
                movement.health = world->inspect(diagnostic_player)->values.health();
                break;
            }
        }
        const auto *actor = world->inspect(diagnostic_player);
        if (!actor)
            throw std::runtime_error("Movement diagnostic lost its Swordsman");
        if (frame == 2) {
            const auto feet = h.ground(actor->position);
            const auto forward = h.log(feet, h.ground(movement.seat));
            const auto f = h.frame(feet);
            camera.yaw = h.transport_yaw(feet, camera.target,
                                         std::atan2(h.dot(forward, f.east), h.dot(forward, f.north)) + std::numbers::pi);
            camera.pitch = .16;
            camera.distance = 5;
        }
        if (frame == 8 || frame == 9)
            key(Action::Jump, frame == 8);
        if (frame == 8 || frame == 29 || frame == 42 || frame == 47)
            key(Action::Forward, frame == 8 || frame == 42);
        if (frame > 8 && frame < 38)
            movement.jumped |= actor->airborne && actor->vertical_speed > 0;
        if (frame == 38) {
            movement.landing = actor->position;
            movement.landed = movement.jumped && !actor->airborne &&
                              h.dist(actor->position, movement.seat) < .65 && actor->values.health() == movement.health;
        }
        if (frame == 52)
            movement.walked = movement.landed && !actor->airborne &&
                              h.dist(movement.landing, actor->position) > .3 &&
                              std::abs(h.height(movement.landing) - h.height(actor->position)) < .035;
        if (frame == 55)
            key(Action::Back, true);
        if (frame > 55 && frame < 104 && !movement.left_edge && actor->stepping_off) {
            movement.left_edge = true;
            key(Action::Back, false);
        }
        if (frame == 104) {
            key(Action::Back, false);
            movement.on_floor = movement.left_edge && !actor->airborne && actor->values.health() == movement.health &&
                                world->supported(actor->position, radius) &&
                                h.height(actor->position) < h.height(movement.seat) - .4;
        }
        if (frame == 112) {
            // Use an off-axis start and keep the camera untouched throughout the run.
            for (int i = 0; i < 16; ++i) {
                const double angle = .393 * i;
                const auto start = h.point(39, angle);
                const auto forward = h.frame(start, -angle).north;
                bool clear = true;
                for (int sample = 0; sample <= 54 && clear; ++sample)
                    clear = world->position_clear(terrain->surface(h.exp(start, forward * (.5 * sample))), radius);
                const auto feet = terrain->surface(start);
                if (!clear || !world->teleport(diagnostic_player, feet))
                    continue;
                movement.run_start = start;
                movement.run_side = h.unit(h.log(start, h3::origin()));
                camera.focus(feet, 8);
                camera.yaw = std::numbers::pi - angle;
                camera.pitch = .33;
                break;
            }
            if (!h.valid(movement.run_start))
                throw std::runtime_error("Movement diagnostic could not find a clear off-axis run");
        }
        if (frame == 118 || frame == 241) {
            key(Action::Forward, frame == 118);
            key(Action::Sprint, frame == 118);
        }
        if (frame > 118) {
            const auto position = h.ground(actor->position);
            movement.run_distance = h.dist(movement.run_start, position);
            const auto offset = h.flat() ? position - movement.run_start : position;
            const double drift = h.radius() * std::abs(h.inverse_sine(h.dot(offset, movement.run_side)));
            movement.run_drift = std::max(movement.run_drift, drift);
        }
    }
    void rune_stage(int frame) {
        const auto &h = terrain->space();
        if (frame == 0) {
            ui.menu = false;
            ui.started = true;
            world->ai = false;
            world->combat = true;
            world->reinforce_rate = 0;
            world->set_relation(0, 1, -1, true);
            h3::Vec target, caster;
            constexpr double caster_distance = rune_blast_radius * 1.85;
            for (int x = -26; x <= 26; x += 2)
                for (int z = -26; z <= 26; z += 2) {
                    const auto p = terrain->surface(h.from_fermi(x, z));
                    const double rise = std::max(
                        std::abs(terrain->height(h.offset(p, rune_blast_radius, 0, 0)) -
                                 terrain->height(h.offset(p, -rune_blast_radius, 0, 0))),
                        std::abs(terrain->height(h.offset(p, 0, 0, rune_blast_radius)) -
                                 terrain->height(h.offset(p, 0, 0, -rune_blast_radius))));
                    if (rise <= rune_ground_rise || rise > 2.5 || !world->position_clear(p, 1.10))
                        continue;
                    for (double yaw : {0., 1.57, 3.14, 4.71}) {
                        const auto at = terrain->surface(h.offset(h.ground(p), 0, 0, -caster_distance, yaw));
                        const auto eye = h.offset(at, 0, character_eye_height, 0);
                        if (!world->position_clear(at, .58) || h.height(eye) < h.height(p) + 2.25 ||
                            !world->visible_at(eye, h.offset(p, 0, .06, 0)))
                            continue;
                        target = p;
                        caster = at;
                        rune_ground_rise = rise;
                        break;
                    }
                }
            if (rune_ground_rise < .4)
                throw std::runtime_error("Rune diagnostic could not find uneven, visible ground");
            diagnostic_player = world->spawn("core:arcanist", 0, caster);
            if (!diagnostic_player || !world->possess(diagnostic_player))
                throw std::runtime_error("Rune diagnostic could not possess the caster");
            caster = world->inspect(diagnostic_player)->position;
            const auto origin = h.offset(caster, 0, character_eye_height, 0);
            const auto direction = h.transport(origin, caster, h.log(origin, target));
            const auto axes = h.frame(caster);
            const double east = h.dot(direction, axes.east), north = h.dot(direction, axes.north);
            ui.selected = diagnostic_player;
            camera.focus(caster, 7);
            camera.toggle_first_person();
            camera.yaw = std::atan2(east, north) + std::numbers::pi;
            camera.pitch = std::atan2(h.dot(direction, axes.up), std::hypot(east, north));
        } else if (frame == 2 || frame == 7) {
            SDL_Event event{};
            event.type = frame == 2 ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.down = frame == 2;
            event.key.scancode = input.binding(Action::Secondary);
            event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
            event.key.windowID = SDL_GetWindowID(window);
            if (!SDL_PushEvent(&event))
                throw std::runtime_error("Rune diagnostic secondary input did not queue");
        } else if (frame == 39) {
            if (world->runes().size() != 1)
                throw std::runtime_error("Rune diagnostic did not place an armed rune");
            const auto site = world->runes().front().site.position;
            world->release();
            ui.selected = {};
            camera.focus(site, 12.);
            camera.yaw = h.spherical() ? 2.30 : -.85;
            camera.pitch = .79;
            const auto far_side = terrain->surface(h.offset(site, -2.5, 0, -9, camera.yaw));
            world->teleport(diagnostic_player, far_side);
        } else if (frame == 49) {
            const auto site = world->runes().front().site.position;
            world->set_ai(diagnostic_player, false);
            world->ai = true;
            for (double yaw : {0., 1.57, 3.14, 4.71}) {
                const auto at = terrain->surface(h.offset(site, 0, 0, rune_trigger_radius + 2.2, yaw));
                if (!world->position_clear(at, .58) || !terrain->segment_legal(at, site))
                    continue;
                weapon_opponent = world->spawn("core:swordsman", 1, at);
                if (weapon_opponent && world->move_to(weapon_opponent, site))
                    return;
            }
            throw std::runtime_error("Rune diagnostic could not start the hostile approach");
        }
    }
    void weapons_stage(int frame) {
        const auto &h = terrain->space();
        auto choose = [&](const char *base, double x, double z) {
            const auto p = terrain->surface(h.from_fermi(x, z));
            diagnostic_player = world->spawn(base, 0, p);
            if (!diagnostic_player || !world->possess(diagnostic_player))
                throw std::runtime_error("Weapon diagnostic could not possess staged role");
            ui.selected = diagnostic_player;
            camera.focus(p, 6.8);
            if (!camera.first_person)
                camera.toggle_first_person();
            camera.yaw = std::numbers::pi;
            camera.pitch = 0;
        };
        if (frame == 0) {
            ui.menu = false;
            ui.started = true;
            world->ai = false;
            world->reinforce_rate = 0;
            world->set_relation(0, 1, -1, true);
            choose("core:swordsman", 0, 0);
            const auto target = terrain->surface(h.from_fermi(0, 1.86));
            if (!world->spawn("core:archer", 1, target))
                throw std::runtime_error("Weapon diagnostic target failed");
        } else if (frame == 51) {
            camera.toggle_first_person();
            camera.yaw = .80;
            camera.pitch = .15;
        } else if (frame == 57)
            choose("core:archer", -10, 0);
        else if (frame == 112)
            choose("core:catapult", -16, -13);
        else if (frame == 190)
            choose("core:arcanist", 9, -15);
        else if (frame == 258) {
            choose("core:cleric", -10, -15);
            const auto ally = world->spawn("core:swordsman", 0, terrain->surface(h.from_fermi(-10, -9)));
            if (!ally || !world->damage_actor(ally, 30))
                throw std::runtime_error("Weapon diagnostic patient failed");
        } else if (frame == 298) {
            choose("core:swordsman", 12, -8);
            weapon_opponent = world->spawn("core:swordsman", 1, terrain->surface(h.from_fermi(12, -6)));
            if (!weapon_opponent)
                throw std::runtime_error("Weapon diagnostic shield opponent failed");
        } else if (frame == 321 && !world->use_primary(weapon_opponent, diagnostic_player))
            throw std::runtime_error("Weapon diagnostic could not stage incoming blade");
        else if (options.capture_audio && frame == 340) {
            const auto start = terrain->surface(h.from_fermi(-6, -6));
            if (!world->teleport(diagnostic_player, start))
                throw std::runtime_error("Audio walking fixture has no clear start");
            camera.focus(start, 8);
            camera.toggle_first_person();
            camera.yaw = std::numbers::pi;
        } else if (options.capture_audio && frame == 412) {
            world->release();
            for (auto handle : world->actors())
                if (const auto *actor = world->inspect(handle); actor && actor->base == "core:archer" &&
                    actor->faction == 0) {
                    plate_archer = handle;
                    break;
                }
            const auto point = terrain->surface(h.from_fermi(-10, 6));
            plate_target = world->spawn("core:archer", 1, point);
            if (!plate_archer || !plate_target || !world->set_armor(plate_target, ArmorType::Heavy))
                throw std::runtime_error("Could not stage the arrow-on-plate fixture");
            const auto body = h.offset(world->inspect(plate_target)->position, 0, 1.25, 0);
            auto eye = h.offset(body, -3.1, .48, -1.7);
            eye = h.lift(h.ground(eye), std::max(h.height(eye), terrain->height(eye) + 1.4));
            camera = audio_eye(h, eye, body);
        } else if (options.capture_audio && frame == 420 && !world->use_primary(plate_archer, plate_target)) {
            throw std::runtime_error("Could not admit the targeted arrow-on-plate shot");
        }
    }
    const WorldObject *spooky_prop(std::string_view id) const {
        const auto &objects = world->objects();
        const auto found = std::ranges::find_if(objects, [&](const auto &object) {
            return object.enabled && object.base == id;
        });
        return found == objects.end() ? nullptr : &*found;
    }
    void spooky_stage(int frame) {
        const auto &h = terrain->space();
        if (frame == 0) {
            if (!terrain->recipe().crypt)
                throw std::runtime_error("Spooky diagnostic requires the barrow map");
            ui.menu = false;
            ui.started = true;
            world->ai = world->combat = false;
            world->reinforce_rate = 0;
        }
        const auto look = [&](h3::Vec p, h3::Vec target) {
            const auto d = h.log(p, target);
            const auto f = h.frame(p);
            camera.focus(p);
            camera.toggle_first_person();
            camera.yaw = std::atan2(-h.dot(d, f.east), -h.dot(d, f.north));
            camera.pitch = std::asin(std::clamp(h.dot(d, f.up) / h.norm(d), -.9, .9));
        };
        const auto at = [&](double u, double v, double normal) {
            return h.offset(terrain->surface(h.offset(h.point(std::abs(u), u >= 0 ? 0 : std::numbers::pi),
                                                      0, 0, v)), 0, normal, 0);
        };
        const auto eye = [&](double x, double z, double height, double tx, double tz, double th) {
            look(at(x, z, height), at(tx, tz, th));
        };
        const auto local_eye = [&](h3::Vec anchor, double yaw, std::array<double, 3> from, std::array<double, 3> to) {
            const auto offset = [&](auto q) { return h.offset(anchor, q[0], q[1], q[2], yaw); };
            look(offset(from), offset(to));
        };
        const auto part_eye = [&](const WorldObject &object, std::array<double, 3> from, std::array<double, 3> to) {
            for (auto &length : from)
                length *= object.scale;
            for (auto &length : to)
                length *= object.scale;
            local_eye(object.position, object.yaw, from, to);
        };
        const auto object_eye = [&](std::string_view id, std::array<double, 3> from, std::array<double, 3> to) {
            if (const auto *object = spooky_prop(id))
                part_eye(*object, from, to);
        };
        const auto animal = [&](std::string_view id) -> const Actor & {
            for (auto handle : world->actors())
                if (const auto *actor = world->inspect(handle); actor && actor->base == id)
                    return *actor;
            throw std::runtime_error("Hollow Moor animal is missing: " + std::string(id));
        };
        const auto crypt = terrain->crypt_floor();
        if (frame == 0)
            eye(2.4, 22.4, 2.9, 0, 10, 1.0);
        else if (frame == 12)
            eye(.44, 19.5, 1.59, 0, 7, -1.8);
        else if (frame == 24)
            local_eye(crypt, 0, {-.20, 1.54, -4.2}, {0, 1.1, 5.2});
        else if (frame == 44)
            eye(24.3, -8.4, 1.98, 22, -17, .8);
        else if (frame == 56)
            eye(-.59, -19.5, 1.68, 0, -7, -1.8);
        else if (frame == 68)
            local_eye(crypt, 0, {-.20, 1.56, -3.6}, {5, 1.4, -3.6});
        else if (frame == 80)
            object_eye("core:crypt_branch", {-.36, 1.55, -8.6}, {0, 1.38, 13});
        else if (frame == 92)
            local_eye(terrain->crypt_remote_floor(), 0, {-.12, 1.57, -4.1}, {0, 1.43, 3.2});
        else if (frame == 104)
            object_eye("core:crypt_mausoleum_portal", {1.5, 2.25, 6.2}, {0, 1.35, -.5});
        else if (options.capture_audio && (frame == 114 || frame == 146)) {
            for (const auto &object : world->objects())
                if (object.base == "core:spooky_spire") {
                    const auto &light = catalog.visuals.at(object.base).lights.front();
                    const auto flame = light_position(object, h, light);
                    auto spot = h.offset(flame, 2.8, -.25, .35);
                    spot = h.lift(h.ground(spot), std::max(h.height(spot), terrain->height(spot) + 1.48));
                    camera = audio_eye(h, spot, flame, frame == 114 ? -.57 : .57);
                    break;
                }
        } else if (frame == 168)
            object_eye("core:crypt_branch", {0, 1.15, -6.55}, {-1.12, 2.2, -4.8});
        else if (frame == 180)
            part_eye(world->fortresses().front().body, {6.39, 2.7, 4.88}, {8.53, 1.05, 4.77});
        else if (frame == 192)
            part_eye(world->fortresses().front().body, {0, 4.87, -3.4}, {-4.64, 3.59, -5.89});
        else if (frame == 204)
            object_eye("core:hearth_inn", {-2.65, 5.16, -.25}, {-7.05, 3.71, -6.7});
        else if (frame == 216)
            object_eye("core:frontier_hall", {-3.3, 4.58, -7.1}, {-8.08, 3.15, -10.5});
        else if (frame == 228)
            object_eye("core:watchtower", {-.6, 4.82, -.5}, {4.66, 3.58, -4.57});
        else if (frame == 240)
            object_eye("core:wayhouse", {7.46, 4.75, -3.17}, {2.3, 3.58, -3.7});
        else if (frame == 248)
            object_eye("core:spooky_jack_fangs", {-.31, .84, 2.37}, {0, .40, 0});
        else if (frame == 260)
            object_eye("core:spooky_jack", {-.54, 1.46, 2.04}, {0, .38, .02});
        else if (frame == 273) {
            const auto &spider = animal("core:spider");
            local_eye(spider.position, spider.yaw, {.53, .78, 1.43}, {0, .20, 0});
        } else if (frame == 281)
            world->kill(animal("core:spider").handle);
        else if (frame == 309) {
            const auto &bat = animal("core:bat");
            local_eye(bat.position, bat.yaw, {.64, -.83, 2.30}, {0, 0, 0});
        } else if (frame == 319) {
            const auto &bat = animal("core:bat");
            const auto ground = terrain->surface(bat.position);
            local_eye(ground, bat.yaw, {.57, .99, 1.73}, {0, .16, 0});
            world->kill(bat.handle);
        } else if (frame == 353) {
            const auto &horse = animal("core:mount");
            local_eye(horse.position, horse.yaw, {3.49, 1.72, 2.76}, {0, 1.17, .17});
        } else if (frame == 363) {
            const auto &horse = animal("core:mount");
            local_eye(horse.position, horse.yaw, {3.49, 1.67, 2.76}, {0, .72, .17});
            world->kill(horse.handle);
        } else if (frame == 392)
            object_eye("core:castle_cellar", {.38, -2.19, -4.7}, {4.25, -3.61, -8.3});
        else if (frame == 404)
            object_eye("core:hearth_inn", {4.9, -2.05, -4.9}, {6.7, -3.55, -7.25});
        else if (frame == 416)
            object_eye("core:river_forge", {.23, 1.48, -2.0}, {-5.14, .18, -4.7});
        else if (frame == 428)
            object_eye("core:road_shrine", {0, 1.55, 2.8}, {-3.94, .31, -5.15});
        else if (frame == 440)
            part_eye(world->fortresses().front().body, {13.5, 10.25, 16.9}, {-.8, 2.55, 0});
        else if (frame == 448)
            part_eye(world->fortresses().front().body, {8.66, 6.92, -5.89}, {8.53, 5.96, 4.5});
        else if (frame == 456)
            part_eye(world->fortresses().front().body, {-6.83, 7.06, -7.6}, {5.18, 6.0, -7.55});
        else if (frame == 464)
            part_eye(world->fortresses().front().body, {.31, 4.92, -2.65}, {-.05, 4.70, -5.29});
        else if (frame == 472)
            object_eye("core:castle_cellar", {-4.87, .88, 3.98}, {-4.97, -2.89, -4.22});
        else if (frame == 480)
            object_eye("core:castle_cellar", {-5.77, -2.03, -4.38}, {1.14, -2.66, -7.88});
    }
    void globe_stage(int frame) {
        const auto &space = terrain->space();
        if (frame == 0 || frame == 6) {
            ui.menu = false;
            ui.started = ui.paused = true;
            const auto beacon = std::find_if(world->objects().begin(), world->objects().end(),
                                             [](const auto &o) { return o.name == "Antipode beacon"; });
            if (beacon == world->objects().end())
                throw std::runtime_error("Globe diagnostic requires a closed spherical battlefield");
            const auto landmark = space.offset(beacon->position, 0, beacon->height * .5, 0);
            const double aspect = static_cast<double>(width) / height;
            if (frame == 6) {
                camera.pitch -= camera.view(space, aspect).fov * .5 + .10;
                const auto view = camera.view(space, aspect);
                antipode_edge_in_view = !CameraRig::project(landmark, view, width, height).visible &&
                    SphericalFrustum(view).intersects(view.coordinates(landmark), beacon->height * .5);
                return;
            }
            const auto ground = terrain->surface(space.point(13, 0));
            camera.focus(space.offset(ground, 0, 1.65, 0));
            camera.toggle_first_person();
            const auto direction = space.log(camera.target, landmark);
            const auto axes = space.frame(camera.target);
            const double east = space.dot(direction, axes.east), north = space.dot(direction, axes.north);
            camera.yaw = std::atan2(east, north) + std::numbers::pi;
            camera.pitch = std::atan2(space.dot(direction, axes.up), std::hypot(east, north));
            const auto view = camera.view(space, aspect);
            antipode_in_view = camera.pitch > .45 && view.coordinates(landmark)[0] < 0 &&
                               CameraRig::project(landmark, view, width, height).visible;
        }
        if (frame != 12 && frame != 24 && frame != 36)
            return;
        if (frame == 36) {
            const auto &keep = world->fortresses().front();
            camera.focus(keep.position, 47);
            camera.yaw = keep.yaw + .35;
            camera.pitch = .78;
            return;
        }
        const auto house = std::find_if(world->objects().begin(), world->objects().end(),
                                        [](const auto &o) { return o.base == "core:house"; });
        if (house == world->objects().end())
            throw std::runtime_error("Globe diagnostic requires an authored village house");
        if (frame == 12) {
            camera.focus(space.offset(house->position, 0, 2.0, 0, house->yaw), 15);
            camera.yaw = house->yaw + .65;
            camera.pitch = .28;
        } else {
            camera.focus(space.offset(house->position, 0, 1.72, 3.65, house->yaw));
            camera.toggle_first_person();
            camera.yaw = house->yaw + .42;
            camera.pitch = -.06;
        }
    }
    void frontier_stage(int frame) {
        const auto &h = terrain->space();
        if (frame == 0) {
            ui.menu = false;
            ui.started = ui.paused = true;
            camera.overview(terrain->surface(h3::origin()), h);
        }
        if (frame != 12 && frame != 24 && frame != 36 && frame != 48)
            return;
        const bool lodge = frame == 48;
        const auto site = std::find_if(world->objects().begin(), world->objects().end(), [&](const auto &o) {
            return o.base == (lodge ? "core:caravan_lodge" : "core:frontier_hall");
        });
        if (site == world->objects().end())
            throw std::runtime_error("Frontier render diagnostic requires the authored waystations");
        if (frame == 12) {
            camera.focus(h.offset(site->position, 0, 2, 0, site->yaw), 29);
            camera.yaw = site->yaw + .48;
            camera.pitch = .34;
        } else {
            const bool upstairs = frame == 36;
            const auto eye = h.offset(site->position, upstairs ? -3.4 : 0, upstairs ? 4.78 : 1.77,
                                      upstairs ? -5 : 8.6, site->yaw);
            camera.focus(eye);
            camera.toggle_first_person();
            camera.yaw = site->yaw + (upstairs ? std::numbers::pi + .31 : -.08);
            camera.pitch = upstairs ? -.12 : -.025;
        }
    }
    void polish_stage(int frame) {
        auto key = [&](SDL_Scancode scancode, bool down) {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.scancode = scancode;
            event.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
            event.key.down = down;
            event.key.windowID = SDL_GetWindowID(window);
            SDL_PushEvent(&event);
        };
        auto enter = [&](bool down) { key(SDL_SCANCODE_RETURN, down); };
        auto text = [&](const char *characters) {
            SDL_Event event{};
            event.type = SDL_EVENT_TEXT_INPUT;
            event.text.windowID = SDL_GetWindowID(window);
            event.text.text = characters;
            SDL_PushEvent(&event);
        };
        if (frame == 7)
            ui.menu_navigation.show(GameMenuPage::Controls);
        if (frame == 11)
            ui.menu_navigation.show(GameMenuPage::Root);
        if (frame == 12) {
            settings.character_first_person = false;
            world->reinforce_rate = 0;
            world->combat = false;
            diagnostic_player = world->start_player("core:cleric", 0);
            if (!diagnostic_player)
                throw std::runtime_error("Character mode failed to start at base");
            ui.menu = false;
            ui.started = true;
            ImGui::SetWindowFocus(nullptr);
            camera.focus(world->inspect(diagnostic_player)->position, 9);
            camera.pitch = .3;
            world->damage_actor(diagnostic_player, 22);
            world->damage_value(diagnostic_player, Value::ManaCurrent, 30);
            jump_start_height = terrain->space().height(world->inspect(diagnostic_player)->position);
        }
        if (frame == 14)
            ImGui::SetWindowFocus("Character controls");
        if (frame == 16 || frame == 17)
            key(input.binding(Action::Jump), frame == 16);
        if (frame == 27) {
            // Exercise the real personal-absorb presentation in the normal HUD capture.
            world->combat = true;
            const bool warded = world->use_secondary(diagnostic_player, diagnostic_player);
            world->combat = false;
            if (!warded || world->damage_absorb(diagnostic_player) <= 0)
                throw std::runtime_error("HUD diagnostic could not create a personal Ward");
        }
        if (frame >= 18 && frame <= 57)
            if (const auto *actor = world->inspect(diagnostic_player)) {
                jumped_through_input |= actor->airborne && actor->vertical_speed > 0;
                jump_height_gain =
                    std::max(jump_height_gain, terrain->space().height(actor->position) - jump_start_height);
                if (frame == 57)
                    jump_landed = jumped_through_input && !actor->airborne &&
                                  world->supported(actor->position, catalog.units.at(actor->base).radius);
            }
        if (frame == 40 || frame == 41)
            key(input.binding(Action::FirstPerson), frame == 40);
        if (frame == 58) {
            camera.toggle_first_person();
            for (const auto &object : world->objects()) {
                if (object.base.starts_with("core:tree") &&
                    terrain->space().dist(h3::origin(), object.position) < 60) {
                    camera.focus(terrain->space().offset(object.position, 0, 2, 0), 20);
                    camera.pitch = .55;
                    for (int angle = 0; angle < 16; ++angle) {
                        camera.yaw = angle * 6.283185307179586 / 16;
                        const auto size = ImGui::GetIO().DisplaySize;
                        const auto view = camera.view(terrain->space(), size.x / size.y);
                        if (pick_object(*world, view, size.x * .5, size.y * .5, size.x, size.y) ==
                            object.handle) {
                            diagnostic_tree = object.handle;
                            break;
                        }
                    }
                }
                if (diagnostic_tree)
                    break;
            }
            console.open = true;
            console.focus = true;
            ui.selected = {};
        }
        if (frame == 62 && diagnostic_tree) {
            const auto object = world->object(diagnostic_tree);
            const auto size = ImGui::GetIO().DisplaySize;
            const auto p = CameraRig::project(terrain->space().offset(object->position, 0, 2, 0),
                                              camera.view(terrain->space(), size.x / size.y),
                                              static_cast<int>(size.x), static_cast<int>(size.y));
            SDL_Event event{};
            event.type = SDL_EVENT_MOUSE_BUTTON_UP;
            event.button.windowID = SDL_GetWindowID(window);
            event.button.button = SDL_BUTTON_LEFT;
            event.button.x = static_cast<float>(p.x);
            event.button.y = static_cast<float>(p.y);
            if (!options.hidden)
                SDL_WarpMouseInWindow(window, event.button.x, event.button.y);
            SDL_PushEvent(&event);
        }
        if (frame == 64) {
            picked_tree = diagnostic_tree && ui.selected == diagnostic_tree;
            console.focus = true;
        }
        if (frame == 66)
            text("getpos");
        if (frame == 67)
            enter(true);
        if (frame == 68)
            enter(false);
        if (frame == 74)
            console_read = !console.buffer.history.empty() && console.buffer.history.back() == "getpos";
        if (frame == 82) {
            console.open = false;
            ui.menu = true;
            settings.ui_scale = 1.5f;
            SDL_SetWindowSize(window, 960, 640);
        }
        if (frame == 94) {
            ui.menu = false;
            ImGui::SetWindowFocus(nullptr);
        }
        if (frame == 100) {
            settings.ui_scale = 1;
            SDL_SetWindowSize(window, 1440, 900);
            ui.menu = false;
            death_position = world->inspect(diagnostic_player)->position;
            camera.focus(death_position, 9);
            if (settings.character_first_person)
                camera.toggle_first_person();
            world->kill(diagnostic_player);
        }
        if (frame == 103 || frame == 117)
            key(input.binding(Action::Forward), frame == 103);
        if (frame == 117) {
            const auto &space = terrain->space();
            death_camera_held = ui.fallen && !camera.free &&
                space.dist(space.ground(camera.target), space.ground(death_position)) < .1;
        }
        if (frame == 270) {
            respawned = world->possessed() && world->possessed() != diagnostic_player &&
                        world->inspect(world->possessed())->base == "core:cleric";
            respawn_view_restored = respawned && camera.first_person;
        }
        if (frame == 271) {
            world->end_player_session();
            focus_battle(*world, camera);
            atlas_drag_pitch = camera.pitch;
            atlas_drag_zoom = camera.distance;
        }
        // These points lie inside the current Watch atlas at the fixture's 1440x900 viewport.
        // Move twice with one held press, then move once more after releasing.
        if (frame >= 272 && frame <= 277) {
            auto &io = ImGui::GetIO();
            if (frame >= 274 && frame <= 276)
                atlas_drag_positions[frame - 274] = camera.target;
            if (frame <= 273)
                io.AddMousePosEvent(70, 635);
            else if (frame == 274)
                io.AddMousePosEvent(120, 675);
            else if (frame <= 276)
                io.AddMousePosEvent(165, 720);
            else
                io.AddMousePosEvent(110, 745);
            if (frame == 273 || frame == 276)
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, frame == 273);
        }
        if (frame == 278) {
            const auto &space = terrain->space();
            atlas_drag_followed = space.dist(atlas_drag_positions[0], atlas_drag_positions[1]) > 5 &&
                                  space.dist(atlas_drag_positions[1], atlas_drag_positions[2]) > 5 &&
                                  camera.pitch == atlas_drag_pitch && camera.distance == atlas_drag_zoom;
            atlas_drag_released = space.dist(camera.target, atlas_drag_positions[2]) < 1e-8;
            if (!world->start_player("core:archer", 0))
                throw std::runtime_error("Could not start a different character after watching");
        }
        if (frame == 280)
            watch_view_restored = world->possessed() && camera.first_person;
        if (frame == 281 || frame == 282 || frame == 284 || frame == 285)
            key(input.binding(Action::Atlas), frame == 281 || frame == 284);
        if (frame == 283)
            tactical_map_opened = ui.atlas && world->possessed();
        if (frame == 286)
            tactical_map_closed = tactical_map_opened && !ui.atlas && world->possessed();
        if (frame == 288) {
            ui.menu = true;
            SDL_SetWindowSize(window, 2560, 1440);
        }
        if (frame == 303) {
            ui.menu = false;
            console.open = true;
            console.focus = true;
        }
        if (frame == 306)
            text("qqq");
        if (frame == 308)
            enter(true);
        if (frame == 309)
            enter(false);
    }
    void structure_stage(int frame) {
        const auto &h = terrain->space();
        const auto &fort = world->fortresses()[0];
        const auto f = h.frame(fort.position, fort.yaw);
        auto local = [&](double x, double y, double z) {
            return h.exp(fort.position, (f.east * x + f.up * y + f.north * z) * fort.body.scale);
        };
        if (frame == 0) {
            world->ai = false;
            world->combat = false;
            world->reinforce_rate = 0;
            diagnostic_player = world->start_player("core:cleric", 0);
            if (!diagnostic_player ||
                !world->teleport(diagnostic_player, terrain->surface(local(6.5, 0, 7.9))))
                throw std::runtime_error("Could not enter native stair fixture");
            ui.menu = false;
            ui.started = true;
            ImGui::SetWindowFocus(nullptr);
            input.clear();
            camera.focus(world->inspect(diagnostic_player)->position, 12);
            camera.pitch = .4;
        }
        if (auto *a = world->inspect(diagnostic_player))
            structure_highest = std::max(structure_highest, h.height(a->position) - h.height(fort.position));
        if (frame == 13) {
            const auto goal = local(6.5, 3.6, 0);
            const bool admitted = world->move_to(diagnostic_player, goal);
            std::cout << "stair-goal admitted=" << admitted << " supported=" << world->supported(goal, .58)
                      << '\n';
            if (!admitted)
                throw std::runtime_error("Stair diagnostic upper landing rejected");
        }
        if (frame == 50) {
            const auto *a = world->inspect(diagnostic_player);
            const auto v = h.log(fort.position, a->position);
            std::cout << "stair50 local=" << h.dot(v, f.east) << ',' << h.dot(v, f.up) << ','
                      << h.dot(v, f.north) << " moving=" << a->moving << " manual=" << a->manual_intent
                      << " speed=" << a->values.velocity << '\n';
        }
        if (frame == 102)
            world->move_to(diagnostic_player, local(0, 3.6, -4.2));
        if (frame == 190) {
            const auto *a = world->inspect(diagnostic_player);
            const auto patient = world->spawn("core:swordsman", 0, local(-2.5, 3.6, -4.2));
            if (!a || !patient || !world->damage_actor(patient, 45))
                throw std::runtime_error("Structure diagnostic could not admit an injured native patient");
            structure_heal.patient = patient;
            structure_heal.health_before = world->inspect(patient)->values.health();
            structure_heal.health_after = structure_heal.health_before;
            structure_heal.mana_before = a->values.mana();
            structure_heal.mana_after = structure_heal.mana_before;
            structure_heal.heals_before = world->stats().heals;
            world->combat = true;
            ui.player_target = patient;
            const auto grip = h.offset(a->position, 0, 1.4, 0);
            const auto recipient = h.offset(world->inspect(patient)->position, 0, .9, 0);
            const auto direction = h.transport(grip, a->position, h.unit(h.log(grip, recipient)));
            const auto aim_frame = h.frame(a->position);
            const double x = h.dot(direction, aim_frame.east), z = h.dot(direction, aim_frame.north);
            camera.yaw = std::atan2(x, z) - std::numbers::pi;
            const double pitch = std::atan2(h.dot(direction, aim_frame.up), std::hypot(x, z));
            camera.pitch = camera.first_person ? pitch : .33 - pitch;
            ImGui::SetWindowFocus(nullptr);
            input.clear();
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.scancode = input.binding(Action::Ability);
            event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
            event.key.down = true;
            event.key.windowID = SDL_GetWindowID(window);
            structure_heal.key_queued = SDL_PushEvent(&event);
            if (!structure_heal.key_queued)
                throw std::runtime_error("Structure diagnostic ability keydown queue failed");
        }
        if (frame == 191) {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_UP;
            event.key.scancode = input.binding(Action::Ability);
            event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
            event.key.down = false;
            event.key.windowID = SDL_GetWindowID(window);
            if (!SDL_PushEvent(&event))
                throw std::runtime_error("Structure diagnostic ability keyup queue failed");
        }
        if (frame == 205)
            world->move_to(diagnostic_player, local(7.4, 5.6, -5));
        if (frame == 376)
            camera.toggle_first_person();
        if (frame == 402) {
            world->end_player_session();
            for (const auto &o : world->objects())
                if (o.base == "core:watchtower") {
                    camera.focus(h.offset(o.position, 0, 3.5, 0), 22);
                    break;
                }
        }
        if (frame == 430)
            for (const auto &o : world->objects())
                if (o.base == "core:wayhouse") {
                    camera.focus(h.offset(o.position, 0, 2.5, 0), 22);
                    break;
                }
    }
    void capture(int frame) {
        if (options.amenities) {
            const auto &preview = amenity_previews.at(frame / amenity_preview_frames);
            const auto &actor = *world->inspect(diagnostic_player);
            const auto &use = actor.activity;
            const char *name = preview.activity == PostActivity::Read && camera.first_person &&
                               frame % amenity_preview_frames == 41 ? "ledger-first-person" :
                               frame == 0 ? "bench-ready" : frame == 12 ? "bench-sitting-down" :
                               frame == 37 ? "bench-standing-up" :
                               frame % amenity_preview_frames == (frame < amenity_preview_frames ? 27 : 34)
                                   ? preview.capture : nullptr;
            if (!name && use && use->phase == ActivityPhase::Active && !camera.first_person &&
                (preview.activity == PostActivity::Read || preview.activity == PostActivity::Smith)) {
                const auto &h = terrain->space();
                const auto rig = actor_activity_rig({h, actor.position, h.frame(actor.position, actor.yaw)}, actor,
                                                    world->time() - .5 * limits::step);
                const auto saved = [&](const char *capture_name) {
                    return std::ranges::find(captures, capture_name) != captures.end();
                };
                if (preview.activity == PostActivity::Read && !saved("ledger-turn-page") &&
                    std::ranges::any_of(rig->held(), [&](const auto &piece) {
                        return piece.visual == "core:amenity_ledger_page" &&
                               std::abs(h.dot(piece.pose.frame.up, h.up(piece.pose.position))) < .4;
                    }))
                    name = "ledger-turn-page";
                if (preview.activity == PostActivity::Smith) {
                    const double arm = h.height(rig->skeleton[Bone::RightHand].position) - h.height(actor.position);
                    if (arm > 1.63 && !saved("forge-windup"))
                        name = "forge-windup";
                    if (arm < 1.39 && saved("forge-windup") && !saved("forge-strike"))
                        name = "forge-strike";
                }
            }
            if (name) {
                const auto phase = frame == 12 ? ActivityPhase::Enter : frame == 37 ? ActivityPhase::Leave :
                                                  ActivityPhase::Active;
                if (frame != 0 && (!use || use->phase != phase || use->pose.activity != preview.activity))
                    throw std::runtime_error("Native interaction did not animate " + std::string(name));
                Renderer::screenshot(output / (std::string(name) + ".bmp"), width, height);
                captures.emplace_back(name);
            }
            return;
        }
        if (options.travel_diagnostic && (frame == 66 || frame == 67))
            Renderer::screenshot(output / (frame == 66 ? "damage-dummies.bmp" : "heal-dummy.bmp"), width, height);
        if (options.movement) {
            const char *name = frame == 22 ? "movement-00-bench-jump" : frame == 38 ? "movement-01-bench-landing" :
                               frame == 46 ? "movement-02-bench-walk" :
                               movement.left_edge && captures.size() == 3 ? "movement-03-bench-edge" :
                               frame == 104 ? "movement-04-floor" : frame == 239 ? "movement-05-held-run" : nullptr;
            if (name) {
                renderer->screenshot(output / (std::string(name) + ".bmp"), width, height);
                captures.emplace_back(name);
            }
            return;
        }
        if (options.classes) {
            const char *name = frame == 10 ? "classes-00-oathkeeper" : frame == 27 ? "classes-01-hammer-contact" :
                               frame == 70 ? "classes-02-radiance-aim" : frame == 76 ? "classes-03-radiance-bolt" :
                               frame == 149 ? "classes-04-radiance-heal" : frame == 151 ? "classes-05-ward" :
                               frame == 171 ? "classes-06-ward-shell" : frame == 177 ? "classes-07-ward-break" :
                               frame == 208 ? "classes-08-sneak" : frame == 220 ? "classes-09-suspicion" :
                               frame == 234 ? "classes-10-opening" : frame == 246 ? "classes-11-vanish-ready" :
                               frame == 256 ? "classes-12-vanish" : frame == 269 ? "classes-13-two-blades" :
                               frame == 291 ? "classes-14-right-contact" : frame == 319 ? "classes-15-left-contact" :
                               frame == 349 ? "classes-16-judgment-aim" : frame == 352 ? "classes-17-judgment-hit" :
                               frame == 372 ? "classes-18-judgment-slow" : frame == 452 ? "classes-19-consecration" :
                               frame == 461 ? "classes-20-sacrifice-link" : frame == 470 ? "classes-21-camouflage" :
                               frame == 486 ? "classes-22-frost-nova" : nullptr;
            if (name) {
                renderer->screenshot(output / (std::string(name) + ".bmp"), width, height);
                captures.emplace_back(name);
            }
            return;
        }
        if (options.runes) {
            const bool burst = world->stats().runes_triggered == 1 && captures.size() == 4 &&
                std::any_of(world->effects().begin(), world->effects().end(), [](const auto &e) {
                    return e.kind == Feedback::RuneBurst && e.age >= .24;
                });
            const char *name = frame == 4 && world->rune_aim() && world->rune_aim()->footing && world->runes().empty()
                                   ? "rune-00-placement-aim" :
                               frame == 10 && !world->runes().empty() ? "rune-01-arming" :
                               frame == 32 && !world->runes().empty() ? "rune-02-armed-eye-level" :
                               frame == 44 && !world->runes().empty() ? "rune-03-uneven-ground" :
                               burst ? "rune-04-detonation" : nullptr;
            if (name) {
                renderer->screenshot(output / (std::string(name) + ".bmp"), width, height);
                captures.emplace_back(name);
            }
            return;
        }
        if (options.globe) {
            static constexpr std::array views = {"globe-00-antipode", "globe-01-village-house",
                                                 "globe-02-house-interior", "globe-03-keep"};
            if (frame >= 4 && frame <= 40 && (frame - 4) % 12 == 0) {
                const std::string name = views[(frame - 4) / 12];
                renderer->screenshot(output / (name + ".bmp"), width, height);
                captures.push_back(name);
            }
            if (frame == 8) {
                renderer->screenshot(output / "globe-00b-antipode-at-edge.bmp", width, height);
                captures.emplace_back("globe-00b-antipode-at-edge");
            }
            return;
        }
        if (options.weapons) {
            if (frame == 156)
                siege_minimum_rejected = world->stats().shots == 1 && world->siege_aim() && world->siege_aim()->too_close;
            const bool first_contact = frame < 43 && world->stats().blade_contacts > 0 &&
                std::find(captures.begin(), captures.end(), "arms-02-contact") == captures.end();
            const char *name = frame == 21 ? "arms-00-sword-idle" : frame == 25 ? "arms-01-windup"
                               : first_contact ? "arms-02-contact" : frame == 47 ? "arms-03-raised-shield"
                               : frame == 53 ? "arms-04-third-person" : frame == 97 ? "arms-05-bow-zoom"
                               : frame == 104 ? "arms-06-held-full-draw" : frame == 108 ? "arms-07-bow-release"
                               : frame == 153 ? "arms-08-siege-too-close" : frame == 165 ? "arms-09-siege-aim"
                               : frame == 172 ? "arms-10-siege-release" : frame == 243 ? "arms-11-arcane-charge"
                               : frame == 219 ? "arms-17-arcane-minimum" : frame == 230 ? "arms-18-arcane-partial"
                               : frame == 247 ? "arms-12-arcane-release" : frame == 275 ? "arms-13-mend-aim"
                               : frame == 281 ? "arms-14-ward" : frame == 328 ? "arms-15-timed-block"
                               : frame == 102 ? "arms-16-third-person-bow" : nullptr;
            if (name) {
                renderer->screenshot(output / (std::string(name) + ".bmp"), width, height);
                captures.emplace_back(name);
            }
            if (options.capture_audio && frame == 384)
                renderer->screenshot(output / "audio-walking.bmp", width, height);
            return;
        }
        if (options.spooky) {
            const char *name = frame == 4 ? "moor-00-barrow" : frame == 16 ? "moor-01-entrance"
                               : frame == 28 ? "moor-02-crypt" : frame == 38 ? "moor-03-crypt-flicker"
                               : frame == 48 ? "moor-04-cemetery" : frame == 60 ? "moor-05-other-exit"
                               : frame == 72 ? "moor-06-junction" : frame == 84 ? "moor-07-buried-branch"
                               : frame == 96 ? "moor-08-distant-chamber" : frame == 108 ? "moor-09-mausoleum"
                               : frame == 172 ? "moor-10-branch-ceiling" : frame == 184 ? "moor-11-keep-stair-wall"
                               : frame == 196 ? "moor-12-keep-rear-floor" : frame == 208 ? "moor-13-inn-gallery"
                               : frame == 220 && spooky_prop("core:frontier_hall") ? "moor-14-hall-balcony"
                               : frame == 232 && spooky_prop("core:watchtower") ? "moor-15-watchtower-floor"
                               : frame == 244 && spooky_prop("core:wayhouse") ? "moor-16-wayhouse-landing"
                               : frame == 252 ? "moor-17-harvest-fangs" : frame == 264 ? "moor-18-harvest-jagged"
                               : frame == 277 ? "moor-19-spider" : frame == 295 ? "moor-20-spider-fallen"
                               : frame == 314 ? "moor-21-bat" : frame == 342 ? "moor-22-bat-fallen"
                               : frame == 359 ? "moor-23-tethered-horse" : frame == 387 ? "moor-24-horse-fallen"
                               : frame == 396 ? "moor-25-keep-cellar" : frame == 408 ? "moor-26-inn-cellar"
                               : frame == 420 ? "moor-27-forge-corner" : frame == 432 ? "moor-28-shrine-corner"
                               : frame == 444 ? "moor-29-keep-exterior" : frame == 452 ? "moor-30-keep-east-walk"
                               : frame == 460 ? "moor-31-keep-rear-walk" : frame == 468 ? "moor-32-keep-great-hall"
                               : frame == 476 ? "moor-33-keep-cellar-stairs" : frame == 484 ? "moor-34-keep-storeroom"
                                                                                : nullptr;
            if (name) {
                renderer->screenshot(output / (std::string(name) + ".bmp"), width, height);
                captures.emplace_back(name);
            }
            if (options.capture_audio && (frame == 130 || frame == 162))
                renderer->screenshot(output / (frame == 130 ? "audio-torch-left.bmp" : "audio-torch-right.bmp"),
                                     width, height);
            return;
        }
        if (options.frontier) {
            static constexpr std::array views = {"frontier-00-overview", "frontier-01-exterior", "frontier-02-hall",
                                                "frontier-03-balcony", "frontier-04-lodge"};
            if (frame >= 4 && frame <= 52 && (frame - 4) % 12 == 0) {
                const std::string name = views[(frame - 4) / 12];
                renderer->screenshot(output / (name + ".bmp"), width, height);
                captures.push_back(name);
            }
            return;
        }
        if (!options.diagnostic)
            return;
        std::string name;
        if (options.structures) {
            switch (frame) {
            case 6:
                name = "structure-00-castle-stairs";
                break;
            case 50:
                name = "structure-01-climbing";
                break;
            case 95:
                name = "structure-02-upper-landing";
                break;
            case 160:
                name = "structure-03-upper-hall";
                break;
            case 196:
                name = "structure-04-healing-pulse";
                break;
            case 367:
                name = "structure-05-battlement";
                break;
            case 385:
                name = "structure-06-first-person-floor";
                break;
            case 418:
                name = "structure-07-watchtower";
                break;
            case 446:
                name = "structure-08-wayhouse";
                break;
            default:
                return;
            }
            renderer->screenshot(output / (name + ".bmp"), width, height);
            captures.push_back(name);
            return;
        }
        if (options.polish) {
            switch (frame) {
            case 6:
                name = "polish-00-menu";
                break;
            case 9:
                name = "polish-00b-controls";
                break;
            case 30:
                name = "polish-01-character-mana";
                break;
            case 49:
                name = "polish-02-first-person";
                break;
            case 73:
                name = "polish-03-console-tree";
                break;
            case 91:
                name = "polish-04-compact-large-ui";
                break;
            case 97:
                name = "polish-04b-compact-character";
                break;
            case 117:
                name = "polish-05-death";
                break;
            case 270:
                name = "polish-06-respawn";
                break;
            case 275:
                name = "polish-06b-atlas-drag";
                break;
            case 283:
                name = "polish-06c-tactical-map";
                break;
            case 296:
                name = "polish-07-large-screen";
                break;
            default:
                return;
            }
            renderer->screenshot(output / (name + ".bmp"), width, height);
            captures.push_back(name);
            return;
        }
        switch (frame) {
        case 6:
            name = "00-main-menu";
            break;
        case 30:
            name = "01-battle";
            break;
        case 60:
            name = "02-selected-unit";
            break;
        case 100:
            name = "03-possessed-unit";
            break;
        case 150:
            name = "04-free-flight";
            break;
        case 190:
            name = "05-crossings";
            break;
        case 222:
            name = "06-directional-diplomacy";
            break;
        case 255:
            name = "07-native-inspector";
            break;
        case 275:
            name = "08-compact";
            break;
        case 320:
            name = "09-context-restored";
            break;
        case 280:
            name = "10-compact-menu";
            break;
        case 335:
            name = "11-console";
            break;
        default:
            return;
        }
        renderer->screenshot(output / (name + ".bmp"), width, height);
        captures.push_back(name);
    }
    void report(int frames, double elapsed) {
        fs::create_directories(output);
        const auto &s = world->stats();
        const auto &render = renderer->stats();
        int swap_interval = 0;
        const auto &sound = audio->stats();
        const auto *rune_target = options.runes ? world->inspect(weapon_opponent) : nullptr;
        nlohmann::json j = {
            {"schema", 1},
            {"success",
             options.amenities ? captures.size() == amenity_previews.size() + 7
             : options.globe ? (captures.size() == 5 && antipode_in_view && antipode_edge_in_view)
             : options.movement ? (captures.size() == 6 && movement.walked && movement.on_floor &&
                                   movement.run_distance > 16 && movement.run_drift < .04)
             : options.classes ? (captures.size() == 23 && s.radiance_shots == 1 && s.heals == 1 && s.wards == 1 &&
                                   s.blade_contacts == 4 && s.sneak_openings == 1 && s.sneak_vanishes == 1 && s.judgments == 1)
             : options.runes ? (captures.size() == 5 && s.runes_placed == 1 && s.runes_triggered == 1 &&
                                 rune_target && rune_target->values.health() < rune_target->values.effective(Value::MaxHealth))
             : options.spooky ? captures.size() == 32 + static_cast<std::size_t>(spooky_prop("core:frontier_hall") != nullptr) +
                                                 (spooky_prop("core:watchtower") != nullptr) +
                                                 (spooky_prop("core:wayhouse") != nullptr)
             : options.weapons ? (captures.size() == 19 && s.blade_contacts == 1 &&
                                   s.bows_drawn == (options.capture_audio ? 2 : 1) &&
                                   s.siege_loads == 1 && s.shots == (options.capture_audio ? 4 : 3) && s.charged_shots == 1 &&
                                   s.wards == 1 && s.heals == 1 && s.timed_blocks == 1 && siege_minimum_rejected)
             : options.frontier ? captures.size() == 5
             : options.structures ? (captures.size() == 9 && structure_highest > 5 && s.heals > 0 &&
                                   structure_heal.key_seen && structure_heal.input_admitted &&
                                   structure_heal.intent_submitted && structure_heal.native_healed &&
                                   structure_heal.healing_link_seen && structure_heal.mana_after < structure_heal.mana_before)
             : options.polish
                 ? (captures.size() == 12 && picked_tree && console_read && respawned && qqq_requested &&
                    jumped_through_input && jump_landed && hud_jump_uncaptured && jump_height_gain > .8 &&
                    death_camera_held && respawn_view_restored && watch_view_restored && atlas_drag_followed &&
                    atlas_drag_released && tactical_map_opened && tactical_map_closed)
                 : !options.diagnostic || (captures.size() == 12 && restored && terrain_rollback && settings_roundtrip &&
                                           capture_input && s.lua_errors == 0)},
            {"polish_checks",
             {{"picked_tree_through_sdl", picked_tree},
              {"console_read_through_widget", console_read},
              {"respawned_at_base", respawned},
              {"death_camera_held_while_forward_pressed", death_camera_held},
              {"first_person_restored_after_respawn", respawn_view_restored},
              {"first_person_restored_after_watch", watch_view_restored},
              {"atlas_followed_held_drag", atlas_drag_followed},
              {"atlas_stopped_after_release", atlas_drag_released},
              {"tactical_map_opened", tactical_map_opened},
              {"tactical_map_closed", tactical_map_closed},
              {"qqq_quit_through_widget", qqq_requested},
              {"jumped_through_sdl", jumped_through_input},
              {"focused_hud_leaves_jump_uncaptured", hud_jump_uncaptured},
              {"jump_landed", jump_landed}}},
            {"jump_height_gain", jump_height_gain},
            {"movement_checks", {{"jumped", movement.jumped}, {"landed_on_bench", movement.landed},
                                 {"walked_on_bench", movement.walked}, {"left_edge", movement.left_edge},
                                 {"landed_on_floor_with_full_health", movement.on_floor},
                                 {"held_run_metres", movement.run_distance}, {"max_cross_track_metres", movement.run_drift}}},
            {"structure_height_gain", structure_highest},
            {"structure_heal",
             {{"input_source", "synthetic SDL ability key; no physical-device claim"},
              {"patient_ref", std::to_string(structure_heal.patient.ref)},
              {"keydown_queued", structure_heal.key_queued},
              {"keydown_received", structure_heal.key_seen},
              {"captured_at_event", structure_heal.key_captured},
              {"window_focused", structure_heal.window_focused},
              {"scripted_focus_admission", structure_heal.scripted_focus},
              {"input_admitted", structure_heal.input_admitted},
              {"native_intent_submitted", structure_heal.intent_submitted},
              {"native_recipient_healed", structure_heal.native_healed},
              {"heal_link_seen", structure_heal.healing_link_seen},
              {"heal_tick", structure_heal.heal_tick},
              {"recipient_health_before", structure_heal.health_before},
              {"recipient_health_after", structure_heal.health_after},
              {"mana_before", structure_heal.mana_before},
              {"mana_after", structure_heal.mana_after}}},
            {"queries",
             {{"structure_candidates", world->queries().structure_candidates},
              {"structure_narrow", world->queries().structure_narrow},
              {"projectile_structure_narrow", world->queries().projectile_structure_narrow},
              {"projectile_actor_narrow", world->queries().projectile_actor_narrow}}},
            {"mode", options.diagnostic                ? "deterministic-rendered-consumers"
                     : !options.profile_camera.empty() ? "real-time-moving-character-profile"
                     : options.seconds > 0             ? "real-time-populated-profile"
                                                       : "interactive-session"},
            {"scenario", options.profile_camera.empty() ? "populated-battle"
                                                        : "moving-possession-" + options.profile_camera},
            {"seed", terrain->seed()},
            {"map", terrain->recipe().id},
            {"catalog_fingerprint", catalog.fingerprint},
            {"enabled_packs", catalog.packs},
            {"resolution", {width, height}},
            {"detailed", settings.graphics.scene.scenery == Detail::High},
            {"vsync", runtime.swap_interval(&swap_interval) && swap_interval != 0},
            {"graphics", {{"preset", graphics_preset_names[static_cast<unsigned>(matching_preset(settings.graphics))]},
                          {"scene_resolution_percent", settings.graphics.scene.resolution_percent},
                          {"scene_resolution", {render.scene_width, render.scene_height}},
                          {"frame_limit", settings.graphics.frame_limit}, {"simplified_actors", render.simplified_actors},
                          {"precipitation_triangles", render.precipitation_triangles}}},
            {"window_icon_installed", window_icon_installed},
            {"geometry", terrain->space().flat() ? "flat" : terrain->space().spherical() ? "spherical" : "hyperbolic"},
            {"closed_ground", terrain->recipe().closed_ground},
            {"antipode_in_view", antipode_in_view},
            {"antipode_in_view_with_center_offscreen", antipode_edge_in_view},
            {"curvature_radius_m", terrain->space().flat() ? nlohmann::json(nullptr) : nlohmann::json(terrain->space().radius())},
            {"sectional_curvature_m2_inverse", terrain->space().curvature()},
            {"playable_radius_m", terrain->playable_radius()},
            {"ground_area_m2", terrain->ground_area()},
            {"terrain_samples", terrain->nodes().size()},
            {"timestep_s", limits::step},
            {"speed", world->combat_drill() ? settings.ai_test_speed : settings.speed},
            {"wall_duration_s", elapsed},
            {"simulated_duration_s", world->time()},
            {"frames", frames},
            {"dropped_catchup_steps", dropped_steps},
            {"clamped_wall_seconds", clamped_wall_seconds},
            {"frame_ms",
             {{"p50", percentile(frame_times, .5)},
              {"p95", percentile(frame_times, .95)},
              {"p99", percentile(frame_times, .99)}, {"max", percentile(frame_times, 1)}}},
            {"average_fps",
             frame_times.empty()
                 ? 0
                 : 1000 * frame_times.size() /
                       std::max(.001, std::accumulate(frame_times.begin(), frame_times.end(), 0.0))},
            {"render_submit_ms",
             {{"p50", percentile(render_times, .5)},
              {"p95", percentile(render_times, .95)},
              {"p99", percentile(render_times, .99)}}},
            {"motion_capture_ms",
             {{"p50", percentile(motion_capture_times, .5)}, {"p95", percentile(motion_capture_times, .95)}}},
            {"ui_cpu_ms", {{"p50", percentile(ui_times, .5)}, {"p95", percentile(ui_times, .95)}}},
            {"overlay_cpu_ms",
             {{"p50", percentile(overlay_times, .5)}, {"p95", percentile(overlay_times, .95)}}},
            {"swap_ms", {{"p50", percentile(swap_times, .5)}, {"p95", percentile(swap_times, .95)}}},
            {"audio_pump_cpu_ms",
             {{"p50", percentile(audio_times, .5)}, {"p95", percentile(audio_times, .95)}}},
            {"simulation_tick_ms",
             {{"p50", percentile(tick_times, .5)},
              {"p95", percentile(tick_times, .95)},
              {"p99", percentile(tick_times, .99)}, {"max", percentile(tick_times, 1)},
              {"over_50_ms", std::count_if(tick_times.begin(), tick_times.end(), [](double t) { return t > 50; })}}},
            {"gpu", render.gpu},
            {"opengl", render.version},
            {"gpu_time_ms",
             {{"p50", percentile(gpu_times, .5)},
              {"p95", percentile(gpu_times, .95)},
              {"samples", gpu_times.size()},
              {"scope", "Native scene only; asynchronous GL_TIME_ELAPSED, excludes UI and presentation."}}},
            {"peak_working_set_mib", memory_peak()},
            {"peak_actors", s.peak_actors},
            {"population_limit", world->population_limit},
            {"peak_projectiles", s.peak_projectiles},
            {"peak_effects", s.peak_effects},
            {"melee_attacks", s.melee},
            {"blade_contacts", s.blade_contacts},
            {"shield_blocks", s.shield_blocks},
            {"timed_blocks", s.timed_blocks},
            {"guard_breaks", s.guard_breaks},
            {"thrusts", s.thrusts},
            {"wards", s.wards},
            {"pulses", s.pulses},
            {"runes_placed", s.runes_placed},
            {"radiance_shots", s.radiance_shots},
            {"aegis_raises", s.aegis_raises},
            {"judgments", s.judgments},
            {"aegis_absorbed", s.aegis_absorbed},
            {"sneak_alerts", s.sneak_alerts},
            {"sneak_openings", s.sneak_openings},
            {"sneak_vanishes", s.sneak_vanishes},
            {"runes_triggered", s.runes_triggered},
            {"rune_fixture_ground_rise_m", rune_ground_rise},
            {"rune_fixture_target_health", rune_target ? rune_target->values.health() : 0.},
            {"charged_shots", s.charged_shots},
            {"siege_minimum_rejected", siege_minimum_rejected},
            {"bows_drawn", s.bows_drawn},
            {"siege_loads", s.siege_loads},
            {"projectile_shots", s.shots},
            {"projectile_hits", s.hits},
            {"rolling_stones", s.rolling_stones},
            {"stone_pushes", s.stone_pushes},
            {"stone_contacts", s.stone_contacts},
            {"heals", s.heals},
            {"retreats", s.retreats},
            {"scouting", {{"orders", s.scouting_orders}, {"arrivals", s.scouting_arrivals},
                          {"frontier_arrivals", s.frontier_arrivals}, {"flank_orders", s.flank_orders},
                          {"company_sorties", s.sorties}}},
            {"route_work", {{"slices", s.route_slices}, {"deferred_slices", s.route_yields},
                            {"completed_searches", s.route_completions}, {"peak_queue", s.peak_route_queue},
                            {"peak_edge_work", s.peak_route_edges}, {"peak_sweep_work", s.peak_route_sweep_work},
                            {"traffic_detours", s.traffic_detours}, {"stair_recoveries", s.stair_recoveries},
                            {"abandoned_pursuits", s.abandoned_pursuits}}},
            {"path_failures", s.path_failures},
            {"lua_calls", s.lua_calls},
            {"lua_errors", s.lua_errors},
            {"world_digest", std::to_string(world->digest())},
            {"renderer",
             {{"draw_calls", render.draw_calls},
              {"triangles", render.triangles},
              {"scenery_lod", {{"enabled", render.scenery_lod_enabled}, {"instances", render.scenery_lod_instances},
                               {"full_triangles", render.scenery_triangles_full},
                               {"submitted_triangles", render.scenery_triangles_submitted},
                               {"switches", render.scenery_lod_switches}}},
              {"mesh_count", render.models},
              {"buffers", render.buffers},
              {"textures", render.textures},
              {"terrain_rebases", render.terrain_rebases},
              {"terrain_uploads", render.terrain_uploads},
              {"terrain_camera_updates", render.terrain_camera_updates},
              {"gpu_terrain_rebase", render.gpu_terrain_rebase},
              {"terrain_rebase_note", render.terrain_rebase_note},
              {"mesh_bytes", render.mesh_bytes},
              {"mesh_indexing", {{"enabled", render.mesh_indexing_enabled},
                                  {"vertices", render.mesh_vertices}, {"indices", render.mesh_indices}}},
              {"instance_bytes", render.instance_bytes}}},
            {"audio",
             {{"device_open", sound.device},
              {"driver", sound.driver},
              {"generated_frames", sound.samples},
              {"played_events", sound.played},
              {"dropped_events", sound.dropped},
              {"peak_voices", sound.peak_voices},
              {"procedural_cues", sound.cues},
              {"active_sources", sound.active_sources},
              {"cache_bytes", sound.cached_bytes},
              {"music", {{"track", sound.music.track}, {"title", sound.music.title}, {"tracks", sound.music.tracks},
                         {"period_seconds", double(sound.music.period_frames) / audio_rate},
                         {"position_frames", sound.music.position_frames}, {"rendered_frames", sound.music.rendered_frames},
                         {"track_changes", sound.music.changes}, {"volume", settings.music}, {"error", sound.music.error}}},
              {"listened_to", false},
              {"error", sound.error}}},
            {"budget_drops",
             {{"actors", s.actor_overflow},
              {"projectiles", s.projectile_overflow},
              {"effects", s.effect_overflow},
              {"events", s.event_overflow},
              {"lua_plans", s.lua_budget_skips}}},
            {"captures", captures},
            {"context_recreation", restored},
            {"terrain_replacement_rollback", terrain_rollback},
            {"settings_roundtrip", settings_roundtrip},
            {"synthetic_ui_capture", capture_input}};
        j["adaptive_combat_ai"] = combat_session.report(*world);
        if (world->combat_drill())
            j["ai_test_cell"] = ai_test_cell_report(*world);
        const auto *arena = world->arena_match();
        if (arena) {
            const auto faction_id = [&](int team) -> nlohmann::json {
                return team < 0 ? nlohmann::json(nullptr) : nlohmann::json(catalog.factions[team].id);
            };
            j["arena"] = {{"mode", options.arena->name}, {"round", arena->round()}, {"draws", arena->draws()},
                {"ready", arena->ready()}, {"seconds_left", arena->seconds_left(s.ticks)},
                {"last_end", arena->last_end_name()}, {"last_winner", faction_id(arena->last_winner())},
                {"complete", arena->complete()}, {"winner", faction_id(arena->match_winner())}};
            j["arena"]["controls"] = nlohmann::json::array();
            for (const auto &control : arena->controls())
                j["arena"]["controls"].push_back({{"name", control.name}, {"owner", faction_id(control.owner)},
                    {"attacker", faction_id(control.attacker)}, {"contested", control.contested},
                    {"capture_seconds", control.progress * limits::step}, {"captures", control.captures}});
        }
        j["travel_learning"] = {{"progress_metres", s.objective_progress_metres},
            {"mount_time_saved_seconds", s.mount_time_saved}, {"progress_reward", s.travel_reward},
            {"mount_reward", s.mount_reward}, {"opportunity_cost", s.travel_cost}};
        j["neural_mounts"] = CombatSession::mount_report(*world);
        for (int i = 0; i < static_cast<int>(world->faction_count()); ++i)
            j["factions"].push_back({{"id", catalog.factions[i].id},
                                     {"alive", world->factions()[i].alive},
                                     {"kills", world->factions()[i].kills},
                                     {"spawned", world->factions()[i].spawned}});
        if (arena)
            for (unsigned i = 0; i < world->faction_count(); ++i) {
                j["factions"][i]["round_wins"] = arena->wins(i);
                j["factions"][i]["score"] = arena->score(i);
            }
        j["outposts"] = nlohmann::json::array();
        for (const auto &site : world->outposts())
            if (site.building->enabled)
                j["outposts"].push_back({{"name", site.name}, {"owner", site.owner}, {"guards", site.defenders},
                                          {"under_attack", site.under_attack}, {"indoor_posts", site.posts.size()}});
        const auto &cpu = s.cpu;
        if (options.seconds > 0) {
            std::vector<std::size_t> long_frames;
            for (std::size_t i = 0; i < frame_times.size(); ++i)
                if (frame_times[i] > 1000 * limits::step)
                    long_frames.push_back(i);
            j["long_frame_count"] = long_frames.size();
            const auto n = std::min<std::size_t>(12, long_frames.size());
            std::partial_sort(long_frames.begin(), long_frames.begin() + n, long_frames.end(),
                              [&](std::size_t a, std::size_t b) { return frame_times[a] > frame_times[b]; });
            j["longest_frames"] = nlohmann::json::array();
            auto sample = [](const auto &series, std::size_t index) -> nlohmann::json {
                return index < series.size() ? nlohmann::json(series[index]) : nlohmann::json(nullptr);
            };
            for (std::size_t i = 0; i < n; ++i) {
                const auto frame = long_frames[i];
                j["longest_frames"].push_back({{"frame", frame}, {"frame_ms", frame_times[frame]},
                                               {"simulation_ms", sample(frame_simulation_times, frame)},
                                               {"render_submit_ms", sample(render_times, frame)},
                                               {"overlay_ms", sample(overlay_times, frame)},
                                               {"swap_ms", sample(swap_times, frame)},
                                               {"audio_pump_ms", sample(audio_times, frame)}});
            }
        }
        auto timing = [enabled = cpu.enabled](const NativeTiming &t) {
            return nlohmann::json{
                {"calls", t.calls},
                {"microseconds", enabled ? nlohmann::json(t.microseconds) : nlohmann::json(nullptr)}};
        };
        j["native_cpu"] = {{"enabled", cpu.enabled},
                           {"timing_mode", cpu.enabled ? "attributed-cpu-timing" : "counters-only"},
                           {"note", "Cumulative counters stay active; disabled slice durations are null. "
                                    "Enabled nested slices overlap and exclude GPU time."},
                           {"planning", timing(cpu.planning)},
                           {"routing", timing(cpu.routing)},
                           {"graph_build", timing(cpu.graph_build)},
                           {"connectors", timing(cpu.connectors)},
                           {"search", timing(cpu.search)},
                           {"static_segments", timing(cpu.static_segments)},
                           {"bot_observe", timing(cpu.bot_observe)},
                           {"bot_self", timing(cpu.bot_self)},
                           {"bot_contacts", timing(cpu.bot_contacts)},
                           {"bot_contact_sight", timing(cpu.bot_contact_sight)},
                           {"bot_objects", timing(cpu.bot_objects)},
                           {"bot_projectiles", timing(cpu.bot_projectiles)},
                           {"bot_invoke", timing(cpu.bot_invoke)},
                           {"bot_push", timing(cpu.bot_push)},
                           {"bot_validate", timing(cpu.bot_validate)},
                           {"static_collision", timing(cpu.static_collision)},
                           {"body_collision", timing(cpu.body_collision)},
                           {"support_queries", timing(cpu.support_queries)},
                           {"support_admission", timing(cpu.support_admission)},
                           {"support_validation", timing(cpu.support_validation)},
                           {"movement", timing(cpu.movement)},
                           {"terrain_movement", timing(cpu.terrain_movement)},
                           {"structure_movement", timing(cpu.structure_movement)},
                           {"combat", timing(cpu.combat)},
                           {"adaptive_combat", timing(cpu.adaptive_combat)},
                           {"combat_contacts", timing(cpu.combat_contacts)},
                           {"combat_contact_sight", timing(cpu.combat_contact_sight)},
                           {"combat_sight_cache_hits", cpu.combat_sight_cache_hits},
                           {"combat_sight_prepare", timing(cpu.combat_sight_prepare)},
                           {"combat_sight_submit", timing(cpu.combat_sight_submit)},
                           {"combat_sight_read", timing(cpu.combat_sight_read)},
                           {"combat_environment", timing(cpu.combat_environment)},
                           {"combat_learner", timing(cpu.combat_learner)},
                           {"terrain_route_advice", timing(cpu.terrain_route_advice)},
                           {"terrain_route_cache_hits", cpu.terrain_route_cache_hits},
                           {"body_pairs", cpu.body_pairs},
                           {"actor_support_hits", cpu.actor_support_hits},
                           {"actor_support_misses", cpu.actor_support_misses},
                           {"terrain_nodes_reused", cpu.terrain_nodes_reused},
                           {"terrain_edges_reused", cpu.terrain_edges_reused}};
        if (!options.profile_camera.empty()) {
            const auto *actor = world->inspect(world->possessed());
            const bool qualified =
                actor && moving_profile.actor_path > .25 && moving_profile.camera_path > .25 &&
                moving_profile.moved_steps > 1 && moving_profile.scripted_frames > 1 &&
                moving_profile.camera_rotated_frames > 0 && moving_profile.possession_changes == 0 &&
                moving_profile.camera_mode_changed_frames == 0 &&
                (options.profile_camera == "first" || !moving_profile.clearance_times.empty());
            j["camera_profile"] = {
                {"requested_view", options.profile_camera},
                {"final_view", camera.first_person ? "first" : "third"},
                {"input_source",
                 "scripted camera-relative native PlayerIntent; no physical keyboard/controller claim"},
                {"script",
                 "forward 0.85, sinusoidal strafe <=0.16, continuous turning look; native simulation time"},
                {"qualified_motion", qualified},
                {"player_base", "core:swordsman"},
                {"player_faction", 0},
                {"god_requested_via_native_command", true},
                {"god_at_end", actor && world->god(actor->handle)},
                {"possessed_refs", moving_profile.refs},
                {"possessed_ref_at_end", actor ? std::to_string(actor->handle.ref) : "none"},
                {"possession_changes", moving_profile.possession_changes},
                {"start_simulation_s", moving_profile.start_time},
                {"simulated_duration_s", world->time() - moving_profile.start_time},
                {"native_steps_observed", moving_profile.native_steps},
                {"native_moving_steps", moving_profile.moved_steps},
                {"possessed_path_m", moving_profile.actor_path},
                {"camera_path_m", moving_profile.camera_path},
                {"camera_frames", moving_profile.camera_frames},
                {"camera_moved_frames", moving_profile.camera_moved_frames},
                {"camera_rotated_frames", moving_profile.camera_rotated_frames},
                {"camera_mode_changed_frames", moving_profile.camera_mode_changed_frames},
                {"scripted_intent_frames", moving_profile.scripted_frames},
                {"capture_or_pause_suppressed_frames", moving_profile.suppressed_frames},
                {"camera_clearance_calls", moving_profile.clearance_calls},
                {"camera_clearance_timing_samples", moving_profile.clearance_times.size()},
                {"camera_clearance_ms",
                 {{"p50", moving_profile.clearance_times.empty()
                              ? nlohmann::json(nullptr)
                              : nlohmann::json(percentile(moving_profile.clearance_times, .5))},
                  {"p95", moving_profile.clearance_times.empty()
                              ? nlohmann::json(nullptr)
                              : nlohmann::json(percentile(moving_profile.clearance_times, .95))}}},
                {"interpolation",
                 "MotionHistory observer with real accumulator alpha; native fixed step unchanged"}};
        }
        const auto &space = terrain->space();
        auto point = [&](h3::Vec p) {
            return nlohmann::json{{space.flat() ? "cartesian" : space.spherical() ? "sphere" : "hyperboloid",
                                   {p.t, p.x, p.y, p.z}},
                                  {"height", space.height(p)}};
        };
        auto surroundings = [&](h3::Vec from, h3::Vec goal) {
            const WorldObject *nearest = nullptr;
            double distance = 1e9;
            auto consider = [&](const WorldObject &object) {
                const double d = space.dist(from, object.position);
                if (d < distance) {
                    distance = d;
                    nearest = &object;
                }
            };
            for (const auto &object : world->objects())
                consider(object);
            for (const auto &fortress : world->fortresses())
                if (fortress.body.handle)
                    consider(fortress.body);
            if (!nearest)
                return nlohmann::json::object();
            const auto frame = space.frame(nearest->position, nearest->yaw);
            const auto a = space.log(nearest->position, from), b = space.log(nearest->position, goal);
            return nlohmann::json{
                {"base", nearest->base},
                {"name", nearest->name},
                {"distance", distance},
                {"from_local", {space.dot(a, frame.east), space.dot(a, frame.up), space.dot(a, frame.north)}},
                {"goal_local", {space.dot(b, frame.east), space.dot(b, frame.up), space.dot(b, frame.north)}}};
        };
        j["path_failure_details"] = nlohmann::json::array();
        for (const auto &failure : world->path_failure_details()) {
            auto search_points = [&](const std::vector<h3::Vec> &points) {
                auto result = nlohmann::json::array();
                for (const auto p : points)
                    result.push_back(point(p));
                return result;
            };
            j["path_failure_details"].push_back(
                {{"tick", failure.tick},
                 {"actor", std::to_string(failure.actor)},
                 {"reason", failure.reason},
                 {"radius", failure.radius},
                 {"component", failure.component},
                 {"from", point(failure.from)},
                 {"requested", point(failure.requested)},
                 {"admitted", point(failure.admitted)},
                 {"nearest_structure", surroundings(failure.from, failure.admitted)},
                 {"search",
                  {{"graph_nodes", failure.search.graph_nodes},
                   {"reached_nodes", failure.search.reached_nodes},
                   {"starts", search_points(failure.search.starts)},
                   {"finishes", search_points(failure.search.finishes)},
                   {"closest_reached", search_points(failure.search.closest_reached)}}}});
        }
        unsigned moving = 0, ordered = 0, blocked = 0, engaged = 0, failed = 0;
        j["blocked_actor_examples"] = nlohmann::json::array();
        for (const auto handle : world->actors()) {
            const auto *actor = world->inspect(handle);
            if (!actor)
                continue;
            moving += actor->values.velocity > .1;
            ordered += actor->moving;
            engaged += actor->state == ActorState::Melee || actor->state == ActorState::Firing ||
                       actor->state == ActorState::Healing || actor->state == ActorState::Bombarding;
            failed += actor->path_failed;
            if (actor->moving && actor->values.velocity < .05 && !actor->airborne) {
                ++blocked;
                if (j["blocked_actor_examples"].size() < 16)
                    j["blocked_actor_examples"].push_back(
                        {{"actor", std::to_string(handle.ref)},
                         {"base", actor->base},
                         {"faction", actor->faction},
                         {"route_nodes", actor->route.size()},
                         {"waypoint", actor->waypoint},
                         {"from", point(actor->position)},
                         {"goal", point(actor->move_goal)},
                         {"nearest_structure", surroundings(actor->position, actor->move_goal)}});
            }
        }
        j["actor_activity"] = {{"moving_at_end", moving},
                               {"movement_orders_at_end", ordered},
                               {"blocked_at_end", blocked},
                               {"engaged_at_end", engaged},
                               {"failed_route_at_end", failed}};
        std::ofstream report(output / "report.json");
        report << j.dump(2) << '\n';
        if (!report)
            throw std::runtime_error("Diagnostic report write failed");
        std::cout << j.dump(2) << '\n';
        if (!j.at("success").get<bool>())
            throw std::runtime_error("Rendered diagnostic acceptance incomplete");
    }
    static std::array<double, 4> audio_point(h3::Vec p) { return {p.t, p.x, p.y, p.z}; }
    void capture_audio_contacts() {
        if (audio_reference.size() >= 12000)
            return;
        for (const auto &event : world->events())
            if (!event.cue.empty() && (event.kind == Feedback::Stone || event.kind == Feedback::Impact ||
                event.kind == Feedback::Block || event.kind == Feedback::Scrape || event.kind == Feedback::Magic))
                audio_reference.push_back({{"kind", "contact"}, {"tick", world->stats().ticks},
                                           {"cue", event.cue}, {"point", audio_point(event.position)}});
    }
    void capture_audio_pose(double alpha) {
        if (audio_reference.size() >= 12000)
            return;
        nlohmann::json record{{"kind", "frame"}, {"tick", world->stats().ticks},
                              {"sample", audio->stats().samples}, {"alpha", alpha}};
        if (const auto *actor = world->inspect(world->possessed())) {
            record["actor"] = {{"feet", audio_point(actor->position)}, {"airborne", actor->airborne},
                               {"velocity", actor->values.velocity}, {"sprinting", actor->sprinting}, {"walk", actor->walk}};
        }
        auto shots = nlohmann::json::array();
        for (const auto &shot : world->projectiles())
            if (shot.siege)
                shots.push_back({{"id", shot.audio_id}, {"previous", audio_point(shot.previous)},
                                 {"current", audio_point(shot.position)}});
        record["stones"] = std::move(shots);
        audio_reference.push_back(std::move(record));
    }
    int run() {
        initialize();
        if (options.arena)
            arena_session.open(user, options.arena->id, options.arena->name);
        const ArenaSession::ConfigureCombat configure_round_combat =
            [&](std::optional<std::array<int, 2>> teams) { configure_combat_ai(teams); };
        const auto step_battle = [&] {
            if (pack_match && pack_match->complete()) return;
            if (arena_session.alternating())
                arena_session.step(*world, settings, combat_session, configure_round_combat);
            else
                world->step();
            if (pack_match) {
                pack_match->advance();
                if (audio) {
                    const auto view = pack_match->view();
                    audio->phase(view.complete ? "complete" : view.preparing ? "preparation" : "battle");
                    for (const auto &event : pack_match->notifications())
                        audio->emit_bound(pack_match->definition().id + ":" + event.kind, event.point, false,
                                          event.team < 0 || event.team == world->player_view_faction());
                }
            }
        };
        const auto arena_alternate = [&](ArenaAlternateAction action) -> ConsoleResult {
            if (action == ArenaAlternateAction::On) {
                if (auto error = arena_session.start_alternating(*world))
                    return {false, std::move(*error), {}};
            } else if (action == ArenaAlternateAction::Off) {
                arena_session.stop_alternating();
            }
            return {true, arena_session.alternation_status(), {}};
        };
        bool running = true, drag = false, pending_primary = false, pending_ability = false, pending_secondary = false;
        bool pad_was_connected = false, controller_aim = false;
        Handle input_owner;
        const auto sync_player_camera = [&] {
            if (hold_death_camera(camera, *world, input_owner)) return;
            ui.sync_spectator(*world);
            if (world->possessed() == input_owner) {
                if (const auto *actor = world->inspect(input_owner))
                    camera.set_mounted(actor->mount.phase != MountPhase::Foot);
                return;
            }
            if (world->combat_drill() && !world->possessed() && ui.selected == input_owner)
                ui.selected = {};
            controller_aim = false;
            pending_primary = pending_ability = pending_secondary = false;
            input_owner = world->possessed();
            if (const auto *actor = world->inspect(input_owner)) {
                ui.fallen = false;
                if ((!options.diagnostic || options.polish) && options.profile_camera.empty()) {
                    camera.focus(actor->position, 9);
                    camera.pitch = .33;
                    if (settings.character_first_person)
                        camera.toggle_first_person();
                } else if (!camera.first_person) {
                    camera.focus(actor->position, 9);
                    camera.pitch = .33;
                }
                camera.target = actor->position;
                if (!options.weapons)
                    camera.yaw = actor->yaw + std::numbers::pi;
                camera.set_mounted(actor->mount.phase != MountPhase::Foot);
            } else {
                camera.set_mounted(false);
                if (camera.first_person)
                    camera.toggle_first_person();
            }
        };
        double accumulator = 0;
        int frame = 0;
        const auto started = std::chrono::steady_clock::now();
        auto previous = started;
        bool repeat_fast_forward = false;
        while (running) {
            const auto arena_state = world->arena_match() && world->arena_match()->complete() ? "complete" :
                !ui.started ? "deployment" :
                ui.menu || ui.paused || console.open || runtime.feedback.open() ? "paused" : "running";
            if (!repeat_fast_forward)
                if (auto preset = arena_session.poll(*world, settings, combat_session, arena_state)) {
                    restart_arena(std::move(*preset), false);
                    input_owner = {};
                    accumulator = 0;
                    previous = std::chrono::steady_clock::now();
                }
            const auto now = std::chrono::steady_clock::now();
            const double raw = std::chrono::duration<double>(now - previous).count(),
                         delta = std::clamp(raw, 0.0, .1);
            previous = now;
            if (frame > 0 && frame_times.size() < 250000)
                frame_times.push_back(raw * 1000);
            clamped_wall_seconds += std::max(0.0, raw - .1);
            if (frame > 0)
                runtime.observe_frame(raw * 1000, world->stats().ticks, world->stats().last_tick_ms);
            input.begin_frame();
            stage(frame);
            if (options.travel_diagnostic)
                travel_diagnostic(frame);
            if (const auto *target = world->inspect(ui.player_target); target && !world->visible_to_player(*target))
                ui.player_target = {};
            if (const auto *selected = world->inspect(ui.selected); selected && !world->visible_to_player(*selected))
                ui.selected = {};
            const auto prior_selection = ui.selected, prior_target = ui.player_target;
            const bool was_paused = ui.paused, was_started = ui.started, was_blocking = (ui.blocking() || console.open);
            auto &io = ImGui::GetIO();
            std::vector<SDL_Event> frame_events;
            frame_events.reserve(32);
            SDL_Event polled;
            bool toggled_console = false, fast_forward = std::exchange(repeat_fast_forward, false);
            while (runtime.poll(polled)) {
                if (polled.type == SDL_EVENT_QUIT || polled.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    running = false;
                    break;
                }
                if (ui.started && input.fast_forward_requested(polled)) {
                    fast_forward = true;
                    break;
                }
                const auto route = runtime.route_event(polled, input);
                if (route != AppRuntime::EventRoute::Scene) {
                    if (route == AppRuntime::EventRoute::ConsoleToggle || route == AppRuntime::EventRoute::FeedbackToggle) {
                        toggled_console |= route == AppRuntime::EventRoute::ConsoleToggle;
                        chat.close();
                        input.clear();
                        world->player_intent({.cancelled = true});
                        drag = pending_primary = pending_ability = pending_secondary = false;
                    }
                    continue;
                }
                if (polled.type == SDL_EVENT_WINDOW_FOCUS_LOST)
                    chat.close();
                const bool can_chat = world->possessed() && !ui.blocking() && !console.open &&
                    (window_flags(window) & SDL_WINDOW_INPUT_FOCUS) != 0 && !io.WantTextInput;
                if (chat.shortcut(polled, input, can_chat)) {
                    input.clear();
                    world->player_intent({.cancelled = true});
                    drag = pending_primary = pending_ability = pending_secondary = false;
                    continue;
                }
                frame_events.push_back(polled);
            }
            if (!running)
                break;
            const auto *arena = world->arena_match();
            const auto prior_round = arena ? arena->round() : 0;
            const bool prior_complete = arena && arena->complete();
            const auto sync_round = [&] {
                if (!arena || (arena->round() == prior_round && arena->complete() == prior_complete))
                    return false;
                if (!world->possessed() && (ui.fallen || camera.first_person))
                    camera.focus(terrain->surface(h3::origin()), 52);
                ui.selected = world->possessed();
                ui.player_target = ui.spectated = {};
                ui.fallen = false;
                if (arena->complete()) {
                    ui.menu = true;
                    ui.menu_navigation.show(GameMenuPage::Root);
                }
                sync_player_camera();
                return true;
            };
            if (fast_forward) {
                input.clear();
                drag = pending_primary = pending_ability = pending_secondary = controller_aim = false;
                const auto previous_body = world->possessed();
                world->player_intent({.cancelled = true});
                std::optional<ArenaRestart> preset;
                running = runtime.fast_forward(input, *audio, *world, combat_session, [&] {
                    step_battle();
                    return !arena || !arena->complete();
                }, [&] {
                    preset = arena_session.poll(*world, settings, combat_session, "fast_forward");
                    return preset.has_value();
                });
                if (running) {
                    accumulator = 0.;
                    previous = std::chrono::steady_clock::now();
                    if (preset) {
                        restart_arena(std::move(*preset), true);
                        input_owner = {};
                        repeat_fast_forward = true;
                        continue;
                    }
                    motion.clear();
                    audio_scene.reset(*world);
                    if (!sync_round() && previous_body != world->possessed()) {
                        ui.selected = world->possessed();
                        ui.player_target = {};
                        ui.fallen = previous_body && !world->possessed();
                    }
                    sync_player_camera();
                }
                continue;
            }
            drawable_size(window, &width, &height);
            if (width < 1 || height < 1) {
                SDL_Delay(10);
                continue;
            }
            // Resolve this frame's hit testing, text focus and binding editor
            // before delivering any input to a native controller.
            const auto before_ui = std::chrono::steady_clock::now();
            runtime.icons.prepare(world->catalog());
            runtime.new_frame();
            configure_hud_scale(hud_viewport_scale(io.DisplaySize.x, io.DisplaySize.y, settings.ui_scale));
            const auto navigation = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
            if (ui.blocking() || console.open || ui.inspector)
                io.ConfigFlags |= navigation;
            else
                // Ordinary HUD buttons remain clickable without turning a
                // mouse-selected card into a permanent keyboard input sink.
                io.ConfigFlags &= ~navigation;
            ImGui::NewFrame();
            const auto previous_graphics = settings.graphics;
            const auto previous_curvature = settings.curvature;
            auto request =
                draw_ui(ui, *world, *renderer, *audio, camera, input, settings, runtime, width, height,
                        runtime.frame_readout_ms());
            const bool pack_result_in_hud = pack_match && !ui.menu && pack_match->complete();
            if (pack_match && !ui.menu) draw_pack_match_hud(runtime.content_ui(),*pack_match, *world, input);
            if (!options.pack_match_diagnostic.empty() && pack_result_rendered)
                request.return_to_title = true;
            if (world->combat_drill() && !ui.spectated && !ui.blocking() && !console.open && !ui.inspector &&
                (!ui.selected || ui.character_mode(*world))) {
                const auto model = settings.combat_ai_model;
                const bool selected_checkpoint = runtime.ai_test_checkpoint_model == model;
                auto use_checkpoint = selected_checkpoint;
                const auto drill = draw_ai_test_cell(runtime.content_ui(),*world, runtime.combat_models, model, use_checkpoint,
                                                    settings.show_fps, ui.character_mode(*world) &&
                                                    world->object(ui.player_target).has_value(),combat_session.training_log_status(),
                                                    !options.adaptive_combat.field_policy.empty());
                if (use_checkpoint != selected_checkpoint)
                    runtime.ai_test_checkpoint_model = use_checkpoint ? std::optional{model} : std::nullopt;
                if (drill.model) {
                    settings.combat_ai_model = *drill.model;
                    request.combat_ai_changed = request.save = true;
                }
                if (drill.setup)
                    world->set_combat_drill_setup(*drill.setup);
                if (drill.distractions)
                    world->set_combat_drill_distractions(*drill.distractions);
                if (drill.focus) {
                    world->release();
                    ui.selected = ui.player_target = {};
                    ui.fallen = false;
                    if (const auto *actor = world->inspect(*drill.focus)) {
                        if (options.adaptive_combat.field_policy.empty() ||
                            !frame_field_lane(camera, *world, *drill.focus)) {
                            camera.focus(actor->position, 12);
                            camera.pitch = .42;
                        }
                    } else {
                        camera.focus(terrain->surface(h3::origin()), 86);
                        camera.pitch = .88;
                    }
                }
            }
            if (arena && (request.combat_ai_changed || request.spawn_roster_changed || request.spawn_pauses))
                request.combat_ai_changed |= arena_session.cancel_alternation("Arena team settings changed.");
            if (request.spawn_pauses)
                for (unsigned team = 0; team < world->faction_count(); ++team)
                    world->set_team_spawn_paused(team, (*request.spawn_pauses)[team]);
            if (request.spawn_roster_changed)
                world->set_spawn_rosters(settings.spawn_rosters(catalog.factions));
            if (arena && (request.spawn_roster_changed || request.spawn_pauses)) {
                if (!was_started || !arena->ready())
                    world->refresh_arena_lineup();
            } else if (!ui.started && !request.rebuild && (request.spawn_roster_changed || request.spawn_pauses)) {
                request.rebuild = true;
                request.map = settings.map;
                request.seed = settings.seed;
            }
            if (settings.graphics != previous_graphics)
                runtime.set_presentation(settings.graphics, options.diagnostic || options.seconds > 0, options.no_vsync);
            chat.draw_content(runtime.content_ui(), *world, input, world->player_view_faction(), !ui.blocking() && !console.open && !runtime.feedback.open());
            const auto console_request = draw_console(ui, *world, settings, console,
                {.fixed_roster = arena != nullptr, .destinations = runtime.destinations,
                 .arena_alternate = arena ? std::function<ConsoleResult(ArenaAlternateAction)>(arena_alternate) : nullptr});
            request.quit |= console_request.quit;
            request.save |= console_request.save;
            if ((console_request.restart || request.restart) && !request.quit && !request.return_to_title) {
                ImGui::EndFrame();
                try {
                    settings.curvature = previous_curvature;
                    rebuild(settings.map, /*restart=*/true);
                    runtime.reset_scene_input();
                    input_owner = {};
                    drag = pending_primary = pending_ability = pending_secondary = controller_aim = false;
                    accumulator = 0;
                    audio->emit({"map-open", {}, .74f});
                } catch (const std::exception &error) {
                    ui.message = std::string("Match restart failed. ") + error.what();
                    if (console_request.restart) {
                        console.buffer.lines.back() = "ERROR: " + ui.message;
                        console.set_open(true);
                    }
                }
                previous = std::chrono::steady_clock::now();
                ++frame;
                continue;
            }
            const bool test_cell = world->combat_drill() != nullptr;
            const double speed = test_cell ? settings.ai_test_speed : settings.speed;
            // Keep enough fixed steps for a tenth of a real second at the selected speed.
            const auto step_limit = test_cell ? std::max(limits::max_catchup,
                static_cast<unsigned>(std::ceil(.1 * speed / limits::step))) : limits::max_catchup;
            const double backlog_limit = step_limit * limits::step;
            if (ui_times.size() < 250000)
                ui_times.push_back(
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before_ui)
                        .count());
            const bool window_focused = (window_flags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
            const bool scripted_focus = options.hidden && (!options.pack_match_diagnostic.empty() || options.polish || options.runes || options.classes ||
                                                            options.movement || options.structures || options.amenities);
            const bool focused = window_focused || scripted_focus;
            const bool block = camera.death_hold || ui.blocking() || console.open || toggled_console || input.binding() || !focused ||
                               chat.open() || runtime.feedback.open();
            const auto sampled_pad =
                runtime.gamepad.sample(options.diagnostic || block || io.WantCaptureKeyboard || io.WantTextInput,
                                       static_cast<bool>(world->possessed()), camera.free);
            const auto pad = options.diagnostic ? PadFrame{} : sampled_pad;
            ui.controller = options.amenities ? std::string{} : runtime.gamepad.name();
            auto pressed = [&](Action a) { return input.pressed(a) || pad.hit(a); };
            auto toggle_atlas = [&]() {
                if (!ui.started || ui.menu || console.open || (ui.blocking() && !ui.atlas) || io.WantTextInput)
                    return;
                ui.atlas = !ui.atlas;
                input.clear();
                PlayerIntent reset;
                reset.cancelled = true;
                world->player_intent(reset);
            };
            auto menu = [&]() {
                if (console.open)
                    console.set_open(false);
                else if (ui.atlas)
                    ui.atlas = false;
                else if (ui.maps || ui.diplomacy || ui.council || ui.help || ui.inspector)
                    ui.maps = ui.diplomacy = ui.council = ui.help = ui.inspector = false;
                else if (ui.menu && ui.menu_navigation.back()) {
                    // Escape returns through menu pages before resuming the session.
                } else if (ui.started) {
                    ui.menu = !ui.menu;
                    ui.menu_navigation.show(GameMenuPage::Root);
                }
                input.clear();
                PlayerIntent reset;
                reset.cancelled = true;
                world->player_intent(reset);
            };
            const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
            if (pad.hit(Action::Menu) && focused && !popup && !input.binding() && !toggled_console && !runtime.feedback.open())
                menu();
            if (pad.hit(Action::Atlas) && focused && !input.binding() && !toggled_console && !runtime.feedback.open())
                toggle_atlas();
            if (request.quit || request.return_to_title || !console_request.destination.empty()) {
                runtime.travel_request = console_request.destination;
                return_to_title = request.return_to_title || !runtime.travel_request.empty();
                running = false;
                if (options.polish)
                    qqq_requested =
                        !console.buffer.history.empty() && console.buffer.history.back() == "qqq";
            }
            bool mouse_look = false;
            for (const auto &event : frame_events) {
                const bool rebound = input.event(event, block || io.WantCaptureKeyboard || io.WantTextInput);
                if (options.structures && structure_heal.patient && event.type == SDL_EVENT_KEY_DOWN &&
                    event.key.scancode == input.binding(Action::Ability) && frame >= 190 && frame < 196) {
                    structure_heal.key_seen = true;
                    structure_heal.key_captured |= block || io.WantCaptureKeyboard || io.WantTextInput;
                    structure_heal.window_focused = window_focused;
                    structure_heal.scripted_focus = scripted_focus;
                    structure_heal.input_admitted |= input.pressed(Action::Ability);
                }
                if (rebound)
                    save_settings();
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && !input.binding() && !rebound &&
                    event.key.scancode == input.binding(Action::Menu) && event.key.scancode != SDL_SCANCODE_ESCAPE &&
                    !popup && !io.WantTextInput)
                    menu();
                if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && !input.binding() && !rebound &&
                    event.key.scancode == input.binding(Action::Atlas) && focused)
                    toggle_atlas();
                if (!popup && event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE &&
                    !event.key.repeat && !rebound) {
                    menu();
                    input.clear();
                    world->player_intent({});
                }
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_RIGHT &&
                    !block && !input.down(Action::HudCursor) && !io.WantCaptureMouse)
                    drag = true;
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT &&
                    !block && !input.down(Action::HudCursor) && !io.WantCaptureMouse && world->possessed())
                    pending_primary = true;
                if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_RIGHT)
                    drag = false;
                if (event.type == SDL_EVENT_MOUSE_MOTION && !ui.spectated && !block && !input.down(Action::HudCursor) && !io.WantCaptureMouse &&
                    (drag || (camera.first_person && world->possessed()))) {
                    camera.orbit(event.motion.xrel, event.motion.yrel, world->player_noclip(), settings.mouse_aim_sensitivity);
                    mouse_look |= event.motion.xrel != 0 || event.motion.yrel != 0;
                }
                if (event.type == SDL_EVENT_MOUSE_WHEEL && !ui.spectated && !block && !input.down(Action::HudCursor) && !io.WantCaptureMouse)
                    camera.zoom(event.wheel.y * .12, 5.);
                if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT &&
                    !io.WantCaptureMouse && !input.down(Action::HudCursor) && focused && (!block || console.open)) {
                    const double aspect = static_cast<double>(width) / height;
                    const auto close = obstructed_view(aspect);
                    const auto spectator = spectator_view(*world, ui.spectated, camera, settings.character_first_person,
                        aspect, &motion, console.open || ui.paused ? 1. : std::clamp(accumulator / limits::step, 0., 1.));
                    const auto selected = spectator
                        ? pick_object(*world, spectator->camera, event.button.x, event.button.y, io.DisplaySize.x,
                                      io.DisplaySize.y, spectator->hidden)
                        : pick(event.button.x, event.button.y, close ? *close : character_aim::view(camera,*world,aspect));
                    if (console.open) {
                        ui.selected = selected;
                        console.select_target(*world, selected);
                        if (selected) {
                            const auto object = world->object(selected);
                            ui.message = object->name + " | RefId " + format_ref_id(selected.ref);
                            console.focus = true;
                        }
                    } else if (world->possessed())
                        ui.player_target = selected;
                    else {
                        ui.selected = selected;
                        camera.follow = false;
                        ui.nav_length = -1;
                    }
                }
            }
            if (!block && !(ui.blocking() || console.open) && !io.WantCaptureKeyboard) {
                if (pressed(Action::Pause))
                    ui.paused = !ui.paused;
                if (pressed(Action::SelectNext))
                    select_next_unit(ui, *world, camera);
                if (pressed(Action::Possess))
                    toggle_possession(ui, *world, camera);
                if (pressed(Action::FirstPerson) && (world->possessed() || ui.spectated)) {
                    if (world->possessed()) {
                        if (camera.toggle_first_person())
                            settings.character_first_person = camera.first_person;
                    } else
                        settings.character_first_person = !settings.character_first_person;
                    request.save = true;
                }
                if (pressed(Action::Jump) && world->possessed() && !ui.paused)
                    world->jump(world->possessed());
                if (pressed(Action::Mount) && world->possessed() && !ui.paused)
                    world->queue_player_mount(world->possessed());
                if (pressed(Action::Activate) && world->possessed() && !ui.paused) {
                    if (!pack_match || !pack_match->interact(world->possessed()))
                        world->interact_amenity(world->possessed());
                }
                if (pressed(Action::Freecam) && !world->possessed() && !world->player_respawning()) {
                    ui.spectated = {};
                    ui.fallen = false;
                    camera.toggle_free(terrain->space(), static_cast<double>(width) / height);
                }
                if (pressed(Action::Overview) && !world->possessed() && !world->player_respawning()) {
                    ui.spectated = {};
                    ui.fallen = false;
                    camera.overview(terrain->surface(h3::origin()), terrain->space());
                }
                if (pressed(Action::Focus) && !ui.fallen) {
                    ui.spectated = {};
                    focus_battle(*world, camera);
                }
                if (!arena && pressed(Action::Maps))
                    ui.maps = true;
                if (!arena && pressed(Action::Diplomacy))
                    ui.diplomacy = true;
                if (pressed(Action::Council)) {
                    ui.council = !ui.council;
                    ui.inspector = false;
                }
                if (pressed(Action::Inspect)) {
                    ui.inspector = !ui.inspector;
                    ui.council = false;
                }
                if (pressed(Action::Help))
                    ui.help = true;
            }
            const bool interface_capture =
                ui.blocking() || console.open || toggled_console || input.binding() || chat.open() || runtime.feedback.open() ||
                io.WantCaptureKeyboard || io.WantTextInput;
            const bool captured = interface_capture || !focused;
            if (was_paused != ui.paused)
                audio->emit({ui.paused ? "battle-pause" : "battle-resume", {}, .7f});
            if (!was_started && ui.started)
                audio->emit({"map-open", {}, .65f});
            const bool menu_sound = ui.menu_navigation.sounds.play(*audio);
            if (!menu_sound && was_blocking != (ui.blocking() || console.open))
                audio->emit({(ui.blocking() || console.open) ? "menu-confirm" : "menu-back", {}, .68f});
            if ((ui.selected && ui.selected != prior_selection) || (ui.player_target && ui.player_target != prior_target))
                audio->emit({"unit-select", {}, .64f});
            if (!menu_sound && ((!ui.menu && ui.blocking()) || console.open) && io.NavActive && !io.WantTextInput &&
                (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow) ||
                 ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_RightArrow) ||
                 ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown) ||
                 ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight)))
                audio->emit({"menu-focus", {}, .55f});
            if (options.polish && frame == 16)
                hud_jump_uncaptured = !captured;
            if (captured) {
                input.clear();
                drag = false;
            }
            sync_player_camera();
            set_window_relative_mouse(window, !options.hidden && camera.first_person && world->possessed() &&
                                                       !captured && !ui.paused && !input.down(Action::HudCursor));
            if (captured || ui.paused) {
                pending_primary = false;
                pending_ability = false;
                pending_secondary = false;
            } else {
                pending_ability |= pressed(Action::Ability);
                pending_secondary |= pressed(Action::Secondary);
            }
            double x = captured ? 0 : input.down(Action::Right) - input.down(Action::Left) + pad.x,
                   z = captured ? 0 : input.down(Action::Forward) - input.down(Action::Back) + pad.forward;
            if (!captured && !ui.spectated) {
                camera.orbit(pad.look_x * delta * 230, pad.look_y * delta * 190, world->player_noclip(),
                             settings.controller_aim_sensitivity);
                camera.zoom(pad.zoom * delta, 5.);
            }
            bool scripted_motion = false;
            if (!options.profile_camera.empty()) {
                // A hidden profile has no window focus. Its generated intents
                // still respect UI capture, without enabling device input.
                if (interface_capture || (!focused && !options.hidden) || ui.paused)
                    ++moving_profile.suppressed_frames;
                else if (world->possessed()) {
                    // Continuous observation of native progress, including the
                    // accumulator remainder. No extra steps or position writes.
                    const double phase = world->time() - moving_profile.start_time +
                                         std::min(backlog_limit, accumulator + delta * speed);
                    x = .16 * std::sin(phase * .75);
                    z = .85;
                    camera.yaw = moving_profile.start_heading + std::numbers::pi + .24 * phase +
                                 .22 * std::sin(phase * .7);
                    camera.pitch = (camera.first_person ? .04 : .33) + .07 * std::sin(phase * .4);
                    scripted_motion = true;
                    ++moving_profile.scripted_frames;
                }
            }
            float mouse_x = 0, mouse_y = 0;
            const auto mouse = window_mouse(&mouse_x, &mouse_y);
            bool aim_secondary = false;
            PlayerIntent sampled_intent;
            const auto sample_heading = [&](const Actor &actor) {
                const double yaw = camera.yaw_at(terrain->space(), actor.position);
                sampled_intent.east = CameraRig::movement_east(yaw, x, z);
                sampled_intent.north = CameraRig::movement_north(yaw, x, z);
                sampled_intent.facing_yaw = options.weapons ? 0. : yaw + std::numbers::pi;
            };
            bool primary_held = false, ability_held = false, secondary_held = false;
            const bool pad_disconnected = pad_was_connected && !pad.connected;
            pad_was_connected = pad.connected;
            if (const auto *controlled = world->inspect(world->possessed())) {
                if (options.weapons) {
                    x = z = 0;
                    if (options.capture_audio && frame >= 344 && frame < 404)
                        z = .91;
                    camera.yaw = frame >= 51 && frame < 57 ? .8 : std::numbers::pi;
                    // The fixture submits a level strike and a level timed guard.
                    camera.pitch = frame < 51 || (frame >= 322 && frame <= 332) ? 0. :
                                   frame >= 51 && frame < 57 ? .15 : frame >= 112 && frame <= 156 ? -.64 :
                                   frame >= 157 && frame < 190 ? .16 : .045;
                }
                if (options.diagnostic && !options.polish && !options.structures && !options.weapons && !options.runes &&
                    !options.classes && !options.movement && !options.amenities && !captured &&
                    frame >= 70 && frame < 120) {
                    x = 1;
                    z = .2;
                }
                primary_held = options.weapons ? (frame == 23 || (frame >= 78 && frame <= 105) ||
                               (frame >= 133 && frame <= 154) || (frame >= 159 && frame <= 167) ||
                               (frame >= 212 && frame <= 244) || frame == 283)
                               : options.profile_camera.empty() && !captured && !input.down(Action::HudCursor) && !io.WantCaptureMouse &&
                                     (mouse & SDL_BUTTON_LMASK);
                ability_held = options.profile_camera.empty() && !captured &&
                               (input.down(Action::Ability) || pad.down[static_cast<unsigned>(Action::Ability)]);
                const bool primary = primary_held || (!options.weapons && options.profile_camera.empty() &&
                                                      !captured && !input.down(Action::HudCursor) && !io.WantCaptureMouse && pending_primary);
                const bool ability = ability_held || (options.profile_camera.empty() && !captured && pending_ability);
                if (options.structures && structure_heal.patient && frame >= 190 && frame < 196)
                    structure_heal.intent_submitted |= ability;
                const bool movement_audio_sprint = options.weapons && options.capture_audio &&
                                                   frame >= 364 && frame < 384;
                const bool sprint = movement_audio_sprint || (!captured && (input.down(Action::Sprint) ||
                                                     pad.down[static_cast<unsigned>(Action::Sprint)]));
                const auto &unit = catalog.units.at(controlled->base);
                const auto style = weapon_style(unit, catalog.attacks.at(unit.attack));
                const bool mouse_uses_secondary = unit.has(Capability::Shield) || unit.has(Capability::Rune) ||
                                                  style == WeaponStyle::Bow;
                secondary_held = !captured && !ui.paused && options.profile_camera.empty() &&
                                 ((mouse_uses_secondary && !input.down(Action::HudCursor) && !io.WantCaptureMouse && (mouse & SDL_BUTTON_RMASK)) ||
                                  input.down(Action::Secondary) || pad.down[static_cast<unsigned>(Action::Secondary)]);
                aim_secondary = secondary_held || (!captured && !ui.paused && options.profile_camera.empty() && pending_secondary);
                if (options.weapons)
                    aim_secondary = (frame >= 43 && frame <= 51) || (frame >= 81 && frame <= 105) ||
                                    frame == 278 || (frame >= 322 && frame <= 332);
                const double pitch = options.weapons && (frame < 112 || frame >= 190) ? 0. :
                                     camera.aim_elevation(style == WeaponStyle::Siege);
                sampled_intent = {0, 0, primary, ability, ui.player_target, 0, true, pitch, sprint,
                                  aim_secondary, !options.weapons &&
                                  ((captured && !scripted_motion) || ui.paused ||
                                   (pad_disconnected && !scripted_motion && !primary_held && !ability_held))};
                sample_heading(*controlled);
                if (!options.weapons) sampled_intent.blade_parallax = character_aim::parallax(camera,*world);
                if (!pad.connected || sampled_intent.cancelled || mouse_look || primary ||
                    input.down(Action::Ability) || input.pressed(Action::Ability) ||
                    input.down(Action::Secondary) || input.pressed(Action::Secondary) ||
                    (mouse_uses_secondary && !io.WantCaptureMouse && (mouse & SDL_BUTTON_RMASK)))
                    controller_aim = false;
                else if (pad.aiming())
                    controller_aim = true;
                sampled_intent.controller_aim = controller_aim;
                sampled_intent.swim_vertical = !captured && !ui.paused && options.profile_camera.empty()
                    ? double(input.down(Action::Jump) || pad.down[static_cast<unsigned>(Action::Jump)]) -
                      double(input.down(Action::Descend)) : 0.;
                sampled_intent.extra_ability_taps = !captured && !ui.paused && options.profile_camera.empty()
                    ? class_ability_taps(input, pad) : 0;
                world->player_intent(sampled_intent);
                sampled_intent.extra_ability_taps = 0;
            } else if (!captured && !ui.fallen && !ui.spectated) {
                const double turn = (input.down(Action::OrbitRight) - input.down(Action::OrbitLeft)) * delta;
                if (camera.free) {
                    fly_camera(camera, terrain->space(), input, pad, 22 * delta);
                    camera.look(turn, 0);
                } else {
                    if (x || z) {
                        const bool fast = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                        const double step = (fast ? 42 : 22) * delta / std::max(1., std::hypot(x, z));
                        camera.move(terrain->space(), x * step, 0, z * step);
                        camera.track(terrain->space(), terrain->surface(camera.target));
                    }
                    camera.yaw += turn;
                }
            }
            const auto prior_possession = world->possessed();
            const auto *prior_actor = world->inspect(prior_possession);
            const auto prior_position = prior_actor ? prior_actor->position : camera.target;
            runtime.team_chat.advance(*world);
            const auto before_simulation = std::chrono::steady_clock::now();
            if (!ui.paused && !ui.menu && !console.open && !runtime.feedback.open() &&
                (!arena || arena->ready())) {
                accumulator += options.diagnostic || !options.pack_match_diagnostic.empty() ? limits::step : delta * speed;
                if (accumulator > backlog_limit) {
                    dropped_steps += static_cast<std::uint64_t>((accumulator - backlog_limit) / limits::step);
                    accumulator = backlog_limit;
                }
                unsigned steps = 0;
                const FrameStepBudget frame_budget(before_simulation);
                while (accumulator + 1e-12 >= limits::step && steps < step_limit) {
                    // Draw between expensive steps even when the selected
                    // speed has accumulated a full catch-up queue.
                    if (!options.diagnostic && frame_budget.should_yield(steps))
                        break;
                    ++steps;
                    const auto before_motion = std::chrono::steady_clock::now();
                    motion.begin_step(*world);
                    const auto after_motion = std::chrono::steady_clock::now();
                    const auto profile_actor = options.profile_camera.empty() ? Handle{} : world->possessed();
                    const auto *profile_body = profile_actor ? world->inspect(profile_actor) : nullptr;
                    const auto profile_position = profile_body ? profile_body->position : h3::origin();
                    step_battle();
                    observe_profile_step(profile_actor, profile_position);
                    if (options.structures && structure_heal.patient && !structure_heal.native_healed &&
                        world->stats().heals > structure_heal.heals_before) {
                        const auto *patient = world->inspect(structure_heal.patient);
                        const auto *healer = world->inspect(diagnostic_player);
                        if (patient && healer && healer->target == structure_heal.patient &&
                            patient->values.health() > structure_heal.health_before) {
                            structure_heal.health_after = patient->values.health();
                            structure_heal.mana_after = healer->values.mana();
                            structure_heal.native_healed = true;
                            structure_heal.heal_tick = world->stats().ticks;
                            structure_heal.healing_link_seen = !world->healing_links().empty();
                        }
                    }
                    const auto before_capture = std::chrono::steady_clock::now();
                    motion.end_step(*world);
                    const auto after_capture = std::chrono::steady_clock::now();
                    if (motion_capture_times.size() < 250000)
                        motion_capture_times.push_back(
                            std::chrono::duration<double, std::milli>((after_motion - before_motion) +
                                                                      (after_capture - before_capture))
                                .count());
                    if (!options.weapons && input_owner && world->possessed() == input_owner &&
                        (pending_primary || pending_ability || pending_secondary)) {
                        // A sub-tick tap supplies one simulation step of intent, even during catch-up.
                        sampled_intent.primary = primary_held;
                        sampled_intent.ability = ability_held;
                        sampled_intent.secondary = secondary_held;
                        if (const auto *actor = world->inspect(input_owner)) {
                            sample_heading(*actor);
                            world->player_intent(sampled_intent);
                        }
                    }
                    pending_primary = pending_ability = pending_secondary = false;
                    audio_scene.step(*audio, *world, motion,
                                     spectator_listener(*world, ui.spectated,
                                         camera.view(terrain->space(), static_cast<double>(width) / height)));
                    audio->events(world->events());
                    audio->sounds(world->sounds());
                    world->clear_sounds();
                    if (options.capture_audio)
                        capture_audio_contacts();
                    accumulator -= limits::step;
                    if (tick_times.size() < 250000)
                        tick_times.push_back(world->stats().last_tick_ms);
                    if (arena && !arena->ready()) {
                        accumulator = 0;
                        break;
                    }
                }
            } else {
                accumulator = 0;
                motion.clear();
            }
            if (options.seconds > 0 && frame_simulation_times.size() < 250000)
                frame_simulation_times.push_back(std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - before_simulation).count());
            const double render_alpha = ui.paused || ui.menu || console.open || runtime.feedback.open() ? 1.0
                                        : options.diagnostic
                                            ? .5
                                            : std::clamp(accumulator / limits::step, 0.0, 1.0);
            const bool round_restarted = sync_round();
            if (prior_possession && !world->possessed() && !round_restarted) {
                ui.selected = {};
                ui.player_target = {};
                ui.fallen = true;
                ui.message = world->player_respawning()
                                 ? (!terrain->recipe().generate_scenery ? "You have fallen. Respawn in 5 seconds."
                                    : ui.deployment_label ? "You have fallen. Returning to the practice entrance in 5 seconds."
                                                          : "You have fallen. Returning to your castle in 5 seconds.")
                                 : arena ? "You're out of lives for this round."
                                 : "Your controlled unit has fallen. Select a unit or start character mode "
                                   "from the menu.";
                const auto &space = terrain->space();
                camera.track(space, space.offset(prior_position, 0, .65, 0));
                camera.focus(camera.target, 8);
                camera.pitch = .47;
                const double aspect = static_cast<double>(width) / height;
                const auto clearance = [&](const CameraRig &rig) {
                    return world->camera_clearance(rig.target, rig.view(space, aspect).position);
                };
                double best = clearance(camera);
                if (best < 3.5) {
                    auto trial = camera;
                    const double yaw = camera.yaw;
                    trial.pitch = .62;
                    for (const double turn : {0., .9, -.9, 1.8, -1.8, std::numbers::pi}) {
                        trial.yaw = yaw + turn;
                        const double room = clearance(trial);
                        if (room > best) {
                            best = room;
                            camera = trial;
                        }
                    }
                }
            }
            if (!prior_possession && world->possessed()) {
                sync_player_camera();
                ui.selected = world->possessed();
                ui.player_target = {};
                ui.message = !terrain->recipe().generate_scenery ? "You have respawned."
                           : ui.deployment_label ? "You have returned to the practice entrance."
                                                 : "You have returned to your castle.";
            }
            if (auto *a = world->inspect(world->possessed()); a && !camera.death_hold) {
                camera.set_mounted(a->mount.phase != MountPhase::Foot);
                ui.fallen = false;
                if (!console.open && !ui.inspector)
                    ui.selected = a->handle;
                if (!console.open) {
                    const auto pose = motion.pose(*world, a->handle, render_alpha);
                    const auto &space = terrain->space();
                    const auto feet = pose ? pose->position : a->position;
                    const auto &unit = catalog.units.at(a->base);
                    const double crouch = unit.has(Capability::Sneak)
                        ? motion.art(*world, *a, WeaponStyle::Blade, feet, render_alpha).crouch : 0;
                    const double height = camera.first_person ? CameraRig::eye_height : CameraRig::orbit_height;
                    const double art_time = world->time() - (1 - render_alpha) * limits::step;
                    camera.track(space, activity_camera_target(space, *a, feet, height - sneak_crouch * crouch,
                                                              art_time, camera.first_person), true);
                }
            } else if (camera.follow)
                if (auto *a = world->inspect(ui.selected)) {
                    const auto pose = motion.pose(*world, a->handle, render_alpha);
                    camera.track(terrain->space(), pose ? pose->position : a->position);
                }
            const auto *aiming_actor = world->inspect(world->possessed());
            const bool zooming = aim_secondary && aiming_actor && aiming_actor->weapon.phase == WeaponPhase::Draw;
            camera.aim_zoom += ((zooming ? 1. : 0.) - camera.aim_zoom) *
                               (1 - std::exp(-16 * (options.diagnostic ? limits::step : delta)));
            camera.collision_distance = 1000;
            if ((world->possessed() || ui.fallen) && !world->player_noclip() && !console.open &&
                !camera.first_person && !camera.free) {
                const auto desired = camera.view(terrain->space(), static_cast<double>(width) / height);
                if (options.profile_camera.empty())
                    camera.collision_distance = world->camera_clearance(camera.target, desired.position);
                else {
                    const auto before_clearance = std::chrono::steady_clock::now();
                    camera.collision_distance = world->camera_clearance(camera.target, desired.position);
                    ++moving_profile.clearance_calls;
                    if (moving_profile.clearance_times.size() < 250000)
                        moving_profile.clearance_times.push_back(
                            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                      before_clearance)
                                .count());
                }
            }
            for (int guard = 0; !world->possessed() && !world->player_noclip() && guard < 4; ++guard) {
                const auto eye = camera.view(terrain->space(), static_cast<double>(width) / height);
                if (terrain->underground(eye.position) || terrain->ground_hole(eye.position))
                    break;
                if (!camera.keep_above(terrain->space(), terrain->height(eye.position) + .4,
                                       static_cast<double>(width) / height))
                    break;
            }
            const double aspect = static_cast<double>(width) / height;
            const auto close_view = obstructed_view(aspect);
            ui.sync_spectator(*world);
            const auto spectator = spectator_view(*world, ui.spectated, camera, settings.character_first_person,
                                                   aspect, &motion, render_alpha);
            const auto body_view = spectator ? spectator->camera : close_view ? *close_view :
                                                                              character_aim::view(camera,*world,aspect);
            if (options.structures && frame == 160) {
                const auto &space = terrain->space();
                const auto eye = space.fermi(body_view.position), pivot = space.fermi(camera.target);
                std::cout << "upper hall camera: clearance " << camera.collision_distance
                          << ", eye " << eye[0] << ' ' << eye[1] << ' ' << eye[2]
                          << ", pivot " << pivot[0] << ' ' << pivot[1] << ' ' << pivot[2]
                          << ", eye fallback " << close_view.has_value() << '\n';
            }
            const auto view = diagnostic_view(frame, body_view);
            const bool observing_shot = !same_point(body_view.position, view.position);
            observe_profile_camera(view);
            renderer->set_weather(settings.weather);
            const bool eye_view = !observing_shot &&
                (spectator ? spectator->first_person : camera.first_person || close_view.has_value());
            const auto hidden = spectator ? spectator->hidden :
                eye_view || camera.collision_distance < 3.0 ? world->possessed() : Handle{};
            renderer->draw(*world, view, width, height, settings.graphics.scene,
                           observing_shot ? Handle{} : hidden,
                           &motion, render_alpha, eye_view);
            if (render_times.size() < 250000)
                render_times.push_back(renderer->stats().submit_ms);
            if (renderer->stats().gpu_samples != gpu_sample) {
                gpu_sample = renderer->stats().gpu_samples;
                if (gpu_sample && gpu_times.size() < 250000)
                    gpu_times.push_back(renderer->stats().gpu_ms);
            }
            const auto before_overlay = std::chrono::steady_clock::now();
            draw_world_overlays(ui, *world, view, runtime.icons, settings, console.open, &motion,
                                render_alpha, -1, &input, true, spectator && !observing_shot ? &*spectator : nullptr, {}, &runtime);
            ImGui::Render();
            if (!options.spooky || frame < 440) {
                runtime.draw_content_ui(); ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            }
            runtime.draw_feedback(terrain->recipe().name, settings.ui_scale, [&] {
                auto data = feedback_settings(settings, input);
                data["battle"] = feedback_battle(*world, view, renderer->stats(), audio->stats(), ui.selected);
                data["view"] = {{"frame", frame}, {"average_frame_ms", runtime.frame_readout_ms()}, {"paused", ui.paused},
                                {"menu", ui.menu}, {"atlas", ui.atlas}, {"inspector", ui.inspector},
                                {"first_person", eye_view}, {"camera_free", camera.free && !spectator},
                                {"camera_clearance_m", camera.collision_distance}, {"dropped_steps", dropped_steps}};
                data["view"]["message"] = ui.message;
                if (!world->errors().empty())
                    data["recent_signal"] = world->errors().back();
                return data;
            });
            if (options.travel_diagnostic && !travel_hold_frame &&
                (frame == 4 || frame == 11 || frame == 13 || frame == 20 || frame == 27))
                Renderer::screenshot(output / ("feedback-" + std::to_string(frame) + ".bmp"), width, height);
            if (overlay_times.size() < 250000)
                overlay_times.push_back(std::chrono::duration<double, std::milli>(
                                            std::chrono::steady_clock::now() - before_overlay)
                                            .count());
            capture(frame);
            if (!options.pack_match_diagnostic.empty() && pack_result_in_hud && !pack_result_rendered) {
                renderer->screenshot(output / "match-complete.bmp", width, height);
                pack_result_rendered = true;
            }
            const double elapsed =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            const bool stop = (options.frames > 0 && frame + 1 >= options.frames) ||
                              (options.diagnostic && frame + 1 >=
                               (options.weapons ? (options.capture_audio ? 478 : 336) :
                                options.spooky ? 490 :
                                options.amenities ? static_cast<int>(amenity_previews.size()) * amenity_preview_frames :
                                options.globe ? 48 : options.runes ? 100 : options.classes ? 488 : options.movement ? 248 :
                                options.frontier ? 60 : options.structures ? 480 : 360)) ||
                              (options.seconds > 0 && elapsed >= options.seconds);
            if (stop && !options.diagnostic)
                renderer->screenshot(output / "battlefield.bmp", width, height);
            const auto before_swap = std::chrono::steady_clock::now();
            runtime.swap();
            const auto before_audio = std::chrono::steady_clock::now();
            if (swap_times.size() < 250000)
                swap_times.push_back(
                    std::chrono::duration<double, std::milli>(before_audio - before_swap).count());
            audio->master = settings.master;
            audio->effects = settings.effects;
            audio->ambience = settings.ambience;
            audio->music = settings.music;
            audio->muted = settings.mute;
            audio->sounds(world->sounds());
            world->clear_sounds();
            const bool suspended = ui.paused || ui.menu || console.open || runtime.feedback.open();
            if (options.capture_audio)
                capture_audio_pose(render_alpha);
            const auto sources = audio_scene.sources(*audio, *world, motion, view, render_alpha, suspended);
            const unsigned fixed_audio = options.capture_audio && options.diagnostic ? audio_rate / 30 : 0;
            audio->pump(*world, view, sources, fixed_audio);
            if (audio_times.size() < 250000)
                audio_times.push_back(
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before_audio)
                        .count());
            if (request.rebuild) {
                if (request.seed)
                    settings.seed = request.seed;
                try {
                    rebuild(request.map);
                    audio->emit({"map-open", {}, .74f});
                    request.save = true;
                } catch (const std::exception &error) {
                    settings.curvature = previous_curvature;
                    settings.seed = static_cast<int>(terrain->seed());
                    ui.message = std::string("Battlefield rebuild rejected: ") + error.what();
                }
            }
            if (request.combat_ai_changed)
                configure_combat_ai();
            if (request.save)
                save_settings();
            combat_session.checkpoint(*world,suspended);
            if (!std::exchange(travel_hold_frame, false))
                ++frame;
            if (stop)
                running = false;
            if (running && fixed_audio)
                std::this_thread::sleep_until(now + std::chrono::microseconds(33333));
        }
        arena_session.cancel_alternation("Arena closed.");
        combat_session.finish();
        arena_session.publish(*world, settings, combat_session, "closed");
        runtime.team_chat.finish();
        save_settings();
        if (options.capture_audio) {
            audio->write_capture(output);
            std::ofstream receipt(output / "audio-native-positions.json");
            receipt << audio_reference.dump(2) << '\n';
            if (!receipt)
                throw std::runtime_error("Native audio position trace write failed");
        }
        if (options.travel_diagnostic) {
            const auto inbox = user / "feedback-inbox";
            unsigned count = 0;
            bool bug = false, suggestion = false;
            if (fs::is_directory(inbox))
                for (const auto &item : fs::directory_iterator(inbox))
                    if (item.is_directory() && fs::is_regular_file(item.path() / "report.json")) {
                        ++count;
                        std::ifstream manifest(item.path() / "report.json");
                        const auto saved = nlohmann::json::parse(manifest);
                        if (saved.at("type") == "bug")
                            bug = saved.at("details") == "Testing Room feedback smoke · the first capture." &&
                                  fs::is_regular_file(item.path() / "screenshot.png") &&
                                  fs::is_regular_file(item.path() / "diagnostics.json");
                        else if (saved.at("type") == "suggestion")
                            suggestion = saved.at("details") == "A suggestion with attachment defaults." &&
                                         !fs::exists(item.path() / "screenshot.png") &&
                                         !fs::exists(item.path() / "diagnostics.json");
                    }
            if (count != 2 || !bug || !suggestion || (has_window_thread() && stalled_window_pumps < 2))
                throw std::runtime_error("Travel diagnostic did not verify report spelling, attachments, or the window pump.");
            std::ofstream receipt(output / "travel-checks.json");
            receipt << nlohmann::json{{"title_console_travel", true}, {"testing_room_targets", true}, {"saved_reports", count},
                                     {"testing_room_console_restart", true},
                                     {"testing_room_dummy_models", true}, {"native_cleric_heal", true},
                                     {"feedback_spelling_and_undo", true},
                                     {"walkable_drop_platforms", 3},
                                     {"window_pumps_while_worker_stalled", stalled_window_pumps},
                                     {"window_thread_id", window_thread_id()}, {"game_thread_id", SDL_GetCurrentThreadID()}}.dump(2);
        }
        report(frame, std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
        return 0;
    }
};

static int run_client(Options config) {
    const auto configure_chat = [&](AppRuntime &runtime) {
        if (config.team_chat_model.empty()) {
            if (const auto *manifest = SDL_getenv("CURVED_TEAM_CHAT_MODEL"); manifest && *manifest)
                config.team_chat_model = fs::path(reinterpret_cast<const char8_t *>(manifest));
            else if (const auto local = fs::current_path() / "out/team-chat/game-model/model.json";
                     !(config.diagnostic || config.frames || config.seconds) &&
                         fs::is_regular_file(filesystem_io_path(local)))
                config.team_chat_model = local;
        }
        runtime.team_chat.configure(config.team_chat_model);
    };
    const bool bounded = config.diagnostic || config.frames || config.seconds;
    if (bounded && config.start_session.empty()) {
        AppRuntime runtime;
        configure_chat(runtime);
        Application app(std::move(config), runtime);
        return app.run();
    }
    const char *base_path = SDL_GetBasePath();
    if (!base_path)
        throw std::runtime_error(SDL_GetError());
    const fs::path base(reinterpret_cast<const char8_t *>(base_path));
    const auto assets = config.assets.empty() ? base / "assets" : fs::absolute(config.assets);
    const auto user = config.user.empty() ? base / "user" : fs::absolute(config.user);
    const auto output = config.output.empty() ? base / "diagnostics" : fs::absolute(config.output);
    if (config.training_regimen_episodes)
        return run_training_episodes(assets, user, output, static_cast<unsigned>(config.training_regimen_episodes),config.training_options);
    if (config.ai_test_seconds)
        return simulate_ai_test_cell(assets, user, output, config.adaptive_combat, config.ai_test, config.ai_test_seconds);
    if (config.valley_atlas) {
        valley::write_atlas(valley::Battlefield{}, output / "rimegate-valley.svg");
        return 0;
    }
    if (config.gulch_diagnostic) {
        gulch::capture_diagnostic(assets, output, config.width ? std::clamp(config.width, 960, 3840) : 1440,
                                  config.height ? std::clamp(config.height, 640, 2160) : 900, config.hud_only);
        return 0;
    }
#ifdef CURVED_HAS_KILNWATER
    if (config.start_session == "kilnwater:narrows" && config.seconds > 0 && !config.diagnostic && !config.frames) {
        kilnwater::profile_match(assets, user, output / "kilnwater", config.seconds,
                                 config.width ? std::clamp(config.width, 960, 3840) : 1440,
                                 config.height ? std::clamp(config.height, 640, 2160) : 900, config.adaptive_combat);
        return 0;
    }
#endif
    const bool fieldgulch = config.start_session == fieldgulch_id || config.start_session == "fieldgulch";
    if ((config.start_session == "gulch:timberline" || fieldgulch) && config.seconds > 0 && !config.diagnostic && !config.frames) {
        gulch::profile_match(assets, user, output / "gulch", config.seconds,
                            config.width ? std::clamp(config.width, 960, 3840) : 1440,
                            config.height ? std::clamp(config.height, 640, 2160) : 900,
                            fieldgulch ? field_battle_options(config.adaptive_combat) : config.adaptive_combat, fieldgulch);
        return 0;
    }
#ifdef CURVED_HAS_COPPERMERE
    if (config.coppermere_diagnostic) {
        coppermere::capture_diagnostic(assets, output, config.coppermere_grass_blades, config.team_chat_model,
                                       config.hud_only, config.camera_diagnostic, config.coppermere_water_diagnostic,
                                       config.coppermere_fidelity_batch);
        return 0;
    }
    if (config.coppermere_match_diagnostic) {
        coppermere::run_match_diagnostic(assets, output);
        return 0;
    }
    const bool fieldmere = config.start_session==fieldmere_id || config.start_session=="fieldmere";
    if ((config.start_session == "coppermere:field" || fieldmere) && config.seconds > 0 && !config.diagnostic && !config.frames) {
        coppermere::profile_match(assets, user, output / "coppermere", config.seconds,
                                 fieldmere ? field_battle_options(config.adaptive_combat) : config.adaptive_combat,
                                 config.profile_camera, config.native_cpu_profile, config.cpu_terrain_rebase, fieldmere);
        return 0;
    }
#endif
    config.from_title = !bounded;
#ifdef CURVED_HAS_TIDEGLASS
    if (config.start_session == "tideglass:reach" && config.seconds > 0 && !config.diagnostic && !config.frames) {
        if (!config.profile_camera.empty()) throw std::runtime_error("Tideglass profiles currently use the spectator camera");
        tideglass::profile_match(assets, user, output / "tideglass", config.seconds,
            config.width ? std::clamp(config.width, 960, 3840) : 1440,
            config.height ? std::clamp(config.height, 640, 2160) : 900,
            config.adaptive_combat, config.native_cpu_profile, config.cpu_terrain_rebase);
        return 0;
    }
#endif
    AppRuntime runtime;
    configure_chat(runtime);
    runtime.feedback.configure(assets, user);
    if (!config.title_capture && !config.travel_diagnostic)
        runtime.preload_battle_audio(assets);
    std::vector<fs::path> packs{assets / "arena", assets / "valley", assets / "gulch",
#ifdef CURVED_HAS_SALTWAKE
                           assets / "saltwake",
#endif
#ifdef CURVED_HAS_KILNWATER
                           assets / "kilnwater",
#endif
#ifdef CURVED_HAS_TIDEGLASS
                           assets / "tideglass",
#endif
#ifdef CURVED_HAS_STORMGLASS
                           assets / "stormglass",
#endif
#ifdef CURVED_HAS_COPPERMERE
                           assets / "coppermere",
#endif
    };
#ifdef CURVED_HAS_CINDERLOCK
    const auto cinderlock_pack = assets / "cinderlock";
    if (fs::is_regular_file(cinderlock_pack / "pack.json"))
        packs.push_back(cinderlock_pack);
#endif
    FrontMenuOptions title{.settings = user / "settings.json", .assets = assets, .no_vsync = config.no_vsync};
    title.capture_audio = config.title_capture && config.capture_audio;
    const bool title_diagnostic = config.training_regimen_diagnostic || !config.pack_match_diagnostic.empty() || config.title_capture || config.tideglass_diagnostic || config.cinderlock_diagnostic ||
                                  config.stormglass_diagnostic || config.kilnwater_diagnostic || config.saltwake_diagnostic ||
                                  config.coppermere_entry_diagnostic || config.gulch_entry_diagnostic;
    if (title_diagnostic || config.travel_diagnostic)
        title.capture = output;
    std::vector<SessionDef> sessions;
    try {
        sessions = discover_sessions(assets, user, packs);
    } catch (const std::exception &error) {
        title.notice = error.what();
        try {
            sessions = discover_sessions(assets, {}, packs);
        } catch (const std::exception &) {
            // Keep the error, Settings and console reachable even when shipped content is missing.
        }
    }
    sessions.push_back({std::string(ai_test_cell_id), "AI Test Cell",
                        "Watch bots practice ranged aim, turning, elevation and class abilities.",
                        std::string(ai_test_cell_id)});
    sessions.push_back({training_regimen_id, "Autonomous Training", "Train six classes together through demonstrations, independent practice, travel and objectives.",
                        {}, {}, "training_regimen"});
    const auto battle_combat = [&] {
        auto options = config.adaptive_combat;
        if (runtime.ai_test_checkpoint_model && !runtime.ai_test_checkpoint_model->field && options.field_policy.empty()) {
            const auto &model = *runtime.ai_test_checkpoint_model;
            options.checkpoint = ai_test_checkpoint(user, options, model);
            options.checkpoint_model = model;
        }
        return options;
    };
    Settings settings;
    Input input;
    const auto settings_load = settings.load(title.settings, input);
    ArenaModeLibrary arena_modes(user, settings.legacy_elimination, assets);
    const auto arena_preset = [&](const SessionDef &definition) -> std::optional<ArenaMode> {
        if (definition.id == arena_session_id || definition.id == arena_graveyard_id || definition.id == arena_globe_id)
            return *arena_modes.find(arena_skirmish_preset);
        if (definition.id == arena_elimination_alias)
            return *arena_modes.find(arena_elimination_preset);
        if (definition.id == arena_waypost_id)
            return *arena_modes.find(arena_domination_preset);
        return {};
    };
    using Entry = std::function<ModeExit(const SessionDef &, std::string_view, std::optional<ArenaMode>)>;
    const std::map<std::string, Entry> drivers{
        {"training_regimen", [&](const SessionDef &, std::string_view, std::optional<ArenaMode>) {
             if (config.training_regimen_diagnostic)
                 return play_training_regimen(runtime, assets, output / "regimen-test-profile", true, output / "regimen-check",config.training_options);
             return play_training_regimen(runtime, assets, user, config.no_vsync,{},config.training_options,config.training_start_fast);
         }},
#ifdef CURVED_HAS_SALTWAKE
        {"saltwake", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             return saltwake::play_from_title(runtime, assets, user, output / "isle-of-conquest", definition.scenario,
                                               config.no_vsync, battle_combat(), config.saltwake_diagnostic, definition.rules_id)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
#endif
        {"", [&](const SessionDef &definition, std::string_view selected_map, std::optional<ArenaMode> arena) {
             auto session = config;
             session.start_map = arena && !selected_map.empty() ? std::string(selected_map) : definition.map;
             if (!arena)
                 session.sandbox_map = selected_map;
             session.arena = std::move(arena);
             if (session.start_map != ai_test_cell_id)
                 session.adaptive_combat = battle_combat();
             session.scenario = definition.scenario;
             session.rules_id = definition.rules_id;
             session.bundled_pack = definition.bundled_pack;
             for(const auto &entry:field_locations) {
                 if(definition.id!=entry.id)continue;
                 session.showcase=entry.show;
                 session.adaptive_combat={};
                 session.adaptive_combat.mode=combat_ai::Mode::Frozen;
                 session.adaptive_combat.field_policy=config.adaptive_combat.field_policy.empty()
                     ? field_model_folder(assets) : config.adaptive_combat.field_policy;
                 if(field_match(entry.show))session.arena=field_match_mode(entry.show);
                 else field_drill(entry.show,session.ai_test);
                 break;
             }
             Application app(std::move(session), runtime);
             app.run();
             return app.return_to_title ? ModeExit::Title : ModeExit::Quit;
         }},
        {"valley", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             return valley::play_from_title(runtime, assets, user / "settings.json", output / "valley",
                                           definition.scenario, config.no_vsync, battle_combat(), definition.rules_id)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
        {"gulch", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             const bool exhibition = definition.id == fieldgulch_id;
             return gulch::play_from_title(runtime, assets, user, output / "gulch", definition.scenario,
                                           config.no_vsync, exhibition ? field_battle_options(config.adaptive_combat) : battle_combat(),
                                           config.gulch_entry_diagnostic, definition.rules_id, exhibition)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
#ifdef CURVED_HAS_CINDERLOCK
        {"cinderlock", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             return cinderlock::play_from_title(runtime, assets, user, output / "cinderlock", definition.scenario,
                                                config.no_vsync, battle_combat(), config.cinderlock_diagnostic, definition.rules_id)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
#endif
#ifdef CURVED_HAS_KILNWATER
        {"kilnwater", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             return kilnwater::play_from_title(runtime, assets, user, output / "kilnwater", definition.scenario,
                                               config.no_vsync, battle_combat(), config.kilnwater_diagnostic, definition.rules_id)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
#endif
#ifdef CURVED_HAS_TIDEGLASS
        {"tideglass", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             return tideglass::play_from_title(runtime, assets, user, output / "tideglass", definition.scenario,
                                               config.no_vsync, battle_combat(), config.tideglass_diagnostic, definition.rules_id)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
#endif
#ifdef CURVED_HAS_STORMGLASS
        {"stormglass", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             return stormglass::play_from_title(runtime, assets, user, output / "stormglass", definition.scenario,
                                                config.no_vsync, battle_combat(), config.stormglass_diagnostic, definition.rules_id)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
#endif
#ifdef CURVED_HAS_COPPERMERE
        {"coppermere", [&](const SessionDef &definition, std::string_view, std::optional<ArenaMode>) {
             const bool exhibition = definition.id == fieldmere_id;
             return coppermere::play_from_title(runtime, assets, user / "settings.json", output / "coppermere",
                                                definition.scenario, config.no_vsync,
                                                exhibition ? field_battle_options(config.adaptive_combat) : battle_combat(),
                                                config.coppermere_entry_diagnostic, definition.rules_id, exhibition)
                        ? ModeExit::Title : ModeExit::Quit;
         }},
#endif
    };
    std::erase_if(sessions, [&](const auto &definition) {
        if (drivers.contains(definition.native_rules))
            return false;
        title.notice = "Unavailable rules for " + definition.id;
        return true;
    });
    const std::array stock_locations{
        SessionDef{std::string(testing_room_id), "Testing Room", "", std::string(testing_room_id)},
        SessionDef{"core:green_march", "The Green March", "", "core:green_march"},
        SessionDef{"core:three_crossings", "Three Crossings", "", "core:three_crossings"},
        SessionDef{"core:hollow_moor", "Hollow Moor", "", "core:hollow_moor"},
        SessionDef{"core:sunward_basin", "Sunward Basin", "", "core:sunward_basin"}};
    std::map<std::string, const SessionDef *> locations;
    const auto register_location = [&](const SessionDef &definition) {
        const auto separator = definition.id.find(':');
        locations.emplace(definition.id, &definition);
        locations.emplace(definition.id.substr(separator + 1), &definition);
        auto compact = definition.name;
        std::erase_if(compact, [](unsigned char c) { return !std::isalnum(c); });
        std::transform(compact.begin(), compact.end(), compact.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (!compact.empty())
            locations.emplace(std::move(compact), &definition);
    };
    for (const auto &location : stock_locations)
        register_location(location);
    for (const auto &session : sessions)
        register_location(session);
    if (const auto sandbox = locations.find("core:sandbox"); sandbox != locations.end()) {
        locations.emplace("play", sandbox->second);
        locations.emplace("regular", sandbox->second);
    }
    if (const auto rimegate = locations.find("valley:rimegate"); rimegate != locations.end())
        locations.emplace("rimegatevalley", rimegate->second);
    std::optional<SessionDef> elimination_location;
    std::array<SessionDef, 3> arena_locations;
    if (const auto arena = locations.find(std::string(arena_session_id)); arena != locations.end()) {
        locations.emplace("arena", arena->second);
        locations.emplace("combatarena", arena->second);
        elimination_location = *arena->second;
        elimination_location->id = arena_elimination_alias;
        elimination_location->name = "Arena Elimination";
        register_location(*elimination_location);
        const std::array maps{std::pair{arena_graveyard_id, "Graveyard"}, std::pair{arena_globe_id, "Training Globe"},
                              std::pair{arena_waypost_id, "Waypost Commons"}};
        for (std::size_t i = 0; i < maps.size(); ++i) {
            auto &location = arena_locations[i];
            location = *arena->second;
            location.id = maps[i].first;
            location.map = location.id;
            location.name = maps[i].second;
            register_location(location);
        }
    }
    if (const auto waypost = locations.find(std::string(arena_waypost_id)); waypost != locations.end())
        locations.emplace("waypost", waypost->second);
    std::array<SessionDef,std::size(field_locations)> exhibitions;
    for(unsigned i=0;i<exhibitions.size();++i) {
        const auto &item=field_locations[i];
        const auto map=item.show==FieldShowcase::Posts?arena_waypost_id:
                       item.show==FieldShowcase::Arena?arena_session_id:ai_test_cell_id;
        const auto original=locations.find(std::string(map));
        if(original==locations.end())continue;
        auto &location=exhibitions[i];
        location=*original->second;
        location.id=item.id;location.name=item.name;
        register_location(location);
    }
    std::optional<SessionDef> fieldgulch_location;
    if (const auto field = locations.find("gulch:timberline"); field != locations.end()) {
        fieldgulch_location = *field->second;
        fieldgulch_location->id = fieldgulch_id;
        fieldgulch_location->name = "Field Gulch";
        register_location(*fieldgulch_location);
    }
    std::optional<SessionDef> fieldmere_location;
    if (const auto field = locations.find("coppermere:field"); field != locations.end()) {
        locations.emplace("coppermere", field->second);
        fieldmere_location = *field->second;
        fieldmere_location->id = fieldmere_id;
        fieldmere_location->name = "Fieldmere";
        register_location(*fieldmere_location);
    }
    locations.emplace("testing", &stock_locations.front());
    locations.emplace("greenmarch", &stock_locations[1]);
    locations.emplace("title", nullptr);
    for (const auto &[key, definition] : locations) {
        (void)definition;
        runtime.destinations.push_back(key);
    }
    if (!config.start_session.empty()) {
        const auto found = locations.find(config.start_session);
        if (found == locations.end() || !found->second)
            throw std::runtime_error("Unknown session: " + config.start_session);
        if (bounded) {
            if (!found->second->native_rules.empty())
                throw std::runtime_error("Use the battlefield's native capture or profile option");
            drivers.at(found->second->native_rules)(*found->second, {}, arena_preset(*found->second));
            return 0;
        }
        runtime.travel_request = found->first;
    }
    runtime.initialize({.width = config.width ? std::clamp(config.width, 960, 3840) : settings.width,
                        .height = config.height ? std::clamp(config.height, 640, 2160) : settings.height,
                        .hidden = title_diagnostic,
                        .silent_audio = title_diagnostic || config.travel_diagnostic,
                        .fullscreen = title.capture.empty() ? std::optional{settings.fullscreen} : std::nullopt}, assets);
    if (!title_diagnostic && !config.travel_diagnostic)
        runtime.initialize_graphics_settings(settings, settings_load, title.settings, input);
    if (config.training_regimen_diagnostic) {
        title.battlefield_diagnostic = training_regimen_id;
        const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
        if (!selected || sessions[selected->mode].id != training_regimen_id)
            throw std::runtime_error("Could not enter Autonomous Training from Battlefields");
        runtime.reset_scene_input();
        if (drivers.at("training_regimen")(sessions[selected->mode], {}, {}) != ModeExit::Title)
            throw std::runtime_error("The training loop did not return to the title");
        return 0;
    }
    if (!config.pack_match_diagnostic.empty()) {
        nlohmann::json launches = nlohmann::json::array();
        const auto comma = config.pack_match_diagnostic.find(',');
        const std::array<std::string, 2> requested{
            config.pack_match_diagnostic.substr(0, comma),
            comma == std::string::npos ? config.pack_match_diagnostic : config.pack_match_diagnostic.substr(comma + 1)};
        for (unsigned launch = 0; launch < 2; ++launch) {
            title.battlefield_diagnostic = requested[launch];
            title.title_return_frame = false;
            title.capture = output / ("launch-" + std::to_string(launch + 1)) / "title";
            const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
            if (!selected) throw std::runtime_error("Pack match did not launch from Battlefields");
            const auto &definition = sessions[selected->mode];
            if (definition.rules_id.empty()) throw std::runtime_error("Pack match acceptance needs a selected rules ID");
            if (!definition.native_rules.empty()) {
#ifdef CURVED_HAS_COPPERMERE
                if (definition.native_rules != "coppermere") throw std::runtime_error("The same-field rendered case currently uses the Coppermere control adapter");
                const auto native_output = title.capture.parent_path() / "session";
                if (!coppermere::play_from_title(runtime, assets, user / "settings.json", native_output,
                        definition.scenario, true, {}, true, definition.rules_id))
                    throw std::runtime_error("Alternate native rules did not return from their result view");
                std::ifstream receipt(native_output / "match.json");
                const auto result = nlohmann::json::parse(receipt);
                if (!result.at("complete").get<bool>() || result.at("selected_rules") != definition.rules_id ||
                    !result.at("rules_error").get<std::string>().empty())
                    throw std::runtime_error("The dedicated client did not consume its selected rule binding");
                nlohmann::json anchors = nlohmann::json::array();
                for (const auto &site : result.at("sites")) anchors.push_back(site.at("flag_fermi_m"));
                launches.push_back({{"id", definition.id}, {"rules", result.at("selected_rules")},
                    {"winner", result.at("winner")}, {"scores", nlohmann::json::array({result.at("teams")[0].at("resources"), result.at("teams")[1].at("resources")})},
                    {"cap", result.at("rules_cap")}, {"catalog_fingerprint", result.at("catalog_fingerprint")},
                    {"physical_field", {{"anchors", anchors}, {"terrain_vertices", result.at("terrain_vertices")}, {"props", result.at("props")}}},
                    {"result_frame", true}, {"returned_to_title", true}});
#else
                throw std::runtime_error("The Coppermere physical adapter is unavailable in this build");
#endif
            } else {
            auto session = config;
            session.start_map = definition.map;
            session.scenario = definition.scenario;
            session.rules_id = definition.rules_id;
            session.bundled_pack = definition.bundled_pack;
            session.output = title.capture.parent_path() / "session";
            session.assets = assets; session.user = user;
            session.hidden = session.no_vsync = session.from_title = true;
            session.frames = 600; session.seconds = 0; session.menu = false;
            runtime.reset_scene_input();
            {
                Application app(std::move(session), runtime);
                app.run();
                if (!app.return_to_title || !app.pack_match || !app.pack_match->complete() || !app.pack_result_rendered)
                    throw std::runtime_error("Independent match did not finish and return through the shared title request");
                const auto view = app.pack_match->view();
                if (std::accumulate(view.scores.begin(), view.scores.end(), 0U) == 0 || !app.pack_match->script_error().empty())
                    throw std::runtime_error("Independent match needs a scored result and a successful rule program");
                launches.push_back({{"id", definition.id}, {"rules", definition.rules_id}, {"scores", view.scores},
                    {"winner", view.winner}, {"tick", app.world->stats().ticks}, {"catalog_fingerprint", app.catalog.fingerprint},
                    {"result_frame", true}, {"returned_to_title", true}});
            }
            }
            runtime.reset_scene_input();
            title.battlefield_diagnostic = {};
            title.title_return_frame = true;
            choose_play_mode(runtime, title, sessions, arena_modes);
        }
        if (requested[0] != requested[1] && launches[0].contains("physical_field") && launches[1].contains("physical_field")) {
            if (launches[0]["physical_field"] != launches[1]["physical_field"] ||
                launches[0]["scores"] == launches[1]["scores"] || launches[0]["winner"] == launches[1]["winner"] ||
                launches[0]["catalog_fingerprint"] == launches[1]["catalog_fingerprint"])
                throw std::runtime_error("Same-field rule cases did not preserve geometry and produce distinct score/winner identities");
        }
        fs::create_directories(output);
        std::ofstream(output / "pack-match-entry.json") << nlohmann::json{{"launches", launches},
            {"same_process", true}, {"title_discovery", true}, {"silent_audio", true},
            {"return_request", "shared UI request handler after observed result frame"}}.dump(2);
        return 0;
    }
    if (config.gulch_entry_diagnostic) {
        title.battlefield_diagnostic = "gulch:timberline";
        const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
        if (!selected) throw std::runtime_error("Battlefields did not enter Timberline Gulch");
        const auto &definition = sessions[selected->mode];
        runtime.reset_scene_input();
        show_battlefield_loading(runtime, definition.name);
        if (drivers.at(definition.native_rules)(definition, selected->map, selected->arena) != ModeExit::Title)
            throw std::runtime_error("Gulch did not return to title");
        runtime.reset_scene_input();
        title.battlefield_diagnostic = {};
        title.title_return_frame = true;
        choose_play_mode(runtime, title, sessions, arena_modes);
        return 0;
    }
#ifdef CURVED_HAS_SALTWAKE
    if (config.saltwake_diagnostic) {
        title.battlefield_diagnostic = "saltwake:strait";
        const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
        if (!selected) throw std::runtime_error("Battlefields did not enter Saltwake Strait");
        const auto &definition = sessions[selected->mode];
        runtime.reset_scene_input();
        show_battlefield_loading(runtime, definition.name);
        if (drivers.at(definition.native_rules)(definition, selected->map, selected->arena) != ModeExit::Title)
            throw std::runtime_error("Saltwake Strait did not return to title");
        runtime.reset_scene_input();
        title.battlefield_diagnostic = {};
        title.title_return_frame = true;
        choose_play_mode(runtime, title, sessions, arena_modes);
        return 0;
    }
#endif
#ifdef CURVED_HAS_COPPERMERE
    if (config.coppermere_entry_diagnostic) {
        title.battlefield_diagnostic = "coppermere:field";
        const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
        if (!selected)
            throw std::runtime_error("Coppermere did not launch through Battlefields");
        const auto &definition = sessions[selected->mode];
        runtime.reset_scene_input();
        show_battlefield_loading(runtime, definition.name);
        if (drivers.at(definition.native_rules)(definition, selected->map, selected->arena) != ModeExit::Title)
            throw std::runtime_error("Coppermere did not return to the title");
        runtime.reset_scene_input();
        title.battlefield_diagnostic = {};
        title.title_return_frame = true;
        choose_play_mode(runtime, title, sessions, arena_modes);
        return 0;
    }
#endif
#ifdef CURVED_HAS_KILNWATER
    if (config.kilnwater_diagnostic) {
        title.battlefield_diagnostic = "kilnwater:narrows";
        const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
        if (!selected)
            throw std::runtime_error("Kilnwater did not launch through Battlefields");
        const auto &definition = sessions[selected->mode];
        runtime.reset_scene_input();
        show_battlefield_loading(runtime, definition.name);
        if (drivers.at(definition.native_rules)(definition, selected->map, selected->arena) != ModeExit::Title)
            throw std::runtime_error("Kilnwater did not return to the title");
        runtime.reset_scene_input();
        title.battlefield_diagnostic = {};
        title.title_return_frame = true;
        choose_play_mode(runtime, title, sessions, arena_modes);
        return 0;
    }
#endif
#ifdef CURVED_HAS_STORMGLASS
    if (config.stormglass_diagnostic) {
        title.battlefield_diagnostic = "stormglass:reach";
        const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
        if (!selected)
            throw std::runtime_error("The Battlefields menu did not enter Stormglass Reach");
        const auto &definition = sessions[selected->mode];
        runtime.reset_scene_input();
        show_battlefield_loading(runtime, definition.name);
        if (drivers.at(definition.native_rules)(definition, selected->map, selected->arena) != ModeExit::Title)
            throw std::runtime_error("Stormglass Reach did not return to the title");
        runtime.reset_scene_input();
        title.battlefield_diagnostic = {};
        title.title_return_frame = true;
        choose_play_mode(runtime, title, sessions, arena_modes);
        return 0;
    }
#endif
#ifdef CURVED_HAS_CINDERLOCK
    if (config.cinderlock_diagnostic) {
        title.battlefield_diagnostic = "cinderlock:works";
        const auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
        if (!selected)
            throw std::runtime_error("Cinderlock did not launch through Battlefields");
        const auto &definition = sessions[selected->mode];
        runtime.reset_scene_input();
        show_battlefield_loading(runtime, definition.name);
        drivers.at(definition.native_rules)(definition, selected->map, selected->arena);
        return 0;
    }
#endif
#ifdef CURVED_HAS_TIDEGLASS
    if (config.tideglass_diagnostic) {
        title.travel_diagnostic = "tideglassreach";
        if (choose_play_mode(runtime, title, sessions, arena_modes) ||
            runtime.travel_request != title.travel_diagnostic)
            throw std::runtime_error("The title console could not find Tideglass Reach");
        const auto *definition = locations.at(std::exchange(runtime.travel_request, {}));
        if (!definition || definition->native_rules != "tideglass")
            throw std::runtime_error("The Tideglass travel alias selected the wrong session");
        runtime.reset_scene_input();
        show_battlefield_loading(runtime, definition->name);
        drivers.at(definition->native_rules)(*definition, {}, {});
        return 0;
    }
#endif
    if (config.travel_diagnostic) {
        const std::pair<std::string_view, std::string_view> destinations[] = {
            {"play", "core:sandbox"}, {"arena", arena_session_id}, {"elimination", arena_elimination_alias},
            {"rimegate", "valley:rimegate"}, {"timberlinegulch", "gulch:timberline"},
#ifdef CURVED_HAS_COPPERMERE
            {"coppermere", "coppermere:field"},
#endif
            {"testingroom", testing_room_id}};
        const SessionDef *destination = nullptr;
        for (const auto &[alias, id] : destinations) {
            title.travel_diagnostic = alias;
            if (choose_play_mode(runtime, title, sessions, arena_modes) || runtime.travel_request != alias)
                throw std::runtime_error("The title console did not route coc " + std::string(alias));
            destination = locations.at(std::exchange(runtime.travel_request, {}));
            if (!destination || destination->id != id)
                throw std::runtime_error("The title console selected the wrong session for " + std::string(alias));
            runtime.reset_scene_input();
        }
        auto session = config;
        session.start_map = destination->map;
        session.frames = 75;
        session.no_vsync = true;
        Application app(std::move(session), runtime);
        return app.run();
    }
    while (true) {
        const SessionDef *destination = nullptr;
        std::string selected_map;
        std::optional<ArenaMode> arena;
        if (!runtime.travel_request.empty()) {
            destination = locations.at(std::exchange(runtime.travel_request, {}));
            if (!destination)
                continue;
            arena = arena_preset(*destination);
        } else {
            auto selected = choose_play_mode(runtime, title, sessions, arena_modes);
            title.return_to_arena = false;
            if (!runtime.travel_request.empty())
                continue;
            if (!selected)
                break;
            destination = &sessions[selected->mode];
            selected_map = std::move(selected->map);
            arena = std::move(selected->arena);
        }
        runtime.reset_scene_input();
        const bool from_arena = arena.has_value();
        try {
            show_battlefield_loading(runtime, destination->name);
            if (drivers.at(destination->native_rules)(*destination, selected_map, std::move(arena)) == ModeExit::Quit)
                break;
            title.return_to_arena = from_arena && runtime.travel_request.empty();
        } catch (const std::exception &error) {
            title.notice = "Could not open " + destination->name + ". " + error.what();
            title.return_to_arena = false;
        }
        runtime.reset_scene_input();
    }
    return 0;
}
} // namespace curved
int main(int argc, char **argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--valley-tool")
        return curved::valley::tool_main(argc - 1, argv + 1);
    // Parse failures must not create files inside an immutable runtime bundle.
    // Recognize bounded invocations early so their errors also stay nonmodal.
    bool automated = std::ranges::any_of(std::span(argv+1,static_cast<std::size_t>(std::max(0,argc-1))),[](const char *argument) {
        const std::string_view value(argument);
        return value=="--frames" || value=="--ai-test-seconds" || value=="--training-regimen-episodes";
    });
    std::filesystem::path user_root;
    try {
        auto config = curved::options(argc, argv);
        automated = !config.pack_match_diagnostic.empty() || config.diagnostic || config.frames > 0 || config.seconds > 0 || config.title_capture || config.travel_diagnostic ||
                    config.valley_atlas || config.coppermere_diagnostic || config.coppermere_entry_diagnostic || config.coppermere_match_diagnostic ||
                    config.gulch_diagnostic || config.gulch_entry_diagnostic || config.tideglass_diagnostic || config.kilnwater_diagnostic ||
                    config.cinderlock_diagnostic || config.stormglass_diagnostic || config.ai_test_seconds ||
                    config.training_regimen_diagnostic || config.training_regimen_episodes;
        user_root = config.user;
        return curved::run_with_window_thread(!automated || config.travel_diagnostic,
                                              [&] { return curved::run_client(std::move(config)); });
    } catch (const std::exception &e) {
        std::cerr << "Native prototype failed: " << e.what() << '\n';
        try {
            if (!user_root.empty()) {
                std::filesystem::create_directories(user_root);
                std::ofstream(user_root / "last-error.txt") << "Native prototype failed: " << e.what() << '\n';
            }
        } catch (...) {
        }
        if (!automated)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Curved-world prototype could not start", e.what(),
                                     nullptr);
        return 1;
    }
}
