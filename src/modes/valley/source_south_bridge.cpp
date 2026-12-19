#include "modes/valley/source_south_bridge.hpp"
#include "modes/valley/source_survey.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>
namespace curved::valley {
namespace {
constexpr double east=61.13216, north=-1053.30732, elevation=88.37692;
// +Z follows transformed source local +X. The source ADT pitch/roll is
// approximated by a graded deck rather than rotation of the whole prop.
constexpr double direction_east=.4539905, direction_north=-.8910065;
// Source upper-face ray profile (local X, local Z), with the measured
// placement pitch projected into native vertical height. Cross-roll is omitted.
constexpr std::array<std::array<double,2>,15> deck_samples{{
    {{-13.56,1.948}},{{-12.,1.948}},{{-10.,1.960}},{{-8.,2.031}},
    {{-6.,2.333}},{{-4.,2.707}},{{-2.,2.659}},{{0.,2.818}},
    {{2.,2.626}},{{4.,2.433}},{{6.,2.170}},{{8.,2.058}},
    {{10.,1.952}},{{12.,1.944}},{{12.48,1.944}}}};
double deck_height(double z) {
    const double clamped=std::clamp(z,deck_samples.front()[0],deck_samples.back()[0]);
    for(std::size_t i=1;i<deck_samples.size();++i) {
        const auto &a=deck_samples[i-1], &b=deck_samples[i];
        if(clamped<=b[0]) {
            const double source=std::lerp(a[1],b[1],(clamped-a[0])/(b[0]-a[0]));
            return .9953582984*source-.0958457351*clamped+.001640;
        }
    }
    return 0.;
}
double yaw_at(const h3::Space &h) {
    const auto p=h.from_fermi(east,north,elevation);
    const auto q=h.from_fermi(east+direction_east,north+direction_north,elevation);
    const auto v=h.log(p,q);
    const auto f=h.frame(p);
    return std::atan2(h.dot(v,f.east),h.dot(v,f.north));
}
double smooth(double t) { t=std::clamp(t,0.,1.); return t*t*(3.-2.*t); }
MapRecipe recipe(std::shared_ptr<const LandscapeContent> content) {
    auto r=source_survey_recipe(std::move(content));
    auto &layout=*r.layout;
    const auto original=layout.height;
    const h3::Space h(source_survey_curvature);
    const auto center=h.from_fermi(east,north,elevation), ground=h.ground(center);
    const auto axes=h.frame(ground,yaw_at(h));
    const auto up=h.frame(center).up;
    // The fixture's homes select the first local approach component only;
    // they are not source deployment or resurrection positions.
    const auto local_home=h.fermi(h.offset(center,.18884,deck_height(-15.),-15.,yaw_at(h)));
    layout.homes.assign(r.generated_homes,{local_home[0],local_home[1]});
    layout.height=[original,h,ground,axes,up](double e,double n) {
        const double source=original(e,n);
        if(std::abs(e-east)>45. || std::abs(n-north)>45.) return source;
        const auto p=h.from_fermi(e,n), d=h.log(ground,p);
        const double x=h.dot(d,axes.east), z=h.dot(d,axes.north), a=std::abs(z);
        if(a<=10.5 || a>=27. || std::abs(x)>=12.) return source;
        const double weight=smooth((a-10.5)/2.)*(1.-smooth((a-15.)/12.))*(1.-smooth((std::abs(x)-4.)/8.));
        const double ratio=-h.dot(p,up)/up.y;
        const double plane=std::atanh(std::clamp(ratio,-.99,.99))*h.radius();
        const double target=plane+deck_height(z)-.06;
        return std::lerp(source,target,weight);
    };
    r.id="valley:source-south-footbridge";
    r.name="Southern source footbridge fixture";
    r.description="Source pivot with provisional graded deck and bounded terrain approaches";
    return r;
}
}
SourceSouthBridge::SourceSouthBridge(std::shared_ptr<const LandscapeContent> content)
    :terrain(recipe(std::move(content)),720083,source_survey_curvature),
     bridge_center(terrain.space().from_fermi(east,north,elevation)),bridge_yaw(yaw_at(terrain.space())) {
    props.push_back({"valley:south_footbridge_fullscale","Southern source footbridge",bridge_center,bridge_yaw,1.});
}
h3::Vec SourceSouthBridge::local(double x,double y,double z) const {
    return terrain.space().offset(bridge_center,x,y,z,bridge_yaw);
}
h3::Vec SourceSouthBridge::deck(double z) const { return local(.18884,deck_height(z),z); }
h3::Vec SourceSouthBridge::approach(int side) const {
    if(side!=1 && side!=-1) throw std::invalid_argument("footbridge approach side must be -1 or 1");
    return terrain.surface(local(.18884,deck_height(side*15.),side*15.));
}
}
