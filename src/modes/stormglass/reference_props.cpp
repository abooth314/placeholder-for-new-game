#include "modes/stormglass/art.hpp"
#include "modes/stormglass/recipe_builder.hpp"
#include <numbers>

namespace curved::stormglass {
namespace {
struct Profile { const char *id; unsigned source; V center,size; double multiplier,tilt_x=0.,tilt_z=0.; };
#include "prop_profiles.inc"
constexpr V shale{.41f,.265f,.455f}, highlight{.51f,.335f,.53f}, legion{.25f,.30f,.22f};
constexpr V tarnish{.46f,.39f,.22f}, energy{.46f,.78f,.21f};
struct FloatBand { double y,cx,cz,rx,rz; };
// Rounded scalar section observations, not source vertices or topology.
// The small floaters have narrower offset caps; each overhang has its own
// lean and ledge width. These controls remain editable procedural recipes.
constexpr std::array<std::array<FloatBand,6>,7> floating_shapes{{
    {{{-.50,-.12,.24,.21,.14},{-.28,-.09,.25,.28,.16},{-.08,.03,.01,.45,.44},{.12,.01,0.,.48,.48},{.32,.02,-.02,.48,.48},{.50,-.06,.22,.20,.09}}},
    {{{-.50,.27,-.08,.11,.22},{-.28,.18,-.05,.27,.32},{-.08,.11,-.05,.38,.40},{.12,.02,-.02,.43,.45},{.32,-.01,0.,.42,.49},{.50,.15,.11,.21,.32}}},
    {{{-.50,0.,0.,.11,.05},{-.28,0.,.01,.18,.15},{-.08,0.,0.,.36,.24},{.12,0.,.01,.44,.34},{.32,0.,-.02,.48,.43},{.50,0.,-.01,.46,.44}}},
    {{{-.50,.02,-.04,.06,.10},{-.28,.01,-.01,.17,.15},{-.08,.02,-.03,.26,.27},{.12,0.,-.05,.37,.36},{.32,.03,-.01,.45,.45},{.50,-.01,.01,.46,.48}}},
    {{{-.50,.01,.16,.07,.10},{-.28,.01,.14,.21,.16},{-.08,.02,.14,.28,.34},{.12,.02,.09,.40,.40},{.32,.03,-.01,.45,.46},{.50,-.01,.04,.46,.44}}},
    {{{-.50,.10,.22,.06,.06},{-.28,.04,.25,.23,.12},{-.08,.03,.23,.39,.26},{.12,.02,.16,.46,.31},{.32,0.,.04,.47,.37},{.50,-.02,0.,.42,.50}}},
    {{{-.50,-.03,.28,.07,.07},{-.28,-.05,.24,.21,.16},{-.08,-.03,.19,.31,.29},{.12,-.01,.09,.42,.32},{.32,.02,-.10,.45,.39},{.50,-.02,-.10,.45,.36}}}
}};
bool has(std::string_view name,std::string_view prefix) { return name.starts_with(prefix); }
V posed(const Profile &p,V offset) {
    // Conjugating the full source Ry(ADT_x) Rx(ADT_z) into the audited recipe
    // frame gives Rx(-ADT_x) Rz(ADT_z), following the separately retained yaw.
    const double x=std::cos(p.tilt_z)*offset[0]-std::sin(p.tilt_z)*offset[1];
    const double y=std::sin(p.tilt_z)*offset[0]+std::cos(p.tilt_z)*offset[1];
    return xyz(p.center[0]+x,p.center[1]+std::cos(p.tilt_x)*y+std::sin(p.tilt_x)*offset[2],
               p.center[2]-std::sin(p.tilt_x)*y+std::cos(p.tilt_x)*offset[2]);
}

void rubble(Catalog &catalog,const Profile &p) {
    RecipeBuilder a(p.id);
    const auto c=p.center,s=p.size;
    const bool floating=has(p.id,"floater")||has(p.id,"overhang");
    const bool launch=std::string_view(p.id)=="overhang_launch";
    const bool measured=floating&&!launch;
    if(!floating)a.rock(c,xyz(s[0]*.44,s[1]*.47,s[2]*.44),shale,6,true).collision_only=true;
    const auto tilt=[&](V offset) {return posed(p,offset);};
    const int sides=floating?8:6;
    const int layers=measured?6:floating?4:3;
    const auto point=[&](int i,int layer) {
        i%=sides;
        const double angle=i*2*std::numbers::pi/sides;
        if(measured) {
            const auto v=floating_shapes.at(p.source-193191).at(layer);
            const double facets=1.+.045*std::sin(i*2.7+p.source*.17+layer*.63);
            const double x=std::clamp(std::sin(angle)*v.rx*facets+v.cx,-.5,.5),z=std::clamp(std::cos(angle)*v.rz*facets+v.cz,-.5,.5);
            const double chip=layer==layers-1?-.012*(.5+.5*std::sin(i*3.1)):0.;
            return tilt(xyz(s[0]*x,s[1]*(v.y+chip),s[2]*z));
        }
        const double irregular=.85+.12*std::sin(i*2.7+p.source*.17+(floating?layer*.63:0.));
        constexpr std::array floating_radius{.07,.68,1.,.82},floating_y{-.50,-.20,.23,.50};
        const double radius=floating?floating_radius[layer]:layer==0?.12:layer==1?1.:.14;
        const double y=floating?(launch&&layer==3?.45:floating_y[layer]):layer==0?-.50:layer==1?-.23:.50;
        const double lean=layer==layers-1?(floating?-.03:-.15):layer==0?.08:0.;
        return tilt(xyz(s[0]*(std::sin(angle)*radius*.5*irregular+lean),
                        s[1]*(y+(layer==layers-1&&!launch?.035*std::sin(i*3.1):0.)),
                        s[2]*(std::cos(angle)*radius*.5*irregular+(layer==layers-1?.07:0.))));
    };
    for(int i=0;i<sides;++i) {
        for(int layer=0;layer<layers-1;++layer) {
            const auto a0=point(i,layer),a1=point(i+1,layer),b0=point(i,layer+1),b1=point(i+1,layer+1);
            const auto ink=(i+layer)%3==0?highlight:shale;
            a.triangle(a0,b0,b1,ink).finish=F::Mineral;
            a.triangle(a0,b1,a1,ink).finish=F::Mineral;
        }
        const auto top_band=measured?floating_shapes.at(p.source-193191).back():FloatBand{launch?.45:.50,floating?-.03:-.15,.07,0.,0.};
        const auto top=tilt(xyz(s[0]*top_band.cx,s[1]*top_band.y,s[2]*top_band.cz));
        a.triangle(point(i,layers-1),top,point(i+1,layers-1),highlight).finish=F::Mineral;
        const auto bottom_band=measured?floating_shapes.at(p.source-193191).front():FloatBand{-.50,.08,0.,0.,0.};
        const auto bottom=tilt(xyz(s[0]*bottom_band.cx,s[1]*bottom_band.y,s[2]*bottom_band.cz));
        a.triangle(point(i,0),point(i+1,0),bottom,shale).finish=F::Mineral;
    }
    a.put(catalog);
}
void reaver(Catalog &catalog,const Profile &p) {
    RecipeBuilder a(p.id);
    const auto c=p.center,s=p.size;
    const auto q=[&](double x,double y,double z){return xyz(c[0]+x*s[0],c[1]+y*s[1],c[2]+z*s[2]);};
    if(std::string_view(p.id)=="reaver_6") {
        // Upright torn machine: split legs, angular chest, vents and broken
        // exhaust horns. This replaces the rejected invented flywheel deck.
        for(double side:{-1.,1.}) {
            a.box(q(side*.25,-.34,0),xyz(s[0]*.20,s[1]*.30,s[2]*.34),legion,F::Slate,true);
            a.box(q(side*.29,-.48,-.12),xyz(s[0]*.25,s[1]*.06,s[2]*.46),tarnish,F::Mineral,true);
            a.beam(q(side*.25,-.27,0),q(side*.19,.10,0),s[0]*.12,tarnish,F::Mineral);
            a.beam(q(side*.24,.12,0),q(side*.42,.32,0),s[0]*.11,legion,F::Slate);
            a.beam(q(side*.42,.32,0),q(side*.49,.50,0),s[0]*.08,tarnish,F::Mineral);
            a.cone(q(side*.49,.49,0),s[0]*.10,s[1]*.10,.015,tarnish,5,F::Mineral);
            a.beam(q(side*.25,.04,0),q(side*.49,.08,-.2),s[0]*.075,legion,F::Slate);
            for(int i=0;i<3;++i)a.cone(q(side*.48,.08+i*.005,-.21+i*.11),s[0]*.055,s[1]*.08,.01,tarnish,4);
            // Separate, broken plates and exposed bands retain the irregular
            // machine silhouette visible in the archived wreck survey. They
            // do not enlarge the existing conservative native colliders.
            const auto hip=q(side*.13,-.13,-.43),outer=q(side*.46,-.21,-.31);
            const auto knee=q(side*.35,-.43,-.34),inner=q(side*.17,-.39,-.43);
            a.triangle(hip,outer,knee,tarnish).finish=F::Mineral;
            a.triangle(hip,knee,inner,tarnish).finish=F::Mineral;
            a.beam(hip,knee,s[0]*.018,iron,F::Mineral);
            for(int rib=0;rib<3;++rib) {
                const double y=-.42+rib*.105;
                a.beam(q(side*.18,y,-.45),q(side*.36,y+.025,-.37),s[0]*.018,iron,F::Mineral);
            }
            const auto shoulder=q(side*.20,.20,-.37),blade=q(side*.48,.32,-.21);
            a.triangle(shoulder,blade,q(side*.28,.04,-.42),tarnish).finish=F::Mineral;
            a.beam(shoulder,blade,s[0]*.025,iron,F::Mineral);
        }
        a.rock(q(0,-.03,0),xyz(s[0]*.35,s[1]*.24,s[2]*.4),legion,6,true);
        a.box(q(0,.05,-.38),xyz(s[0]*.46,s[1]*.20,s[2]*.06),tarnish,F::Slate);
        for(int i=0;i<5;++i)a.box(q(-.17+i*.084,.05,-.416),xyz(s[0]*.025,s[1]*.16,s[2]*.035),energy,F::Mineral);
        a.rock(q(0,.29,-.08),xyz(s[0]*.15,s[1]*.10,s[2]*.18),tarnish,5);
        for(double x:{-.12,.12}) {
            a.beam(q(x,.22,.12),q(x,.46,.16),s[0]*.055,iron,F::Mineral);
            a.cone(q(x,.45,.16),s[0]*.075,s[1]*.09,.01,tarnish,5,F::Mineral);
        }
    } else if(std::string_view(p.id)=="cannon_base") {
        a.cone(q(0,-.42,0),s[0]*.43,s[1]*.74,s[0]*.28,legion,8,F::Slate);
        a.cone(q(0,.32,0),s[0]*.29,s[1]*.14,s[0]*.20,tarnish,8,F::Mineral);
        a.slab(c[0],c[1]+s[1]*.45,c[2],s[0]*.78,s[2]*.78,.16,tarnish);
        a.stair(c[0],s[0]*.43,c[2]-s[2]*.90,c[1]-s[1]*.45,
                c[2]-s[2]*.36,c[1]+s[1]*.45,tarnish);
        for(int i=0;i<4;++i) {
            const double t=i*std::numbers::pi*.5;
            a.box(q(std::sin(t)*.38,-.36,std::cos(t)*.38),xyz(s[0]*.18,s[1]*.3,s[2]*.18),tarnish,F::Mineral);
        }
    } else {
        a.rock(c,xyz(s[0]*.43,s[1]*.40,s[2]*.43),legion,6,true);
        a.box(q(0,.16,0),xyz(s[0]*.62,s[1]*.23,s[2]*.82),tarnish,F::Slate,true);
        for(int i=0;i<4;++i) {
            const double z=-.33+i*.22;
            a.beam(q(-.42,-.15,z),q(.4,.2,z+.08),std::min(s[0],s[1])*.08,iron,F::Mineral);
            a.cone(q(i%2?.38:-.38,.22,z),std::min(s[0],s[2])*.12,s[1]*.28,.01,tarnish,4,F::Mineral);
        }
        a.box(q(0,.29,0),xyz(s[0]*.26,.09,s[2]*.42),energy,F::Mineral);
    }
    a.put(catalog);
}
void small(Catalog &catalog,const Profile &p) {
    RecipeBuilder a(p.id);const std::string_view id=p.id;
    const auto c=p.center,s=p.size;
    if(id=="crate") {
        a.box(c,s,wood,F::Boards,true,A::Furniture);
        for(double x:{-.36,.36})a.box(xyz(c[0]+x*s[0],c[1],c[2]),xyz(.08,s[1]+.03,s[2]+.03),bronze,F::Mineral);
    } else if(id=="barrel") {
        a.rock(c,xyz(s[0]*.46,std::max(.12f,s[1]*.5f),s[2]*.46),wood,7,true);
        for(int i=0;i<4;++i)a.beam(xyz(c[0]+(i-1.5)*s[0]*.2,c[1],c[2]-s[2]*.4),
                                   xyz(c[0]+(i-1.5)*s[0]*.2,c[1]+s[1],c[2]+s[2]*.4),.06,bronze);
    } else if(id=="bench") {
        a.slab(c[0],c[1]+s[1]*.35,c[2],s[0],.60,.16,pale);
        for(double x:{-.35,.35})a.box(xyz(c[0]+x*s[0],c[1]-s[1]*.15,c[2]),xyz(.22,s[1]*.8,.5),pale,F::Masonry,true,A::Furniture);
    } else if(id=="sacks") {
        a.rock(c,xyz(s[0]*.46,s[1]*.42,s[2]*.46),{.48f,.39f,.28f},7).finish=F::Weave;
        a.cone(xyz(c[0],c[1]+s[1]*.27,c[2]),s[0]*.17,s[1]*.23,s[0]*.08,{.40f,.31f,.23f},6,F::Weave);
        a.beam(xyz(c[0]-.13*s[0],c[1]+s[1]*.33,c[2]),xyz(c[0]+.13*s[0],c[1]+s[1]*.33,c[2]),.025,wood);
    } else if(id=="pottery"||id=="bowl"||id=="troll_urn") {
        const bool bowl=id=="bowl",urn=id=="troll_urn";
        constexpr std::array pot_radius{.20,.34,.49,.30,.27},bowl_radius{.13,.28,.40,.48,.50};
        constexpr std::array heights{-.50,-.32,.02,.29,.45};
        const auto point=[&](int i,double y,double radius){const double t=(i%8)*std::numbers::pi/4.;return xyz(c[0]+std::sin(t)*s[0]*radius,c[1]+y*s[1],c[2]+std::cos(t)*s[2]*radius);};
        const auto &r=bowl?bowl_radius:pot_radius;constexpr V clay{.46f,.29f,.24f},inside{.24f,.16f,.17f};
        for(int i=0;i<8;++i) {
            for(int j=1;j<5;++j) {
                const auto l=point(i,heights[j-1],r[j-1]),rr=point(i+1,heights[j-1],r[j-1]);
                const auto u=point(i,heights[j],r[j]),v=point(i+1,heights[j],r[j]);
                a.triangle(l,u,v,clay).finish=F::Mineral;a.triangle(l,v,rr,clay).finish=F::Mineral;
            }
            const auto p=point(i,.45,r[4]),q=point(i+1,.45,r[4]),u=point(i,.45,r[4]-.045),v=point(i+1,.45,r[4]-.045);
            a.triangle(p,u,v,bronze);a.triangle(p,v,q,bronze);
            const auto low=xyz(c[0],c[1]-(bowl?.15:.12)*s[1],c[2]);
            a.triangle(u,low,v,inside).finish=F::Mineral;
        }
        if(urn) {
            a.cone(xyz(c[0],c[1]+s[1]*.33,c[2]),s[0]*.31,s[1]*.09,s[0]*.25,bronze,8,F::Mineral);
            a.rock(xyz(c[0],c[1]+s[1]*.40,c[2]),xyz(s[0]*.18,s[1]*.10,s[2]*.18),pale,5);
            for(double side:{-1.,1.})a.triangle(xyz(c[0],c[1]+s[1]*.48,c[2]),xyz(c[0]+side*s[0]*.25,c[1]+s[1]*.43,c[2]),xyz(c[0]+side*s[0]*.1,c[1]+s[1]*.36,c[2]),pale);
        }
    } else if(id=="tiki_mask") {
        a.rock(c,xyz(s[0]*.49,s[1]*.49,s[2]*.30),wood,5);
        for(double side:{-1.,1.})a.triangle(xyz(c[0]+side*s[0]*.08,c[1]+s[1]*.23,c[2]-s[2]*.35),
            xyz(c[0]+side*s[0]*.36,c[1]+s[1]*.19,c[2]-s[2]*.30),xyz(c[0]+side*s[0]*.25,c[1]+s[1]*.07,c[2]-s[2]*.38),iron);
        a.triangle(xyz(c[0],c[1]+s[1]*.18,c[2]-s[2]*.47),xyz(c[0]-s[0]*.14,c[1]-s[1]*.28,c[2]-s[2]*.34),xyz(c[0]+s[0]*.14,c[1]-s[1]*.28,c[2]-s[2]*.34),bronze);
    } else if(id=="grave_mound") {
        a.rock(c,xyz(s[0]*.5,s[1]*.5,s[2]*.5),{.32f,.21f,.31f},7);
    } else if(id=="grave_cross") {
        a.box(c,xyz(s[0]*.23,s[1],s[2]),wood,F::Boards,true,A::Grave);
        a.box(xyz(c[0],c[1]+s[1]*.24,c[2]),xyz(s[0],s[1]*.13,s[2]),wood,F::Boards,true,A::Grave);
    } else if(id=="grave_stone"||id=="ruin_post"||id=="rune_stone") {
        a.rock(c,xyz(s[0]*.49,s[1]*.49,s[2]*.49),pale,6,true);
        a.box(xyz(c[0],c[1],c[2]-.48*s[2]),xyz(s[0]*.3,s[1]*.60,.035),bronze,F::Mineral);
    } else if(id=="grave_tomb") {
        a.box(c,xyz(s[0]*.87,s[1]*.72,s[2]*.87),pale,F::Masonry,true,A::Grave);
        a.slab(c[0],c[1]+s[1]*.48,c[2],s[0],s[2],.28,pearl);
    } else if(id=="book"||id=="bookshelf") {
        a.box(c,s,wood,F::Boards,id=="bookshelf",A::Furniture);
        for(int i=0;i<6;++i)a.box(xyz(c[0]+(i-2.5)*s[0]*.13,c[1]+s[1]*.53,c[2]),xyz(s[0]*.11,.12,s[2]*.75),i%2?indigo:bronze,F::Weave);
    } else if(id=="road_pillar") {
        const double low=c[1]-s[1]*.5;
        const auto q=[&](double x,double y,double z){return xyz(c[0]+x*s[0],c[1]+y*s[1],c[2]+z*s[2]);};
        a.cone(xyz(c[0],low,c[2]),s[0]*.42,s[1]*.10,s[0]*.29,pale,6,F::Mineral,true);
        a.cone(xyz(c[0],low+s[1]*.10,c[2]),s[0]*.29,s[1]*.48,s[0]*.20,pale,6,F::Mineral,true);
        a.cone(xyz(c[0],low+s[1]*.55,c[2]),s[0]*.32,s[1]*.05,s[0]*.23,bronze,6,F::Mineral);
        const auto l=q(-.08,.08,0),r=q(.20,.08,0),bend=q(.37,.31,0),tip=q(.06,.50,0);
        a.triangle(l,bend,tip,pale).finish=F::Mineral;a.triangle(l,r,bend,pale).finish=F::Mineral;
        a.beam(r,bend,.055,gold,F::Mineral);a.beam(bend,tip,.045,gold,F::Mineral);
    } else if(id=="flagpole"||id=="weathervane") {
        a.cone(xyz(c[0],c[1]-s[1]*.5,c[2]),s[0]*.35,s[1],s[0]*.13,pale,6,F::Masonry,true);
        a.cone(xyz(c[0],c[1]+s[1]*.38,c[2]),s[0]*.48,s[1]*.14,.02,bronze,5,F::Mineral);
    } else if(id=="broken_wall") {
        a.wall(c,xyz(s[0]*.72,s[1]*.54,s[2]*.6),pale);
        a.triangle(xyz(c[0]-s[0]*.4,c[1]+s[1]*.2,c[2]),xyz(c[0]+s[0]*.3,c[1]+s[1]*.5,c[2]),xyz(c[0]+s[0]*.4,c[1],c[2]),pale);
    } else if(id=="wrecked_wagon"||id=="wrecked_ballista") {
        a.box(c,xyz(s[0]*.6,s[1]*.25,s[2]*.78),wood,F::Boards,true,A::Furniture);
        for(double side:{-1.,1.}) {
            a.rock(xyz(c[0]+side*s[0]*.35,c[1]-s[1]*.12,c[2]),xyz(.20,s[1]*.36,s[1]*.36),bronze,8,true);
            a.beam(xyz(c[0]+side*s[0]*.35,c[1],c[2]-s[2]*.45),xyz(c[0],c[1]+s[1]*.4,c[2]+s[2]*.4),.12,wood,F::Boards);
        }
    } else if(id=="void_shrub") {
        for(int i=0;i<7;++i) {
            const double t=i*2.399963;
            a.beam(c,xyz(c[0]+std::sin(t)*s[0]*.4,c[1]+s[1]*(.25+i*.055),c[2]+std::cos(t)*s[2]*.4),.035,wood,F::Bark);
            a.leaf(c,xyz(c[0]+std::sin(t)*s[0]*.5,c[1]+s[1]*.35,c[2]+std::cos(t)*s[2]*.5),.22,{.31f,.25f,.37f});
        }
    } else if(id=="skulls") {
        for(int i=0;i<5;++i)a.rock(xyz(c[0]+(i%3-1)*.23,c[1]+i*.06,c[2]+(i%2-.5)*.24),{.18f,.17f,.22f},pearl,6);
    } else if(id=="discarded_arms") {
        a.beam(xyz(c[0],c[1]-s[1]*.5,c[2]),xyz(c[0],c[1]+s[1]*.5,c[2]),.04,iron,F::Mineral);
        a.box(xyz(c[0],c[1]+s[1]*.22,c[2]),xyz(std::max(.30f,s[0]),.05,.08),bronze);
    } else {
        a.cone(xyz(c[0],c[1]-s[1]*.5,c[2]),std::max(.06f,s[0]*.40f),std::max(.08f,s[1]),std::max(.04f,s[0]*.22f),
               id=="bottle"?glass:bronze,7,F::Mineral,id=="planter");
        if(id=="lantern")a.light(c,{.94f,.59f,.27f},4.5f,.75f);
    }
    a.put(catalog);
}
void effect(Catalog &catalog,const Profile &p) {
    RecipeBuilder a(p.id,1./p.multiplier);
    if(has(p.id,"rift_smoke")) {
        for(int i=0;i<3;++i) {
            auto &part=a.cone(xyz((i-1)*.21,.10+i*.45,0),.32+i*.1,1.2,.18,{.30f,.24f,.36f},5);
            part.opacity=.12f;part.motion=6.f+i*.37f;
        }
    } else if(has(p.id,"rift_particles")) {
        // Source193185 declares particle emitters, not lightning cards.
        for(int i=0;i<13;++i) {
            const double t=i*2.399963;
            auto &part=a.rock(xyz(std::sin(t)*(1.0+i%3*.23),.2+(i%7)*.31,std::cos(t)*(1.0+i%4*.17)),
                             {.035f,.055f,.035f},{.68f,.57f,.81f},4);
            part.finish=F::Plain;part.opacity=.34f;part.motion=6.1f;
        }
    } else {
        // Bounded authored lightning strokes, in the full source-pose basis.
        // Source card animation/alpha timing is not claimed as reconstructed.
        constexpr std::array points{V{-.55f,0,.04f},V{-.17f,.52f,.16f},V{-.38f,.79f,-.05f},
            V{.15f,1.18f,.03f},V{-.03f,1.48f,-.11f},V{.35f,1.89f,.04f},V{.12f,2.27f,0}};
        for(std::size_t i=1;i<points.size();++i) {
            auto &part=a.beam(posed(p,points[i-1]),posed(p,points[i]),.014,{.72f,.61f,.90f});
            part.opacity=.22f;part.motion=6.1f;
        }
        auto &branch=a.beam(posed(p,points[3]),posed(p,V{.75f,1.55f,.08f}),.009,{.68f,.57f,.85f});
        branch.opacity=.16f;branch.motion=6.1f;
    }
    a.put(catalog);
}
} // namespace
void author_reference_props(Catalog &catalog) {
    if (!landscape_authoring()) return;
    for(const auto &p:profiles) {
        const std::string_view id=p.id;
        if(has(id,"rift_"))effect(catalog,p);
        else if(has(id,"rock_")||has(id,"floater_")||has(id,"overhang_"))rubble(catalog,p);
        else if(has(id,"reaver_")||id=="cannon_base")reaver(catalog,p);
        else small(catalog,p);
    }
}
} // namespace curved::stormglass
