#include "modes/tideglass/battlefield.hpp"
#include "world/structure.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace curved::tideglass {
namespace {
double contact_height(const VisualRecipe &recipe) {
    double low=std::numeric_limits<double>::infinity();
    for(const auto &part:recipe.parts) {
        double y=part.center[1];
        switch(part.primitive) {
        case Primitive::Box: y-=part.size[1]*.5;break;
        case Primitive::Ellipsoid: y-=part.size[1];break;
        case Primitive::Beam: y=std::min(y,double(part.end[1]))-part.size[0];break;
        case Primitive::Triangle: y=std::min({y,double(part.end[1]),double(part.tip[1])});break;
        default:break;
        }
        low=std::min(low,y);
    }
    return std::isfinite(low)?low:0.;
}
}

Battlefield::Battlefield(const Catalog &catalog):Battlefield(catalog.landscape_content) {
    settle_dressing(catalog);
}

void Battlefield::settle_dressing(const Catalog &catalog) {
    const auto &space=terrain.space();
    std::vector<bool> dressing(props.size());
    for(const auto &entry:dressing_supports)dressing[entry.prop]=true;
    struct Carrier { std::size_t prop;WorldObject object; };
    std::vector<Carrier> carriers;
    carriers.reserve(props.size());
    for(std::size_t index=0;index<props.size();++index) {
        const auto &prop=props[index];
        if(dressing[index]||!prop.enabled)continue;
        auto surfaces=recipe_walk_surfaces(catalog.visuals.at(prop.visual),prop.scale);
        if(surfaces.empty())continue;
        WorldObject object{};
        object.name=prop.name;object.position=prop.position;object.yaw=prop.yaw;object.scale=prop.scale;
        object.walk_surfaces=std::move(surfaces);
        carriers.push_back({index,std::move(object)});
    }
    std::vector<h3::Vec> authored;
    authored.reserve(dressing_supports.size());
    for(const auto &entry:dressing_supports)authored.push_back(props[entry.prop].position);
    // Structural floors/decks precede loose dressing. A second pass can then
    // use already seated crates as real supports for stacked crates/barrels.
    for(unsigned pass=0;pass<2;++pass) {
        for(auto &entry:dressing_supports) {
            auto &prop=props[entry.prop];
            const auto original=prop.position;
            const auto &recipe=catalog.visuals.at(prop.visual);
            const double foot=contact_height(recipe)*prop.scale;
            const auto base=space.offset(authored[&entry-dressing_supports.data()],0,foot,0);
            auto support=terrain.surface(base);
            double error=std::abs(space.height(support)-space.height(base));
            std::string carrier="terrain";
            for(const auto &candidate_carrier:carriers) {
                if(candidate_carrier.prop==entry.prop)continue;
                const auto &object=candidate_carrier.object;
                if(space.dist(object.position,base)>75.)continue;
                // The ray intersection comes from the same physical walk
                // surfaces that carry actors, rather than copied roof bounds.
                for(const auto candidate:structure_supports(object,space,base)) {
                    const double gap=std::abs(space.height(candidate)-space.height(base));
                    if(gap>error+.015||space.height(candidate)<space.height(support)-.08)continue;
                    support=candidate;error=gap;carrier=object.name;
                }
            }
            prop.position=space.offset(support,0,-foot+.012,0);
            if(pass==0)entry.adjustment=space.height(prop.position)-space.height(original);
            else entry.adjustment+=space.height(prop.position)-space.height(original);
            entry.carrier=std::move(carrier);
        }
        if(pass!=0)break;
        for(const auto &entry:dressing_supports) {
            const auto &prop=props[entry.prop];
            auto surfaces=recipe_walk_surfaces(catalog.visuals.at(prop.visual),prop.scale);
            if(surfaces.empty())continue;
            WorldObject object{};
            object.name=prop.name;object.position=prop.position;object.yaw=prop.yaw;object.scale=prop.scale;
            object.walk_surfaces=std::move(surfaces);carriers.push_back({entry.prop,std::move(object)});
        }
    }
    for(auto &entry:dressing_supports) {
        auto &prop=props[entry.prop];
        double radius=0.;
        for(const auto &collider:recipe_colliders(catalog.visuals.at(prop.visual),prop.scale))
            radius=std::max(radius,std::hypot(std::abs(collider.center[0])+collider.half[0],
                                            std::abs(collider.center[2])+collider.half[2]));
        for(const auto &bridge:crossings) {
            const auto root=fixed(bridge.center,bridge.grade);
            const auto frame=space.frame(root,bridge.yaw);
            const auto local=space.log(root,prop.position);
            if(std::abs(space.dot(local,frame.east))<3.6+radius&&
               std::abs(space.dot(local,frame.north))<bridge.half_span+1.2&&
               std::abs(space.dot(local,frame.up))<3.) {
                // Original cargo remains inventoried, but primitive collision
                // cannot obstruct the three validated native bridge lanes.
                prop.enabled=false;entry.carrier="omitted: native bridge aisle clearance";
            }
        }
        placement_decisions.push_back({entry.reference,prop.enabled?
            "dressing seated on physical support: "+entry.carrier:entry.carrier});
    }
}
} // namespace curved::tideglass
