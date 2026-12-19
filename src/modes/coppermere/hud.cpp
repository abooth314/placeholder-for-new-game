#include "ui/interface_spectator.hpp"
#include "ui/interface_session.hpp"
#include "modes/coppermere/hud.hpp"
#include "modes/coppermere/interface_hud.hpp"
#include "ui/character_hud.hpp"
#include "app/runtime.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/map_marker.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <span>

namespace curved::coppermere {
namespace {
constexpr ImVec4 neutral{.83f, .78f, .60f, 1.f}, gold{.96f, .79f, .43f, 1.f};
constexpr ImU32 outline = IM_COL32(21, 27, 22, 255);

ImVec4 team_color(const Match &match, int team) {
    if (team < 0 || team >= static_cast<int>(team_count))
        return neutral;
    const auto &color = match.world().catalog().factions[team].color;
    return {std::min(color[0] + .09f, 1.f), std::min(color[1] + .09f, 1.f), std::min(color[2] + .09f, 1.f), 1.f};
}

void diamond(ImDrawList &draw, ImVec2 point, float radius, ImU32 fill) {
    const auto shape = [&](float r, ImU32 ink) {
        draw.AddQuadFilled({point.x, point.y - r}, {point.x + r, point.y}, {point.x, point.y + r},
                           {point.x - r, point.y}, ink);
    };
    shape(radius + 1.5f, outline);
    shape(radius, fill);
}

// Silhouettes use a 20-pixel design grid so they read at score-strip size.
void atlas(const Match &match, const Battlefield &field, const Renderer &renderer, const Camera &camera,
           ImVec2 size, bool expanded, HudRequest &request,bool interactive=true) {
    auto &draw = *ImGui::GetWindowDrawList();
    const auto pos = ImGui::GetCursorScreenPos();
    const ImVec2 end{pos.x + size.x, pos.y + size.y};
    const auto &terrain = field.terrain;
    const auto &h = terrain.space();
    const auto corner_a = terrain.overview_coordinates(Location{-365, 259, 0}.native(h));
    const auto corner_b = terrain.overview_coordinates(Location{367, -244, 0}.native(h));
    constexpr float uv_scale = .46f;
    const auto uv = [](std::array<double, 2> point) {
        return ImVec2{.5f + uv_scale * float(point[0]), .5f + uv_scale * float(point[1])};
    };
    draw.AddImage(static_cast<ImTextureID>(renderer.atlas_texture()), pos, end, uv(corner_a), uv(corner_b));
    draw.PushClipRect(pos, end, true);
    const auto chart = [&](h3::Vec point) {
        const auto [x, z] = terrain.overview_coordinates(point);
        return ImVec2{pos.x + size.x * float((x - corner_a[0]) / (corner_b[0] - corner_a[0])),
                      pos.y + size.y * float((z - corner_a[1]) / (corner_b[1] - corner_a[1]))};
    };
    const auto &world = match.world();
    const auto viewer = camera.spectator ? camera.spectator : world.possessed();
    const auto *viewer_actor = world.inspect(viewer);
    const int team = viewer_actor ? viewer_actor->faction : match.player_team();
    const float unit = ImGui::GetStyle().FontScaleMain;
    const float r = (expanded ? 6.0f : 4.5f) * unit;
    for (const auto &crossing : crossings) {
        const auto center = crossing.center.native(h);
        const double end = crossing.half_span();
        const auto a = chart(h.offset(center, 0, 0, -end, crossing.yaw));
        const auto b = chart(h.offset(center, 0, 0, end, crossing.yaw));
        draw.AddLine(a, b, IM_COL32(207, 195, 159, 255), expanded ? 3.f : 1.5f);
    }
    if (expanded) {
        for (const auto handle : world.actors())
            if (const auto *actor = world.inspect(handle); actor && actor->faction < static_cast<int>(team_count) &&
                handle != viewer && (team < 0 || actor->faction == team))
                draw.AddCircleFilled(chart(actor->position), 2.15f, ImGui::GetColorU32(team_color(match, actor->faction)), 8);
    } else {
        draw_minimap_actors(draw, world, camera.spectator, team, chart, 1.75f,
                            [&](int faction) { return ImGui::GetColorU32(team_color(match, faction)); });
    }

    for (std::size_t i = 0; i < team_count; ++i) {
        const auto p = chart(field.starts[i].gate);
        draw.AddRectFilled({p.x - r, p.y - r}, {p.x + r, p.y + r}, ImGui::GetColorU32(team_color(match, int(i))), 1);
        draw.AddRect({p.x - r, p.y - r}, {p.x + r, p.y + r}, outline, 1);
    }
    const auto mouse = ImGui::GetMousePos();
    const auto hover = [&](ImVec2 p, float reach) {
        return interactive && expanded && ImGui::IsWindowHovered() && std::hypot(mouse.x - p.x, mouse.y - p.y) <= reach;
    };
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &site = field.objectives[i];
        const auto &control = match.rules().sites()[i];
        const int team = control.attacker < 0 ? control.owner : control.attacker;
        const auto p = chart(site.flag);
        diamond(draw, p, r, ImGui::GetColorU32(team_color(match, team)));
        if (match.incoming(match.player_team(), i))
            draw.AddCircle(p, r + 5.f, IM_COL32(243, 156, 86, 245), 16, 1.8f);
        if (control.attacker >= 0)
            draw.AddCircle(p, r + 3.f, ImGui::GetColorU32(gold), 16, 1.25f);
        if (expanded) {
            const auto name = match.objective_view().objectives[i].label.data();
            const auto width = ImGui::CalcTextSize(name).x;
            const ImVec2 label{p.x - width * .5f, p.y - r - ImGui::GetTextLineHeight() - 4};
            draw.AddRectFilled({label.x - 5, label.y - 2}, {label.x + width + 5, p.y - r - 3},
                               IM_COL32(21, 27, 22, 225), 3);
            draw.AddText(label, ImGui::GetColorU32(team_color(match, team)), name);
            const auto yard = chart(site.yard);
            const auto ink = ImGui::GetColorU32(team_color(match, control.secured()));
            draw.AddCircleFilled(yard, r * .59f, outline);
            draw.AddLine({yard.x - 3, yard.y}, {yard.x + 3, yard.y}, ink, 1.6f);
            draw.AddLine({yard.x, yard.y - 3}, {yard.x, yard.y + 3}, ink, 1.6f);
            if (match.supplies()[i].available &&
                (match.player_team() < 0 || control.secured() == match.player_team())) {
                const auto pickup = chart(site.pickup);
                draw.AddCircleFilled(pickup, r * .33f, ImGui::GetColorU32(gold));
                if (hover(pickup, 6 * unit))
                    ImGui::SetTooltip("%s", pickup_names[static_cast<std::size_t>(match.supplies()[i].type)]);
            }
        }
        if (hover(p, r + 6)) {
            if (control.attacker >= 0)
                ImGui::SetTooltip("%s claiming %s\n%u seconds to secure", match.world().catalog().factions[control.attacker].name.c_str(),
                                  match.objective_view().objectives[i].label.data(), unsigned((control.capture_at - match.now() + 29) / 30));
            else if (control.owner >= 0)
                ImGui::SetTooltip("%s holds %s", match.world().catalog().factions[control.owner].name.c_str(), match.objective_view().objectives[i].label.data());
            else
                ImGui::SetTooltip("%s is neutral", match.objective_view().objectives[i].label.data());
            if (match.player_team() < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                request.focus = site.flag;
        }
    }
    if (viewer_actor)
        draw_player_marker(draw, h, viewer_actor->position, viewer_actor->yaw, chart,
                           unit * (expanded ? 1.f : minimap_player_scale));
    else if (const auto yard = match.waiting_at())
        draw.AddCircle(chart(*yard), r + 3.f, IM_COL32(252, 249, 219, 255), 16, 2.f);
    else
        draw.AddCircle(chart(camera.position), r, IM_COL32(252, 249, 219, 220), 12, 1.5f);
    draw.AddText({pos.x + 8, pos.y + 5}, IM_COL32(245, 239, 213, 240), "N");
    draw.PopClipRect();
    ImGui::Dummy(size);
}

void session_menu(HudState &hud, Settings &settings, const Match &match, Input &input, AppRuntime &runtime, HudRequest &request) {
    const bool opening = match.phase() == Phase::Deployment;
    auto content = session_content(match.world(), roles, hud.role, team_count,
        [&](std::size_t role) { hud.role = static_cast<int>(role); }, [&](int team) { request.join = team; });
    content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_ai_changed|=combat; request.spawn_roster_changed|=spawn; request.save|=combat||spawn; };
    content.message = hud.combat_ai_error;
    if(opening) {
        content.parameters.push_back({"bonus-weekend","Bonus weekend rewards",match.rules().bonus_weekend()?1.:0.,0,1,true});
        content.set_parameter=[&](std::string_view,double value){request.bonus_weekend=value!=0;};
    }
    const SessionMenuOptions options{.window = "Coppermere menu", .session = title.data(),
                                     .watch = "Watch battle", .started = !opening, .restart = !opening, .content = &content};
    const auto menu = draw_session_menu(hud.menu_navigation, options, settings, input, runtime, [&] {
        const auto &units = match.world().catalog().units;
        ImGui::TextUnformatted("Class");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##role", units.at(roles[hud.role]).name.c_str())) {
            for (std::size_t i = 0; i < roles.size(); ++i)
                if (ImGui::Selectable(units.at(roles[i]).name.c_str(), int(i) == hud.role))
                    hud.role = int(i);
            ImGui::EndCombo();
        }
        for (int team = 0; team < int(team_count); ++team) {
            const auto tone = team_color(match, team);
            ImGui::PushStyleColor(ImGuiCol_Button, {tone.x * .45f, tone.y * .45f, tone.z * .45f, 1});
            ImGui::BeginDisabled(!match.world().spawn_class_allowed(team, roles[hud.role]));
            if (ImGui::Button(match.world().catalog().factions[team].name.c_str(), {-1, 0}))
                request.join = team;
            ImGui::EndDisabled();
            ImGui::PopStyleColor();
        }
    }, [&] {
        if (opening) {
            bool bonus = match.rules().bonus_weekend();
            if (ImGui::Checkbox("Bonus weekend rewards", &bonus))
                request.bonus_weekend = bonus;
        }
        const auto changes = draw_team_settings(settings, match.world(), runtime.combat_models, team_count, roles);
        request.combat_ai_changed = changes.combat;
        request.spawn_roster_changed = changes.spawn;
        request.save |= changes.combat || changes.spawn;
        if (!hud.combat_ai_error.empty())
            ImGui::TextWrapped("%s", hud.combat_ai_error.c_str());
    });
    request.resume |= menu.resume;
    request.watch |= menu.watch;
    request.restart |= menu.restart;
    request.return_to_title |= menu.exit;
    request.save |= menu.save;
}

} // namespace

void style_hud(float scale) {
    configure_hud_scale(scale);
    auto &style = ImGui::GetStyle();
    style.Colors[ImGuiCol_WindowBg] = {.075f, .10f, .083f, .94f};
    style.Colors[ImGuiCol_Border] = {.48f, .44f, .33f, .9f};
    style.Colors[ImGuiCol_Text] = {.95f, .93f, .86f, 1};
    style.Colors[ImGuiCol_TextDisabled] = {.73f, .72f, .65f, 1};
    style.Colors[ImGuiCol_Button] = {.25f, .28f, .20f, 1};
    style.Colors[ImGuiCol_ButtonHovered] = {.37f, .41f, .27f, 1};
    style.Colors[ImGuiCol_PlotHistogram] = gold;
}

HudRequest draw_hud(HudState &hud, Settings &settings, const Match &match, const Battlefield &field, const Renderer &renderer,
                    const Camera &camera, UiState &shell, Input &input, AppRuntime &runtime) {
    auto request=draw_content_hud(hud,match,field,camera,input,runtime,[&](const nlohmann::json &node) {
        const auto size=node.at("size").get<std::array<float,2>>();
        const auto display=ImGui::GetIO().DisplaySize;
        if(size[0]<=0 || size[1]<=0 || size[0]>display.x*2 || size[1]>display.y*2)throw std::runtime_error("Invalid map dimensions");
        HudRequest passive;
        atlas(match,field,renderer,camera,{size[0],size[1]},node.value("expanded",false),passive,false);
    });
    if(match.phase()==Phase::Complete || hud.scores || hud.map)return request;
    if(match.phase()==Phase::Deployment || hud.paused)session_menu(hud,settings,match,input,runtime,request);
    else if(match.player_team()<0)request.save|=draw_content_spectator_hud(runtime,shell,match.world(),settings,input).save;
    return request;
}

} // namespace curved::coppermere
