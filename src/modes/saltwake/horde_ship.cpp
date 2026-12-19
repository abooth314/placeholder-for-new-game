#include "modes/saltwake/ship_art.hpp"
#include "modes/saltwake/recipe.hpp"
#include <numbers>

namespace curved::saltwake {
void author_horde_ship(Catalog &catalog) {
    if (!landscape_authoring()) return;
    Recipe r("horde_gunship");constexpr double deck=7.55,pi=std::numbers::pi;
    const V iron{.26f,.28f,.28f},wood{.34f,.23f,.16f},red{.48f,.15f,.10f},trim{.62f,.60f,.49f};
    // Loft only the hull sides, leaving the measured lower aft floor open.
    constexpr std::array<std::array<double,3>,7> hull{{{-18.,2.7,1.2},{-13.5,4.5,.02},{-7.,5.5,.02},
        {0.,7.4,.02},{8.,6.2,.7},{15.5,4.0,3.0},{18.,1.0,5.0}}};
    for(unsigned i=0;i+1<hull.size();++i)for(double side:{-1.,1.})for(unsigned band=0;band<3;++band) {
        const auto point=[&](unsigned station,unsigned ring) {
            constexpr std::array factor{.30,.68,.90,1.};const auto p=hull[station];
            return xyz(side*p[1]*factor[ring],std::lerp(p[2],horde_deck_at(p[0])-.20,ring/3.),p[0]);
        };
        const auto a=point(i,band),b=point(i+1,band),c=point(i+1,band+1),d=point(i,band+1);
        r.triangle(a,b,c,band%2?iron:V{.31f,.33f,.32f},F::Mineral);r.triangle(a,c,d,band%2?iron:V{.31f,.33f,.32f},F::Mineral);
    }
    r.slab(0,deck,5.7,15.,20.4,.35,wood,F::Boards,A::Bridge);
    r.slab(0,deck,16.9,8.8,2.2,.35,wood,F::Boards,A::Bridge);
    r.slab(0,horde_crew_floor,-11.4,9.0,10.8,.30,wood,F::Boards,A::Wood);
    r.ramp(0,6.0,-4.5,deck,-8.,horde_crew_floor,wood);
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*7.3,deck+.55,5.7),xyz(.22,1.1,20.4),iron,F::Boards,A::Rail);
        for(double z:{-12.,-6.,0.,6.,12.}) {
            r.beam(xyz(side*6.4,2.5,z),xyz(side*7.7,8.6,z),.16,trim);
            r.beam(xyz(side*7.3,deck+.8,z),xyz(side*8.2,deck+2.,z+.3),.16,trim);
            r.beam(xyz(side*4.5,8.,z),xyz(side*11.3,18.4,z),.18,iron);
            r.beam(xyz(side*4.0,8.3,z+1.2),xyz(side*11.3,19.5,z-1.2),.055,wood);
        }
        for(double z:{-13.,-8.,-3.,2.,7.,12.}) {
            const double spread=std::abs(z)<9?10.2:8.7;
            r.triangle(xyz(side*6.0,5.6,z-1.1),xyz(side*spread,6.7,z+.2),xyz(side*6.8,8.1,z+1.3),trim,F::Mineral);
            r.triangle(xyz(side*6.2,4.7,z-.9),xyz(side*spread,6.7,z+.2),xyz(side*6.0,5.6,z-1.1),iron,F::Mineral);
        }
        for(double y:{2.4,5.6})r.beam(xyz(side*5.8,y,-13.2),xyz(side*6.4,y,12.0),.16,trim,F::Mineral);
    }
    // Source floor near Z30.095 and roof near Z42 enclose a lower aft crew
    // area. Zero visibility portals did not establish an open high bridge.
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*3.12,horde_crew_floor+.55,-11.75),xyz(.25,1.1,6.2),iron,F::Boards,A::Wood);
        for(double z:{-14.8,-8.7})r.wall(xyz(side*3.12,7.95,z),xyz(.28,2.65,.28),wood,F::Boards,A::Wood);
        r.beam(xyz(side*3.12,9.05,-14.8),xyz(side*3.12,9.05,-8.7),.12,trim);
    }
    r.wall(xyz(0,7.93,-14.85),xyz(6.5,2.62,.28),iron,F::Boards,A::Wood);
    r.slab(0,9.25,-11.75,6.75,6.65,.20,red,F::Boards,A::Wood);
    r.room(xyz(0,7.85,-11.7),xyz(5.9,2.4,5.9));
    r.rock(xyz(0,4.15,-17.95),xyz(2.9,2.9,.18),coal,12);
    r.rock(xyz(0,4.15,-18.10),xyz(.8,.8,.08),copper,10);
    for(unsigned i=0;i<6;++i){const double a=i*2*pi/6.;r.triangle(xyz(0,4.15,-18.14),xyz(std::sin(a)*2.7,4.15+std::cos(a)*2.7,-18.14),xyz(std::sin(a+.45)*2.,4.15+std::cos(a+.45)*2.,-18.14),trim,F::Mineral);}
    for(double z:{-1.,8.,17.}) {
        r.cone(xyz(-5.9,deck,z),.45,.40,.32,iron,8);
        r.beam(xyz(-5.9,deck+.7,z),xyz(-8.0,deck+.95,z),.23,iron,F::Mineral,10);
        r.beam(xyz(-7.7,deck+.92,z),xyz(-8.1,deck+.97,z),.31,trim,F::Mineral,10);
    }
    r.box(xyz(0,deck+.22,6.),xyz(2.7,.25,2.2),iron,F::Boards);
    r.cone(xyz(0,deck,13.5),.14,5.8,.04,iron,7);
    r.triangle(xyz(0,13.,13.5),xyz(2.4,12.7,13.5),xyz(0,10.,13.5),red,F::Weave);
    r.route({0,deck,-1.8});r.route({0,deck,12.});r.route({0,horde_crew_floor,-10.});r.put(catalog);
    Recipe bow("horde_ship_bow");
    for(double side:{-1.,1.}) {
        bow.triangle(xyz(side*4.4,7.4,-2.1),xyz(0,9.2,3.78),xyz(0,1.0,-1.),iron,F::Mineral);
        bow.triangle(xyz(side*4.4,deck,-2.1),xyz(0,deck,3.78),xyz(0,deck,-2.1),wood,F::Boards);
        bow.beam(xyz(side*3.,8.,-1.),xyz(side*1.3,10.3,3.),.22,trim);
        bow.triangle(xyz(side*2.0,7.8,.3),xyz(side*3.9,11.3,2.),xyz(side*.7,9.,3.6),trim,F::Mineral);
    }
    bow.beam(xyz(0,7.,1.2),xyz(0,11.7,3.4),.22,iron);bow.put(catalog);
    Recipe balloon("horde_ship_balloon");
    auto &envelope=balloon.part(Primitive::Ellipsoid,xyz(0,.7,0),xyz(5.9,5.7,19.0),V{.43f,.23f,.15f},F::Weave);
    envelope.sides=16;envelope.latitude_bands=8;
    for(double z:{-14.,-7.,0.,7.,14.}) {
        const double scale=std::sqrt(1.-z*z/(19.*19.));
        for(unsigned i=0;i<12;++i) {
            const double a=i*2*pi/12.,b=(i+1)*2*pi/12.;
            balloon.beam(xyz(std::sin(a)*5.94*scale,.7+std::cos(a)*5.74*scale,z),xyz(std::sin(b)*5.94*scale,.7+std::cos(b)*5.74*scale,z),.08,iron);
        }
    }
    for(unsigned i=0;i<8;++i) {
        const double a=i*pi/4.;
        for(double z:{-18.,-12.,-6.,0.,6.,12.}) {
            const double next=z+6.,u=std::sqrt(1.-z*z/(19.*19.)),v=std::sqrt(1.-next*next/(19.*19.));
            balloon.beam(xyz(std::sin(a)*5.93*u,.7+std::cos(a)*5.73*u,z),xyz(std::sin(a)*5.93*v,.7+std::cos(a)*5.73*v,next),.035,trim);
        }
        for(double end:{-1.,1.}) {
            balloon.triangle(xyz(std::sin(a)*3.6,.7+std::cos(a)*3.4,end*14.),
                xyz(std::sin(a)*1.3,.7+std::cos(a)*1.3,end*19.8),
                xyz(std::sin(a+.22)*5.2,.7+std::cos(a+.22)*5.0,end*13.2),trim,F::Mineral);
        }
    }
    for(double z:{-18.,18.})balloon.beam(xyz(0,.7,z),xyz(0,.7,z+(z<0?-1.7:1.7)),.20,trim);
    for(double side:{-1.,1.})balloon.triangle(xyz(side*5.7,.7,-.8),xyz(side*6.85,1.7,0),xyz(side*5.7,.7,.8),trim,F::Mineral);
    balloon.cone(xyz(0,6.35,0),.20,.85,.015,trim,6);balloon.put(catalog);
}
}
