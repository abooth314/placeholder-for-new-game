#include "modes/valley/source_bunkers.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace curved::valley {
namespace {
struct Bunker { double east, north, height, entry_east, entry_north; };
// Measured WMO pivots, source X north/Y west; direction inferred from the
// source section's local +X porch and the audited WMO rotation, not live movement.
constexpr std::array bunkers{
    Bunker{-120.47917, 994.07940, 51.01985, -.55194, -.83389},
    Bunker{-167.73112, 891.78839, 39.29643, -.42262, .90631},
    Bunker{110.67904, 541.74737, 43.74503, -.615661, .788011},
    Bunker{204.41536, 178.30596, 27.75694, .390731, .920505}};
h3::Vec center(const h3::Space &space, const Bunker &b) { return space.from_fermi(b.east,b.north,b.height); }
double yaw(const h3::Space &space, const Bunker &b) {
    const auto p = center(space,b);
    const auto q = space.from_fermi(b.east+b.entry_east,b.north+b.entry_north,b.height);
    const auto direction = space.log(p,q);
    const auto axes = space.frame(p);
    return std::atan2(space.dot(direction,axes.east),space.dot(direction,axes.north));
}
double smooth(double t) { t=std::clamp(t,0.,1.); return t*t*(3.-2.*t); }
MapRecipe recipe(std::shared_ptr<const LandscapeContent> content, std::size_t target) {
    if (target >= bunkers.size()) throw std::out_of_range("Source bunker target index");
    auto map = source_survey_recipe(std::move(content));
    if (!map.layout || !map.layout->height) throw std::runtime_error("Source bunkers require terrain data");
    auto &layout=*map.layout;
    const auto original=layout.height;
    const h3::Space space(source_survey_curvature);
    struct Pad { h3::Vec base,up; h3::Frame frame; double east,north,height; };
    std::array<Pad,bunkers.size()> pads;
    for (std::size_t i=0;i<pads.size();++i) {
        const auto &b=bunkers[i]; const auto p=center(space,b);
        pads[i]={p,space.frame(p).up,space.frame(p,yaw(space,b)),b.east,b.north,b.height};
    }
    // Diagnostic deployment homes select the requested local terrain component;
    // these are not source deployment locations or a map-wide connectivity proof.
    const auto target_center = center(space, bunkers[target]);
    const auto home = space.fermi(space.offset(target_center, 0., -1.355, 25., yaw(space, bunkers[target])));
    layout.homes.assign(map.generated_homes, {home[0], home[1]});
    // Adaptation: treat each measured pivot as the procedural floor origin.
    // Flatten to the local candidate floor at -1.355 m beneath the shell and porch, blending over 14 m.
    // The source WMO floor center and exact entrance are not established here.
    layout.height=[original,space,pads](double east,double north) {
        double result=original(east,north);
        for (const auto &pad:pads) {
            if (std::abs(east-pad.east)>85 || std::abs(north-pad.north)>85) continue;
            const auto point=space.from_fermi(east,north,pad.height);
            const auto delta=space.log(pad.base,point);
            const double x=space.dot(delta,pad.frame.east), z=space.dot(delta,pad.frame.north);
            const double dx=std::max(0.,std::abs(x)-28.);
            const double dz=std::max({0.,-25.-z,z-35.});
            const double distance=std::hypot(dx,dz);
            if (distance>=14.) continue;
            const auto base=space.from_fermi(east,north);
            const double ratio=-space.dot(base,pad.up)/pad.up.y;
            const double floor=std::atanh(std::clamp(ratio,-.99,.99))*space.radius()-1.355-.06;
            result=std::lerp(floor,result,smooth(distance/14.));
        }
        return result;
    };
    map.id="valley:source-bunkers-fixture";
    map.name="Dun Baldar source bunker fixtures";
    return map;
}
}
SourceBunkers::SourceBunkers(std::shared_ptr<const LandscapeContent> content,std::size_t target,unsigned seed)
    : terrain(recipe(std::move(content),target),seed,source_survey_curvature) {
    const auto &space=terrain.space();
    constexpr std::array names{"Source north bunker", "Source south bunker", "Source Icewing bunker", "Source Stonehearth bunker"};
    for (std::size_t i=0;i<bunkers.size();++i) {
        centers[i]=center(space,bunkers[i]); yaws[i]=yaw(space,bunkers[i]);
        props.push_back({"valley:iron_bunker_faceted",names[i],centers[i],yaws[i],1.,0});
    }
}
h3::Vec SourceBunkers::local(std::size_t i,double x,double y,double z) const {
    if(i>=bunkers.size()) throw std::out_of_range("Source bunker index");
    return terrain.space().offset(centers[i],x,y,z,yaws[i]);
}
h3::Vec SourceBunkers::approach(std::size_t i) const { return terrain.surface(local(i,0,-1.355,25)); }
}

