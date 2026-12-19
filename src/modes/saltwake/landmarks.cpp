#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/recipe.hpp"
#include "modes/saltwake/scenery-survey.hpp"
#include "modes/saltwake/coast-icebergs.hpp"
#include "modes/saltwake/quarry-scatter.hpp"
#include "modes/saltwake/extra-trees.hpp"
#include "modes/saltwake/liquids.hpp"
#include <cmath>
#include <numbers>

namespace curved::saltwake {
namespace {
constexpr double pi=std::numbers::pi;
void ship(Catalog &c,std::string_view id,bool ice) {
    Recipe r(id);const V body=ice?V{.26f,.35f,.39f}:oak;
    const double floor=ice?-1.765:4.6, half=ice?11.:9., width=ice?8.:7.8;
    const double hold=floor-2.4;
    r.box(xyz(0,hold-.9,0),xyz(width*.75,1.8,half*1.85),body,F::Boards);
    r.slab(0,hold,0,width-.8,half*1.9,.32,oak,F::Boards,A::Wood);
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*(width*.5-.15),floor-.6,0),xyz(.32,2.0,half*2),body,F::Boards,A::Wood);
        r.slab(side*2.7,floor,0,2.1,half*2,.35,oak,F::Boards,A::Bridge);
        r.rail(xyz(side*(width*.5-.1),floor+.55,0),xyz(.24,1.1,half*2),body);
        r.beam(xyz(side*(width*.5-.2),floor,half),xyz(0,floor+.35,half+3.),.2,oak,F::Boards);
        for(double z:{-6.,1.,6.})r.cone(xyz(side*3.,floor,z),.32,.65,.3,coal,10);
    }
    if(ice)r.slab(0,floor,0,4.0,half*2,.35,oak,F::Boards,A::Bridge);
    else {
        r.slab(0,floor,-6.,width,6.,.35,oak,F::Boards,A::Wood);
        r.slab(0,floor,6.,width,6.,.35,oak,F::Boards,A::Bridge);
        r.ramp(2.7,2.0,-1.,hold,-7.,floor,oak);
        r.wall(xyz(0,hold+1.15,-half+.25),xyz(width-.5,2.3,.4),body,F::Boards,A::Wood);
        for(double side:{-1.,1.})r.wall(xyz(side*2.4,hold+1.15,-3.1),xyz(2.9,2.3,.35),body,F::Boards,A::Wood);
        r.box(xyz(-2.1,hold+.6,-6.5),xyz(1.0,1.1,2.0),oak,F::Boards);
        r.room(xyz(0,hold+1.1,-6.),xyz(width-.9,2.2,5.5));
        r.room(xyz(0,hold+1.1,2.),xyz(width-.9,2.2,9.5));
        r.route({0,hold,2});r.route({0,hold,-5.5});
    }
    // A tapered bow and layered hull strakes keep the ships from reading as
    // rectangular decks. These membranes do not invent hidden walk support.
    for(double side:{-1.,1.}) {
        const auto aft=xyz(side*width*.48,floor-.25,half-2.5);
        const auto nose=xyz(0,floor+.35,half+3.0);
        const auto keel=xyz(0,hold-1.25,half+.4);
        r.triangle(aft,nose,keel,body,F::Boards);
        r.triangle(aft,xyz(side*width*.40,hold-1.1,half-2.5),keel,body,F::Boards);
        r.triangle(xyz(side*width*.48,floor,half-2.5),xyz(0,floor,half-2.5),nose,oak,F::Boards);
        r.beam(xyz(side*width*.50,floor-.35,-half),xyz(side*width*.50,floor-.35,half-2.5),.10,coal);
        r.beam(aft,nose,.14,ice?slate:oak,F::Boards);
        if(ice) {
            r.triangle(xyz(side*3.5,floor-1.0,half-1.),xyz(side*7.0,floor-1.2,half-3.),xyz(side*5.8,hold-3.,half+1.),slate,F::Mineral);
        }
    }
    const double mast=ice?9.5:9.3;
    r.beam(xyz(0,floor,1.5),xyz(0,floor+mast,1.5),.20,oak,F::Boards);
    r.beam(xyz(-6.,floor+mast-1.,1.5),xyz(6.,floor+mast-1.,1.5),.13,oak,F::Boards);
    for(double side:{-1.,1.})r.beam(xyz(0,floor+mast,1.5),xyz(side*3.5,floor,6.5),.04,linen);
    r.triangle(xyz(-5.8,floor+mast-1.1,1.5),xyz(5.8,floor+mast-1.1,1.5),xyz(-4.3,floor+mast-5.,2.),ice?V{.52f,.65f,.71f}:linen);
    r.route({0,floor,6.});r.put(c);
}
void industry(Catalog &c) {
    // WMO310145: the span runs along source local Y, hence native local X.
    // Its broad deck is at source local Z0; the full bounds include deep trusses.
    Recipe bridge("tidal_span");bridge.slab(0,.05,0,13.78,6.76,.35,oak,F::Boards,A::Bridge);
    for(double s:{-1.,1.}) {
        bridge.rail(xyz(0,.65,s*3.45),xyz(14.7,1.2,.28),coal);
        bridge.beam(xyz(-7.4,-.30,s*3.35),xyz(7.4,-.30,s*3.35),.22,slate);
        bridge.beam(xyz(-6.2,-3.4,s*3.5),xyz(6.2,-3.4,s*3.5),.20,slate);
        for(double x:{-6.,-3.,0.,3.,6.}) {
            bridge.beam(xyz(x,-.25,s*3.4),xyz(x+1.5,-3.4,s*3.5),.18,slate);
            bridge.beam(xyz(x,-.25,s*3.4),xyz(x-1.5,-3.4,s*3.5),.18,slate);
        }
        for(double x:{-7.4,7.4}) {
            bridge.wall(xyz(x,2.65,s*3.5),xyz(.72,5.45,.72),mortar,F::Mineral);
            bridge.box(xyz(x,5.50,s*3.5),xyz(1.90,.38,1.05),slate,F::Mineral);
            bridge.beam(xyz(x,-.3,s*3.5),xyz(x*.72,-5.35,s*4.75),.20,slate);
        }
        bridge.box(xyz(s*7.4,5.45,0),xyz(.75,.42,7.8),mortar,F::Mineral);
    }
    bridge.route({-6.4,.05,0});bridge.route({6.4,.05,0});bridge.put(c);
}
void field_fixtures(Catalog &c) {
    Recipe flag("signal_mast");flag.cone(xyz(0,0,0),.1,4.2,.07,coal,8,F::Plain,true);
    flag.triangle(xyz(0,4.,0),xyz(1.8,3.7,0),xyz(0,2.7,0),linen,F::Weave,1.);flag.put(c);
    Recipe grave("wave_lantern");grave.cone(xyz(0,0,0),.55,2.0,.28,mortar,8,F::Setts,true);
    grave.cone(xyz(0,2.,0),.26,.6,.05,patina,8,F::Candle);grave.light(xyz(0,2.3,0),patina,5.);grave.put(c);
    Recipe ore("glass_seam");ore.rock(xyz(0,.5,0),xyz(2.,1.,1.6),slate,6,true);
    // Exposed cobalt is low, fractured rock in the retained Quarry footage,
    // rather than tall freestanding crystals. Keep the original base collider.
    for(double x:{-1.,0.,.8}) {
        ore.rock(xyz(x,.52,.30),xyz(.80,.88,.65),V{.045f,.21f,.55f},6);
        ore.rock(xyz(x,.89,.32),xyz(.20,.12,.16),V{.16f,.44f,.84f},5);
    }
    ore.glow(xyz(0,.65,.3),V{.10f,.34f,1.f},3.3f,.20f);ore.put(c);
    for(const auto family:{"tree","pine","palm","shrub","fire","burnt","rock","camp","barrel","crate","wagon","crane","prison","cave"}) {
        Recipe r(family);const std::string_view f(family);
        if(std::ranges::none_of(survey::scenery,[&](const auto &p){return p.family==f;}))continue;
        if(f=="palm") {
            r.beam(xyz(0,-.1,0),xyz(.6,7.9,.2),.20,oak,F::Bark);
            for(unsigned i=0;i<9;++i) {
                const double angle=i*2*pi/9;const auto tip=xyz(.6+std::sin(angle)*3.1,7.2,.2+std::cos(angle)*3.1);
                r.triangle(xyz(.2,8.6,.2),xyz(.9,8.6,.2),tip,V{.23f,.35f,.15f},F::Foliage);
                r.triangle(xyz(.6,8.6,-.15),xyz(.6,8.6,.6),tip,V{.31f,.42f,.18f},F::Foliage);
            }
        } else if(f=="shrub") {
            r.part(Primitive::Canopy,xyz(0,.42,0),xyz(.75,.50,.65),V{.33f,.41f,.20f},F::Foliage);
        } else if(f=="fire") {
            r.cone(xyz(0,0,0),.12,1.10,.09,oak,7,F::Bark);
            r.cone(xyz(0,.95,0),.25,.55,.015,amber,7,F::Candle);
            r.light(xyz(0,1.3,0),amber,4.5f);
        } else if(f=="pine") {
            r.cone(xyz(0,0,0),.16,7.40,.025,oak,7,F::Bark,true);
            for(unsigned tier=0;tier<9;++tier)r.cone(xyz(0,1.10+tier*.68,0),1.04*(1.-tier*.10),1.85-tier*.12,.015,V{.17f,.29f,.27f},9,F::Foliage);
        } else if(f=="tree"||f=="burnt") {
            r.cone(xyz(0,-.2,0),.3,6.5,.07,oak,7,F::Bark,true);
            for(int i=0;i<5;++i) {
                const double y=2.5+i*.85;
                if(f=="tree") r.part(Primitive::Canopy,xyz(std::sin(i*2.4)*.8,y,.4*std::cos(i)),xyz(1.8,1.3,1.7),V{.30f,.38f,.27f},F::Foliage);
                else r.beam(xyz(0,y,0),xyz((i%2?1.:-1.)*(2.-.2*i),y+1.,.4),.13,oak,F::Bark);
            }
        } else if(f=="rock")r.rock(xyz(0,2.5,0),xyz(3.4,2.5,2.8),slate,7,true);
        else if(f=="barrel") {
            r.cone(xyz(0,0,0),.45,1.1,.45,oak,10,F::Boards,true);
            for(double y:{.15,.85})r.cone(xyz(0,y,0),.47,.10,.47,coal,10);
        } else if(f=="crate") {
            r.wall(xyz(0,.5,0),xyz(1.,1.,1.),oak,F::Boards,A::Wood);
            r.beam(xyz(-.45,.1,.51),xyz(.45,.9,.51),.08,coal);
        } else if(f=="wagon") {
            r.slab(0,.8,0,1.6,2.8,.3,oak,F::Boards,A::Wood);
            for(double s:{-1.,1.})for(double z:{-.9,.9})r.rock(xyz(s*.9,.5,z),xyz(.18,.5,.5),oak,8);
            for(double s:{-1.,1.})r.wall(xyz(s*.8,1.3,0),xyz(.12,.8,2.8),oak,F::Boards,A::Wood);
        } else if(f=="crane") {
            r.wall(xyz(0,2.5,0),xyz(.65,5.,.65),oak,F::Boards,A::Wood);
            r.beam(xyz(0,4.,0),xyz(0,5.5,4.5),.2,oak);
            r.beam(xyz(0,5.5,4.5),xyz(0,1.5,4.5),.04,coal);
            r.beam(xyz(-1.,0,-1.),xyz(0,3.,0),.15,oak);
            r.beam(xyz(1.,0,-1.),xyz(0,3.,0),.15,oak);
        }
        else if(f=="camp") {
            r.roof(xyz(0,.2,0),xyz(3.4,2.3,4.6),linen,oak);
            r.box(xyz(2.2,.55,.7),xyz(.9,1.1,1.0),oak,F::Boards);
        } else if(f=="cave") {
            for(double s:{-1.,1.})r.rock(xyz(s*3.,2.,0),xyz(2.,4.,5.),slate,7,true);
            r.rock(xyz(0,5.4,0),xyz(4.8,1.8,5.),slate,7,true);r.slab(0,.1,0,4.,9.,.4,slate);
        } else {
            r.slab(0,.15,0,7.,12.,.4,slate);
            for(double s:{-1.,1.})r.wall(xyz(s*3.2,2.5,0),xyz(.6,5.,12.),slate);
            r.wall(xyz(0,2.5,-5.8),xyz(6.,5.,.5),slate);r.roof(xyz(0,5.,0),xyz(8.,4.,13.),oak,slate);
            r.room(xyz(0,2.5,0),xyz(5.6,4.7,10.));r.route({0,.15,4.});
        }
        r.put(c);
    }
}
} // namespace
void Battlefield::build_landmarks(Catalog &c) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    if (landscape_authoring()) {
        ship(c,"quarry_ship",true);
        ship(c,"shore_ship",false);
        industry(c);
        field_fixtures(c);
    }
    const auto space=authoring_space();
    auto origin=[&](double n,double w,double up){auto s=source_site(n,w);return space.from_fermi(s[0],s[1],up*.22);};
    landmarks[0]=origin(765.33366,-883.17904,13.0703);place("copperworks","Siege Workshop",landmarks[0],workshop_heading);
    landmarks[1]=origin(631.7,-260.3,-4.86606);place("dock_ship","Docks ship and hold",landmarks[1],docks_heading);
    landmarks[2]=origin(744.27702,-1195.45638,166.82124);place("kite_mast","Hangar platform",landmarks[2],hangar_heading);
    landmarks[3]=origin(1292.54362,-398.20833,33.72539);place("brine_station","Oil Refinery",landmarks[3],refinery_heading);
    landmarks[4]=origin(219.38737,-1175.15169,25.25979);place("quarry_ship_major","Quarry icebreaker",landmarks[4],2.28638);
    place("refinery_detail","Refinery structural detail",landmarks[3],refinery_heading);
    // The western dock assembly is rooted at its source WMO origin. The
    // existing ship remains a separately centered native subassembly.
    const auto dock_root=origin(795.48503,-225.43099,-4.86606);
    place("docks_major_complex","Docks piers",dock_root,0.);
    const auto dock_shore=authored_local(dock_root,0.,25.5,4.415,-15.2);
    place("docks_major_shore","Docks shore ramp",dock_shore,space.transport_yaw(dock_root,dock_shore,0.));
    place("docks_major_shipwalk","Docks ship gangway",landmarks[1],docks_heading);
    place("docks_major_ship_detail","Docks ship rigging",landmarks[1],docks_heading);
    slip_floor=authored_local(landmarks[1],docks_heading,0,2.204,-2.2);slip_gallery=authored_local(landmarks[1],docks_heading,0,4.6,-8.8);
    const auto pier=[&](std::string name,h3::Vec from,h3::Vec to,std::string_view label="Shore gangway",bool masonry=false) {
        const double distance=space.dist(from,to);const unsigned count=std::max(1U,unsigned(std::ceil(distance/11.)));
        for(unsigned i=0;i<count;++i) {
            const auto a=space.interpolate(from,to,double(i)/count),b=space.interpolate(from,to,double(i+1)/count);
            const auto mid=space.interpolate(a,b,.5);const double yaw=heading(space,a,b);const auto frame=space.frame(mid,yaw);
            const auto da=space.log(mid,a),db=space.log(mid,b);const std::string id=name+std::to_string(i);
            if (landscape_authoring()) {
            Recipe r(id);r.ramp(0,masonry?1.8:3.2,space.dot(da,frame.north),space.dot(da,frame.up),space.dot(db,frame.north),space.dot(db,frame.up),masonry?slate:oak,masonry?F::Setts:F::Boards);
            if(!masonry)for(double side:{-1.,1.}) {
                r.wall(xyz(side*1.45,-1.6,0),xyz(.45,3.2,.45),oak,F::Boards,A::Wood);
                r.beam(xyz(side*1.45,.7,space.dot(da,frame.north)),xyz(side*1.45,.7,space.dot(db,frame.north)),.09,oak);
            }
            r.put(c);
            }
            place(id,label,mid,yaw);
        }
    };
    pier("quarry_major_gangway_",surface({66.,-120.}),authored_local(landmarks[4],2.28638,-2.95,-1.765,-9.6),"Quarry ship gangway");
    pier("refinery_gangway_",surface({-86.,89.}),authored_local(landmarks[3],refinery_heading,-9.20,.85,2.),"Refinery gangway");
    // Full-width continuous vehicle apron. The source portal is along local
    // -X; a person-sized ramp along Z left the old bay unusable by vehicles.
    const auto apron_foot=terrain.surface(authored_local(landmarks[0],workshop_heading,-13.0,0,1.58));
    const auto apron_head=authored_local(landmarks[0],workshop_heading,-2.85,.80,1.58);
    const auto apron_mid=space.interpolate(apron_foot,apron_head,.5);
    if(landscape_authoring()) {
        Recipe r("workshop_access_0");
        const auto af=space.frame(apron_mid,workshop_heading);
        const auto da=space.log(apron_mid,apron_foot),db=space.log(apron_mid,apron_head);
        r.ramp_x(0,2.776,space.dot(da,af.east),space.dot(da,af.up),space.dot(db,af.east),space.dot(db,af.up),slate,F::Setts);
        r.put(c);
    }
    place("workshop_access_0","Workshop vehicle apron",apron_mid,space.transport_yaw(landmarks[0],apron_mid,workshop_heading));
    mast_deck=terrain.surface(landmarks[2]);boarding_post=mast_deck;
    place("crew_postern","Hangar boarding portal",boarding_post,hangar_heading);
    const auto bridge=origin(997.84049,-587.51497,24.2721);
    constexpr double bridge_yaw=pi-20.5*pi/180.;
    place("tidal_span","Goblin bridge",bridge,bridge_yaw);
    bridge_west=authored_local(bridge,bridge_yaw,-6.4,.05,0);bridge_east=authored_local(bridge,bridge_yaw,6.4,.05,0);
    const auto lighthouse=origin(1045.04948,-219.51497,26.90782);
    place("fog_siren","Lighthouse",lighthouse,.04);
    place("fog_lantern","Lighthouse lantern",authored_local(lighthouse,.04,0,20.,0),.04);
    for(unsigned i=0;i<NodeCount;++i) {
        auto &node=nodes[i];node.flag=i<field_nodes?surface(node_plan[i].flag):surface(keep_banners[i-WestGrave]);
        if(i==Quarry)node.flag=space.from_fermi(node_plan[i].flag[0],node_plan[i].flag[1],17.2376*.22);
        if(i==Refinery)node.flag=space.from_fermi(node_plan[i].flag[0],node_plan[i].flag[1],37.6253*.22);
        node.grave=i<field_nodes?(node_plan[i].resurrection?surface(node_plan[i].grave):node.flag):keeps[i-WestGrave].grave;
        node.mast=place("signal_mast",node_plan[i].name,node.flag,0,1.,i<field_nodes?-1:int(i-WestGrave));
        if(node_plan[i].resurrection)place("wave_lantern","Spirit guide",terrain.surface(authored_local(node.grave,0,-1.5,0,2.2)));
    }
    for(unsigned i=0;i<3;++i) { const auto p=surface({-6.+4.*i,-1.});supplies[i]={p,place("powder_charge","Seaforium supply",p),-1}; }
    // Native editable storage dressing, kept clear of the source bomb anchors.
    // The source establishes the supply locations, not this exact rack design.
    for(unsigned t=0;t<teams;++t) {
        const auto p=terrain.surface(authored_local(supplies[3+t*2].point,keeps[t].yaw,2.1,0,-1.8));
        place("bomb_depot","Keep powder store",p,keeps[t].yaw,1.,t);
    }
    for(unsigned i=0;i<ground_vehicles;++i) {
        const auto site=i<5?node_plan[Workshop].flag:node_plan[Docks].flag;
        // The original approximate Docks row straddled the now-restored pier
        // spine. Put its ground vehicles on the shore side of that structure.
        const double shore_offset=i<5?0.:10.;
        vehicle_pads[i]=surface({site[0]+(int(i%5)-2)*4.1+shore_offset,site[1]+(i<5?7.5:-7.5)});
    }
    // Historical server coordinates are separate from the client WMO survey.
    // Four Demolishers stage outside; the Siege Engine is assembled in the bay.
    constexpr std::array workshop_pads{
        source_site(751.8281,-852.732666),source_site(761.809,-854.2274),
        source_site(783.4722,-853.9601),source_site(793.055542,-852.71875)};
    for(unsigned i=0;i<workshop_pads.size();++i)vehicle_pads[i]=surface(workshop_pads[i]);
    vehicle_pads[4]=authored_local(landmarks[0],workshop_heading,.225,.80,1.839);
    for(unsigned i=0;i<13;++i) {
        const double a=i*2.4;const auto q=node_plan[Quarry].flag;
        place("glass_seam","Quarry cobalt seam",surface({q[0]+std::cos(a)*(6+i*.35),q[1]+std::sin(a)*(6+i*.35)}),a,.65+(i%3)*.2);
    }
    // Freshwater and ocean are native liquid faces; LiquidType1 is Water.

}
void Battlefield::dress_perimeter(Catalog &) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto space=authoring_space();
    struct Clearance {h3::Vec point;double yaw,half_width,half_depth;};
    std::vector<Clearance> clearances{{landmarks[0],workshop_heading,6.0,7.0},
        {landmarks[1],docks_heading,4.3,12.0},
        {landmarks[2],hangar_heading,16.6,14.6},{landmarks[3],refinery_heading,9.3,7.2},
        {space.interpolate(bridge_west,bridge_east,.5),pi-20.5*pi/180.,7.0,3.6}};
    // Trees use solid native collision. Leave the shifted Docks vehicle row
    // and a small boarding aisle free rather than spawning vehicles in trunks.
    for(unsigned i=5;i<ground_vehicles;++i)clearances.push_back({vehicle_pads[i],0.,2.2,2.2});
    for(const auto &p:survey::scenery) {
        const std::string_view family(p.family);
        double width=0,depth=0;
        if(family=="prison_longhouse"){width=2.85;depth=4.5;}
        if(family=="prison_headquarters"){width=4.3;depth=4.6;}
        if(family=="orc_bridge"){width=7.4;depth=2.6;}
        if(!width)continue;
        const auto site=source_site(p.north,p.west);
        clearances.push_back({space.from_fermi(site[0],site[1],p.up*.22),pi-p.yaw*pi/180.,width,depth});
    }
    const auto dress=[&](const survey::Scenery &p) {
        const auto site=source_site(p.north,p.west);const auto point=surface(site);
        if(std::string_view(p.family)=="effect")return;
        if(std::string_view(p.family)=="tree"||std::string_view(p.family)=="pine"||std::string_view(p.family)=="palm"||std::string_view(p.family)=="burnt"||std::string_view(p.family)=="shrub") {
            const std::string_view family(p.family);
            const double crown_radius=std::clamp(p.scale,.08,4.)*(family=="tree"?2.7:family=="palm"?3.8:family=="pine"?1.15:family=="burnt"?2.1:.85);
            const double margin=std::max(2.,crown_radius);
            bool blocked=terrain.sample(point).road;
            for(unsigned t=0;t<teams;++t)blocked|=std::abs(site[0]-keep_sites[t][0])<(t?21.:17.)&&std::abs(site[1]-keep_sites[t][1])<(t?25.:22.);
            for(unsigned i=0;i<field_nodes;++i)blocked|=space.dist(point,nodes[i].flag)<5.;
            for(const auto &clearance:clearances) {
                const auto d=space.log(clearance.point,point);const auto f=space.frame(clearance.point,clearance.yaw);
                blocked|=std::abs(space.dot(d,f.east))<clearance.half_width+margin&&std::abs(space.dot(d,f.north))<clearance.half_depth+margin;
            }
            if(blocked)return;
        }
        const std::string_view family(p.family);
        const bool ground_family=family=="camp"||family=="tree"||family=="pine"||family=="palm"||family=="shrub"||family=="burnt"||family=="rock";
        const auto anchored=ground_family?point:space.from_fermi(site[0],site[1],p.up*.22);
        const char *name=family=="tree"?"Island broadleaf":family=="pine"?"Island conifer":family=="burnt"?"Dead timber":
            family=="palm"?"Coastal palm":family=="shrub"?"Low coastal shrub":family=="fire"?"Torch":
            family=="rock"?"Coastal boulder":family=="prison"?"Abandoned prison building":family=="cave"?"Coastal cave":
            family=="shore_ship"?"Offshore ship":family=="camp"?"Canvas camp":family=="barrel"?"Supply barrel":
            family=="crate"?"Supply crate":family=="wagon"?"Supply wagon":family=="crane"?"Cargo crane":"Coastal ruins";
        place(p.family,name,anchored,pi-p.yaw*pi/180.,std::clamp(p.scale,.08,4.));
    };
    for(const auto &p:survey::scenery)dress(p);
    for(const auto &p:survey::extra_trees)dress(p);
    // A few source-backed stones omitted by the coarse per-cell scenery selection.
    // Their presentation is non-solid; positions follow the existing terrain bed.
    // Source transforms, envelope and the terrain-offset audit are recorded in
    // docs/isle-of-conquest/SCATTER-ROCKS.md.
    struct ScatterRock { const char *asset; double north,west,yaw,scale; };
    constexpr ScatterRock scatter[] = {
        {"quarry_scatter_rock",337.94206,-1138.85872,40.0,1.5898438},
        {"quarry_scatter_rock",307.48112,-1193.53841,331.5,1.5898438},
        {"inlet_scatter_rock",542.54753,-603.62630,235.0,.5195312},
    };
    for(const auto &rock:scatter)
        place(rock.asset,"Coastal stone",surface(source_site(rock.north,rock.west)),
              pi-rock.yaw*pi/180.,rock.scale);
    // Additional source-positioned mineral fragments were lost during the
    // one-per-cell scenery reduction. They are presentation-only and are
    // seated on the native terrain; keep paths and objective areas clear.
    for(const auto &rock:quarry::rocks) {
        const auto point=surface(source_site(rock.north,rock.west));
        const auto sample=terrain.sample(point);
        if(sample.water || sample.road || space.dist(space.ground(point),space.ground(nodes[Quarry].flag))<4.)continue;
        place(rock.asset,"Quarry mineral fragment",point,pi-rock.yaw*pi/180.,rock.scale);
    }
    // Retained offshore placements use independently authored faceted ice.
    // They are presentation only until the source collision/shore access is
    // fitted separately; the ocean and navigation remain authoritative.
    for(const auto &iceberg:coast::icebergs) {
        const auto site=source_site(iceberg.north,iceberg.west);
        const auto anchor=space.from_fermi(site[0],site[1],iceberg.up*.22);
        place(iceberg.asset,"Offshore iceberg",anchor,pi-iceberg.yaw*pi/180.,iceberg.scale);
    }
    constexpr std::array stations{source_site(1510,-560),source_site(1300,-1150),source_site(850,-1460),
        source_site(220,-1290),source_site(80,-760),source_site(360,-300),source_site(900,-110),source_site(1400,-260)};
    for(unsigned i=0;i<8;++i)perimeter[i]=surface(stations[i]);
}
} // namespace curved::saltwake
