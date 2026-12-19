#include "modes/kilnwater/landcover.hpp"
#include "modes/kilnwater/battlefield.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace curved::kilnwater {
namespace {
struct CoverRing {unsigned kind,first,count;std::array<double,4> bounds;};
#include "survey_landcover.inc"
constexpr int grid=1065;
using Cell=std::array<std::uint8_t,5>;
// Prepare a numeric evaluation cache from the editable vector recipe. A road
// query during native navigation is then constant time; no texture is loaded.
const auto &controls() {
    const auto &value = landscape_cached("kilnwater/landcover.cpp/value/559", [] {
        std::size_t work=0;
        for(const auto &ring:cover_rings) {
            if(ring.kind>=5||ring.count<3||ring.first>cover_points.size()||ring.count>cover_points.size()-ring.first)
                throw std::runtime_error("Landcover ring outside prepared point buffers");
            work+=ring.count;
        }
        if(work>200000)throw std::runtime_error("Landcover batch work budget exceeded");
        std::vector<Cell> result(grid*grid);
        for(int row=0;row<grid;++row) {
            const double north=row-532.;
            std::array<std::vector<double>,5> crossings;
            for(const auto &ring:cover_rings) {
                if(north<ring.bounds[2] || north>ring.bounds[3])continue;
                for(unsigned i=0,j=ring.count-1;i<ring.count;j=i++) {
                    const auto a=cover_points[ring.first+i],b=cover_points[ring.first+j];
                    if((a.north>north)!=(b.north>north))
                        crossings[ring.kind].push_back((b.west-a.west)*(north-a.north)/(b.north-a.north)+a.west);
                }
            }
            for(unsigned kind=0;kind<crossings.size();++kind) {
                auto &xx=crossings[kind];std::ranges::sort(xx);
                for(std::size_t i=1;i<xx.size();i+=2) {
                    const int from=std::clamp(int(std::ceil(xx[i-1]+532.)),0,grid-1);
                    const int to=std::clamp(int(std::floor(xx[i]+532.)),0,grid-1);
                    for(int col=from;col<=to;++col)result[row*grid+col][kind]=255;
                }
            }
        }
        for(int pass=0;pass<2;++pass) {
            auto next=result;
            for(int row=1;row<grid-1;++row)
                for(int col=1;col<grid-1;++col)
                    for(unsigned kind=pass==0?0:1;kind<5;++kind) {
                        unsigned sum=0;
                        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x)
                            sum+=result[(row+y)*grid+col+x][kind]*(y==0?2:1)*(x==0?2:1);
                        next[row*grid+col][kind]=std::uint8_t(sum/16);
                    }
            result=std::move(next);
        }
        return result;
    });
    return value;
}
}
std::array<double,5> landcover_weights(double west,double north) {
    const double x=std::clamp(west+532.,0.,grid-1.000001),y=std::clamp(north+532.,0.,grid-1.000001);
    const int col=int(x),row=int(y);const auto &values=controls();std::array<double,5> result{};
    for(unsigned i=0;i<result.size();++i)
        result[i]=std::lerp(std::lerp(double(values[row*grid+col][i]),double(values[row*grid+col+1][i]),x-col),
                           std::lerp(double(values[(row+1)*grid+col][i]),double(values[(row+1)*grid+col+1][i]),x-col),y-row)/255.;
    return result;
}
} // namespace curved::kilnwater
