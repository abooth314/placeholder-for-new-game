#include "ui/interface_spectator.hpp"
#include "ui/ui.hpp"
#include "ui/content_interface.hpp"
#include "ui/interface_score.hpp"
#include "ui/interface_debug.hpp"
#include "ui/interface_council.hpp"
#include "ui/interface_sandbox.hpp"
#include "ui/interface_world_labels.hpp"
#include "ui/interface_actor.hpp"
#include "ui/battle_score.hpp"
#include "ui/arena_score.hpp"
#include "ui/character_hud.hpp"
#include "ui/interface_hud.hpp"
#include "ui/combat_inspector.hpp"
#include "ui/combat_models.hpp"
#include "ui/ref_id.hpp"
#include "ai/combat_learner.hpp"
#include "app/runtime.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/atlas_coordinates.hpp"
#include "ui/map_marker.hpp"
#include "sim/animals.hpp"
#include "sim/weapon.hpp"
#include "sim/combat_drill.hpp"
#include "view/motion.hpp"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <imgui.h>
#include <limits>
#include <numbers>
#include <string_view>
#include <utility>

namespace curved {
bool draw_combat_ai_setting(Settings &settings, const CombatModelLibrary &library) {
    auto &mode = settings.combat_ai_mode;
    int choice = static_cast<int>(mode);
    ImGui::TextUnformatted("Default bot mode");
    ImGui::SetItemTooltip("Used for factions without a bot mode set in the battlefield's team settings.");
    ImGui::SetNextItemWidth(-1);
    const bool changed = ImGui::Combo("##combat-ai", &choice, "Scripted\0Frozen\0Learn\0");
    if (changed)
        mode = static_cast<combat_ai::Mode>(choice);
    return draw_combat_model_picker(settings.combat_ai_model, library, "Default bot model") || changed;
}

TeamSettingsChanges draw_team_settings(Settings &settings, const World &world, const CombatModelLibrary &library,
                                      std::size_t count,
                                      std::span<const char *const> roles) {
    TeamSettingsChanges changed;
    ImGui::TextUnformatted("Adaptive combat teams");
    ImGui::SetItemTooltip("Scripted uses native tactics. Frozen takes a fixed copy of its model's weights. Learn trains that model's class weights.");
    changed.combat = draw_combat_model_picker(settings.combat_ai_model, library, "Default bot model");
    const auto &catalog = world.catalog();
    count = std::min(count, catalog.factions.size());
    const bool can_pause_spawning = world.arena_match() != nullptr || world.terrain().recipe().id == arena_session_id;
    auto spawn_pauses = world.spawn_pauses();
    std::vector<const UnitDef *> units;
    for (const auto &[id, unit] : catalog.units)
        if (unit.spawn && (roles.empty() ? (unit.menu || unit.reinforce) :
            std::ranges::any_of(roles, [&](const char *role) { return id == role; })))
            units.push_back(&unit);
    const bool stacked = ImGui::GetContentRegionAvail().x < ImGui::GetFontSize() * 36.f;
    if (ImGui::BeginTable("Team settings", stacked ? 2 : can_pause_spawning ? 5 : 4,
                          ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        if (stacked) {
            ImGui::TableSetupColumn("Setting", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 1.3f);
        } else {
            ImGui::TableSetupColumn("Faction", ImGuiTableColumnFlags_WidthStretch, 1.35f);
            ImGui::TableSetupColumn("Bot mode", ImGuiTableColumnFlags_WidthStretch, 1.f);
            ImGui::TableSetupColumn("Bot model", ImGuiTableColumnFlags_WidthStretch, 1.6f);
            ImGui::TableSetupColumn("Spawn classes", ImGuiTableColumnFlags_WidthStretch, 1.f);
            if (can_pause_spawning)
                ImGui::TableSetupColumn("Pause", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Pause").x);
            ImGui::TableHeadersRow();
        }
        for (unsigned i = 0; i < count; ++i) {
            const auto &faction = catalog.factions[i];
            ImGui::PushID(faction.id.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", faction.name.c_str());
            if (stacked) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted("Bot mode");
            }
            ImGui::TableNextColumn();
            int mode = static_cast<int>(settings.team_combat_mode(faction, i, count));
            ImGui::SetNextItemWidth(-1);
            if (ImGui::Combo("##mode", &mode, "Scripted\0Frozen\0Learn\0")) {
                settings.teams[faction.id].mode = static_cast<combat_ai::Mode>(mode);
                changed.combat = true;
            }
            if (stacked) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted("Bot model");
            }
            ImGui::TableNextColumn();
            auto &team = settings.teams[faction.id];
            if (draw_team_combat_model_picker(team.model, settings.combat_ai_model, library))
                changed.combat = true;
            if (stacked) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted("Spawn classes");
            }
            ImGui::TableNextColumn();
            const auto it = settings.teams.find(faction.id);
            const SpawnClasses *list = it != settings.teams.end() && it->second.classes ? &it->second.classes : nullptr;
            const auto allowed = [&](const UnitDef &unit) {
                return !list || std::ranges::find(**list, unit.id) != (**list).end();
            };
            const auto enabled = std::ranges::count_if(units, [&](const UnitDef *unit) { return allowed(*unit); });
            const auto label = enabled == 0 ? std::string("None") : !list ? std::string("All") : std::to_string(enabled);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##classes", label.c_str())) {
                auto &selection = settings.teams[faction.id].classes;
                if (ImGui::Selectable("All classes", !selection)) {
                    selection.reset();
                    list = nullptr;
                    changed.spawn = true;
                }
                if (ImGui::Selectable("None", selection && selection->empty())) {
                    selection.emplace();
                    list = &selection;
                    changed.spawn = true;
                }
                ImGui::Separator();
                for (const auto *unit : units) {
                    ImGui::PushID(unit->id.c_str());
                    bool on = allowed(*unit);
                    if (ImGui::Checkbox(unit->name.c_str(), &on)) {
                        if (!selection) {
                            selection.emplace();
                            for (const auto *candidate : units)
                                selection->push_back(candidate->id);
                            list = &selection;
                        }
                        if (on)
                            selection->push_back(unit->id);
                        else
                            std::erase(*selection, unit->id);
                        changed.spawn = true;
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip(world.arena_match() ? "Choose the classes available in the next round or match."
                : "Select the classes this team can spawn. None disables spawning. Restart for a fresh roster.");
            if (can_pause_spawning) {
                if (stacked) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted("Pause spawning");
                }
                ImGui::TableNextColumn();
                if (ImGui::Checkbox("##pause spawning", &spawn_pauses[i]))
                    changed.pauses = spawn_pauses;
                ImGui::SetItemTooltip(world.arena_match()
                    ? "Pause this team's deployment in future rounds. Current fighters keep fighting."
                    : "Pause this team's spawning. Current fighters keep fighting.");
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    for (unsigned i = 0; i < count; ++i) {
        const auto *learner = world.combat_ai_controller(static_cast<int>(i));
        if (!learner)
            continue;
        const auto device = learner->device();
        const auto status = learner->checkpoint_status();
        const auto &stats = learner->stats();
        ImGui::TextWrapped("%s: %.*s · %.*s · updates %llu", catalog.factions[i].name.c_str(),
                           static_cast<int>(device.size()), device.data(), static_cast<int>(status.size()), status.data(),
                           static_cast<unsigned long long>(stats.gpu_updates + stats.cpu_updates));
    }
    return changed;
}

static ImVec4 tint(std::array<float, 3> c) {
    return {c[0], c[1], c[2], 1};
}
static ImU32 color(std::array<float, 3> c, float alpha = 1) {
    return ImGui::ColorConvertFloat4ToU32({c[0], c[1], c[2], alpha});
}
static constexpr ImVec4 leading_score{1.f, .84f, .49f, 1};
static constexpr ImU32 lead_background = IM_COL32(174, 133, 51, 54);

static unsigned highest_kills(const World &world) {
    unsigned top = 0;
    for (const auto &faction : world.factions())
        top = std::max(top, faction.kills);
    return top;
}
static std::string shortcut(const char *label, Action action, const Input &input) {
    const auto key = action == Action::Console ? input.console_key() : input.binding(action);
    return std::string(label) + " [" + SDL_GetScancodeName(key) + "]";
}
static constexpr ImGuiWindowFlags hud =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
static void place(ImVec2 position, ImVec2 size) {
    ImGui::SetNextWindowPos(position);
    ImGui::SetNextWindowSize(size);
}
void draw_fixed_hud_text(const char *text) {
    const auto origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float height = ImGui::GetTextLineHeight();
    const std::string_view line(text);
    auto *draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(origin, {origin.x + width, origin.y + height}, true);
    draw->AddText(origin, ImGui::GetColorU32(ImGuiCol_Text), text,
                  line.data() + std::min(line.size(), line.find_first_of("\r\n")));
    draw->PopClipRect();
    ImGui::Dummy({width, height});
}
static void pool_bar(const char *name, double current, double maximum, std::array<float, 3> fill) {
    char value[32];
    SDL_snprintf(value, sizeof(value), "%.0f / %.0f", current, maximum);
    const float font = ImGui::GetFontSize(), width = ImGui::GetContentRegionAvail().x;
    const auto p = ImGui::GetCursorScreenPos();
    const float number_width = ImGui::CalcTextSize(value).x;
    const float count = p.x + width - number_width;
    const float label = std::max(font * 3.85f, ImGui::CalcTextSize("Sprinting").x + font * .55f);
    const float left = p.x + label;
    const float right = p.x + width - std::max(number_width, ImGui::CalcTextSize("10000 / 10000").x) - font * .55f;
    const float top = p.y + font * .26f, bottom = p.y + font * .75f;
    auto *draw = ImGui::GetWindowDrawList();
    draw->AddText(p, IM_COL32(227, 231, 219, 255), name);
    draw->AddText({count, p.y}, IM_COL32(214, 222, 206, 255), value);
    if (right > left) {
        const float radius = (bottom - top) * .5f;
        const float progress = static_cast<float>(std::clamp(current / std::max(1., maximum), 0., 1.));
        draw->AddRectFilled({left, top}, {right, bottom}, IM_COL32(11, 22, 18, 255), radius);
        draw->AddRect({left, top}, {right, bottom}, color(fill, .42f), radius);
        const float end = std::lerp(left, right, progress);
        if (end > left) {
            draw->AddRectFilled({left, top}, {end, bottom}, color(fill), radius);
            if (end - left > radius * 2)
                draw->AddLine({left + radius, top + 1}, {end - radius, top + 1}, IM_COL32(255, 248, 221, 100));
        }
    }
    ImGui::Dummy({width, font});
}
struct PoolBarStyle {
    const char *name;
    std::array<float, 3> fill;
};
static constexpr std::array pool_bar_styles{
    PoolBarStyle{"Health", health_bar_color},
    PoolBarStyle{"Mana", {.33f, .63f, .90f}},
    PoolBarStyle{"Stamina", {.22f, .78f, .77f}},
    PoolBarStyle{"Rage", {1.f, 0.f, 0.f}},
    PoolBarStyle{"Focus", {1.f, .48f, 0.f}},
    PoolBarStyle{"Energy", {1.f, 1.f, 0.f}}};
static_assert(pool_bar_styles.size() == pool_values.size());

static std::array<std::optional<Pool>, 3> actor_pool_rows(const ActorValues &values) {
    return {Pool::Health, values.ability_pool(), Pool::Stamina};
}

void draw_actor_pools(const Actor &actor, bool reserve_empty) {
    for (const auto pool : actor_pool_rows(actor.values)) {
        if (pool) {
            const auto index = static_cast<unsigned>(*pool);
            const auto &ids = pool_values[index];
            if (const auto maximum = actor.values.effective(ids.capacity); maximum > 0.) {
                const auto &style = pool_bar_styles[index];
                const auto *name = *pool == Pool::Stamina && actor.sprinting ? "Sprinting" : style.name;
                pool_bar(name, actor.values.effective(ids.current), maximum, style.fill);
                continue;
            }
        }
        if (reserve_empty)
            ImGui::Dummy({0, ImGui::GetTextLineHeight()});
    }
}
static void draw_actor_action(const Actor &actor, const World &world, float height, const Input *input = nullptr) {
    const auto &catalog = world.catalog();
    const auto &attack = catalog.attacks.at(catalog.units.at(actor.base).attack);
    const auto &weapon = actor.weapon;
    if (weapon.phase == WeaponPhase::Draw) {
        const double charge = charge_fraction(weapon.elapsed, bow_draw_time);
        ImGui::ProgressBar(static_cast<float>(charge), {-1, height},
                           charge >= .999 ? "Full draw" : input && charge >= bow_min_draw / bow_draw_time
                                                             ? "Release for a quick shot" : "Drawing bow");
    } else if (weapon.phase == WeaponPhase::Load) {
        const double load = charge_fraction(weapon.elapsed, siege_load_time);
        ImGui::ProgressBar(static_cast<float>(load), {-1, height}, load >= .999 ? "Loaded" : "Loading catapult");
    } else if (weapon.phase == WeaponPhase::Charge) {
        const double charge = magic_power(actor, attack, weapon.elapsed);
        const char *label = charge >= .999 ? "Fully charged" : "Charging";
        if (input)
            label = weapon.elapsed + 1e-9 < attack.minimum_charge ? "Hold to cast" :
                    charge >= .999 ? "Fully charged" : "Release to cast";
        ImGui::ProgressBar(static_cast<float>(charge), {-1, height}, label);
    } else if (actor.guard_broken_until > world.time())
        ImGui::TextColored({.99f, .66f, .36f, 1}, "Guard broken");
    else if (weapon.phase == WeaponPhase::Blade)
        ImGui::TextUnformatted(weapon.elapsed >= blade_follow(weapon) ? "Recovering"
                               : weapon.thrust ? "Thrust" : weapon.overhead ? "Overhead strike" : "Sword swing");
    else if (actor.aegis && actor.aegis->until > world.time())
        ImGui::TextColored({.95f, .83f, .48f, 1}, "Aegis  %.0f / %.0f", actor.aegis->health, aegis_health);
    else if (actor.guard_raise > .35 && actor.aegis && !actor.god && actor.values.mana() < aegis_mana)
        ImGui::TextColored({.98f, .80f, .35f, 1}, "Aegis needs %.0f mana", aegis_mana);
    else if (actor.guard_raise > .35)
        ImGui::TextUnformatted("Shield raised");
    else if (actor.ward_active(world.time()) && world.relation(actor.ward_faction, actor.faction) == 1)
        ImGui::TextColored({.65f, .84f, 1.f, 1}, "Ward  %.1f  /  %.1f s", actor.ward_health,
                           actor.ward_until - world.time());
    else if (input) {
        if (actor.cooldown > 0)
            ImGui::Text("Ability ready in %.1f s", actor.cooldown);
        else if (attack.mana_cost > 0 && !actor.god && actor.values.mana() + 1e-9 < attack.mana_cost)
            ImGui::TextColored({.98f, .80f, .35f, 1}, "Need %.0f mana to cast", attack.mana_cost);
        else if (world.ward_aim())
            ImGui::TextColored({.65f, .84f, 1.f, 1}, "%s",
                               shortcut(world.ward_aim() == actor.handle ? "Ward self" : "Ward ally",
                                        Action::Secondary, *input).c_str());
    } else
        ImGui::TextDisabled("%s", weapon.phase == WeaponPhase::Recover ? "Recovering" : "Weapon idle");
}

static void spectate_button(UiState &ui, Handle actor) {
    if (ImGui::Button("Spectate actor", {-1, 0})) {
        ui.spectated = actor;
        ui.fallen = false;
    }
}

static bool spectator_actions(UiState &ui, const Actor &actor, const World &world, Settings &settings,
                              const Input &input, bool compact = false) {
    bool save = false;
    if (ImGui::SmallButton(shortcut(settings.character_first_person ? "Third person" : "First person",
                                    Action::FirstPerson, input).c_str())) {
        settings.character_first_person = !settings.character_first_person;
        save = true;
    }
    const float stop_width = ImGui::CalcTextSize("Stop spectating").x + ImGui::GetStyle().FramePadding.x * 2;
    if (ImGui::GetContentRegionAvail().x - ImGui::GetItemRectSize().x >= stop_width + ImGui::GetStyle().ItemSpacing.x)
        ImGui::SameLine();
    if (ImGui::SmallButton("Stop spectating"))
        ui.spectated = {};
    if (compact && ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::Text("Spectating %s", world.chat_speaker(actor).c_str());
        draw_actor_action(actor, world, ImGui::GetFontSize() * 1.1f);
        const double secondary = std::max({actor.secondary_ready_at, actor.sneak_ready_at,
                                           actor.aegis ? actor.aegis->ready_at : 0.}) - world.time();
        if (actor.cooldown > 0)
            ImGui::Text("Primary cooldown  %.1fs", actor.cooldown);
        if (secondary > 0)
            ImGui::Text("Secondary cooldown  %.1fs", secondary);
        ImGui::EndTooltip();
    }
    return save;
}

SpectatorHud draw_spectator_hud(UiState &ui, const World &world, Settings &settings, const Input &input,
                               bool offer_selection) {
    ui.sync_spectator(world);
    const auto *actor = world.inspect(ui.spectated);
    const auto *selected = offer_selection && ui.selected != ui.spectated ? spectatable_actor(world, ui.selected)
                                                                        : nullptr;
    if (!actor && !selected)
        return {};
    const auto display = ImGui::GetIO().DisplaySize;
    const float font = ImGui::GetFontSize(), margin = font * .7f;
    ImGui::SetNextWindowPos({margin, display.y - margin - (actor ? character_hud_resource_height(font) + font*.35f : 0.f)}, ImGuiCond_Always, {0, 1});
    ImGui::SetNextWindowSize({std::min(font * 21.f, display.x * .55f), 0});
    ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, display.y - 2 * margin});
    ImGui::SetNextWindowBgAlpha(.94f);
    ImGui::Begin("Actor view", nullptr, hud | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
    bool save = false;
    if (actor) {
        ImGui::TextWrapped("Spectating %s", world.chat_speaker(*actor).c_str());
        draw_actor_action(*actor, world, font * 1.1f);
        const double secondary = std::max({actor->secondary_ready_at, actor->sneak_ready_at,
                                           actor->aegis ? actor->aegis->ready_at : 0.}) - world.time();
        if (actor->cooldown > 0)
            ImGui::Text("Primary cooldown  %.1fs", actor->cooldown);
        if (secondary > 0)
            ImGui::Text("Secondary cooldown  %.1fs", secondary);
        ImGui::Separator();
        save |= spectator_actions(ui, *actor, world, settings, input);
    }
    if (selected) {
        if (actor)
            ImGui::Separator();
        ImGui::TextWrapped("%s", world.chat_speaker(*selected).c_str());
        spectate_button(ui, selected->handle);
    }
    ImGui::End();
    return {true, save};
}
static void draw_world_atlas(const World &world, const Renderer &renderer, float size, Handle selected,
                             h3::Vec location, CameraRig *watch_camera = nullptr, bool full_map = false,
                             Handle spectator = {},bool watching = false) {
    const auto &terrain = world.terrain();
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + size, origin.y + size};
    constexpr float disk_radius = .46f;
    if (watch_camera) {
        ImGui::InvisibleButton("##pan-atlas", {size, size}, ImGuiButtonFlags_MouseButtonLeft);
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsMousePosValid()) {
            const auto mouse = ImGui::GetMousePos();
            const auto chart = north_up_atlas_coordinates({((mouse.x - origin.x) / size - .5) / disk_radius,
                                                            ((mouse.y - origin.y) / size - .5) / disk_radius});
            const auto target = terrain.overview_point(chart[0], chart[1]);
            watch_camera->free = watch_camera->follow = false;
            if (watch_camera->first_person)
                watch_camera->toggle_first_person();
            watch_camera->collision_distance = 1000;
            watch_camera->track(terrain.space(), target);
            location = target;
        }
    } else
        ImGui::Dummy({size, size});
    auto *draw = ImGui::GetWindowDrawList();
    draw->AddImage(static_cast<ImTextureID>(renderer.atlas_texture()), origin, end, {0, 1}, {1, 0});
    const auto marker = [&](h3::Vec point) {
        const auto p = north_up_atlas_coordinates(terrain.overview_coordinates(point));
        return ImVec2{origin.x + size * (.5f + static_cast<float>(p[0]) * disk_radius),
                      origin.y + size * (.5f + static_cast<float>(p[1]) * disk_radius)};
    };
    draw->PushClipRect(origin, end, true);
    const auto &factions = world.catalog().factions;
    const bool minimap = !watch_camera && !full_map && !watching;
    if (minimap) {
        draw_minimap_actors(*draw, world, spectator, world.player_view_faction(), marker,
                            std::max(1.5f, size * .009f), [&](int faction) { return color(factions[faction].color); });
    } else {
        for (const auto handle : world.actors())
            if (const auto *actor = world.inspect(handle); actor && handle != world.possessed() && handle != spectator &&
                (actor->role != ActorRole::Animal || handle == selected) &&
                world.visible_to_player(*actor, -1, spectator))
                draw->AddCircleFilled(marker(actor->position), std::max(1.25f, size * (handle == selected ? .017f :
                                                                                      full_map ? .004f : .008f)),
                                      color(world.valid_faction(actor->faction) ? factions[actor->faction].color :
                                                                                std::array{.88f, .76f, .49f}));
    }
    for (const auto &keep : world.fortresses()) {
        if (!keep.body.handle)
            continue;
        const auto at = marker(keep.position);
        const float half = size * .015f;
        draw->AddRectFilled({at.x - half, at.y - half}, {at.x + half, at.y + half},
                            color(factions[keep.faction].color, keep.ruined ? .48f : 1.f));
    }
    for (const auto site : terrain.frontier_sites())
        draw->AddCircleFilled(marker(site), size * .011f, IM_COL32(238, 202, 119, 255), 4);
    for (const auto site : terrain.building_sites())
        draw->AddCircleFilled(marker(site), size * .013f, IM_COL32(238, 202, 119, 255), 4);
    if (const auto *arena = world.arena_match())
        for (const auto &site : arena->controls()) {
            const auto at = marker(site.point);
            const auto ink = site.owner < 0 ? IM_COL32(213, 191, 133, 255) : color(factions[site.owner].color);
            const float r = std::max(3.f, size * .019f);
            draw->AddCircleFilled(at, r, ink, 4);
            draw->AddCircle(at, r + 1.5f, site.contested ? IM_COL32(255, 180, 105, 255) :
                                IM_COL32(19, 25, 20, 255), 12, 1.5f);
            if (full_map)
                draw->AddText({at.x + r + 3, at.y - ImGui::GetFontSize() * .5f},
                              IM_COL32(250, 228, 156, 255), site.name.c_str());
        }
    const Outpost *hovered = nullptr;
    const auto mouse = ImGui::GetMousePos();
    float nearest = 100;
    for (const auto &site : world.outposts()) {
        if (!site.building->enabled)
            continue;
        const auto p = marker(site.building->position);
        const auto tint = site.owner < 0 ? IM_COL32(213, 191, 133, 255) : color(factions[site.owner].color);
        const float r = std::max(2.f, size * .012f);
        const ImVec2 diamond[]{{p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, {p.x - r, p.y}};
        draw->AddConvexPolyFilled(diamond, 4, tint);
        draw->AddPolyline(diamond, 4, site.under_attack ? IM_COL32(255, 227, 188, 255) : IM_COL32(19, 25, 20, 255),
                          ImDrawFlags_Closed, site.under_attack ? 2.2f : 1.2f);
        const float distance = (mouse.x - p.x) * (mouse.x - p.x) + (mouse.y - p.y) * (mouse.y - p.y);
        if (full_map && distance < nearest && ImGui::IsMouseHoveringRect(origin, end)) {
            nearest = distance;
            hovered = &site;
        }
    }
    const auto at = marker(location);
    const float radius = size * .025f;
    const auto *player = world.inspect(spectator ? spectator : world.possessed());
    if (player && !watch_camera && !watching)
        draw_player_marker(*draw, terrain.space(), player->position, player->yaw, marker,
                           (ImGui::GetFontSize() / 26.f) * (minimap ? minimap_player_scale : 1.f));
    else if (watch_camera || watching)
        draw->AddCircle(at, radius, IM_COL32(250, 228, 156, 255), 20, 1.35f);
    else {
        draw->AddCircleFilled(at, radius + 1, IM_COL32(16, 26, 21, 255));
        draw->AddCircleFilled(at, radius * .64f, IM_COL32(255, 244, 204, 255));
    }
    draw->PopClipRect();
    if (hovered)
        ImGui::SetTooltip("%s\n%s%s", hovered->name.c_str(),
                          hovered->owner < 0 ? "Unoccupied" : factions[hovered->owner].name.c_str(),
                          hovered->under_attack ? "  |  Under attack" : "");
}

static void draw_tactical_map(UiState &ui, const World &world, const Renderer &renderer,
                              CameraRig &camera, const Input &input) {
    const auto display = ImGui::GetIO().DisplaySize;
    const auto &style = ImGui::GetStyle();
    const float font = ImGui::GetFontSize(), margin = font * .75f;
    const float header = ImGui::GetFrameHeightWithSpacing() + style.WindowPadding.y * 2;
    const float size = std::min(display.y - margin * 2 - header, display.x * .59f);
    const float sidebar = std::min(font * 17.f, display.x - margin * 2 - size - style.WindowPadding.x * 2 -
                                                          style.ItemSpacing.x);
    const ImVec2 panel{size + sidebar + style.WindowPadding.x * 2 + style.ItemSpacing.x, size + header};
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display, IM_COL32(6, 14, 12, 176));
    place({(display.x - panel.x) * .5f, (display.y - panel.y) * .5f}, panel);
    ImGui::Begin("Tactical map", nullptr, hud | ImGuiWindowFlags_NoScrollbar);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(world.terrain().recipe().name.c_str());
    const auto close = shortcut("Close", Action::Atlas, input);
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(close.c_str()).x - style.FramePadding.x * 2 -
                   style.WindowPadding.x);
    if (ImGui::Button(close.c_str()))
        ui.atlas = false;
    const auto *player = world.inspect(ui.spectated ? ui.spectated : world.possessed());
    draw_world_atlas(world, renderer, size, ui.selected, player ? player->position : camera.target, nullptr, true,
                     ui.spectated);
    ImGui::SameLine();
    ImGui::BeginChild("Map ownership", {sidebar, size});
    const auto &factions = world.catalog().factions;
    const auto top = highest_kills(world);
    const bool castles = world.terrain().recipe().generate_scenery;
    ImGui::SeparatorText(castles ? "Castles" : "Faction kills");
    for (const auto &keep : world.fortresses()) {
        const auto &team = factions[keep.faction];
        const auto kills = world.factions()[keep.faction].kills;
        ImGui::TextColored(tint(team.color), "%s", team.short_name.c_str());
        ImGui::SameLine();
        ImGui::TextColored(kills && kills == top ? leading_score : style.Colors[ImGuiCol_TextDisabled],
                           "%u kills%s", kills, castles && keep.ruined ? "  |  Ruined" : "");
    }
    if (castles)
        ImGui::SeparatorText("Outposts");
    const bool watching = !player && !world.player_respawning();
    const auto draw_site = [&](const Outpost &site) {
        ImGui::PushID(site.building);
        if (watching) {
            if (ImGui::Selectable(site.name.c_str(), ui.selected == site.building->handle)) {
                ui.selected = site.building->handle;
                camera.focus(site.building->position, 28);
                ui.atlas = false;
            }
        } else
            ImGui::TextWrapped("%s", site.name.c_str());
        if (site.owner < 0)
            ImGui::TextDisabled("Unoccupied");
        else
            ImGui::TextColored(tint(factions[site.owner].color), "%s  |  %u guards%s",
                               factions[site.owner].short_name.c_str(), site.defenders,
                               site.under_attack ? "  |  Under attack" : "");
        ImGui::PopID();
    };
    for (bool occupied : {true, false})
        for (const auto &site : world.outposts())
            if (site.building->enabled && (site.owner >= 0) == occupied)
                draw_site(site);
    ImGui::EndChild();
    ImGui::End();
}
static void draw_minimap(const World &world, const Renderer &renderer, h3::Vec player, ImVec2 display,
                         float size, float top, float margin, Handle spectator) {
    const auto pad = ImGui::GetStyle().WindowPadding;
    const ImVec2 panel{size + pad.x * 2, size + pad.y * 2};
    place({display.x - margin - panel.x, top}, panel);
    ImGui::SetNextWindowBgAlpha(.92f);
    ImGui::Begin("Minimap", nullptr, hud | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoScrollbar);
    draw_world_atlas(world, renderer, size, {}, player, nullptr, false, spectator);
    ImGui::End();
}
void focus_battle(World &world, CameraRig &camera) {
    if (const auto *actor = world.inspect(world.possessed())) {
        if (camera.first_person) {
            camera.target = world.terrain().space().offset(actor->position, 0, 1.65, 0);
            camera.pitch = .03;
        } else {
            // Refocusing the same rider must retain the temporary mount view
            // override and the on-foot mode it will restore on dismount.
            camera.target = actor->position;
            camera.distance = 9;
            camera.collision_distance = 1000;
            camera.free = camera.follow = false;
            camera.pitch = .33;
        }
        camera.yaw = actor->yaw + std::numbers::pi;
        return;
    }
    if (world.player_respawning())
        return;
    const auto handles = world.actors();
    const auto &h = world.terrain().space();
    h3::Vec chosen = world.terrain().surface(h3::origin());
    double highest = -1;
    const std::size_t stride = std::max<std::size_t>(1, (handles.size() + 63) / 64);
    for (std::size_t i = 0; i < handles.size(); i += stride) {
        const auto *actor = world.inspect(handles[i]);
        double score = 0;
        for (auto handle : handles)
            if (const auto *other = world.inspect(handle)) {
                const double distance = h.dist(actor->position, other->position);
                if (distance < 20)
                    score +=
                        (world.relation(actor->faction, other->faction) == -1 ? 3 : 1) * (1 - distance / 20);
            }
        if (score > highest) {
            highest = score;
            chosen = actor->position;
        }
    }
    camera.focus(chosen, 36);
}
void style_ui() {
    auto &s = ImGui::GetStyle();
    s.WindowRounding = 7;
    s.FrameRounding = 4;
    s.PopupRounding = 7;
    s.WindowPadding = {16, 14};
    s.FramePadding = {10, 7};
    s.ItemSpacing = {9, 9};
    s.ScrollbarSize = 14;
    s.WindowBorderSize = 1;
    auto *c = s.Colors;
    c[ImGuiCol_TitleBg] = {.08f, .15f, .10f, 1};
    c[ImGuiCol_TitleBgActive] = {.18f, .25f, .15f, 1};
    c[ImGuiCol_Text] = {.94f, .92f, .84f, 1};
    c[ImGuiCol_TextDisabled] = {.68f, .74f, .66f, 1};
    c[ImGuiCol_WindowBg] = {.055f, .105f, .085f, .96f};
    c[ImGuiCol_PopupBg] = {.055f, .105f, .085f, .99f};
    c[ImGuiCol_Border] = {.6f, .54f, .32f, .5f};
    c[ImGuiCol_FrameBg] = {.12f, .19f, .14f, 1};
    c[ImGuiCol_FrameBgHovered] = {.22f, .30f, .19f, 1};
    c[ImGuiCol_Button] = {.16f, .23f, .16f, 1};
    c[ImGuiCol_ButtonHovered] = {.30f, .36f, .21f, 1};
    c[ImGuiCol_ButtonActive] = {.46f, .43f, .25f, 1};
    c[ImGuiCol_Header] = {.22f, .31f, .20f, 1};
    c[ImGuiCol_HeaderHovered] = {.33f, .38f, .25f, 1};
    c[ImGuiCol_CheckMark] = {.88f, .78f, .48f, 1};
    c[ImGuiCol_SliderGrab] = {.85f, .74f, .47f, 1};
    c[ImGuiCol_PlotHistogram] = {.62f, .74f, .43f, 1};
}
void configure_ui_scale(float scale) {
    // Rebuild from the unscaled style; repeated resize events cannot compound it.
    ImGui::GetStyle() = ImGuiStyle{};
    style_ui();
    const float applied = std::clamp(scale, .75f, 4.f);
    ImGui::GetStyle().ScaleAllSizes(applied);
    ImGui::GetIO().FontGlobalScale = (20.f / 26.f) * applied;
}
float hud_viewport_scale(float width, float height, float readability) {
    return std::clamp(std::min(width / 1440.f, height / 900.f), .77f, 1.48f) * readability;
}
void configure_hud_scale(float scale) {
    configure_ui_scale(scale * (17.f / 20.f));
    auto &style = ImGui::GetStyle();
    style.WindowPadding = {13 * scale, 11 * scale};
    style.WindowBorderSize = scale;
    style.WindowRounding = 5 * scale;
    style.FrameRounding = 3 * scale;
    style.FramePadding = {8 * scale, 5 * scale};
    style.ItemSpacing = {8 * scale, 7 * scale};
}
void toggle_possession(UiState &ui, World &world, CameraRig &camera) {
    if (world.possessed()) {
        world.release();
        ui.message = "Unit returned to its company.";
        camera.first_person = false;
        camera.distance = 30;
        camera.pitch = .85;
    } else if (world.possess(ui.selected)) {
        ui.spectated = {};
        const auto *actor = world.inspect(ui.selected);
        camera.focus(actor->position, 11);
        camera.pitch = .33;
        ui.message = "You control this unit. Movement and abilities use its native capabilities.";
    } else
        ui.message = "Select a live compatible character to possess it.";
    ui.player_target = {};
}
static ImVec2 performance_counter(ContentInterface &interface,double frame_ms) {
    const auto display = ImGui::GetIO().DisplaySize;
    const float font = ImGui::GetFontSize(), margin = font * .7f;
    const double milliseconds = std::max(.001, frame_ms), fps = 1000 / milliseconds;
    char rate[32], time[32];
    SDL_snprintf(rate, sizeof(rate), "%.0f FPS", fps);
    SDL_snprintf(time, sizeof(time), "%.1f ms", milliseconds);
    const ImVec2 padding{font * .42f, font * .26f};
    const float gap = font * .55f;
    const ImVec2 size{ImGui::CalcTextSize(rate).x + ImGui::CalcTextSize(time).x + gap + padding.x * 2,
                     ImGui::GetTextLineHeight() + padding.y * 2};
    interface.widgets("frame-performance","performance",[&]{return nlohmann::json{{"capabilities",nlohmann::json::array()},{"milliseconds",frame_ms},{"offset",0},{"kind","split"},{"size",{size.x,size.y}}};},[](const auto &){return nlohmann::json{{"accepted",false}};});
    return size;
}
static float draw_arena_scoreboard(ContentInterface &interface,World &world, CameraRig &camera, bool paused, float margin,
                                  float available_width) {
    const auto request = draw_content_arena_score(interface,world, paused, {}, margin + available_width, true);
    if (request.team >= 0) {
        world.release();
        camera.focus(world.deployment_position(request.team), 40);
    }
    if (request.control >= 0)
        camera.focus(world.arena_match()->controls()[request.control].point, 26);
    return request.bottom - margin;
}

UiRequests draw_ui(UiState &ui, World &world, Renderer &renderer, Audio &audio, CameraRig &camera,
                   Input &input, Settings &settings, AppRuntime &runtime, int width, int height, double frame_ms) {
    ui.sync_spectator(world);camera.overview_insets={};
    const auto counter=settings.show_fps && frame_ms>0?performance_counter(runtime.content_ui(),frame_ms):ImVec2{};
    if(runtime.console.open)return {};
    const auto *arena=world.arena_match();
    if(arena && arena->complete())return draw_content_arena_results(ui,world,runtime);
    if(ui.menu)return draw_shell(ui,world,camera,settings,input,runtime);
    const auto display=ImGui::GetIO().DisplaySize;const float font=ImGui::GetFontSize(),margin=font*.7f;
    const bool actor_view=ui.character_mode(world) || ui.spectated;const bool was_atlas=ui.atlas;
    const auto &space=world.terrain().space();
    const auto arena_height=arena && !actor_view && !was_atlas?
        draw_arena_scoreboard(runtime.content_ui(),world,camera,ui.paused,margin,display.x-margin*3-counter.x):0.f;
    const auto presentation=draw_content_sandbox(ui,world,camera,settings,input,runtime,
        {{"counter",{counter.x,counter.y}},{"arena_height",arena_height},{"aspect",static_cast<double>(width)/std::max(1,height)}},
        [&](const nlohmann::json &node) {
            const auto size=node.at("size")[0].get<float>();
            if(size<=0 || size>std::max(display.x,display.y))throw std::runtime_error("Invalid atlas dimensions");
            const auto *body=world.inspect(ui.spectated?ui.spectated:world.possessed());
            draw_world_atlas(world,renderer,size,node.value("watch",false)?ui.selected:Handle{},
                body?body->position:camera.target,nullptr,node.value("full_map",false) && !node.value("watch",false),ui.spectated,node.value("watch",false));
        });
    auto requests=presentation.requests;
    if(was_atlas)return requests;
    if(space.spherical() && !actor_view)
        camera.overview_insets={std::min(.75f,(presentation.side_width+margin*2)/display.x),std::min(.75f,presentation.top/display.y)};
    const auto view=camera.view(space,static_cast<double>(width)/std::max(1,height));
    if(actor_view && !world.combat_drill() && !ui.council && !ui.inspector) {
        const auto metrics=presentation.output.value("metrics",nlohmann::json::object());
        if(metrics.contains("controls")) {
            const auto &rect=metrics.at("controls");const auto map_width=sandbox_minimap_size(font,display)+ImGui::GetStyle().WindowPadding.x*2;
            draw_content_battle_score(runtime.content_ui(),world,ui.paused,
                {rect.at("x").get<float>()+rect.at("width").get<float>(),rect.at("y").get<float>()+rect.at("height").get<float>()},
                display.x-margin*2-std::max(map_width,counter.x));
        }
    }
    if(ui.spectated && !arena)requests.save|=draw_content_spectator_hud(runtime,ui,world,settings,input,false).save;
    if(ui.diplomacy)draw_content_diplomacy(ui,world,audio,runtime);
    if(ui.council) {
        const auto council=draw_content_council(ui,world,audio,settings,input,runtime,presentation.top);
        requests.save|=council.save;requests.rebuild|=council.rebuild;
        requests.combat_ai_changed|=council.combat_ai_changed;requests.spawn_roster_changed|=council.spawn_roster_changed;
        if(council.spawn_pauses)requests.spawn_pauses=council.spawn_pauses;
        if(council.rebuild)requests.map=council.map;
    }
    if(ui.inspector)draw_content_native_inspector(ui,world,renderer,view,camera,input,runtime,presentation.top,frame_ms);
    if(ui.help)draw_content_field_guide(ui,input,runtime);
    return requests;
}
static void draw_combat_aim(ImDrawList &draw, const World &world, const Actor &actor, const Camera &camera,
                            int width, int height, float unit, const MotionHistory *motion, double alpha,
                            const Input *input, AppRuntime *runtime) {
    const ImVec2 center{width * .5f, height * .5f};
    const auto &h = world.terrain().space();
    const auto &attack = world.catalog().attacks.at(world.catalog().units.at(actor.base).attack);
    const auto phase = actor.weapon.phase;
    const auto elapsed = actor.weapon.elapsed - (motion ? (1 - alpha) * limits::step : 0);
    const bool preparing = phase == WeaponPhase::Draw || phase == WeaponPhase::Charge || phase == WeaponPhase::Load;
    const double progress = phase == WeaponPhase::Draw ? charge_fraction(elapsed, bow_draw_time)
                            : phase == WeaponPhase::Charge ? magic_power(actor, attack, elapsed)
                            : phase == WeaponPhase::Load ? charge_fraction(elapsed, siege_load_time) : 0.;
    const ImU32 ivory = IM_COL32(248, 235, 195, 218), gold = IM_COL32(255, 210, 114, 255),
                sky = IM_COL32(158, 202, 255, 245), red = IM_COL32(255, 133, 104, 255),
                hostile = IM_COL32(255, 105, 85, 255), ally = IM_COL32(165, 249, 152, 255);
    const auto &siege = world.siege_aim();
    const auto &aim = world.weapon_aim();
    const ImU32 ink = siege && siege->too_close ? red : phase == WeaponPhase::Charge ? sky :
                      progress >= .999 || actor.guard_window_until > world.time() ? gold : ivory;
    const ImU32 reticle = aim.contact == AimContact::Hostile ? hostile : aim.contact == AimContact::Ally ? ally :
                          aim.contact == AimContact::Guarded ? gold :
                          aim.contact == AimContact::Neutral ? color({.88f, .76f, .49f}) : ink;
    const auto caption = [&](const char *label, float offset, ImU32 tint) {
        if(runtime)return;
        const float half_width = ImGui::CalcTextSize(label).x * .5f;
        const ImVec2 at{center.x - half_width, center.y + offset * unit};
        draw.AddText({at.x + unit, at.y + unit}, IM_COL32(15, 12, 9, 235), label);
        draw.AddText(at, tint, label);
    };
    if (const auto &point = world.judgment_aim()) {
        const auto mark = CameraRig::project(*point, camera, width, height);
        if (mark.visible) {
            const ImVec2 at{static_cast<float>(mark.x), static_cast<float>(mark.y)};
            draw_content_projection(draw,world.catalog(),"core:judgment",at,unit);
        }
    }
    if (world.catalog().units.at(actor.base).has(Capability::Judgment) && world.combat) {
        const double remaining = actor.secondary_ready_at - world.time();
        const auto key = input ? input->binding(Action::Secondary) : SDL_SCANCODE_UNKNOWN;
        const auto *name = SDL_GetScancodeName(key);
        char label[64];
        if (remaining > 0.)
            SDL_snprintf(label, sizeof(label), "Judgment  %.1f s", remaining);
        else if (!actor.god && actor.values.mana() + 1e-9 < judgment_mana)
            SDL_snprintf(label, sizeof(label), "Judgment needs %.0f mana", judgment_mana);
        else if (name && *name)
            SDL_snprintf(label, sizeof(label), "Judgment [%s]", name);
        else
            SDL_snprintf(label, sizeof(label), "Judgment");
        caption(label, 23, world.judgment_aim() ? gold : ivory);
    }
    for (const auto &modifier : actor.values.modifiers())
        if (modifier.source == judgment_modifier && modifier.value == Value::MoveSpeed &&
            modifier.expires > world.stats().ticks) {
            char label[40];
            SDL_snprintf(label, sizeof(label), "Slowed  %.1f s", (modifier.expires - world.stats().ticks) * limits::step);
            caption(label, 45, gold);
            break;
        }
    if (siege) {
        const ImU32 path_ink = siege->too_close ? IM_COL32(247, 119, 91, 196) : IM_COL32(248, 220, 159, 175);
        for (std::size_t i = 2; i + 1 < siege->arc.size(); i += 2) {
            const auto p = CameraRig::project(siege->arc[i], camera, width, height);
            if (p.visible)
                draw.AddCircleFilled({static_cast<float>(p.x), static_cast<float>(p.y)}, 2 * unit, path_ink, 8);
        }
        const auto impact = CameraRig::project(siege->end, camera, width, height);
        if (impact.visible) {
            const ImVec2 p{static_cast<float>(impact.x), static_cast<float>(impact.y)};
            draw.AddCircle(p, 7 * unit, ink, 20, 1.5f * unit);
            if (siege->contact)
                draw.AddCircleFilled(p, 2.2f * unit, ink, 8);
        }
        char label[72];
        if (siege->too_close)
            SDL_snprintf(label, sizeof(label), "Too close  %.1f m / %.0f m minimum", siege->range, attack.minimum_range);
        else if (siege->contact)
            SDL_snprintf(label, sizeof(label), "%.1f m%s", siege->range, progress < .999 ? "" :
                         siege->held ? "  Release to fire" : "  Tap to fire");
        else
            SDL_snprintf(label, sizeof(label), "No impact along arc");
        caption(label, 18, ink);
    }
    if (actor.aegis && actor.aegis->until > world.time()) {
        const int covered = static_cast<int>(std::count_if(actor.aegis->allies.begin(), actor.aegis->allies.end(),
                                                         [](Handle handle) { return static_cast<bool>(handle); }));
        char label[48];
        SDL_snprintf(label, sizeof(label), "Aegis  %.0f / %.0f   %d / 2 covered", actor.aegis->health, aegis_health, covered);
        caption(label, 27, gold);
    }
    if (actor.sneaking) {
        const auto threat = world.detection_threat(actor.handle);
        const char *label = "Hidden";
        char spotted_label[32];
        auto warning = sky;
        switch (threat.exposure) {
        case StealthExposure::Hidden:
            break;
        case StealthExposure::Searching:
            label = "Enemy searching";
            warning = gold;
            break;
        case StealthExposure::NearDetection:
            label = "Near detection";
            warning = gold;
            break;
        case StealthExposure::Spotted:
            label = "Spotted";
            if (threat.spotters > 1) {
                SDL_snprintf(spotted_label, sizeof(spotted_label), "Spotted by %u", threat.spotters);
                label = spotted_label;
            }
            warning = hostile;
            break;
        }
        if(!runtime) {
        const auto extent = ImGui::CalcTextSize(label);
        const ImVec2 at{center.x - extent.x * .5f, center.y + 33 * unit};
        draw.AddRectFilled({at.x - 7 * unit, at.y - 2 * unit},
                           {at.x + extent.x + 7 * unit, at.y + extent.y + 2 * unit},
                           IM_COL32(16, 19, 23, 230), 4 * unit);
        draw.AddText(at, warning, label);
        }
        if (const auto *observer = world.inspect(threat.observer)) {
            const auto bearing = h.log(actor.position, observer->position);
            const auto east = h.transport(camera.position, actor.position, camera.right);
            const auto forward = h.transport(camera.position, actor.position, camera.forward);
            const auto up = h.frame(actor.position).up;
            const auto ground_forward = forward - up * h.dot(forward, up);
            const double north = h.dot(bearing, ground_forward) / std::max(.001, h.norm(ground_forward));
            const float direction = static_cast<float>(std::atan2(h.dot(bearing, east), north)) -
                                    std::numbers::pi_v<float> * .5f;
            const auto tip = [&](float offset, float radius) {
                return ImVec2{center.x + std::cos(direction + offset) * radius * unit,
                              center.y + std::sin(direction + offset) * radius * unit};
            };
            const ImVec2 points[]{tip(-.28f, 19), tip(0, 26), tip(.28f, 19)};
            draw.AddPolyline(points, 3, IM_COL32(16, 19, 23, 245), 0, 6 * unit);
            draw.AddPolyline(points, 3, warning, 0, 2.75f * unit);
        }
    } else if (actor.sneak_vanish_ready && actor.weapon.phase == WeaponPhase::Idle) {
        caption("Sneak to vanish", 31, sky);
    } else if (world.catalog().units.at(actor.base).has(Capability::Sneak) &&
               !actor.sneak_vanish_ready && actor.combat_state.active(world.stats().ticks)) {
        caption("Sneak requires leaving combat", 31, gold);
    } else if (!actor.sneak_vanish_ready && actor.sneak_ready_at > world.time()) {
        char label[32];
        SDL_snprintf(label, sizeof(label), "Sneak ready in %.1f s", std::max(.1, actor.sneak_ready_at - world.time()));
        caption(label, 31, gold);
    }
    if(runtime) {
        nlohmann::json observed={{"capabilities",nlohmann::json::array()},{"unit",unit},{"judgment",nullptr},{"slow",nullptr},{"siege",nullptr},{"aegis",nullptr},{"sneak",nullptr},{"vanish_ready",actor.sneak_vanish_ready && actor.weapon.phase==WeaponPhase::Idle},{"sneak_cooldown",!actor.sneak_vanish_ready && actor.sneak_ready_at>world.time()?nlohmann::json(actor.sneak_ready_at-world.time()):nlohmann::json()}};
        observed["sneak_combat_blocked"]=world.catalog().units.at(actor.base).has(Capability::Sneak) &&
            !actor.sneak_vanish_ready && actor.combat_state.active(world.stats().ticks);
        if(world.catalog().units.at(actor.base).has(Capability::Judgment) && world.combat)observed["judgment"]={{"remaining",actor.secondary_ready_at-world.time()},{"need_mana",!actor.god && actor.values.mana()+1e-9<judgment_mana},{"mana",judgment_mana},{"key",SDL_GetScancodeName(input?input->binding(Action::Secondary):SDL_SCANCODE_UNKNOWN)},{"aimed",world.judgment_aim().has_value()}};
        for(const auto &modifier:actor.values.modifiers())if(modifier.source==judgment_modifier && modifier.value==Value::MoveSpeed && modifier.expires>world.stats().ticks){observed["slow"]=(modifier.expires-world.stats().ticks)*limits::step;break;}
        if(siege){const auto tint=ImGui::ColorConvertU32ToFloat4(ink);observed["siege"]={{"too_close",siege->too_close},{"range",siege->range},{"minimum",attack.minimum_range},{"contact",bool(siege->contact)},{"progress",progress},{"held",siege->held},{"color",{tint.x,tint.y,tint.z,tint.w}}};}
        if(actor.aegis && actor.aegis->until>world.time())observed["aegis"]={{"health",actor.aegis->health},{"maximum",aegis_health},{"covered",std::count_if(actor.aegis->allies.begin(),actor.aegis->allies.end(),[](Handle h){return bool(h);})}};
        if(actor.sneaking){const auto threat=world.detection_threat(actor.handle);observed["sneak"]={{"exposure",static_cast<unsigned>(threat.exposure)},{"spotters",threat.spotters}};}
        runtime->content_ui().widgets("aim-captions","aim-captions",[&]{return observed;},[](const auto &){return nlohmann::json{{"accepted",false}};});
    }
    const float radius = (preparing ? static_cast<float>(std::lerp(11., 6., progress)) : 3.4f) * unit;
    const bool lit = aim.contact != AimContact::None;
    const ImU32 outline = IM_COL32(15, 12, 9, 220);
    if (lit)
        draw.AddCircle(center, radius, outline, 24, 3.8f * unit);
    draw.AddCircle(center, radius, reticle, 24, (lit ? 2.1f : 1.3f) * unit);
    if (preparing && progress > 0) {
        const float start = -std::numbers::pi_v<float> * .5f;
        draw.PathArcTo(center, radius + 2.8f * unit, start, start + 2 * std::numbers::pi_v<float> *
                       static_cast<float>(progress), 28);
        draw.PathStroke(ink, 0, 1.4f * unit);
    } else if (!preparing) {
        draw.AddLine({center.x - radius * 2.6f, center.y}, {center.x - radius * 1.5f, center.y}, reticle, unit);
        draw.AddLine({center.x + radius * 1.5f, center.y}, {center.x + radius * 2.6f, center.y}, reticle, unit);
    }
    const auto &target_point = aim.lead ? aim.lead : aim.point;
    if (lit && target_point) {
        const auto p = CameraRig::project(*target_point, camera, width, height);
        if (p.visible) {
            const ImVec2 mark{static_cast<float>(p.x), static_cast<float>(p.y)};
            if (aim.contact == AimContact::Guarded) {
                draw.AddCircle(mark, 3.2f * unit, outline, 12, 2.8f * unit);
                draw.AddCircle(mark, 3.2f * unit, reticle, 12, 1.3f * unit);
            } else {
                draw.AddCircleFilled(mark, 3.2f * unit, outline, 12);
                draw.AddCircleFilled(mark, 2.2f * unit, reticle, 12);
            }
        }
    } else if (lit && aim.contact != AimContact::Guarded) {
        draw.AddCircleFilled(center, 1.55f * unit, reticle, 10);
    }
    const auto mark_patient = [&](Handle patient, bool ward) {
        const auto *other = world.inspect(patient);
        if (!other || patient == actor.handle)
            return;
        const auto pose = motion ? motion->pose(world, patient, alpha) : std::optional<MotionPose>{};
        const auto id = ward ? "core:ward" : "core:radiance";
        const auto at = h.offset(pose ? pose->position : other->position,0,content_projection_height(world.catalog(),id),0);
        const auto p = CameraRig::project(at, camera, width, height);
        if (!p.visible)
            return;
        const ImVec2 mark{static_cast<float>(p.x), static_cast<float>(p.y)};
        draw_content_projection(draw,world.catalog(),id,mark,unit);
    };
    mark_patient(world.ward_aim(), true);
    mark_patient(world.mend_aim(), false);
    if (actor.hurt_until > world.time()) {
        const auto direction = h.log(actor.position, actor.hurt_from);
        const auto frame = h.frame(actor.position, actor.facing_requested ? actor.facing_yaw : actor.yaw);
        const double x = -h.dot(direction, frame.east), y = -h.dot(direction, frame.north);
        if (std::hypot(x, y) > .01) {
            const float angle = static_cast<float>(std::atan2(y, x));
            const auto fade = static_cast<int>(220 * charge_fraction(actor.hurt_until - world.time(), hurt_recoil_time));
            draw.PathArcTo(center, 34 * unit, angle - .30f, angle + .30f, 10);
            draw.PathStroke(IM_COL32(250, 106, 84, fade), 0, 3 * unit);
        }
    }
    for (auto it = world.combat_texts().rbegin(); it != world.combat_texts().rend() && it->age < .42; ++it)
        if (it->target == actor.handle.ref && it->kind == CombatTextKind::Parry) {
            caption("Timed block", 18, gold);
            break;
        }
}

bool shows_nameplate(const World &world, const Actor &actor, int viewer_team) {
    if (viewer_team < 0)
        viewer_team = world.player_view_faction();
    if (actor.handle == world.possessed())
        return false;
    if (viewer_team < 0)
        return !actor.sneaking;
    const int relation = world.relation(viewer_team, actor.faction);
    return relation == 1 || (relation == -1 && !actor.sneaking);
}

static void draw_overhead_name(std::string_view label, float x, float top, float font_size, int relation, float opacity) {
    auto *draw = ImGui::GetBackgroundDrawList();
    auto *font = ImGui::GetFont();
    const auto *end = label.data() + label.size();
    const float width = font->CalcTextSizeA(font_size, FLT_MAX, 0., label.data(), end).x;
    const ImVec2 origin{std::round(x - width * .5f), std::round(top)};
    const float thickness = std::max(1.f, font_size * .058f);
    const auto outline = color({.025f, .025f, .018f}, .91f * opacity);
    for (const auto side : {ImVec2{-thickness, 0}, ImVec2{thickness, 0}, ImVec2{0, -thickness}, ImVec2{0, thickness}})
        draw->AddText(font, font_size, {origin.x + side.x, origin.y + side.y}, outline, label.data(), end);
    const auto tint = relation > 0 ? std::array{.49f, .98f, .35f} :
                      relation < 0 ? std::array{1.f, .35f, .30f} : std::array{.97f, .84f, .53f};
    draw->AddText(font, font_size, origin, color(tint, opacity), label.data(), end);
}

static constexpr float overhead_bar_half_width = 20.f;
static constexpr float overhead_bar_height = 4.f;
static constexpr float overhead_stack_height = 3 * overhead_bar_height + 2.f;

static void draw_overhead_bars(ImDrawList &draw, const ActorValues &values, float x, float top, float size,
                               float opacity, std::array<float, 3> faction_color) {
    const float left = x - overhead_bar_half_width * size;
    const float right = x + overhead_bar_half_width * size;
    const ImVec2 frame_min{left, top}, frame_max{right, top + overhead_stack_height * size};
    draw.AddRectFilled(frame_min, frame_max, color({.035f, .055f, .04f}, .94f * opacity), size);
    top += size;
    for (const auto pool : actor_pool_rows(values)) {
        const float bottom = top + overhead_bar_height * size;
        auto track = pool ? std::array{.15f, .17f, .16f} : std::array{.10f, .12f, .11f};
        std::array<float, 3> fill{};
        float fraction = 0.f;
        if (pool) {
            const auto index = static_cast<unsigned>(*pool);
            const auto &ids = pool_values[index];
            if (const auto maximum = values.effective(ids.capacity); maximum > 0.) {
                fill = pool_bar_styles[index].fill;
                track = {.055f + .20f * fill[0], .055f + .20f * fill[1], .055f + .20f * fill[2]};
                fraction = static_cast<float>(std::clamp(values.effective(ids.current) / maximum, 0., 1.));
            }
        }
        const float filled = std::lerp(left + size, right - size, fraction);
        if (fraction > 0.f)
            draw.AddRectFilled({left + size, top}, {filled, bottom}, color(fill, opacity));
        if (fraction < 1.f)
            draw.AddRectFilled({filled, top}, {right - size, bottom}, color(track, opacity));
        top = bottom;
    }
    draw.AddRect(frame_min, frame_max, color(faction_color, .75f * opacity), size);
}

static const char *amenity_prompt(PostActivity activity) {
    switch (activity) {
    case PostActivity::Sit: return "Sit";
    case PostActivity::Eat: return "Sit and eat";
    case PostActivity::Drink: return "Take a drink";
    case PostActivity::Sleep: return "Lie down";
    case PostActivity::Read: return "Read the ledger";
    case PostActivity::Smith: return "Work the anvil";
    case PostActivity::TendFire: return "Tend the hearth";
    case PostActivity::Pray: return "Kneel and pray";
    case PostActivity::Stock: return "Sort supplies";
    default: return nullptr;
    }
}

void draw_world_overlays(UiState &ui, World &world, const Camera &camera, const UiIcons &icons, const Settings &settings,
                         bool console_open,
                         const MotionHistory *motion, double alpha, int viewer_team, const Input *input,
                         bool reserve_selected_panel, const SpectatorView *spectator,
                         std::span<const OverheadName> custom_names, AppRuntime *runtime) {
    ui.nameplates_drawn = {};
    using Json=nlohmann::json;
    Json world_labels={{"capabilities",Json::array()},{"plates",Json::array()},{"texts",Json::array()},{"prompt",nullptr}};
    std::array<Handle,8> published_names{};
    const auto display = ImGui::GetIO().DisplaySize;
    const bool watching = viewer_team < 0 && !camera.spectator && !world.possessed() &&
                          !world.player_respawning() && !ui.fallen;
    const auto inset = reserve_selected_panel ? std::min(ImGui::GetFontSize() * 21.f, display.x * .43f) + 12.f : 0.f;
    draw_combat_inspector(ui.combat_inspector, world, watching ? ui.selected : Handle{},
                           !ui.blocking() && !ui.inspector && !console_open, camera, inset, runtime);
    if (ui.menu)
        return;
    if (input && !ui.blocking() && !ui.inspector && !console_open) {
        const auto viewed = spectator ? ui.spectated : world.possessed();
        if (viewed) {
            const bool interactive=!spectator && !ui.paused && !input->binding();
            if(runtime)draw_content_character_hud(*runtime,world,viewed,*input,settings,!ui.controller.empty(),interactive,ui.player_target);
            else draw_character_hud(world,viewed,*input,icons,!ui.controller.empty(),interactive);
        }
    }
    auto *draw = ImGui::GetBackgroundDrawList();
    // Projection must use logical coordinates, matching ImGui's draw lists on HiDPI windows.
    const int width = static_cast<int>(std::round(display.x));
    const int height = static_cast<int>(std::round(display.y));
    const float unit = ImGui::GetFontSize() / 20.f;
    const auto &space = world.terrain().space();
    const double range = world.terrain().recipe().fog_density > 0 ? 50. : 84.;
    const auto *observer = world.inspect(camera.spectator);
    const Handle viewed_actor = observer ? observer->handle : world.possessed();
    const int team = observer ? observer->faction : viewer_team < 0 ? world.player_view_faction() : viewer_team;
    if (input && !ui.blocking() && !ui.paused && !console_open) {
        if (const auto *actor = world.inspect(world.possessed())) {
            const char *label = nullptr;
            if (actor->activity) {
                const auto &use = *actor->activity;
                if (use.phase != ActivityPhase::Leave)
                    label = use.phase == ActivityPhase::Approach ? "Cancel" :
                            seated_activity(use.pose.activity) || use.pose.activity == PostActivity::Sleep ||
                                use.pose.activity == PostActivity::Pray ? "Get up" : "Stop";
            } else if (const auto *station = world.nearby_amenity(actor->handle))
                label = amenity_prompt(station->pose.activity);
            const auto key = input->binding(Action::Activate);
            if (label && (key != SDL_SCANCODE_UNKNOWN || !ui.controller.empty())) {
                const auto binding = ui.controller.empty() ? SDL_GetScancodeName(key) : "X / Square";
                const auto prompt = std::string(binding) + "   " + label;
                if(runtime)world_labels["prompt"]=prompt;
                else {
                const auto size = ImGui::CalcTextSize(prompt.c_str());
                const ImVec2 at{(display.x - size.x) * .5f, display.y * .80f};
                draw->AddRectFilled({at.x - 13 * unit, at.y - 6 * unit},
                                    {at.x + size.x + 13 * unit, at.y + size.y + 6 * unit}, IM_COL32(12, 23, 19, 235),
                                    5 * unit);
                draw->AddText(at, IM_COL32(246, 233, 194, 255), prompt.c_str());
                }
            }
        }
    }
    if (settings.overhead_resource_bars || settings.nameplates) {
        struct Candidate {
            const Actor *actor;
            h3::Vec chest;
            Projection head;
            double distance, weight;
            bool name, bar;
        };
        std::array<Candidate, 8> best{};
        const double far = space.distance_limit(range);
        for (const auto handle : world.actors())
            if (const auto *actor = world.inspect(handle); actor && handle != viewed_actor &&
                space.distance_key(camera.position, actor->position) < far &&
                world.visible_to_player(*actor, viewer_team, camera.spectator)) {
                const auto pose = motion ? motion->pose(world, handle, alpha) : std::optional<MotionPose>{};
                const auto feet = pose ? pose->position : actor->position;
                const auto &unit_def = world.catalog().units.at(actor->base);
                const auto &animal = unit_def.animal;
                const auto chest = animal ? animal_body_center(space, *animal, feet, pose ? pose->yaw : actor->yaw)
                                           : space.offset(feet, 0, 1.65, 0);
                const auto local = camera.coordinates(chest);
                const double depth = local[3];
                if (depth <= 0)
                    continue;
                const double distance = space.dist(camera.position, chest);
                const double aim = std::hypot(local[1], local[2]) / depth;
                const double focus = std::lerp(.62, .055, std::clamp((distance - 5) / (range - 5), 0., 1.));
                const double health = actor->values.health() / actor->values.effective(Value::MaxHealth);
                const bool selected = handle == ui.selected || handle == ui.player_target;
                const bool name = settings.nameplates && (animal ? selected : shows_nameplate(world, *actor, team));
                const bool concealed_hostile = actor->sneaking && team >= 0 && world.relation(team, actor->faction) == -1;
                const bool bar = settings.overhead_resource_bars && !concealed_hostile && (!animal || selected || health < .999);
                if (!name && !bar)
                    continue;
                const double angle = focus * (health < .999 || selected ? 1. : .45);
                const double weight = (name ? 1. : std::clamp(3.2 * (1 - aim / angle), 0., 1.)) *
                                      std::clamp((range - distance) / 12, 0., 1.);
                if (weight <= .01)
                    continue;
                const double label_height = animal ? animal->body_center[1] + animal->body_radii[1] + .24 :
                                                     std::max(2.33, 2 * unit_def.radius + .42);
                const auto head = CameraRig::project(space.offset(feet, 0, label_height, 0), camera, width, height);
                if (!head.visible || head.x < 0 || head.x > width || head.y < 0 || head.y > height)
                    continue;
                auto candidate = Candidate{actor, chest, head, distance, weight, name, bar};
                for (auto &slot : best)
                    if (!slot.actor || candidate.distance < slot.distance) {
                        std::swap(slot, candidate);
                        if (!candidate.actor)
                            break;
                    }
            }
        std::array<std::array<float, 4>, 8> drawn{};
        std::size_t drawn_count = 0;
        for (const auto &candidate : best) {
            const auto *actor = candidate.actor;
            if (!actor)
                break;
            auto &cached = ui.bar_visibility[actor->handle.ref % ui.bar_visibility.size()];
            const auto tick = world.stats().ticks;
            if (cached.actor != actor->handle || tick > cached.tick + 7 ||
                space.dist(cached.eye, camera.position) > 1.3 || space.dist(cached.point, candidate.chest) > .9)
                cached = {actor->handle, camera.position, candidate.chest, tick,
                          world.visible_at(camera.position, candidate.chest)};
            if (!cached.clear)
                continue;
            const float x = static_cast<float>(candidate.head.x), y = static_cast<float>(candidate.head.y);
            const float size = unit * static_cast<float>(std::clamp(1.03 - candidate.distance / 145, .58, 1.));
            const float opacity = static_cast<float>(candidate.weight);
            const auto &unit_def = world.catalog().units.at(actor->base);
            const float font_size = 21.f * unit * static_cast<float>(std::clamp(1.08 - candidate.distance / 175., .75, 1.));
            const float bar_bottom = y + 3 * size;
            const float bar_top = bar_bottom - overhead_stack_height * size;
            std::string label;
            ImVec2 extent{};
            if (candidate.name) {
                const auto custom = std::ranges::find(custom_names, actor->handle, &OverheadName::actor);
                label = custom != custom_names.end() ? std::string(custom->label) :
                        unit_def.animal ? unit_def.name : world.chat_speaker(*actor);
                extent = ImGui::GetFont()->CalcTextSizeA(font_size, FLT_MAX, 0., label.data(), label.data() + label.size());
            }
            const float top = (candidate.bar ? bar_top : y) - extent.y - 2 * size;
            const float half = std::max(candidate.bar ? overhead_bar_half_width * size : 0.f, extent.x * .5f) + 5 * size;
            const std::array bounds{x - half, candidate.name ? top - 2 * size : bar_top - size,
                                    x + half, candidate.bar ? bar_bottom + size : y + size};
            const auto overlap = [&](const auto &other) {
                return bounds[0] < other[2] && bounds[2] > other[0] &&
                       bounds[1] < other[3] && bounds[3] > other[1];
            };
            if (std::any_of(drawn.begin(), drawn.begin() + drawn_count, overlap))
                continue;
            if(runtime) {
                const auto tint=unit_def.animal?std::array{.88f,.76f,.49f}:world.catalog().factions[actor->faction].color;
                world_labels["plates"].push_back({{"id",drawn_count},{"name",candidate.name},{"bar",candidate.bar},{"label",label},{"x",x},{"size",size},
                    {"font",font_size},{"name_origin",{std::round(x-extent.x*.5f),std::round(top)}},{"bar_top",bar_top},{"opacity",opacity},
                    {"relation",team<0?0:world.relation(team,actor->faction)},{"color",tint},{"pools",observe_actor_pool_rows(*actor)}});
                if(candidate.name)published_names[drawn_count]=actor->handle;
            } else {
            if (candidate.name) {
                ui.nameplates_drawn[drawn_count] = actor->handle;
                draw_overhead_name(label, x, top, font_size, team < 0 ? 0 : world.relation(team, actor->faction), opacity);
            }
            if (candidate.bar) {
                const auto tint = unit_def.animal ? std::array{.88f, .76f, .49f} :
                                                   world.catalog().factions[actor->faction].color;
                draw_overhead_bars(*draw, actor->values, x, bar_top, size, opacity, tint);
            }
            }
            drawn[drawn_count++] = bounds;
        }
    }
    unsigned visible_text = 0;
    const auto epoch = world.epoch();
    for (auto it = world.combat_texts().rbegin(); it != world.combat_texts().rend() && visible_text < 16; ++it) {
        const auto &item = *it;
        const double distance = space.dist(camera.position, item.position);
        if (distance > std::min(46., range) || item.target == viewed_actor.ref)
            continue;
        if (const auto *actor = world.inspect(world.resolve(item.target));
            actor && !world.visible_to_player(*actor, viewer_team, camera.spectator))
            continue;
        const double age = item.age / 1.05;
        const auto projected = CameraRig::project(space.offset(item.position, 0, .42 + age * 1.20, 0),
                                                   camera, width, height);
        const bool point_near_top = distance < 4 && projected.depth > 0 &&
                                    projected.x > 14 && projected.x < width - 14 && projected.y < height * .25;
        if (!projected.visible && !point_near_top)
            continue;
        auto &cached = ui.text_visibility[item.sequence % ui.text_visibility.size()];
        if (cached.sequence != item.sequence || cached.epoch != epoch || space.dist(cached.eye, camera.position) > 1.15)
            cached = {item.sequence, epoch, camera.position, world.visible_at(camera.position, item.position)};
        if (!cached.clear)
            continue;
        ++visible_text;
        const float fade = static_cast<float>(std::clamp((1 - age) * 2.5, 0., 1.));
        const bool blocked = item.kind == CombatTextKind::Block, healing = item.kind == CombatTextKind::Healing;
        const bool parried = item.kind == CombatTextKind::Parry, ward = item.kind == CombatTextKind::Ward;
        const bool aegis = item.kind == CombatTextKind::Aegis;
        const auto ink = blocked || ward ? std::array{.71f, .87f, 1.f} : healing ? std::array{.53f, 1.f, .46f}
                                                                        : std::array{1.f, .79f, .31f};
        char label[24];
        if (aegis)
            SDL_snprintf(label, sizeof(label), "Aegis %.0f", item.amount);
        else if (ward)
            SDL_snprintf(label, sizeof(label), "Ward %.0f", item.amount);
        else if (blocked || parried)
            SDL_snprintf(label, sizeof(label), "%s", parried ? "Timed block" : "Block");
        else
            SDL_snprintf(label, sizeof(label), healing ? "+%.0f" : "%.0f", item.amount);
        const float size = ImGui::GetFontSize() * static_cast<float>(std::clamp(1.16 - distance / 115, .81, 1.12));
        const float sway = (static_cast<int>(item.sequence % 5) - 2) * unit * 5.f;
        const float text_width = ImGui::CalcTextSize(label).x * size / ImGui::GetFontSize();
        const ImVec2 p{static_cast<float>(projected.x) + sway * static_cast<float>(.7 + age) - text_width * .5f,
                       std::max(display.y * .16f, static_cast<float>(projected.y) - size * .5f)};
        if(runtime)world_labels["texts"].push_back({{"kind",static_cast<unsigned>(item.kind)},{"amount",item.amount},{"age",age},{"font",size},{"pos",{p.x,p.y}}});
        else {
            draw->AddText(ImGui::GetFont(), size, {p.x + unit, p.y + unit}, color({.06f, .04f, .035f}, fade), label);
            draw->AddText(ImGui::GetFont(), size, p, color(ink, fade), label);
        }
    }
    if(runtime) {
        const auto output=draw_content_world_labels(*runtime,world_labels);const auto names=output.value("names",Json::array());
        if(names.is_array() && names.size()<=published_names.size())for(const auto &id:names)
            if(id.is_number_unsigned() || id.is_number_integer()) {
                const auto index=id.get<std::int64_t>();if(index>=0 && index<static_cast<std::int64_t>(published_names.size()))ui.nameplates_drawn[index]=published_names[index];
            }
    }
    const auto selection = console_open || !world.possessed() ? ui.selected : ui.player_target;
    if (const auto selected = world.object(selection); selected && (console_open || selection != camera.spectator)) {
        ImVec2 points[49];
        int used = 0;
        const double radius = std::max(1.3, selected->radius + .35);
        const auto pose = motion ? motion->pose(world, selected->handle, alpha) : std::optional<MotionPose>{};
        const auto position = pose ? pose->position : selected->position;
        for (int i = 0; i <= 48; ++i) {
            const double angle = i * 2 * std::numbers::pi / 48;
            const auto p = CameraRig::project(
                space.offset(position, std::cos(angle) * radius, .15, std::sin(angle) * radius), camera,
                width, height);
            if (p.visible)
                points[used++] = {static_cast<float>(p.x), static_cast<float>(p.y)};
        }
        if (used > 2)
            draw->AddPolyline(points, used, IM_COL32(255, 229, 150, 240), ImDrawFlags_None, 2 * unit);
    }
    if (ui.show_paths)
        for (const auto &squad : world.squads()) {
            const auto from = CameraRig::project(squad.center, camera, width, height);
            const auto to = CameraRig::project(squad.objective, camera, width, height);
            if (from.visible && to.visible)
                draw->AddLine({static_cast<float>(from.x), static_cast<float>(from.y)},
                              {static_cast<float>(to.x), static_cast<float>(to.y)},
                              color(world.catalog().factions[squad.faction].color, .65f), 1.3f * unit);
        }
    if (!console_open && !ui.blocking() && !ui.inspector) {
        if (spectator) {
            const auto aim = CameraRig::project(spectator->aim_point, camera, width, height);
            if (aim.visible) {
                const ImVec2 center{static_cast<float>(aim.x), static_cast<float>(aim.y)};
                draw->AddCircle(center, 5.f * unit, IM_COL32(19, 24, 21, 220), 16, 3.f * unit);
                draw->AddCircle(center, 5.f * unit, IM_COL32(244, 229, 190, 230), 16, 1.3f * unit);
                draw->AddCircleFilled(center, unit, IM_COL32(244, 229, 190, 230), 8);
            }
        } else if (const auto *actor = world.inspect(world.possessed()))
            draw_combat_aim(*draw, world, *actor, camera, width, height, unit, motion, alpha, input, runtime);
    }
}
} // namespace curved
