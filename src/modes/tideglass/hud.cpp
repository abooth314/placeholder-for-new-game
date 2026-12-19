#include "ui/interface_spectator.hpp"
#include "ui/interface_session.hpp"
#include "modes/tideglass/hud.hpp"
#include "modes/tideglass/interface_hud.hpp"
#include <nlohmann/json.hpp>
#include <stdexcept>
#include "app/runtime.hpp"
#include "ui/map_marker.hpp"
#include "ui/ui.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace curved::tideglass {
namespace {

constexpr ImU32 ink = IM_COL32(226, 230, 220, 255);
constexpr ImU32 muted = IM_COL32(183, 194, 185, 255);
constexpr ImU32 neutral = IM_COL32(217, 207, 169, 255);

ImU32 crew_color(const Match &match, int team) {
    if (team < 0)
        return neutral;
    const auto &color = match.world().catalog().factions[team].color;
    return ImGui::ColorConvertFloat4ToU32({color[0], color[1], color[2], 1.});
}

void glyph(ImDrawList &draw, ImVec2 p, float r, std::size_t site, ImU32 color) {
    const auto at = [&](float x, float y) { return ImVec2{p.x + x * r, p.y + y * r}; };
    const float stroke = std::max(1.15f, r * .19f);
    if (site == 0) {
        draw.AddQuad(at(-.31f,.72f),at(.31f,.72f),at(.18f,-.40f),at(-.18f,-.40f),color,stroke);
        draw.AddRect(at(-.42f,-.61f),at(.42f,-.34f),color,0,0,stroke);
        draw.AddTriangle(at(-.49f,-.63f),at(.49f,-.63f),at(0,-.93f),color,stroke);
        draw.AddLine(at(-.79f,-.4f),at(-.53f,-.4f),color,stroke);
        draw.AddLine(at(.53f,-.4f),at(.79f,-.4f),color,stroke);
    } else if (site == 1) {
        draw.AddCircle(at(0,-.12f),r*.61f,color,12,stroke);
        for(int spoke=0;spoke<8;++spoke) {
            const float a=spoke*float(std::numbers::pi)/4;
            draw.AddLine(at(0,-.12f),at(.60f*std::cos(a),-.12f+.60f*std::sin(a)),color,stroke*.75f);
        }
        draw.AddLine(at(-.8f,.72f),at(.8f,.72f),color,stroke);
        draw.AddLine(at(-.55f,.22f),at(-.55f,.72f),color,stroke);
        draw.AddLine(at(.55f,.22f),at(.55f,.72f),color,stroke);
    } else {
        const ImVec2 arch[]{at(-.73f, .70f), at(-.73f, -.16f), at(-.38f, -.65f), at(.38f, -.65f),
                            at(.73f, -.16f), at(.73f, .70f)};
        draw.AddPolyline(arch, 6, color, 0, stroke);
        draw.AddLine(at(-.87f, .70f), at(.87f, .70f), color, stroke);
        draw.AddLine(at(-.26f, .65f), at(-.26f, -.27f), color, stroke);
        draw.AddLine(at(.26f, .65f), at(.26f, -.27f), color, stroke);
    }
}

void post_badge(ImDrawList &draw, ImVec2 p, float radius, const Match &match, std::size_t site) {
    const auto &post = match.rules().sites()[site];
    const auto color = crew_color(match, post.owner);
    draw.AddCircleFilled(p, radius + 1.4f, IM_COL32(14, 24, 27, 255), 20);
    draw.AddCircle(p, radius, color, 20, 1.15f);
    glyph(draw, p, radius * .68f, site, color);
    if (post.challenger >= 0) {
        const float left = float(post.due - match.now()) / match.rules().content().claim;
        draw.PathArcTo(p, radius + 1.45f, -1.571f, -1.571f + 6.283f * left, 24);
        draw.PathStroke(crew_color(match, post.challenger), 0, 2.55f);
    }
}

void map_image(const Match &match, const Battlefield &field, const Renderer &renderer,
               const Camera &camera, float size, bool large) {
    const auto top = ImGui::GetCursorScreenPos();
    const ImVec2 bottom{top.x + size, top.y + size};
    auto &draw = *ImGui::GetWindowDrawList();
    const auto project = [&](h3::Vec point) {
        const auto [east, north] = field.terrain.overview_coordinates(point);
        return ImVec2{top.x + size * (.5f - float(east) * .5f), top.y + size * (.5f - float(north) * .5f)};
    };
    draw.AddImage(static_cast<ImTextureID>(renderer.atlas_texture()), top, bottom, {.96f, .96f}, {.04f, .04f});
    draw.PushClipRect(top, bottom, true);
    const auto &world = match.world();
    const auto viewer = camera.spectator ? camera.spectator : world.possessed();
    draw_minimap_actors(draw, world, camera.spectator, match.player_team(), project, large ? 2.6f : 1.45f,
                        [&](int team) { return crew_color(match, team); });
    for (std::size_t i = 0; i < crossings.size(); ++i) {
        const auto a = project(field.bridge_point(i, 0., -crossings[i].half_span));
        const auto b = project(field.bridge_point(i, 0., crossings[i].half_span));
        draw.AddLine(a, b, IM_COL32(23, 35, 33, 230), large ? 6.f : 3.f);
        draw.AddLine(a, b, neutral, large ? 3.4f : 1.5f);
        if (large)
            draw.AddText({b.x + 5, b.y}, ink, crossings[i].name);
    }
    const auto grave = [&](h3::Vec position, ImU32 color) {
        const auto p = project(position);
        const float d = large ? 4.5f : 2.5f;
        draw.AddLine({p.x - d, p.y}, {p.x + d, p.y}, color, 1.8f);
        draw.AddLine({p.x, p.y - d}, {p.x, p.y + d}, color, 1.8f);
    };
    for (std::size_t i = 0; i < field.bases.size(); ++i) {
        const auto color = crew_color(match, int(i));
        grave(field.bases[i].yard, color);
        if (large) {
            const auto p = project(field.bases[i].start.gate);
            draw.AddText({p.x + 8, p.y}, color, camps[i].name);
        }
    }
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &post = field.posts[i];
        const auto p = project(post.point);
        post_badge(draw, p, large ? 10.f : 5.3f, match, i);
        const int owner = match.rules().sites()[i].held_by();
        if (large || owner >= 0)
            grave(post.yard, crew_color(match, owner));
        if (large) {
            draw.AddText({p.x + 15, p.y - 7}, ink, match.objective_view().objectives[i].label.data());
            draw.AddCircleFilled(project(post.supply), 3.0f, match.pickup_available(i) ? neutral : muted, 8);
        }
    }
    if (const auto *actor = world.inspect(viewer))
        draw_player_marker(draw, field.terrain.space(), actor->position, actor->yaw, project,
                           large ? 1.25f : .90f);
    else if (const auto waiting = match.waiting_at())
        draw.AddCircle(project(*waiting), large ? 10.f : 5.8f, ink, 18, 1.4f);
    draw.AddText({top.x + 6, top.y + 4}, ink, "N");
    draw.PopClipRect();
    draw.AddRect(top, bottom, IM_COL32(137, 151, 131, 225), 0.f);
    ImGui::Dummy({size, size});
}

} // namespace

HudRequest draw_hud(HudState &hud, const Match &match, const Battlefield &field, const Renderer &renderer,
                    const Camera &camera, UiState &overlay, Input &input, Settings &settings,
                    AppRuntime &runtime, const std::string &combat_error) {
    auto request=draw_content_hud(hud,match,input,runtime,[&](const nlohmann::json &node) {
        const auto size=node.at("size")[0].get<float>();const auto display=ImGui::GetIO().DisplaySize;
        if(size<=0 || size>std::max(display.x,display.y))throw std::runtime_error("Invalid map dimensions");
        map_image(match,field,renderer,camera,size,node.value("large",false));
    });
    const auto &world=match.world();const auto &catalog=world.catalog();
    const bool deploying=match.phase()==Phase::Deployment,complete=match.phase()==Phase::Complete;
    if(hud.map)return request;
    if(!deploying && !complete && !hud.paused)request.save|=draw_content_spectator_hud(runtime,overlay,world,settings,input,match.player_team()<0).save;
    if(!complete && (deploying || hud.paused)) {
        auto content = session_content(match.world(), roles, hud.role, team_count,
            [&](std::size_t role) { hud.role = static_cast<std::size_t>(role); }, [&](int team) { request.join = team; });
        content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_changed|=combat; request.roster_changed|=spawn; request.pauses=pauses; request.save|=combat||spawn; };
        content.message = std::string(combat_error);
        content.character_note="Blitz rules - "+std::to_string(roster_size)+" per crew";
    const SessionMenuOptions options{.window = "Reach deployment", .session = title,
                                         .started = !deploying, .map = true, .restart = !deploying, .console = true, .content = &content};
        const auto menu = draw_session_menu(hud.menu, options, settings, input, runtime, [&] {
            game_menu_centered_text("Blitz rules - 8 per crew");
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::BeginCombo("##Reach class", catalog.units.at(roles[hud.role]).name.c_str())) {
                for (std::size_t i = 0; i < roles.size(); ++i)
                    if (ImGui::Selectable(catalog.units.at(roles[i]).name.c_str(), i == hud.role))
                        hud.role = i;
                ImGui::EndCombo();
            }
            for (int team = 0; team < int(team_count); ++team) {
                const auto name = "Join " + catalog.factions[team].name;
                ImGui::BeginDisabled(!world.spawn_class_allowed(team, roles[hud.role]));
                if (game_menu_button(hud.menu, name.c_str()))
                    request.join = team;
                ImGui::EndDisabled();
            }
        }, [&] {
            const auto changed = draw_team_settings(settings, world, runtime.combat_models, team_count, roles);
            request.roster_changed = changed.spawn;
            request.combat_changed = changed.combat;
            request.pauses = changed.pauses;
            request.save |= changed.spawn || changed.combat;
            if (!combat_error.empty())
                ImGui::TextWrapped("%s", combat_error.c_str());
        });
        hud.map |= menu.map;
        request.resume |= menu.resume;
        request.watch |= menu.watch;
        request.restart |= menu.restart;
        request.title |= menu.exit;
        request.console = menu.console;
        request.save |= menu.save;
    }
    return request;
}

} // namespace curved::tideglass
