#include "modes/tideglass/landform.hpp"
#include "modes/tideglass/mine.hpp"
#include "modes/tideglass/buildings.hpp"
#include "modes/tideglass/hydrology.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace curved::tideglass {
double fitted_heading(Site site,double chart_bearing,double height) {
    const h3::Space space(curvature);
    const auto at=space.from_fermi(-site.east,site.north,height);
    const auto toward=space.from_fermi(-site.east+.01*std::sin(chart_bearing),
                                     site.north+.01*std::cos(chart_bearing),height);
    const auto direction=space.log(at,toward);const auto axes=space.frame(at);
    return std::atan2(space.dot(direction,axes.east),space.dot(direction,axes.north));
}
namespace {
#include "survey.inc"
double smooth(double a,double b,double x) { const double t=std::clamp((x-a)/(b-a),0.,1.);return t*t*(3-2*t); }
struct Road { Site a,b; double ha,hb; };
#include "routes.inc"
double segment(Site p,Site a,Site b,double &t) {
    const double de=b.east-a.east,dn=b.north-a.north;
    t=std::clamp(((p.east-a.east)*de+(p.north-a.north)*dn)/(de*de+dn*dn),0.,1.);
    return std::hypot(p.east-std::lerp(a.east,b.east,t),p.north-std::lerp(a.north,b.north,t));
}
double pad(double height,Site p,Site c,double radius,double blend,double target) {
    return std::lerp(height,target,1-smooth(radius,radius+blend,std::hypot(p.east-c.east,p.north-c.north)));
}
double strip_center(double){return 0.;}
std::vector<double> stations(double a,double b,double step) {
    std::vector<double> values;for(double x=a;x<b;x+=step)values.push_back(x);values.push_back(b);return values;
}
// Native humanoids enter swimming at 0.65 * 1.9 m of immersion. Keep shore
// support slightly deeper than that threshold so a wader can actually reach
// the swimming owner instead of stopping at an earlier navigation cutoff.
double shallow(double,double){return 1.40;}
std::array<double,2> cover(double e,double n,double road) {
    double yard=0.;for(const auto &d:districts)yard=std::max(yard,1-smooth(7,19,std::hypot(e-d.post.east,n-d.post.north)));
    return {std::clamp(.26*road+.8*yard,0.,1.),0.};
}
double grass(double e,double n,double h) {
    return (1-trail(e,n))*smooth(.5,3,h-water_level(e,n))*.38;
}
double detail(double e,double n) {
    return water_region(e,n)>0 || (e>20&&e<160&&n>-170&&n<-45)?1.5:0.;
}
std::array<float,3> ground_color(double u,double v,double,bool wet,bool road,std::array<float,3> color) {
    if(wet)return color;
    // The native sampler has already tinted blocked ground blue. Reuse that
    // admission result for exposed slate; do not estimate slope a second time.
    const bool blocked=color[2]>color[0]+.08f && color[2]>color[1]+.025f;
    const float patch=static_cast<float>(std::clamp(.5+.24*std::sin(u*.047+v*.031)+
                                                     .17*std::sin(u*.113-v*.079),0.,1.));
    const std::array<float,3> dark=blocked?std::array{.245f,.265f,.278f}:
                                     road?std::array{.205f,.199f,.177f}:std::array{.128f,.153f,.112f};
    const std::array<float,3> light=blocked?std::array{.355f,.370f,.378f}:
                                      road?std::array{.255f,.246f,.220f}:std::array{.175f,.191f,.141f};
    for(std::size_t i=0;i<color.size();++i)color[i]=std::lerp(dark[i],light[i],patch);
    return color;
}

double foundations(double e,double n,double height) {
    static const h3::Space space(curvature);
    for(const auto &b:buildings) {
        if(std::abs(e-b.site.east)>25||std::abs(n-b.site.north)>25)continue;
        // House C's upper bays overhang the source river. The floor and posts
        // own their support; a roof envelope must never become a river dam.
        if(b.body_z!=0. && water_region(e,n)>0)continue;
        if(water_region(e,n)>0 && surveyed_elevation(e,n)<water_level(e,n))continue;
        const auto origin=space.from_fermi(-b.site.east,b.site.north,b.height);
        const auto base=space.from_fermi(-e,n);
        const auto axes=space.frame(origin,b.yaw);
        auto local=space.log(origin,space.lift(base,b.height));
        const double x=space.dot(local,axes.east),z=space.dot(local,axes.north)-b.body_z;
        const double outside=std::hypot(std::max(0.,std::abs(x)-b.width*.5-.4),std::max(0.,std::abs(z)-b.depth*.5-.4));
        double target=-.16,strength=1-smooth(0,b.body_z!=0.?2.:5.,outside);
        const double front=b.depth*.5;
        const double stair_width=1-smooth(1.8,3.2,std::abs(x-b.door));
        const double stair_end=1-smooth(front+4.2,front+6.,z);
        if(z>front+.4&&z<front+6.&&stair_width>0) {
            target=-.85+.875*std::clamp((front+4.4-z)/3.75,0.,1.)-.12;
            strength=std::max(strength,stair_width*stair_end);
        }
        if(strength<=0)continue;
        double fit=b.height+target;
        for(int i=0;i<3;++i)fit+=target-space.dot(space.log(origin,space.lift(base,fit)),axes.up);
        height=std::lerp(height,fit,strength);
    }
    return height;
}
double cave_roof(double e,double n,double height) {
    if(e<160||e>338||n<105||n>250)return height;
    static const h3::Space space(curvature);
    const auto &pieces=landscape_cached("tideglass/landform/mine-pieces",[]{return mine_pieces(space);});
    const auto base=space.from_fermi(-e,n);
    for(const auto &piece:pieces) {
        const double half=piece.room?13.4:4.8,along=piece.room?13.4:piece.length*.5+1.;
        if(space.distance_key(space.ground(piece.center),base)>space.distance_limit(std::hypot(half,along)+7))continue;
        const auto frame=space.frame(piece.center,piece.yaw);
        const auto delta=space.log(space.ground(piece.center),base);
        const double x=std::abs(space.dot(delta,frame.east)),z=std::abs(space.dot(delta,frame.north));
        const double strength=(1-smooth(half-1.,half+5.,x))*(1-smooth(along-1.,along+5.,z));
        const double cap=mine_floor+(piece.room?7.4:5.8)+3.;
        height=std::lerp(height,std::max(height,cap),strength);
    }
    return height;
}
double landing_apron(double e,double n,double height) {
    const auto &camp=camps[1];
    if(std::abs(e-camp.gate.east)>20||n>camp.gate.north-12||n<camp.gate.north-50)return height;
    static const h3::Space space(curvature);
    const auto gate=space.from_fermi(-camp.gate.east,camp.gate.north,camp.grade);
    const auto center=space.offset(gate,0,-2.4,15.,camp.yaw),base=space.from_fermi(-e,n);
    const auto axes=space.frame(center,camp.yaw);
    const auto local=space.log(center,space.lift(base,height));
    const double x=space.dot(local,axes.east),z=space.dot(local,axes.north),progress=z+15.;
    const double strength=(1-smooth(6.,11.,std::abs(x)))*smooth(23.,28.,progress)*(1-smooth(32.,44.,progress));
    const double target=-.16*std::min(z,15.);
    double fit=height;
    for(int i=0;i<3;++i)fit+=target-space.dot(space.log(center,space.lift(base,fit)),axes.up);
    return std::lerp(height,fit,strength);
}
} // namespace

double surveyed_elevation(double east,double north) {
    const double e=std::clamp((east-survey::west)/survey::spacing,0.,double(survey::columns-1));
    const double n=std::clamp((north-survey::south)/survey::spacing,0.,double(survey::rows-1));
    const int col=std::min(int(e),survey::columns-2),row=std::min(int(n),survey::rows-2);
    const auto value=[&](int r,int c){return double(survey::heights[std::clamp(r,0,survey::rows-1)][std::clamp(c,0,survey::columns-1)]);};
    const double x=e-col,z=n-row,a=value(row,col),b=value(row,col+1),c=value(row+1,col+1),d=value(row+1,col);
    const double center=survey::height_centers[row][col];
    if(z<=x&&z<=1-x)return .05*((1-x-z)*a+(x-z)*b+2*z*center);
    if(x>=z&&x>=1-z)return .05*((x-z)*b+(x+z-1)*c+2*(1-x)*center);
    if(z>=x&&z>=1-x)return .05*((z-x)*d+(x+z-1)*c+2*(1-z)*center);
    return .05*((1-x-z)*a+(z-x)*d+2*x*center);
}

double water_region(double e,double n) {
    const int c=std::clamp(int(std::floor((e-survey::west)/survey::spacing)),0,survey::columns-1);
    const int r=std::clamp(int(std::floor((n-survey::south)/survey::spacing)),0,survey::rows-1);
    return survey::water_regions[r][c];
}
double water_level(double e,double n) {
    const double x=std::clamp((e-survey::west)/survey::spacing,0.,double(survey::columns-1));
    const double z=std::clamp((n-survey::south)/survey::spacing,0.,double(survey::rows-1));
    const int c=std::min(int(x),survey::columns-2),r=std::min(int(z),survey::rows-2);
    const auto &h=survey::water_corners[r][c];
    return .01*std::lerp(std::lerp(double(h[0]),double(h[1]),x-c),std::lerp(double(h[2]),double(h[3]),x-c),z-r);
}

double elevation(double e,double n) {
    const Site p{e,n};double height=surveyed_elevation(e,n);
    const double source_height=height;
    // Numeric controls own relief. Local grades join native supports and routes.
    for(const auto &road:roads) {
        if(e<std::min(road.a.east,road.b.east)-8||e>std::max(road.a.east,road.b.east)+8||
           n<std::min(road.a.north,road.b.north)-8||n>std::max(road.a.north,road.b.north)+8)continue;
        double t;const double d=segment(p,road.a,road.b,t);
        if(d<8&&water_region(e,n)==0) {
            const double grade=std::clamp(std::lerp(road.ha,road.hb,t),source_height-2.,source_height+2.);
            height=std::lerp(height,grade,1-smooth(2.2,8,d));
        }
    }
    for(const auto &d:districts) {
        height=pad(height,p,d.post,4.8,5.5,d.grade);
        height=pad(height,p,d.yard,8.,8.,surveyed_elevation(d.yard.east,d.yard.north));
    }
    const auto &camp=camps[0];
    if(std::abs(e-camp.gate.east)<45&&std::abs(n-camp.gate.north)<45) {
        static const h3::Space space(curvature);
        const auto gate=space.from_fermi(-camp.gate.east,camp.gate.north,camp.grade);
        const auto axes=space.frame(gate,camp.yaw);
        const auto base=space.from_fermi(-e,n);
        const auto local=space.log(gate,space.lift(base,height));
        const double x=space.dot(local,axes.east),z=space.dot(local,axes.north);
        const double strength=(1-smooth(22,31,std::abs(x)))*(1-smooth(0,12,std::max(0.,z)))*(1-smooth(24,32,-z));
        double fit=height;
        for(int i=0;i<3;++i)fit+=-.06-space.dot(space.log(gate,space.lift(base,fit)),axes.up);
        height=std::lerp(height,fit,strength);
    }
    for(const auto &bridge:crossings) {
        if(std::abs(e-bridge.center.east)>30||std::abs(n-bridge.center.north)>30)continue;
        // Grade only the shore apron. Source submerged riverbed remains
        // below the independent bridge supports, including at oblique edges.
        if(water_region(e,n)>0 && source_height<water_level(e,n))continue;
        static const h3::Space space(curvature);
        const auto origin=space.from_fermi(-bridge.center.east,bridge.center.north,bridge.grade);
        const auto base=space.from_fermi(-e,n);
        const auto axes=space.frame(origin,bridge.yaw);
        const auto local=space.log(origin,space.lift(base,height));
        const double bx=space.dot(local,axes.east),bz=space.dot(local,axes.north);
        const double end=std::abs(bz)-bridge.half_span;
        if(end>-1&&end<10&&std::abs(bx)<7) {
            double fit=height;
            for(int i=0;i<3;++i)fit+=-1.15-space.dot(space.log(origin,space.lift(base,fit)),axes.up);
            height=std::lerp(height,fit,(1-smooth(2.5,7,std::abs(bx)))*(1-smooth(1,10,end)));
        }
    }
    return foundations(e,n,cave_roof(e,n,landing_apron(e,n,height)));
}
double trail(double e,double n) {
    double distance=50.;for(const auto &road:roads){double t;distance=std::min(distance,segment({e,n},road.a,road.b,t));}
    return 1-smooth(1.8,4.5,distance);
}
bool inside(double e,double n) {
    bool result=false;
    for(std::size_t i=0,j=std::size(perimeter)-1;i<std::size(perimeter);j=i++) {
        const auto a=perimeter[j],b=perimeter[i];
        if((a.north>n)!=(b.north>n)&&e<std::lerp(a.east,b.east,(n-a.north)/(b.north-a.north)))result=!result;
    }
    return result;
}

MapRecipe terrain_recipe() {
    MapRecipe recipe{scenario_id,title,"A reconstructed coastal triangle: Lighthouse, Waterworks and Mines."};
    recipe.radius=690;
    recipe.grass={.145f,.175f,.125f};recipe.water={.13f,.23f,.26f};recipe.road_color={.245f,.232f,.205f};
    recipe.fog_color={.30f,.35f,.37f};recipe.fog_density=.00145;recipe.ambient_light=.73;recipe.underground_light=.43;
    recipe.daylight_sky=true;recipe.generate_scenery=false;
    recipe.layout=TerrainLayout{
        .homes={{-camps[0].gate.east,camps[0].gate.north},{-camps[1].gate.east,camps[1].gate.north}},
        .height=+[](double u,double v){return elevation(-u,v);},
        .trail=+[](double u,double v){return trail(-u,v);},
        .strip=FermiStrip{strip_center,stations(-324,333,4.5),stations(-276,426,4.5)},
        .shallow_depth=shallow,
        .water_region=+[](double u,double v){return water_region(-u,v);},
        .water_elevation=+[](double u,double v){return water_level(-u,v);},
        .ground_cover=+[](double u,double v,double road){return cover(-u,v,road);},
        .grass_cover=+[](double u,double v,double h){return grass(-u,v,h);},
        .inside_boundary=+[](double u,double v){return inside(-u,v);},
        .surface_detail=+[](double u,double v){return detail(-u,v);},
        .surface_color=ground_color,
        // Keep the shared shader's fine rock seams, soil grain and trail wear.
        .surface_color_weight=+[](double,double){return .48;}};
    const h3::Space space(curvature);
    recipe.layout->liquid_triangles=liquid_faces(space);
    // The source House is raised above an open undercroft. Its terrain cut
    // spans both levels so overlapping lower cuts cannot leave solid earth
    // through the upper room. Walls, floors and the roof close this opening.
    const auto mine_house=space.from_fermi(-gallery.east,gallery.north,gallery_grade);
    const double mine_house_yaw=fitted_heading(gallery,std::numbers::pi+314.5*std::numbers::pi/180,gallery_grade);
    recipe.layout->excavations.push_back({space.fermi(mine_house),mine_house_yaw,
        {.bounds={-5.45,13.65,-11.4,3.85},.opening={-5.0,13.2,-10.6,3.5},.bottom=-3.5,.ceiling=12.,.open_to_surface=true}});
    const auto entry=mine_entry(space);
    recipe.layout->excavations.push_back({space.fermi(entry.center),entry.yaw,
        {.bounds={-5.,5.,-10.7,11.5},.opening={-5.,5.,-9.4,-3.},.bottom=-2.,.ceiling=5.3,.open_to_surface=true}});
    for(const auto &piece:mine_pieces(space)) {
        const auto p=space.fermi(piece.center);
        const double half=piece.room?13.4:4.8;
        const double along=piece.room?13.4:piece.length*.5+1.;
        recipe.layout->excavations.push_back({p,piece.yaw,
            {.bounds={-half,half,-along,along},.opening={},.bottom=-.55,.ceiling=mine_ceiling-mine_floor,.open_to_surface=false}});
    }
    return retain_landscape(std::move(recipe));
}
} // namespace curved::tideglass
