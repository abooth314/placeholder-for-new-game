#pragma once
#include "modes/gulch/landform.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace curved::gulch {
// Conservative chart-space exclusions only. A set bit always evaluates
// the original continuous grade in authored order. Heights are never sampled
// on this grid, so the map, walking normals and sight rays keep their precision.
struct HeightCoverage {
    using Mask=std::uint32_t;
    enum Zone : Mask {
        Middle=1, West=2, East=4, Hall=8, Ridge=16, Yard=32, Gate=64, Ramp=128,
        Mouth=256, Deck=512, Wood=1024, Roof=2048, Bore=4096, Lodge=8192, Crossing=16384
    };
    static constexpr int width=100;
    static constexpr double cell=8.,edge=width*cell*.5;
    std::array<Mask,width*width> masks{};
    static int index(double x) {
        return int(std::clamp((x+edge)/cell,0.,double(width-1)));
    }
    Mask at(double x,double z) const {
        if(!(std::abs(x)<edge && std::abs(z)<edge))return ~Mask{};
        return masks[width*index(z)+index(x)];
    }
    void box(Zone group,double x0,double z0,double x1,double z1) {
        // Include both sides of exact cell boundaries, even after rounding.
        const auto left=index(x0-.001),right=index(x1+.001);
        for(int z=index(z0-.001);z<=index(z1+.001);++z)
            for(int x=left;x<=right;++x)masks[width*z+x]|=group;
    }
    void around(Zone group,const Site &p,double radius) {
        box(group,p.west-radius,p.north-radius,p.west+radius,p.north+radius);
    }
    void path(Zone group,std::span<const Site> sites,double radius) {
        for(std::size_t i=1;i<sites.size();++i) {
            const auto a=sites[i-1],b=sites[i];
            box(group,std::min(a.west,b.west)-radius,std::min(a.north,b.north)-radius,
                      std::max(a.west,b.west)+radius,std::max(a.north,b.north)+radius);
        }
    }
};
} // namespace curved::gulch
