#include "modes/kilnwater/battlefield.hpp"
#include "modes/kilnwater/landcover.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace curved::kilnwater {
namespace {
#include "structure_placements.inc"
#include "survey_terrain.inc"
constexpr int grid = 533;
constexpr double low = -532., step = 2.;

struct GridPoint { int x, y; double u, v; };
GridPoint grid_point(double west, double north) {
    const auto x = std::clamp((west - low) / step, 0., double(grid - 1) - 1.e-7);
    const auto y = std::clamp((north - low) / step, 0., double(grid - 1) - 1.e-7);
    return {int(x), int(y), x - int(x), y - int(y)};
}
double sample(const auto &values, double west, double north) {
    const auto p = grid_point(west, north);
    const auto i = p.y * grid + p.x;
    return .01 * std::lerp(std::lerp(double(values[i]), double(values[i + 1]), p.u),
                           std::lerp(double(values[i + grid]), double(values[i + grid + 1]), p.u), p.v);
}
int water_index(double west, double north) {
    const auto p = grid_point(west, north);
    return (p.y + (p.v >= .5)) * grid + p.x + (p.u >= .5);
}
double water_region(double west, double north) { return survey_regions[water_index(west, north)]; }
double water_elevation(double west, double north) {
    const auto index = water_index(west, north);
    if (survey_regions[index] == 1)
        return 0.;
    const auto p = grid_point(west, north);
    const auto i = p.y * grid + p.x;
    if (survey_regions[i] == 2 && survey_regions[i + 1] == 2 && survey_regions[i + grid] == 2 &&
        survey_regions[i + grid + 1] == 2)
        return sample(survey_water_cm, west, north);
    return survey_water_cm[index] * .01;
}
double smooth(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0., 1.);
    return t * t * (3. - 2. * t);
}

struct SourcePoint { double north, west; };
// Traced from the original 1536px minimap. These are visual road estimates,
// separate from measured placement anchors and the original terrain heights.
static const LandscapeTable<SourcePoint,12> source_battle_route{"kilnwater/controls-landform-cpp/source_battle_route"};
static const LandscapeTable<SourcePoint,13> east_west_road{"kilnwater/controls-landform-cpp/east_west_road"};
static const LandscapeTable<SourcePoint,7> mill_lane{"kilnwater/controls-landform-cpp/mill_lane"};
static const LandscapeTable<SourcePoint,6> coastal_lane{"kilnwater/controls-landform-cpp/coastal_lane"};
static const LandscapeTable<SourcePoint,9> farm_lane{"kilnwater/controls-landform-cpp/farm_lane"};

const auto &roads() {
    const auto &result = landscape_cached("kilnwater/landform.cpp/result/2907", [] {
        std::vector<std::vector<Site>> paths;
        const auto add = [&](auto points) {
            std::vector<Site> path;
            for (const auto &p : points) path.push_back(survey_site(p.north,p.west));
            paths.push_back(std::move(path));
        };
        add(std::span(source_battle_route));add(std::span(east_west_road));add(std::span(mill_lane));
        add(std::span(coastal_lane));add(std::span(farm_lane));
        return paths;
    });
    return result;
}

double dirt_road_distance(double west,double north) {
    double distance=1.e9;
    // The source's dirt roads often use the base dirt/grass blend rather than
    // a material named road. Preserve the independently traced map centerlines
    // alongside the measured explicit road-material outlines.
    for(const auto &road:roads())for(std::size_t i=1;i<road.size();++i) {
        const auto a=road[i-1],b=road[i];
        if(west<std::min(a.west,b.west)-4 || west>std::max(a.west,b.west)+4 ||
           north<std::min(a.north,b.north)-4 || north>std::max(a.north,b.north)+4)continue;
        const double scale=std::cosh(west/curvature),dx=b.west-a.west,dy=(b.north-a.north)*scale;
        const double x=west-a.west,y=(north-a.north)*scale;
        const double t=std::clamp((x*dx+y*dy)/(dx*dx+dy*dy),0.,1.);
        distance=std::min(distance,std::hypot(x-dx*t,y-dy*t));
    }
    return distance;
}
struct Footing { const StructureSite *site; h3::Vec origin; h3::Frame axes; Site center; double radius, ground; };
const auto &footings() {
    const auto &result = landscape_cached("kilnwater/landform.cpp/result/4478", [] {
        const h3::Space space(curvature);
        std::vector<Footing> values;
        for (const auto &s : surveyed_structures) {
            const std::string_view key(s.visual);
            if (key.ends_with(":dock") || key.ends_with(":footbridge") || key.ends_with(":open_grave")) continue;
            const auto origin=structure_origin(space,s);
            const auto uv=space.fermi(origin);
            double ground=-.12;
            if(key.ends_with("house"))ground=0.;
            if(key.ends_with("two_storey"))ground=-2.2;
            if(key.ends_with("inn"))ground=-1.1;
            if(key.ends_with("hall"))ground=-.5;
            if(key.ends_with(":guard_tower"))ground=-3.;
            if(key.ends_with(":chapel"))ground=-1.;
            values.push_back({&s,origin,space.frame(origin,structure_heading(space,s)),{uv[0],uv[1]},
                std::hypot(s.width,s.depth)*.5+7.,ground*s.unit*s.scale});
        }
        return values;
    });
    return result;
}
double height_at(double west, double north) {
    double height=surveyed_height(west,north);
    static const h3::Space space(curvature);
    std::optional<h3::Vec> base;
    for(const auto &f:footings()) {
        if(std::abs(west-f.center.west)>f.radius || std::abs(north-f.center.north)>f.radius)continue;
        if(!base)base=space.from_fermi(west,north);
        const auto delta=space.log(f.origin,space.lift(*base,space.height(f.origin)));
        const double x=space.dot(delta,f.axes.east),z=space.dot(delta,f.axes.north);
        const std::string_view key(f.site->visual);
        const double across_apron=key.ends_with("house")?2.4:key.ends_with("barn")?1.2:0.;
        const double along_apron=key.ends_with("inn") || key.ends_with("hall") || key.ends_with(":guard_tower")?2.4:
                                  key.ends_with(":chapel")?1.5:0.;
        const double outside=std::hypot(std::max(0.,std::abs(x)-f.site->width*.46-across_apron),
                                         std::max(0.,std::abs(z)-f.site->depth*.46-along_apron));
        if(outside>5.5)continue;
        if(key.ends_with(":cave") || key.ends_with(":mine")) {
            // These authored family chambers are covered, except at the mouth.
            if(std::abs(x)<4.5 && std::abs(z)<f.site->depth*.23)
                height=std::max(height,space.height(f.origin)+f.site->unit*f.site->scale*10.5);
            continue;
        }
        double plane=space.height(f.origin)+f.ground;
        for(int i=0;i<3;++i)
            plane+=f.ground-space.dot(space.log(f.origin,space.lift(*base,plane)),f.axes.up);
        height=std::lerp(plane-.035,height,smooth(.15,5.5,outside));
    }
    const auto &bridge=structure(9856985);
    if(std::abs(west-bridge.site.west)<23. && std::abs(north-bridge.site.north)<23.) {
        if(!base)base=space.from_fermi(west,north);
        const auto origin=structure_origin(space,bridge);
        const auto axes=space.frame(origin,structure_heading(space,bridge));
        const auto local=space.log(origin,space.lift(*base,space.height(origin)));
        const double x=space.dot(local,axes.east),z=space.dot(local,axes.north);
        const double q=bridge.unit*bridge.scale;
        const double along=std::abs(z);
        const double blend=(1-smooth(1.6,4.0,std::abs(x)))*smooth(5.8,6.7,along)*(1-smooth(11.,16.,along));
        if(blend>0 && surveyed_height(west,north)>water_elevation(west,north)+.15) {
            const double level=q*std::lerp(.65,.1,smooth(11.8*q,17.*q,along));
            double plane=space.height(origin)+level;
            for(int i=0;i<3;++i)plane+=level-space.dot(space.log(origin,space.lift(*base,plane)),axes.up);
            height=std::lerp(height,plane-.035,blend);
        }
    }
    return height;
}

std::array<double,2> cover(double west,double north,double road) {
    const auto measured=landcover_weights(west,north);
    const double soil=measured[1]*(.70+.17*std::sin(west*1.8));
    const auto south=survey_site(1834,1077),mill=survey_site(2640,710);
    const double yard=std::max(1-smooth(20.,37.,std::hypot(west-south.west,north-south.north)),
                                1-smooth(20.,38.,std::hypot(west-mill.west,north-mill.north)));
    const double coast=measured[4]*.55;
    return {yard*.55+road*.08,std::max({soil,coast,.14})};
}

std::array<float,3> regional_color(double west,double north,double height,bool wet,bool road,std::array<float,3> color) {
    if(wet)return color;
    const auto weights=landcover_weights(west,north);
    const float grain=.018f*float(std::sin(west*.31+north*.23));
    if(color[2]>color[0]+.08f && height>2.)color={.38f+grain,.40f+grain,.32f+grain};
    // Authored procedural palettes observe simplified measured vector regions.
    // No original terrain pixels or original alpha arrays are loaded at runtime.
    static const LandscapeTable<std::array<float,3>,5> palette{"kilnwater/controls-landform-cpp/palette"};
    for(const unsigned region:std::array{3u,4u,1u,2u,0u})
        for(unsigned i=0;i<3;++i)
            color[i]=std::lerp(color[i],palette[region][i]+grain,float(weights[region]*(region==2 && road?.55:1.)));
    return color;
}

std::vector<ExcavationPlacement> excavations() {
    const h3::Space space(curvature);
    std::vector<ExcavationPlacement> result;
    for(const auto &s:surveyed_structures) {
        const auto uv=space.fermi(structure_origin(space,s));
        const double q=s.unit*s.scale;
        const auto rect=[&](double x0,double x1,double y0,double y1) {
            return std::array{-(y1-s.source_center_y)*q,-(y0-s.source_center_y)*q,
                              -(x1-s.source_center_x)*q,-(x0-s.source_center_x)*q};
        };
        const std::string_view key(s.visual);
        if(key.ends_with("inn")) {
            if(q<.25)continue;
            result.push_back({uv,structure_heading(space,s),{rect(-36.8,-17.0,-8.8,12.8),rect(-33.4,-20.2,-8.8,-5.4),
                -6.9*q,.46*q}});
        } else if(key.ends_with(":open_grave")) {
            result.push_back({uv,structure_heading(space,s),{rect(-3.2,3.2,-1.8,1.8),rect(-3.2,3.2,-1.8,1.8),-3.*q}});
        } else if(key.ends_with(":mine") || key.ends_with(":cave")) {
            if(q<.25)continue;
            const double length=std::min(s.depth/q*.60,84.),width=std::min(s.width/q*.20,14.);
            result.push_back({uv,structure_heading(space,s),{{-width*.5*q,width*.5*q,-length*.5*q,length*.5*q},
                {-width*.5*q,width*.5*q,-length*.5*q,length*.5*q},std::min(-.6,-1.1*q),std::max(2.,8.4*q),false}});
            const auto mouth=space.offset(structure_origin(space,s),0.,0.,-(length*.5+6.)*q,structure_heading(space,s));
            const auto mouth_uv=space.fermi(mouth);
            const double yaw=space.transport_yaw(structure_origin(space,s),mouth,structure_heading(space,s));
            result.push_back({mouth_uv,yaw,{{-width*.5*q,width*.5*q,-6.3*q,6.3*q},
                {-width*.5*q,width*.5*q,-6.3*q,6.3*q},std::min(-.6,-1.1*q),std::max(2.,8.4*q)}});
        }
    }
    return result;
}
std::vector<double> axis() {
    std::vector<double> result;
    // Keep the bounded navigation/render lattice independent from the finer
    // continuous height/water survey. Do not multiply the shared graph budget.
    for(int i=0;i<267;++i)result.push_back(low+4.*i);
    return result;
}
} // namespace

double fit_source(double delta) {
    const double value=delta*source_scale;
    return std::abs(value)<=350.?value:std::copysign(350.+180.*std::tanh((std::abs(value)-350.)/180.),value);
}
Site survey_site(double north,double west) {return {fit_source(west-1000.),fit_source(north-2250.)};}
std::span<const StructureSite> structures(){return surveyed_structures;}
const StructureSite &structure(unsigned id) {
    for(const auto &s:surveyed_structures)if(s.source_id==id)return s;
    throw std::out_of_range("Unknown Kilnwater source structure");
}
double native_heading(const h3::Space &space,Site site,double yaw) {
    const auto p=space.from_fermi(site.west,site.north);
    const auto axes=space.frame(p);
    const auto d=space.log(p,space.from_fermi(site.west+.01*std::sin(yaw),site.north+.01*std::cos(yaw)));
    return std::atan2(space.dot(d,axes.east),space.dot(d,axes.north));
}
h3::Vec structure_origin(const h3::Space &space,const StructureSite &s) {
    const double q=s.unit*s.scale;
    return space.offset(space.from_fermi(s.site.west,s.site.north,s.height),-s.source_center_y*q,0.,-s.source_center_x*q,
                        native_heading(space,s.site,s.source_yaw));
}
double structure_heading(const h3::Space &space,const StructureSite &s) {
    const auto raw=space.from_fermi(s.site.west,s.site.north,s.height);
    return space.transport_yaw(raw,structure_origin(space,s),native_heading(space,s.site,s.source_yaw));
}
h3::Vec structure_point(const h3::Space &space,const StructureSite &s,double x,double y,double z) {
    const double q=s.unit*s.scale;
    return space.offset(structure_origin(space,s),-(y-s.source_center_y)*q,z*q,-(x-s.source_center_x)*q,
                        structure_heading(space,s));
}
double surveyed_height(double west,double north){return sample(survey_heights_cm,west,north);}
double trail_at(double west,double north) {
    return std::max(landcover_weights(west,north)[0],1-smooth(1.5,3.6,dirt_road_distance(west,north)));
}
bool inside_reach(double west,double north) {
    const double u=std::abs(west)/519.,v=std::abs(north)/519.;
    return std::pow(u,8)+std::pow(v,8)<=1.; // Authored native closure; source server contour is unknown.
}
std::span<const Site> battle_route(){return roads().front();}
Site perimeter_site(int sector,double fraction) {
    const double a=sector*half_turn/6.;
    return {std::sin(a)*435.*fraction,std::cos(a)*435.*fraction};
}
MapRecipe field_recipe() {
    MapRecipe map;
    map.id=id;map.name=title;map.radius=925.;map.curvature_radius=curvature;
    map.daylight_sky=true;map.generate_scenery=false;map.rivers=1;map.water_level=0.;
    map.grass={.30f,.41f,.16f};map.water={.14f,.35f,.36f};map.road_color={.48f,.43f,.31f};
    map.fog_density=.0008;map.fog_color={.64f,.70f,.61f};map.ambient_light=.96;map.underground_light=.40;
    const auto a=survey_site(1834.07117,1077.63721),b=survey_site(2671.62427,744.13196);
    map.layout=TerrainLayout{
        .homes={{a.west,a.north},{b.west,b.north}},.height=height_at,.trail=trail_at,
        .strip=FermiStrip{[](double){return 0.;},axis(),axis()},
        .shallow_depth=[](double,double){return .35;},.water_region=water_region,.water_elevation=water_elevation,
        .fatigue_region=[](double west,double north){return water_region(west,north)==1 && surveyed_height(west,north)<-18.?1.:0.;},
        .excavations=excavations(),.ground_cover=cover,
        .grass_cover=[](double west,double north,double h){
            const auto cover=landcover_weights(west,north);
            return h>1.?(.45+.18*std::sin(west*.09+north*.12))*(1-trail_at(west,north))*(1-cover[2])*(1-.8*cover[1]):0.;},
        .dry_transition=true,.inside_boundary=inside_reach,
        .surface_detail=[](double west,double north){return std::abs(surveyed_height(west,north)-water_elevation(west,north))<2.5?2.2:0.;},
        .surface_color=regional_color};
    return retain_landscape(std::move(map));
}
} // namespace curved::kilnwater
