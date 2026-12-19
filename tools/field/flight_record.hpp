#pragma once
#include "lab.hpp"
#include "arrow_trace.hpp"
#include "sim/world.hpp"
#include <array>
#include <functional>
#include <map>
#include <utility>

namespace curved::field_lab {
// Evaluation only. Pair each physical release and its terminal result by
// projectile sequence, even after the shooter dies or several shots overlap.
// A hostile hit and landing on the exact original focus are separate measures.
// The focus range and velocity are measured here, never sent to a policy.
class Flights {
    struct Trace {
        ArrowTrace detail;
        std::string role;
        RefId focus{};
        int team{};
        bool magic{};
        double range=-1.,rise{},target_speed{},own_speed{};
        std::uint64_t start{};
    };
    struct Band {
        std::uint64_t sent{},hit{},focused{},miss{},shield{},expired{},known{},moving{},moving_hit{};
        J report() const {
            const auto done=hit+miss+shield+expired;
            check(sent>=done,"More flight results than releases");
            return {{"launched",sent},{"resolved",done},{"flying",sent-done},{"hit",hit},
                    {"on_focus",focused},{"known",known},{"miss",miss},{"shield",shield},
                    {"expired",expired},{"moving",moving},{"moving_hit",moving_hit}};
        }
    };
    std::map<std::uint64_t,Trace> open;
    std::array<std::map<std::string,std::array<Band,6>>,2> counts;
    J shots=J::array();
    J aim=J::array();
    J bolts=J::array();
    bool audit=std::getenv("CURVED_AIM_AUDIT")!=nullptr;
    bool magic_audit=std::getenv("CURVED_BOLT_AUDIT")!=nullptr;
    bool detail=false;

    void observe(const World &world,const Projectile &p,ProjectileOutcome event) {
        if(p.siege || p.faction<0 || p.faction>1)return;
        const auto &h=world.terrain().space();
        if(event==ProjectileOutcome::Launch) {
            const auto *a=world.inspect(world.resolve(p.source));
            check(a && a->faction==p.faction,"Missing shooter at release");
            Trace shot;
            shot.role=a->base;shot.team=p.faction;shot.magic=p.magical;
            shot.start=world.stats().ticks;
            shot.own_speed=h.norm(a->velocity_tangent);
            const auto focus=world.learned_controls(a->handle)?a->autonomous_outcome.focus:a->target.ref;
            if(const auto *b=world.inspect(world.resolve(focus));b && b->faction==1-p.faction) {
                shot.focus=focus;
                shot.range=h.dist(a->position,b->position);
                shot.rise=h.dot(h.log(a->position,b->position),h.up(a->position));
                shot.target_speed=h.norm(b->velocity_tangent);
                if(shot.magic?magic_audit:audit)shot.detail.start(world,p,*a,*b);
            }
            check(p.audio_id && open.emplace(p.audio_id,std::move(shot)).second,"Repeated projectile release");
        }
        const auto i=open.find(p.audio_id);
        check(i!=open.end(),"Flight result without a release");
        auto &a=i->second;
        const auto key=a.role+(a.magic?"/magic":"/arrow");
        const unsigned bucket=a.range<0?5:a.range<6?0:a.range<14?1:a.range<22?2:a.range<32?3:4;
        auto &b=counts.at(a.team)[key][bucket];
        if(event==ProjectileOutcome::Launch) {
            ++b.sent;
            return;
        }
        const bool hit=event==ProjectileOutcome::Hit;
        b.hit+=hit;b.miss+=event==ProjectileOutcome::Miss;b.expired+=event==ProjectileOutcome::Expired;
        b.shield+=event==ProjectileOutcome::Shield;
        b.focused+=hit && a.focus && a.focus==p.direct_hit.ref;
        b.known+=a.focus!=0;
        b.moving+=a.target_speed>.25;
        b.moving_hit+=a.target_speed>.25 && hit;
        if(a.detail.full) {
            if(const auto *target=world.inspect(world.resolve(a.focus)))a.detail.sample(world,p,*target);
            auto row=a.detail.row();
            row.update({{"tick",a.start},{"team",a.team},{"role",a.role},{"range",a.range},{"rise",a.rise},
                        {"age",p.age},{"source",p.source},{"focus",a.focus},{"target_speed",a.target_speed},
                        {"own_speed",a.own_speed},{"hit",hit},{"on_focus",hit && a.focus==p.direct_hit.ref},
                        {"shield",event==ProjectileOutcome::Shield},{"span",h.dist(p.launch,p.position)}});
            if(a.magic) {
                row.erase("draw");
                row["power"]=p.charge_fraction;
                bolts.push_back(std::move(row));
            } else aim.push_back(std::move(row));
        }
        if(detail) {
            const auto result=hit?"hit":event==ProjectileOutcome::Expired?"expired":
                              event==ProjectileOutcome::Shield?"shield":"miss";
            shots.push_back({a.start,a.team,key,a.range,a.rise,a.own_speed,a.target_speed,
                p.age,h.dist(p.launch,p.position),result,bool(a.focus && p.direct_hit.ref==a.focus)});
        }
        open.erase(i);
    }

  public:
    void sample(const World &w) {
        if(!audit && !magic_audit)return;
        for(const auto &p:w.projectiles()) {
            auto it=open.find(p.audio_id);
            if(it==open.end() || !it->second.detail.full)continue;
            if(const auto *target=w.inspect(w.resolve(it->second.focus)))it->second.detail.sample(w,p,*target);
        }
    }
    void collect(J &result) {
        if(audit)result["arrow_trace"]=std::exchange(aim,J::array());
        if(magic_audit)result["bolt_trace"]=std::exchange(bolts,J::array());
    }
    void attach(World &world,bool trace=false,std::function<void(const Projectile &)> impact={}) {
        detail=trace;
        world.observe_flight([this,&world,impact=std::move(impact)](const Projectile &shot,ProjectileOutcome event){
            observe(world,shot,event);
            if(impact && event==ProjectileOutcome::Hit)impact(shot);
        });
    }
    J summary(const World &world) const {
        std::size_t live=0;
        for(const auto &p:world.projectiles())if(!p.siege && p.faction>=0 && p.faction<2) {
            check(open.contains(p.audio_id),"Unaccounted live shot");
            ++live;
        }
        check(open.size()==live,"Flight was dropped without resolution");
        J result=J::array();
        for(const auto &side:counts) {
            J table=J::object();
            for(const auto &[key,bands]:side)
                for(const auto &band:bands)table[key].push_back(band.report());
            result.push_back(std::move(table));
        }
        return result;
    }
    J take() { return std::exchange(shots,J::array()); }
};
} // namespace curved::field_lab
