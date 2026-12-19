#include "modes/tideglass/hydrology.hpp"
#include "modes/tideglass/landform.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace curved::tideglass {
namespace {
#include "survey.inc"
struct Point { double e,n,level,depth; };
}
std::vector<LiquidTriangle> liquid_faces(const h3::Space &space) {
    std::vector<LiquidTriangle> result;result.reserve(50000);
    const auto point=[&](double e,double n,double level){return Point{e,n,level,level-elevation(e,n)};};
    const auto native=[&](Point p){return space.from_fermi(-p.e,p.n);};
    for(int r=0;r+1<survey::rows;++r)for(int c=0;c+1<survey::columns;++c) {
        if(!survey::water_regions[r][c])continue;
        const double e=survey::west+c*survey::spacing,n=survey::south+r*survey::spacing,s=survey::spacing;
        const auto &levels=survey::water_corners[r][c];
        const double middle=(levels[0]+levels[1]+levels[2]+levels[3])*.0025;
        const std::array p{point(e,n,.01*levels[0]),point(e+s,n,.01*levels[1]),
                           point(e+s,n+s,.01*levels[3]),point(e,n+s,.01*levels[2]),point(e+s*.5,n+s*.5,middle)};
        const auto append=[&](std::array<Point,3> triangle) {
            std::vector<Point> clipped;
            for(unsigned i=0;i<3;++i) {
                const auto a=triangle[i],b=triangle[(i+1)%3];
                if(a.depth>0)clipped.push_back(a);
                if((a.depth>0)!=(b.depth>0)) {
                    const double t=a.depth/(a.depth-b.depth);
                    clipped.push_back({std::lerp(a.e,b.e,t),std::lerp(a.n,b.n,t),std::lerp(a.level,b.level,t),0});
                }
            }
            for(std::size_t i=1;i+1<clipped.size();++i) {
                const auto a=clipped[0],b=clipped[i+1],d=clipped[i];
                result.push_back({{native(a),native(b),native(d)},(a.level+b.level+d.level)/3.,std::array{a.level,b.level,d.level}});
            }
        };
        const bool deep_ocean=survey::water_regions[r][c]==1&&std::ranges::all_of(p,[](Point a){return a.depth>1.;});
        if(deep_ocean){append({p[0],p[1],p[2]});append({p[0],p[2],p[3]});}
        else for(unsigned side=0;side<4;++side)append({p[side],p[(side+1)%4],p[4]});
    }
    return result;
}
} // namespace curved::tideglass
