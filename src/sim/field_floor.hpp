#pragma once
#include "ai/field_query.hpp"
#include "sim/world.hpp"
#include <cmath>
#include <numbers>

namespace curved::field_floor {
// An admitted survey is local to the body that asked. Never carry a ring
// across a rejected request, another kind of reply or a change of geometry.
inline bool fresh(const Actor &body,const combat_ai::AutonomousObservation &o,
                  const combat_ai::SenseRequest &request,std::uint64_t tick) {
    namespace ai=combat_ai;
    namespace field=ai::field;
    const auto &reply=body.combat_terrain;
    const auto &s=o.self;
    // A trip between flag stands has no departure gate. The current goal
    // must still be bound when the floor measurement is returned.
    return request.kind==ai::SenseKind::Floor && (s[field::GateOpen] || s[ai::AutoContextBegin]) && reply &&
           reply->tick==tick && reply->request.kind==request.kind &&
           s[field::TerrainKind]==float(request.kind) && s[field::TerrainStatus]==float(reply->status) &&
           (reply->status==ai::TerrainReply::Ready || reply->status==ai::TerrainReply::NoSupport);
}

// A pilot can be standing on a steep hillside after a landing or descent.
// A normal graph route cannot start there. Test the same directional
// downhill support available to the player in steps of at most 10 cm.
// No path is installed and no collision, stamina or travel check is waived.
inline bool descent(const World &world,h3::Vec from,h3::Vec to,double radius) {
    const auto &space=world.terrain().space();
    const auto a=space.ground(from),b=space.ground(to);
    const int steps=std::max(1,int(std::ceil(space.dist(a,b)/.10)));
    auto previous=from;
    for(int i=1;i<=steps;++i) {
        const auto at=space.interpolate(a,b,double(i)/steps);
        const auto next=world.walking_surface(at,previous,radius,nullptr,nullptr,true);
        if(!next)return false;
        previous=*next;
    }
    return true;
}

// Only static obstacles enter a floor measurement. Live bodies remain part
// of normal movement and perception, including the rules for concealment.
template<class Segment> void survey(const World &world,const Actor &body,double radius,
                                    combat_ai::AutonomousObservation &o,Segment segment) {
    namespace field=combat_ai::field;
    const auto &terrain=world.terrain();
    const auto &space=terrain.space();
    const auto from=body.position;
    const bool hillside=!body.airborne && !body.step_target && !body.water.swimming() &&
        !world.supported(from,radius) && terrain.ground_contact(from) &&
        space.dist(from,terrain.surface(from))<1e-5;
    for(unsigned j=0;j<8;++j) {
        const double angle=j*std::numbers::pi/4;
        const auto clear=[&](double distance) {
            const auto at=space.offset(from,std::sin(angle)*distance,0.,std::cos(angle)*distance,body.yaw);
            if(hillside)return descent(world,from,at,radius);
            const auto floor=world.walking_surface(at,from,radius);
            return floor && segment(from,*floor,radius);
        };
        o.self[field::footing_near+j]=clear(.32);
        o.self[field::footing_far+j]=o.self[field::footing_near+j] && clear(1.65);
    }
    o.self[field::footing_sample]=1;
}
} // namespace curved::field_floor
