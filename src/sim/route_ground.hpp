#pragma once
#include "world/terrain.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
// Terrain builds an optimistic graph on 35 cm samples. A moving body
// checks support at most 10 cm apart. Refine the intervening gaps on
// demand, keeping every original sample. Only for terrain-only edges.
inline bool route_ground_gaps(const Terrain &terrain,h3::Vec from,h3::Vec to) {
    const auto &h=terrain.space();
    const auto a=h.ground(from),b=h.ground(to);
    const auto distance=h.dist(a,b);
    const int coarse=std::max(1,static_cast<int>(std::ceil(distance/.35)));
    const int parts=std::max(1,static_cast<int>(std::ceil(distance/(.10*coarse))));
    if(parts==1)return true;
    const auto delta=h.log(a,b);
    for(int j=0;j<coarse;++j)
        for(int i=1;i<parts;++i)
            if(!terrain.legal(h.exp(a,delta*(double(j*parts+i)/(coarse*parts)))))
                return false;
    return true;
}
} // namespace curved
