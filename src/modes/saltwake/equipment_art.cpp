#include "modes/saltwake/equipment_art.hpp"
#include "modes/saltwake/recipe.hpp"
#include "modes/saltwake/vehicle_scale.hpp"
#include <numbers>

namespace curved::saltwake {
namespace {
const V iron{.26f,.29f,.30f},edge{.67f,.65f,.51f},darkwood{.29f,.20f,.16f},violet{.29f,.25f,.38f};
void wheel(Recipe &r,double x,double y,double z,double radius) {
    r.rock(xyz(x,y,z),xyz(.19,radius,radius),iron,10);
    const double side=x>0?1.:-1.;r.rock(xyz(x+side*.18,y,z),xyz(.045,radius*.72,radius*.72),darkwood,10);
    r.rock(xyz(x+side*.23,y,z),xyz(.10,radius*.23,radius*.23),edge,8);
    for(unsigned i=0;i<6;++i){const double a=i*std::numbers::pi/3.;r.beam(xyz(x+side*.24,y,z),xyz(x+side*.24,y+std::sin(a)*radius*.62,z+std::cos(a)*radius*.62),.035,edge);}
}
void spike(Recipe &r,V base,V tip,double width=.17) {
    r.triangle(xyz(base[0]-width,base[1],base[2]),xyz(base[0]+width,base[1],base[2]),tip,edge,F::Mineral);
    r.triangle(xyz(base[0],base[1]-width,base[2]),xyz(base[0],base[1]+width,base[2]),tip,iron,F::Mineral);
}
void chassis(Recipe &r,double width,double length,double back_radius,double front_radius) {
    r.box(xyz(0,.48,0),xyz(width,.45,length),darkwood,F::Boards).tint=.25f;
    r.box(xyz(0,.76,0),xyz(width*.92,.23,length*.92),iron,F::Mineral);
    for(double side:{-1.,1.}) {
        wheel(r,side*(width*.5+.02),back_radius,-length*.32,back_radius);
        wheel(r,side*(width*.5+.02),front_radius,length*.32,front_radius);
        r.beam(xyz(side*width*.43,.80,-length*.5),xyz(side*width*.43,.80,length*.5),.12,edge);
    }
}
void demolisher(Recipe &r) {
    chassis(r,1.78,2.32,.56,.40);
    r.box(xyz(0,.75,1.18),xyz(1.94,.55,.42),iron,F::Mineral);
    for(double x:{-.8,-.4,0.,.4,.8})spike(r,xyz(x,.58,1.35),xyz(x,.45,1.70),.14);
    for(double side:{-1.,1.}) {
        r.box(xyz(side*.70,1.27,-.15),xyz(.38,1.10,.40),iron,F::Mineral);
        r.cone(xyz(side*.70,1.82,-.15),.34,.20,.34,edge,6,F::Mineral);
        r.cone(xyz(side*.70,2.02,-.15),.23,.04,.23,coal,6);
        for(double y:{1.0,1.45})r.box(xyz(side*.70,y,.08),xyz(.46,.11,.10),edge,F::Mineral);
        r.beam(xyz(side*.47,.9,-.9),xyz(side*.47,1.55,.3),.11,darkwood,F::Boards);
        r.box(xyz(side*.98,.98,-.40),xyz(.22,.27,1.35),iron,F::Mineral);
        spike(r,xyz(side*.98,1.08,-.65),xyz(side*1.20,1.45,-.65),.11);
    }
    r.beam(xyz(0,1.05,1.05),xyz(0,1.82,-.95),.14,darkwood,F::Boards);
    r.cone(xyz(0,1.68,-.95),.28,.35,.44,iron,8,F::Mineral);
    r.cone(xyz(0,2.04,-.95),.34,.025,.34,coal,8);
    r.beam(xyz(-.58,1.25,.3),xyz(.58,1.25,.3),.12,edge);
    r.rock(xyz(0,1.24,.3),xyz(.31,.31,.10),copper,10);
}
void siege_engine(Recipe &r) {
    chassis(r,2.04,3.25,.64,.46);
    auto &armor=r.box(xyz(0,1.12,.35),xyz(2.30,.85,2.65),iron,F::Mineral);armor.rise_z={.10f,-.10f};armor.tint=.35f;
    r.box(xyz(0,1.14,1.55),xyz(2.22,.92,.30),edge,F::Mineral);
    r.box(xyz(0,1.20,1.74),xyz(1.45,.62,.20),iron,F::Mineral);
    for(double x:{-.85,0.,.85})spike(r,xyz(x,.55,1.68),xyz(x,.39,1.91),.16);
    for(double side:{-1.,1.}) {
        r.box(xyz(side*1.10,1.13,-.12),xyz(.30,.27,2.95),edge,F::Mineral);
        r.box(xyz(side*.79,1.67,-1.05),xyz(.32,.54,.35),iron,F::Mineral);
        r.cone(xyz(side*.79,1.95,-1.05),.22,.20,.16,coal,8,F::Mineral);
        for(double z:{-.75,.35,1.15})r.box(xyz(side*1.24,1.11,z),xyz(.08,.30,.30),iron,F::Mineral);
    }
    r.rock(xyz(0,1.55,-.35),xyz(.48,.10,.58),coal,10);
    r.cone(xyz(0,1.58,-.35),.43,.11,.43,edge,10,F::Mineral);
    r.box(xyz(0,1.68,-.35),xyz(.50,.07,.66),iron,F::Mineral);
}
void glaive(Recipe &r) {
    // Narrow, sculpted carriage between the paired crescent blades.
    r.box(xyz(0,.46,-.54),xyz(1.08,.33,.93),violet,F::Mineral).tint=.20f;
    r.beam(xyz(-.84,.42,-.67),xyz(.84,.42,-.67),.13,iron);
    r.triangle(xyz(-.53,.62,-.75),xyz(.53,.62,-.75),xyz(0,.80,.83),violet,F::Mineral,.15f);
    r.triangle(xyz(-.39,.40,-.40),xyz(.39,.40,-.40),xyz(0,.47,1.30),iron,F::Mineral);
    for(double side:{-1.,1.}) {
        wheel(r,side*.80,.41,-.67,.41);
        r.beam(xyz(side*.49,.68,-.80),xyz(side*.24,.86,.94),.09,edge);
        r.triangle(xyz(side*.55,.50,-1.0),xyz(side*.94,.53,-.67),xyz(side*.49,.90,-.36),violet,F::Mineral);
        const auto blade=[&](double angle,bool outer) {
            const double c=std::cos(angle),s=std::sin(angle);
            // Tips stay outboard of the narrow body. Joining them at the
            // centerline would turn the two scythes into a circular basket.
            return xyz(side*(.62+c*(outer?.70:.12)),outer?1.14+.10*c:1.10+.05*c,.25+s*1.10);
        };
        for(unsigned i=0;i<10;++i) {
            const double a=-std::numbers::pi*.5+i*std::numbers::pi/10.,b=a+std::numbers::pi/10.;
            const auto oa=blade(a,true),ob=blade(b,true),ia=blade(a,false),ib=blade(b,false);
            r.triangle(oa,ob,ib,V{.55f,.66f,.69f},F::Mineral);
            r.triangle(oa,ib,ia,i%2?edge:V{.43f,.55f,.58f},F::Mineral);
            r.beam(oa,ob,.022,linen,F::Mineral);
            r.beam(ia,ib,.032,edge,F::Mineral);
        }
        r.triangle(xyz(side*.26,.72,1.08),xyz(side*.40,.70,.55),xyz(0,.80,1.36),edge,F::Mineral);
    }
    r.beam(xyz(0,.94,-.90),xyz(0,1.10,1.20),.095,iron,F::Mineral);
    r.box(xyz(0,.78,-.63),xyz(.50,.10,.42),violet,F::Boards);
    r.box(xyz(0,1.08,-.87),xyz(.52,.65,.12),iron,F::Mineral);
    r.rock(xyz(0,.93,.08),xyz(.30,.09,.45),patina,8);
}
void catapult(Recipe &r) {
    r.box(xyz(0,.50,-.15),xyz(1.13,.38,1.55),darkwood,F::Boards).tint=.25f;
    for(double side:{-1.,1.}) {
        wheel(r,side*.66,.46,-.23,.46);
        r.beam(xyz(side*.45,.65,-.65),xyz(side*.32,2.15,.15),.10,iron);
        r.beam(xyz(side*.45,.7,.55),xyz(side*.32,2.15,.15),.10,edge);
        r.beam(xyz(side*.50,.85,.1),xyz(side*.65,1.13,-.75),.08,darkwood);
    }
    r.beam(xyz(-.40,1.55,.10),xyz(.40,1.55,.10),.14,iron);
    r.beam(xyz(0,.85,-.75),xyz(0,2.14,.66),.15,darkwood,F::Boards);
    r.cone(xyz(0,2.10,.66),.30,.45,.56,iron,8,F::Mineral);
    r.cone(xyz(0,2.55,.66),.45,.035,.45,coal,8);
    for(unsigned i=0;i<6;++i){const double a=i*std::numbers::pi/3.;spike(r,xyz(std::sin(a)*.48,2.48,.66+std::cos(a)*.48),xyz(std::sin(a)*.58,2.72,.66+std::cos(a)*.58),.08);}
    r.beam(xyz(0,.48,.7),xyz(0,.40,1.17),.13,edge);
}
void cannon(Recipe &r,RigKind kind) {
    const bool turret=kind==SiegeTurret,ship=kind==ShipCannon;
    const double s=turret?.48:ship?1.:.72;
    r.cone(xyz(0,0,0),.50*s,.32*s,.38*s,iron,10,F::Mineral);
    for(double side:{-1.,1.})r.box(xyz(side*.32*s,.52*s,0),xyz(.18*s,.58*s,.52*s),ship?edge:iron,F::Mineral);
    r.beam(xyz(0,.68*s,-.62*s),xyz(0,1.05*s,1.32*s),.20*s,iron,F::Mineral,12);
    r.beam(xyz(0,.98*s,.98*s),xyz(0,1.05*s,1.35*s),.29*s,edge,F::Mineral,12);
    r.rock(xyz(0,1.058*s,1.375*s),xyz(.17*s,.17*s,.025),coal,10);
    r.rock(xyz(0,.66*s,-.15*s),xyz(.44*s,.22*s,.22*s),edge,10);
    r.box(xyz(0,.56*s,-.77*s),xyz(.52*s,.28*s,.45*s),darkwood,F::Boards);
}
}
void author_equipment(Catalog &catalog,RigKind kind) {
    if (!landscape_authoring()) return;
    Recipe r(arsenal[kind].asset);
    if(kind==Demolisher)demolisher(r);
    else if(kind==SiegeEngine)siege_engine(r);
    else if(kind==Glaive)glaive(r);
    else if(kind==Catapult)catapult(r);
    else cannon(r,kind);
    r.scale(vehicle_art_scale[kind]);r.put(catalog);
}
void author_powder(Catalog &catalog) {
    if (!landscape_authoring()) return;
    for(bool heavy:{false,true}) {
        Recipe r(heavy?"heavy_charge":"powder_charge");
        r.box(xyz(0,.14,0),xyz(.85,.26,.70),darkwood,F::Boards);
        for(double side:{-1.,1.}) {
            const double radius=heavy?.19:.12,top=heavy?.76:.53;
            r.cone(xyz(side*.21,.27,0),radius,top-.27,radius,heavy?iron:patina,10,F::Mineral);
            for(double y:{.32,top-.08})r.cone(xyz(side*.21,y,0),radius+.02,.055,radius+.02,edge,10);
            r.beam(xyz(side*.21,top,0),xyz(side*.21+.07,top+.15,.08),.024,linen);
            r.box(xyz(side*.40,.35,0),xyz(.07,.53,.72),darkwood,F::Boards);
        }
        r.triangle(xyz(-.16,.23,.363),xyz(.16,.23,.363),xyz(0,.47,.363),amber,F::Plain);
        r.put(catalog);
    }
    Recipe rack("bomb_depot");
    rack.slab(0,.12,0,2.2,1.30,.18,darkwood,F::Boards,A::Wood);
    for(double x:{-.98,.98})rack.wall(xyz(x,.85,0),xyz(.14,1.65,1.25),darkwood,F::Boards,A::Wood);
    for(double y:{.70,1.40})rack.box(xyz(0,y,0),xyz(2.1,.13,1.25),darkwood,F::Boards);
    for(double x:{-.65,0.,.65})for(double y:{.16,.78}) {
        rack.cone(xyz(x,y,0),.20,.48,.20,iron,10,F::Mineral);
        rack.cone(xyz(x,y+.35,0),.22,.06,.22,edge,10);
        rack.beam(xyz(x,y+.49,0),xyz(x+.1,y+.58,.08),.025,linen);
    }
    rack.put(catalog);
}
}
