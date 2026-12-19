#pragma once
#include "lab.hpp"
#include "ai/field_query.hpp"
#include <algorithm>

namespace curved::field_lab {
// Counts refer to decisions in the same nearest-visible-foe distance bin.
// Accepted actions describe the preceding feedback window. Keep them
// separate from the current requests. No diagnostic feeds an action back.
struct ContactBand {
    unsigned n=0,seen=0,combat=0,travel=0,patient=0,usable=0,claims=0,hurt=0;
    unsigned farther=0,mounted=0,fighting_aboard=0,release_mount=0,offered=0;
    unsigned draw=0,shoot=0,primary=0,ready=0,skill=0,with_friends=0,alone=0;
    unsigned taken=0,released=0,stalled=0,passing_goal=0,open=0,alternatives=0;
    unsigned detours=0,corrected=0,adjust_jump=0,adjust_floor=0;
    unsigned floor_queries=0,clearance_samples=0,steering=0;
    double focus_distance=0,margin=0,bias=0,goal_distance=0,exposure=0;
    void record(const ai::AutonomousObservation &o,const ai::AutonomousOutput &out,const field::Decision &d) {
        const auto &p=d.planning;
        const auto &f=d.dispatch;
        const auto request=[&](unsigned t){return out.request_logits[t]>0;};
        const auto mask=[&](unsigned t){return bool(o.trigger_mask&(1u<<t));};
        const auto accepted=[&](unsigned t){return bool(o.typed.self.accepted&(1u<<t));};
        ++n;
        floor_queries+=d.requested_footing;
        clearance_samples+=o.self[field::footing_sample]>0;
        steering+=d.steered;
        if(d.detour.back()) {
            ++detours;
            corrected+=std::hypot(d.detour_bids[0],d.detour_bids[1])>.05f;
            adjust_jump+=request(ai::AutoJump) && mask(ai::AutoJump);
            adjust_floor+=d.probe==ai::SenseKind::Floor && d.detour_bids[7]>0;
        }
        seen+=p[0]>0;combat+=d.plan==1;travel+=d.plan==2;
        usable+=p[11]>0;
        claims+=p[11]>0 && mask(ai::AutoUse) && request(ai::AutoUse);
        hurt+=p[17]>0;
        mounted+=p[15]>0;
        with_friends+=p[14]>0;
        alone+=!p[30] && p[29]>.25f;
        open+=f[21]>0;
        passing_goal+=f[16] && d.plan==2;
        if(p[0] && p[5]) {
            ++alternatives;
            margin+=d.modes[2]-d.modes[1];
            bias+=8*(d.dispatch_bids[1]+d.balance_bids[1]);
            goal_distance+=500*f[14];
        }
        if(d.plan==1) {
            patient+=p[3]>0;focus_distance+=p[2]*32;
            farther+=!p[3] && p[2]>p[20]+.125f && p[20]<1;
            exposure+=d.fighting[31];
            fighting_aboard+=p[15]>0;
            release_mount+=p[15]>0 && request(ai::AutoDismount);
            offered+=p[15]>0 && mask(ai::AutoDismount);
            primary+=request(ai::AutoPrimary);
            ready+=mask(ai::AutoPrimary);
            draw+=mask(ai::AutoRelease);
            shoot+=mask(ai::AutoRelease) && request(ai::AutoRelease);
            skill+=d.skill!=field::ordinary;
            stalled+=std::abs(out.heads[1])<=field::idle_radius && !mask(ai::AutoRelease) &&
                     !request(ai::AutoPrimary) && d.skill==field::ordinary;
        }
        taken+=accepted(ai::AutoPrimary);
        released+=accepted(ai::AutoRelease);
    }
    J report() const {
        return {{"n",n},{"focus",seen},{"combat",combat},{"travel",travel},{"patient",patient},{"usable",usable},
                {"claims",claims},{"hurt",hurt},{"farther_focus",farther},{"mounted",mounted},
                {"fight_mounted",fighting_aboard},{"offered",offered},{"dismount",release_mount},
                {"draw",draw},{"shoot",shoot},{"primary",primary},{"ready",ready},{"skill",skill},
                {"with_allies",with_friends},{"outnumbered",alone},{"accepted_primary",taken},
                {"accepted_release",released},{"quiet",stalled},{"on_site",passing_goal},{"open",open},
                {"alternatives",alternatives},{"focus_metres",focus_distance},{"travel_margin",margin},
                {"dispatch_bias",bias},{"goal_metres",goal_distance},{"exposed",exposure},
                {"detours",detours},{"adjusted",corrected},{"adjust_jump",adjust_jump},{"adjust_floor",adjust_floor},
                {"floor_queries",floor_queries},{"clearance_samples",clearance_samples},{"steering",steering}};
    }
};

struct Encounters {
    std::array<std::array<ContactBand,6>,ai::classes> bands{};
    J examples=J::array();
    unsigned sequence=0;
    void record(const ai::AutonomousInput &in,const ai::AutonomousOutput &out,const field::Decision &d,bool collect) {
        const auto &o=in.observation;
        const auto &p=d.planning;
        const float distance=p[20]*32;
        const auto bin=!p[13]?5:distance<6?0:distance<14?1:distance<22?2:distance<32?3:4;
        bands.at(in.model)[bin].record(o,out,d);
        if(!collect || !d.dispatch.back() || !p[6])return;
        // Include rare interaction opportunities. Stratify ordinary contact
        // and transit samples by a deterministic decision counter, not ticks.
        const unsigned stride=p[11]?1:bin<4?3:17;
        if(sequence++%stride)return;
        const float gap=p[0]?d.modes[2]-d.modes[1]:0;
        examples.push_back({in.model,stride,d.plan,gap,d.modes[2]-d.modes[0],d.dispatch_bids,
                            d.balance_bids,d.dispatch,d.balance,p});
    }
    J report() const {
        J result=J::object();
        for(auto role:field::roles)
            for(const auto &band:bands[role])
                result[std::to_string(role)].push_back(band.report());
        return result;
    }
};
} // namespace curved::field_lab
