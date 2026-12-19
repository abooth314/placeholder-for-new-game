#include "modes/valley/interface_hud.hpp"
#include "ui/interface_spectator.hpp"
#include "ui/interface_session.hpp"
#include "modes/valley/hud.hpp"
#include "app/runtime.hpp"
#include "ui/content_interface.hpp"
#include "modes/valley/landform.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/map_marker.hpp"
#include "ui/team_chat.hpp"
#include "ui/ui.hpp"
#include <cfloat>
#include <cmath>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved::valley {
namespace {
constexpr auto card = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings;
constexpr ImVec4 ice{.47f, .76f, 1.f, 1.f}, ember{1.f, .46f, .40f, 1.f}, gold{.96f, .76f, .41f, 1.f};
constexpr ImVec4 muted{.68f, .74f, .80f, 1.f};
constexpr ImVec4 lavender{.86f, .76f, 1.f, 1.f};

constexpr std::array region_half_length{north_limit + 30., 188., 156., 156., 169., 171.};
constexpr std::array region_half_width{410., 167., 128., 128., 153., 169.};
constexpr std::array region_center{0., 0., north_limit - 156., 156. - north_limit, 478., -480.};

ImVec4 color(int team) {
    constexpr std::array teams{ice, ember, ImVec4{.42f, .90f, .88f, 1}, ImVec4{1.f, .66f, .32f, 1}};
    return team >= 0 && team < static_cast<int>(teams.size()) ? teams[team] : muted;
}

void symbol(ImDrawList &draw, SiteKind kind, ImVec2 p, float r, ImU32 ink) {
    constexpr ImU32 edge = IM_COL32(14, 24, 37, 235);
    draw.AddCircleFilled(p, r + 2.4f, edge, 12);
    if (kind == SiteKind::Graveyard) {
        draw.AddRectFilled({p.x - r, p.y - r * .30f}, {p.x + r, p.y + r * .30f}, ink, 1);
        draw.AddRectFilled({p.x - r * .30f, p.y - r}, {p.x + r * .30f, p.y + r}, ink, 1);
    } else if (kind == SiteKind::Tower) {
        draw.AddRectFilled({p.x - r * .76f, p.y - r * .69f}, {p.x + r * .76f, p.y + r * .79f}, ink, 1);
        for (int i = -1; i <= 1; ++i) {
            const float x = p.x + r * i * .54f;
            draw.AddRectFilled({x - r * .20f, p.y - r}, {x + r * .20f, p.y - r * .35f}, ink);
        }
    } else
        draw.AddQuadFilled({p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, {p.x - r, p.y}, ink);
}

void atlas(const Battlefield &field, const Match &match, const Renderer &renderer, ImVec2 size, float unit,
           const Camera &camera, int region, bool expanded) {
    const auto &world = match.world();
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + size.x, origin.y + size.y};
    ImGui::Dummy(size);
    auto &draw = *ImGui::GetWindowDrawList();
    constexpr float disk = .46f;
    const double half_north = region_half_length[region], center = region_center[region];
    const double half_east = std::clamp(half_north * size.x / size.y, region_half_width[region], 1100.);
    const auto texture = [](double east, double north) {
        return ImVec2{.5f + disk * static_cast<float>(east / north_limit),
                      .5f + disk * static_cast<float>(north / north_limit)};
    };
    const auto top_left = texture(-half_east, center + half_north);
    const auto bottom_right = texture(half_east, center - half_north);
    draw.AddImage(static_cast<ImTextureID>(renderer.atlas_texture()), origin, end, top_left, bottom_right);
    draw.PushClipRect(origin, end, true);
    const auto chart = [&](double east, double north) {
        return ImVec2{origin.x + size.x * static_cast<float>((east + half_east) / (2 * half_east)),
                      origin.y + size.y * static_cast<float>((center + half_north - north) / (2 * half_north))};
    };
    const auto marker = [&](h3::Vec p) {
        const auto [east, north, height] = field.terrain.space().fermi(p);
        return chart(east, north);
    };
    for (const auto &passage : passages()) {
        const double first = std::max(passage.knots.front().north, center - half_north);
        const double last = std::min(passage.knots.back().north, center + half_north);
        if (first >= last)
            continue;
        std::array<ImVec2, 80> line;
        const int count = std::clamp(static_cast<int>(std::ceil((last - first) / 5.)) + 1, 2,
                                     static_cast<int>(line.size()));
        for (int i = 0; i < count; ++i) {
            const double north = std::lerp(first, last, static_cast<double>(i) / (count - 1));
            line[i] = chart(passage_section(passage, north).east, north);
        }
        draw.AddPolyline(line.data(), count, IM_COL32(48, 36, 74, 235), ImDrawFlags_None, 3.4f * unit);
        draw.AddPolyline(line.data(), count, ImGui::GetColorU32(lavender), ImDrawFlags_None, 1.65f * unit);
    }
    const auto viewer = camera.spectator ? camera.spectator : world.possessed();
    if (expanded) {
        for (const auto handle : world.actors())
            if (const auto *a = world.inspect(handle); a && handle != viewer &&
                world.visible_to_player(*a, match.player_team(), camera.spectator)) {
                const auto p = marker(a->position);
                const auto ink = ImGui::GetColorU32(color(a->faction));
                if (a->faction >= team_count) {
                    const auto r = 1.9f * unit;
                    draw.AddQuadFilled({p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, {p.x - r, p.y}, ink);
                } else
                    draw.AddCircleFilled(p, 1.5f * unit, ink, 7);
            }
    } else {
        draw_minimap_actors(draw, world, camera.spectator, match.player_team(), marker, std::max(1.5f, 1.9f * unit),
                            [](int faction) { return ImGui::GetColorU32(color(faction)); });
    }
    for (std::size_t i = 0; i < field.sites.size(); ++i) {
        const auto &site = field.sites[i];
        const auto &control = match.sites()[i];
        const auto p = marker(site.flag);
        const auto tone = color(control.assault >= 0 ? control.assault : control.owner);
        if (control.destroyed) {
            const float r = 4 * unit;
            draw.AddLine({p.x - r, p.y - r}, {p.x + r, p.y + r}, IM_COL32(57, 35, 30, 235), 2.5f * unit);
            draw.AddLine({p.x + r, p.y - r}, {p.x - r, p.y + r}, IM_COL32(57, 35, 30, 235), 2.5f * unit);
        } else {
            symbol(draw, site.kind, p, 5.2f * unit, ImGui::GetColorU32(tone));
            if (control.assault >= 0 || control.contested)
                draw.AddCircle(p, 7.2f * unit, ImGui::GetColorU32(gold), 14, 1.25f * unit);
        }
    }
    for (int team = 0; team < team_count; ++team) {
        const auto &status = match.teams()[team];
        if (const auto *general = world.inspect(status.general)) {
            const auto p = marker(general->position);
            draw.AddCircleFilled(p, 7.5f * unit, IM_COL32(14, 24, 37, 255), 12);
            draw.AddTriangleFilled({p.x - 4.1f * unit, p.y - 3.1f * unit},
                                   {p.x + 4.1f * unit, p.y - 3.1f * unit}, {p.x, p.y + 5.0f * unit},
                                   ImGui::GetColorU32(color(team)));

        }
        if (const auto *captain = world.inspect(status.captain))
            draw.AddCircle(marker(captain->position), 3.8f * unit, ImGui::GetColorU32(gold), 10, 1.5f * unit);
    }
    for (const auto &passage : passages()) {
        const auto position = field.landmark_point(passage);
        const auto p = marker(position);
        const float r = 3.25f * unit;
        draw.AddCircleFilled(p, r + unit, IM_COL32(14, 24, 37, 235), 9);
        draw.AddQuadFilled({p.x, p.y - r}, {p.x + r, p.y}, {p.x, p.y + r}, {p.x - r, p.y},
                           IM_COL32(219, 195, 255, 255));

    }
    const auto *player = world.inspect(viewer);
    if (player)
        draw_player_marker(draw, field.terrain.space(), player->position, player->yaw, marker,
                           unit * (expanded ? 1.f : minimap_player_scale));
    else
        draw.AddCircle(marker(camera.position), 5.1f * unit, IM_COL32(255, 247, 213, 252), 12, 1.35f * unit);
    draw.PopClipRect();
}

bool team_button(const char *label, int team, float width) {
    const auto tint = color(team);
    ImGui::PushStyleColor(ImGuiCol_Button, {tint.x * .27f, tint.y * .27f, tint.z * .27f, 1});
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {tint.x * .47f, tint.y * .47f, tint.z * .47f, 1});
    const bool clicked = ImGui::Button(label, {width, 0});
    ImGui::PopStyleColor(2);
    return clicked;
}

void reinforcement_inputs(const Match &match, HudRequest &request) {
    const auto &catalog = match.world().catalog();
    if (ImGui::BeginTable("##reinforcement-inputs", team_count, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextRow();
        for (int team = 0; team < team_count; ++team) {
            ImGui::TableSetColumnIndex(team);
            ImGui::TextColored(color(team), "%s", catalog.factions[team].short_name.c_str());
        }
        ImGui::TableNextRow();
        for (int team = 0; team < team_count; ++team) {
            ImGui::TableSetColumnIndex(team);
            ImGui::PushID(team);
            int amount = match.teams()[team].reinforcement_cap;
            ImGui::SetNextItemWidth(-1);
            if (ImGui::InputInt("##stock", &amount, 0, 0, ImGuiInputTextFlags_AutoSelectAll) &&
                amount >= unlimited_reinforcements)
                request.reinforcements[team] = amount;
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("-1 for unlimited");
}

void session_menu(HudState &ui, Settings &settings, const Match &match, Input &input, AppRuntime &runtime, HudRequest &request) {
    auto content = session_content(match.world(), playable_roles, ui.role, team_count,
        [&](std::size_t role) { ui.role = static_cast<int>(role); }, [&](int team) { request.join = team; });
    content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_ai_changed|=combat; request.spawn_roster_changed|=spawn; request.save|=combat||spawn; };
    content.message = ui.message;
    if(match.player_team()>=0)content.character_note=match.world().catalog().factions[match.player_team()].name+"  /  "+match.world().catalog().units.at(std::string(match.player_role())).name;
    else if(!ui.deployment)content.character_note="Observer";
    if(ui.deployment) {
        for(int team=0;team<team_count;++team)
            content.parameters.push_back({"reinforcements-"+std::to_string(team),match.world().catalog().factions[team].name,
                double(match.teams()[team].reinforcement_cap),double(unlimited_reinforcements),2147483647.});
        content.set_parameter=[&](std::string_view id,double value) {
            for(int team=0;team<team_count;++team)
                if(id=="reinforcements-"+std::to_string(team))request.reinforcements[team]=static_cast<int>(value);
        };
    }
    if(!ui.deployment) {
        content.parameters.push_back({"battle-speed","Battle speed",settings.speed,.5,4,false,false});
        content.set_parameter=[&](std::string_view,double value){settings.speed=value;request.save=true;};
    }
    const SessionMenuOptions options{.window = "Valley menu", .session = "Rimegate Valley",
                                     .watch = "Watch the battle", .exit = ui.from_title ? "Return to title" : "Exit",
                                     .started = !ui.deployment, .map = true,
                                     .restart = !ui.deployment, .console = !ui.deployment, .content = &content};
    const auto menu = draw_session_menu(ui.menu_navigation, options, settings, input, runtime, [&] {
        const auto &catalog = match.world().catalog();
        if (const int team = match.player_team(); team >= 0)
            ImGui::TextColored(color(team), "%s  /  %s", catalog.factions[team].name.c_str(),
                               catalog.units.at(std::string(match.player_role())).name.c_str());
        else if (!ui.deployment)
            ImGui::TextDisabled("Observer");
        ImGui::TextUnformatted("Class");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##valley-role", catalog.units.at(playable_roles[ui.role]).name.c_str())) {
            for (int i = 0; i < static_cast<int>(playable_roles.size()); ++i)
                if (ImGui::Selectable(catalog.units.at(playable_roles[i]).name.c_str(), i == ui.role))
                    ui.role = i;
            ImGui::EndCombo();
        }
        for (int team = 0; team < 2; ++team) {
            ImGui::BeginDisabled(!match.world().spawn_class_allowed(team, playable_roles[ui.role]));
            const char *label = team == 0 ? (match.player_team() == 0 ? "Play Iron" : "Join Iron")
                                          : (match.player_team() == 1 ? "Play Ashen" : "Join Ashen");
            if (team_button(label, team, ImGui::GetContentRegionAvail().x))
                request.join = team;
            ImGui::EndDisabled();
        }
        if (!ui.message.empty())
            ImGui::TextWrapped("%s", ui.message.c_str());
    }, [&] {
        if (ui.deployment) {
            ImGui::SeparatorText("Starting reinforcements");
            reinforcement_inputs(match, request);
        }
        const auto changes = draw_team_settings(settings, match.world(), runtime.combat_models, team_count, playable_roles);
        request.combat_ai_changed = changes.combat;
        request.spawn_roster_changed = changes.spawn;
        request.save |= changes.combat || changes.spawn;
        if (ui.message.starts_with("Adaptive combat AI"))
            ImGui::TextWrapped("%s", ui.message.c_str());
        if (!ui.deployment) {
            constexpr double minimum = .5, maximum = 4.;
            ImGui::SetNextItemWidth(-1);
            request.save |= ImGui::SliderScalar("Battle speed", ImGuiDataType_Double, &settings.speed, &minimum,
                                               &maximum, "%.1fx");
        }
    });
    request.resume |= menu.resume;
    request.watch |= menu.watch;
    request.toggle_map |= menu.map;
    request.restart |= menu.restart;
    request.console |= menu.console;
    request.return_to_title |= menu.exit && ui.from_title;
    request.quit |= menu.exit && !ui.from_title;
    request.save |= menu.save;
}
} // namespace

void style_hud(float scale) { configure_hud_scale(scale); }

HudRequest draw_hud(HudState &ui, Settings &settings, const Battlefield &field, const Match &match,
                    const Renderer &renderer, const Camera &camera, UiState &shell, Input &input,
                    AppRuntime &runtime, bool show_performance) {
    const auto display=ImGui::GetIO().DisplaySize;
    const bool running=match.result().reason==EndReason::Running;
    const bool normal=!runtime.console.open && !ui.objectives && !ui.deployment && !ui.paused && running;
    const auto spectator=normal && match.player_team()<0?draw_content_spectator_hud(runtime,shell,match.world(),settings,input):SpectatorHud{};
    auto request=draw_content_hud(ui,match,field,camera,shell,input,runtime,spectator.visible,[&](const nlohmann::json &node) {
        const auto size=node.at("size").get<std::array<float,2>>();const auto region=node.at("region").get<int>();const auto scale=node.at("scale").get<float>();
        if(region<0 || region>5 || scale<=0 || scale>4 || size[0]<=0 || size[1]<=0 || size[0]>display.x*2 || size[1]>display.y*2)throw std::runtime_error("Map dimensions are invalid");
        atlas(field,match,renderer,{size[0],size[1]},scale,camera,region,node.value("expanded",false));
    });
    request.save|=spectator.save;
    if(show_performance && settings.show_fps) {
        float offset=0;const auto output=runtime.content_ui().widget_output("valley-hud");
        if(!ui.deployment && display.x>=1000*(ImGui::GetFontSize()/20) && output.contains("metrics") && output["metrics"].contains("minimap"))offset=14*(ImGui::GetFontSize()/20)+output["metrics"]["minimap"].at("width").get<float>();
        draw_fps(runtime.frame_readout_ms(),offset,&runtime.content_ui());
    }
    if(!runtime.console.open && !ui.objectives && running && (ui.deployment || ui.paused))session_menu(ui,settings,match,input,runtime,request);
    return request;
}

} // namespace curved::valley
