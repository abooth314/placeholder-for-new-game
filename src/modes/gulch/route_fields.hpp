#pragma once
#include "modes/gulch/match.hpp"
#include <algorithm>

namespace curved::gulch {
// These public landmarks are static for both teams. A dropped or carried
// flag can move and is never used as a landmark. Search still has to admit
// the actual floor, including the separate paths above and below a tunnel.
inline void prepare_routes(World &world,const Battlefield &field,route_field::Compute *device,
                           bool verify=false) {
    std::vector<h3::Vec> marks;
    for(const auto *positions:{&field.flags,&field.yards,&field.tunnel_mouths})
        marks.insert(marks.end(),positions->begin(),positions->end());
    std::vector<double> radii;
    for(const auto *name:roles) {
        const double r=world.catalog().units.at(name).radius;
        if(std::ranges::find(radii,r)==radii.end())radii.push_back(r);
    }
    world.prepare_route_fields(marks,radii,device,verify);
}
} // namespace curved::gulch
