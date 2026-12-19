#include "modes/stormglass/battlefield.hpp"
#include "world/structure.hpp"
#include "sim/world.hpp"
#include <cmath>

namespace curved::stormglass {
namespace {
constexpr std::array cache_visuals{"swiftness","renewal","fury"};
constexpr std::array cache_names{"Swiftness","Renewal","Fury"};
constexpr std::array cache_tags{GroundEffectType::Swiftness,GroundEffectType::Renewal,GroundEffectType::Fury};
struct ReferencePlacement {
    unsigned id;
    const char *recipe;
    double east,north,height,bearing,scale;
};
#include "reference_placements.inc"
#include "modes/stormglass/ownership_survey.inc"
} // namespace
Battlefield::Battlefield(Catalog &catalog):terrain(evaluate_landscape(catalog, [] { return field_recipe(); }),370813,curvature) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space=terrain.space();
    const auto point=[&](Site s){return space.from_fermi(s.east,s.north,s.height);};
    const auto bearing=[&](Site s,double angle) {
        return heading(point(s),point({s.east+std::sin(angle)*.3,s.north+std::cos(angle)*.3,s.height}));
    };
    for(std::size_t i=0;i<spans.size();++i) {
        bridges[i]=author_span(catalog,terrain,spans[i],static_cast<int>(i));
        add(spans[i].id,spans[i].name,bridges[i].pose.origin,bridges[i].pose.yaw,building_recipe_scale);
    }
    for(std::size_t i=0;i<landmarks.size();++i) {
        const auto &s=landmarks[i];
        buildings[i]={point(s.building),bearing(s.building,s.yaw)};
        courts[i]=surface(s.court);yards[i]=surface(s.graveyard);
        add(s.id,s.name,buildings[i].origin,buildings[i].yaw,i==2?1.:building_recipe_scale);
        if(i==0)for(const auto shell:{"archive_shell_lower","archive_shell_upper"})
            add(shell,s.name,buildings[i].origin,buildings[i].yaw,building_recipe_scale);
        for(std::size_t j=0;j<masts[i].size();++j) {
            const auto &standard=standard_plans[i][j];
            const auto signal=surface(standard.site);
            masts[i][j]=add("signal_mast",std::string(s.name)+" standard "+std::to_string(standard.source_guid),
                            signal,bearing(standard.site,standard.bearing));
        }
        waystones[i]=add("waystone",std::string(s.name)+" graveyard",terrain.surface(space.offset(yards[i],2.7,0,3.3)));
    }
    courts[0]=buildings[0].point(space,0.,.13,0.);
    // One metre along the terrain connects the Draenei marker's otherwise
    // isolated survey facet and clears the Fel Reaver marker's debris.
    courts[1]=terrain.surface(space.offset(courts[1],0.,0.,1.));
    courts[2]=terrain.surface(space.offset(courts[2],-1.,0.,0.));
    // The source delivery marker falls on a tiny isolated survey facet next
    // to the native Saffron stairs. Use their adjacent supported approach so
    // the navigation graph can reach the capture/delivery point.
    courts[3]=terrain.surface(space.offset(buildings[3].point(space,0.,.95,-12.),-.5,0.,.866025403784));
    for(std::size_t i=0;i<annexes.size();++i) {
        const auto &plan=annex_plans[i];
        annexes[i]={point(plan.origin),bearing(plan.origin,plan.yaw)};
        add(plan.id,std::string("Shattercourt ")+plan.id,annexes[i].origin,annexes[i].yaw,i<2?building_recipe_scale:1.);
    }
    for(int team=0;team<teams;++team) {
        starts[team]={point(launches[team]),heading(point(launches[team]),surface(launch_landings[team]))};
        landings[team]=surface(launch_landings[team]);
        add("launch_deck",team==0?"Aurora starting shelf":"Cinder starting shelf",starts[team].origin,starts[team].yaw,building_recipe_scale,team);
        gates[team]=add("launch_gate","Preparation forcefield",starts[team].origin,starts[team].yaw,building_recipe_scale,team);
        bubbles[team]=add("launch_bubble","Preparation bubble",starts[team].origin,starts[team].yaw,building_recipe_scale,team);
    }
    flag_home=surface(lens);
    for(std::size_t i=0;i<caches.size();++i) {
        supplies[i]=surface(caches[i].site);
        if(i==0)supplies[i]=buildings[0].point(space,0.,.13,11.05);
        if(i==1)supplies[i]=buildings[1].point(space,-2.55,1.82,.09);
        if(i==3)supplies[i]=buildings[3].point(space,0.,.28,0.);
        const auto kind=static_cast<std::size_t>(caches[i].type);
        supply_models[i]=add(cache_visuals[kind],cache_names[kind],supplies[i],0.,1.,-1,false,{cache_tags[kind],1.45});
    }
    dress_land();
    // The measured center cannon base is the reference's flag stand. Its
    // native paving owns the flag's footing, not the terrain below the model.
    for(const auto &p:props)if(p.name=="Survey 12417044 cannon_base") {
        WorldObject object;
        object.position=p.position;object.yaw=p.yaw;object.scale=p.scale;
        object.walk_surfaces=recipe_walk_surfaces(catalog.visuals.at(p.visual),p.scale);
        const auto supports=structure_supports(object,space,flag_home);
        for(const auto support:supports)if(space.height(support)>space.height(flag_home))flag_home=support;
    }
    // Conservative procedural envelopes differ from the original irregular
    // collision. Keep each pickup close to its measured room/site, and record
    // any small clearance displacement instead of burying it in a machine.
    World placement(catalog,terrain,false,30,std::span(props),false);
    for(std::size_t i=0;i<supplies.size();++i) {
        const auto original=supplies[i];
        if(placement.position_clear(original,.61))continue;
        bool found=false;
        for(int ring=1;ring<=10&&!found;++ring)for(int j=0;j<24&&!found;++j) {
            const double angle=j*6.283185307179586/24.;
            auto p=terrain.surface(space.offset(original,std::sin(angle)*ring*.4,0,std::cos(angle)*ring*.4));
            if(placement.position_clear(p,.61)) {
                supplies[i]=p;supply_adjustments[i]=space.dist(space.ground(original),space.ground(p));
                props[supply_models[i]].position=p;found=true;
            }
        }
        if(!found)throw std::runtime_error("No clear native Stormglass pickup approach");
    }
}
h3::Vec Battlefield::surface(double e,double n) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr); return terrain.surface(terrain.space().from_fermi(e,n)); }
h3::Vec Battlefield::launch_slot(int team,std::size_t slot) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const double x=(static_cast<int>(slot%5)-2)*3.50,z=(static_cast<int>(slot/5)-1)*4.35;
    return starts[team].point(terrain.space(),x,launch_floor,z);
}
double Battlefield::heading(h3::Vec from,h3::Vec to) const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space=terrain.space();const auto axes=space.frame(from);const auto delta=space.log(from,to);
    return std::atan2(space.dot(delta,axes.east),space.dot(delta,axes.north));
}
std::size_t Battlefield::add(std::string_view asset,std::string_view name,h3::Vec point,double yaw,
                             double scale,int team,bool enabled,GroundEffectTag effect) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    props.push_back({std::string("stormglass:")+std::string(asset),std::string(name),point,yaw,scale,team,enabled,effect});
    return props.size()-1;
}
void Battlefield::dress_land() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space=terrain.space();
    for(const auto &p:references) {
        // These two source overhangs are represented by the supported start
        // rocks above. Drawing the former visual-only caps as well obscures
        // the roster and duplicates the island's upper surface.
        if(p.id==995848 || p.id==995856)continue;
        const auto origin=space.from_fermi(p.east,p.north,p.height);
        const auto target=space.from_fermi(p.east+std::sin(p.bearing)*.3,p.north+std::cos(p.bearing)*.3,p.height);
        add(p.recipe,std::string("Survey ")+std::to_string(p.id)+" "+p.recipe,origin,heading(origin,target),p.scale);
    }
}
} // namespace curved::stormglass
