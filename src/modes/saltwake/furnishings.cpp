#include "modes/saltwake/battlefield.hpp"
#include "modes/saltwake/furnishing-survey.hpp"
#include "modes/saltwake/recipe.hpp"
#include "world/structure.hpp"
#include <numbers>
#include <map>

namespace curved::saltwake {
namespace {
struct FurnitureArt {
    Recipe r;furnishing::Model m;
    V wood{.32f,.24f,.17f},metal{.30f,.34f,.34f},bone{.72f,.68f,.52f};
    FurnitureArt(const furnishing::Model &model):r(model.asset),m(model){for(auto &x:m.center)x*=m.basis;for(auto &x:m.size)x*=m.basis;}
    V q(double x,double y,double z) const {return xyz(m.center[0]+x*m.size[0],m.center[1]+(y-.5)*std::max(.02,m.size[1]),m.center[2]+z*m.size[2]);}
    void box(double x,double y,double z,double w,double h,double d,V color,bool solid=false,float tint=0) {
        auto &p=r.box(q(x,y,z),xyz(std::max(.005,w*m.size[0]),std::max(.005,h*m.size[1]),std::max(.005,d*m.size[2])),color,F::Plain,solid,A::Furniture);p.tint=tint;
    }
    void beam(double x,double y,double z,double xx,double yy,double zz,double width,V color) {
        r.beam(q(x,y,z),q(xx,yy,zz),std::max(.006,width*std::min(m.size[0],m.size[2])),color);
    }
    void cloth(double y,double width=.88,double depth=.90) {box(0,y,0,width,.05,depth,linen,false,.32f);}
    void legs(double top,bool solid=true) {for(double x:{-.4,.4})for(double z:{-.4,.4})box(x,top*.5,z,.09,top,.09,wood,solid);}
    void author() {
        const std::string_view f(m.family);const double back=m.back;
        if(f=="bunk"||f=="bed") {
            for(double x:{-.45,.45})for(double z:{-.46,.46})box(x,.5,z,.09,1.,.08,wood,true);
            for(double y:f=="bunk"?std::vector{.16,.66}:std::vector{.30}) {
                box(0,y-.04,0,.97,.10,.98,wood,true);cloth(y+.03);
                box(0,y+.08,-.32,.62,.06,.20,cream);
                for(double x:{-.45,.45})beam(x,y+.12,-.46,x,y+.12,.46,.025,wood);
            }
        } else if(f=="hammock") {
            for(unsigned i=0;i<8;++i) {
                const double a=-.46+i*.115,b=a+.115,ya=.84-.45*(1.-a*a/(.46*.46)),yb=.84-.45*(1.-b*b/(.46*.46));
                r.triangle(q(-.42,ya,a),q(.42,ya,a),q(.42,yb,b),linen,F::Weave,.20f);
                r.triangle(q(-.42,ya,a),q(.42,yb,b),q(-.42,yb,b),linen,F::Weave,.20f);
            }
            for(double z:{-.46,.46}) {
                beam(-.48,.84,z,.48,.84,z,.035,wood);
                for(double x:{-.42,.42})beam(x,.84,z,0,1.,z*1.07,.012,bone);
            }
        } else if(f=="chair"||f=="throne") {
            // These source-scale seats have no validated collision/seat proxy.
            // Keep the historical boss anchor; do not displace his much wider
            // native body merely because a decorative chair back is nearby.
            legs(.40,false);box(0,.40,0,.88,.12,.84,wood);box(0,.48,0,.70,.07,.68,linen,false,.4f);
            const double rear=back*.35;box(0,.73,rear,.70,.48,.08,wood);
            for(double x:{-.38,.38}) {
                box(x,.59,0,.09,.10,.75,wood);
                beam(x,.54,rear,x,.90,rear,.035,bone);
                if(f=="throne") {
                    beam(x,.78,rear,x*1.22,.93,rear*.7,.065,bone);
                    beam(x*1.22,.93,rear*.7,x*.80,1.,rear*.80,.035,bone);
                    r.triangle(q(x,.86,rear),q(x*1.25,.99,rear*.45),q(x*.45,.92,rear),bone,F::Mineral);
                }
            }
            r.triangle(q(-.35,.93,rear),q(.35,.93,rear),q(0,1.,rear),f=="throne"?bone:wood,F::Plain);
        } else if(f=="table"||f=="bench"||f=="maptable") {
            if(f=="maptable") {
                r.cone(q(0,.02,0),m.size[0]*.40,m.size[1]*.48,m.size[0]*.46,metal,8,F::Mineral,true);
                box(0,.54,0,.72,.025,.72,linen);
                for(double x:{-.38,.38})for(double z:{-.38,.38}) {
                    beam(x,.12,z,x*1.05,.63,z,.07,bone);beam(x*1.05,.63,z,x*.9,.88,z*.92,.05,bone);
                    beam(x*.9,.88,z*.92,x*.68,1.,z*.70,.025,bone);
                }
            } else {legs(.83);box(0,.91,0,1.,.18,1.,wood,true);if(f=="table")cloth(.996,.42,.56);}
        } else if(f=="bookcase"||f=="shelf") {
            for(double x:{-.46,.46})box(x,.5,0,.08,1.,1.,wood,true);
            box(0,.5,-.46,1.,1.,.07,wood,true);
            for(double y:{.03,.32,.63,.97})box(0,y,0,1.,.045,1.,wood,true);
            for(unsigned row=0;row<3;++row)for(unsigned book=0;book<7;++book)
                box(-.36+book*.12,.17+row*.31,.18,.07,.20,.36,book%3?V{.36f,.25f,.22f}:V{.30f,.36f,.35f});
        } else if(f=="rack"||f=="shieldrack") {
            for(double x:{-.43,.43})box(x,.48,0,.10,.96,.12,wood,true);
            for(double y:{.20,.76})box(0,y,0,.96,.08,.12,wood,true);
            for(double x:{-.28,0.,.28}) {
                beam(x,.06,.14,x*.8,.98,.14,.018,metal);
                if(f=="shieldrack")r.rock(q(x,.59,.20),xyz(m.size[0]*.13,m.size[1]*.24,std::max(.008,m.size[2]*.10)),metal,8);
                else r.triangle(q(x-.10,.83,.14),q(x+.10,.83,.14),q(x,.99,.14),bone,F::Mineral);
            }
        } else if(f=="rug") {
            box(0,.5,0,1.,1.,1.,V{.43f,.31f,.26f},false,.3f);
            for(double side:{-.45,.45})box(side,.56,0,.07,.20,.96,bone);
        } else if(f=="banner") {
            box(0,.98,0,1.,.035,.30,metal);
            r.triangle(q(-.46,.96,0),q(.46,.96,0),q(.34,.15,0),linen,F::Weave,.8f);
            r.triangle(q(-.46,.96,0),q(.34,.15,0),q(-.34,.15,0),linen,F::Weave,.8f);
            r.triangle(q(-.34,.15,0),q(.34,.15,0),q(0,0,0),linen,F::Weave,.8f);
            r.triangle(q(0,.79,.08),q(.18,.44,.08),q(-.18,.44,.08),bone,F::Plain);
        } else if(f=="barrel"||f=="fuel") {
            const double radius=std::min(m.size[0],m.size[2])*.47;
            // The Refinery oil drum's pinned material and footage are rust-red.
            const V body=m.id==198372?V{.43f,.15f,.10f}:metal;
            const V bands=m.id==198372?V{.38f,.23f,.16f}:bone;
            r.cone(q(0,0,0),radius,m.size[1],radius,body,12,F::Mineral,true);
            for(double y:{.12,.84})r.cone(q(0,y,0),radius*1.04,std::max(.008,m.size[1]*.04),radius*1.04,bands,12);
            if(f=="fuel")box(0,.51,.46,.30,.45,.08,patina);
        } else if(f=="panel"||f=="gauge") {
            box(0,.47,0,.9,.82,.9,metal,true);
            for(double x:{-.28,.27}) {
                r.rock(q(x,.73,.48),xyz(m.size[0]*.16,m.size[1]*.11,std::max(.005,m.size[2]*.035)),bone,10);
                beam(x,.73,.51,x+.08,.81,.51,.015,coal);
            }
            box(-.22,.23,.49,.14,.10,.05,copper);box(.23,.23,.49,.14,.10,.05,patina);
        } else if(f=="crate") {
            box(0,.5,0,.94,.94,.94,wood,true);
            for(double y:{.08,.92})box(0,y,.49,1.,.12,.06,bone);
            beam(-.45,.12,.49,.45,.88,.49,.035,bone);
        } else if(f=="brazier") {
            r.cone(q(0,0,0),m.size[0]*.25,m.size[1]*.61,m.size[0]*.45,metal,8,F::Mineral);
            r.cone(q(0,.60,0),m.size[0]*.48,std::max(.01,m.size[1]*.06),m.size[0]*.48,bone,8);
            auto &flame=r.part(Primitive::Flame,q(0,.65,0),xyz(m.size[0]*.70,m.size[1]*.35,m.size[2]*.70),amber);flame.motion=6.;flame.opacity=.88f;
            r.light(q(0,.88,0),amber,3.f);
        } else if(f=="globe") {
            r.rock(q(0,.65,0),xyz(m.size[0]*.40,m.size[1]*.35,m.size[2]*.40),patina,12);
            box(0,.08,0,.70,.12,.70,wood);beam(0,.12,0,0,.65,0,.04,bone);
        } else if(f=="lamp"||f=="torch") {
            if(m.id==194952) {
                box(0,.12,.27,.34,.24,.34,metal,true);
                beam(0,.12,.27,0,.98,.27,.09,metal);
                beam(0,.89,.27,0,.89,-.35,.065,metal);
                beam(0,.89,-.32,0,.64,-.32,.018,bone);
                box(0,.57,-.32,.36,.20,.30,metal);
                box(0,.57,-.49,.20,.12,.03,amber);
                r.light(q(0,.58,-.32),amber,2.f);
            } else if(f=="lamp") {
                beam(0,.08,0,0,.70,0,.06,wood);
                box(0,.64,0,.7,.52,.7,metal);
                box(0,.66,.38,.50,.32,.04,amber);
                r.light(q(0,.88,0),amber,2.f);
            } else {
                beam(0,.08,0,0,.70,0,.06,wood);
                r.cone(q(0,.69,0),m.size[0]*.35,m.size[1]*.31,.005,amber,7);
                r.light(q(0,.88,0),amber,2.f);
            }
        }
    }
};
}
void author_furnishings(Catalog &catalog) {
    if (!landscape_authoring()) return;for(const auto &m:furnishing::models){FurnitureArt art(m);art.author();art.r.put(catalog);}}

void Battlefield::dress_furnishings(Catalog &catalog) {
    LandscapeEvaluation content_scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content : nullptr);
    author_furnishings(catalog);const auto space=authoring_space();
    std::map<unsigned,WorldObject> parents;
    for(const auto &spec:{std::pair{307597u,"saltwake:pearl_works"},std::pair{307449u,"saltwake:cinder_works"},
        std::pair{116785u,"saltwake:copperworks"},std::pair{107091u,"saltwake:brine_station"},std::pair{306811u,"saltwake:dock_ship"}}) {
        const auto it=std::ranges::find(props,spec.second,&PropPlacement::visual);
        if(it==props.end())continue;
        WorldObject object;object.position=it->position;object.yaw=it->yaw;object.scale=it->scale/world_scale;
        object.walk_surfaces=recipe_walk_surfaces(catalog.visuals.at(it->visual),it->scale/world_scale);parents.emplace(spec.first,std::move(object));
    }
    for(const auto &p:furnishing::placements) {
        if(p.parent==307812||p.parent==307818)continue;
        const auto plan=source_site(p.point[0],p.point[1]);const auto source=space.from_fermi(plan[0],plan[1],p.point[2]*.22);
        auto native=source;double adjustment=0;bool placed=true;std::string reason="source pose";
        const std::string_view family(p.family);
        if(p.floor>-9999&&family!="banner"&&family!="torch"&&family!="lamp") {
            const auto desired=space.from_fermi(plan[0],plan[1],p.floor*.22);double best=.66;
            if(const auto parent=parents.find(p.parent);parent!=parents.end())
                for(const auto floor:structure_supports(parent->second,space,desired)) {
                    const double shift=space.height(floor)-space.height(desired);
                    if(std::abs(shift)<best){best=std::abs(shift);adjustment=shift;}
                }
            placed=best<.66;
            reason=placed?"native floor adaptation":"source floor is outside the fitted native supports";
            native=space.lift(space.ground(source),space.height(source)+adjustment);
        }
        if(placed) {
            const auto next=source_site(p.point[0]+p.direction[0],p.point[1]+p.direction[1]);
            const double yaw=heading(space,native,space.from_fermi(next[0],next[1]));
            const int team=p.parent==307597?0:p.parent==307449?1:-1;
            place(p.asset,p.family,native,yaw,p.scale,team);
        }
        furnishing_audit.push_back({p.id,source,native,adjustment*world_scale,placed,reason});
    }
}

std::span<const ShipArtPart> ship_art_parts(unsigned team) {
    const auto make=[](unsigned t) {
        std::vector<ShipArtPart> result;
        if(t)result.assign(horde_ship_parts.begin(),horde_ship_parts.end());else result.assign(alliance_ship_parts.begin(),alliance_ship_parts.end());
        for(const auto &p:furnishing::placements)if(p.parent==(t?307818u:307812u)) {
            std::array offset{p.point[1]*.22,p.point[2]*.22,-p.point[0]*.22};
            if(t&&p.floor>-9999&&std::string_view(p.family)!="banner")offset[1]+=horde_deck_at(offset[2])-p.floor*.22;
            result.push_back({p.asset,offset,p.scale,p.yaw});
        }
        return result;
    };
    // Assets in these records borrow strings from the selected content set.
    // A process-wide vector would retain pointers into a released catalog.
    const auto &parts=team ? landscape_cached("saltwake/ship-art/horde",[&]{return make(1);})
                           : landscape_cached("saltwake/ship-art/alliance",[&]{return make(0);});
    return std::span<const ShipArtPart>(parts);
}
}
