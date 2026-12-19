#include "modes/saltwake/industry.hpp"
#include "modes/saltwake/recipe.hpp"
#include <cmath>

namespace curved::saltwake {
void author_workshop(Catalog &catalog) {
    if (!landscape_authoring()) return;
    Recipe r("copperworks");const V iron{.24f,.29f,.29f};
    // Upward floor planes in the source interior cluster around Z3.5 and5.5.
    r.slab(.50,.80,1.10,6.80,6.30,.20,slate);
    r.slab(.50,1.20,-1.80,6.80,2.70,.20,slate);
    r.ramp(.50,6.40,-.15,.80,-1.05,1.20,slate,F::Setts);
    r.wall(xyz(4.10,2.8,.50),xyz(.40,4.20,8.05),slate);
    r.wall(xyz(.50,2.8,-3.48),xyz(7.60,4.20,.40),slate);
    r.wall(xyz(.50,2.8,4.48),xyz(7.60,4.20,.40),slate);
    // The client portals locate the large assembly door at local Z .199..2.975
    // and its lintel at Y3.387 in the retained .22 authoring basis. It faces
    // local -X, with a separate smaller personnel door toward the rear.
    for(const auto section:std::array<std::array<double,2>,3>{{{-2.93,1.10},{-.4205,1.239},{3.7275,1.505}}})
        r.wall(xyz(-3.10,2.8,section[0]),xyz(.40,4.20,section[1]),slate);
    r.wall(xyz(-3.10,4.1435,.50),xyz(.40,1.513,8.0),slate);
    r.wall(xyz(-3.10,2.7165,-1.71),xyz(.40,1.341,1.34),slate);
    // Heavy door jambs, a recessed header and a clear central assembly lane.
    for(double z:{.145,3.029})r.box(xyz(-3.34,2.07,z),xyz(.18,2.62,.108),iron,F::Mineral);
    r.box(xyz(-3.34,3.43,1.587),xyz(.20,.13,3.05),copper,F::Mineral);
    r.box(xyz(.22,.804,1.84),xyz(3.8,.008,2.30),iron,F::Mineral);
    for(double z:{.74,2.94})for(unsigned i=0;i<7;++i)
        r.box(xyz(-2.7+i*.67,.812,z),xyz(.32,.012,.09),amber,F::Mineral);
    // Roof-mounted lifting rail and side service equipment stay above/away
    // from the spawn and continuous vehicle exit; these details are procedural.
    r.beam(xyz(-2.6,4.48,1.84),xyz(3.5,4.48,1.84),.11,iron,F::Mineral);
    r.box(xyz(.22,4.35,1.84),xyz(.44,.22,.40),copper,F::Mineral);
    r.beam(xyz(.22,4.24,1.84),xyz(.22,3.65,1.84),.025,coal);
    for(double z:{-2.0,3.7}) {
        r.box(xyz(3.38,1.30,z),xyz(.65,1.0,.76),iron,F::Mineral);
        r.rock(xyz(3.02,1.56,z),xyz(.06,.21,.21),cream,10);
        r.beam(xyz(2.95,1.56,z),xyz(2.95,1.67,z+.08),.025,coal);
    }
    // Battered corner masses and a low metal cornice replace the generic house.
    for(double side:{-1.,1.})for(double end:{-1.,1.}) {
        const double x=side>0?4.65:-3.65,z=end>0?5.90:-5.30;
        r.wall(xyz(x,.65,z),xyz(2.25,2.20,2.35),iron);
        r.wall(xyz(x,2.25,z),xyz(1.65,2.50,1.75),slate);
        r.wall(xyz(x,4.20,z),xyz(1.20,1.35,1.35),iron);
        r.box(xyz(x,4.90,z),xyz(2.30,.55,2.40),copper,F::Setts);
    }
    r.slab(.50,4.98,.50,8.5,9.2,.35,iron,F::Setts);
    r.box(xyz(.50,5.30,.50),xyz(10.8,.45,11.5),copper,F::Mineral);
    for(double side:{-1.,1.}) {
        r.beam(xyz(side*4.6,5.35,-4.8),xyz(side*4.6,5.35,5.9),.22,iron,F::Mineral);
        r.box(xyz(side>0?4.36:-3.36,2.9,2.0),xyz(.06,1.55,1.45),coal);
        r.box(xyz(side>0?4.41:-3.41,2.9,2.0),xyz(.10,1.60,.12),copper);
    }
    // Flared casting funnel, exhaust and roof machinery follow the measured
    // 13.17 m exterior envelope; they are not a pair of house chimneys.
    r.cone(xyz(.65,5.45,-.45),1.35,3.50,1.65,iron,8,F::Mineral);
    r.cone(xyz(.65,8.95,-.45),1.65,2.10,2.55,copper,8,F::Mineral);
    r.cone(xyz(.65,11.05,-.45),2.55,.35,2.55,iron,8,F::Mineral);
    r.cone(xyz(.65,11.42,-.45),2.1,.05,2.1,coal,8);
    r.cone(xyz(-2.25,5.45,-2.1),.50,7.1,.40,coal,8,F::Mineral);
    r.cone(xyz(-2.25,12.55,-2.1),.70,.45,.25,copper,8);
    for(double z:{-2.5,2.8})r.rock(xyz(2.5,6.1,z),xyz(1.1,1.1,.32),copper,10);
    r.beam(xyz(1.9,6.1,-2.5),xyz(1.9,6.1,2.8),.24,iron,F::Mineral);
    for(double z:{-1.0,1.0,3.0}) {
        r.beam(xyz(4.8,1.7,z),xyz(6.5,2.6,z),.24,iron,F::Mineral);
        r.rock(xyz(6.35,2.6,z),xyz(.40,.40,.20),copper,8);
    }
    r.room(xyz(.50,2.82,.50),xyz(6.45,3.98,7.45));
    r.light(xyz(3.75,3.70,-2.80),amber,5.5f);
    r.light(xyz(-2.7,3.30,3.60),amber,5.5f);
    r.route({-2.8,.80,1.5});r.route({.5,.80,2.2});r.route({.5,1.20,-1.8});r.put(catalog);
}
void author_hangar(Catalog &catalog) {
    if (!landscape_authoring()) return;
    Recipe r("kite_mast");
    constexpr std::array<std::array<double,2>,9> arch{{{-15.0,.3},{-12.,3.7},{-8.,6.5},{-4.,8.0},{0.,8.5},
        {4.,8.0},{8.,6.5},{12.,3.7},{15.,.3}}};
    constexpr double back=-14.5,front=12.7;
    const V metal{.28f,.40f,.40f},rib{.46f,.32f,.20f};
    for(unsigned i=0;i+1<arch.size();++i) {
        const auto a=arch[i],b=arch[i+1];
        auto &sheet=r.box(xyz((a[0]+b[0])*.5,(a[1]+b[1])*.5,-.9),
            xyz(b[0]-a[0],.22,front-back),metal,F::Mineral);
        const float slope=float((b[1]-a[1])/(b[0]-a[0]));sheet.rise_x={slope,slope};
        for(double z:{back,front})r.beam(xyz(a[0],a[1],z),xyz(b[0],b[1],z),.33,rib,F::Mineral);
    }
    for(double side:{-1.,1.}) {
        r.wall(xyz(side*15.0,-3.6,-.9),xyz(.65,7.8,27.2),metal,F::Mineral);
        r.box(xyz(side*13.2,.20,-.9),xyz(.80,.30,27.2),rib,F::Boards);
        for(double z:{-14.2,12.4}) {
            r.wall(xyz(side*14.8,1.2,z),xyz(1.35,17.9,1.35),rib,F::Mineral);
            r.box(xyz(side*14.8,9.85,z),xyz(2.7,1.3,2.7),copper,F::Mineral);
            r.beam(xyz(side*16.25,-6.8,z),xyz(side*14.8,2.0,z),.45,coal,F::Mineral);
        }
        r.beam(xyz(side*15.0,8.9,back-1.),xyz(side*15.0,8.9,front+1.),.38,rib,F::Mineral);
    }
    for(double z:{-14.2,12.4}) {
        r.beam(xyz(-16.2,8.9,z),xyz(16.2,8.9,z),.42,rib,F::Mineral);
        r.beam(xyz(-12.0,8.9,z),xyz(0,10.4,z),.27,copper,F::Mineral);
        r.beam(xyz(12.0,8.9,z),xyz(0,10.4,z),.27,copper,F::Mineral);
    }
    r.put(catalog);
}
void author_refinery(Catalog &catalog) {
    if (!landscape_authoring()) return;
    Recipe r("brine_station");const V iron{.21f,.26f,.26f};
    // Two measured lower work levels and separated upper walks replace the
    // single solid rectangle. The eastern well stays open through the deck.
    constexpr double west=-2.095,east=-1.610;
    r.slab(-4.10,west,2.33,7.80,7.94,.24,iron,F::Boards,A::Bridge);
    r.slab(-1.05,west,.55,1.90,2.15,.24,iron,F::Boards,A::Bridge);
    r.slab(5.35,east,1.80,8.50,3.50,.24,iron,F::Boards,A::Bridge);
    r.slab(2.15,east,-1.83,1.95,3.85,.24,iron,F::Boards,A::Bridge);
    r.slab(7.98,east,-1.88,3.15,3.95,.24,iron,F::Boards,A::Bridge);
    // Preserve the full surrounding deck while keeping the interior of the
    // railed well open instead of covering its southern edge with a slab.
    r.slab(2.60,east,-4.69,12.0,1.92,.24,iron,F::Boards,A::Bridge);
    r.slab(-.10,east,-3.39,6.60,.68,.24,iron,F::Boards,A::Bridge);
    r.slab(7.475,east,-3.39,2.25,.68,.24,iron,F::Boards,A::Bridge);
    r.slab(-5.05,west,-1.83,2.30,.75,.24,iron,F::Boards,A::Bridge);
    r.slab(-4.50,.85,1.20,4.80,2.90,.25,iron,F::Boards,A::Bridge);
    r.slab(-3.12,.85,-.25,1.80,2.10,.25,iron,F::Boards,A::Bridge);
    r.slab(-7.50,.85,2.,1.80,1.65,.25,iron,F::Boards,A::Bridge);
    // Bevel the native gangway junction: an early vertical slab edge can
    // catch the body before the geodesic gangway reaches deck height.
    r.ramp_x(2.,1.65,-10.20,.10,-8.40,.85,iron,F::Boards,A::Bridge);
    // The incoming geodesic gangway ends at X-9.20 at deck height. Keep
    // that junction level instead of dropping onto the middle of the bevel.
    r.slab(-8.95,.85,2.,1.10,1.65,.25,iron,F::Boards,A::Bridge);
    r.slab(-5.65,.85,-.68,3.65,1.05,.25,iron,F::Boards,A::Bridge);
    r.slab(-7.0,.85,-.15,.80,.70,.25,iron,F::Boards,A::Bridge);
    r.slab(1.60,.85,1.85,2.80,4.10,.25,iron,F::Boards,A::Bridge);
    r.slab(-2.88,-.57,7.93,1.65,1.20,.24,iron,F::Boards,A::Bridge);
    r.ramp(-2.90,1.10,5.20,west,7.90,-.57,oak);
    r.ramp(-7.60,1.15,1.0,.85,6.10,west,oak);
    r.ramp_x(.70,1.55,-.35,west,1.45,east,oak);
    r.ramp(1.35,1.50,-3.70,east,.25,.85,oak);
    for(double side:{-1.,1.})for(double end:{-1.,1.}) {
        r.wall(xyz(side*7.2,-11.0,end*5.5),xyz(.70,24.2,.70),iron,F::Mineral);
        r.beam(xyz(side*7.2,-12.0,end*5.5),xyz(-side*7.2,.7,end*5.5),.22,copper,F::Mineral);
    }
    r.rail(xyz(9.65,east+.5,-.9),xyz(.18,1.,9.1),coal);
    r.rail(xyz(2.40,east+.5,-5.65),xyz(11.4,1.,.18),coal);
    r.rail(xyz(-8.0,west+.5,4.4),xyz(.18,1.,3.7),coal);
    r.rail(xyz(-4.1,west+.5,6.3),xyz(7.8,1.,.18),coal);
    for(double x:{3.20,6.35})r.rail(xyz(x,east+.42,-1.88),xyz(.12,.84,3.7),coal);
    for(double z:{-.05,-3.73})r.rail(xyz(4.78,east+.42,z),xyz(3.15,.84,.12),coal);
    for(double x:{-6.80,-2.18})r.beam(xyz(x,1.65,-.15),xyz(x,1.65,2.6),.06,coal);
    // The hut is on one side of the deck, with a real door and interior.
    constexpr double floor=1.87;
    // Align the hut floor's leading face with the ramp top so the native
    // full-size body does not hit an exposed vertical step while climbing.
    r.slab(4.375,floor,3.02,2.15,4.15,.18,oak,F::Boards,A::Wood);
    r.wall(xyz(5.55,3.8,3.02),xyz(.22,4.0,4.4),oak,F::Boards,A::Wood);
    for(double z:{.85,5.20})r.wall(xyz(4.25,3.8,z),xyz(2.85,4.0,.22),oak,F::Boards,A::Wood);
    for(double z:{1.15,4.65})r.wall(xyz(2.96,3.8,z),xyz(.22,4.0,1.1),oak,F::Boards,A::Wood);
    r.wall(xyz(2.96,5.28,3.02),xyz(.22,1.0,2.50),oak,F::Boards,A::Wood);
    r.roof(xyz(4.25,5.85,3.02),xyz(3.15,1.10,4.65),coal,oak);
    r.ramp_x(3.60,1.45,1.25,.85,3.30,floor,oak);
    r.slab(3.55,floor,3.60,.50,1.45,.18,oak,F::Boards,A::Wood);
    r.room(xyz(4.25,3.75,3.02),xyz(2.30,3.8,4.0));
    r.light(xyz(5.25,4.4,1.4),amber,4.f);
    r.cone(xyz(-6.5,.85,3.8),.45,5.7,.35,coal,10,F::Mineral,true);
    r.cone(xyz(-6.5,6.55,3.8),.70,.45,.40,copper,10);
    r.route({-5.,.85,.65});r.route({1.35,.85,1.8});r.route({4.25,floor,3.60});r.put(catalog);
}
void author_industrial_scenery(Catalog &catalog) {
    if (!landscape_authoring()) return;
    Recipe tower("oil_derrick");const V iron{.25f,.29f,.29f},rust{.42f,.32f,.23f};
    for(double x:{-1.,1.})for(double z:{-1.,1.}) {
        tower.wall(xyz(x*.75,9.7,z*.85),xyz(.18,19.5,.18),iron,F::Mineral);
        for(unsigned level=0;level<8;++level) {
            const double y=level*2.4;
            tower.beam(xyz(x*.75,y,z*.85),xyz(-x*.75,y+2.4,z*.85),.065,rust);
            tower.beam(xyz(x*.75,y,z*.85),xyz(x*.75,y+2.4,-z*.85),.065,iron);
        }
    }
    tower.box(xyz(0,19.55,0),xyz(2.5,.25,2.8),iron,F::Mineral);
    tower.cone(xyz(0,19.7,0),.34,2.3,.24,iron,8,F::Mineral);
    tower.box(xyz(0,1.0,0),xyz(2.3,1.5,2.5),rust,F::Mineral);
    for(unsigned i=0;i<25;++i)tower.beam(xyz(-.95,i*.74,.9),xyz(.95,i*.74,.9),.032,iron);
    tower.put(catalog);
    Recipe tank("oil_tank");
    tank.cone(xyz(0,-.64,0),2.60,5.55,2.60,iron,16,F::Boards,true);
    for(double y:{-.3,1.0,2.5,4.4})tank.cone(xyz(0,y,0),2.67,.14,2.67,rust,16,F::Mineral);
    tank.cone(xyz(0,4.91,0),2.70,.26,2.70,rust,16,F::Mineral);
    tank.cone(xyz(0,5.17,0),2.35,.025,2.35,coal,16);
    for(double x:{-.3,.3})tank.beam(xyz(x,-.5,2.75),xyz(x,5.,2.75),.045,iron);
    for(unsigned i=0;i<12;++i)tank.beam(xyz(-.3,-.4+i*.46,2.78),xyz(.3,-.4+i*.46,2.78),.035,rust);
    tank.beam(xyz(0,.8,-2.55),xyz(0,.8,-3.15),.18,iron);
    tank.put(catalog);
    Recipe stack("broken_stack");
    stack.box(xyz(0,-16.0,0),xyz(5.2,12.6,5.2),iron,F::Mineral);
    stack.cone(xyz(0,-20.,0),3.5,20.,3.4,iron,12,F::Mineral);
    stack.cone(xyz(0,0,0),3.4,5.5,2.8,rust,12,F::Mineral,true);
    for(double side:{-1.,1.})stack.triangle(xyz(side*2.5,5.,-.5),xyz(side*2.0,8.3,.6),xyz(side*.8,5.9,2.),iron,F::Mineral);
    stack.box(xyz(0,-.2,0),xyz(11.65,.45,10.9),iron,F::Mineral);stack.put(catalog);
}
} // namespace curved::saltwake
