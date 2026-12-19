#include "../tools/typed_growth_replay.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace growth=curved::typed_growth;
namespace micro=curved::typed_microarena;
namespace ai=curved::combat_ai;
void check(bool condition,const char *message) {
    if(!condition)throw std::runtime_error(std::string("Growth replay: ")+message);
}
template<class F> void rejects(F call,const char *message) {
    bool rejected=false;try{call();}catch(const std::logic_error &){rejected=true;}
    check(rejected,message);
}
std::vector<micro::Frame> frames(unsigned count) {
    std::vector<micro::Frame> result(count);
    for(unsigned t=0;t<count;++t) {
        auto &frame=result[t];frame.decision=t;frame.tick=3*(t+1);
        frame.observation.trigger_mask=0;frame.observation.weapon_mask=0;
        for(unsigned row=0;row<2;++row) {
            auto &object=frame.observation.objects[row];
            object[ai::AutoPresent]=object[ai::AutoFocusEligible]=object[ai::AutoGoalEligible]=1;
            frame.observation.typed.objects[row].valid=1;
            frame.observation.typed.objects[row].identity=111*(row+1);
        }
    }
    return result;
}
bool event_contains(const growth::ReplayPlan &plan,unsigned row) {
    return std::ranges::any_of(plan.event_starts,[&](unsigned start){return row>=start&&row<start+16;});
}
void coverage_and_bounds(const growth::ReplayPlan &plan,unsigned count) {
    check(!plan.temporal_starts.empty()&&!plan.event_starts.empty(),"empty learning menu");
    check(plan.event_starts.size()<=4,"event pool exceeds bounded four windows");
    std::vector<bool> observed(count);
    for(unsigned cycle=0;cycle<plan.temporal_starts.size();++cycle) {
        const auto starts=plan.starts(cycle);
        for(unsigned start:starts)check(start+16<=count,"two16-row learning sequence exceeds episode");
        for(unsigned t=starts[0];t<starts[0]+16;++t)observed[t]=true;
    }
    check(std::ranges::all_of(observed,[](bool value){return value;}),"temporal cycle omits learning rows");
    for(unsigned i=0;i<plan.event_starts.size();++i)for(unsigned j=i+1;j<plan.event_starts.size();++j) {
        const auto a=plan.event_starts[i],b=plan.event_starts[j];
        check(a>=b?a-b>=16:b-a>=16,"event windows overlap");
    }
    const auto end=plan.starts(std::numeric_limits<std::uint64_t>::max());
    check(end[0]+16<=count&&end[1]+16<=count,"large cycle wrapped outside episode");
}
void temporal_examples() {
    const std::array<unsigned,4> sizes{32,33,48,240};
    const std::array<std::vector<unsigned>,4> expected{{{0,16},{0,17,16},{0,32,16},
        {0,224,112,48,160,16,80,128,192,32,64,96,144,176,208}}};
    for(unsigned i=0;i<sizes.size();++i) {
        const auto episode=frames(sizes[i]);const auto plan=growth::make_replay_plan(episode);
        check(plan.temporal_starts==expected[i],"opening/tail/midpoint order differs from independent examples");
        coverage_and_bounds(plan,sizes[i]);
        check(plan.events==growth::ReplayEventCounts{},"negative/no-request trace invented semantic events");
        const auto repeated=growth::make_replay_plan(episode);
        check(plan.temporal_starts==repeated.temporal_starts&&plan.event_starts==repeated.event_starts,"plan is nondeterministic");
    }
    const auto no_requests=growth::make_replay_plan(frames(240));
    check(no_requests.starts(1)[0]==224,"late all-negative rows wait behind an opening-only pool");
}
void late_pointer_and_steering() {
    auto episode=frames(240);
    for(unsigned t=0;t<episode.size();++t) {
        auto &f=episode[t];f.observation.trigger_mask=1U<<ai::AutoFollowRoute;
        f.label.semantic_requests=1U<<ai::AutoFollowRoute;
        f.label.goal=t<100?0:1;f.label.goal_active=t%10==0;
        f.label.focus=t<110?0:1;
        f.label.controls[0]=t==200?-.5f:0.f;
    }
    const auto plan=growth::make_replay_plan(episode);coverage_and_bounds(plan,240);
    check(plan.events.goal_choices==24&&plan.events.goal_changes==2,"goal cadence/identity changes were lost");
    check(plan.events.focus_changes==2,"focus identity change was lost");
    check(plan.events.request_positives==240&&plan.events.request_edges==0,"held route is mistaken for repeated request edges");
    check(plan.events.control_changes==2,"signed steering entry and stop were not events");
    check(event_contains(plan,100)&&event_contains(plan,110),"late goal/focus changes lost to constant FollowRoute");
    check(event_contains(plan,200)&&event_contains(plan,201),"late signed steering/stop omitted from event reinforcement");
    // Same physical targets in different slots must produce identical scores,
    // counters and menus. Comparing raw label indices fails this control.
    auto permuted=episode;
    for(unsigned t=1;t<permuted.size();t+=2) {
        auto &f=permuted[t];std::swap(f.observation.objects[0],f.observation.objects[1]);
        std::swap(f.observation.typed.objects[0],f.observation.typed.objects[1]);
        f.label.focus=1-f.label.focus;f.label.goal=1-f.label.goal;
    }
    const auto moved=growth::make_replay_plan(permuted);
    check(plan.events==moved.events&&plan.event_starts==moved.event_starts&&plan.temporal_starts==moved.temporal_starts,
          "slot permutation created false pointer transitions");
    // Reusing a slot for a different identity is a real transition even when
    // the categorical label index does not change.
    auto reused=frames(48);
    for(unsigned t=0;t<reused.size();++t) {
        auto &f=reused[t];f.label.goal=f.label.focus=0;f.label.goal_active=t%10==0;
        f.observation.typed.objects[0].identity=t<20?111:333;
    }
    const auto replacement=growth::make_replay_plan(reused);
    check(replacement.events.goal_changes==2&&replacement.events.focus_changes==2,"new identity in retained slot was ignored");
}
void masks_and_rejections() {
    auto episode=frames(48);
    for(unsigned t=0;t<episode.size();++t) {
        auto &f=episode[t];f.label.semantic_requests=1U<<ai::AutoUse;
        if(t>=20&&t<25)f.observation.trigger_mask=1U<<ai::AutoUse;
        if(t>=23&&t<25)f.label.semantic_requests=0;
    }
    const auto plan=growth::make_replay_plan(episode);
    check(plan.events.request_positives==3,"ineligible request positives leaked into event scores");
    check(plan.events.request_edges==1,"mask changes invented rising/falling request labels");
    auto signs=frames(240);
    for(unsigned t=90;t<110;++t)signs[t].label.controls[3]=t<100?.2f:-.2f;
    const auto steering=growth::make_replay_plan(signs);
    check(steering.events.control_changes==3,"positive/negative/stop control classes were not distinguished");
    check(event_contains(steering,90)&&event_contains(steering,100)&&event_contains(steering,110),"signed control events did not reach event windows");
    rejects([]{(void)growth::make_replay_plan(std::span<const micro::Frame>{});},"empty episode admitted");
    rejects([]{(void)growth::make_replay_plan(frames(31));},"short episode admitted");
    auto invalid=frames(32);invalid[0].label.focus=65;
    rejects([&]{(void)growth::make_replay_plan(invalid);},"out-of-range pointer admitted");
    invalid=frames(32);invalid[0].label.goal=2;invalid[0].label.goal_active=1;
    rejects([&]{(void)growth::make_replay_plan(invalid);},"unobserved pointer admitted");
    invalid=frames(32);invalid[0].label.focus=0;invalid[0].observation.typed.objects[0].identity=0;
    rejects([&]{(void)growth::make_replay_plan(invalid);},"identity-free pointer admitted");
    invalid=frames(32);invalid[0].label.controls[0]=std::numeric_limits<float>::quiet_NaN();
    rejects([&]{(void)growth::make_replay_plan(invalid);},"nonfinite control admitted");
    rejects([]{(void)growth::ReplayPlan{}.starts(0);},"empty plan used");
}
void inactive_goal_fields() {
    auto episode=frames(48);
    for(unsigned t=0;t<episode.size();++t) {
        auto &f=episode[t];f.label.goal=t<20?2:65;
        // Neither an unobserved index, an out-of-range inactive value, nor a
        // stale/ineligible target may redefine the last actual chosen goal.
        if(t==5){f.label.goal=0;f.observation.typed.objects[0].identity=999;}
        if(t==7){f.label.goal=0;f.observation.objects[0][ai::AutoGoalEligible]=0;}
    }
    for(unsigned t:std::array<unsigned,4>{0,20,30,40}) {
        episode[t].label.goal_active=1;episode[t].label.goal=t<30?0:1;
    }
    const auto plan=growth::make_replay_plan(episode);
    check(plan.events.goal_choices==4&&plan.events.goal_changes==2,
          "inactive goal fields altered last actual chosen identity");
    coverage_and_bounds(plan,48);
    episode[7].label.goal_active=1;
    rejects([&]{(void)growth::make_replay_plan(episode);},"active ineligible goal was ignored");
    episode[7].label.goal_active=0;episode[21].label.goal_active=1;
    rejects([&]{(void)growth::make_replay_plan(episode);},"active out-of-range goal was ignored");
}
} // namespace

// Called by the existing contract executable; no new executable/CTest needed.
void typed_growth_replay_tests() {
    temporal_examples();late_pointer_and_steering();masks_and_rejections();inactive_goal_fields();
}
