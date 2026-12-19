#include "modes/stormglass/landform.hpp"
#include "modes/stormglass/art.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace curved::stormglass {
namespace {
#include "modes/stormglass/terrain_survey.inc"
#include "modes/stormglass/road_survey.inc"
double ease(double a, double b, double value) {
    const auto t=std::clamp((value-a)/(b-a),0.,1.);
    return t*t*(3.-2.*t);
}
struct Grade { double distance, height; };
Grade grade(std::span<const Site> line, double east, double north, double limit) {
    Grade best{limit,0};
    for (std::size_t i=1;i<line.size();++i) {
        const auto a=line[i-1],b=line[i];
        const double dx=b.east-a.east,dn=b.north-a.north;
        const double t=std::clamp(((east-a.east)*dx+(north-a.north)*dn)/(dx*dx+dn*dn),0.,1.);
        const double d=std::hypot(east-a.east-t*dx,north-a.north-t*dn);
        if(d<best.distance)best={d,std::lerp(a.height,b.height,t)};
    }
    return best;
}
double trail(double e,double n) {
    double paint=0.;
    for(const auto &road:painted_roads) {
        const auto d=grade(road.points,e,n,road.half_width+1.6).distance;
        paint=std::max(paint,1.-ease(road.half_width*.45,road.half_width+1.4,
                                   d+.15*std::sin(e*.43+n*.31)));
    }
    return paint*.94;
}
double thickness(double e,double n) {
    const double rim=land_rim(e,n);
    const double folds=.58*std::sin(e*.071+n*.049)+.42*std::sin(n*.107-e*.038);
    return ease(0.,8.,rim)*(63.+26.*std::abs(n)/300.+folds*16.)+std::clamp(rim,0.,30.)*.8;
}
std::vector<double> axis(double low,double high,double step) {
    std::vector<double> out;
    for(double x=low;x<high-.001;x+=step)out.push_back(x);
    out.push_back(high);return out;
}
} // namespace
double survey_height(double e,double n) {
    const double c=(e-survey_east)/survey_step,r=(n-survey_north)/survey_step;
    if(c<0||r<0||c>=survey_cols||r>=survey_rows)return -160.;
    const int col=static_cast<int>(c),row=static_cast<int>(r);
    const double u=c-col,v=r-row;
    const int i=row*(survey_cols+1)+col;
    const double tl=survey_outer[i]*.01,tr=survey_outer[i+1]*.01,
                 bl=survey_outer[i+survey_cols+1]*.01,br=survey_outer[i+survey_cols+2]*.01,
                 mid=survey_inner[row*survey_cols+col]*.01;
    if(v<=u&&v<=1-u)return tl*(1-u-v)+tr*(u-v)+mid*2*v;
    if(u<=v&&u<=1-v)return tl*(1-v-u)+bl*(v-u)+mid*2*u;
    if(u>=v&&u>=1-v)return tr*(u-v)+br*(u+v-1)+mid*2*(1-u);
    return bl*(v-u)+br*(v+u-1)+mid*2*(1-v);
}
double land_rim(double e,double n) {
    // Presentation seam at source Z=1120. This is no server boundary claim.
    return (survey_height(e,n)-source(0,0,1120.).height)*.25;
}
double land_height(double e,double n) {
    double height=survey_height(e,n);
    struct DeckCut { h3::Vec center,normal;h3::Frame frame;double half; };
    const auto &deck_cuts = landscape_cached("stormglass/landform/deck_cuts/2857", [] {
        const h3::Space space(curvature);std::array<DeckCut,spans.size()> out{};
        for(std::size_t i=0;i<spans.size();++i) {
            const auto a=spans[i].first,b=spans[i].last;
            const auto first=space.from_fermi(a.east,a.north,a.height),last=space.from_fermi(b.east,b.north,b.height);
            const auto center=space.interpolate(first,last,.5),delta=space.log(center,last);
            const auto origin=space.frame(center);
            const double yaw=std::atan2(space.dot(delta,origin.east),space.dot(delta,origin.north));
            const auto frame=space.frame(center,yaw);
            const double half=space.dot(delta,frame.north),pitch=space.dot(delta,origin.up)/half;
            out[i]={center,origin.up-frame.north*pitch,frame,half};
        }
        return out;
    });
    for(std::size_t i=0;i<spans.size();++i) {
        const auto &s=spans[i];
        if(e<std::min(s.first.east,s.last.east)-8.||e>std::max(s.first.east,s.last.east)+8.||
           n<s.first.north-4.||n>s.last.north+4.)continue;
        const h3::Space space(curvature);const auto base=space.from_fermi(e,n);
        const auto &cut=deck_cuts[i];
        const double level=curvature*std::atanh(-space.dot(base,cut.normal)/cut.normal.y);
        const auto point=space.from_fermi(e,n,level),delta=space.log(cut.center,point);
        if(std::abs(space.dot(delta,cut.frame.east))<s.width*.63&&std::abs(space.dot(delta,cut.frame.north))<cut.half+2.)
            height=std::min(height,level-.04);
    }
    // The source height samples form nearly vertical steps directly under
    // the two starting rocks. Native actors can make contact there without
    // obtaining walkable footing. Blend a small, gently graded landing into
    // the sampled terrain; it is an explicit curved-world access adaptation,
    // not a claim about the original client's collision mesh.
    struct LandingGrade { h3::Vec origin; h3::Frame frame; double height; };
    const auto &landing_grades=landscape_cached("stormglass/landform/start-landings/20261120",[] {
        const h3::Space space(curvature);std::array<LandingGrade,teams> grades{};
        for(int team=0;team<teams;++team) {
            const auto a=launches[team],b=launch_landings[team];
            const auto origin=space.from_fermi(a.east,a.north,a.height);
            const auto target=space.from_fermi(b.east,b.north,b.height);
            const auto basis=space.frame(origin);const auto d=space.log(origin,target);
            const double yaw=std::atan2(space.dot(d,basis.east),space.dot(d,basis.north));
            const auto frame=space.frame(origin,yaw);
            const auto anchor=space.fermi(space.offset(origin,0.,0.,25.,yaw));
            const auto surface=space.from_fermi(anchor[0],anchor[1],survey_height(anchor[0],anchor[1])+2.5);
            grades[team]={origin,frame,space.dot(space.log(origin,surface),frame.up)};
        }
        return grades;
    });
    for(int team=0;team<teams;++team) {
        const auto &site=launches[team];
        if(std::hypot(e-site.east,n-site.north)>65.)continue;
        const h3::Space space(curvature);const auto &pad=landing_grades[team];
        const auto base=space.from_fermi(e,n);
        const auto at=space.log(pad.origin,space.lift(base,site.height));
        const double x=space.dot(at,pad.frame.east),z=space.dot(at,pad.frame.north);
        // Complete the inner blend before the nearest takeoff lanes touch
        // down; otherwise the blend itself creates an unwalkable narrow lip.
        const double weight=ease(0.,8.,z)*(1.-ease(32.,43.,z))*(1.-ease(8.,17.,std::abs(x)));
        if(weight<=0.)continue;
        const double local_height=pad.height-.35*std::abs(z-25.);
        double level=site.height+local_height;
        for(int j=0;j<5;++j) {
            const auto v=space.log(pad.origin,space.lift(base,level));
            level-=space.dot(v,pad.frame.up)-local_height;
        }
        height=std::lerp(height,std::max(height,level),weight);
    }
    struct BuildingFrame { h3::Vec origin,foot;h3::Frame frame; };
    const auto &buildings = landscape_cached("stormglass/landform/buildings/5303", [] {
        const h3::Space space(curvature);std::array<BuildingFrame,4> out{};
        for(std::size_t i=0;i<out.size();++i) {
            const auto &s=landmarks[i];const auto p=s.building;
            const auto origin=space.from_fermi(p.east,p.north,p.height);
            const auto target=space.from_fermi(p.east+std::sin(s.yaw)*.3,p.north+std::cos(s.yaw)*.3,p.height);
            const auto f=space.frame(origin);const auto d=space.log(origin,target);
            const double yaw=std::atan2(space.dot(d,f.east),space.dot(d,f.north));
            const double foot_y=i==0?-.9:i==1?1.65:.95,foot_z=i==0?-6.:-12.;
            out[i]={origin,space.offset(origin,0.,foot_y,foot_z,yaw),space.frame(origin,yaw)};
        }
        return out;
    });
    for(std::size_t i=0;i<landmarks.size();++i) {
        if(i==2)continue;
        const auto &s=landmarks[i];
        if(std::hypot(e-s.building.east,n-s.building.north)>52.)continue;
        const h3::Space space(curvature);const auto &building=buildings[i];
        const auto base=space.from_fermi(e,n);
        const auto local=space.log(building.origin,space.lift(base,s.building.height));
        const double x=space.dot(local,building.frame.east),z=space.dot(local,building.frame.north);
        const double foot_distance=space.dist(space.ground(building.foot),base);
        if(foot_distance<24.) {
            const double seat=space.height(building.foot)-.06-std::max(0.,foot_distance-2.)*.68;
            height=std::lerp(height,std::max(height,seat),1.-ease(12.,24.,foot_distance));
        }
        const auto level=[&](double y,double pitch=0.) {
            double h=s.building.height+y;
            for(int j=0;j<5;++j) {
                const auto v=space.log(building.origin,space.lift(base,h));
                h-=space.dot(v,building.frame.up)-y-pitch*space.dot(v,building.frame.north);
            }
            return h-.06;
        };
        const double floor=i==0?.13:i==1?1.82:.28;
        if(std::hypot(x,z-(i==0?mage_center:0.))<(i==0?10.9:i==1?7.4:7.2))
            height=std::min(height,level(floor));
        if(i==0&&std::abs(x)<2.4&&z>-.5&&z<10.)height=std::min(height,level(floor));
        const double z0=i==0?-6.:-12.,z1=i==0?1.:i==1?-6.3:-7.;
        const double y0=i==0?-.9:i==1?1.65:.95,y1=floor;
        if(std::abs(x)<2.4&&z>z0-.15&&z<z1+.15) {
            const double pitch=(y1-y0)/(z1-z0);
            height=std::min(height,level(y0-pitch*z0,pitch));
        }
    }
    for(const auto &span:spans)for(const auto end:{span.first,span.last}) {
        const double d=std::hypot(e-end.east,n-end.north);
        height=std::lerp(end.height-.13,height,ease(2.0,7.5,d));
    }
    // The original huts have irregular footings. Seat the editable paving
    // and front steps in the survey using their actual native frames.
    struct HutFrame { h3::Vec origin; h3::Frame frame; };
    const auto &huts = landscape_cached("stormglass/landform/huts/8221", [] {
        const h3::Space space(curvature);std::array<HutFrame,2> out{};
        for(std::size_t i=0;i<out.size();++i) {
            const auto &s=annex_plans[i];const auto p=s.origin;
            const auto origin=space.from_fermi(p.east,p.north,p.height);
            const auto target=space.from_fermi(p.east+std::sin(s.yaw)*.3,p.north+std::cos(s.yaw)*.3,p.height);
            const auto f=space.frame(origin);const auto d=space.log(origin,target);
            out[i]={origin,space.frame(origin,std::atan2(space.dot(d,f.east),space.dot(d,f.north)))};
        }
        return out;
    });
    for(std::size_t i=0;i<huts.size();++i) {
        const auto &s=annex_plans[i];
        if(std::hypot(e-s.origin.east,n-s.origin.north)>s.radius+18.)continue;
        const h3::Space space(curvature);const auto &hut=huts[i];
        double level=s.origin.height+s.floor;
        h3::Vec d{};
        for(int j=0;j<5;++j) {
            d=space.log(hut.origin,space.from_fermi(e,n,level));
            level-=space.dot(d,hut.frame.up)-s.floor;
        }
        const double x=space.dot(d,hut.frame.east),z=space.dot(d,hut.frame.north);
        const double radial=std::hypot(x,z);
        double cap=level-.06+std::max(0.,radial-s.radius)*.75;
        if(std::abs(x)<2.4&&z<0&&z>-s.radius-6.)
            cap=std::min(cap,level-.06-1.5*std::clamp((-z-s.radius+.7)/4.7,0.,1.));
        height=std::min(height,cap);
    }
    return height;
}
MapRecipe field_recipe() {
    MapRecipe recipe;
    recipe.id=session_id;recipe.name=title;
    recipe.description="A surveyed floating battlefield: four distinct ruins, a narrow flag neck and two tilted side bridges.";
    recipe.radius=490.;recipe.curvature_radius=curvature;recipe.generate_scenery=false;
    recipe.grass={.37f,.225f,.395f};recipe.road_color={.57f,.395f,.55f};
    recipe.fog_color={.30f,.185f,.335f};recipe.fog_density=.00085;
    recipe.ambient_light=1.12;recipe.aurora_sky=true;
    recipe.layout=TerrainLayout{
        .homes={{launch_landings[0].east,launch_landings[0].north},{launch_landings[1].east,launch_landings[1].north}},
        .height=land_height,.trail=trail,
        .strip=FermiStrip{[](double){return 0.;},axis(-246.,228.,2.7),axis(-347.,340.,2.7)},
        .water_region=[](double,double){return 0.;},
        .grass_blades=false,.suspended_land=TerrainLayout::SuspendedLand{land_rim,thickness},
    };
    // A portal only unifies terrain component admission for the elevated
    // start and its landing. It creates no edge, floor or path across the air;
    // the actor still has to leave the shelf through native movement.
    const h3::Space space(curvature);
    for(int team=0;team<teams;++team)
        recipe.layout->structure_portals.push_back({space.from_fermi(launches[team].east,launches[team].north),
            space.from_fermi(launch_landings[team].east,launch_landings[team].north)});
    return retain_landscape(std::move(recipe));
}
} // namespace curved::stormglass
