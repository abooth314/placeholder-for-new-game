#include "app/settings.hpp"
#include "sim/combat_drill.hpp"
#include "content/catalog.hpp"
#include "core/path.hpp"
#include "sim/limits.hpp"
#include "world/terrain.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
namespace curved {
namespace {
// Settings retain selections for factions across packs, not only the active
// scenario. A full catalog's rosters can be much larger than 16 KiB.
constexpr std::size_t settings_file_limit = 1024 * 1024;
double curvature_magnitude(double radius) { return 1 / (radius * radius); }
double minimum_radius(bool spherical) {
    return spherical ? minimum_closed_sphere_radius : WorldCurvature::minimum_hyperbolic_radius;
}
} // namespace

combat_ai::Mode Settings::team_combat_mode(const FactionDef &faction, int index, int count) const {
    auto mode = combat_ai_faction < 0 || combat_ai_faction >= count || combat_ai_faction == index
        ? combat_ai_mode : combat_ai::Mode::Off;
    if (const auto it = teams.find(faction.id); it != teams.end() && it->second.mode)
        mode = *it->second.mode;
    if(mode==combat_ai::Mode::Learn && team_combat_model(faction).field)
        return combat_ai::Mode::Frozen;
    return mode;
}

const CombatModelId &Settings::team_combat_model(const FactionDef &faction) const {
    if (const auto it = teams.find(faction.id); it != teams.end() && it->second.model)
        return *it->second.model;
    return combat_ai_model;
}

SpawnRosters Settings::spawn_rosters(std::span<const FactionDef> factions) const {
    SpawnRosters result;
    for (unsigned i = 0; i < factions.size() && i < result.size(); ++i)
        if (const auto it = teams.find(factions[i].id); it != teams.end())
            result[i] = it->second.classes;
    return result;
}

MapGeometry WorldCurvature::for_map(const MapRecipe &map) const {
    if (mode == CurvatureMode::Flat)
        return {h3::Geometry::Flat, 0, false};
    if (mode == CurvatureMode::Hyperbolic)
        return {h3::Geometry::Hyperbolic, radius, false};
    if (mode == CurvatureMode::Spherical)
        return {h3::Geometry::Spherical, std::clamp(radius, minimum_closed_sphere_radius, maximum_radius), true};
    if (map.geometry == h3::Geometry::Spherical)
        return {map.geometry, map.closed_ground ? std::clamp(map.curvature_radius, minimum_closed_sphere_radius,
                                                             maximum_radius) : map.curvature_radius,
                map.closed_ground};
    return {map.geometry, radius, false};
}

int WorldCurvature::slider_position() const {
    if (mode == CurvatureMode::Flat)
        return 0;
    const bool sphere = mode == CurvatureMode::Spherical;
    const double low = curvature_magnitude(maximum_radius), high = curvature_magnitude(minimum_radius(sphere));
    const double strength = std::clamp((curvature_magnitude(radius) - low) / (high - low), 0., 1.);
    const int step = 1 + static_cast<int>(std::lround(strength * (slider_steps - 1)));
    return sphere ? step : -step;
}

void WorldCurvature::set_slider_position(int position) {
    if (position == 0) {
        *this = {CurvatureMode::Flat};
        return;
    }
    const bool sphere = position > 0;
    mode = sphere ? CurvatureMode::Spherical : CurvatureMode::Hyperbolic;
    const double strength = (std::abs(position) - 1.) / (slider_steps - 1);
    radius = 1 / std::sqrt(std::lerp(curvature_magnitude(maximum_radius),
                                    curvature_magnitude(minimum_radius(sphere)), strength));
}

SettingsLoad Settings::load(const std::filesystem::path &path, Input &input) {
    error.clear();
    try {
        const auto source = filesystem_io_path(path);
        if (!std::filesystem::exists(source))
            return SettingsLoad::Missing;
        if (std::filesystem::file_size(source) > settings_file_limit)
            throw std::runtime_error("Settings file too large");
        std::ifstream file(source);
        nlohmann::json j;
        file >> j;
        if (j.at("schema") != 1)
            throw std::runtime_error("Unsupported settings version");
        auto num = [&](const char *key, double fallback, double low, double high) {
            const double n = j.value(key, fallback);
            if (!std::isfinite(n) || n < low || n > high)
                throw std::runtime_error(std::string("Invalid setting ") + key);
            return n;
        };
        Settings candidate;
        Input bindings = input;
        candidate.master = static_cast<float>(num("master", .45, 0, 1));
        candidate.effects = static_cast<float>(num("effects", .7, 0, 1));
        candidate.ambience = static_cast<float>(num("ambience", .16, 0, 1));
        candidate.music = static_cast<float>(num("music", candidate.music, 0, 1));
        candidate.ui_scale = static_cast<float>(num("ui_scale", 1, .75, 2));
        candidate.mouse_aim_sensitivity = static_cast<float>(num("mouse_aim_sensitivity", 1,
            minimum_aim_sensitivity, maximum_aim_sensitivity));
        candidate.controller_aim_sensitivity = static_cast<float>(num("controller_aim_sensitivity", 1,
            minimum_aim_sensitivity, maximum_aim_sensitivity));
        const auto curvature_sign = static_cast<int>(num("curvature_sign", 0, -1, 1));
        const double minimum = curvature_sign > 0 ? minimum_closed_sphere_radius : WorldCurvature::minimum_hyperbolic_radius;
        candidate.curvature.radius = num("curvature", WorldCurvature::default_radius, minimum, WorldCurvature::maximum_radius);
        candidate.curvature.mode = j.value("flat_world", false) ? CurvatureMode::Flat
                                                                : static_cast<CurvatureMode>(curvature_sign);
        candidate.speed = num("speed", 1, .5, 4);
        candidate.ai_test_speed = num("ai_test_speed", candidate.speed, .5, ai_test_max_speed);
        candidate.population = static_cast<int>(num("population", candidate.population, 40, limits::actors));
        candidate.reinforce_rate = num("reinforce_rate", 1, 0, 3);
        candidate.combat = j.value("combat", true);
        const auto mode = combat_ai::mode_from_name(j.value("combat_ai_mode", std::string("off")));
        if (!mode)
            throw std::runtime_error("Invalid setting combat_ai_mode");
        candidate.combat_ai_mode = *mode;
        const auto weights = combat_ai::weight_set_from_name(j.value("combat_ai_weights", std::string("standard")));
        if (!weights)
            throw std::runtime_error("Invalid setting combat_ai_weights");
        auto copy = j.value("combat_ai_model_copy", std::string{});
        if (!copy.empty() && !valid_model_copy_id(copy))
            throw std::runtime_error("Invalid setting combat_ai_model_copy");
        candidate.combat_ai_model = {*weights, std::move(copy),j.value("combat_ai_field",false)};
        if(candidate.combat_ai_model.field && candidate.combat_ai_model!=field_model_id())
            throw std::runtime_error("Invalid bundled model selection");
        if (const auto teams = j.find("team_settings"); teams != j.end()) {
            if (!teams->is_object())
                throw std::runtime_error("Invalid team settings");
            for (const auto &[id, entry] : teams->items()) {
                if (id.empty() || !entry.is_object())
                    throw std::runtime_error("Invalid faction setting");
                auto &team = candidate.teams[id];
                if (const auto value = entry.find("bot_mode"); value != entry.end()) {
                    team.mode = combat_ai::mode_from_name(value->get<std::string>());
                    if (!team.mode)
                        throw std::runtime_error("Invalid faction bot mode");
                }
                if (const auto value = entry.find("bot_model"); value != entry.end()) {
                    if (!value->is_object())
                        throw std::runtime_error("Invalid faction bot model");
                    const auto weights = combat_ai::weight_set_from_name(value->at("weights").get<std::string>());
                    auto copy = value->value("copy", std::string{});
                    if (!weights || (!copy.empty() && !valid_model_copy_id(copy)))
                        throw std::runtime_error("Invalid faction bot model");
                    team.model = CombatModelId{*weights, std::move(copy),value->value("field",false)};
                    if(team.model->field && *team.model!=field_model_id())
                        throw std::runtime_error("Invalid team roster selection");
                }
                if (const auto value = entry.find("spawn_classes"); value != entry.end())
                    team.classes = value->get<std::vector<std::string>>();
            }
        }
        candidate.character_first_person = j.value("character_first_person", false);
        candidate.width = static_cast<int>(num("width", 1440, 960, 3840));
        candidate.height = static_cast<int>(num("height", 900, 640, 2160));
        candidate.fullscreen = j.value("fullscreen", false);
        candidate.seed = static_cast<int>(num("seed", 8147, 1, 99999999));
        candidate.map = static_cast<int>(num("map", 0, 0, 11));
        candidate.mute = j.value("mute", false);
        const auto old_detail = j.value("detailed", true) ? Detail::High : Detail::Low;
        const auto integer = [&](const char *key, int fallback, int low, int high) {
            const auto value = num(key, fallback, low, high);
            if (value != std::trunc(value))
                throw std::runtime_error(std::string("Invalid setting ") + key);
            return static_cast<int>(value);
        };
        if (j.contains("population_per_team"))
            candidate.population_per_team = integer("population_per_team", 0, 0, limits::actors);
        auto &arena = candidate.legacy_elimination;
        arena.fighters_per_team = std::min(ArenaRules::max_team_size,
            integer("arena_fighters_per_team", arena.fighters_per_team, 1, limits::actors));
        arena.round_seconds = integer("arena_round_seconds", arena.round_seconds, 10, ArenaRules::max_round_seconds);
        candidate.combat_ai_faction = integer("combat_ai_faction", -1, -1, max_factions - 1);
        const auto detail = [&](const char *key) {
            return static_cast<Detail>(integer(key, static_cast<int>(old_detail), 0, static_cast<int>(Detail::High)));
        };
        candidate.graphics.scene = {integer("scene_resolution_percent", 100, 50, 100),
                                    detail("scenery_detail"), detail("actor_detail"), detail("effect_detail")};
        const int legacy_limit = j.value("vsync", false) ? match_display : 0;
        candidate.graphics.frame_limit = integer("frame_limit", legacy_limit, match_display, 240);
        if (std::ranges::find(frame_limits, candidate.graphics.frame_limit) == frame_limits.end())
            throw std::runtime_error("Invalid setting frame_limit");
        candidate.show_fps = j.value("show_fps", candidate.show_fps);
        // Keep the former sandbox preference. The old battleground-only switch
        // defaulted to off and no longer controls the shared overlay.
        candidate.overhead_resource_bars = j.value("health_bars", candidate.overhead_resource_bars);
        candidate.nameplates = j.value("nameplates", candidate.nameplates);
        const auto weather = j.value("weather", std::string("clear"));
        if (weather != "clear" && weather != "snow" && weather != "rain")
            throw std::runtime_error("Invalid setting weather");
        candidate.weather = weather == "snow" ? Weather::Snow : weather == "rain" ? Weather::Rain : Weather::Clear;
        if (j.contains("bindings")) {
            auto a = j.at("bindings").get<std::vector<int>>();
            // Schema 1 originally had 19 actions. Preserve those bindings while
            // giving newly appended actions their defaults.
            if (a.size() < 19 || a.size() > static_cast<unsigned>(Action::Count))
                throw std::runtime_error("Invalid action binding count");
            // Space previously paused by default. When introducing jumping,
            // migrate that old default to F6; retain other custom pause keys.
            if (a.size() <= static_cast<unsigned>(Action::Jump) &&
                a[static_cast<unsigned>(Action::Pause)] == SDL_SCANCODE_SPACE) {
                int replacement = SDL_SCANCODE_F6;
                while (std::find(a.begin(), a.end(), replacement) != a.end())
                    ++replacement;
                a[static_cast<unsigned>(Action::Pause)] = replacement;
            }
            if (a.size() <= static_cast<unsigned>(Action::Atlas) &&
                a[static_cast<unsigned>(Action::Council)] == SDL_SCANCODE_TAB) {
                int replacement = SDL_SCANCODE_F2;
                while (std::find(a.begin(), a.end(), replacement) != a.end())
                    ++replacement;
                a[static_cast<unsigned>(Action::Council)] = replacement;
            }
            // F10 became the application-wide feedback shortcut. Preserve all
            // other saved keys and move its previous action to an unused key.
            for (auto &code : a)
                if (code == SDL_SCANCODE_F10) {
                    code = SDL_SCANCODE_UNKNOWN;
                    for (const int replacement : {SDL_SCANCODE_F4, SDL_SCANCODE_F3, SDL_SCANCODE_F5,
                                                   SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9})
                        if (std::find(a.begin(), a.end(), replacement) == a.end()) {
                            code = replacement;
                            break;
                        }
                }
            if (a.size() <= static_cast<unsigned>(Action::FastForward)) {
                auto shortcut = SDL_SCANCODE_UNKNOWN;
                for (const auto key : {SDL_SCANCODE_F8, SDL_SCANCODE_F7, SDL_SCANCODE_F9,
                                       SDL_SCANCODE_F12, SDL_SCANCODE_F5, SDL_SCANCODE_F3})
                    if (std::find(a.begin(), a.end(), key) == a.end()) {
                        shortcut = key;
                        break;
                    }
                bindings.set_binding(Action::FastForward, shortcut);
            }
            if (a.size() <= static_cast<unsigned>(Action::HudCursor)) {
                auto shortcut = SDL_SCANCODE_UNKNOWN;
                for (const auto key : {SDL_SCANCODE_LALT, SDL_SCANCODE_RALT})
                    if (std::find(a.begin(), a.end(), key) == a.end()) {
                        shortcut = key;
                        break;
                    }
                bindings.set_binding(Action::HudCursor, shortcut);
            }
            for (unsigned i = 0; i < a.size(); ++i)
                if (!bindings.set_binding(static_cast<Action>(i), a[i]))
                    throw std::runtime_error("Invalid action binding");
        }
        *this = candidate;
        input = bindings;
        return SettingsLoad::Loaded;
    } catch (const std::exception &e) {
        error = e.what();
        return SettingsLoad::Rejected;
    }
}
void Settings::save(const std::filesystem::path &path, const Input &input) const {
    nlohmann::json j = {{"schema", 1},
                        {"population", population},
                        {"reinforce_rate", reinforce_rate},
                        {"combat", combat},
                        {"combat_ai_mode", combat_ai::mode_name(combat_ai_mode)},
                        {"combat_ai_weights", combat_ai::weight_set_name(combat_ai_model.weights)},
                        {"combat_ai_model_copy", combat_ai_model.copy},
                        {"combat_ai_field", combat_ai_model.field},
                        {"combat_ai_faction", combat_ai_faction},
                        {"character_first_person", character_first_person},
                        {"master", master},
                        {"effects", effects},
                        {"ambience", ambience},
                        {"music", music},
                        {"ui_scale", std::clamp(ui_scale, .75f, 2.f)},
                        {"mouse_aim_sensitivity", std::clamp(mouse_aim_sensitivity, minimum_aim_sensitivity, maximum_aim_sensitivity)},
                        {"controller_aim_sensitivity", std::clamp(controller_aim_sensitivity, minimum_aim_sensitivity, maximum_aim_sensitivity)},
                        {"mute", mute},
                        {"curvature", curvature.radius},
                        {"curvature_sign", curvature.mode == CurvatureMode::Flat ? 0 : static_cast<int>(curvature.mode)},
                        {"speed", speed},
                        {"ai_test_speed", ai_test_speed},
                        {"width", std::clamp(width, 960, 3840)},
                        {"height", std::clamp(height, 640, 2160)},
                        {"fullscreen", fullscreen},
                        {"seed", seed},
                        {"map", map},
                        {"detailed", graphics.scene.scenery == Detail::High},
                        {"scene_resolution_percent", graphics.scene.resolution_percent},
                        {"scenery_detail", static_cast<int>(graphics.scene.scenery)},
                        {"actor_detail", static_cast<int>(graphics.scene.actors)},
                        {"effect_detail", static_cast<int>(graphics.scene.effects)},
                        {"frame_limit", graphics.frame_limit},
                        {"show_fps", show_fps},
                        {"health_bars", overhead_resource_bars},
                        {"nameplates", nameplates},
                        {"weather", weather == Weather::Snow ? "snow" : weather == Weather::Rain ? "rain" : "clear"},
                        {"vsync", graphics.frame_limit == match_display}};
    if (population_per_team)
        j["population_per_team"] = *population_per_team;
    j["arena_fighters_per_team"] = legacy_elimination.fighters_per_team;
    j["arena_round_seconds"] = legacy_elimination.round_seconds;
    for (const auto &[id, team] : teams) {
        if (team.mode)
            j["team_settings"][id]["bot_mode"] = combat_ai::mode_name(*team.mode);
        if (team.model)
            j["team_settings"][id]["bot_model"] = {{"weights", combat_ai::weight_set_name(team.model->weights)},
                                                     {"copy", team.model->copy},{"field",team.model->field}};
        if (team.classes)
            j["team_settings"][id]["spawn_classes"] = *team.classes;
    }
    if (curvature.mode == CurvatureMode::Flat)
        j["flat_world"] = true;
    std::vector<int> keys;
    for (unsigned i = 0; i < static_cast<unsigned>(Action::Count); ++i)
        keys.push_back(input.binding(static_cast<Action>(i)));
    j["bindings"] = keys;
    const auto contents = j.dump(2) + '\n';
    // Never replace a readable profile with one that our own loader rejects.
    if (contents.size() > settings_file_limit)
        throw std::runtime_error("Settings file too large");
    if (path.empty())
        throw std::invalid_argument("Settings path is empty");
    const auto destination = filesystem_io_path(path);
    if (!destination.parent_path().empty())
        std::filesystem::create_directories(destination.parent_path());
    auto temp = destination;
    temp += ".tmp";
    {
        // Binary output keeps the byte count identical to the loader's limit,
        // including on Windows where text streams would expand newlines.
        std::ofstream f(temp, std::ios::binary);
        f << contents;
        f.close();
        if (!f)
            throw std::runtime_error("Settings write failed");
    }
    std::error_code error;
    std::filesystem::rename(temp, destination, error);
    if (error) {
        std::filesystem::copy_file(temp, destination, std::filesystem::copy_options::overwrite_existing);
        std::filesystem::remove(temp);
    }
}
} // namespace curved
