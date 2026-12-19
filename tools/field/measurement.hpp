#pragma once
#include "lab.hpp"
#include "sim/profiling.hpp"
#include <bit>
#include <limits>
#include <string>

namespace curved::field_lab {
// Experimental controls are excluded from gameplay. Record the source
// bank and the intervention separately, keeping the on-disk roster immutable.
class Instrument final: public field::Frozen {
    std::string task;
    std::vector<field::Requests> requests;
    float imposed_side=0,imposed_forward=0;
    static field::Roster intervention(const Run &r) {
        auto banks=r.banks;
        if(r.task.find("-noskill")!=std::string::npos) {
            for(auto role:field::roles) {
                auto copy=std::make_shared<field::Bank>(*banks[role]);
                copy->weights.skill.out={};
                copy->weights.utility={};
                copy->digest=field::parameter_digest(copy->weights);
                banks[role]=std::move(copy);
            }
        }
        const bool nolead=r.task.find("-nolead")!=std::string::npos;
        const bool nocarry=r.task.find("-nocarry")!=std::string::npos;
        const bool steady=r.task.find("-steady")!=std::string::npos;
        const bool noformation=r.task.find("-noformation")!=std::string::npos;
        const bool nosurvey=r.task.find("-nosurvey")!=std::string::npos;
        const bool noexchange=r.task.find("-noexchange")!=std::string::npos;
        const bool norelay=r.task.find("-norelay")!=std::string::npos;
        const bool noescort=norelay || r.task.find("-noescort")!=std::string::npos;
        const bool nosupport=r.task.find("-nosupport")!=std::string::npos;
        const bool norune=r.task.find("-noalign")!=std::string::npos;
        if(nolead || nocarry || steady || noformation || nosurvey || noexchange || noescort || nosupport || norune) {
            // Disconnect velocity from learned aim. The remaining heads
            // still see motion and can react to the changed aim errors.
            for(auto role:field::roles) {
                auto copy=std::make_shared<field::Bank>(*banks[role]);
                auto &net=copy->weights;
                if(nosupport)net.support={};
                if(norune)net.incantation={};
                if(nosurvey)net.survey={};
                if(noexchange)net.exchange={};
                if(norelay) {
                    net.relay={};
                    net.recovery={};
                    net.patrol={};
                }
                if(noescort)net.escort={};
                if(noformation) {
                    net.formation={};net.posture={};net.opportunity={};net.commitment={};
                    net.support={};
                }
                if(steady)net.adaptation={};
                if(nolead) {
                    for(auto &row:net.track.l1.weights)row[7]=row[8]=row[9]=0;
                    for(unsigned j:{0u,1u}) {
                        net.adaptation.weights[j].fill(0.f);
                        net.exchange.weights[j].fill(0.f);
                        std::fill_n(net.trajectory.weights[j].begin(),8,0.f);
                        auto &a=net.response.weights[j];
                        a[25]=a[44]=a[55]=0;
                        auto &m=net.maneuver.weights[j];
                        m[10]=m[32]=m[33]=m[63]=0;
                    }
                }
                if(nocarry)net.stabilize={};
                for(auto &row:net.release.weights) {
                    if(nocarry)std::fill_n(row.begin()+16,16,0.f);
                    if(nolead || steady)std::fill(row.begin()+(nolead?32:48),row.end(),0.f);
                }
                if(nocarry)for(unsigned j:{0u,1u}) {
                    net.response.weights[j][60]=net.response.weights[j][61]=0;
                    std::fill_n(net.trajectory.weights[j].begin()+8,8,0.f);
                }
                copy->digest=field::parameter_digest(net);
                banks[role]=std::move(copy);
            }
        }
        return banks;
    }
  public:
    Instrument(const Run &r,field::Observer observer):Frozen(intervention(r),std::move(observer)),task(r.task){}
    // Controlled footwork for a one-pilot laboratory range only. Do not
    // touch the camera, bow controls, actor state or returned memory.
    void sidestep(float value) {
        check(task.starts_with("marks-drift-"),"Unexpected range intervention");
        imposed_side=value;
    }
    void advance(float value) {
        check(task.starts_with("marks-march-"),"Unexpected range intervention");
        imposed_forward=value;
    }
    bool submit_autonomous_inference(std::span<const ai::ModelBank> banks,std::span<const ai::AutonomousInput> input) override {
        const bool evidence=task.find("-noevidence")!=std::string::npos;
        const bool conceal=task.find("-conceal")!=std::string::npos;
        if(!evidence && !conceal)return Frozen::submit_autonomous_inference(banks,input);
        std::vector<ai::AutonomousInput> without(input.begin(),input.end());
        for(auto &in:without) {
            auto &s=in.observation.self;
            if(evidence)std::fill(s.begin()+field::HasEvidence,s.begin()+field::HasRune,0.f);
            if(conceal)s[field::Negative]=0;
        }
        return Frozen::submit_autonomous_inference(banks,without);
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> dst) override {
        const auto ok=Frozen::read_autonomous_inference(dst);
        if(ok!=ai::Poll::Ready)return ok;
        const auto raw=Frozen::field_requests();
        requests.assign(raw.begin(),raw.end());
        for(std::size_t i=0;i<requests.size();++i) {
            auto &q=requests[i];
            if(task.find("-passive")!=std::string::npos) {q.sweep=field::Sweep::None;q.attention={};}
            if(task.find("-wide")!=std::string::npos && q.sweep!=field::Sweep::None) {
                q.sweep=field::Sweep::Wide;q.attention={};
            }
            if(task.find("-fixedscan")!=std::string::npos)q.attention={};
            if(task.find("-retain")!=std::string::npos)q.attention.release_rows=0;
            if(task.find("-fullscan")!=std::string::npos && q.sweep!=field::Sweep::None) {
                q.sweep=field::Sweep::Wide;q.attention.adjustment={};
            }
            if(task.find("-nosense")!=std::string::npos)q.probe=ai::SenseKind::None;
            if(task.find("-noaim")!=std::string::npos)dst[i].heads[0]={};
            if(imposed_side!=0 || imposed_forward!=0)dst[i].heads[1]={imposed_forward,imposed_side};
        }
        return ok;
    }
    std::span<const field::Requests> field_requests() const override {return requests;}
};
inline J cpu(const NativeCpuProfile &c) {
    J result=J::object();
    const auto add=[&](const char *name,const NativeTiming &v) {
        result[name]={{"calls",v.calls},{"seconds",v.microseconds*1.e-6}};
    };
    add("movement",c.movement);add("terrain_movement",c.terrain_movement);add("collision",c.body_collision);
    add("combat",c.combat);add("adaptive",c.adaptive_combat);add("learner",c.combat_learner);
    add("contacts",c.combat_contacts);add("sight",c.combat_contact_sight);add("environment",c.combat_environment);
    add("segments",c.static_segments);add("planning",c.planning);add("support",c.support_queries);
    add("bot_observe",c.bot_observe);add("bot_invoke",c.bot_invoke);
    add("bot_push",c.bot_push);add("bot_validate",c.bot_validate);
    add("bot_self",c.bot_self);add("bot_contacts",c.bot_contacts);add("bot_contact_sight",c.bot_contact_sight);
    add("bot_objects",c.bot_objects);add("bot_projectiles",c.bot_projectiles);
    add("routing",c.routing);add("advice",c.terrain_route_advice);add("static_collision",c.static_collision);
    add("graph",c.graph_build);add("connectors",c.connectors);add("search",c.search);
    return result;
}
struct Information {
    std::array<unsigned,6> eligible{},predicted{},positive{};
    std::array<unsigned,unsigned(ai::TerrainReply::Count)> terrain{};
    std::array<unsigned,field::skills.size()> skill{};
    unsigned evidence=0,investigating=0,heard=0,survey=0,other=0;
    unsigned stale=0,unbound=0,blocked=0,confirmed=0,policy_count=0,probe_windows=0,sweep_windows=0;
    std::array<unsigned,10> orientations{};
    unsigned openings=0,offset=0,resized=0,shaped=0,prioritize_far=0,prioritize_high=0;
    unsigned grouping=0,adjusted=0,marks=0;
    double distance=0,arc=0,height=0;
    void read(const ai::AutonomousObservation &o,const field::Decision &d) {
        auto &s=o.self;
        ++policy_count;
        ++skill.at(d.skill);
        survey+=d.survey_score>0;
        other+=d.queried!=ai::autonomous_none && d.queried!=d.focus;
        evidence+=s[field::HasEvidence]>0;
        investigating+=d.plan==0 && d.traveling[26]>0;
        heard+=d.plan==0 && d.traveling[30]>0;
        probe_windows+=s[field::ProbeReady]==1;
        sweep_windows+=s[field::SearchReady]==1;
        if(d.sweep!=field::Sweep::None) {
            ++orientations.at(d.orientation);
            const auto v=field::volume(d.sweep,d.attention);
            const auto old=field::volume(d.sweep);
            distance+=v.max_radius;arc+=2*v.far_half_width;height+=v.max_height-v.min_height;
            openings+=std::popcount(d.attention.release_rows);
            offset+=std::abs(std::arg(v.direction))>.1;
            resized+=std::abs(v.max_radius-old.max_radius)>.01;
            shaped+=v.min_radius>.01 || std::abs(v.far_half_width-old.far_half_width)>.01;
            prioritize_far+=v.farthest_first;prioritize_high+=v.highest_first;
        }
        grouping+=d.support_input[0]>0;
        adjusted+=std::hypot(d.support_delta[0],d.support_delta[1])>1.e-5f;
        marks+=std::hypot(d.rune_adjustment[0],d.rune_adjustment[1])>1.e-5f;
        if(s[field::ProbeReady]==1)
            for(unsigned k=0;k<eligible.size();++k)
                eligible[k]+=d.probe_eligible[k];
        if(s[field::TerrainKind]>0)++terrain.at(unsigned(s[field::TerrainStatus]));
        ++predicted.at(unsigned(d.probe));
        if(s[field::ReplyStatus]>0) {
            ++positive.at(unsigned(s[field::PreviousProbe]));
            if(!s[field::ReplySlot])++unbound;
        } else if(s[field::ReplyStatus]<0)++stale;
        if(s[field::TerrainKind]>0 && s[field::TerrainStatus]==unsigned(ai::TerrainReply::Ready))
            ++positive.at(unsigned(s[field::TerrainKind]));
        if(s[field::NoFloor] || s[field::NoRoute] || s[field::Detour])++blocked;
        if(s[field::Confirmed]>0)++confirmed;
    }
    J json() const {
        return {{"predicted",predicted},{"eligible",eligible},{"ready_frames",positive},{"missing_or_stale_contacts",stale},
            {"probe_windows",probe_windows},{"sweep_windows",sweep_windows},{"terrain_status_frames",terrain},
            {"survey_wins",survey},{"off_focus_probes",other},
            {"proposed_search",{{"orientations",orientations},{"openings",openings},{"steered",offset},
                {"resized",resized},{"reshaped",shaped},{"far_first",prioritize_far},{"high_first",prioritize_high},
                {"radius_sum",distance},{"outer_arc_sum",arc},{"height_sum",height}}},
            {"support_evaluations",grouping},{"support_corrections",adjusted},{"rune_corrections",marks},
            {"skill",skill},{"evidence",evidence},{"investigating",investigating},{"evidence_in_search",heard},
            {"unbound",unbound},{"detour_or_blockage_frames",blocked},{"confirmed_frames",confirmed},{"decisions",policy_count}};
    }
};
} // namespace curved::field_lab
