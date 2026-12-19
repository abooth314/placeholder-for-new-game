#include "modes/kilnwater/interface_hud.hpp"
#include "ui/interface_spectator.hpp"
#include "ui/interface_session.hpp"
#include "modes/kilnwater/hud.hpp"

#include "app/runtime.hpp"
#include "ui/character_hud.hpp"
#include "ui/map_marker.hpp"
#include "ui/ui.hpp"

#include <cmath>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved::kilnwater {
namespace {


ImVec4 color(const World &world, int team) {
    const auto &v = world.catalog().factions[team].color;
    return {v[0], v[1], v[2], 1};
}

void map_view(const Match &match, const Battlefield &field, const Renderer &renderer, const Camera &camera,
              float width, bool large) {
    const auto &world = match.world();
    const auto origin = ImGui::GetCursorScreenPos();
    const float height=width*(668.f/1002.f);
    const ImVec2 end{origin.x + width, origin.y + height};
    auto &draw = *ImGui::GetWindowDrawList();
    const auto top=field.terrain.overview_coordinates(field.source_surface(2977.083,1995.833));
    const auto bottom=field.terrain.overview_coordinates(field.source_surface(1531.25,-172.916));
    const auto chart=[&](h3::Vec p) {
        const auto uv=field.terrain.overview_coordinates(p);
        return ImVec2{origin.x+width*float((uv[0]-top[0])/(bottom[0]-top[0])),
                      origin.y+height*float((uv[1]-top[1])/(bottom[1]-top[1]))};
    };
    draw.AddImage(static_cast<ImTextureID>(renderer.atlas_texture()), origin, end,
                  {.5f+.46f*float(top[0]),.5f+.46f*float(top[1])},
                  {.5f+.46f*float(bottom[0]),.5f+.46f*float(bottom[1])});
    draw.PushClipRect(origin, end, true);
    const auto &space=field.terrain.space();
    for(const auto &s:structures()) {
        const std::string_view visual(s.visual);
        if(visual.ends_with(":mine") || visual.ends_with(":cave"))continue;
        const auto center=structure_origin(space,s);
        const double yaw=structure_heading(space,s);
        ImVec2 corners[4];
        for(unsigned i=0;i<4;++i) {
            const double x=(i==0 || i==3?-.5:.5)*s.width;
            const double z=(i<2?-.5:.5)*s.depth;
            corners[i]=chart(space.offset(center,x,0.,z,yaw));
        }
        draw.AddConvexPolyFilled(corners,4,IM_COL32(115,91,57,large?220:170));
        if(large)draw.AddPolyline(corners,4,IM_COL32(53,53,37,240),ImDrawFlags_Closed,.7f);
    }
    draw_minimap_actors(draw, world, camera.spectator, match.player_team(), chart, large ? 2.8f : 1.8f,
                        [&](int team) { return ImGui::GetColorU32(color(world, team)); });
    for (int team = 0; team < teams; ++team) {
        const auto ink = ImGui::GetColorU32(color(world, team));
        const auto base = chart(field.starts[team].muster);
        const auto grave = chart(field.graves[team]);
        draw.AddRectFilled({base.x - 4, base.y - 4}, {base.x + 4, base.y + 4}, ink, 1.f);
        draw.AddLine({grave.x - 4, grave.y}, {grave.x + 4, grave.y}, ink, 2.f);
        draw.AddLine({grave.x, grave.y - 4}, {grave.x, grave.y + 4}, ink, 2.f);

    }
    if (match.rules().field_supplies)
        for (std::size_t i = 0; i < field.supplies.size(); ++i)
            if (match.supply_ready(i))
                draw.AddCircleFilled(chart(field.props[field.supplies[i]].position), 3.f, IM_COL32(235, 231, 131, 255));
    if (large) {
        for (const auto &landmark : structures()) {
            if(!landmark.detailed)continue;
            const auto p = chart(field.surface(landmark.site));
            draw.AddCircleFilled(p, 2.f, IM_COL32(247, 224, 166, 250));

        }

    }
    const auto viewer = camera.spectator ? camera.spectator : world.possessed();
    if (const auto *actor = world.inspect(viewer))
        draw_player_marker(draw, field.terrain.space(), actor->position, actor->yaw, chart, large ? 1.1f : .94f);
    draw.PopClipRect();
    draw.AddRect(origin, end, IM_COL32(151, 146, 108, 200));
    ImGui::Dummy({width, height});
}

void select_fighter(HudState &state, HudRequests &request, const Match &match, float unit) {
    const auto &world = match.world();
    if (match.awaiting_wave()) {
        ImGui::Text("Resurrection wave in %.0fs", std::ceil(match.wave_in()));
        return;
    }
    ImGui::TextUnformatted("Class");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##class", world.catalog().units.at(roles[state.role]).name.c_str())) {
        for (std::size_t i = 0; i < roles.size(); ++i)
            if (ImGui::Selectable(world.catalog().units.at(roles[i]).name.c_str(), state.role == i))
                state.role = i;
        ImGui::EndCombo();
    }
    for (int team = 0; team < teams; ++team) {
        const auto tint = color(world, team);
        const auto label = "Join " + world.catalog().factions[team].name;
        ImGui::BeginDisabled(!world.spawn_class_allowed(team, roles[state.role]));
        ImGui::PushStyleColor(ImGuiCol_Button, {tint.x * .30f, tint.y * .34f, tint.z * .34f, 1.f});
        const bool clicked = ImGui::Button(label.c_str(), {-1, 34 * unit});
        state.join_buttons[team] = ImGui::GetItemID();
        state.menu.sounds.item(clicked);
        if (clicked)
            request.join = team;
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
    }
}

} // namespace

HudRequests draw_hud(HudState &state, Settings &settings, const Match &match, const Battlefield &field,
                     Renderer &renderer, const Camera &camera, UiState &overlays, Input &input, AppRuntime &runtime,
                     const std::string &combat_error) {
    HudRequests request;
    const auto display = ImGui::GetIO().DisplaySize;
    const float unit = ImGui::GetFontSize() / 17.f;
    const auto &world = match.world();
    const bool deployment = match.phase() == Phase::Deployment;
    const bool result = match.phase() == Phase::Complete;
    request=draw_content_hud(state,match,field,runtime,[&](const nlohmann::json &node) {
        const auto size=node.at("size").get<std::array<float,2>>();
        if(size[0]<=0 || size[0]>display.x*2)throw std::runtime_error("Map dimensions are invalid");
        map_view(match,field,renderer,camera,size[0],node.value("large",false));
    });
    if (!result && !state.scores && !state.atlas && (deployment || state.paused)) {
        auto content = session_content(match.world(), roles, state.role, teams,
            [&](std::size_t role) { state.role = static_cast<std::size_t>(role); }, [&](int team) { request.join = team; });
        content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_changed|=combat; request.roster_changed|=spawn; };
        content.message = std::string(combat_error);
        if(deployment) {
            content.parameters.push_back({"field-supplies","Field supply variant",match.rules().field_supplies?1.:0.,0,1,true});
            content.set_parameter=[&](std::string_view,double value){request.supplies=value!=0;};
        }
    const SessionMenuOptions options{.window = "Kilnwater menu", .session = title, .started = !deployment,
                                         .map = true, .restart = !deployment, .content = &content};
        const auto menu = draw_session_menu(state.menu, options, settings, input, runtime,
            [&] { select_fighter(state, request, match, unit); }, [&] {
                if (deployment) {
                    bool supplies = match.rules().field_supplies;
                    if (ImGui::Checkbox("Field supply variant", &supplies))
                        request.supplies = supplies;
                }
                const auto changed = draw_team_settings(settings, world, runtime.combat_models, teams, roles);
                request.combat_changed = changed.combat;
                request.roster_changed = changed.spawn;
                if (!combat_error.empty())
                    ImGui::TextWrapped("%s", combat_error.c_str());
            });
        request.resume = menu.resume;
        request.watch = menu.watch;
        request.restart = menu.restart;
        request.title = menu.exit;
        request.save = menu.save || request.combat_changed || request.roster_changed;
        state.atlas |= menu.map;
    } else if(!result && !state.scores && !state.atlas && !world.possessed() && match.player_team()<0)
        request.save|=draw_content_spectator_hud(runtime,overlays,world,settings,input).save;

    return request;
}

} // namespace curved::kilnwater
