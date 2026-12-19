#pragma once
#include "typed_microarena.hpp"
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace curved::typed_growth {
struct ReplayEventCounts {
    unsigned request_positives=0,request_edges=0,goal_choices=0,goal_changes=0,focus_changes=0,control_changes=0;
    bool operator==(const ReplayEventCounts &) const = default;
};
struct ReplayPlan {
    // One opening/tail/midpoint temporal cycle covers every learning row.
    // The second stream reinforces at most four non-overlapping event windows.
    std::vector<unsigned> temporal_starts,event_starts;
    ReplayEventCounts events{};
    std::array<unsigned,2> starts(std::uint64_t cycle) const {
        if(temporal_starts.empty() || event_starts.empty())throw std::logic_error("Empty growth replay plan");
        return {temporal_starts[cycle%temporal_starts.size()],event_starts[cycle%event_starts.size()]};
    }
};
namespace replay_detail {
inline std::uint64_t pointer_identity(const typed_microarena::Frame &frame,unsigned index,bool goal) {
    namespace ai=combat_ai;
    if(index==ai::autonomous_none)return 0;
    if(index>=ai::autonomous_objects)throw std::invalid_argument("Replay pointer index exceeds observation");
    const auto &row=frame.observation.objects[index];
    const auto id=frame.observation.typed.objects[index].identity;
    if(row[ai::AutoPresent]<=0 || row[goal?ai::AutoGoalEligible:ai::AutoFocusEligible]<=0 || !id)
        throw std::invalid_argument("Replay pointer lacks eligible observed identity");
    return id;
}
inline unsigned control_sign(float value) {
    if(!std::isfinite(value))throw std::invalid_argument("Nonfinite replay control label");
    return value<-.1f?0U:value>.1f?2U:1U;
}
inline std::vector<unsigned> temporal_menu(unsigned rows) {
    constexpr unsigned width=16;
    const unsigned blocks=(rows+width-1)/width;
    std::vector<unsigned> order{0};
    if(blocks>1)order.push_back(blocks-1);
    // Breadth-first gap subdivision: expose the tail immediately, then spread
    // decisions over the episode before filling the smaller remaining gaps.
    std::vector<std::pair<unsigned,unsigned>> gaps;
    if(blocks>2)gaps.emplace_back(0,blocks-1);
    for(std::size_t i=0;i<gaps.size();++i) {
        const auto [left,right]=gaps[i];if(right-left<=1)continue;
        const unsigned middle=left+(right-left)/2;order.push_back(middle);
        if(middle-left>1)gaps.emplace_back(left,middle);
        if(right-middle>1)gaps.emplace_back(middle,right);
    }
    for(auto &block:order)block=std::min(width*block,rows-width);
    return order;
}
} // namespace replay_detail

inline ReplayPlan make_replay_plan(std::span<const typed_microarena::Frame> episode) {
    namespace ai=combat_ai;
    if(episode.size()<32 || episode.size()>std::numeric_limits<unsigned>::max()-16U)
        throw std::invalid_argument("Growth replay episode requires at least32 bounded rows");
    const unsigned rows=static_cast<unsigned>(episode.size());
    ReplayPlan plan;plan.temporal_starts=replay_detail::temporal_menu(rows);
    struct Events {
        std::uint32_t positive=0,rising=0,falling=0;
        bool goal_choice=false,goal_change=false,focus_change=false;
        std::array<bool,4> control{};
        std::array<unsigned,4> sign{};
    };
    std::vector<Events> events(rows);
    std::array<unsigned,ai::typed_requests> positives{},rising{},falling{};
    std::array<std::array<unsigned,3>,4> controls{};
    std::uint32_t prior_mask=0,prior_selected=0;
    std::uint64_t prior_goal=0,prior_focus=0;
    std::array<unsigned,4> prior_sign{1,1,1,1};
    for(unsigned t=0;t<rows;++t) {
        const auto &frame=episode[t];auto &e=events[t];
        const auto mask=ai::typed_request_mask(frame.observation),selected=frame.label.semantic_requests&mask;
        e.positive=selected;
        // Eligibility appearance/disappearance alone is not an action edge.
        const auto comparable=mask&prior_mask;
        e.rising=t?(selected&~prior_selected&comparable):0;
        e.falling=t?(prior_selected&~selected&comparable):0;
        for(unsigned k=0;k<ai::typed_requests;++k) {
            const auto bit=1U<<k;
            if(e.positive&bit){++positives[k];++plan.events.request_positives;}
            if(e.rising&bit){++rising[k];++plan.events.request_edges;}
            if(e.falling&bit){++falling[k];++plan.events.request_edges;}
        }
        const auto focus=replay_detail::pointer_identity(frame,frame.label.focus,false);
        e.goal_choice=frame.label.goal_active!=0;
        // Goal CE ignores inactive choices. Legacy replay may retain stale
        // indices there; only actual choices own the comparison identity.
        if(e.goal_choice) {
            const auto goal=replay_detail::pointer_identity(frame,frame.label.goal,true);
            e.goal_change=goal!=prior_goal;prior_goal=goal;
        }
        e.focus_change=focus!=prior_focus;
        plan.events.goal_choices+=e.goal_choice;plan.events.goal_changes+=e.goal_change;plan.events.focus_changes+=e.focus_change;
        for(unsigned axis=0;axis<4;++axis) {
            e.sign[axis]=replay_detail::control_sign(frame.label.controls[axis]);
            e.control[axis]=e.sign[axis]!=prior_sign[axis];
            if(e.control[axis]){++controls[axis][e.sign[axis]];++plan.events.control_changes;}
        }
        prior_mask=mask;prior_selected=selected;prior_focus=focus;prior_sign=e.sign;
    }
    const auto scaled=[](unsigned count,double weight) {return count?weight/std::sqrt(double(count)):0.;};
    std::vector<double> scores(rows);
    for(unsigned t=0;t<rows;++t) {
        const auto &e=events[t];double score=0;
        for(unsigned k=0;k<ai::typed_requests;++k) {
            const auto bit=1U<<k;
            if(e.positive&bit)score+=scaled(positives[k],.25);
            if(e.rising&bit)score+=scaled(rising[k],1.);
            if(e.falling&bit)score+=scaled(falling[k],1.);
        }
        if(e.goal_choice)score+=scaled(plan.events.goal_choices,.25);
        if(e.goal_change)score+=scaled(plan.events.goal_changes,3.);
        if(e.focus_change)score+=scaled(plan.events.focus_changes,3.);
        for(unsigned axis=0;axis<4;++axis)if(e.control[axis])score+=scaled(controls[axis][e.sign[axis]],1.);
        scores[t]=score;
    }
    std::vector<std::pair<double,unsigned>> ranked;
    const auto add_window=[&](unsigned start) {
        double score=0;for(unsigned t=start;t<start+16;++t)score+=scores[t];
        ranked.emplace_back(-score,start);
    };
    for(unsigned start=0;start+16<=rows;start+=8)add_window(start);
    if((rows-16)%8)add_window(rows-16);
    std::sort(ranked.begin(),ranked.end());
    for(const auto &[negative_score,start]:ranked) {
        (void)negative_score;
        if(std::ranges::all_of(plan.event_starts,[&](unsigned prior){return start>=prior?start-prior>=16:prior-start>=16;}))
            plan.event_starts.push_back(start);
        if(plan.event_starts.size()==4)break;
    }
    return plan;
}
} // namespace curved::typed_growth
