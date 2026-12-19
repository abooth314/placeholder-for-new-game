#pragma once
#include "app/input.hpp"
#include "app/settings.hpp"
#include "audio/audio.hpp"
#include "ui/console.hpp"
#include "ui/combat_inspector.hpp"
#include "ui/game_menu.hpp"
#include "view/actor_spectator.hpp"
#include "view/renderer.hpp"
#include <span>
#include <string_view>
namespace curved {
class AppRuntime;
class CombatModelLibrary;
class UiIcons;
struct UiState {
    Handle selected, player_target, spawn_site, spectated;
    CombatInspectorState combat_inspector;
    GameMenuNavigation menu_navigation;
    bool menu = true, started = false;
    bool front_menu_available = false;
    bool fallen = false;
    const char *deployment_label = nullptr;
    std::string controller;
    bool maps = false, atlas = false, diplomacy = false, council = false, inspector = false, help = false, paused = false,
         mirror = false, show_paths = false;
    WorldCurvature map_curvature;
    int map_seed = 8147;
    int spawn_unit = 0, spawn_faction = 0;
    char ref_input[64]{};
    std::string message = "Play as a character or watch the battle.";
    double nav_length = -1;
    struct Visibility {
        Handle actor;
        h3::Vec eye, point;
        std::uint64_t tick = 0;
        bool clear = false;
    };
    std::array<Visibility, 48> bar_visibility{};
    std::array<Handle, 8> nameplates_drawn{};
    struct TextVisibility {
        std::uint64_t sequence = 0;
        std::uint32_t epoch = 0;
        h3::Vec eye;
        bool clear = false;
    };
    std::array<TextVisibility, limits::combat_texts> text_visibility{};
    bool blocking() const {
        return menu || maps || atlas || diplomacy || council || help;
    }
    bool character_mode(const World &world) const { return world.possessed() || world.player_respawning() || fallen; }
    void sync_spectator(const World &world) {
        if (spectated && !spectatable_actor(world, spectated))
            spectated = {};
    }
};
struct UiRequests {
    bool rebuild = false, restart = false, save = false, quit = false, return_to_title = false;
    bool combat_ai_changed = false, spawn_roster_changed = false;
    std::optional<SpawnPauses> spawn_pauses;
    bool spectator_started = false;
    int map = -1, seed = 0;
    std::string destination;
};
void style_ui();
bool draw_combat_ai_setting(Settings &settings, const CombatModelLibrary &library);
struct TeamSettingsChanges {
    bool combat = false, spawn = false;
    std::optional<SpawnPauses> pauses;
};
TeamSettingsChanges draw_team_settings(Settings &settings, const World &world, const CombatModelLibrary &library,
                                      std::size_t count = max_factions,
                                      std::span<const char *const> roles = {});
bool draw_world_curvature(WorldCurvature &curvature);
std::string geometry_label(h3::Geometry geometry, double radius);
// Called before NewFrame; scale includes the automatic viewport factor and the
// persisted user multiplier. The application's embedded font is rasterized at 26px.
void configure_ui_scale(float scale);
// Shared in-game baseline: Coppermere's 17px text, compact chrome and viewport scaling.
// The persisted readability multiplier remains independent of this presentation recipe.
float hud_viewport_scale(float width, float height, float readability);
void configure_hud_scale(float scale);
UiRequests draw_ui(UiState &state, World &world, Renderer &renderer, Audio &audio, CameraRig &camera,
                   Input &input, Settings &settings, AppRuntime &runtime, int width, int height, double frame_ms);
bool shows_nameplate(const World &world, const Actor &actor, int viewer_team);
struct OverheadName {
    Handle actor;
    std::string_view label;
};
void draw_world_overlays(UiState &state, World &world, const Camera &camera, const UiIcons &icons, const Settings &settings,
                         bool console_open, const MotionHistory *motion = nullptr,
                         double alpha = 1, int viewer_team = -1, const Input *input = nullptr,
                         bool reserve_selected_panel = false, const SpectatorView *spectator = nullptr,
                         std::span<const OverheadName> custom_names = {}, AppRuntime *runtime = nullptr);
inline constexpr std::array health_bar_color{.36f, .76f, .34f};
void draw_actor_pools(const Actor &actor, bool reserve_empty = false);
struct SpectatorHud { bool visible = false, save = false; };
SpectatorHud draw_spectator_hud(UiState &ui, const World &world, Settings &settings, const Input &input,
                               bool offer_selection = true);
void draw_fixed_hud_text(const char *text);
void toggle_possession(UiState &state, World &world, CameraRig &camera);
void focus_battle(World &world, CameraRig &camera);
void select_next_unit(UiState &state, const World &world, CameraRig &camera);
UiRequests draw_console(UiState &state, World &world, Settings &settings, ConsoleOverlay &console,
                        const ConsolePolicy &policy = {});
UiRequests draw_shell(UiState &state, World &world, CameraRig &camera, Settings &settings, Input &input, AppRuntime &runtime);
UiRequests draw_arena_results(UiState &state, const World &world);
} // namespace curved
