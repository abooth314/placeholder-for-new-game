#include "ui/interface_spectator.hpp"
#include "ui/interface_session.hpp"
#include "modes/saltwake/hud.hpp"
#include "modes/saltwake/interface_hud.hpp"
#include <nlohmann/json.hpp>
#include <stdexcept>
#include "modes/saltwake/map_view.hpp"
#include "app/runtime.hpp"
#include "ui/ui.hpp"
#include "ui/map_marker.hpp"
#include <cmath>
#include <imgui.h>
namespace curved::saltwake {
namespace {
constexpr ImU32 ink=IM_COL32(235,225,198,255),gold=IM_COL32(202,165,85,255),neutral=IM_COL32(164,162,145,255);
ImU32 color(const Match &m,int team) {
    if(team<0)return neutral;const auto c=m.world().catalog().factions[team].color;
    return ImGui::ColorConvertFloat4ToU32({c[0],c[1],c[2],1});
}
void emblem(ImDrawList &d,ImVec2 p,float r,int team,ImU32 c) {

    if(team==0) {

        const ImVec2 pts[]={{p.x-r,p.y-r},{p.x+r,p.y-r},{p.x+r*.8f,p.y+r*.4f},{p.x,p.y+r},{p.x-r*.8f,p.y+r*.4f}};

        d.AddConvexPolyFilled(pts,5,c);d.AddLine({p.x,p.y-r*.6f},{p.x,p.y+r*.5f},gold,2.);

    } else {

        d.AddTriangleFilled({p.x,p.y-r},{p.x+r,p.y+r*.75f},{p.x-r,p.y+r*.75f},c);

        d.AddTriangleFilled({p.x,p.y+r},{p.x+r*.5f,p.y-r*.7f},{p.x-r*.5f,p.y-r*.7f},c);

    }

}

void map(const Match &m,const Battlefield &f,unsigned texture,const Camera &camera,float size,bool large,bool interactive=true) {
    const auto p=ImGui::GetCursorScreenPos();const ImVec2 to{p.x+size,p.y+size};auto &d=*ImGui::GetWindowDrawList();
    auto project=[&](h3::Vec point){const auto q=map_coordinates(f.terrain,point);return ImVec2{p.x+size*float(q[0]),p.y+size*float(q[1])};};
    d.AddImage(static_cast<ImTextureID>(texture),p,to,{0,0},{1,1});d.PushClipRect(p,to,true);
    draw_minimap_actors(d,m.world(),camera.spectator,m.player_team(),project,large?2.1f:1.2f,[&](int t){return color(m,t);});
    for(unsigned i=0;i<NodeCount;++i) {
        const auto q=project(f.nodes[i].flag);const auto &n=m.nodes()[i];const auto c=color(m,n.claim>=0?n.claim:n.owner);
        d.AddCircleFilled(q,large?7.f:4.f,c,8);if(n.claim>=0)d.AddCircle(q,large?10.f:6.f,gold,14,1.5f);
        if(large&&i<field_nodes)d.AddText({q.x+9,q.y-7},ink,m.site_name(i).data());
    }
    for(unsigned t=0;t<2;++t)for(unsigned g=0;g<3;++g) {
        const auto q=project(f.keeps[t].gates[g].point);const auto &state=m.gates()[t][g];
        d.AddRectFilled({q.x-4,q.y-3},{q.x+4,q.y+3},state.breached?neutral:color(m,int(t)));
        const auto mouse=ImGui::GetMousePos();if(interactive&&large&&std::hypot(mouse.x-q.x,mouse.y-q.y)<10.)ImGui::SetTooltip("%s %s gate\n%.0f / %.0f",m.site_name(WestGrave+t).data(),gate_names[g],state.health,m.rules().gate_health);
    }
    for(unsigned t=0;t<2;++t) { const auto ship=f.ship_pose(t,m.ship_time());const auto q=project(ship.point);emblem(d,q,large?6.f:3.f,int(t),color(m,int(t))); }
    d.AddText({p.x+size*.5f-4,p.y+5},ink,"N");d.AddText({p.x+size*.5f-4,to.y-19},ink,"S");
    d.AddText({p.x+5,p.y+size*.5f-6},ink,"W");d.AddText({to.x-16,p.y+size*.5f-6},ink,"E");
    if(large)for(unsigned t=0;t<teams;++t) {
        const auto q=project(f.keeps[t].headquarters);emblem(d,q,8.f,int(t),color(m,int(t)));
        d.AddText({q.x+11,q.y+4},color(m,int(t)),m.world().catalog().factions[t].name.c_str());
    }
    d.PopClipRect();d.AddRect(p,to,gold);ImGui::Dummy({size,size});
}
void picker(HudState &h,HudRequest &r,const Match &m) {
    const auto &c=m.world().catalog();ImGui::SetNextItemWidth(-1);
    if(ImGui::BeginCombo("##Isle role",c.units.at(roles[h.role]).name.c_str())) {
        for(unsigned i=0;i<roles.size();++i)if(ImGui::Selectable(c.units.at(roles[i]).name.c_str(),h.role==i))h.role=i;ImGui::EndCombo();
    }
    for(unsigned t=0;t<2;++t) {
        ImGui::BeginDisabled(!m.world().spawn_class_allowed(int(t),roles[h.role]));
        if(game_menu_button(h.navigation,("Join "+c.factions[t].name).c_str()))r.join=int(t);
        h.join_buttons[t]=ImGui::GetItemID();ImGui::EndDisabled();
    }
}
} // namespace
std::string describe_event(const Match &m,ModeEvent e) {
    const auto side=e.team>=0?m.world().catalog().factions[e.team].name:std::string{};
    switch(e.cue) {
    case Cue::Start:return "The battle for the island has begun";
    case Cue::Assault:return side+" assaults "+m.site_name(e.site).data();
    case Cue::Taken:return side+" controls "+m.site_name(e.site).data();
    case Cue::Gate:return "An enemy keep gate has been breached";
    case Cue::Bomb:return "Seaforium charge";
    case Cue::Board:return "Vehicle controls ready";
    case Cue::Supply:return "Seaforium acquired";
    default:return {};
    }
}
HudRequest draw_hud(HudState &h,const Match &m,const Battlefield &f,unsigned r,const Camera &camera,
    UiState &shell,Settings &settings,Input &input,AppRuntime &runtime) {
    auto request=draw_content_hud(h,m,f,input,runtime,[&](const nlohmann::json &node) {
        const auto size=node.at("size")[0].get<float>();const auto display=ImGui::GetIO().DisplaySize;
        if(size<=0 || size>std::max(display.x,display.y))throw std::runtime_error("Invalid map dimensions");
        map(m,f,r,camera,size,node.value("large",false),false);
    });
    const bool deployment=m.phase()==Phase::Deployment,complete=m.phase()==Phase::Complete;
    if(!h.map && !complete && (h.menu || deployment)) {
        auto content = session_content(m.world(), roles, h.role, teams,
            [&](std::size_t role) { h.role = static_cast<std::size_t>(role); }, [&](int team) { request.join = team; });
        content.changed = [&](bool combat, bool spawn, std::optional<SpawnPauses> pauses) { (void)pauses; request.combat_settings|=combat; request.roster_settings|=spawn; request.spawn_pauses=pauses; };
        content.message = h.bot_error;
        content.can_join = [&](int team) { (void)team; return m.player_team()<0; };
    const SessionMenuOptions options{.window="Saltwake session",.session=title,.started=!deployment,.map=true,.restart=true,.console=true, .content = &content};
        const auto menu=draw_session_menu(h.navigation,options,settings,input,runtime,[&]{
            if(m.player_team()>=0)request.watch=game_menu_button(h.navigation,"Watch the battle");else picker(h,request,m);
        },[&]{const auto changes=draw_team_settings(settings,m.world(),runtime.combat_models,teams,roles);
            request.combat_settings=changes.combat;request.roster_settings=changes.spawn;request.spawn_pauses=changes.pauses;
            if(!h.bot_error.empty())ImGui::TextWrapped("%s",h.bot_error.c_str());});
        request.resume|=menu.resume;request.watch|=menu.watch;request.restart|=menu.restart;request.exit|=menu.exit;request.map|=menu.map;
        request.save=menu.save||request.combat_settings||request.roster_settings||request.spawn_pauses.has_value();if(menu.console)runtime.console.set_open(true);
    } else if(!h.map && !complete && m.player_team()<0)
        request.save|=draw_content_spectator_hud(runtime,shell,m.world(),settings,input).save;
    return request;
}

} // namespace curved::saltwake
