#pragma once
#include "app/combat_model_id.hpp"
#include "app/graphics.hpp"
#include "app/input.hpp"
#include "core/spawn_roster.hpp"
#include "math/hyperbolic.hpp"
#include "modes/arena/rules.hpp"
#include "view/weather.hpp"
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
namespace curved {
struct MapRecipe;
struct FactionDef;
enum class CurvatureMode { Hyperbolic = -1, MapDefault = 0, Spherical = 1, Flat };
struct MapGeometry {
    h3::Geometry geometry;
    double radius;
    bool closed_ground;
};
struct WorldCurvature {
    static constexpr double minimum_hyperbolic_radius = 30, maximum_radius = 128, default_radius = 48;
    static constexpr int slider_steps = 64;
    CurvatureMode mode = CurvatureMode::MapDefault;
    double radius = default_radius;

    MapGeometry for_map(const MapRecipe &map) const;
    int slider_position() const;
    void set_slider_position(int position);
    bool operator==(const WorldCurvature &) const = default;
};
enum class SettingsLoad { Missing, Loaded, Rejected };
struct TeamSettings {
    std::optional<combat_ai::Mode> mode;
    SpawnClasses classes;
    std::optional<CombatModelId> model;
};
struct Settings {
    static constexpr float minimum_aim_sensitivity = .25f, maximum_aim_sensitivity = 3.f;
    float mouse_aim_sensitivity = 1.f, controller_aim_sensitivity = 1.f;
    float master = .45f, effects = .7f, ambience = .16f, music = .55f;
    float ui_scale = 1.f;
    GraphicsSettings graphics;
    bool show_fps = true;
    bool mute = false;
    bool overhead_resource_bars = true;
    bool nameplates = true;
    int width = 1440, height = 900, map = 0, seed = 8147;
    bool fullscreen = false;
    int population = 160;
    std::optional<unsigned> population_per_team;
    ArenaRules legacy_elimination = ArenaRules::elimination();
    double reinforce_rate = 1;
    bool combat = true;
    combat_ai::Mode combat_ai_mode = combat_ai::Mode::Off;
    CombatModelId combat_ai_model;
    int combat_ai_faction = -1;
    std::map<std::string, TeamSettings, std::less<>> teams;
    bool character_first_person = false;
    Weather weather = Weather::Clear;
    WorldCurvature curvature;
    double speed = 1, ai_test_speed = 1;
    std::string error;
    combat_ai::Mode team_combat_mode(const FactionDef &faction, int index, int count) const;
    const CombatModelId &team_combat_model(const FactionDef &faction) const;
    SpawnRosters spawn_rosters(std::span<const FactionDef> factions) const;
    SettingsLoad load(const std::filesystem::path &path, Input &input);
    void save(const std::filesystem::path &path, const Input &input) const;
};
} // namespace curved
