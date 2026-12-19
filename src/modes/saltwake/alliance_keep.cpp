#include "modes/saltwake/fort_recipes.hpp"
#include "modes/saltwake/recipe.hpp"
#include <cmath>

namespace curved::saltwake {
namespace {
void sconce(Recipe &r,double x,double y,double z) {
    r.box(xyz(x,y,z),xyz(.16,.42,.18),coal);
    r.cone(xyz(x,y+.15,z),.08,.27,.02,amber,6,F::Candle);
    r.light(xyz(x,y+.35,z),amber,4.5f);
}
void window(Recipe &r,double x,double y,double z,double width=.72) {
    r.box(xyz(x,y,z),xyz(width,1.2,.04),coal);
    for(double side:{-1.,1.})r.box(xyz(x+side*(width*.5+.08),y,z+.04),xyz(.16,1.45,.12),cream,F::Masonry);
    r.box(xyz(x,y-.68,z+.04),xyz(width+.3,.15,.2),cream,F::Setts);
    r.triangle(xyz(x-width*.5-.15,y+.6,z+.05),xyz(x+width*.5+.15,y+.6,z+.05),xyz(x,y+.95,z+.05),cream,F::Masonry);
}
}
void author_alliance_headquarters(Catalog &catalog) {
    if (!landscape_authoring()) return;
    Recipe r("pearl_works");
    const V stone{.60f,.61f,.56f},blue{.17f,.29f,.45f};
    constexpr double low=.40,court=.56,war=2.75,walk=5.20;
    // Plan follows the source north/west axes. Heights and the smallest doors
    // receive only the clearance needed by the prototype's 1.9 m capsule.
    r.slab(0,court,.2,8.30,7.80,.18,stone); // Open inner courtyard.
    r.slab(0,court,5.60,3.72,3.40,.18,stone);
    r.slab(0,.04,8.90,3.65,2.90,.24,stone);
    r.ramp(0,1.90,10.65,.04,7.20,court,stone,F::Setts);
    for(double side:{-1.,1.}) {
        // Keep the courtyard-to-lower-hall change a real grade at full size.
        r.ramp_x(2.8,1.0,side*4.10,court,side*4.90,low,stone,F::Setts);
        // Ground rooms below the war room, entered from the two side halls.
        r.slab(side*3.85,low,-5.92,7.40,4.20,.18,stone);
        r.slab(side*5.75,low,-.55,3.30,8.20,.18,stone);
        r.wall(xyz(side*7.72,1.50,-2.30),xyz(.28,2.50,11.55),stone);
        r.wall(xyz(side*3.85,1.50,-8.10),xyz(7.50,2.50,.28),stone);
        r.wall(xyz(side*7.45,1.50,-3.78),xyz(.50,2.50,.25),stone);
        r.wall(xyz(side*2.05,1.50,-3.78),xyz(3.90,2.50,.25),stone);
        r.room(xyz(side*3.87,1.47,-5.93),xyz(7.10,2.10,3.90));
        r.room(xyz(side*5.75,2.65,-.35),xyz(3.1,4.3,8.0));
        r.ramp(side*5.75,2.45,2.15,low,-4.20,war,stone,F::Setts);
        r.slab(side*5.75,war,-5.90,3.20,3.40,.18,stone);
        // End the wall-walk floor at the stair top; an overhanging lip here
        // blocks the capsule before it can finish climbing the outer flight.
        r.slab(side*5.75,walk,-2.35,3.45,10.50,.25,stone);
        // Real door in each side wall of the raised war room.
        r.wall(xyz(side*4.14,4.0,-7.35),xyz(.28,2.50,4.0),stone);
        r.wall(xyz(side*4.14,4.0,-2.95),xyz(.28,2.50,1.10),stone);
        r.wall(xyz(side*4.14,5.06,-4.30),xyz(.28,.38,1.65),stone);
        r.slab(side*4.14,war,-4.30,.80,1.85,.14,stone);
        sconce(r,side*3.85,4.00,-3.35);
        r.route({side*3.25,war,-4.3});
        // Independent furnishings use their retained attachment anchors.
        sconce(r,side*7.48,1.75,-4.55);
        // Two folded front stairwells join the lower halls to the wall walk.
        const double inner=side*4.93,outer=side*6.50;
        r.ramp(inner,1.42,2.90,court,7.90,2.88,stone,F::Setts);
        // Start the landing at the stair's high end so its vertical lip does
        // not obstruct a full-radius body before the last few steps.
        r.slab(side*5.72,2.88,8.25,3.12,.70,.16,stone);
        r.ramp(outer,1.42,7.90,2.88,2.90,walk,stone,F::Setts);
        r.slab(side*5.72,walk,2.35,3.12,1.10,.18,stone);
    }
    r.wall(xyz(0,1.50,-5.92),xyz(.24,2.50,4.20),stone);
    r.slab(0,war,-5.94,8.0,6.80,.14,stone);
    r.wall(xyz(0,4.0,-9.43),xyz(8.55,2.50,.30),stone);
    r.wall(xyz(0,4.0,-2.50),xyz(8.55,2.50,.30),stone);
    r.room(xyz(0,3.95,-5.95),xyz(7.85,2.35,6.55));
    r.roof(xyz(0,5.25,-5.95),xyz(8.80,3.35,7.70),blue,stone);
    r.slab(0,walk,5.35,11.30,2.80,.25,stone);
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*1.98,2.60,5.50),xyz(.30,4.10,3.50),stone);
        // Give the switchback landing enough turning room for the player.
        r.wall(xyz(side*4.95,2.60,9.05),xyz(5.55,4.10,.35),stone);
        r.wall(xyz(side*4.95,5.65,9.05),xyz(5.55,.60,.55),cream);
        sconce(r,side*1.65,2.20,7.35);
    }
    r.wall(xyz(0,4.45,7.45),xyz(3.70,1.40,.35),stone);
    r.route({0,court,8.2});r.route({0,court,.8});
    r.route({0,war,-5.9});r.route({0,walk,5.4});
    // The four corner towers surround the open courtyard; they are not a
    // single large roof over the lower rooms and the court.
    for(double side:{-1.,1.})for(double z:{-5.88,5.60}) {
        const double x=side*5.74;
        for(double edge:{-1.,1.}) {
            if(z>0||edge==side)r.wall(xyz(x+edge*2.70,5.0,z),xyz(.32,8.65,5.65),stone);
            if(z<0) {
                if(edge<0)r.wall(xyz(side*6.40,5.0,z+edge*2.65),xyz(4.00,8.65,.32),stone);
                else {
                    // The side hall passes through the tower's courtyard face.
                    // A full-height panel here would seal the actual room route.
                    r.wall(xyz(side*7.75,5.0,z+2.65),xyz(1.30,8.65,.32),stone);
                    r.wall(xyz(side*6.40,7.23,z+2.65),xyz(4.00,4.20,.32),stone);
                }
            }
        }
        r.roof(xyz(x,9.34,z),xyz(6.10,3.07,6.15),blue,cream);
        r.box(xyz(x,9.18,z),xyz(5.85,.35,5.85),cream,F::Setts);
        window(r,x,7.15,z+(z<0?-2.84:2.84));
    }
    // Tall rear belfry, with open arches under the spire.
    for(double side:{-1.,1.})for(double front:{-1.,1.})
        r.wall(xyz(side*1.48,12.80,-6.15+front*1.55),xyz(.62,15.10,.62),stone);
    for(double y:{6.1,17.7,20.0})r.slab(0,y,-6.15,4.05,4.15,.30,cream);
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*1.73,11.2,-6.15),xyz(.40,10.2,3.30),stone);
        r.wall(xyz(0,11.2,-6.15+side*1.78),xyz(3.30,10.2,.40),stone);
    }
    r.roof(xyz(0,20.0,-6.15),xyz(6.15,4.36,6.25),blue,cream);
    r.cone(xyz(0,19.95,-6.15),.22,4.8,.015,copper,6);
    r.put(catalog);
}
} // namespace curved::saltwake
