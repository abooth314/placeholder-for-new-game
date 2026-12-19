#pragma once
#include "modes/valley/source_south_bridge.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <iostream>
#include <span>
#include <stdexcept>

inline void probe_south_footbridge(const curved::Catalog &catalog) {
    const curved::valley::SourceSouthBridge fixture(catalog.landscape_content);
    const auto &terrain=fixture.terrain;
    const auto &space=terrain.space();
    curved::World world(catalog,terrain,false,4,std::span(fixture.props),false);
    world.ai=world.combat=false;
    world.reinforce_rate=0;
    for(double z : {-13.,-12.,-10.,-8.,-6.,-4.,-2.,0.,2.,4.,6.,8.,10.,12.}) {
        const auto desired=fixture.deck(z);
        const auto support=world.walking_surface(desired,desired,.58);
        if(!support || space.dist(*support,desired)>=.2 || !world.position_clear(*support,.58) ||
           world.acoustic_footing(*support).object != &world.objects().front())
            throw std::runtime_error("Southern source footbridge lacks clear authored deck support");
    }
    const auto first=fixture.approach(-1), last=fixture.approach(1);
    const auto actor=world.spawn("core:swordsman",0,first);
    if(!actor || !world.possess(actor) || space.dist(world.inspect(actor)->position,first)>=.5)
        throw std::runtime_error("Southern source footbridge approach rejected infantry");
    for(const auto goal : {last,first}) {
        if(!world.move_to(actor,goal)) {
            for(const auto &failure:world.path_failure_details())
                std::cerr << "footbridge path failure " << failure.reason
                          << " graph=" << failure.search.graph_nodes
                          << " reached=" << failure.search.reached_nodes << '\n';
            throw std::runtime_error("Southern source footbridge route disconnected");
        }
        unsigned ticks=0;
        while(ticks<3500 && space.dist(world.inspect(actor)->position,goal)>.6) {
            world.step(); ++ticks;
        }
        if(space.dist(world.inspect(actor)->position,goal)>.6 || world.inspect(actor)->airborne)
            throw std::runtime_error("Infantry could not cross southern source footbridge");
        std::cout << "Southern source footbridge crossing: " << ticks << " ticks\n";
    }
}
