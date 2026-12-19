#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/survey.hpp"
#include "modes/saltwake/background-survey.hpp"
#include "modes/saltwake/docks-relief.hpp"
#include "modes/saltwake/liquids.hpp"
#include "modes/saltwake/scenery-survey.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace curved::saltwake {
namespace {
double smooth(double lo, double hi, double x) {
    const double t=std::clamp((x-lo)/(hi-lo),0.,1.); return t*t*(3.-2.*t);
}
double surveyed(double x, double n) {
    const double e=x/.22+800., north=n/.22+800.;
    const double bc=std::clamp((e+1200.)/40.,0.,double(background::width-1));
    const double br=std::clamp((north+1800.)/40.,0.,double(background::depth-1));
    const auto bi=std::min(unsigned(bc),background::width-2),bj=std::min(unsigned(br),background::depth-2);
    const auto ba=[&](unsigned a,unsigned b){return double(background::heights[b*background::width+a])*.22;};
    const double distant=std::lerp(std::lerp(ba(bi,bj),ba(bi+1,bj),bc-bi),std::lerp(ba(bi,bj+1),ba(bi+1,bj+1),bc-bi),br-bj);
    const double margin=std::min({e+200.,2600.-e,north+200.,2000.-north});
    if(margin<=0)return distant;
    const double col=std::clamp((e+200.)/20.,0.,double(survey::width-1));
    const double row=std::clamp((north+200.)/20.,0.,double(survey::depth-1));
    const auto i=std::min(unsigned(col),survey::width-2), j=std::min(unsigned(row),survey::depth-2);
    auto at=[&](unsigned a,unsigned b){return double(survey::heights[b*survey::width+a])*.22;};
    const double fine=std::lerp(std::lerp(at(i,j),at(i+1,j),col-i),std::lerp(at(i,j+1),at(i+1,j+1),col-i),row-j);
    return std::lerp(distant,fine,smooth(0.,40.,margin));
}
// Road stations are authored from the retained north-up minimap and surveyed sites.
static const LandscapeTable<Site,35> road{"saltwake/controls-landform-cpp/road"};
static const LandscapeTable<unsigned,7> roads{"saltwake/controls-landform-cpp/roads"};
double road_distance(double x,double n) {
    double best=1e9;
    for(unsigned k=0;k+1<roads.size();++k)
        for(unsigned i=roads[k];i+1<roads[k+1];++i) {
            const auto a=road[i],b=road[i+1]; const double dx=b[0]-a[0],dz=b[1]-a[1];
            const double t=std::clamp(((x-a[0])*dx+(n-a[1])*dz)/(dx*dx+dz*dz),0.,1.);
            best=std::min(best,std::hypot(x-a[0]-dx*t,n-a[1]-dz*t));
        }
    return best;
}
double docks_region_weight(double x,double n) {
    const double east_end=docks_relief::east_min+(docks_relief::width-1)*docks_relief::step;
    const double north_end=docks_relief::north_min+(docks_relief::depth-1)*docks_relief::step;
    const double edge=std::min({x-docks_relief::east_min,east_end-x,n-docks_relief::north_min,north_end-n});
    return smooth(0.,7.,edge);
}
double docks_relief_weight(double x,double n) {
    double weight=docks_region_weight(x,n);
    if(weight<=0.)return 0.;
    // Preserve the existing road, capture area and shore-side vehicle row.
    // They remain the native traversal/boarding adaptations, not source data.
    const auto flag=node_plan[Docks].flag;
    const double flag_distance=std::hypot(x-flag[0],n-flag[1]);
    const double vehicle_outside=std::max(std::abs(x-(flag[0]+10.))-11.2,
                                          std::abs(n-(flag[1]-7.5))-3.2);
    weight*=smooth(7.,12.,flag_distance)*smooth(0.,4.,vehicle_outside);
    if(weight<=0.)return 0.;
    return weight*smooth(1.8,4.2,road_distance(x,n));
}
struct DocksHeight {double height,east_slope,north_slope;};
DocksHeight docks_height(double x,double n) {
    const double col=(x-docks_relief::east_min)/docks_relief::step;
    const double row=(n-docks_relief::north_min)/docks_relief::step;
    const auto i=std::min(unsigned(std::max(0.,col)),docks_relief::width-2);
    const auto j=std::min(unsigned(std::max(0.,row)),docks_relief::depth-2);
    const double u=std::clamp(col-i,0.,1.),v=std::clamp(row-j,0.,1.);
    const auto at=[&](unsigned a,unsigned b){return double(docks_relief::heights[b*docks_relief::width+a]);};
    const double a=at(i,j),b=at(i+1,j),c=at(i,j+1),d=at(i+1,j+1);
    return {std::lerp(std::lerp(a,b,u),std::lerp(c,d,u),v),
            std::lerp(b-a,d-c,v)/docks_relief::step,std::lerp(c-a,d-b,u)/docks_relief::step};
}
double height(double x,double n) {
    double h=surveyed(x,n);
    if(const double weight=docks_relief_weight(x,n);weight>0.)
        h=std::lerp(h,docks_height(x,n).height,weight);
    static const LandscapeTable<double,5> source_flag_height{"saltwake/controls-landform-cpp/source_flag_height"};
    for(unsigned i=0;i<field_nodes;++i) {
        if(i==Quarry||i==Refinery)continue; // These banners stand on structures above the terrain.
        const auto p=node_plan[i].flag;const double d=std::hypot(x-p[0],n-p[1]);
        h=std::lerp(source_flag_height[i]*.22,h,smooth(3.2,7.5,d));
    }
    // Foundations follow native tangent planes; the outer blend preserves survey relief.
    const h3::Space space(authored_curvature);
    for(unsigned team=0;team<teams;++team) {
        const auto k=keep_sites[team];
        const double dx=x-k[0],dz=n-k[1];
        const double outside=std::max(std::abs(dx)-(team?19.5:15.5),std::abs(dz)-(team?23.2:20.5));
        if(outside<12.) {
            const auto origin=space.from_fermi(k[0],k[1],surveyed(k[0],k[1]));
            const auto base=space.from_fermi(x,n); const auto frame=space.frame(origin);
            // Exact normal-ray/geodesic-plane intersection for the courtyard plane.
            const double a=space.dot(base,frame.up), b=space.dot(h3::Vec{0,0,1,0},frame.up);
            const double plane=authored_curvature*std::atanh(std::clamp(-a/b,-.99,.99));
            h=std::lerp(plane,h,smooth(0.,12.,outside));
        }
    }
    return h;
}
double trail(double x,double n) { return 1.-smooth(1.6,4.2,road_distance(x,n)); }
// The source Quarry has a dark waterfront and broad blue mineral banks rather
// than meadow. This is a deliberately soft visual region around the surveyed
// basin, not a claim to have extracted the original texture/alpha boundaries.
double quarry_color_weight(double east,double north) {
    const double basin=std::hypot((east-79.)/29.,(north+120.)/31.);
    return 1.-smooth(.82,1.20,basin);
}
std::array<float,3> quarry_color(double east,double north,double h,bool wet,bool road,std::array<float,3> color) {
    if(wet)return color;
    const double amount=quarry_color_weight(east,north);
    if(amount<=0.)return color;
    // Keep the flat waterfront/path charcoal while higher exposed faces read
    // as cobalt. Small analytical color variation is project-authored.
    const float rock=float(smooth(2.8,8.5,h))*(road?.45f:1.f);
    const float grain=.015f*float(std::sin(east*.39+north*.27)*std::sin(north*.31));
    const float vein=float(std::pow(std::max(0.,std::sin(east*.31+north*.12+.65*std::sin(north*.15))),12.));
    const std::array<float,3> low{.15f+grain,.155f+grain,.16f+grain};
    const std::array<float,3> blue{.040f+grain*.3f+.055f*vein,
                                   .21f+grain+.16f*vein,.58f+grain+.26f*vein};
    for(unsigned i=0;i<3;++i)color[i]=std::lerp(color[i],std::lerp(low[i],blue[i],rock),float(amount));
    return color;
}
// Expose stone on the island's steeper ground rather than painting every
// slope with the same meadow. This observes the survey and has no effect on
// the terrain evaluator, water or native movement.
double cliff_color_weight(double east,double north) {
    // This interior bound stays inside the fine survey's full-weight region,
    // so the exact bilinear derivative needs only its four control stations.
    if(std::abs(east)>190.||std::abs(north)>170.)return 0.;
    const double col=(east/.22+1000.)/20.,row=(north/.22+1000.)/20.;
    const auto i=std::min(unsigned(col),survey::width-2),j=std::min(unsigned(row),survey::depth-2);
    const double u=col-i,v=row-j;
    const auto at=[&](unsigned x,unsigned y){return double(survey::heights[y*survey::width+x]);};
    const double a=at(i,j),b=at(i+1,j),c=at(i,j+1),d=at(i+1,j+1);
    // Source heights and horizontal coordinates use the same uniform scale.
    const double de=std::lerp(b-a,d-c,v)/20.,dn=std::lerp(c-a,d-b,u)/20.;
    double slope=std::hypot(de,dn);
    double h=std::lerp(std::lerp(a,b,u),std::lerp(c,d,u),v)*.22;
    if(const double weight=docks_relief_weight(east,north);weight>0.) {
        const auto fine=docks_height(east,north);
        slope=std::lerp(slope,std::hypot(fine.east_slope,fine.north_slope),weight);
        h=std::lerp(h,fine.height,weight);
    }
    const double above_water=smooth(.5,3.5,h);
    return smooth(.55,1.25,slope)*above_water*(1.-quarry_color_weight(east,north));
}
double regional_color_weight(double east,double north) {
    return std::max(quarry_color_weight(east,north),cliff_color_weight(east,north));
}
std::array<float,3> island_color(double east,double north,double h,bool wet,bool road,std::array<float,3> color) {
    if(wet)return color;
    const float cliff=float(cliff_color_weight(east,north))*(road?.15f:1.f);
    const float variation=.015f*float(std::sin(east*.21+north*.17));
    const std::array<float,3> stone{.34f+variation,.38f+variation,.39f+variation};
    for(unsigned i=0;i<3;++i)color[i]=std::lerp(color[i],stone[i],cliff);
    return quarry_color(east,north,h,wet,road,color);
}
bool keep_courtyard(double x,double n) {
    for(unsigned t=0;t<teams;++t)
        if(std::abs(x-keep_sites[t][0])<(t?19.:15.)&&std::abs(n-keep_sites[t][1])<(t?23.:20.))return true;
    return false;
}
bool inside(double x,double n) { return x>=-219.9&&x<=395.9&&n>=-219.9&&n<=263.9; }
std::vector<double> knots(double lo,double hi,double step) {
    std::vector<double> v; for(double x=lo;x<=hi+.01;x+=step)v.push_back(x); return v;
}
std::vector<double> extended_knots(double lo,double core_lo,double core_hi,double hi) {
    auto result=knots(lo,core_lo,8.);
    if(result.back()!=core_lo)result.push_back(core_lo);
    for(double p=core_lo+4.;p<=core_hi+.01;p+=4.)result.push_back(p);
    for(double p=core_hi+8.;p<=hi+.01;p+=8.)result.push_back(p);
    if(result.back()!=hi)result.push_back(hi);
    return result;
}
const survey::Liquid *liquid_at(double east,double north) {
    const int col=int(std::floor((1600./3.*32.+east/.22+800.)/(25./6.)));
    const int row=int(std::floor((1600./3.*32.-north/.22-800.)/(25./6.)));
    if(col<0||row<0||col>=65536||row>=65536)return nullptr;
    const unsigned key=unsigned(col)*65536+unsigned(row);
    const auto found=std::lower_bound(survey::liquids.begin(),survey::liquids.end(),key,
        [](const auto &record,unsigned value){return record.key<value;});
    return found!=survey::liquids.end()&&found->key==key?&*found:nullptr;
}
std::vector<ExcavationPlacement> prison_cuts() {
    std::vector<ExcavationPlacement> cuts;
    for(const auto &p:survey::scenery) {
        const std::string_view family(p.family);
        if(family!="prison_pit"&&family!="prison_drain")continue;
        const auto point=source_site(p.north,p.west);
        const std::array site{point[0],point[1],p.up*.22};
        const double yaw=std::numbers::pi-p.yaw*std::numbers::pi/180.;
        if(family=="prison_pit")cuts.push_back({site,yaw,{{-1.3,1.3,-1.3,1.3},{-1.05,1.05,-1.05,1.05},-2.4}});
        else {
            cuts.push_back({site,yaw,{{-1.3,1.3,-1.35,1.5},{-1.05,1.05,-1.10,1.30},-3.6}});
            cuts.push_back({site,yaw,{{-.98,.98,1.2,17.1},{-.90,.90,1.2,17.1},-3.6,-1.18,false}});
        }
    }
    return cuts;
}
std::vector<LiquidTriangle> liquid_faces() {
    const h3::Space space(authored_curvature);std::vector<LiquidTriangle> faces;
    const auto quad=[&](double e,double n,double width,double depth,double level) {
        const auto a=space.from_fermi(e,n),b=space.from_fermi(e+width,n),
            c=space.from_fermi(e+width,n+depth),d=space.from_fermi(e,n+depth);
        faces.push_back({{a,c,b},level});faces.push_back({{a,d,c},level});
    };
    // Ocean extends past the observer's normal far plane. Land depth-occludes
    // it; native flooding still uses the same surveyed bed and local level.
    for(double n=-1280;n<1280;n+=32)for(double e=-1280;e<1280;e+=32)quad(e,n,32,32,sea_level);
    constexpr double cell=(25./6.)*.22;
    for(const auto &record:survey::liquids)if(record.bed<record.level&&record.level>0.) {
        const auto col=record.key/65536,row=record.key%65536;
        const auto center=source_site(1600./3.*32.-(row+.5)*(25./6.),1600./3.*32.-(col+.5)*(25./6.));
        quad(center[0]-cell*.5,center[1]-cell*.5,cell,cell,record.level*.22);
    }
    return faces;
}
} // namespace
MapRecipe terrain_recipe() {
    MapRecipe map;
    map.id=session;map.name=title;map.description="Island siege battleground. Capture works, command vehicles and breach the enemy keep. 40 versus 40.";
    map.radius=1240.;map.curvature_radius=curvature;map.rivers=1;map.water_level=sea_level;
    map.grass={.25f,.33f,.28f};map.road_color={.43f,.41f,.34f};map.water={.08f,.26f,.33f};
    map.fog_color={.34f,.52f,.57f};map.fog_density=.0017;map.ambient_light=1.0;
    map.daylight_sky=true;map.generated_homes=teams;map.generate_scenery=false;
    struct BuildingPad {
        Site site; h3::Vec origin; h3::Frame frame;
        double grass_half_width,grass_half_depth,pad_half_width,pad_half_depth;
    };
    std::vector<BuildingPad> building_pads;
    const h3::Space grass_space(authored_curvature);
    for(const auto &p:survey::scenery) {
        const std::string_view family(p.family);
        if(family!="prison_longhouse"&&family!="prison_headquarters")continue;
        const auto site=source_site(p.north,p.west);
        const auto origin=grass_space.from_fermi(site[0],site[1],p.up*.22);
        const double yaw=std::numbers::pi-p.yaw*std::numbers::pi/180.;
        building_pads.push_back({site,origin,grass_space.frame(origin,yaw),
            family=="prison_longhouse"?2.65:4.20,4.70,
            family=="prison_longhouse"?4.20:5.0,5.0});
    }
    map.layout=TerrainLayout{.homes={keep_sites.begin(),keep_sites.end()},
        .height=[building_pads](double x,double n){
            double result=height(x,n);
            const h3::Space space(authored_curvature);
            for(const auto &pad:building_pads) {
                // The broad chart check is only a cheap rejection. The pad
                // and its blend are measured in the building's tangent frame.
                if(std::abs(x-pad.site[0])>15.||std::abs(n-pad.site[1])>15.)continue;
                const auto base=space.from_fermi(x,n);
                const double a=space.dot(base,pad.frame.up),b=space.dot(h3::Vec{0,0,1,0},pad.frame.up);
                const double plane=authored_curvature*std::atanh(std::clamp(-a/b,-.99,.99));
                const auto d=space.log(pad.origin,space.from_fermi(x,n,plane));
                const double outside=std::max(std::abs(space.dot(d,pad.frame.east))-pad.pad_half_width,
                                              std::abs(space.dot(d,pad.frame.north))-pad.pad_half_depth);
                if(outside<5.)result=std::lerp(plane,result,smooth(0.,5.,outside));
            }
            return result;
        },.trail=trail,
        .strip=FermiStrip{[](double){return 0.;},extended_knots(-572,-220,264,484),extended_knots(-440,-220,396,924)},
        .shallow_depth=[](double,double){return .4;},
        .water_region=[](double e,double n){return liquid_at(e,n)?2.:1.;},
        .water_elevation=[](double e,double n){const auto *record=liquid_at(e,n);return record?record->level*.22:sea_level;},
        .fatigue_region=[](double e,double n){return offshore(e,n)?1.:0.;},
        .excavations=prison_cuts(),
        .ground_cover=[](double x,double n,double road){
            const double quarry=quarry_color_weight(x,n);
            const double paving=keep_courtyard(x,n)?1.:road*.8*(1.-quarry);
            return std::array{paving,std::clamp((surveyed(x,n)-20.)/35.,0.,.85)*(1.-quarry)};},
        .grass_cover=[building_pads=std::move(building_pads)](double x,double n,double h){
            // The paved courtyard and its decorative grass use the same footprint.
            if(h<=1.||keep_courtyard(x,n))return 0.;
            const h3::Space space(authored_curvature);
            for(const auto &cut:building_pads) {
                if(std::abs(x-cut.site[0])>7.5||std::abs(n-cut.site[1])>7.5)continue;
                const auto d=space.log(cut.origin,space.from_fermi(x,n,h));
                if(std::abs(space.dot(d,cut.frame.east))<cut.grass_half_width&&
                   std::abs(space.dot(d,cut.frame.north))<cut.grass_half_depth)return 0.;
            }
            return (1.-trail(x,n))*.8*(1.-quarry_color_weight(x,n))*(1.-.80*cliff_color_weight(x,n));
        },
        .dry_transition=true,.inside_boundary=inside,.liquid_triangles=liquid_faces(),
        .surface_detail=[](double e,double n){return quarry_color_weight(e,n)>.001||docks_region_weight(e,n)>.001?1.4:0.;},
        .surface_color=island_color,.surface_color_weight=regional_color_weight};
    // Uniform metric similarity. Keeping L and every authored length in the
    // same ratio preserves native points, slopes, joins and landmark ratios.
    // The sampling stations stay bounded instead of multiplying with area.
    map.radius *= world_scale;
    map.curvature_radius = curvature;
    map.fog_density /= world_scale;
    auto &layout = *map.layout;
    for (auto &home : layout.homes) for (auto &v : home) v *= world_scale;
    const auto field = [](auto callback, double output_scale = 1.) -> TerrainLayout::Field {
        return [callback=std::move(callback),output_scale](double e,double n) {
            return callback(e/world_scale,n/world_scale)*output_scale;
        };
    };
    layout.height = field(std::move(layout.height), world_scale);
    layout.trail = field(std::move(layout.trail));
    layout.water_region = field(std::move(layout.water_region));
    layout.water_elevation = field(std::move(layout.water_elevation), world_scale);
    layout.fatigue_region = field(std::move(layout.fatigue_region));
    layout.surface_detail = field(std::move(layout.surface_detail), world_scale);
    layout.surface_color_weight = field(std::move(layout.surface_color_weight));
    layout.inside_boundary = [old=std::move(layout.inside_boundary)](double e,double n) {
        return old(e/world_scale,n/world_scale);
    };
    layout.ground_cover = [old=std::move(layout.ground_cover)](double e,double n,double road) {
        return old(e/world_scale,n/world_scale,road);
    };
    layout.grass_cover = [old=std::move(layout.grass_cover)](double e,double n,double h) {
        return old(e/world_scale,n/world_scale,h/world_scale)/(world_scale*world_scale);
    };
    layout.surface_color = [old=std::move(layout.surface_color)](double e,double n,double h,bool wet,bool road,std::array<float,3> color) {
        return old(e/world_scale,n/world_scale,h/world_scale,wet,road,color);
    };
    layout.strip->center = [old=std::move(layout.strip->center)](double north) {
        return old(north/world_scale)*world_scale;
    };
    for (auto *axis : {&layout.strip->east,&layout.strip->north}) for (auto &v : *axis) v *= world_scale;
    for (auto &cut : layout.excavations) {
        for (auto &v : cut.site) v *= world_scale;
        cut.scale *= world_scale;
    }
    for (auto &face : layout.liquid_triangles) {
        face.level *= world_scale;
        if (face.vertex_levels) for (auto &v : *face.vertex_levels) v *= world_scale;
    }
    return retain_landscape(std::move(map));
}
double heading(const h3::Space &space,h3::Vec a,h3::Vec b) {
    const auto base=space.ground(a);const auto f=space.frame(base);const auto d=space.log(base,space.ground(b));
    return std::atan2(space.dot(d,f.east),space.dot(d,f.north));
}
bool offshore(double e,double n) {
    // Provisional native exposure policy, deliberately distinct from the surveyed coast.
    return surveyed(e,n)<-1.5&&(e< -155||e>190||n< -158||n>160);
}
} // namespace curved::saltwake
