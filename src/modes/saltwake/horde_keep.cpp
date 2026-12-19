#include "modes/saltwake/fort_recipes.hpp"
#include "modes/saltwake/recipe.hpp"
#include <cmath>
#include <numbers>

namespace curved::saltwake {
namespace {
void doorway(Recipe &r,double z,double bottom,double top,double span,double opening,V stone) {
    const double side=(span-opening)*.5;
    for(double sign:{-1.,1.})r.wall(xyz(sign*(opening*.5+side*.5),(bottom+top)*.5,z),xyz(side,top-bottom,.40),stone);
    r.wall(xyz(0,top-.35,z),xyz(opening,.7,.40),stone);
}
}
void author_horde_headquarters(Catalog &catalog) {
    if (!landscape_authoring()) return;
    constexpr double pi=std::numbers::pi,low=.65,hall=4.84,ceiling=18.97;
    const V stone{.30f,.33f,.34f},iron{.22f,.25f,.25f},red{.48f,.12f,.08f},trim{.56f,.53f,.43f};
    Recipe r("cinder_works");
    // Two long lower barracks rooms, then the separate circular upper hall.
    r.slab(0,low,-3.10,13.65,7.60,.20,stone);
    r.slab(0,low,4.45,13.55,7.80,.20,stone);
    for(double side:{-1.,1.})r.wall(xyz(side*6.88,2.60,.65),xyz(.40,4.25,15.50),stone);
    r.wall(xyz(0,2.60,-6.98),xyz(14.15,4.25,.40),stone);
    doorway(r,8.40,low,4.72,13.90,2.35,stone);
    doorway(r,.60,low,3.85,13.65,6.30,stone);
    r.room(xyz(0,2.65,-3.10),xyz(13.10,3.95,7.20));
    r.room(xyz(0,2.65,4.50),xyz(13.00,3.95,7.15));
    r.slab(0,.10,10.5,4.0,4.10,.25,stone);
    r.ramp(0,2.35,12.65,.10,8.35,low,stone,F::Setts);
    r.slab(0,.25,-8.5,14.8,3.30,.30,stone);
    // The source lower hall has two side-by-side approaches to a shared
    // landing, then one central return through the upper-floor hatch.
    r.ramp(-1.58,1.35,1.0,low,-4.10,2.745,oak);
    r.ramp(1.324,1.35,1.0,low,-4.10,2.745,oak);
    r.slab(-.075,2.745,-4.625,4.40,1.05,.16,oak,F::Boards,A::Wood);
    r.ramp(-.128,1.35,-4.10,2.745,1.00,hall,oak);
    r.slab(-.128,hall,1.45,1.74,.90,.18,oak,F::Boards,A::Wood);
    r.route({-1.58,low,1.0});r.route({-1.58,2.745,-4.1});
    r.route({1.324,low,1.0});r.route({1.324,2.745,-4.1});r.route({.60,2.745,-4.45});
    r.route({-.128,2.745,-4.1});r.route({-.128,hall,1.0});
    // An inscribed strip recipe supplies a round floor and matching indoor
    // volumes without filling the room with a solid cylinder.
    constexpr double radius=5.65;
    for(int row=-5;row<=5;++row) {
        const double z=1.0+row;
        const double far=std::abs(double(row))+.5;
        const double half=std::sqrt(std::max(0.,radius*radius-far*far));
        if(half<.2)continue;
        // Close the rectangular lower barracks outside the round upper hall.
        // These are its low exterior roofs, not additional upper indoor space.
        for(double side:{-1.,1.})r.slab(side*(6.90+half)*.5,hall,z,6.90-half,1.01,.14,stone);
        if(z+.5>-4.15&&z-.5<1.05) {
            const double left=-.92,right=.67;
            if(half>-left)r.slab((-half+left)*.5,hall,z,half+left,1.01,.14,oak,F::Boards,A::Wood);
            if(half>right)r.slab((right+half)*.5,hall,z,half-right,1.01,.14,oak,F::Boards,A::Wood);
        } else r.slab(0,hall,z,2*half,1.01,.14,oak,F::Boards,A::Wood);
        r.slab(0,ceiling,z,2*half,1.01,.25,iron,F::Boards,A::Wood);
        r.room(xyz(0,(hall+ceiling)*.5,z),xyz(2*half-.1,ceiling-hall-.1,.99));
    }
    r.slab(0,hall,-5.75,13.8,2.50,.14,stone);
    r.slab(0,hall,7.50,13.8,2.00,.14,stone);
    r.route({0,hall,4.7});r.route({3.5,hall,1.0});r.route({-3.5,hall,1.0});
    // Lower square shell and corner shelters support the tall drum visually.
    for(double side:{-1.,1.})for(double end:{-1.,1.}) {
        const double x=side*6.65,z=end<0?-6.5:7.1;
        r.wall(xyz(x,3.8,z),xyz(2.45,6.2,2.45),stone);
        r.roof(xyz(x,6.8,z),xyz(5.10,2.15,5.10),red,iron);
        r.beam(xyz(x,5.3,z),xyz(x+side*1.4,8.5,z+end*.8),.22,trim);
    }
    for(double y:{1.0,4.5,6.1}) {
        for(double side:{-1.,1.})r.box(xyz(side*6.95,y,.6),xyz(.35,.32,15.9),iron,F::Setts);
    }
    Recipe crown("horde_crown");
    const auto cv=[](double x,double y,double z){return xyz(x,y-16.,z);};
    // Circular, flared crown and long outward horn ribs, as distinct from
    // the former gabled four-turret silhouette.
    crown.cone(cv(0,18.8,1.0),7.35,3.75,3.0,red,16,F::Mineral);
    crown.cone(cv(0,18.55,1.0),7.75,.45,7.75,iron,16,F::Mineral);
    for(unsigned i=0;i<12;++i) {
        const double angle=i*2*pi/12.;const double sine=std::sin(angle),cosine=std::cos(angle);
        const double high=i%3==0?25.9:23.7;
        crown.beam(cv(sine*6.0,17.4,1.+cosine*6.0),cv(sine*8.9,high,1.+cosine*8.9),.32,iron,F::Mineral,7);
        crown.triangle(cv(sine*7.1,19.8,1.+cosine*7.1),cv(sine*8.9,high,1.+cosine*8.9),
            cv(sine*8.0+cosine*.45,21.0,1.+cosine*8.0-sine*.45),trim,F::Mineral);
    }
    crown.cone(cv(0,19.9,1.0),.32,6.35,.015,iron,7);
    crown.put(catalog);
    // Tall red panels and heavy ring braces preserve the drum's vertical scale.
    for(unsigned i=0;i<12;++i) {
        const double angle=i*2*pi/12.;const double sine=std::sin(angle),cosine=std::cos(angle);
        r.beam(xyz(sine*5.9,4.7,1.+cosine*5.9),xyz(sine*5.9,18.8,1.+cosine*5.9),.23,trim,F::Mineral);
        const auto left=xyz(sine*5.76-cosine*.55,15.6,1.+cosine*5.76+sine*.55);
        const auto right=xyz(sine*5.76+cosine*.55,15.6,1.+cosine*5.76-sine*.55);
        const auto tip=xyz(sine*5.77,9.5,1.+cosine*5.77);
        r.triangle(left,right,tip,red,F::Weave);
    }
    // Bunks, suspended hammocks, the tusked map table and throne are separate
    // source-positioned procedural furnishings, rather than large solid boxes.
    r.put(catalog);
    Recipe panel("horde_drum_panel");
    panel.wall(xyz(0,(hall+ceiling)*.5,0),xyz(3.02,ceiling-hall,.42),stone);
    for(double y:{6.3,11.5,17.6})panel.box(xyz(0,y,-.23),xyz(3.15,.35,.18),iron,F::Setts);
    panel.box(xyz(0,13.3,-.25),xyz(1.00,2.10,.08),coal);
    panel.box(xyz(0,13.3,-.31),xyz(.12,2.18,.12),trim);
    panel.put(catalog);
}
} // namespace curved::saltwake
