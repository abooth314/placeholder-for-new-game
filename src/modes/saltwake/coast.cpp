#include "modes/saltwake/coast.hpp"
#include "modes/saltwake/recipe.hpp"

namespace curved::saltwake {
namespace {
void bunk(Recipe &r,double x,double floor,double z) {
    r.wall(xyz(x,floor+.24,z),xyz(.90,.42,1.65),oak,F::Boards,A::Furniture);
    r.box(xyz(x,floor+.48,z),xyz(.88,.12,1.60),linen,F::Weave);
    r.box(xyz(x,floor+.60,z-.55),xyz(.60,.13,.35),cream,F::Weave);
}
void barred_window(Recipe &r,double x,double y,double z) {
    r.box(xyz(x,y,z),xyz(.025,.70,.95),coal);
    for(double offset:{-.32,0.,.32})r.box(xyz(x*1.01,y,z+offset),xyz(.08,.78,.06),slate);
}
void longhouse(Catalog &catalog) {
    Recipe r("prison_longhouse");
    constexpr double floor=.375,ceiling=2.55;
    r.slab(0,floor,0,4.65,8.65,.20,oak,F::Boards,A::Wood);
    for(double side:{-1.,1.}) {
        const double entrance=side>0?-2.93:2.67;
        const double a=entrance-.75,b=entrance+.75;
        r.wall(xyz(side*2.35,(floor+ceiling)*.5,(-4.45+a)*.5),xyz(.28,ceiling-floor,a+4.45),oak,F::Boards,A::Wood);
        r.wall(xyz(side*2.35,(floor+ceiling)*.5,(b+4.45)*.5),xyz(.28,ceiling-floor,4.45-b),oak,F::Boards,A::Wood);
        r.wall(xyz(side*2.35,2.48,entrance),xyz(.28,.14,1.5),oak,F::Boards,A::Wood);
        for(unsigned i=0;i<3;++i)r.slab(side*(3.25-.30*i),.125*(i+1),entrance,.65,1.5,.16,slate);
        barred_window(r,side*2.51,1.9,side>0?1.8:-1.8);
        r.beam(xyz(side*2.65,.05,-4.4),xyz(side*2.35,2.9,-4.4),.12,slate);
        r.beam(xyz(side*2.65,.05,4.4),xyz(side*2.35,2.9,4.4),.12,slate);
        for(double z:side>0?std::array{.15,2.7}:std::array{-2.4,.15})bunk(r,side*1.65,floor,z);
    }
    for(double z:{-4.40,4.40})r.wall(xyz(0,(floor+ceiling)*.5,z),xyz(4.65,ceiling-floor,.22),oak,F::Boards,A::Wood);
    r.roof(xyz(0,ceiling,0),xyz(5.68,.60,9.0),slate,oak);
    r.room(xyz(0,1.65,0),xyz(4.30,2.50,8.35));
    r.route({0,floor,-3.8});r.route({0,floor,3.8});
    r.light(xyz(0,2.65,-2.5),amber,4.f);r.put(catalog);
}
void headquarters(Catalog &catalog) {
    Recipe r("prison_headquarters");
    constexpr double low=.34,west=.65,upper=2.90;
    const V wood{.40f,.33f,.23f};
    r.slab(1.8,low,0,3.9,8.30,.18,wood,F::Boards,A::Wood);
    r.slab(-1.8,west,0,3.35,6.40,.18,wood,F::Boards,A::Wood);
    for(double x:{-3.48,3.90})r.wall(xyz(x,1.72,0),xyz(.24,2.85,8.60),wood,F::Boards,A::Wood);
    // The upper west room follows the source plan. A stair opening leaves the
    // lower storey usable; its height is minimally adapted for the native body.
    // Overlap the stair edge while leaving lower-flight headroom clear.
    r.slab(-.20,upper,0,3.50,6.40,.18,wood,F::Boards,A::Wood);
    // Leave enough headroom for a full-height body climbing the lower flight.
    r.slab(-2.58,upper,2.90,1.65,.60,.18,wood,F::Boards,A::Wood);
    r.ramp(-2.58,1.45,2.0,west,-2.5,upper,wood);
    r.slab(-2.58,upper,-2.85,1.65,.70,.18,wood,F::Boards,A::Wood);
    r.wall(xyz(-3.48,4.15,0),xyz(.24,2.50,6.70),wood,F::Boards,A::Wood);
    r.wall(xyz(1.25,4.15,0),xyz(.24,2.50,6.70),wood,F::Boards,A::Wood);
    for(double z:{-3.32,3.32})r.wall(xyz(-1.1,4.15,z),xyz(4.95,2.50,.24),wood,F::Boards,A::Wood);
    // Lower entrance in the east wing, with a broad internal connection.
    r.wall(xyz(.1,1.65,0),xyz(.22,2.25,1.0),wood,F::Boards,A::Wood);
    for(double z:{-4.20,4.20}) {
        r.wall(xyz(-2.0,1.65,z),xyz(3.0,2.60,.24),wood,F::Boards,A::Wood);
        r.wall(xyz(3.25,1.65,z),xyz(1.30,2.60,.24),wood,F::Boards,A::Wood);
        r.wall(xyz(1.05,2.75,z),xyz(3.0,.40,.24),wood,F::Boards,A::Wood);
    }
    r.ramp(1.2,1.75,5.05,0.,3.85,low,slate,F::Setts);
    r.ramp(-.25,1.3,1.1,low,2.2,west,wood);
    r.roof(xyz(-1.1,5.35,0),xyz(5.3,.62,7.05),slate,wood);
    r.roof(xyz(2.7,2.95,0),xyz(2.8,.65,8.95),slate,wood);
    r.room(xyz(1.95,1.65,0),xyz(3.5,2.5,7.85));
    r.room(xyz(-1.8,1.76,0),xyz(3.15,2.18,6.10));
    r.room(xyz(-1.1,4.10,0),xyz(4.45,2.35,6.10));
    for(double z:{-2.5,.3})bunk(r,3.1,low,z);
    r.wall(xyz(-.1,upper+.45,2.1),xyz(1.3,.85,.75),oak,F::Boards,A::Furniture);
    r.box(xyz(-.1,upper+.92,2.1),xyz(1.45,.12,.90),linen,F::Boards);
    for(double z:{-2.,2.})barred_window(r,-3.63,4.3,z);
    r.light(xyz(.8,2.6,-3.6),amber,4.f);r.light(xyz(-.5,5.,-2.8),amber,4.f);
    r.route({1.2,low,3.8});r.route({-2.58,west,2.0});r.route({-2.58,upper,-2.5});r.route({-.3,upper,-2.5});r.put(catalog);
}
void pits(Catalog &catalog) {
    Recipe r("prison_pit");
    r.slab(0,-2.27,0,2.45,2.45,.20,slate);
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*1.17,-1.,0),xyz(.16,2.60,2.45),slate);
        r.wall(xyz(0,-1.,side*1.17),xyz(2.45,2.60,.16),slate);
        r.box(xyz(side*1.17,.18,0),xyz(.25,.20,2.65),mortar,F::Masonry);
        r.box(xyz(0,.18,side*1.17),xyz(2.65,.20,.25),mortar,F::Masonry);
    }
    for(double x:{-.8,-.4,0.,.4,.8})r.beam(xyz(x,.10,-1.13),xyz(x,.10,1.13),.035,coal);
    r.room(xyz(0,-1.,0),xyz(2.05,2.25,2.05));r.put(catalog);
    Recipe d("prison_drain");
    d.slab(0,-3.48,8.6,1.75,17.4,.18,slate);
    for(double side:{-1.,1.}) {
        d.wall(xyz(side*.94,-2.35,8.8),xyz(.18,2.26,15.9),slate);
        d.wall(xyz(side*1.17,-2.3,0),xyz(.22,2.40,2.55),slate);
        d.box(xyz(side*1.17,-.95,0),xyz(.30,.22,2.8),mortar,F::Masonry);
    }
    d.wall(xyz(0,-2.3,-1.22),xyz(2.5,2.4,.22),slate);
    d.slab(0,-1.18,9.2,2.15,15.5,.20,slate);
    d.room(xyz(0,-2.30,8.6),xyz(1.65,2.15,16.8));
    d.light(xyz(0,-1.65,3.0),patina,4.f);d.route({0,-3.48,0});d.route({0,-3.48,15.8});d.put(catalog);
}
}
void author_coast(Catalog &catalog) {
    if (!landscape_authoring()) return;
    longhouse(catalog);headquarters(catalog);pits(catalog);
    Recipe b("orc_bridge");
    b.slab(0,.08,0,14.35,4.80,.28,oak,F::Boards,A::Bridge);
    for(double z:{-2.3,2.3}) {
        b.rail(xyz(0,.60,z),xyz(14.4,.95,.18),oak);
        for(double x:{-6.8,-3.4,0.,3.4,6.8}) {
            b.wall(xyz(x,-2.8,z),xyz(.40,6.1,.40),oak,F::Boards,A::Wood);
            b.cone(xyz(x,1.07,z),.18,.55,.015,coal,5);
        }
        b.beam(xyz(-6.8,-4.5,z),xyz(6.8,-.2,z),.14,oak);
        b.beam(xyz(6.8,-4.5,z),xyz(-6.8,-.2,z),.14,oak);
    }
    b.route({-6.8,.08,0});b.route({6.8,.08,0});b.put(catalog);
    Recipe radio("radio");
    radio.slab(0,.08,0,3.30,2.80,.18,slate);
    for(double x:{-.9,.9})for(double z:{-.8,.8}) {
        radio.beam(xyz(x,0,z),xyz(x*.2,8.5,z*.2),.07,coal);
        radio.beam(xyz(x,1.5,z),xyz(-x*.5,5.0,z*.5),.04,copper);
    }
    radio.cone(xyz(0,8.3,0),.09,.70,.015,coal,6);
    radio.box(xyz(0,.75,0),xyz(1.1,1.3,1.0),patina,F::Mineral);
    radio.beam(xyz(-1.4,7.0,0),xyz(1.4,7.0,0),.045,coal);radio.put(catalog);
    Recipe lighthouse("fog_siren");
    // Its surveyed source envelope reaches 26.15 m above its placement.
    lighthouse.cone(xyz(0,.10,0),3.70,21.4,1.95,mortar,12,F::Masonry,true);
    for(double y:{4.,9.,14.,19.5})lighthouse.cone(xyz(0,y,0),3.4-y*.062,.35,3.4-y*.062,cream,12);
    for(double y:{5.,10.,15.})lighthouse.box(xyz(0,y,3.42-y*.064),xyz(.55,1.1,.08),coal);
    lighthouse.box(xyz(0,1.1,3.65),xyz(1.10,2.0,.12),oak,F::Boards);
    lighthouse.put(catalog);
    Recipe lantern("fog_lantern");
    lantern.cone(xyz(0,1.3,0),3.20,.65,3.20,slate,12);
    lantern.cone(xyz(0,1.95,0),1.60,2.50,1.60,linen,12,F::Candle);
    for(double x:{-1.,1.})for(double z:{-1.,1.})lantern.beam(xyz(x*1.1,1.9,z*1.1),xyz(x*1.1,4.6,z*1.1),.07,coal);
    lantern.cone(xyz(0,4.45,0),2.75,1.70,.015,slate,12);
    lantern.light(xyz(0,3.1,0),amber,14.f);lantern.put(catalog);
}
} // namespace curved::saltwake
