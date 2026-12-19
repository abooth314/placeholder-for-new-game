#pragma once
#include "modes/valley/source_bunkers.hpp"
#include "modes/valley/source_banners.hpp"
#include "sim/world.hpp"
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

namespace curved::valley {
// Opt-in diagnostic. Caller must register source survey and bunker pack data.
inline void source_bunker_probe(const Catalog &catalog) {
    const auto check=[](bool ok,const std::string &message) { if(!ok) throw std::runtime_error(message); };
    constexpr std::array<std::array<double,3>,8> route{{
        {0,-1.355,11.594},{0,-1.355,-6},{0,2.084,-12.67},{0,5.523,-19.34},
        {0,5.523,-20},{-5.031,9.0845,-20},{-10.062,12.646,-20},{-14,12.646,-12}}};
    constexpr std::array<std::array<double,3>,4> source_positions{{
        {-120.47917,994.07940,51.01985}, {-167.73112,891.78839,39.29643},
        {110.67904,541.74737,43.74503}, {204.41536,178.30596,27.75694}}};
    const SourceBanners banners(catalog.landscape_content);
    constexpr std::array banner_ids{SourceAnchor::DunBaldarNorthBunker, SourceAnchor::DunBaldarSouthBunker,
                                    SourceAnchor::IcewingBunker, SourceAnchor::StonehearthBunker};
    for(std::size_t i=0;i<source_positions.size();++i) {
        SourceBunkers fixture(catalog.landscape_content, i);
        auto &terrain=fixture.terrain;
        const auto &space=terrain.space();
        World world(catalog,terrain,false,4,std::span(fixture.props),false);
        world.ai=world.combat=false; world.reinforce_rate=0;
        const auto name=fixture.props[i].name;
        const auto actual=space.fermi(fixture.centers[i]);
        for(std::size_t axis=0;axis<3;++axis)
            check(std::abs(actual[axis]-source_positions[i][axis])<.001,name+" pivot differs from the source record");
        std::array<h3::Vec,route.size()> points;
        for(std::size_t j=0;j<route.size();++j) {
            const auto &p=route[j]; const auto desired=fixture.local(i,p[0],p[1],p[2]);
            const auto support=world.walking_surface(desired,desired,.58);
            check(bool(support) && space.dist(*support,desired)<.25 && world.position_clear(*support,.58),
                  name+" waypoint "+std::to_string(j)+" lacks clear native support");
            points[j]=*support;
        }
        const auto eye=space.offset(points.back(),0,1.7,0);
        check(world.precipitation_blocked(eye,space.height(space.offset(eye,0,30,0))),name+" roof lacks cover");
        const auto start=fixture.approach(i);
        const auto actor=world.spawn("core:swordsman",0,start);
        check(bool(actor) && world.possess(actor) && space.dist(world.inspect(actor)->position,start)<.5,
              name+" approach cannot spawn infantry");
        const auto travel=[&](h3::Vec goal,std::size_t waypoint) {
            check(world.move_to(actor,goal),name+" path rejected at waypoint "+std::to_string(waypoint));
            for(int t=0;t<3500 && space.dist(world.inspect(actor)->position,goal)>.6;++t) world.step();
            check(space.dist(world.inspect(actor)->position,goal)<=.6 && !world.inspect(actor)->airborne,
                  name+" movement failed at waypoint "+std::to_string(waypoint));
        };
        for(std::size_t j=0;j<points.size();++j) travel(points[j],j);
        const auto banner=banners.get(space,banner_ids[i]);
        check(banner.has_value(),name+" reconstructed banner anchor is missing");
        const auto banner_support=world.walking_surface(banner->point,banner->point,.58);
        check(banner_support && space.dist(*banner_support,banner->point)<.35 &&
                  world.position_clear(*banner_support,.58) &&
                  world.acoustic_footing(*banner_support).object==&world.objects()[i],
              name+" reconstructed banner lacks clear upper-floor support");
        travel(*banner_support,points.size()+1);
        travel(points.back(),points.size()-1);
        for(std::size_t j=points.size()-1;j-->0;) travel(points[j],j);
        travel(start,points.size());
        world.release(); check(world.kill(actor),name+" fixture cleanup failed"); world.step();
    }
}
}
