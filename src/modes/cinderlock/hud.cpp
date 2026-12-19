#include "ui/interface_session.hpp"
#include "modes/cinderlock/hud.hpp"
#include "modes/cinderlock/interface_hud.hpp"
#include <nlohmann/json.hpp>
#include <stdexcept>
#include "app/runtime.hpp"
#include "ui/ui.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace curved::cinderlock {
namespace {

constexpr ImU32 backing = IM_COL32(17, 21, 25, 246);
constexpr ImU32 seam = IM_COL32(75, 85, 89, 255);
constexpr ImU32 light = IM_COL32(242, 228, 206, 255);
constexpr ImU32 gold = IM_COL32(230, 184, 115, 255);
constexpr ImU32 steel = IM_COL32(177, 182, 192, 255);

ImU32 team_color(const Match &match, int team) {
    if (team < 0)
        return steel;
    const auto rgb = match.world().catalog().factions[team].color;
    return ImGui::ColorConvertFloat4ToU32({rgb[0], rgb[1], rgb[2], 1.});
}

void text(ImDrawList &draw, ImVec2 point, float size, ImU32 color, const char *label) {
    draw.AddText(ImGui::GetFont(), size, point, color, label);
}

void map(const Match &match, const Battlefield &field, float width, float height, float scale, bool labels) {
    auto &draw = *ImGui::GetWindowDrawList();
    const auto origin = ImGui::GetCursorScreenPos();
    const auto &space = field.terrain.space();
    const float fit = std::min(width / float(ui_northeast[0] - ui_southwest[0]),
                               height / float(ui_southwest[1] - ui_northeast[1]));
    const float left = origin.x + (width - float(ui_northeast[0] - ui_southwest[0]) * fit) * .5f,
                top = origin.y + (height - float(ui_southwest[1] - ui_northeast[1]) * fit) * .5f;
    const auto project = [&](Station station) {
        return ImVec2{left + float(station[0] - ui_southwest[0]) * fit,
                      top + float(station[1] - ui_northeast[1]) * fit};
    };
    const auto point = [&](h3::Vec world) {
        const auto q = space.fermi(world);
        return project({q[0], q[1]});
    };
    draw.AddRectFilled(origin, {origin.x + width, origin.y + height}, backing, 6 * scale);
    draw.PushClipRect(origin, {origin.x + width, origin.y + height}, true);
    // A procedural survey atlas; no original map art is sampled.
    for (double e = ui_southwest[0]; e < ui_northeast[0]; e += 6.)
        for (double n = ui_northeast[1]; n < ui_southwest[1]; n += 6.) {
            int liquid = liquid_kind(e, n);
            if (liquid && space.height(field.surface({e, n})) >= liquid_surface(e, n))
                liquid = 0;
            if (!surveyed_floor(e, n) && !liquid)
                continue;
            const auto a = project({e, n}), b = project({e + 6., n + 6.});
            const auto ink = liquid == 7   ? IM_COL32(148, 64, 30, 255)
                             : liquid == 5 ? IM_COL32(30, 76, 91, 255)
                                           : IM_COL32(64, 58, 70, 255);
            draw.AddRectFilled(a, b, ink);
        }
    const auto trace = [&](const RailCurve &curve, ImU32 ink, float thickness) {
        const auto sample = curve.points();
        auto before = point(sample.front());
        for (std::size_t i = 1; i < sample.size(); i += 7) {
            const auto next = point(sample[i]);
            draw.AddLine(before, next, ink, thickness * scale);
            before = next;
        }
        draw.AddLine(before, point(sample.back()), ink, thickness * scale);
    };
    for (const auto &stem : field.tracks.stem)
        trace(stem, IM_COL32(182, 160, 124, 247), 1.38f);
    for (std::size_t fork = 0; fork < switch_count; ++fork)
        for (int branch = 0; branch < 2; ++branch) {
            const bool selected = match.points()[fork].branch == static_cast<unsigned>(branch);
            trace(field.tracks.branches[fork][branch], selected ? gold : IM_COL32(116, 111, 111, 245),
                  selected ? 1.65f : 1.15f);
        }
    for (std::size_t i = 0; i < field.terminals.size(); ++i) {
        const auto p = point(field.terminals[i]);
        const float r = scale * (labels ? 4.3f : 3.f);
        draw.AddRectFilled({p.x - r, p.y - r}, {p.x + r, p.y + r}, backing, 1.f);
        draw.AddRect({p.x - r, p.y - r}, {p.x + r, p.y + r}, gold, 1.f, 0, 1.3f * scale);
        if (labels)
            text(draw, {p.x + 9 * scale, p.y - 8 * scale}, 14 * scale, light, match.depot_name(i));
    }
    for (std::size_t i = 0; i < field.points.size(); ++i) {
        const auto p = point(field.points[i]);
        const float r = 4.3f * scale;
        draw.AddQuadFilled({p.x - r, p.y}, {p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, gold);
        if (labels)
            text(draw, {p.x + 8 * scale, p.y - 20 * scale}, 13 * scale, gold, match.switch_name(i));
    }
    for (std::size_t i = 0; i < field.pickups.size(); ++i) {
        const auto p = point(field.pickups[i]);
        const auto ink = match.pickup_ready(i)
                             ? (i < 2 ? IM_COL32(255, 119, 77, 255) : IM_COL32(116, 222, 166, 255))
                             : seam;
        if (i < 2)
            draw.AddTriangleFilled({p.x, p.y - 4 * scale}, {p.x + 3 * scale, p.y + 2 * scale},
                                   {p.x - 3 * scale, p.y + 2 * scale}, ink);
        else {
            draw.AddLine({p.x - 3 * scale, p.y}, {p.x + 3 * scale, p.y}, ink, 1.6f * scale);
            draw.AddLine({p.x, p.y - 3 * scale}, {p.x, p.y + 3 * scale}, ink, 1.6f * scale);
        }
    }
    for (int team = 0; team < static_cast<int>(team_count); ++team) {
        const auto p = point(field.rooms[team].floor);
        const auto ink = team_color(match, team);
        draw.AddCircleFilled(p, 4.5f * scale, ink, 12);
        if (labels) {
            const auto name = match.world().catalog().factions[team].short_name;
            text(draw, {p.x + 8 * scale, p.y + 7 * scale}, 14 * scale, ink, name.c_str());
        }
    }
    for (const auto &cart : match.carts()) {
        if (!cart.active)
            continue;
        const auto p = point(cart.pose.point);
        draw.AddCircleFilled(p, 6 * scale, backing, 16);
        draw.AddCircleFilled(p, 3.9f * scale, team_color(match, cart.control.owner()), 12);
    }
    if (const auto *actor = match.world().inspect(match.world().possessed())) {
        const auto p = point(actor->position),
                   aim = point(space.offset(actor->position, 0, 0, 4, actor->yaw));
        const float d = std::max(.01f, std::hypot(aim.x - p.x, aim.y - p.y));
        const ImVec2 dir{(aim.x - p.x) * scale / d, (aim.y - p.y) * scale / d};
        draw.AddTriangleFilled({p.x + dir.x * 6, p.y + dir.y * 6},
                               {p.x - 4 * dir.x - 4 * dir.y, p.y - 4 * dir.y + 4 * dir.x},
                               {p.x - 4 * dir.x + 4 * dir.y, p.y - 4 * dir.y - 4 * dir.x}, light);
    }
    text(draw, {origin.x + width - 17 * scale, origin.y + 5 * scale}, 13 * scale, light, "N");
    draw.PopClipRect();
    ImGui::Dummy({width, height});
}

void session(Hud &hud, Request &request, Settings &settings, const Match &match, Input &input,
             AppRuntime &runtime) {
    const bool started = match.phase() != Phase::Deployment;
    auto content = session_content(match.world(), roles, hud.role, team_count,
        [&](std::size_t role) { hud.role = static_cast<std::size_t>(role); }, [&](int team) { request.join = team; });
    content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_ai|=combat; request.roster|=spawn; request.settings|=combat||spawn; };
    content.message = hud.deployment_error;
    content.can_join = [&](int team) { (void)team; return !(started && match.player_team()>=0 && match.player_team()!=team); };
    const auto actions = draw_session_menu(
        hud.menu,
        {.window = "Cinderlock session",
         .session = title,
         .started = started,
         .map = started,
         .restart = started, .content = &content},
        settings, input, runtime,
        [&] {
            const auto &catalog = match.world().catalog();
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##cinderlock-role", catalog.units.at(roles[hud.role]).name.c_str())) {
                for (std::size_t i = 0; i < roles.size(); ++i)
                    if (ImGui::Selectable(catalog.units.at(roles[i]).name.c_str(), hud.role == i))
                        hud.role = i;
                ImGui::EndCombo();
            }
            for (int team = 0; team < static_cast<int>(team_count); ++team) {
                ImGui::BeginDisabled(!match.world().spawn_class_allowed(team, roles[hud.role]) ||
                                     (started && match.player_team() >= 0 && match.player_team() != team));
                const auto label = "Join " + catalog.factions[team].name;
                if (game_menu_button(hud.menu, label.c_str()))
                    request.join = team;
                ImGui::EndDisabled();
            }
            if (!hud.deployment_error.empty())
                ImGui::TextWrapped("%s", hud.deployment_error.c_str());
        },
        [&] {
            const auto changed =
                draw_team_settings(settings, match.world(), runtime.combat_models, team_count, roles);
            request.combat_ai = changed.combat;
            request.roster = changed.spawn;
            request.settings |= changed.combat || changed.spawn;
            if (!hud.combat_error.empty())
                ImGui::TextWrapped("%s", hud.combat_error.c_str());
        });
    request.resume = actions.resume;
    request.watch = actions.watch;
    request.restart = actions.restart;
    request.title = actions.exit;
    request.settings |= actions.save;
    if (actions.map) {
        hud.atlas = true;
        hud.paused = false;
    }
}

} // namespace

Request draw_hud(Hud &hud, Settings &settings, const Match &match, const Battlefield &field, Input &input,
                 AppRuntime &runtime) {
    auto request=draw_content_hud(hud,match,input,runtime,[&](const nlohmann::json &node) {
        const auto size=node.at("size").get<std::array<float,2>>();const auto scale=node.at("scale").get<float>();const auto display=ImGui::GetIO().DisplaySize;
        if(size[0]<=0 || size[1]<=0 || size[0]>display.x*2 || size[1]>display.y*2 || scale<=0 || scale>4)throw std::runtime_error("Invalid map dimensions");
        map(match,field,size[0],size[1],scale,node.value("labels",false));
    });
    if(!hud.atlas && !hud.scores && match.phase()!=Phase::Complete && (hud.paused || match.phase()==Phase::Deployment))session(hud,request,settings,match,input,runtime);
    return request;
}

} // namespace curved::cinderlock
