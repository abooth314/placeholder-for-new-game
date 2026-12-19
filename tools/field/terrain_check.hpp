// Reproducible native field and line-of-sight samples for Coppermere.
// Timings are diagnostic. The ordered hashes exclude timings and addresses.
#pragma once
#include "modes/coppermere/battlefield.hpp"
#include "sim/world.hpp"
#include "world/landscape_data.hpp"
#include <bit>
#include <chrono>
#include <iostream>
#include <numbers>
#include <nlohmann/json.hpp>

namespace curved::field_lab {
inline int terrain_check(const std::filesystem::path &root,bool inspect=false,bool walking=false) {
    namespace cp=coppermere;
    namespace fs=std::filesystem;
    const auto assets=root/"assets";
    const auto content=fs::is_directory(assets/"coppermere")?assets/"coppermere":root/"src/modes/coppermere/content";
    auto catalog=load_catalog(assets,{},content,"coppermere:field");
    LandscapeEvaluation scope(catalog.landscape_content);
    using Clock=std::chrono::steady_clock;
    auto start=Clock::now();
    const cp::Battlefield map(catalog);
    const auto &t=map.terrain;
    const auto &layout=*t.recipe().layout;
    const auto &h=t.space();
    if(inspect) {
        nlohmann::json points;
        std::cin>>points;
        if(!points.is_array() || points.size()>(walking?64:8192))throw std::invalid_argument("Invalid sample set");
        for(const auto &row:points) {
            const auto v=(walking?row.at("position"):row).get<std::array<double,4>>();
            const h3::Vec point{v[0],v[1],v[2],v[3]};
            if(!h.valid(point))throw std::invalid_argument("Invalid hyperboloid point");
            bool walkable=false;
            const auto surface=t.surface(point,walkable);
            const auto base=h.ground(point);
            const double bed=t.height(base),level=t.water_level_at(base);
            nlohmann::json result={{"walkable",walkable},{"contact",t.ground_contact(point)},
                {"distance",h.dist(surface,point)},{"height",h.height(point)},{"bed",bed},
                {"level",level},{"flooded",t.flooded(base,bed)},{"component",t.component(t.nearest(point))}};
            if(walking) {
                // Isolated motion fixture, outside the match. Retain the map's
                // authored colliders. There are no other actors or controllers.
                auto world=std::make_unique<World>(catalog,t,false,30,std::span(map.props),false);
                world->ai=world->combat=false;
                world->reinforce_rate=0;
                const auto unit=row.at("class").get<std::string>();
                const auto &definition=catalog.units.at(unit);
                const auto body=world->spawn(unit,0,map.starts[0].muster);
                if(!body || !world->possess(body))throw std::runtime_error("Cannot start walk fixture");
                result["clear"]=world->position_clear(point,definition.radius,body);
                result["supported"]=world->supported(point,definition.radius);
                const double height=std::max(1.9,2.*definition.radius);
                std::vector<const WorldObject *> neighbors;
                for(const auto &object:world->objects()) {
                    if(!object.enabled || object.colliders.empty() ||
                       h.dist(point,object.position)>object.collision_bound+height+definition.radius+1.)continue;
                    neighbors.push_back(&object);
                    const auto under=h.exp(point,h.up(point)*-.006);
                    if(object_body_overlap(object,h,under,definition.radius,height,true))
                        result["contacts"].push_back({object.base,object.name,object.colliders.size()});
                }
                const auto clear=[&](h3::Vec q) {
                    if(!t.body_clear(q,height))return false;
                    for(const auto *object:neighbors)
                        if(object_body_overlap(*object,h,q,definition.radius,height,true))return false;
                    return true;
                };
                result["air_clear"]=clear(point);
                for(unsigned i=0;i<16;++i) {
                    if(!world->relocate_actor(body,point))throw std::runtime_error("Cannot restore measured pose");
                    const double yaw=i*std::numbers::pi/8.;
                    PlayerIntent input;
                    input.facing=true;input.facing_yaw=yaw;
                    input.north=std::cos(yaw);input.east=std::sin(yaw);
                    world->player_intent(input);
                    nlohmann::json step=nlohmann::json::array();
                    for(double r:{.22,1.,2.5}) {
                        const auto at=h.offset(point,0.,0.,r,yaw);
                        auto support=world->walking_surface(at,point,definition.radius);
                        step.push_back(support && world->position_clear(*support,definition.radius,body));
                    }
                    for(unsigned tick=1;tick<=18;++tick) {
                        world->step();
                        const auto *actor=world->inspect(body);
                        if(!actor)throw std::runtime_error("Lost walk fixture");
                        if(tick==3 || tick==18)
                            step.push_back(h.dist(h.ground(point),h.ground(actor->position)));
                        if(tick==18) {
                            const auto travel=h.log(point,actor->position);
                            step.push_back(h.dot(travel,h.frame(point,yaw).north));
                            step.push_back(actor->airborne);
                            step.push_back(actor->contact_support);
                            step.push_back(actor->moving);
                            step.push_back(actor->step_target.has_value());
                            for(double dy:{-.006,0.,.001,.006,.02,.05}) {
                                const auto q=h.offset(point,0.,0.,8./900.,yaw);
                                step.push_back(clear(h.lift(h.ground(q),h.height(point)+dy)));
                            }
                        }
                    }
                    result["steps"].push_back(step);
                }
            }
            std::cout<<result.dump()<<'\n';
        }
        return 0;
    }
    const auto seconds=[&]{
        const auto end=Clock::now();
        const double dt=std::chrono::duration<double>(end-start).count();
        start=end;
        return dt;
    };
    nlohmann::json result;
    result["build_seconds"]=seconds();
    std::uint64_t hash=14695981039346656037ull;
    const auto mix=[&](double value) {
        hash=(hash^std::bit_cast<std::uint64_t>(value))*1099511628211ull;
    };
    const auto pin=[&](const char *name,std::size_t n) {
        const auto wall=seconds();
        result[name]={{"count",n},{"hash",std::to_string(hash)},{"seconds",wall}};
        hash=14695981039346656037ull;
    };
    const auto &nodes=t.nodes();
    for(const auto &node:nodes) {
        mix(node.point.t);mix(node.point.x);mix(node.point.y);mix(node.point.z);
        mix(node.sample.walkable);mix(node.edges.size());
        for(const auto &e:node.edges){mix(e.node);mix(e.length);}
    }
    pin("topology",nodes.size());
    // Include dry banks, exterior cells, the hills and both gate approaches.
    for(auto zone:{"map","inner","west","east"}) {
        const std::string_view area=zone;
        const double origin=area=="west"?-287.:area=="east"?287.:0.;
        const double width=area=="map"?444.:area=="inner"?195.:98.;
        const double depth=area=="map"?285.:area=="inner"?142.:130.;
        constexpr int rows=240,columns=450;
        for(int i=0;i<rows;++i) for(int j=0;j<columns;++j) {
            const double e=origin+width*((j+.437)*2/columns-1);
            const double n=depth*((i+.215)*2/rows-1);
            mix(layout.height(e,n));
            mix(layout.inside_boundary(e,n));
        }
        pin(zone,rows*columns);
    }
    unsigned clear=0;
    constexpr int rays=10000;
    for(unsigned i=0;i<rays;++i) {
        auto a=nodes[(i*373u+91)%nodes.size()].point;
        auto b=nodes[(i*47u+1727)%nodes.size()].point;
        const double distance=h.dist(a,b);
        if (distance>120.) b=h.interpolate(a,b,120./distance);
        const bool open=t.line_of_sight(h.offset(a,0,1.55,0),h.offset(b,0,1.23,0));
        mix(open);clear+=open;
    }
    pin("sight",rays);
    result["clear"]=clear;
    std::cout<<result.dump()<<std::endl;
    return 0;
}
} // namespace curved::field_lab
