#include "modes/kilnwater/battlefield.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>

namespace curved::kilnwater {
namespace {
struct SceneProp { unsigned source_id; const char *visual; Site site; double height,source_yaw,scale;
    bool fixed,plant;double crown_height,crown_radius; };
#include "prop_placements.inc"
struct Furnishing {unsigned parent,index;const char *visual;double x,y,z,yaw,scale;};
#include "furnishing_placements.inc"
} // namespace

Battlefield::Battlefield(std::uint32_t seed, std::shared_ptr<const LandscapeContent> content):terrain(evaluate_landscape(content, [&] { return field_recipe(); }),seed,curvature) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space=terrain.space();
    props.reserve(std::size(scenery)+std::size(furniture)+structures().size()+16);
    for(const auto &s:structures()) {
        place(s.visual,s.name,structure_origin(space,s),structure_heading(space,s),s.scale);
        if(std::string_view(s.visual)=="kilnwater:guard_tower") {
            place("kilnwater:guard_tower_upper","Tower spiral and open crown",structure_origin(space,s),structure_heading(space,s),s.scale);
            place("kilnwater:guard_tower_collision","Tower hollow-shell collision",structure_origin(space,s),structure_heading(space,s),s.scale);
        }
        ++structure_count;
    }
    static const auto starts_source = authored_landscape_table("kilnwater/authored/battlefield/starts_source", [] { return std::array{survey_site(1834.07117,1077.63721),survey_site(2671.62427,744.13196)}; });
    static const auto graves_source = authored_landscape_table("kilnwater/authored/battlefield/graves_source", [] { return std::array{survey_site(1759.34546,1073.17358),survey_site(2654.18750,619.06427)}; });
    // Named WorldSafeLocs 4848..4851, build 8.1.5.29683. The independent
    // source/paper/native audit is retained in the owning reference archive.
    static const auto start_facings = authored_landscape_table("kilnwater/authored/battlefield/start_facings", [] { return std::array{350.26208496094,183.49650573731}; });
    static const auto grave_facings = authored_landscape_table("kilnwater/authored/battlefield/grave_facings", [] { return std::array{0.,99.94512939453}; });
    for(int team=0;team<teams;++team) {
        const auto muster=surface(starts_source[team]);
        const double yaw=native_heading(space,starts_source[team],start_facings[team]*half_turn/180.);
        const auto gate=terrain.surface(space.offset(muster,0.,0.,24.,yaw));
        // Arcane appearance follows the reference. Ring collision and its 60m
        // radius are an explicit native staging policy, not a measured server dome.
        domes[team]=place("kilnwater:staging_dome","Staging barrier",muster,0.,60./18.,team);
        starts[team]={gate,muster,yaw,domes[team],{}};
        // Dock-local XY is independently inverted from safe location 4850 and
        // placement 9865495. The .35 support height is the procedural deck.
        graves[team]=team==0?landmark_point(9865495,-.18878,5.13682,.35):surface(graves_source[team]);
        grave_yaws[team]=native_heading(space,graves_source[team],grave_facings[team]*half_turn/180.);
        for(std::size_t post=0;post<guard_posts[team].size();++post)
            guard_posts[team][post]=terrain.surface(space.offset(muster,(post%2?-1.:1.)*(8.+3.*(post/2)),0.,
                29.+6.*(post/2),yaw));
    }
    for(std::size_t i=0;i<supplies.size();++i) {
        supplies[i]=place(i==0?"kilnwater:sprint_cache":"kilnwater:aid_cache",i==0?"Swiftness cache":"Renewal cache",
                          surface(supply_sites[i]),0.,1.,-1,false);
        props[supplies[i]].ground_effect={i==0?GroundEffectType::Swiftness:GroundEffectType::Renewal,1.6};
    }
    place_landscape();
}
h3::Vec Battlefield::surface(Site site)const{
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);return terrain.surface(terrain.space().from_fermi(site.west,site.north));}
h3::Vec Battlefield::source_surface(double north,double west)const{
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);return surface(survey_site(north,west));}
h3::Vec Battlefield::landmark_point(unsigned id,double x,double y,double z)const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    return structure_point(terrain.space(),structure(id),x,y,z);
}
h3::Vec Battlefield::dock_point(double x,double y,double z)const{
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);return landmark_point(9865495,x,y,z);}
h3::Vec Battlefield::return_point(int team,unsigned slot)const {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    if(team==0) {
        // Forty full-size native bodies fit in two columns along the supported
        // dock spine. A broad terrain-snapped grid would resurrect in the sea.
        const double q=source_scale;
        return dock_point(-.18878+(slot%2?1.:-1.)*.70/q,5.13682+(slot/2)*1.40/q,.35);
    }
    const double lane=(double(slot%8)-3.5)*2.56,row=double(slot/8)*2.97;
    return terrain.surface(terrain.space().offset(graves[team],lane,0.,row-5.94,grave_yaws[team]));
}
std::size_t Battlefield::place(const char *visual,const char *name,h3::Vec point,double yaw,double scale,int faction,bool enabled) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    props.push_back({visual,name,point,yaw,scale,faction,enabled});return props.size()-1;
}
void Battlefield::place_landscape() {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    const auto &space=terrain.space();
    for(const auto &p:scenery) {
        const auto foot=surface(p.site);
        if(p.plant) {
            // Retain individual positions, but keep the narrow native stairs,
            // town deployment, road verges and optional pickups clear.
            bool omit=false;
            for(const auto &s:structures()) {
                if(!s.detailed)continue;
                const auto delta=space.log(structure_origin(space,s),foot);
                const auto axes=space.frame(structure_origin(space,s),structure_heading(space,s));
                if(std::abs(space.dot(delta,axes.east))<s.width*.5+1.2 &&
                   std::abs(space.dot(delta,axes.north))<s.depth*.5+1.2){omit=true;break;}
            }
            for(const auto &start:starts)
                if(space.dist(space.ground(foot),space.ground(start.muster))<10.5)omit=true;
            for(const auto &site:supply_sites)
                if(space.dist(space.ground(foot),space.ground(surface(site)))<3.)omit=true;
            if(omit){++clearance_omissions;clearance_omission_ids.push_back(p.source_id);continue;}
        }
        const auto point=p.fixed?space.from_fermi(p.site.west,p.site.north,p.height):
            space.lift(space.ground(foot),space.height(foot)+std::clamp(p.height,-2.,5.));
        place(p.visual,("Survey prop "+std::to_string(p.source_id)).c_str(),point,
              native_heading(space,p.site,p.source_yaw),p.scale);
        if(p.plant && p.crown_height>4.)foliage.push_back({point,p.crown_height,p.crown_radius});
        ++scenery_count;
    }
    for(const auto &p:furniture) {
        const auto &s=structure(p.parent);
        const auto point=landmark_point(p.parent,p.x,p.y,p.z);
        const auto origin=structure_origin(space,s);
        const double yaw=space.transport_yaw(origin,point,structure_heading(space,s)+p.yaw);
        place(p.visual,("Selected furnishing "+std::to_string(p.parent)+"-"+std::to_string(p.index)).c_str(),point,yaw,p.scale);
        ++furnishing_count;
    }
}
} // namespace curved::kilnwater
