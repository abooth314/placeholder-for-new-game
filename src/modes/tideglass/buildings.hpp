#pragma once
#include "modes/tideglass/landform.hpp"
#include "modes/tideglass/structure_fit.hpp"

namespace curved::tideglass {
struct Building {
    const char *visual,*name,*reference;
    Site site;
    double height,yaw,width,depth,door;
    double body_z=0.;
};
inline constexpr double pi=std::numbers::pi;
inline const auto buildings=authored_landscape_table("tideglass/authored/buildings", [] {
std::array result{
    Building{"cottage","Lighthouse cottage","placement.70783-6022533",from_source(1063.04069,1312.73503),3.63266*.72+house_a_floor,pi+48.5*pi/180,house_a_width,house_a_depth,2.15},
    Building{"cottage","Waterworks west cottage","placement.70783-6022531",from_source(960.59831,977.66081),12.8804*.72+house_a_floor,pi+73*pi/180,house_a_width,house_a_depth,2.15},
    Building{"cottage","Waterworks north cottage","placement.70783-6022532",from_source(1012.14128,934.83073),12.916*.72+house_a_floor,pi+44*pi/180,house_a_width,house_a_depth,2.15},
    Building{"cottage","Stronghold west house","placement.70783-6033806",from_source(927.48112,1429.39128),27.5719*.72+house_a_floor,pi*1.5,house_a_width,house_a_depth,2.15},
    Building{"house_e","Mines cottage","placement.70783-6036422",from_source(1191.43132,1019.61003),5.77597*.72+house_e_floor,-.56204470867,house_e_width,house_e_depth,2.15},
    Building{"house_c","Waterworks south house","placement.70783-6023870",from_source(919.30436,1016.40007),17.4423*.72+house_c_floor,pi/2+160*pi/180,house_c_width,house_c_depth,0.,house_c_body_z},
    Building{"stronghold_hall","Stronghold turreted hall","placement.70783-6143792/House_B",from_source(848.48307,1355.33073),27.8198*.72+hall_floor,pi/2+235.5*pi/180,18.9,29.7,0.},
    Building{"house_e","Stronghold second house","placement.70783-6143792/house_e",from_source(879.5,1375.3),27.8198*.72+compound_house_floor,-1.28635663016,house_e_width,house_e_depth,2.15},
};
for(auto &building:result)building.yaw=fitted_heading(building.site,building.yaw,building.height);
return result;
});
} // namespace curved::tideglass
