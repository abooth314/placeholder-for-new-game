#include "typed_memory_fixture.hpp"
#include "typed_growth_file_identity.hpp"
#include "ai/typed_policy.hpp"
#include "sim/autonomous_objectives.hpp"
#include "math/hyperbolic.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace memory=curved::typed_memory_fixture;
namespace ai=curved::combat_ai;
using J=nlohmann::json;
namespace {
void need(bool value,std::string_view message){if(!value)throw std::runtime_error(std::string(message));}
template<class F>void reject(F f){bool caught=false;try{f();}catch(const std::exception &){caught=true;}need(caught,"Expected memory fixture guard rejection");}
unsigned number(std::string_view value){unsigned result=0;const auto r=std::from_chars(value.data(),value.data()+value.size(),result);
    need(r.ec==std::errc{}&&r.ptr==value.data()+value.size(),"Expected unsigned integer");return result;}
ai::AutonomousObservation observed(unsigned cue){ai::AutonomousObservation o{};o.self[ai::AutoLookRateLimit]=3;
    o.trigger_mask=(1U<<ai::AutoFollowRoute)|(1U<<ai::AutoUse);const unsigned base=ai::autonomous_actor_rows;
    for(unsigned k=0;k<3;++k){auto &row=o.objects[base+k];auto &f=o.typed.objects[base+k];
        row[ai::AutoPresent]=row[ai::AutoVisible]=row[ai::AutoFocusEligible]=row[ai::AutoGoalEligible]=1;
        f.valid=f.direction_known=f.state_known=1;f.knowledge=unsigned(curved::AutonomousKnowledge::Public);
        const auto kind=k==0?curved::AutonomousKind::Stand:curved::AutonomousKind::Exit;f.fine_kind=unsigned(kind);
        f.identity=curved::autonomous_object_id(kind,k==0?1:k);row[ai::AutoStateBegin+unsigned(kind)]=1;
        row[ai::AutoForward]=k==0?3:6;row[ai::AutoRight]=k==0?0:k==1?-4:4;
        row[ai::AutoDistance]=std::hypot(row[ai::AutoForward],row[ai::AutoRight]);}
    o.typed.objects[base].variant=cue;return o;
}
ai::AutonomousOutput idle(const ai::AutonomousInput &input){ai::AutonomousOutput raw{};raw.typed_clocked=true;raw.memory=input.memory;
    raw.memory[0]+=.01f;return memory::gated_idle(raw);}
ai::AutonomousOutput always_left(const ai::AutonomousInput &input){const auto &o=input.observation;unsigned selected=ai::autonomous_none;double best=1e30;
    for(unsigned i=ai::autonomous_actor_rows;i<ai::autonomous_objects;++i)if(o.objects[i][ai::AutoPresent]>0&&o.typed.objects[i].fine_kind==unsigned(curved::AutonomousKind::Exit)){
        const auto &row=o.objects[i];const double east=row[ai::AutoForward]*std::sin(o.self[ai::AutoYaw])+row[ai::AutoRight]*std::cos(o.self[ai::AutoYaw]);
        if(east<best){best=east;selected=i;}}
    auto out=idle(input);if(selected==ai::autonomous_none)return out;
    ai::AutonomousAction action;action.goal_index=selected;const auto &row=o.objects[selected];const float rate=o.self[ai::AutoLookRateLimit]*.8f;
    action.look={std::clamp(3.f*std::atan2(row[ai::AutoRight],row[ai::AutoForward]),-rate,rate),std::clamp(-3.f*o.self[ai::AutoPitch],-rate,rate)};
    if(row[ai::AutoDistance]<1.25f){action.look={};action.focus_index=selected;if(row[ai::AutoUseEligible]>0)action.triggers|=1U<<ai::AutoUse;}
    else action.triggers|=o.trigger_mask&(1U<<ai::AutoFollowRoute);
    ai::AutonomousBehavior label{};ai::typed_teaching_behavior(o,action,true,label);out.heads[0]={label.controls[0],label.controls[1]};out.heads[1]={label.controls[2],label.controls[3]};
    out.goal_logits.fill(-20);out.goal_logits[selected]=20;out.focus_logits.fill(-20);out.focus_logits[action.focus_index]=20;
    for(unsigned i=0;i<ai::typed_requests;++i)out.request_logits[i]=(label.semantic_requests&(1U<<i))?20.f:-20.f;return out;
}
void pure_tests(){J checks=J::array();const auto ok=[&](std::string_view label){checks.push_back({{"test",label},{"passed",true}});};
    const curved::h3::Space space(memory::terrain_curvature_radius);
    for(unsigned faction=0;faction<5;++faction){const auto home=memory::deployment_home(faction);
        need(space.dist(curved::h3::origin(),space.from_fermi(home[0],home[1]))<memory::terrain_radius-3.,
            "Authored deployment home escapes the supported ground margin");}
    need(space.dist(curved::h3::origin(),space.from_fermi(-16.,-20.))>=memory::terrain_radius,
        "Old invalid-home counterexample no longer exercises native admission");
    ok("all_five_deployment_homes_inside_native_metric_boundary_with_margin");
    memory::Spec a,b;b.cue_variant=2;need(memory::geometry_recipe(a)==memory::geometry_recipe(b)&&memory::pair_key(a)==memory::pair_key(b)&&
        memory::case_key(a)!=memory::case_key(b),"Cue contaminated geometry/pair key or opposite histories collided");
    auto changed=a;changed.seed++;need(memory::geometry_recipe(changed)!=memory::geometry_recipe(a),"Memory seeds do not vary real geometry");
    changed=a;changed.role=2;changed.episode=20;need(memory::geometry_recipe(changed)==memory::geometry_recipe(a),"Role/episode changed geometry");
    ok("cue_independent_geometry_real_seed_variation_and_distinct_pair_case_keys");
    changed=a;changed.role=4;reject([&]{memory::validate(changed);});changed=a;changed.release_decision=11;reject([&]{memory::validate(changed);});
    changed=a;changed.split=memory::Split::Selection;changed.seed|=1U<<30;changed.layout=4;memory::Control injected;injected.diagnostic=memory::Diagnostic::ZeroAtRelease;
    reject([&]{memory::validate(changed,injected);});ok("class_partition_normal_goal_cadence_and_TRAIN_only_injection_guards");
    ai::AutonomousOutput raw{};raw.typed_clocked=true;raw.memory.fill(.25f);raw.heads.fill({3,4});raw.request_logits.fill(20);raw.focus_logits.fill(20);raw.goal_logits.fill(20);
    const auto gated=memory::gated_idle(raw);need(gated.memory==raw.memory&&gated.typed_clocked&&
        std::all_of(gated.heads.begin(),gated.heads.end(),[](auto z){return z.real()==0&&z.imag()==0;})&&
        std::all_of(gated.request_logits.begin(),gated.request_logits.end(),[](float x){return x==-20;})&&
        gated.focus_logits[ai::autonomous_none]==20&&gated.goal_logits[ai::autonomous_none]==20,"Gate changed memory or leaked action head");
    for(unsigned i=0;i<ai::autonomous_none;++i)need(gated.focus_logits[i]==-20&&gated.goal_logits[i]==-20,"Gate leaked pointer");
    ok("all_action_and_pointer_gate_preserves_actual_outgoing_memory");
    memory::ObservedCueOracle left,right;left.observe(observed(1),0);right.observe(observed(2),0);const auto neutral=observed(0);
    for(unsigned d:{3U,4U}){left.observe(neutral,d);right.observe(neutral,d);}
    need(left.action(neutral,true).goal_index==ai::autonomous_actor_rows+1&&right.action(neutral,true).goal_index==ai::autonomous_actor_rows+2,
        "Observed categorical cue did not select opposite exits on identical current observation");
    need(left.action(neutral,false).goal_index==ai::autonomous_none,"Oracle acted during gate");
    memory::ObservedCueOracle missing;missing.observe(neutral,0);reject([&]{missing.action(neutral,true);});
    reject([&]{left.observe(observed(1),5);});ok("oracle_uses_actual_observed_cue_then_neutral_history_only");
    memory::FirstUseLatch first;first.accepted(10,100,false);first.accepted(20,120,true);
    need(first.id==10&&first.tick==100&&!first.correct,"Later correct Use erased wrong first Use");ok("wrong_first_physically_accepted_use_is_irreversible_score");
    memory::Episode ea,eb;ea.spec=a;eb.spec=b;ea.release.emplace();eb.release.emplace();
    J external={{"pilot_identity",0x100000001ULL},{"native_target",0},{"native_goal",0},{"route_goal",nullptr},{"native_paths",0},{"use_requests",0},
        {"cache_goal",0},{"cache_used",false},{"cache_use_accepted",false},
        {"prior_gated_choice",{{"focus_id",0},{"goal_id",0},{"use_id",0},{"triggers",0},{"semantic_requests",0},{"look",{0.,0.}},{"move",{0.,0.}}}}};
    for(auto *e:{&ea,&eb}){e->release->native_input.observation=neutral;e->release->native_input.model=1;e->release->external_state=external;
        e->metrics={{"release_goal_active",1},{"observed_cue",e->spec.cue_variant},{"observed_cue_frames",3},{"observed_neutral_frames",7},
            {"diagnostic",0},{"recurrent_continuity_max_error",0},{"teacher_actions_executed",false},{"model_actions_executed",true},
            {"model_inference_performed",true},{"source_policy_identity",{{"synthetic_control",true}}}};}
    ea.release->native_input.memory[0]=1;eb.release->native_input.memory[0]=-1;memory::compare_release_pair(ea,eb);
    eb.release->native_input.observation.self[0]=1;reject([&]{memory::compare_release_pair(ea,eb);});eb.release->native_input.observation=neutral;
    eb.release->external_state["pilot_identity"]=0x200000001ULL;reject([&]{memory::compare_release_pair(ea,eb);});eb.release->external_state=external;
    const auto counterfactual=memory::probe_release_memory(ea,eb,[](const ai::AutonomousInput &in){auto o=idle(in);o.goal_logits.fill(-20);
        o.goal_logits[in.memory[0]>0?ai::autonomous_actor_rows+1:in.memory[0]<0?ai::autonomous_actor_rows+2:ai::autonomous_none]=20;return o;},{{"synthetic_control",true}});
    need(counterfactual.at("rows").size()==4&&counterfactual.at("native_commands_executed")==0,"Memory probe injected physical commands");
    ok("paired_current_packet_exactness_native_ID_rejection_and_four_counterfactual_controls");
    std::cout<<J{{"schema","typed-memory-fixture-pure-tests-v1"},{"passed",true},{"checks",checks},{"native_worlds_created",0},{"models_created",0},
        {"limits","Pure synthetic controls only; no native fixture solvability, NN competence or learned recurrent dependence claimed"}}.dump(2)<<'\n';
}
}
int main(int argc,char **argv){try{
    need(argc>=2,"Usage: typed_memory_fixture_tests ROOT [--native true --mode teacher|idle|always-left --cue1|2 --seed N --layout N --split0|1|2 --release10|20|30 --reference-prefix NEWPATH]");
    bool native=false,prefix_only=false;memory::Spec spec;std::string mode="teacher",pair_input_sha;std::filesystem::path reference,pair_input,corpus;
    for(int i=2;i<argc;i+=2){need(i+1<argc,"Missing memory test option");const std::string key=argv[i],value=argv[i+1];
        if(key=="--native"){need(value=="true","Expected --native true");native=true;}else if(key=="--mode")mode=value;
        else if(key=="--cue")spec.cue_variant=number(value);else if(key=="--seed")spec.seed=number(value);else if(key=="--layout")spec.layout=number(value);
        else if(key=="--split")spec.split=static_cast<memory::Split>(number(value));else if(key=="--release")spec.release_decision=number(value);
        else if(key=="--role")spec.role=number(value);else if(key=="--seconds")spec.horizon_seconds=number(value);else if(key=="--reference-prefix")reference=std::filesystem::absolute(value);
        else if(key=="--corpus-prefix")corpus=std::filesystem::absolute(value);
        else if(key=="--prefix-only"){need(value=="true","Expected --prefix-only true");prefix_only=true;}
        else if(key=="--pair-input")pair_input=std::filesystem::absolute(value);else if(key=="--pair-input-sha256")pair_input_sha=value;
        else if(key=="--reverse-insertion")spec.reverse_exit_insertion=number(value)!=0;else if(key=="--swap-ids")spec.swap_exit_ids=number(value)!=0;
        else throw std::invalid_argument("Unknown memory fixture test option "+key);}
    if(!corpus.empty())need(native&&!prefix_only&&mode=="teacher"&&spec.split==memory::Split::Train&&spec.release_decision==10,
        "Memory training publication requires a full TRAIN Teacher release10 response");
    pure_tests();if(!native)return 0;need(mode=="teacher"||mode=="idle"||mode=="always-left","Unknown memory native control");
    memory::Control control;control.prefix_only=prefix_only;control.source_policy_identity={{"synthetic_native_control",mode},{"not_NN_competence",true}};
    J pair_proof=nullptr;std::unique_ptr<memory::Episode> first,second;
    if(!prefix_only){need(!pair_input.empty()&&curved::typed_growth::verify_file_sha256(pair_input,pair_input_sha),"Full response needs a SHA-pinned paired prefix input manifest");
        J inputs;{std::ifstream f(pair_input);f>>inputs;}const auto read=[&](const J &j){memory::ReadPins pins;pins.training=false;
            pins.binary_sha256=j.at("binary").at("sha256");pins.metadata_sha256=j.at("metadata").at("sha256");pins.verify_file=curved::typed_growth::verify_file_sha256;
            return memory::read_pair_reference(j.at("binary").at("path").get<std::string>(),j.at("metadata").at("path").get<std::string>(),pins);};
        first=std::make_unique<memory::Episode>(read(inputs.at("a")));second=std::make_unique<memory::Episode>(read(inputs.at("b")));
        pair_proof=memory::compare_release_pair(*first,*second);const auto *own=first->spec.cue_variant==spec.cue_variant?first.get():second.get();
        const auto *other=own==first.get()?second.get():first.get();
        need(memory::case_key(own->spec)==memory::case_key(spec)&&own->metrics.at("source_policy_identity")==control.source_policy_identity,
            "Paired prefix does not match requested physical case/controller");
        control.release_guard=[own,other](const memory::ReleaseSnapshot &live){auto current=*own;current.release=live;memory::compare_release_pair(current,*other);
            for(unsigned i=0;i<live.native_input.memory.size();++i)need(std::bit_cast<std::uint32_t>(live.native_input.memory[i])==
                std::bit_cast<std::uint32_t>(own->release->native_input.memory[i]),"Live history recurrent memory differs from its approved prefix");return true;};
    }
    memory::Session session(std::filesystem::absolute(argv[1])/"assets");
    auto episode=session.run(spec,mode=="teacher"?memory::Mode::Teacher:memory::Mode::Frozen,mode=="teacher"?memory::Policy{}:memory::Policy(mode=="idle"?idle:always_left),control);
    if(!prefix_only){episode.metrics["pair_current_packet_qualified"]=true;episode.metrics["pair_current_packet_proof"]=pair_proof;}
    std::cout<<episode.metrics.dump(2)<<'\n'<<std::flush;
    if(!prefix_only&&mode=="idle")need(episode.metrics.at("passed")==false&&episode.metrics.at("first_use").at("id")==0,"Idle control was credited with a native Use");
    if(!prefix_only&&mode=="always-left")need(episode.metrics.at("first_use").at("id")==episode.metrics.at("native_exit_ids_left_right").at(0)&&
        episode.metrics.at("first_use").at("correct")== (spec.cue_variant==1)&&episode.metrics.at("native_accepted_uses").get<unsigned>()>0,
        "Always-left counterexample did not prove physically accepted first choice at left Exit");
    if(!reference.empty()){auto binary=reference;binary+=".bin";auto metadata=reference;metadata+=".json";memory::write_pair_reference(binary,metadata,episode);}
    if(!corpus.empty()){auto binary=corpus;binary+=".bin";auto metadata=corpus;metadata+=".json";
        memory::write_corpus(binary,metadata,std::span(&episode,1));
        memory::ReadPins pins;pins.binary_sha256=curved::typed_growth::file_sha256(binary);pins.metadata_sha256=curved::typed_growth::file_sha256(metadata);
        pins.verify_file=curved::typed_growth::verify_file_sha256;const auto verified=memory::read_corpus(binary,metadata,pins);
        need(verified.episodes.size()==1&&verified.episodes[0].frames.size()==episode.frames.size(),"Published memory corpus failed native TRAIN roundtrip");
        std::cout<<J{{"schema","typed-memory-published-training-corpus-v1"},{"passed",true},{"binary",{{"path",binary.string()},{"sha256",pins.binary_sha256}}},
            {"metadata",{{"path",metadata.string()},{"sha256",pins.metadata_sha256}}},{"frames",episode.frames.size()},{"no_model_memory_labels",true}}.dump(2)<<'\n';}
    return !prefix_only&&mode=="teacher"?(episode.metrics.at("passed")==true?0:2):0;
}catch(const std::exception &e){std::cerr<<"Memory fixture failed: "<<e.what()<<'\n';return 1;}}
