#include "modes/saltwake/ship_art.hpp"
#include "modes/saltwake/recipe.hpp"
#include <numbers>

namespace curved::saltwake {
namespace {
const V hull_color{.55f,.59f,.58f},gold{.70f,.54f,.27f},ivory{.81f,.81f,.69f},blue{.16f,.30f,.48f};
void gun(Recipe &r,double z) {
    const double x=z>14?-3.5:-5.9;
    r.cone(xyz(x,4.51,z),.43,.38,.32,gold,10);
    r.beam(xyz(x,5.12,z),xyz(x-2.1,5.50,z),.18,ivory,F::Mineral,10);
    r.beam(xyz(x-1.8,5.45,z),xyz(x-2.13,5.50,z),.26,gold,F::Mineral,10);
    r.rock(xyz(x-2.16,5.50,z),xyz(.025,.15,.15),coal,10);
}
void window(Recipe &r,double x,double y,double z,bool side) {
    r.box(xyz(x,y,z),side?xyz(.05,1.35,1.10):xyz(1.1,1.35,.05),V{.43f,.58f,.61f},F::Plain,true,A::Wood).opacity=.26f;
    for(double d:{-.62,.62})r.box(side?xyz(x,y,z+d):xyz(x+d,y,z),xyz(.12,1.65,.12),gold);
    for(double d:{-.77,.77})r.box(xyz(x,y+d,z),side?xyz(.12,.13,1.35):xyz(1.35,.13,.12),gold);
    r.box(xyz(x,y,z),side?xyz(.11,1.50,.10):xyz(.10,1.50,.11),ivory);
}
}
void author_alliance_ship(Catalog &catalog) {
    if (!landscape_authoring()) return;
    Recipe r("cutter");constexpr double deck=4.51;
    // Independent procedural loft. Source front is -localX; native art front +Z.
    constexpr std::array<std::array<double,2>,6> stations{{{-13.8,4.8},{-10.,6.8},{-4.,8.0},{6.,7.3},{15.,5.8},{20.,1.9}}};
    constexpr std::array<std::array<double,2>,5> bands{{{-6.85,.32},{-4.6,.62},{-2.8,.87},{.0,1.0},{3.95,1.0}}};
    for(unsigned j=0;j+1<bands.size();++j)for(unsigned i=0;i+1<stations.size();++i)for(double s:{-1.,1.}) {
        const auto a=xyz(s*stations[i][1]*bands[j][1],bands[j][0],stations[i][0]);
        const auto b=xyz(s*stations[i+1][1]*bands[j][1],bands[j][0],stations[i+1][0]);
        const auto c=xyz(s*stations[i+1][1]*bands[j+1][1],bands[j+1][0],stations[i+1][0]);
        const auto d=xyz(s*stations[i][1]*bands[j+1][1],bands[j+1][0],stations[i][0]);
        r.triangle(a,b,c,j%2?ivory:hull_color,F::Plain);r.triangle(a,c,d,j%2?ivory:hull_color,F::Plain);
        r.beam(d,c,j==3?.16:.10,j==3?gold:ivory,F::Mineral);
        if(j==2) {
            const double z=(stations[i][0]+stations[i+1][0])*.5,x=s*(stations[i][1]+stations[i+1][1])*.506;
            r.rock(xyz(x,-1.35,z),xyz(.09,.60,.72),gold,10);
            r.rock(xyz(x+s*.07,-1.35,z),xyz(.04,.43,.54),coal,10);
        }
    }
    r.box(xyz(0,-2.1,-13.5),xyz(9.4,7.8,.45),hull_color,F::Plain);
    // Supported deck strips follow the tapered plan rather than one rectangle.
    r.slab(0,deck,.75,14.4,10.5,.30,oak,F::Boards,A::Bridge);
    r.slab(0,deck,10.,12.5,8.,.30,oak,F::Boards,A::Bridge);
    r.slab(0,deck,15.5,8.2,3.,.30,oak,F::Boards,A::Bridge);
    r.slab(0,deck,18.5,3.8,3.,.30,oak,F::Boards,A::Bridge);
    for(unsigned i=2;i+1<stations.size();++i) {
        const auto a=stations[i],b=stations[i+1];
        r.triangle(xyz(-a[1],deck,a[0]),xyz(b[1],deck,b[0]),xyz(-b[1],deck,b[0]),oak,F::Boards);
        r.triangle(xyz(-a[1],deck,a[0]),xyz(a[1],deck,a[0]),xyz(b[1],deck,b[0]),oak,F::Boards);
    }
    r.slab(0,deck,-11.75,21.5,2.50,.30,oak,F::Boards,A::Bridge);
    for(double side:{-1.,1.})r.slab(side*5.55,deck,-7.50,3.75,6.,.30,oak,F::Boards,A::Bridge);
    // Actual aft cockpit room, with a lowered floor and an open front door.
    r.slab(0,4.15,-7.50,6.85,6.0,.18,oak,F::Boards,A::Wood);
    for(double side:{-1.,1.}) {
        for(double y:{5.05,8.0})r.wall(xyz(side*3.55,y,-7.5),xyz(.28,y<6?1.8:1.28,6.25),ivory,F::Plain,A::Wood);
        for(const auto interval:{std::array{-10.6,-9.2},std::array{-8.0,-6.9},std::array{-5.7,-4.3}})
            r.wall(xyz(side*3.55,6.65,(interval[0]+interval[1])*.5),xyz(.28,1.40,interval[1]-interval[0]),ivory,F::Plain,A::Wood);
        r.wall(xyz(side*2.45,6.4,-4.45),xyz(2.10,4.45,.28),ivory,F::Plain,A::Wood);
        for(double z:{-8.6,-6.3})window(r,side*3.55,6.65,z,true);
        r.ramp(side*5.15,1.65,-3.0,deck,-10.0,8.8,oak);
        r.slab(side*5.15,8.8,-11.2,2.0,2.6,.25,oak,F::Boards,A::Wood);
        for(unsigned i=1;i+1<stations.size();++i) {
            const auto a=stations[i],b=stations[i+1];
            for(double y:{deck+.20,deck+1.12})r.beam(xyz(side*a[1],y,a[0]),xyz(side*b[1],y,b[0]),.085,y<5?ivory:gold);
            r.cone(xyz(side*a[1],deck+.05,a[0]),.16,1.30,.10,gold,7);
        }
        r.rail(xyz(side*10.65,deck+.5,-11.75),xyz(.2,1.,2.5),ivory);
        r.beam(xyz(side*10.65,deck+1.,-13.),xyz(side*4.,8.8,-10.5),.085,gold);
        r.triangle(xyz(side*10.75,deck,-11.4),xyz(side*8.2,deck-1.5,-12.4),xyz(side*6.6,deck,-11.4),ivory,F::Mineral);
    }
    for(double y:{5.05,8.0})r.wall(xyz(0,y,-10.55),xyz(7.4,y<6?1.8:1.28,.28),ivory,F::Plain,A::Wood);
    for(const auto interval:{std::array{-3.7,-3.1},std::array{-1.9,-.6},std::array{.6,1.9},std::array{3.1,3.7}})
        r.wall(xyz((interval[0]+interval[1])*.5,6.65,-10.55),xyz(interval[1]-interval[0],1.40,.28),ivory,F::Plain,A::Wood);
    r.wall(xyz(0,8.07,-4.45),xyz(2.8,1.10,.28),ivory,F::Plain,A::Wood);
    r.ramp(0,2.55,-3.55,deck,-4.90,4.15,oak);
    r.slab(0,8.80,-7.6,7.80,7.25,.16,ivory,F::Plain,A::Wood);
    // Include the actual Y4.15 floor. The former .075 local gap became larger
    // than the full-size person's enclosure probe after absolute rescaling.
    r.room(xyz(0,6.30,-7.50),xyz(6.65,4.35,5.65));
    for(double x:{-2.5,0.,2.5})window(r,x,6.65,-10.55,false);
    for(double y:{4.5,5.9,7.4,8.65}) {
        r.box(xyz(0,y,-10.77),xyz(7.8,.14,.18),gold,F::Mineral);
        for(double side:{-1.,1.})r.box(xyz(side*3.72,y,-7.5),xyz(.16,.14,6.35),gold,F::Mineral);
    }
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*3.8,9.25,-8.5),xyz(.16,.9,5.2),gold,F::Boards,A::Rail);
        r.wall(xyz(side*2.65,4.63,-8.6),xyz(1.0,.92,1.1),oak,F::Boards,A::Furniture);
        r.box(xyz(side*2.65,5.13,-8.6),xyz(1.15,.12,1.25),gold,F::Boards);
        r.light(xyz(side*2.90,7.55,-9.95),amber,5.f);
        r.beam(xyz(side*3.7,7.9,-5.),xyz(side*6.8,6.8,1.),.07,gold);
        // Side lifeboats and their davits, not a large central sail.
        r.rock(xyz(side*6.6,5.5,-1.8),xyz(1.05,.60,2.25),ivory,8);
        r.rock(xyz(side*6.6,5.77,-1.8),xyz(.72,.25,1.75),oak,8);
        for(double z:{-3.2,-.4})r.beam(xyz(side*5.1,6.5,z),xyz(side*7.8,6.5,z),.12,gold);
        for(double z:{-10.,7.0}) {
            r.beam(xyz(side*5.,-1.,z),xyz(side*8.65,-1.5,z),.35,ivory);
            r.rock(xyz(side*8.65,-1.5,z),xyz(2.25,.20,2.25),coal,12);
            r.rock(xyz(side*8.65,-1.30,z),xyz(.35,.22,.35),gold,10);
            for(unsigned i=0;i<4;++i){const double a=i*std::numbers::pi/2.;r.triangle(xyz(side*8.65,-1.25,z),xyz(side*8.65+std::cos(a)*2.1,-1.25,z+std::sin(a)*2.1),xyz(side*8.65+std::cos(a+.55)*1.4,-1.25,z+std::sin(a+.55)*1.4),ivory,F::Mineral);}
        }
    }
    for(double z:{-1.,8.,17.})gun(r,z); // Two other stations remain native actors.
    r.wall(xyz(0,4.63,2.0),xyz(2.7,.24,3.7),gold,F::Boards,A::Rail);
    r.box(xyz(0,4.79,2.0),xyz(2.3,.08,3.3),ivory,F::Boards);
    r.cone(xyz(0,8.8,-8.8),.30,.85,.22,gold,10);
    for(unsigned i=0;i<8;++i){const double a=i*std::numbers::pi/4.;r.beam(xyz(0,9.4,-8.8),xyz(std::sin(a)*.55,9.4+std::cos(a)*.55,-8.8),.045,oak);}
    r.cone(xyz(0,4.51,18.5),.16,5.5,.045,gold,8);
    r.triangle(xyz(0,9.95,18.5),xyz(2.2,9.45,18.5),xyz(0,8.0,18.5),blue,F::Weave);
    r.beam(xyz(0,4.15,-9.3),xyz(0,5.15,-9.55),.14,oak,F::Boards);
    for(unsigned i=0;i<10;++i) {
        const double a=i*std::numbers::pi/5.,b=(i+1)*std::numbers::pi/5.;
        r.beam(xyz(std::sin(a)*.45,5.4+std::cos(a)*.45,-9.65),xyz(std::sin(b)*.45,5.4+std::cos(b)*.45,-9.65),.055,oak);
        if(i%2==0)r.beam(xyz(0,5.4,-9.65),xyz(std::sin(a)*.60,5.4+std::cos(a)*.60,-9.65),.045,gold);
    }
    r.route({0,deck,-1.8});r.route({0,4.15,-6.0});r.route({0,8.8,-8.0});r.put(catalog);
    Recipe bow("alliance_ship_bow");
    for(double side:{-1.,1.}) {
        bow.triangle(xyz(side*1.9,3.95,0),xyz(0,5.2,4.28),xyz(0,-4.8,1.0),ivory,F::Plain);
        bow.triangle(xyz(side*1.9,deck,0),xyz(0,deck,4.28),xyz(0,deck,0),oak,F::Boards);
        bow.beam(xyz(side*1.9,4.5,0),xyz(0,5.2,4.28),.18,gold);
        bow.triangle(xyz(side*.45,4.8,-3.4),xyz(side*2.1,8.7,-1.2),xyz(side*.65,7.4,3.6),ivory,F::Mineral);
        bow.beam(xyz(side*2.1,8.7,-1.2),xyz(side*.65,7.4,3.6),.085,gold);
    }
    bow.beam(xyz(0,2.0,2.),xyz(0,6.5,4.0),.20,gold);bow.put(catalog);
}
}
