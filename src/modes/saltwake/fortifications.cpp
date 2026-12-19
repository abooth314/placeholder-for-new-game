#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/fort-survey.hpp"
#include "modes/saltwake/recipe.hpp"
#include <cmath>
#include <numbers>

namespace curved::saltwake {
namespace {
constexpr double pi=std::numbers::pi;
struct WallPlan {const char *id;double width,depth,top;bool column;};
constexpr std::array walls{
    WallPlan{"alliance_wall",7.763,2.10,5.385,false},
    WallPlan{"alliance_short",3.744,2.10,4.336,false},
    WallPlan{"alliance_corner",3.866,2.35,4.336,false},
    WallPlan{"alliance_end",4.609,4.571,9.626,true},
    WallPlan{"horde_wall",12.560,2.20,8.651,false},
    WallPlan{"horde_short",6.722,2.20,7.846,false},
    WallPlan{"horde_column",3.102,3.703,6.464,true}};
void author_walls(Catalog &catalog) {
    if (!landscape_authoring()) return;
    for(unsigned index=0;index<walls.size();++index) {
        const auto &p=walls[index];const bool horde=index>=4;
        const V stone=horde?V{.30f,.33f,.34f}:mortar,cap=horde?V{.59f,.56f,.46f}:cream;
        Recipe r(p.id);const double floor=p.top-(p.column?1.1:.8);
        r.wall(xyz(0,(floor-2.4)*.5,0),xyz(p.width,floor+2.4,p.depth*.6),stone);
        r.slab(0,floor,0,p.width,p.depth,.25,cap);
        for(double side:{-1.,1.})r.rail(xyz(0,floor+.30,side*(p.depth*.5-.12)),xyz(p.width,.60,.25),stone);
        const unsigned teeth=std::max(2U,unsigned(std::ceil(p.width/1.2)));
        for(unsigned tooth=0;tooth<teeth;++tooth) {
            const double x=(double(tooth)/(teeth-1)-.5)*(p.width-.6);
            r.box(xyz(x,p.top-.25,0),xyz(.65,.50,p.depth*.75),cap,F::Setts);
            if(horde)r.cone(xyz(x,p.top-.05,0),.16,.8,.015,oak,5);
        }
        r.route({0,floor,0});r.put(catalog);
    }
    for(unsigned team=0;team<teams;++team) {
        const V stone=team?V{.30f,.33f,.34f}:mortar;
        const double width=team?8.77:9.74,depth=team?11.37:9.08,top=team?11.74:8.98;
        const double deck=team?8.25:6.50;
        Recipe r(team?"horde_tower":"alliance_tower");
        r.slab(0,.15,0,width-.5,depth-.5,.25,stone);
        for(double side:{-1.,1.}) {
            r.wall(xyz(side*(width*.5-.25),deck*.5,0),xyz(.50,deck,depth),stone);
            r.wall(xyz(0,deck*.5,side*(depth*.5-.25)),xyz(width,deck,.50),stone);
            r.rail(xyz(side*(width*.5-.25),deck+.55,0),xyz(.50,1.1,depth),stone);
            r.rail(xyz(0,deck+.55,side*(depth*.5-.25)),xyz(width,1.1,.50),stone);
        }
        r.slab(0,deck,0,width,depth,.35,stone);
        for(double x:{-1.,0.,1.})for(double side:{-1.,1.}) {
            r.box(xyz(x*(width*.5-.4),top-.35,side*(depth*.5-.3)),xyz(.85,.70,.75),stone,F::Setts);
            if(team)r.cone(xyz(x*(width*.5-.4),top-.1,side*(depth*.5-.3)),.18,1.0,.015,oak,5);
        }
        r.route({0,deck,0});r.put(catalog);
        Recipe frame(team?"horde_gate_arch":"gate_arch");
        const double span=team?9.845:16.430,height=team?12.031:10.337,opening=team?6.0:10.7;
        const double pier=(span-opening)*.5;
        for(double side:{-1.,1.})frame.wall(xyz(side*(opening*.5+pier*.5),height*.5,0),xyz(pier,height,team?3.40:4.5),stone);
        frame.wall(xyz(0,height-1.0,0),xyz(opening,2.0,team?3.40:4.5),stone);
        frame.slab(0,height+.1,0,span,team?3.4:4.5,.35,stone);
        frame.put(catalog);
        for(unsigned state=0;state<3;++state) {
            const auto id=std::string(team?"horde_gate_":"gate_")+(state==0?"whole":state==1?"damaged":"broken");
            Recipe gate(id);const double door_width=team?6.0:10.7,door_height=team?8.0:7.1;
            if(state<2) {
                gate.wall(xyz(0,door_height*.5,0),xyz(door_width,door_height,.70),state?copper:oak,F::Boards,A::Wood);
                for(double y:{.4,door_height*.5,door_height-.4})gate.box(xyz(0,y,.40),xyz(door_width,.22,.15),coal);
                for(int bar=-3;bar<=3;++bar)gate.box(xyz(bar*door_width/7.,door_height*.5,.45),xyz(.10,door_height,.15),coal);
            } else for(double side:{-1.,1.})gate.wall(xyz(side*(door_width*.5-.3),.7,0),xyz(.6,1.4,.8),oak,F::Boards,A::Wood);
            gate.put(catalog);
        }
    }
    Recipe stairs("wall_stairs");stairs.ramp(0,2.5,-9.,0,9.,7.5,mortar,F::Setts);stairs.put(catalog);
    Recipe prep("muster_shutter");prep.box(xyz(0,2.2,0),xyz(3.0,4.4,.20),patina).opacity=.35f;prep.put(catalog);
    Recipe grille("command_grille");grille.wall(xyz(0,1.2,0),xyz(1.70,2.40,.20),coal,F::Plain,A::Rail);grille.put(catalog);
    Recipe portal("crew_postern");portal.cone(xyz(0,0,0),1.1,.12,1.1,patina,12,F::Candle);
    portal.cone(xyz(0,.1,0),.70,2.0,.65,patina,12,F::Candle).opacity=.30f;portal.put(catalog);
}
const char *wall_asset(unsigned model) {
    switch(model) {
    case 115016:return "alliance_wall";case 306972:return "alliance_short";case 306970:return "alliance_corner";
    case 115022:return "alliance_end";case 115305:return "horde_wall";case 115306:return "horde_short";
    case 115309:return "horde_column";case 306967:return "alliance_tower";case 307939:return "horde_tower";
    default:return nullptr;
    }
}
}
void Battlefield::build_keeps(Catalog &catalog) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    author_walls(catalog);
    const auto space=authoring_space();
    for(unsigned team=0;team<teams;++team) {
        auto &k=keeps[team];k.anchor=surface(keep_sites[team]);k.yaw=team?pi:0.;
        // The source courtyards have broad, laid stone paving. This thin,
        // non-solid recipe follows the existing tangent-plane foundation;
        // terrain and native movement remain authoritative underneath.
        place(team?"horde_courtyard_setts":"alliance_courtyard_setts",
              "Keep courtyard paving",k.anchor,k.yaw);
        auto at=[&](double x,double y,double z){return authored_local(k.anchor,k.yaw,x,y,z);};
        k.grave=surface(keep_graves[team]);k.fallback=surface(fallback_sites[team]);k.muster=at(0,0,12.);
        k.sally_in=terrain.surface(at(team?14.5:10.5,0,team?18.:15.));
        k.sally_out=terrain.surface(at(team?14.5:10.5,0,team?29.:26.));
        k.preparation=place("muster_shutter","Preparation portal",k.sally_in,k.yaw,1.,team);
        place("crew_postern","Keep teleporter",k.sally_in,k.yaw,1.,team);
        for(unsigned j=0;j<2;++j) {
            constexpr std::array<std::array<Site,2>,teams> source_bombs{{
                {source_site(297.3212,-851.321167),source_site(298.104156,-861.026062)},
                {source_site(1268.30908,-745.783),source_site(1268.50867,-738.1215)}}};
            const auto p=surface(source_bombs[team][j]);
            supplies[3+team*2+j]={p,place("heavy_charge","Huge Seaforium",p,0.),int(team)};
        }
    }
    std::array<unsigned,teams> cannon_count{};
    for(const auto &p:survey::forts) {
        if(p.team>1||p.gate< -1||p.gate>2)throw std::runtime_error("Invalid Saltwake fort placement team/gate");
        auto &k=keeps[p.team];const auto site=source_site(p.north,p.west);
        const auto point=space.from_fermi(site[0],site[1],p.up*.22);const double yaw=pi-p.yaw*pi/180.;
        if(p.model==307597||p.model==307449) {
            k.headquarters=point;k.hq_yaw=yaw;
            place(p.team?"cinder_works":"pearl_works",p.team?"Northern barracks and great hall":"Southern keep and war room",point,yaw,1.,p.team);
            auto q=[&](double x,double y,double z){return authored_local(point,yaw,x,y,z);};
            if(p.team)place("horde_crown","Spiked great hall crown",q(0,16,0),yaw,1.,p.team);
            const auto commander_site=p.team?source_site(1295.44,-765.733):source_site(224.983,-831.573);
            k.commander=space.from_fermi(commander_site[0],commander_site[1],(p.team?70.0541:60.9034)*.22);
            // The historical southern anchor was .113 authored metres below
            // the procedural war-room floor. At full scale that exceeds the
            // native step-up window. Keep its source plan and start above the
            // floor so ordinary support admission can settle the commander.
            if(!p.team)k.commander=space.lift(space.ground(k.commander),space.height(k.commander)+.16);
            k.lower_left=q(-3.6,p.team?.65:.40,p.team?3.6:-5.8);
            k.lower_right=q(3.6,p.team?.65:.40,p.team?-3.5:-5.8);
            k.hall_entry=q(0,p.team?.65:.56,p.team?8.0:7.2);
            k.stair_bottom=q(p.team?-1.58:4.93,p.team?.65:.56,p.team?1.0:2.9);
            k.stair_top=q(p.team?-.128:6.50,p.team?4.84:5.2,p.team?1.0:2.9);
            const auto barrier=p.team?q(-.128,4.84,1.3):q(4.14,2.75,-4.3);
            k.barrier=place("command_grille","Commander portcullis",barrier,yaw+(p.team?0:pi*.5),1.,p.team);
            if(p.team)for(unsigned panel=0;panel<12;++panel) {
                const double angle=panel*2*pi/12.;const auto position=q(std::sin(angle)*5.8,0,1.+std::cos(angle)*5.8);
                place("horde_drum_panel","Great hall drum wall",position,space.transport_yaw(point,position,yaw+angle),1.,p.team);
            }
        } else if(p.gate>=0) {
            auto &gate=k.gates[p.gate];gate.point=point;gate.yaw=yaw;
            const auto ray=space.unit(space.log(k.anchor,point));
            gate.approach=terrain.surface(space.exp(point,space.transport(k.anchor,point,ray)*8.));
            gate.frame=place(p.team?"horde_gate_arch":"gate_arch","Keep gatehouse",point,yaw,1.,p.team);
            for(unsigned state=0;state<3;++state) {
                const auto asset=std::string(p.team?"horde_gate_":"gate_")+(state==0?"whole":state==1?"damaged":"broken");
                gate.art[state]=place(asset,gate_names[p.gate],point,yaw,1.,p.team,state==0);
            }
        } else if(const auto *asset=wall_asset(p.model)) {
            place(asset,"Keep curtain and towers",point,yaw,1.,p.team);
            if((p.model==306967||p.model==307939)&&cannon_count[p.team]<2)
                k.cannon[cannon_count[p.team]++]=authored_local(point,yaw,0,p.team?8.25:6.50,0);
        }
    }
    for(unsigned team=0;team<teams;++team) {
        auto &k=keeps[team];
        k.ramp_foot=authored_local(k.anchor,k.yaw,team?16.:12.,0,-5.);
        const auto p=authored_local(k.anchor,k.yaw,team?16.:12.,0,4.);
        place("wall_stairs","Wall access stairs",p,k.yaw,team?1.:.62,team);
        k.ramp_head=authored_local(p,k.yaw,0,team?7.5:4.65,team?9.:5.58);
        k.parapet=k.cannon[0];
    }
}
} // namespace curved::saltwake
