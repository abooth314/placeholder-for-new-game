#include "modes/saltwake/match.hpp"
#include <cmath>
namespace curved::saltwake {
void Match::order_bots() {
    if(!world_.ai)return;const auto &space=field_.terrain.space();
    for(unsigned t=0;t<teams;++t)for(unsigned slot=0;slot<rules_.population_cap;++slot) {
        const auto human=roster_[t][slot].body;const auto *pilot=world_.inspect(human);
        if(!pilot||!pilot->ai||pilot->controller==Controller::Player||pilot->airborne||world_.autonomous_policy(human)||world_.externally_controlled(human))continue;
        auto body=pilot->vehicle?pilot->vehicle:human;const auto *a=world_.inspect(body);
        if(!a||a->controller==Controller::Player)continue;
        bool channel=false;for(const auto &n:nodes_)channel|=n.channel&&n.channel->actor==human;
        if(channel)continue;
        const auto &home=field_.keeps[t];
        const auto d=space.log(home.anchor,a->position);const auto f=space.frame(home.anchor,home.yaw);
        const double x=space.dot(d,f.east)/world_scale,z=space.dot(d,f.north)/world_scale;
        if(!pilot->vehicle&&std::abs(x)<25.&&z<30.&&z> -40.) {
            if(near(human,home.sally_in,3.)){world_.teleport(human,home.sally_out);continue;}
            world_.set_tactical_order(human,home.sally_in,0,5.,true);continue;
        }
        const unsigned objective=slot%field_nodes;
        const auto flag=field_.nodes[objective].flag;
        const double approach_angle=slot*2.4;
        std::optional<h3::Vec> admitted;
        for(unsigned turn=0;turn<8&&!admitted;++turn) {
            const double angle=approach_angle+turn*.785398163397;
            const auto desired=space.offset(flag,2.0*std::cos(angle),0,2.0*std::sin(angle));
            admitted=world_.walking_surface(desired,flag,world_.catalog().units.at(a->base).radius);
        }
        // A deck flag must never fall back to seabed terrain when one side is blocked.
        auto goal=admitted.value_or(flag);
        unsigned site=objective;bool strict=true;
        if(!pilot->vehicle&&slot<static_cast<unsigned>(tuning("vehicle_slots",10))) {
            for(const auto &v:vehicles_)if(v.team==int(t))if(const auto *rig=world_.inspect(v.body);rig&&!rig->driver) {
                if(world_.board_vehicle(human,v.body)){++stats_.boardings;++stats_.boardings_by_team[t];body=v.body;a=world_.inspect(body);break;}
                if(active_owner(Workshop)==int(t)||active_owner(Docks)==int(t)){goal=rig->position;site=field_nodes;break;}
            }
        }
        if(pilot->vehicle) {
            const auto &enemy=field_.keeps[1-t];unsigned g=0;while(g<gate_count&&gates_[1-t][g].breached)++g;
            if(g<gate_count) {
                const auto target=gates_[1-t][g].body;const auto &spec=world_.catalog().attacks.at(world_.catalog().units.at(a->base).attack);
                const auto direction=space.log(enemy.gates[g].point,enemy.gates[g].approach);
                goal=field_.terrain.surface(space.exp(enemy.gates[g].point,space.unit(direction)*std::max(5.,spec.range*.62)));
                world_.use_primary(body,target);strict=true;site=WestGrave+1-t;
            } else {goal=enemy.commander;world_.use_primary(body,commanders_[1-t]);strict=true;}
        } else if(slot>=static_cast<unsigned>(tuning("assault_slot",25))&&active_owner(objective)==int(t)) {
            const auto &enemy=field_.keeps[1-t];goal=keep_open(1-t)?enemy.commander:enemy.gates[0].approach;
            if(keep_open(1-t))world_.use_primary(body,commanders_[1-t]);strict=false;site=WestGrave+1-t;
        } else if(site<field_nodes&&near(human,field_.nodes[site].flag,2.8)) {
            if(active_owner(site)!=int(t))interact(human);
            else {const double angle=slot*2.4;goal=field_.terrain.surface(space.offset(goal,4.*std::cos(angle),0,4.*std::sin(angle)));}
        }
        const ChatDuty chat{site<field_nodes?node_plan[site].role:"keep",1U,false,false,{}};
        world_.set_battleground_order(body,{goal,0.,strict?tuning("hold_contact",7.):tuning("assault_contact",50.),strict,
            pilot->vehicle?TacticalOrder::Combat::Native:TacticalOrder::Combat::Adaptive,{},true},chat);
        world_.set_combat_objective(body,{goal,strict?CombatDuty::Hold:CombatDuty::Assault,
            site<NodeCount&&nodes_[site].claim>=0,0,0,0,site<NodeCount?active_owner(site):-1,
            float(scores_[t])/rules_.target,float(scores_[1-t])/rules_.target,site<field_nodes?3.:0.});
    }
}
} // namespace curved::saltwake
