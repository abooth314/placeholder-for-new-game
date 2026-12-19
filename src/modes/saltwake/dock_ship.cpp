#include "modes/saltwake/coast.hpp"
#include "modes/saltwake/recipe.hpp"

namespace curved::saltwake {
void author_dock_ship(Catalog &c) {
    if (!landscape_authoring()) return;
    Recipe r("dock_ship");constexpr double deck=4.6,hold=2.204,cabin=2.234;
    // The retained WMO group bounds fix the aft cabin at Z[-10.46,-8.17]
    // and the hold at [-6.14,-1.70], in the existing recentered ship frame.
    // Ceiling underside 4.30 and a side access ramp accommodate the native
    // 1.9 m body; they are recorded access adaptations, not source dimensions.
    r.slab(.25,hold,-3.92,5.52,4.44,.25,oak,F::Boards,A::Wood);
    r.slab(.23,cabin,-7.15,3.87,2.06,.25,oak,F::Boards,A::Wood);
    r.slab(.25,cabin,-9.32,3.62,2.29,.25,oak,F::Boards,A::Wood);
    for(double x:{-2.63,3.07})r.wall(xyz(x,3.23,-3.92),xyz(.18,2.08,4.44),oak,F::Boards,A::Wood);
    for(double x:{-1.65,2.15})r.wall(xyz(x,3.25,-9.32),xyz(.18,2.09,2.47),oak,F::Boards,A::Wood);
    r.wall(xyz(.25,3.25,-10.50),xyz(3.98,2.09,.18),oak,F::Boards,A::Wood);
    // Captain's door remains centered on measured source portal X=.629.
    r.wall(xyz(-.87,3.25,-8.18),xyz(1.37,2.09,.16),oak,F::Boards,A::Wood);
    r.wall(xyz(1.73,3.25,-8.18),xyz(.78,2.09,.16),oak,F::Boards,A::Wood);
    r.wall(xyz(.63,4.23,-8.18),xyz(1.63,.15,.16),oak,F::Boards,A::Wood);
    // Wide hold openings reproduce its fore and aft source portal planes.
    for(double z:{-6.14,-1.70})for(double x:{-2.26,3.07})
        r.wall(xyz(x,3.25,z),xyz(x<0?.55:.18,2.09,.16),oak,F::Boards,A::Wood);
    // Continuous ceiling over the rooms; open hatch above the starboard ramp.
    r.slab(-.95,deck,-4.99,5.0,11.12,.30,oak,F::Boards,A::Wood);
    r.slab(3.38,deck,-4.65,.66,10.1,.30,oak,F::Boards,A::Wood);
    r.slab(.20,deck,-9.40,7.5,2.32,.30,oak,F::Boards,A::Wood);
    r.slab(.20,deck,4.90,7.5,8.1,.30,oak,F::Boards,A::Bridge);
    r.ramp(2.30,1.42,-1.60,hold,-8.12,deck,oak);
    // A level turning pocket clears the lower flight's side before entering
    // the hold. A diagonal shortcut would step sideways off the rising ramp.
    r.slab(1.80,hold,-1.50,2.42,1.0,.25,oak,F::Boards,A::Wood);
    // Overlap the adjacent deck/hatch edges. The former .04 local seam
    // becomes a real unsupported gap at full scale and splits native routes.
    r.slab(2.30,deck,-8.30,1.60,.42,.30,oak,F::Boards,A::Wood);
    for(double z:{-7.7,-6.6,-5.5,-4.4,-3.3,-2.2})
        r.beam(xyz(-2.5,4.27,z),xyz(1.5,4.27,z),.045,coal);
    // A hollow, tapered hull avoids filling the lower rooms with a solid box.
    const std::array<double,6> zs{-10.87,-8.2,-2.,5.,9.,11.80},width{1.75,3.7,3.9,3.5,2.25,0.08};
    for(unsigned i=0;i+1<zs.size();++i)for(double s:{-1.,1.}) {
        const auto a=xyz(s*width[i],deck-.25,zs[i]),b=xyz(s*width[i+1],deck-.25,zs[i+1]);
        const auto d=xyz(s*width[i]*.35,hold-2.65,zs[i]),e=xyz(s*width[i+1]*.35,hold-2.65,zs[i+1]);
        r.triangle(a,b,e,oak,F::Boards);r.triangle(a,e,d,oak,F::Boards);
        r.beam(a,b,.10,coal);
        r.beam(xyz(s*width[i],deck+.55,zs[i]),xyz(s*width[i+1],deck+.55,zs[i+1]),.09,oak);
        r.beam(a,xyz(s*width[i],deck+.55,zs[i]),.07,oak);
    }
    r.triangle(xyz(-2.25,deck,9.),xyz(2.25,deck,9.),xyz(0,deck,11.8),oak,F::Boards);
    constexpr double mast=13.955;
    r.beam(xyz(.2,deck,1.5),xyz(.2,mast,1.5),.18,oak,F::Boards);
    r.beam(xyz(-5.487,mast-1.,1.5),xyz(6.13,mast-1.,1.5),.13,oak,F::Boards);
    r.triangle(xyz(-5.35,mast-1.1,1.5),xyz(5.99,mast-1.1,1.5),xyz(-3.85,mast-5.1,2.),linen);
    for(double s:{-1.,1.})r.beam(xyz(.2,mast,1.5),xyz(s*3.3,deck,7.0),.035,linen);
    r.room(xyz(.25,3.24,-3.92),xyz(5.32,2.04,4.4));
    r.room(xyz(.25,3.25,-9.32),xyz(3.42,2.03,2.19));
    r.room(xyz(.23,3.25,-7.15),xyz(3.60,2.03,2.02));
    r.route({2.3,deck,-8.35});r.route({2.3,hold,-1.4});r.route({1.3,hold,-1.4});r.route({1.0,hold,-2.2});
    r.route({0,hold,-2.2});r.route({.63,cabin,-7.8});r.route({.63,cabin,-8.6});
    r.route({0,deck,6});r.put(c);
}
}
