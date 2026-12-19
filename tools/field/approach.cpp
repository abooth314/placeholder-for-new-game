#include "measurement.hpp"
#include "sim/combat_drill.hpp"
#include "sim/world.hpp"
#include <numbers>
#include <random>

namespace curved::field_lab {
// A lone learned pilot and a moving wing face one patrol. Scripted actors
// take ordinary move orders for the approach and then fight via the native
// Lua policy. In the free variant even their first orders are autonomous.
// The pilot receives no coaching, team waypoint, side label or ground truth.
void approach(const Run &r,unsigned role) {
    const auto mode=[&](std::string_view name){return r.task.find(name)!=std::string::npos;};
    const bool retreat=mode("-retreat"),close=mode("-close"),alone=mode("-alone");
    const bool still=mode("-still"),free=mode("-free"),ranged=mode("-ranged");
    const unsigned friends=alone?0:mode("-one")?1:3,foes=mode("-single")?1:3;
    static const auto catalog=[&] {
        auto content=load_catalog(r.root/"assets",{},r.root/"assets/testingroom");
        author_combat_drill(content);return content;
    }();
    static const auto profiles=ai::load_profiles(r.root/"assets/core/combat_ai.lua");
    for(unsigned k=0;k<r.count;++k) {
        const auto seed=(r.split<<30)|(r.seed+k);
        std::mt19937 random(seed);
        const auto roll=[&](double a,double b){return std::lerp(a,b,double(random())/std::mt19937::max());};
        MapRecipe recipe;recipe.id="field:approach";recipe.name="Field approach";
        recipe.radius=72;recipe.curvature_radius=160;recipe.generate_scenery=false;recipe.relief=0;
        recipe.layout=TerrainLayout{.height=+[](double,double){return 2.;},.trail=+[](double,double){return 0.;}};
        recipe.layout->grass_blades=false;
        for(unsigned t=0;t<catalog.factions.size();++t)recipe.layout->homes.push_back({(double(t)-2.)*7.,-54.});
        Terrain terrain(recipe,seed,128,49);
        const auto &space=terrain.space();
        const auto at=[&](double x,double z){return terrain.surface(space.from_fermi(x,z));};
        const double sign=mode("-mirror")?-1.:1.;
        const double lane=close?roll(1.4,2.1):roll(6.2,11.4);
        const double lead=close?roll(-1.,1.):roll(-4.1,.9);
        const double depth=roll(24.,33.),facing=sign*roll(-.24,.24);
        const auto origin=at(0,0),end=at(0,depth);
        const auto frame=space.frame(origin,0.);
        J starts=J::array(),trace=J::array(),track=J::array();
        ai::AutonomousMemory memory{};
        unsigned decisions=0,full=0,moving=0,engaging=0,considered=0,bids=0,approach_bids=0;
        unsigned first_decision=0,tick=0;
        auto backend=std::make_unique<Instrument>(r,[&](const auto &in,const auto &out,const auto &d){
            check(in.model==role && in.memory==memory,"Lost approach memory or wrong bank");
            memory=out.memory;++decisions;
            unsigned a=0,e=0,v=0;
            const auto &o=in.observation;
            for(unsigned j=0;j<ai::autonomous_actor_rows;++j) {
                const auto &row=o.objects[j];
                if(!row[ai::AutoPresent] || !row[ai::AutoVisible])continue;
                if(row[ai::AutoRelation]<0)++e;
                if(row[ai::AutoRelation]>0) {
                    ++a;
                    v+=o.typed.objects[j].velocity_known &&
                       std::hypot(row[ai::AutoObjectVelocityForward],row[ai::AutoObjectVelocityRight])>1.;
                }
            }
            const bool changed=std::hypot(d.support_delta[0],d.support_delta[1])>1.e-5;
            if(tick<=60) {
                full+=a>=2 && e>=2;moving+=v>=2 && e>=2;engaging+=d.plan==1;
                considered+=d.support_input[0]>0;approach_bids+=changed;
            }
            if(changed && !first_decision)first_decision=tick;
            bids+=changed;
            if(r.trace && tick<=150)trace.push_back({{"tick",tick},{"goal",d.goal},{"plan",d.plan},
                {"skill",d.skill},{"focus",d.focus},{"friends",a},{"foes",e},{"motion",v},
                {"x",d.support_input},{"bids",d.support_bids},{"change",d.support_delta},
                {"body",{out.heads[1].real(),out.heads[1].imag()}}});
        });
        ai::Learner learner(profiles,{},std::move(backend),field::frozen_options());
        learner.mode(ai::Mode::Frozen);
        World world(catalog,terrain,false,48,std::span<const PropPlacement>{},false);
        world.reinforce_rate=0;world.ai=world.combat=true;world.set_fast_forward(true);
        check(world.set_relation(0,1,-1,true) && world.set_relation(0,2,1,true) &&
              world.set_relation(1,2,-1,true),"No approach factions");
        ai::FactionModes modes{};modes.fill(ai::Mode::Off);modes[0]=ai::Mode::Frozen;
        world.attach_combat_ai(&learner,modes);
        const auto spawn=[&](unsigned team,unsigned model,double x,double z,double yaw) {
            const auto pos=at(x,z);
            auto h=world.spawn(profiles.at(model).base,team,pos,yaw,ActorRole::Field);
            check(h && world.teleport(h,pos),"Invalid deployment");
            const auto &a=*world.inspect(h);
            starts.push_back({team,model,unsigned(h.ref),a.position.t,a.position.x,a.position.y,a.position.z,
                              a.yaw,a.values.health()});
            return h;
        };
        const auto pilot=spawn(0,role,0.,0.,facing);
        check(world.set_tactical_order(pilot,end,56.,60.,false,TacticalOrder::Combat::Adaptive,{},true) &&
              world.learned_controls(pilot),"Missing learned pilot");
        std::vector<Handle> wing,patrol;
        const auto order=[&](Handle h,h3::Vec goal) {
            if(!world.inspect(h))return;
            check(world.set_ai(h,true) && world.set_tactical_order(h,goal,56.,60.,false,
                TacticalOrder::Combat::Native,{},true) && world.externally_controlled(h),"Missing scripted unit");
        };
        for(unsigned j=0;j<foes;++j) {
            const double x=sign*(double(j)-.5*(foes-1))*2.25;
            auto h=spawn(1,(ranged && j==1)?1:0,x,depth+roll(-.7,.7),std::numbers::pi);
            patrol.push_back(h);
            if(free || ranged)order(h,origin);
            else check(world.set_ai(h,false) && world.move_to(h,at(x,-7.)),"Invalid patrol path");
        }
        for(unsigned j=0;j<friends;++j) {
            const double x=sign*(lane+1.35*j),z=lead+roll(-.45,.45);
            const double goal_x=sign*(retreat?lane+2*j:1.25*j);
            const double goal_z=retreat?-33.:depth;
            auto h=spawn(2,0,x,z,std::atan2(goal_x-x,goal_z-z));
            wing.push_back(h);
            if(free)order(h,end);
            else check(world.set_ai(h,false) && (still || world.move_to(h,at(goal_x,goal_z))),"Invalid wing path");
        }
        double damage=0,received=0,unsupported=0,unanswered=0,aid_damage=0,early_help=0,team_received=0;
        unsigned first_hit=0,first_help=0,first_press=0,first_company=0,attacked=0,exposed=0;
        unsigned isolated=0,threatened=0,paired=0,spent=0,solo_pressure=0;
        bool together=false;
        world.observe_actor_damage([&](const ActorDamage &e) {
            if(e.victim==pilot) {
                if(!first_hit)first_hit=tick;
                received+=e.applied;
                if(!together)unsupported+=e.applied;
                if(!first_help)unanswered+=e.applied;
            }
            if(e.victim_faction==0 || e.victim_faction==2)team_received+=e.applied;
            if(e.victim_faction!=1)return;
            if(e.attacker==pilot.ref)damage+=e.applied;
            if(e.source_faction==2) {
                if(!first_help)first_help=tick;
                aid_damage+=e.applied;
                if(tick<=180)early_help+=e.applied;
            }
        });
        auto last=origin;
        double path=0,forward=0,lateral=0,friend_forward=0,nearest=1000,near_at_contact=-1,max_gain=0;
        unsigned controlled=0;
        for(tick=1;tick<=360;++tick) {
            if(!free && tick==61) {
                if(!retreat && !still)for(auto h:wing)order(h,end);
                if(!ranged)for(auto h:patrol)order(h,origin);
            }
            world.step();
            const auto *unit=world.inspect(pilot);
            if(!unit)break;
            ++spent;
            const auto now=unit->position;
            path+=space.dist(last,now);last=now;
            unsigned hittable=0,aiming=0,live=0;
            double closest=1000,backup=1000,group_progress=0;
            for(auto h:patrol)if(const auto *enemy=world.inspect(h)) {
                ++live;
                const auto dist=space.dist(now,enemy->position);
                closest=std::min(closest,dist);hittable+=dist<=9.;
                aiming+=enemy->target==pilot;
            }
            for(auto h:wing)if(const auto *ally=world.inspect(h)) {
                backup=std::min(backup,space.dist(now,ally->position));
                group_progress+=space.dot(space.log(origin,ally->position),frame.north);
            }
            together=backup<=5.5;
            if(together && !first_company)first_company=tick;
            if(closest<=9. && !first_press) {first_press=tick;near_at_contact=backup;}
            if(closest<=9.) {++threatened;paired+=together;solo_pressure+=!together;}
            if(hittable>=2 && !together)++isolated;
            attacked+=aiming>=2;exposed+=aiming>=2 && !together;
            const auto delta=space.log(origin,now);
            const double advance=space.dot(delta,frame.north),strafe=sign*space.dot(delta,frame.east);
            max_gain=std::max(max_gain,advance);
            if(tick<=60) {
                ++controlled;forward=advance;lateral=strafe;nearest=backup;
                friend_forward=wing.empty()?0.:group_progress/wing.size()-lead;
            }
            if(r.trace && tick%6==0)track.push_back({tick,advance,strafe,closest,backup,hittable,aiming,
                unit->values.health(),received,aid_damage});
            if(!live)break;
        }
        check(learner.settle() && !learner.training_updates() && !learner.stats().missed &&
              decisions && world.errors().empty(),"Failed approach rollout");
        J report={{"task","approach"},{"seed",seed},{"start",starts},{"side",sign},{"lane",lane},{"depth",depth},
            {"lead",lead},{"friends",friends},{"foes",foes},{"decisions",decisions},{"controlled_ticks",controlled},
            {"observed",full},{"moving",moving},{"engaging",engaging},{"considered",considered},
            {"changes",bids},{"early_changes",approach_bids},{"first_change",first_decision},
            {"forward",forward},{"toward",lateral},{"ally_progress",friend_forward},{"gap",nearest},
            {"peak_progress",max_gain},{"path",path},{"press",first_press},{"company",first_company},
            {"contact_gap",near_at_contact},{"attacked",attacked},{"exposed",exposed},{"isolated",isolated},
            {"solo_pressure",solo_pressure},{"threatened",threatened},{"supported",paired},{"ticks",spent},
            {"dead",!world.inspect(pilot)},{"first_hit",first_hit},{"first_help",first_help},
            {"damage",damage},{"received",received},{"unsupported",unsupported},{"before_help",unanswered},
            {"ally_damage",aid_damage},{"team_received",team_received},{"early_help",early_help},
            {"roster",std::to_string(learner.digest())},{"updates",learner.training_updates()},
            {"missed",learner.stats().missed},{"continuity",true}};
        if(r.trace){report["trace"]=std::move(trace);report["track"]=std::move(track);}
        emit(r,role,std::move(report));
    }
}
} // namespace curved::field_lab
