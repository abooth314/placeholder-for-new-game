#include "modes/stormglass/interface_hud.hpp"
#include "ui/interface_spectator.hpp"
#include "ui/interface_session.hpp"
#include "modes/stormglass/hud.hpp"
#include "modes/stormglass/map_projection.hpp"
#include "app/runtime.hpp"
#include "ui/map_marker.hpp"
#include "ui/ui.hpp"
#include <cmath>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved::stormglass {
namespace {

constexpr ImU32 mute = IM_COL32(191, 185, 213, 255);
constexpr ImU32 edge = IM_COL32(131, 127, 166, 235);
constexpr ImU32 amber = IM_COL32(252, 205, 128, 255);
constexpr std::array names{"Swiftness", "Renewal", "Fury"};

ImU32 faction_color(const Match &match, int team) {
    if (team < 0)
        return mute;
    const auto c = match.world().catalog().factions[team].color;
    return ImGui::ColorConvertFloat4ToU32({c[0], c[1], c[2], 1.});
}

void court_mark(ImDrawList &draw, ImVec2 p, float r, std::size_t index, ImU32 color) {
    if (index == 0) {
        draw.AddTriangleFilled({p.x,p.y-r*1.05f},{p.x-r,p.y-r*.1f},{p.x+r,p.y-r*.1f},color);
        draw.AddRectFilled({p.x-r*.60f,p.y-r*.13f},{p.x+r*.60f,p.y+r*.88f},color);
        draw.AddRectFilled({p.x-r*.83f,p.y+r*.62f},{p.x+r*.83f,p.y+r},color);
        draw.AddRectFilled({p.x-r*.14f,p.y+r*.40f},{p.x+r*.14f,p.y+r},IM_COL32(30,26,39,255));
    } else if (index == 1) {
        draw.AddTriangleFilled({p.x+r*.35f,p.y-r*1.2f},{p.x-r*.45f,p.y+r*.8f},{p.x+r*.2f,p.y+r*.7f},color);
        draw.AddTriangleFilled({p.x-r*.7f,p.y-r*.24f},{p.x-r,p.y+r},{p.x-r*.12f,p.y+r*.5f},color);
        draw.AddTriangleFilled({p.x+r*.9f,p.y+r*.15f},{p.x+r*.15f,p.y+r*.84f},{p.x+r,p.y+r},color);
    } else if (index == 2) {
        draw.AddRectFilled({p.x-r*.60f,p.y-r*.45f},{p.x+r*.6f,p.y+r*.35f},color);
        draw.AddRectFilled({p.x-r*.61f,p.y+r*.22f},{p.x-r*.16f,p.y+r},color);
        draw.AddRectFilled({p.x+r*.16f,p.y+r*.22f},{p.x+r*.61f,p.y+r},color);
        draw.AddLine({p.x-r*.45f,p.y-r*.3f},{p.x-r*.82f,p.y-r},color,1.8f);
        draw.AddLine({p.x+r*.45f,p.y-r*.3f},{p.x+r*.82f,p.y-r},color,1.8f);
        draw.AddCircleFilled({p.x,p.y-r*.10f},r*.22f,IM_COL32(30,26,39,255),6);
    } else {
        draw.AddTriangleFilled({p.x+r*.45f,p.y-r*1.3f},{p.x-r*.33f,p.y+r*.72f},{p.x+r*.33f,p.y+r*.72f},color);
        draw.AddRectFilled({p.x-r*.64f,p.y+r*.61f},{p.x+r*.64f,p.y+r},color);
        draw.AddLine({p.x-r*.28f,p.y-r*.11f},{p.x+r*.47f,p.y-r*.11f},color,2.1f);
    }
}

void flag_mark(ImDrawList &draw, ImVec2 p, float r, ImU32 color) {
    draw.AddCircleFilled(p, r * 1.22f, IM_COL32(22, 17, 33, 250), 12);
    draw.AddLine({p.x - r * .53f, p.y - r * .64f}, {p.x - r * .53f, p.y + r * .74f}, color, 1.4f);
    draw.AddTriangleFilled({p.x - r * .45f, p.y - r * .68f}, {p.x + r * .76f, p.y - r * .35f},
                           {p.x - r * .45f, p.y + r * .09f}, color);
}

void battle_map(const Match &match, const Battlefield &field, const Renderer &renderer, const Camera &camera,
                float size, bool large) {
    const auto from = ImGui::GetCursorScreenPos();
    const PaperMap paper(field.terrain);
    const float map_width = size * static_cast<float>(paper.aspect());
    const ImVec2 to{from.x + map_width, from.y + size};
    auto &draw = *ImGui::GetWindowDrawList();
    const auto project = [&](h3::Vec point) {
        const auto uv = paper.project(field.terrain.space(), point);
        return ImVec2{from.x + map_width * static_cast<float>(uv[0]),
                      from.y + size * static_cast<float>(uv[1])};
    };
    const auto &space = field.terrain.space();
    const auto atlas = paper.atlas_u();
    draw.AddImage(static_cast<ImTextureID>(renderer.atlas_texture()), from, to,
                  {static_cast<float>(atlas[0]), .96f}, {static_cast<float>(atlas[1]), .04f});
    draw.PushClipRect(from, to, true);
    for (const auto &bridge : field.bridges) {
        const auto a = project(bridge.deck(space, -bridge.half_length)), b = project(bridge.deck(space, bridge.half_length));
        draw.AddLine(a, b, IM_COL32(35, 18, 39, 255), large ? 5.3f : 3.2f);
        draw.AddLine(a, b, IM_COL32(201, 174, 198, 242), large ? 3.2f : 1.45f);
    }
    const auto &world = match.world();
    draw_minimap_actors(draw, world, camera.spectator, match.player_team(), project, large ? 2.35f : 1.42f,
        [&](int team) { return faction_color(match, team); });
    for (std::size_t i = 0; i < landmarks.size(); ++i) {
        const auto p = project(field.courts[i]);
        const auto &court = match.courts()[i];
        const auto tint = faction_color(match, court.owner);
        draw.AddCircleFilled(p, large ? 10.5f : 6.7f, IM_COL32(31, 24, 45, 248), 16);
        draw.AddCircle(p, large ? 10.5f : 6.7f, court.contested() ? amber : tint, 16, 1.2f);
        court_mark(draw, p, large ? 6.3f : 4.0f, i, tint);
        if (large) {
            const auto yard = project(field.yards[i]);
            if (court.owner >= 0 && court.population[1 - court.owner] == 0) {
                draw.AddLine({yard.x - 4, yard.y}, {yard.x + 4, yard.y}, tint, 1.7f);
                draw.AddLine({yard.x, yard.y - 4}, {yard.x, yard.y + 4}, tint, 1.7f);
            }
        }
    }
    for (int team = 0; team < teams; ++team) {
        const auto start = project(field.starts[team].origin);
        const auto c = faction_color(match, team);
        draw.AddRectFilled({start.x - 4.4f, start.y - 3}, {start.x + 4.4f, start.y + 3}, c, 1.f);

    }
    const auto &flag = match.flag();
    const auto mode = match.phase();
    if (mode == Phase::Preparation || mode == Phase::Deployment || flag.state == FlagState::Resetting)
        draw.AddCircle(project(field.flag_home), large ? 8.f : 5.f, mute, 10, 1.2f);
    else
        flag_mark(draw, project(flag.point), large ? 8.f : 5.5f, flag.team >= 0 ? faction_color(match, flag.team) : amber);
    if (large)
        for (std::size_t i = 0; i < caches.size(); ++i) {
            const auto at = project(field.supplies[i]);
            draw.AddCircleFilled(at, 3.2f, match.supply_available(i) ? amber : edge, 8);

        }
    const auto viewer = camera.spectator ? camera.spectator : world.possessed();
    if (const auto *actor = world.inspect(viewer))
        draw_player_marker(draw, space, actor->position, actor->yaw, project, large ? 1.05f : .82f);
    draw.PopClipRect();
    draw.AddRect(from, to, edge, 3.f);
    ImGui::Dummy({map_width, size});
}

void team_picker(HudState &hud, HudRequest &request, const Match &match) {
    const auto &catalog = match.world().catalog();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##Stormglass role", catalog.units.at(roles[hud.role]).name.c_str())) {
        for (std::size_t i = 0; i < roles.size(); ++i)
            if (ImGui::Selectable(catalog.units.at(roles[i]).name.c_str(), i == hud.role))
                hud.role = i;
        ImGui::EndCombo();
    }
    for (int team = 0; team < teams; ++team) {
        const auto tint = ImGui::ColorConvertU32ToFloat4(faction_color(match, team));
        ImGui::PushStyleColor(ImGuiCol_Button, {tint.x * .27f, tint.y * .31f, tint.z * .32f, 1.f});
        ImGui::BeginDisabled(!match.world().spawn_class_allowed(team, roles[hud.role]));
        if (game_menu_button(hud.navigation, ("Join " + catalog.factions[team].name).c_str()))
            request.join = team;
        hud.join_buttons[team] = ImGui::GetItemID();
        ImGui::EndDisabled();
        ImGui::PopStyleColor();
    }
}

} // namespace

std::string describe_event(const Match &match, ModeEvent e) {
    const auto team = e.team < 0 ? std::string{} : match.world().catalog().factions[e.team].short_name;
    switch (e.cue) {
    case Cue::Countdown: return {};
    case Cue::Start: return "The gates are open";
    case Cue::Neutralized: return std::string(match.site_name(e.site).data()) + " is neutral";
    case Cue::Taken: return team + " controls " + match.site_name(e.site).data();
    case Cue::FlagPicked: return team + " took the pennant";
    case Cue::FlagDropped: return team + " dropped the pennant";
    case Cue::FlagReturned: return "The pennant returned to the center";
    case Cue::Delivered: return team + " delivered the pennant at " + match.site_name(e.site).data() + "  +" + std::to_string(e.points);
    case Cue::Supply: return e.team == match.player_team() ? names[static_cast<std::size_t>(caches[e.site].type)] : "";
    case Cue::Result: return {};
    }
    return {};
}

HudRequest draw_hud(HudState &hud, const Match &match, const Battlefield &field, const Renderer &renderer,
                    const Camera &camera, UiState &shell, Settings &settings, Input &input, AppRuntime &runtime) {
    const auto display=ImGui::GetIO().DisplaySize;
    const bool deployment=match.phase()==Phase::Deployment,complete=match.phase()==Phase::Complete;
    auto request=draw_content_hud(hud,match,field,input,runtime,[&](const nlohmann::json &node) {
        const auto size=node.at("size").get<std::array<float,2>>();
        if(size[1]<=0 || size[1]>display.y*2 || size[0]<=0 || size[0]>display.x*2)throw std::runtime_error("Map dimensions are invalid");
        battle_map(match,field,renderer,camera,size[1],node.value("large",false));
    });
    if (!hud.map && !complete && (hud.menu || deployment)) {
        const auto &world = match.world();
        auto content = session_content(match.world(), roles, hud.role, teams,
            [&](std::size_t role) { hud.role = static_cast<std::size_t>(role); }, [&](int team) { request.join = team; });
        content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_settings|=combat; request.roster_settings|=spawn; request.spawn_pauses=pauses; };
        content.message = hud.bot_error;
        content.can_join = [&](int team) { (void)team; return match.player_team()<0; };
    const SessionMenuOptions options{.window = "Stormglass session", .session = title.data(),
            .started = !deployment, .map = true, .restart = true, .console = true, .content = &content};
        const auto menu = draw_session_menu(hud.navigation, options, settings, input, runtime, [&] {
            if (match.player_team() >= 0)
                request.watch = game_menu_button(hud.navigation, "Watch the battle");
            else
                team_picker(hud, request, match);
        }, [&] {
            const auto changes = draw_team_settings(settings, world, runtime.combat_models, teams, roles);
            request.combat_settings = changes.combat;
            request.roster_settings = changes.spawn;
            request.spawn_pauses = changes.pauses;
            if (!hud.bot_error.empty())
                ImGui::TextWrapped("%s", hud.bot_error.c_str());
        });
        request.resume = menu.resume;
        request.watch |= menu.watch;
        request.restart = menu.restart;
        request.exit = menu.exit;
        request.save = menu.save || request.combat_settings || request.roster_settings || request.spawn_pauses.has_value();
        request.map = menu.map;
        if (menu.console)
            runtime.console.set_open(true);
    } else if(!hud.map && !complete && !deployment && match.player_team()<0)
        request.save|=draw_content_spectator_hud(runtime,shell,match.world(),settings,input).save;

    return request;
}

} // namespace curved::stormglass
