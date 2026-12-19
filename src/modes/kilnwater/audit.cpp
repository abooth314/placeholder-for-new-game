#include "modes/kilnwater/audit.hpp"
#include <iomanip>
#include <ostream>
#include <cmath>
#include <stdexcept>
#include <iostream>

namespace curved::kilnwater {
void write_placement_audit(const Catalog &catalog, std::ostream &out) {
    const Battlefield field;
    const auto &space=field.terrain.space();
    const auto row=[&](const char *kind,unsigned id,int team,h3::Vec point,double yaw,
                       std::string_view base,std::string_view label,double a=0.,double b=0.) {
        const auto uv=space.fermi(point);
        out<<kind<<','<<id<<','<<team<<','<<uv[0]<<','<<uv[1]<<','<<uv[2]<<','<<yaw<<','
           <<std::quoted(std::string(base))<<','<<std::quoted(std::string(label))<<','<<a<<','<<b<<'\n';
    };
    out<<std::setprecision(15)<<"kind,id,team,west,north,height,yaw,base,label,extra_a,extra_b\n";
    std::size_t prop=0;
    for(const auto &s:structures()) {
        const auto &actual=field.props.at(prop++);
        row("structure",s.source_id,actual.faction,actual.position,actual.yaw,actual.visual,actual.name,s.width,s.depth);
        row("local_origin",s.source_id,-1,field.landmark_point(s.source_id,0.,0.,0.),actual.yaw,s.visual,s.name);
        row("local_x",s.source_id,-1,field.landmark_point(s.source_id,10.,0.,0.),actual.yaw,s.visual,s.name);
        row("local_y",s.source_id,-1,field.landmark_point(s.source_id,0.,10.,0.),actual.yaw,s.visual,s.name);
        if(std::string_view(s.visual)=="kilnwater:guard_tower")prop+=2;
    }
    const auto route=battle_route();
    for(unsigned i=0;i<route.size();++i)
        row("route",i,-1,field.surface(route[i]),0.,"","Southshore to Tarren Mill");
    for(int team=0;team<teams;++team) {
        const auto &f=catalog.factions.at(team);
        row("muster",team,team,field.starts[team].muster,field.starts[team].yaw,f.id,f.name,f.color[0],f.color[2]);
        row("gate",team,team,field.starts[team].gate,field.starts[team].yaw,f.id,f.name);
        row("grave",team,team,field.graves[team],field.grave_yaws[team],f.id,f.name);
        for(unsigned i=0;i<field.guard_posts[team].size();++i)
            row("guard_post",i,team,field.guard_posts[team][i],field.starts[team].yaw,f.id,f.name);
    }
    Match match(catalog,field,{.staging=1,.wave=1});
    const auto actors=[&](const char *kind) {
        for(int team=0;team<teams;++team)
            for(unsigned i=0;i<roster_size;++i)
                if(const auto *actor=match.world().inspect(match.body(team,i))) {
                    row(kind,i,actor->faction,actor->position,actor->yaw,catalog.units.at(actor->base).id,
                        i<fighters?"fighter":"guard",match.world().supported(actor->position,.48),
                        match.world().position_clear(actor->position,.48,actor->handle));
                    if(actor->tactical_order)
                        row("order",i,actor->faction,actor->tactical_order->destination,0.,"","validated tactical destination");
                }
    };
    actors("initial_actor");
    match.watch();match.step();
    actors("released_actor");
    for(int team=0;team<teams;++team)
        match.world().damage_actor(match.body(team,0),10000.,1-team);
    for(int i=0;i<4;++i)match.step();
    for(int team=0;team<teams;++team)
        if(const auto *actor=match.world().inspect(match.body(team,0)))
            row("resurrected_actor",0,actor->faction,actor->position,actor->yaw,catalog.units.at(actor->base).id,"graveyard return");
}
void validate_placement_and_returns(const Catalog &catalog,const Battlefield &field) {
    const auto require=[](bool okay,const char *why) {if(!okay)throw std::runtime_error(why);};
    const auto &space=field.terrain.space();
    require(catalog.factions[0].id=="kilnwater:glaziers" && catalog.factions[1].id=="kilnwater:sounders",
            "named southern and northern factions retain their roster indices");
    Match match(catalog,field,{.staging=1,.wave=1});
    auto &world=match.world();world.set_fast_forward(true);
    double maximum_heading_error=0.;
    for(int team=0;team<teams;++team)
        for(unsigned slot=0;slot<roster_size;++slot) {
            const auto *actor=world.inspect(match.body(team,slot));
            require(actor && actor->faction==team && world.position_clear(actor->position,catalog.units.at(actor->base).radius,actor->handle),
                    "all initial fighters and guards have their own team and clear support");
            if(slot<fighters) {
                const double expected=space.transport_yaw(field.starts[team].muster,actor->position,field.starts[team].yaw);
                maximum_heading_error=std::max(maximum_heading_error,std::abs(std::remainder(actor->yaw-expected,2*half_turn)));
                // Spawn's validated support search transports through its
                // requested point. That two-leg path can have small holonomy
                // relative to a direct transport from the muster anchor.
                require(maximum_heading_error<half_turn/180.,
                        "initial fighters face the client safe-location heading within one degree after support search");
            }
        }
    match.watch();match.step();world.ai=false;
    for(int team=0;team<teams;++team)
        for(unsigned slot=0;slot<fighters;++slot)
            require(world.damage_actor(match.body(team,slot),10000.,1-team),"full simultaneous resurrection fixture casualties");
    for(unsigned tick=0;tick<3;++tick)match.step();
    require(match.stats().respawns==80 && world.population()==88,"both complete forty-fighter waves return through normal native validation");
    for(int team=0;team<teams;++team)
        for(unsigned slot=0;slot<fighters;++slot) {
            const auto *actor=world.inspect(match.body(team,slot));
            require(actor && actor->faction==team && world.supported(actor->position,catalog.units.at(actor->base).radius) && !actor->water.swimming(),
                    "each returned actor has its own faction and dry supported placement");
            if(team==0)
                require(space.height(actor->position)>3.5,"Alliance wave stays on the dock instead of snapping below it");
        }
    std::cout<<"Initial heading maximum support-search transport difference "<<maximum_heading_error*180./half_turn<<" degrees\n";
}
void write_tower_support_audit(const Catalog &catalog,std::ostream &out) {
    const Battlefield field;World world(catalog,field.terrain,false,4,std::span(field.props),false);
    const auto &space=field.terrain.space();const double radius=catalog.units.at(roles[0]).radius;
    out<<"step,source_x,source_y,source_z,supported,clear,height,terrain\n";
    for(unsigned i=0;i<=32;++i) {
        const double a=half_turn-i*half_turn/8.,r=11.7-5.7*i/32.,z=.05+29.35*i/32.;
        const auto p=field.landmark_point(9871686,r*std::cos(a),r*std::sin(a),z);
        out<<i<<','<<r*std::cos(a)<<','<<r*std::sin(a)<<','<<z<<','<<world.supported(p,radius)<<','
           <<world.position_clear(p,radius)<<','<<space.height(p)<<','<<field.terrain.height(p)<<'\n';
    }
}
} // namespace curved::kilnwater
