#pragma once
#include "modes/tideglass/landform.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace curved::tideglass {
#include "mine_layout.inc"
inline constexpr double mine_floor=6.85, mine_ceiling=12.6;
struct MinePiece { h3::Vec center; double yaw, length; bool room; };
inline bool in_mine_chamber(const h3::Space &space,h3::Vec p) {
    for(std::size_t i=0;i<std::size(mine_rooms);++i) {
        const auto origin=space.from_fermi(-mine_rooms[i].east,mine_rooms[i].north,mine_floor);
        const auto frame=space.frame(origin);const auto delta=space.log(origin,p);
        const double x=std::abs(space.dot(delta,frame.east)),z=std::abs(space.dot(delta,frame.north));
        if(i==0 ? std::max(x,z)<59.&&std::min(x,z)<36. : std::max(x,z)<36.)return true;
    }
    return false;
}
inline MinePiece mine_entry(const h3::Space &space) {
    const auto end=space.from_fermi(-mine_stations[0].east,mine_stations[0].north,mine_floor);
    const auto front=space.from_fermi(-gallery.east,gallery.north,gallery_grade);
    const auto direction=space.log(end,front);const auto frame=space.frame(end);
    const double yaw=std::atan2(-space.dot(direction,frame.east),-space.dot(direction,frame.north));
    const auto center=space.offset(end,0,1.3,-10,yaw);
    return {center,space.transport_yaw(end,center,yaw),20,false};
}
inline std::vector<MinePiece> mine_pieces(const h3::Space &space) {
    std::vector<MinePiece> pieces;
    for(std::size_t i=1;i<std::size(mine_stations);++i) {
        const auto a=space.from_fermi(-mine_stations[i-1].east,mine_stations[i-1].north,mine_floor);
        const auto b=space.from_fermi(-mine_stations[i].east,mine_stations[i].north,mine_floor);
        const double distance=space.dist(a,b);
        const int count=int(std::ceil(distance/18.));
        const auto direction=space.log(a,b);
        for(int part=0;part<count;++part) {
            auto center=space.exp(a,direction*((part+.5)/count));
            center=space.lift(space.ground(center),mine_floor);
            const auto frame=space.frame(center);
            const auto toward=space.log(center,b);
            const double yaw=std::atan2(space.dot(toward,frame.east),space.dot(toward,frame.north));
            pieces.push_back({center,yaw,distance/count+.7,false});
        }
    }
    // LargeRoom, SmallRoom and Hallway retain their relative locations and
    // approximate envelopes. Tiles keep each editable recipe within its bounds.
    for(std::size_t room=0;room<std::size(mine_rooms);++room) {
        const auto origin=space.from_fermi(-mine_rooms[room].east,mine_rooms[room].north,mine_floor);
        const int extent=room==0?2:1;
        for(int x=-extent;x<=extent;++x)for(int z=-extent;z<=extent;++z) {
            if(room==0&&x*x+z*z>5)continue;
            auto point=space.offset(origin,x*23.,0,z*23.);
            point=space.lift(space.ground(point),mine_floor);
            pieces.push_back({point,0,26,true});
        }
    }
    return pieces;
}
inline std::vector<MinePiece> mine_shell_walls(const h3::Space &space) {
    std::vector<MinePiece> walls;
    for(std::size_t room=0;room<std::size(mine_rooms);++room) {
        const auto origin=space.from_fermi(-mine_rooms[room].east,mine_rooms[room].north,mine_floor);
        const int extent=room==0?2:1;
        const auto tile=[&](int x,int z){return std::abs(x)<=extent&&std::abs(z)<=extent&&(room!=0||x*x+z*z<=5);};
        for(int x=-extent;x<=extent;++x)for(int z=-extent;z<=extent;++z)if(tile(x,z))
            for(const auto side:std::array<std::array<int,2>,4>{{{1,0},{-1,0},{0,1},{0,-1}}}) {
                if(tile(x+side[0],z+side[1]))continue;
                for(int section=-1;section<=1;++section) {
                    const double px=x*23.+side[0]*13.+(side[1]?section*8.5:0),
                                 pz=z*23.+side[1]*13.+(side[0]?section*8.5:0);
                    auto center=space.offset(origin,px,0,pz);center=space.lift(space.ground(center),mine_floor);
                    const auto frame=space.frame(center);bool passage=false;
                    for(std::size_t i=1;i<std::size(mine_stations);++i) {
                        const auto a=space.log(center,space.from_fermi(-mine_stations[i-1].east,mine_stations[i-1].north,mine_floor)),
                                   b=space.log(center,space.from_fermi(-mine_stations[i].east,mine_stations[i].north,mine_floor));
                        const double ax=space.dot(a,frame.east),az=space.dot(a,frame.north),
                                     dx=space.dot(b-a,frame.east),dz=space.dot(b-a,frame.north);
                        const double t=std::clamp(-(ax*dx+az*dz)/std::max(.01,dx*dx+dz*dz),0.,1.);
                        passage|=std::hypot(ax+t*dx,az+t*dz)<9.;
                    }
                    if(!passage)walls.push_back({center,side[1]?std::numbers::pi/2:0,8.8,false});
                }
            }
    }
    return walls;
}
} // namespace curved::tideglass
