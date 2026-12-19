#include "modes/tideglass/battlefield.hpp"
#include "modes/tideglass/mine.hpp"
#include "modes/tideglass/buildings.hpp"
#include "modes/tideglass/ship.hpp"
#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace curved::tideglass {
namespace {
struct ReferencePlacement {
    const char *visual,*name,*reference;Site site;double height,yaw,scale;
};
#include "reference_placements.inc"
struct WallStation { Site site;double crest; };
#include "wall_layout.inc"
constexpr auto &houses=buildings;
bool within(Site a,Site b,double r){return std::hypot(a.east-b.east,a.north-b.north)<r;}
bool vegetation(std::string_view name) {
    return name=="pine"||name=="oak"||name=="bush"||name=="grass"||name=="reeds";
}
bool loose_dressing(std::string_view name) {
    return name=="barrel"||name=="crate"||name=="wagon"||name=="minecart"||name=="coal"||
           name=="chair"||name=="bench"||name=="table"||name=="anvil"||name=="cauldron"||
           name=="mailbox"||name=="stump"||name=="rubble"||name=="mound"||name=="grave";
}
}

Battlefield::Battlefield(std::shared_ptr<const LandscapeContent> content):terrain(evaluate_landscape(content, [&] { return terrain_recipe(); }),76170783,curvature) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    for(std::size_t team=0;team<team_count;++team)place_base(team);
    place_districts();place_rim();place_mine();place_reference();place_furnishings();
}
h3::Vec Battlefield::fixed(Site p,double height) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr); return terrain.space().from_fermi(-p.east,p.north,height); }
h3::Vec Battlefield::ground(Site p) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr); return terrain.surface(fixed(p,0)); }
h3::Vec Battlefield::bridge_point(std::size_t i,double x,double z) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &bridge=crossings.at(i);
    return terrain.space().offset(fixed(bridge.center,bridge.grade),x,0,z,bridge.yaw);
}
h3::Vec Battlefield::vault_point(double east,double rise,double north) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.space().offset(fixed(mine_stations[0],mine_floor),east,rise,north);
}
h3::Vec Battlefield::loft_point(double east,double rise,double north) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return terrain.space().offset(fixed(houses[5].site,houses[5].height),east,rise,north,houses[5].yaw);
}
double Battlefield::heading(h3::Vec p,h3::Vec toward) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space=terrain.space();const auto frame=space.frame(p);const auto direction=space.log(p,toward);
    return std::atan2(space.dot(direction,frame.east),space.dot(direction,frame.north));
}
std::size_t Battlefield::add(std::string_view visual,std::string_view name,h3::Vec point,double yaw,double scale,int faction,bool enabled,GroundEffectTag effect) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto result=props.size();
    props.push_back({"tideglass:"+std::string(visual),std::string(name),point,yaw,scale,faction,enabled,effect});
    return result;
}
void Battlefield::place_base(std::size_t team) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &camp=camps[team];auto &base=bases[team];const auto &space=terrain.space();
    const auto gate=fixed(camp.gate,camp.grade);
    const auto at=[&](double x,double z){return space.offset(gate,x,0,z,camp.yaw);};
    base.start={gate,at(0,-5),camp.yaw,add(team==0?"stronghold_closed_gate":"landing_closed_gate","Starting gate",gate,camp.yaw,1,int(team)),{}};
    base.exit=terrain.surface(at(0,team==0?8.5:42.));
    for(std::size_t i=0;i<base.open.size();++i)
        base.open[i]=add(team==0?"stronghold_open_leaf":"landing_open_leaf","Open gate leaf",at(i==0?-8.1:8.1,-2.9),camp.yaw+pi/2,1,int(team),false);
    if(team==0) {
        for(const double x:{-9.,9.})add("stronghold_gate_torch","Stronghold gate torch",at(x,1.2),camp.yaw);
        base.yard=ground(from_source(908.274,1338.60));
        base.room=fixed(buildings[6].site,buildings[6].height);
        add("stronghold_hall","Stronghold turreted hall",base.room,buildings[6].yaw);
        const auto hall_root=fixed(buildings[6].site,27.8198*.72);
        const auto tower=space.offset(hall_root,3.68*.72,0,-11.47*.72,buildings[6].yaw);
        const double tower_yaw=space.transport_yaw(hall_root,tower,buildings[6].yaw);
        add("stronghold_tower","Stronghold tiered turret",tower,tower_yaw);
        add("stronghold_spire","Stronghold high turret",space.offset(tower,0,20.,0),tower_yaw);
        add("house_e","Stronghold second house",fixed(buildings[7].site,buildings[7].height),buildings[7].yaw);
        // Polygonal boundary fitted to the enclosure's source footprint. The
        // front gap matches the native gate and keeps the source launch lane.
        // Envelope controls measured from the two source fence groups.
        // Resolve in the same rigid hall frame as its attachments, then omit
        // segments in the explicitly wider native launch opening.
        constexpr std::array<Site,10> ring{{{22.05,-70.03},{-.83,-72.74},{-15.28,-43.49},{-23.51,-24.59},
            {-18.41,8.26},{10.1,10.29},{32.19,-3.23},{46.44,-24.78},{43.41,-56.99},{29.18,-67.59}}};
        const auto enclosure=[&](Site p){return space.offset(hall_root,p.east*.72,0,-p.north*.72,buildings[6].yaw);};
        for(std::size_t i=1;i<ring.size();++i) {
            const auto a=enclosure(ring[i-1]),b=enclosure(ring[i]);
            const double distance=space.dist(a,b);const int count=int(std::ceil(distance/7.));
            for(int j=0;j<count;++j) {
                const auto p=space.interpolate(a,b,(j+.5)/count);
                const auto local=space.log(gate,p);const auto axes=space.frame(gate,camp.yaw);
                if(std::abs(space.dot(local,axes.east))<8.5&&std::abs(space.dot(local,axes.north))<6.)continue;
                bool obstructs_room=false;
                for(const auto index:{6,7}) {
                    const auto &house=buildings[index];const auto root=fixed(house.site,house.height);
                    const auto delta=space.log(root,space.lift(space.ground(p),house.height));const auto frame=space.frame(root,house.yaw);
                    const double x=space.dot(delta,frame.east),z=space.dot(delta,frame.north)-house.body_z;
                    obstructs_room|=std::abs(x)<house.width*.5+1.4&&std::abs(z)<house.depth*.5+1.4;
                    obstructs_room|=std::abs(x-house.door)<3.1&&z>house.depth*.5&&z<house.depth*.5+6.0;
                }
                if(obstructs_room)continue;
                add("stronghold_fence","Stronghold stone enclosure",terrain.surface(p),heading(p,b)+pi/2,std::min(1.25,distance/count/7.6));
            }
        }
        add("stronghold_gate_return","Stronghold gate return",at(-16,0),camp.yaw);
        add("stronghold_gate_return","Stronghold gate return",at(16,0),camp.yaw);
    } else {
        for(const double x:{-8.5,8.5})add("landing_standard","Landing gate standard",at(x,.8),camp.yaw,1,int(team));
        // The dock, ship deck and initial roster share an actual upper support.
        const auto dock=at(0,-12.);add("dock","Landing dock",dock,camp.yaw);
        base.start.interior_floor=dock;base.start.floor_exit=0;
        base.yard=at(0,-9.);
        const auto ship=fixed(ship_fit::site,camp.grade);const double yaw=ship_fit::yaw();
        add("ship_mid","Staging ship deck and hold",ship,yaw);
        const auto section=[&](std::string_view visual,std::string_view name,double y,double z,double scale=1.) {
            const auto p=space.offset(ship,0,y,z,yaw);
            add(visual,name,p,space.transport_yaw(ship,p,yaw),scale);
        };
        section("ship_rig","Staging ship high rigging",20.,2.);
        section("ship_rig","Staging ship foremast",12.,23.,.70);
        section("ship_rig","Staging ship mizzen",10.,-26.,.62);
        section("ship_bow","Staging ship prow",0,23.);
        const auto spar=space.offset(ship,1.413,3.026,32.615,yaw);
        add("ship_bowsprit","Staging ship measured forward spar",spar,space.transport_yaw(ship,spar,yaw));
        section("ship_stern","Staging ship cabins",0,ship_fit::aft);
        base.room=space.offset(ship,0,0,ship_fit::aft,yaw);
        // Source side platforms; preserve the central supported launch lane.
        add("side_pier","Landing lateral pier",space.offset(dock,-12.5,0,-3.8,camp.yaw),camp.yaw);
        // Sloped gangway reaches the low coastal approach.
        add("gangway","Dock shore gangway",space.offset(gate,0,-2.4,15.,camp.yaw),camp.yaw);
    }
}
void Battlefield::place_districts() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    constexpr std::array names{"swiftness","renewal","fury"};
    constexpr std::array effects{GroundEffectType::Swiftness,GroundEffectType::Renewal,GroundEffectType::Fury};
    for(std::size_t i=0;i<site_count;++i) {
        auto &post=posts[i];const auto &d=districts[i];
        post.point=ground(d.post);post.yard=ground(d.yard);
        post.supply=fixed(houses[i==0?0:i==1?1:4].site,houses[i==0?0:i==1?1:4].height+.04);
        // The source trigger is inside each cottage. Keep its fitted origin,
        // with the native room floor supplying the final normal height.
        post.prism=add("signal_post",d.name,post.point);
        post.contention=add("contention","Contested flag",post.point,0,1,-1,false);
        post.pickup=add(names[i],supply_names[i],post.supply,0,1,-1,false,{effects[i],supply_reach});
    }
    for(const auto &house:std::span(houses).first(6)) {
        add(house.visual,house.name,fixed(house.site,house.height),house.yaw);
        placement_decisions.push_back({house.reference,"authored building at fitted source origin; native aperture, floors and approach"});
    }
    for(std::size_t i=0;i<crossings.size();++i)add("fixed_bridge",crossings[i].name,bridge_point(i,0,0),crossings[i].yaw);
    add("mine_entrance","Raised Gilnean mine house",fixed(gallery,gallery_grade),
        fitted_heading(gallery,pi+314.5*pi/180,gallery_grade));
}
void Battlefield::place_mine() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space=terrain.space();
    const auto entry=mine_entry(space);
    add("mine_entry_ramp","Mine entry grade",entry.center,entry.yaw);
    // Overlap a full-width collar across the House-to-ext join. The source
    // portal is wider than the adapted galleries; bare module ends exposed
    // the clipped terrain's exterior through a slit beside the first gallery.
    const auto throat=fixed(mine_stations[0],mine_floor);
    const double throat_yaw=heading(throat,fixed(mine_stations[1],mine_floor));
    const auto collar=space.offset(throat,0,0,3.,throat_yaw);
    add("mine_throat","Mine entrance rock throat",collar,space.transport_yaw(throat,collar,throat_yaw));
    for(const auto &piece:mine_pieces(space)) {
        if(piece.room)add("mine_room","Mine reference chamber",piece.center,piece.yaw);
        else add(in_mine_chamber(space,piece.center)?"mine_open_segment":"mine_segment","Covered mine gallery",piece.center,piece.yaw,piece.length/20.);
    }
    for(const auto &wall:mine_shell_walls(space))add("mine_room_wall","Mine chamber outer rock shell",wall.center,wall.yaw);
}
void Battlefield::place_rim() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto island=from_source(1213.02116,1358.52116);
    // Raw foundation extrema are not a tower's above-ground height.
    const auto at=fixed(island,36.49895*.72);
    add("lighthouse_base","Offshore lighthouse foundation",at,-214.054993*pi/180);
    add("lighthouse_shaft","Offshore lighthouse taper",terrain.space().offset(at,0,22,0));
    add("lighthouse_upper","Offshore lighthouse upper taper",terrain.space().offset(at,0,48,0));
    add("lighthouse_lantern","Offshore lighthouse lantern",terrain.space().offset(at,0,63,0));
    add("house_e","Offshore lighthouse keeper wing",terrain.space().offset(at,8.,10.,-10.),.5,.65);
    add("house_e","Offshore lighthouse service wing",terrain.space().offset(at,-10.,10.,4.),2.2,.55);
    add("broken_lighthouse","Broken coastal lighthouse",fixed(from_source(1037.63053,1377.69010),91.22819*.72),-70*pi/180);
    struct Scene { const char *recipe,*name;Site site;double z,yaw,scale; };
    constexpr Scene scenes[]{
        {"ruin","Overlook ruined cottage",from_source(1291.88053,1108.9401),13.8772*.72,-125.5*pi/180,1.},
        {"ruin","Northeast rear ruin",from_source(1375.38053,835.49382),48.4509*.72,-157*pi/180,1.},
        {"ruin","Northeast cliff ruin",from_source(1423.16081,825.47624),47.32219*.72,-85*pi/180,1.},
        {"wreck","Western wreck",from_source(1358.34049,1311.27116),-4.12686*.72,-151.5*pi/180,1.5},
        {"wreck","Western broken hull",from_source(1297.29069,1282.41081),-32.3243*.72,-152.5*pi/180,1.6},
        {"wreck","Western forsaken wreck",from_source(1280.88053,1339.3112),-25.43265*.72,-211.5*pi/180,1.8},
        {"wreck","Outer northwest wreck",from_source(1366.22135,1438.67057),-7.7652*.72,-161*pi/180,1.8},
        {"wreck","Detached wreck aft",from_source(1419.77116,1209.83073),-18.08551*.72,-170*pi/180,1.},
    };
    for(const auto &s:scenes) {
        // The ruin recipe's long Z axis represents model 308869's local +Y.
        // Transform that axis from the source placement into the native
        // transported frame; a negated ADT angle is only a chart guess.
        const double yaw=std::string_view(s.recipe)=="ruin"
            ?fitted_heading(s.site,-s.yaw-pi/2,s.z):s.yaw;
        const auto origin=fixed(s.site,s.z);
        add(s.recipe,s.name,origin,yaw,s.scale);
        if(std::string_view(s.recipe)=="ruin") {
            const auto top=terrain.space().offset(origin,0,10.,0,yaw);
            add("ruin_upper",std::string(s.name)+" broken gables",top,terrain.space().transport_yaw(origin,top,yaw),s.scale);
        }
    }
    constexpr std::array ships{from_source(1613.43132,1084.75065),from_source(1482.27116,1116.47135),from_source(1623.52995,950.03678)};
    for(std::size_t i=0;i<ships.size();++i) {
        const auto p=fixed(ships[i],1.);const auto &space=terrain.space();const double yaw=3.2+i*.24;
        add("ship_mid","Northern offshore fleet",p,yaw);
        const auto section=[&](std::string_view visual,std::string_view name,double y,double z,double scale=1.) {
            const auto q=space.offset(p,0,y,z,yaw);add(visual,name,q,space.transport_yaw(p,q,yaw),scale);
        };
        section("ship_bow","Northern fleet prow",0,23);
        const auto spar=space.offset(p,1.413,3.026,32.615,yaw);
        add("ship_bowsprit","Northern fleet forward spar",spar,space.transport_yaw(p,spar,yaw));
        section("ship_stern","Northern fleet stern",0,-26);
        section("ship_rig","Northern fleet high rigging",20,2);
        section("ship_rig","Northern fleet foremast",12,23,.70);
    }
    // Source rowboats are separate WMOs, rather than an invented dock district.
    for(const auto &p:std::array{from_source(1029.75456,1276.95378),from_source(1042.35319,1266.82682),from_source(1344.07389,1033.50944),from_source(1348.06999,1020.62956)})
        add("rowboat","Coastal rowboat",ground(p),.4);
    const auto &space=terrain.space();
    for(std::size_t i=1;i<std::size(wall_stations);++i) {
        const auto &a=wall_stations[i-1],&b=wall_stations[i];
        const int count=int(std::ceil(space.dist(ground(a.site),ground(b.site))/14.));
        for(int j=0;j<count;++j) {
            const double t=(j+.5)/count;
            const Site p{a.site.east+(b.site.east-a.site.east)*t,a.site.north+(b.site.north-a.site.north)*t};
            const double crest=a.crest+(b.crest-a.crest)*t;
            const auto top=fixed(p,crest);const double yaw=heading(top,fixed(b.site,crest));
            add("wall_foundation","Landward wall continuous foundation",fixed(p,crest-101.5),yaw,2.);
            add("great_wall","Landward Gothic curtain crest",fixed(p,crest-41.5),yaw,2.);
        }
    }
    for(const auto &tower:wall_towers) {
        const double floor=space.fermi(ground(tower.site))[2];
        const double scale=std::clamp((tower.crest-floor)/49.,.7,3.);
        add("wall_tower","Landward wall buttressed tower",fixed(tower.site,tower.crest-49.*scale),-.227,scale);
        add("wall_tower_roof","Landward wall steep tower crown",fixed(tower.site,tower.crest-24.*scale),-.227,scale);
    }
    placement_decisions.push_back({"placement.70783-6024194","wall footprint and crest fit from source numeric sections; procedural buried foundation and Gothic towers"});
}
void Battlefield::place_reference() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto entry=mine_entry(terrain.space());
    const auto entry_axes=terrain.space().frame(entry.center,entry.yaw);
    for(const auto &p:references) {
        std::string reason="authored at source XY/yaw/scale";
        const std::string_view visual=p.visual;
        const std::string_view name=p.name;
        const bool falls_ground=visual=="rock"&&name=="worgen mine rock ground 07";
        const bool falls_pillar=visual=="rock"&&name=="worgen mine rock pillar 03";
        const bool falls_wall=visual=="rock"&&name=="worgen mine rock wall 04";
        const bool falls_rock=falls_ground||falls_pillar||falls_wall;
        const std::string_view recipe=falls_ground?"waterfall_rock_ground":falls_pillar?"waterfall_rock_pillar":
            falls_wall?"waterfall_rock_wall":visual=="barricade"&&name=="worgen barricade 03"?"worgen_barricade":visual;
        if(falls_rock)reason="authored at source root with measured waterfall rock envelope and approximate native collision";
        if(visual=="footbridge")reason="authored at source root with measured footbridge span and corrected long-axis bearing";
        const bool plant=vegetation(visual);
        if(visual=="coal"||visual=="minecart"||visual=="crate"||visual=="rock") {
            const auto delta=terrain.space().log(entry.center,fixed(p.site,mine_floor));
            if(std::abs(terrain.space().dot(delta,entry_axes.east))<5.&&std::abs(terrain.space().dot(delta,entry_axes.north))<15.)
                reason="omitted: native mine-entry aisle; ordinary current source entry is unproved";
        }
        if(visual=="gate")reason="authored: source garden gate in an open native pose; current source access state unproved";
        if(plant) {
            if(trail(p.site.east,p.site.north)>.55)reason="omitted: native route clearance";
            for(const auto &d:districts)if(within(p.site,d.post,6.2)||within(p.site,d.yard,6.5))reason="omitted: objective/graveyard clearance";
            for(const auto &house:houses) {
                if(!within(p.site,house.site,27))continue;
                const auto origin=fixed(house.site,house.height);
                const auto axes=terrain.space().frame(origin,house.yaw);
                const auto delta=terrain.space().log(origin,fixed(p.site,house.height));
                if(std::abs(terrain.space().dot(delta,axes.east))<house.width*.5+1.1&&
                   std::abs(terrain.space().dot(delta,axes.north))<house.depth*.5+1.1)
                    reason="omitted: native building footprint clearance";
            }
            if(within(p.site,camps[0].gate,12)||within(p.site,camps[1].gate,12))reason="omitted: starting lane clearance";
        }
        placement_decisions.push_back({p.reference,reason});
        if(reason.starts_with("omitted"))continue;
        // Resolve long source fence/track spans in short physical sections.
        // Chart spacing is not native length, and a level eight-metre rail
        // cannot follow the terrain merely by moving its centre downward.
        if(visual.starts_with("fence") || visual=="track") {
            const auto &space=terrain.space();
            const bool track=visual=="track";
            const bool curved_track=track&&name.find("curve")!=std::string_view::npos;
            // Measured 310684/310685 source X span, including its asymmetric
            // root offset. 310683 bends through a separately authored ellipse.
            constexpr double rail_span=11.295457,rail_center=-.345527;
            const double length=track?rail_span:visual=="fence"?8.22706:visual=="fence_short"?3.10204:
                                visual=="fence_rail"?9.21182:18.09570;
            const unsigned count=track?(curved_track?5:8):visual=="fence_short"?1:visual=="fence_long"?6:3;
            const double unit=track?rail_span/8:length/count;
            const auto site_at=[&](double fraction) {
                double x=track?0.:(fraction-.5)*length;
                double z=track?rail_center+(fraction-.5)*rail_span:0.;
                if(curved_track) {
                    const double angle=(1-fraction)*pi/2;
                    x=3.98-3.98*std::sin(angle);
                    z=3.32-5.*std::cos(angle);
                }
                const double u=(std::cos(p.yaw)*x+std::sin(p.yaw)*z)*p.scale;
                const double v=(-std::sin(p.yaw)*x+std::cos(p.yaw)*z)*p.scale;
                return Site{p.site.east-u,p.site.north+v};
            };
            const auto height_at=[&](Site site) {
                // Retain intentional raised fence origins where there is no
                // nearby source-ground match; rails always rest on the bed.
                return track||std::abs(terrain.space().height(ground(p.site))-p.height)<2.
                    ?ground(site):fixed(site,p.height);
            };
            for(unsigned section=0;section<count;++section) {
                const auto site=site_at((section+.5)/count),left=site_at(double(section)/count),right=site_at(double(section+1)/count);
                const auto a=height_at(left),b=height_at(right),at=height_at(site);
                const double span=space.dist(space.ground(a),space.ground(b));
                const double heading_along=heading(at,b);
                if(track) {
                    const auto axes=space.frame(at,heading_along);
                    const auto delta=space.log(at,b)-space.log(at,a);
                    const double slope=space.dot(delta,axes.up)/std::max(.01,span);
                    const int grade=std::clamp(int(std::lround(slope/.20)),-3,3)+3;
                    add("track_grade_"+std::to_string(grade),p.name,at,heading_along,span/unit);
                } else {
                    add(std::string(visual)+"_panel",p.name,at,heading_along-pi/2,span/unit);
                }
            }
            placement_decisions.back().reason="source span divided into short native sections with fitted endpoints and local ground support";
            continue;
        }
        auto at=fixed(p.site,p.height);
        // Retain water-floating origins; grounded families settle on the native
        // surface at the unchanged horizontal coordinate, and log that policy.
        const auto settled=ground(p.site);
        if(plant || ((!falls_rock&&(visual=="rock"||visual=="rubble"||visual=="grave"||visual=="mound"||visual=="wall"||visual.starts_with("fence")||visual=="lamp"))&&
                     std::abs(terrain.space().height(settled)-p.height)<2.))at=settled;
        // The source footbridge's long axis is local Y; the native recipe's
        // long axis is Z. Turn its fitted bearing by a quarter turn.
        const double yaw=fitted_heading(p.site,p.yaw+((visual=="gate"||visual=="footbridge")?pi/2:0),p.height);
        const double normalization=falls_ground?4.:falls_wall?2.:1.;
        const double scale=std::clamp(p.scale/normalization,.15,3.);
        const auto placed=add(recipe,p.name,at,yaw,scale);
        if(loose_dressing(visual))dressing_supports.push_back({placed,p.reference,{}});
        if(visual=="pine")add("pine_upper",p.name,terrain.space().offset(at,0,20.*scale,0,yaw),yaw,scale);
    }
}
void Battlefield::place_furnishings() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    struct Furnishing { std::size_t building;const char *visual,*name,*reference;std::array<double,3> local;double yaw,scale; };
    #include "furnishings.inc"
#include "ship_furnishings.inc"
    const auto &furniture = landscape_cached("tideglass/furniture", [&] { std::vector<Furnishing> all(floor_furniture.begin(),floor_furniture.end()); all.insert(all.end(),ship_furniture.begin(),ship_furniture.end()); return all; });
    const auto &space=terrain.space();
    for(const auto &p:furniture) {
        const bool ship=p.building==buildings.size();
        const auto origin=ship?fixed(ship_fit::site,camps[1].grade):fixed(buildings[p.building].site,buildings[p.building].height);
        const double yaw=ship?ship_fit::yaw():buildings[p.building].yaw;
        const auto at=space.offset(origin,p.local[0],p.local[1],p.local[2],yaw);
        const auto placed=add(p.visual,p.name,at,space.transport_yaw(origin,at,yaw+p.yaw),p.scale);
        if(p.visual==std::string_view("barrel")||p.visual==std::string_view("crate"))
            dressing_supports.push_back({placed,p.reference,{}});
        placement_decisions.push_back({p.reference,"selected numeric attachment fitted in rigid native room frame; upright primitive approximation"});
    }
}
} // namespace curved::tideglass
