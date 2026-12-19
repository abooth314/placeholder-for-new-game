#include "view/character_aim.hpp"
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace curved;
namespace {
void require(bool ok,const char *reason) {
    if(!ok)throw std::runtime_error(reason);
}
struct Results {
    unsigned runs=0,previews=0,contacts=0;
    double raw=0,preview=0,impact=0;
};
double error(const Camera &view,h3::Vec p) {
    const auto q=CameraRig::project(p,view,1920,1080);
    return q.visible?std::hypot(q.x-960,q.y-540):1.e6;
}
void trial(const Catalog &catalog,const Terrain &terrain,const char *role,double range,double pitch,
           double boom,bool reflected,Results &stats) {
    auto world=std::make_unique<World>(catalog,terrain,false);
    auto &w=*world;
    w.ai=false;w.reinforce_rate=0;
    const auto &h=terrain.space();
    const auto feet=terrain.surface(h.from_fermi(-2.,3.));
    constexpr double yaw=.71;
    const auto at=terrain.surface(h.offset(feet,0,0,range,yaw));
    const auto source=w.spawn(role,0,feet),target=w.spawn("core:archer",1,at);
    require(source && target && w.teleport(source,feet) && w.teleport(target,at) &&
            w.set_relation(0,1,-1,true) && w.possess(source),"Invalid player pair");
    CameraRig rig;
    rig.follow=true;rig.reflected_chart=reflected;
    rig.first_person=boom==0;rig.distance=boom;rig.collision_distance=boom;
    rig.pitch=rig.first_person?pitch:.33-pitch;
    const auto frame=[&](h3::Vec p) {
        rig.target=h.offset(p,0,rig.first_person?rig.eye_height:rig.orbit_height,0);
        rig.yaw=h.transport_yaw(p,rig.target,yaw)-std::numbers::pi;
        const auto close=rig.obstructed_character_view(h,16./9,false);
        return close?*close:character_aim::view(rig,w,16./9);
    };
    const auto tick=[&](bool primary=false) {
        frame(w.inspect(source)->position);
        PlayerIntent i;
        i.facing=true;i.facing_yaw=yaw;
        i.facing_pitch=rig.aim_elevation(false);
        i.blade_parallax=character_aim::parallax(rig,w);
        i.primary=primary;w.player_intent(i);w.step();
    };
    for(int j=0;j<20;++j)tick();
    for(unsigned stroke=0;stroke<2;++stroke) {
        const auto view=frame(w.inspect(source)->position);
        const auto sight=w.weapon_aim();
        const bool preview=sight.target==target && sight.point && sight.contact==AimContact::Hostile;
        const double miss=preview?error(view,*sight.point):1.e6;
        if(preview && boom>=rig.minimum_orbit_clearance)
            stats.raw=std::max(stats.raw,error(rig.view(h,16./9),*sight.point));
        stats.preview=std::max(stats.preview,miss);
        stats.previews+=preview;
        double impact=1.e6;
        const auto before=w.stats().blade_contacts;
        for(int k=0;k<50;++k) {
            const auto p=w.inspect(source)->position;
            const auto elapsed=w.inspect(source)->weapon.elapsed;
            tick(k==0);
            for(const auto &e:w.events())
                if(e.faction==0 && e.kind==Feedback::Impact) {
                    const auto &a=*w.inspect(source);
                    const double u=std::clamp((a.weapon.contact_at-elapsed)/limits::step,0.,1.);
                    const auto origin=h.interpolate(p,a.position,u);
                    impact=error(frame(origin),e.position);
                    if(impact>1.)std::cerr<<"  substep "<<u<<" forward "<<h.dist(p,a.position)
                        <<" look "<<a.weapon.pitch<<" elapsed "<<a.weapon.contact_at<<" at "
                        <<h.dist(h.offset(origin,0,rig.eye_height,0),e.position)<<'\n';
                }
        }
        const auto count=w.stats().blade_contacts-before;
        stats.impact=std::max(stats.impact,impact);
        stats.contacts+=unsigned(count);++stats.runs;
        if(!preview || count!=1 || miss>1.0 || impact>1.0) {
            std::cerr<<"geometry "<<(h.flat()?"flat":h.spherical()?"sphere":"hyperbolic")
                <<" "<<role<<" range "<<range<<" pitch "<<pitch<<" boom "<<boom<<" mirror "<<reflected
                <<" stroke "<<stroke<<" centers "<<miss<<" "<<impact<<" count "<<count<<'\n';
        }
    }
}
}
int main(int argc,char **argv) {
    try {
        require(argc==2,"Expected project root");
        const std::filesystem::path root=argv[1];
        const auto c=load_catalog(root/"assets",root/"user");
        auto recipe=c.maps[0];recipe.relief=0;recipe.rolling_hills=false;
        bool passed=true;
        for(auto geometry:{h3::Geometry::Flat,h3::Geometry::Hyperbolic,h3::Geometry::Spherical}) {
            recipe.geometry=geometry;recipe.curvature_radius=96;
            recipe.closed_ground=geometry==h3::Geometry::Spherical;
            const Terrain terrain(recipe,8147);
            for(double boom:{0.,.85,2.25,6.,16.}) {
                Results s;
                for(const auto *role:{"core:swordsman","core:infiltrator","core:oathkeeper"})
                    for(double range:{1.55,2.12})
                        for(double pitch:{-.13,-.36})trial(c,terrain,role,range,pitch,boom,range<2.,s);
                std::cout<<"geometry "<<int(geometry)<<" boom "<<boom<<" trials "<<s.runs<<" preview "<<s.previews
                    <<" contact "<<s.contacts<<" max px raw "<<s.raw<<" preview "<<s.preview<<" impact "<<s.impact<<'\n';
                passed &= s.runs==s.previews && s.contacts==s.runs && s.preview<1. && s.impact<1.;
            }
        }
        require(passed,"Off-center melee contact");
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
