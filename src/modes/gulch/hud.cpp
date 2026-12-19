#include "ui/interface_spectator.hpp"
#include "ui/interface_session.hpp"
#include "modes/gulch/hud.hpp"
#include "modes/gulch/interface_hud.hpp"
#include <nlohmann/json.hpp>
#include <stdexcept>
#include "ui/character_hud.hpp"
#include "ui/graphics_settings.hpp"
#include "app/input.hpp"
#include "app/runtime.hpp"
#include "ui/map_marker.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace curved::gulch {
namespace {
constexpr ImU32 shadow = IM_COL32(22, 24, 22, 255);
constexpr std::array supply_labels{"Speed", "Restoration", "Fury"};
constexpr std::array lane_labels{"Tunnel", "Ramp", "Graveyard path"};

ImVec4 team_color(const Match &match, int team) {
    const auto &c = match.world().catalog().factions[team].color;
    return {std::min(c[0] + .12f, 1.f), std::min(c[1] + .12f, 1.f), std::min(c[2] + .12f, 1.f), 1.f};
}

bool map_hover(ImVec2 point, float radius) {
    const auto mouse = ImGui::GetMousePos();
    return ImGui::IsWindowHovered() && std::hypot(mouse.x - point.x, mouse.y - point.y) < radius;
}

void marker(ImDrawList &draw, ImVec2 p, float r, ImU32 color) {
    const auto diamond = [&](float size, ImU32 ink) {
        draw.AddQuadFilled({p.x, p.y - size}, {p.x + size, p.y}, {p.x, p.y + size}, {p.x - size, p.y}, ink);
    };
    diamond(r + 1.5f, shadow);
    diamond(r, color);
}

void map_view(const Match &match, const Battlefield &field, const Renderer &renderer, const Camera &camera,
              ImVec2 size, bool large,bool interactive=true) {
    const auto hovered=[&](ImVec2 p,float radius){return interactive && map_hover(p,radius);};
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + size.x, origin.y + size.y};
    auto &draw = *ImGui::GetWindowDrawList();
    const auto &space = field.terrain.space();
    const auto chart = [&](h3::Vec p) {
        const auto [west, north] = field.terrain.overview_coordinates(p);
        return ImVec2{origin.x + size.x * (.5f - float(west * half_length / (2 * half_width))),
                      origin.y + size.y * (.5f - float(north * .5))};
    };
    constexpr float uv_width = static_cast<float>(.46 * half_width / half_length);
    draw.AddImage(static_cast<ImTextureID>(renderer.atlas_texture()), origin, end, {.5f + uv_width, .96f},
                  {.5f - uv_width, .04f});
    draw.PushClipRect(origin, end, true);
    const auto &world = match.world();
    const auto viewer = camera.spectator ? camera.spectator : world.possessed();
    const auto *viewer_actor = world.inspect(viewer);
    const int viewer_team = viewer_actor ? viewer_actor->faction : match.player_team();
    if (large) {
        for (int team = 0; team < team_count; ++team)
            for (const auto lane : {Lane::Tunnel, Lane::Ramp, Lane::Graveyard}) {
                const auto path = approach(team, lane);
                for (std::size_t i = 1; i < path.size(); ++i)
                    draw.AddLine(chart(path[i - 1].native(space)), chart(path[i].native(space)),
                                 lane == Lane::Tunnel ? IM_COL32(222, 188, 112, 242)
                                                      : IM_COL32(226, 220, 191, 158),
                                 lane == Lane::Tunnel ? 2.3f : 1.4f);
                const auto p = chart(path[path.size() / 2].native(space));
                if (hovered(p, 13.f))
                    ImGui::SetTooltip("%s", lane_labels[static_cast<unsigned>(lane)]);
            }
        for (int team = 0; team < team_count; ++team) {
            const auto path = roof_approach(team);
            for (std::size_t i = 1; i < path.size(); ++i)
                draw.AddLine(chart(path[i - 1].native(space)), chart(path[i].native(space)),
                             IM_COL32(161, 214, 220, 245), 2.0f);
            if (hovered(chart(path[path.size() / 2].native(space)), 10.f))
                ImGui::SetTooltip("Tunnel side exit to roof");
        }
    }
    if (large) {
        for (const auto body : world.actors())
            if (const auto *actor = world.inspect(body);
                actor && body != viewer && (viewer_team < 0 || viewer_team == actor->faction))
                draw.AddCircleFilled(chart(actor->position), 2.55f, ImGui::GetColorU32(team_color(match, actor->faction)), 8);
    } else {
        draw_minimap_actors(draw, world, camera.spectator, viewer_team, chart, 1.75f,
                            [&](int faction) { return ImGui::GetColorU32(team_color(match, faction)); });
    }
    for (int team = 0; team < team_count; ++team) {
        const auto color = ImGui::GetColorU32(team_color(match, team));
        const auto base = chart(field.flags[team]);
        const auto grave = chart(field.yards[team]);
        draw.AddCircleFilled(base, large ? 5.1f : 3.8f, shadow);
        draw.AddCircle(base, large ? 5.1f : 3.8f, color, 12, 1.4f);
        draw.AddLine({grave.x - 3, grave.y}, {grave.x + 3, grave.y}, color, 1.8f);
        draw.AddLine({grave.x, grave.y - 3}, {grave.x, grave.y + 3}, color, 1.8f);
        if (large && hovered(grave, 9.f))
            ImGui::SetTooltip("%s graveyard", world.catalog().factions[team].short_name.c_str());
        const auto &flag = match.flags()[team];
        const bool friendly_carrier = match.player_team() < 0 || match.player_team() == 1 - team;
        if (flag.state == FlagState::Home || flag.state == FlagState::Dropped ||
            (flag.state == FlagState::Carried && friendly_carrier))
            marker(draw, chart(flag.point), large ? 5.2f : 3.8f, color);
        if (large && interactive) {
            const char *label = bases[team].hall_name;
            const auto width = ImGui::CalcTextSize(label).x;
            const auto lift = team == 0 ? -25.f : 8.f;
            draw.AddRectFilled({base.x - width * .5f - 4, base.y + lift - 2},
                               {base.x + width * .5f + 4, base.y + lift + ImGui::GetTextLineHeight()},
                               IM_COL32(21, 24, 23, 218), 3.f);
            draw.AddText({base.x - width * .5f, base.y + lift}, color, label);
        }
    }
    if (large)
        for (std::size_t i = 0; i < supplies.size(); ++i) {
            const auto p = chart(field.pickups[i]);
            const auto ink =
                match.supply_available(i) ? IM_COL32(245, 207, 119, 255) : IM_COL32(196, 173, 111, 170);
            draw.AddCircleFilled(p, 3.1f, ink);
            if (hovered(p, 7.f))
                ImGui::SetTooltip("%s", supply_labels[static_cast<unsigned>(supplies[i].type)]);
        }
    if (viewer_actor)
        draw_player_marker(draw, space, viewer_actor->position, viewer_actor->yaw, chart,
                           large ? 1.f : .75f * minimap_player_scale);
    else if (match.player_team() < 0 && match.phase() == Phase::Battle)
        draw.AddCircle(chart(camera.position), 4.f, IM_COL32(249, 236, 195, 210), 12, 1.4f);
    draw.AddText({origin.x + 7, origin.y + 5}, IM_COL32(239, 233, 213, 243), "N");
    draw.PopClipRect();
    draw.AddRect(origin, end, IM_COL32(155, 132, 86, 220));
    ImGui::Dummy(size);
}

void team_picker(HudState &state, const Match &match, HudRequest &request, float unit, float width = 0) {
    const auto &catalog = match.world().catalog();
    if (width == 0)
        width = 252 * unit;
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo("##class", catalog.units.at(roles[state.role]).name.c_str())) {
        for (std::size_t i = 0; i < roles.size(); ++i)
            if (ImGui::Selectable(catalog.units.at(roles[i]).name.c_str(), i == state.role))
                state.role = i;
        ImGui::EndCombo();
    }
    for (int team = 0; team < team_count; ++team) {
        const auto c = team_color(match, team);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{c.x * .34f, c.y * .36f, c.z * .37f, 1.f});
        const auto label = "Join " + catalog.factions[team].name;
        ImGui::BeginDisabled(!match.world().spawn_class_allowed(team, roles[state.role]));
        if (ImGui::Button(label.c_str(), {width, 34 * unit}))
            request.join = team;
        ImGui::EndDisabled();
        ImGui::PopStyleColor();
    }
}

void session_menu(HudState &state, Settings &settings, const Match &match, Input &input, AppRuntime &runtime,
                  HudRequest &request, float unit) {
    const bool opening = match.phase() == Phase::Deployment;
    auto content = session_content(match.world(), roles, state.role, team_count,
        [&](std::size_t role) { state.role = static_cast<std::size_t>(role); }, [&](int team) { request.join = team; });
    content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_ai_changed|=combat; request.spawn_roster_changed|=spawn; request.save|=combat||spawn; };
    content.message = state.combat_ai_error;
    content.can_join = [&](int team) { (void)team; return opening || match.player_team()<0; };
    const SessionMenuOptions options{.window = "Gulch menu", .session = title.data(),
                                     .watch = "Watch the battle", .started = !opening, .map = true, .content = &content};
    const auto menu = draw_session_menu(state.menu_navigation, options, settings, input, runtime, [&] {
        if (!opening && match.player_team() >= 0) {
            ImGui::TextWrapped("Spectate before choosing another team.");
            request.watch = ImGui::Button("Spectate", {-1, 0});
        } else
            team_picker(state, match, request, unit, -1);
    }, [&] {
        const auto changes = draw_team_settings(settings, match.world(), runtime.combat_models, team_count, roles);
        request.combat_ai_changed = changes.combat;
        request.spawn_roster_changed = changes.spawn;
        request.save |= changes.combat || changes.spawn;
        if (!state.combat_ai_error.empty())
            ImGui::TextWrapped("%s", state.combat_ai_error.c_str());
    });
    request.resume |= menu.resume;
    request.watch |= menu.watch;
    if (menu.map)
        state.map = true;
    request.title |= menu.exit;
    request.save |= menu.save;
}
} // namespace

HudRequest draw_hud(HudState &state, Settings &settings, const Match &match, const Battlefield &field,
                    const Renderer &renderer, const Camera &camera, UiState &shell, Input &input, AppRuntime &runtime) {
    const bool opening=match.phase()==Phase::Deployment,ended=match.phase()==Phase::Complete;
    SpectatorHud spectator;
    if(!opening && !ended && !state.map && !state.paused && !state.scores && match.player_team()<0)
        spectator=draw_content_spectator_hud(runtime,shell,match.world(),settings,input);
    auto request=draw_content_hud(state,match,field,input,runtime,spectator.visible,[&](const nlohmann::json &node) {
        const auto size=node.at("size").get<std::array<float,2>>();const auto display=ImGui::GetIO().DisplaySize;
        if(size[0]<=0 || size[1]<=0 || size[0]>display.x*2 || size[1]>display.y*2)throw std::runtime_error("Invalid map dimensions");
        map_view(match,field,renderer,camera,{size[0],size[1]},node.value("large",false),false);
    });
    request.save|=spectator.save;
    if(!state.map && !state.scores && !ended && (opening || state.paused))session_menu(state,settings,match,input,runtime,request,ImGui::GetFontSize()/17.f);
    return request;
}

} // namespace curved::gulch
