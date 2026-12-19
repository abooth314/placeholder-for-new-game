#include "lab.hpp"
#include "batch.hpp"
#include "typed_memory_fixture.hpp"
#include "typed_microarena.hpp"
#include "typed_growth_file_identity.hpp"
#include <cstring>
#include <fstream>
#include <charconv>
#include <string_view>

namespace curved::field_lab {
namespace micro=typed_microarena;
namespace memory=typed_memory_fixture;
namespace {
unsigned number(std::string_view s) {
    unsigned v{};
    auto [end,err]=std::from_chars(s.data(),s.data()+s.size(),v);
    check(err==std::errc() && end==s.data()+s.size(),"Expected unsigned integer");
    return v;
}
template<std::size_t N> double difference(field::Vec<N> x, const J &expected) {
    const auto y=expected.get<field::Vec<N>>();
    double diff=0;
    for(unsigned i=0;i<N;++i) {
        check(std::isfinite(x[i]) && std::isfinite(y[i]),"Nonfinite comparison");
        diff=std::max(diff,std::abs(double(x[i])-y[i]));
    }
    return diff;
}
struct Comparison {
    double worst=0, expected=0, actual=0, relative=0;
    unsigned tests=0, changed=0;
};
template<std::size_t I,std::size_t A,std::size_t B,std::size_t O>
double error(const field::Head<I,A,B,O> &net,const J &data,Comparison &c) {
    double diff=0;
    check(data.at("x").size()==9 && data.at("y").size()==9,"Reference count");
    for(unsigned i=0;i<9;++i) {
        const auto x=data.at("x").at(i).get<field::Vec<I>>();
        const auto actual=net(x),expected=data.at("y").at(i).get<field::Vec<O>>();
        diff=std::max(diff,difference(actual,data.at("y").at(i)));
        for(unsigned j=0;j<O;++j) {
            const double delta=std::abs(double(actual[j])-expected[j]);
            if(delta>c.worst){c.worst=delta;c.expected=expected[j];c.actual=actual[j];}
            c.relative=std::max(c.relative,delta/(1.+std::abs(expected[j])));
            if((O==23 && j>=2) || (O==25 && j>=4) || (I==32 && O==2) || (O==15 && j<field::ordinary) ||
               (O==10 && j>=8) || O==1 || (I==40 && O==3 && j==0)) {
                ++c.tests;c.changed+=((expected[j]>0)!=(actual[j]>0));
            }
        }
        if constexpr((O==3 && I!=40) || O==6 || O==4 || O==9 || O==15) {
            constexpr auto size=O==15?field::ordinary:O;
            ++c.tests;
            c.changed+=std::max_element(expected.begin(),expected.begin()+size)-expected.begin()!=
                       std::max_element(actual.begin(),actual.begin()+size)-actual.begin();
        }
    }
    return diff;
}
template<std::size_t I,std::size_t O>
double error(const field::Linear<I,O> &net,const J &data) {
    double diff=0;
    check(data.at("x").size()==9 && data.at("y").size()==9,"Linear reference count");
    for(unsigned i=0;i<9;++i) {
        const auto x=data.at("x").at(i).get<field::Vec<I>>();
        diff=std::max(diff,difference(net(x),data.at("y").at(i)));
    }
    return diff;
}
void verify(const Run &run,unsigned role,const fs::path &path) {
    const auto &net=run.banks[role]->weights;
    std::ifstream file(path/("reference-"+std::to_string(role)+".json"));
    J ref;file>>ref;
    Comparison c;
    J e={{"plan",error(net.plan,ref.at("plan"),c)},{"rank",error(net.rank,ref.at("rank"),c)},
        {"travel",error(net.travel,ref.at("travel"),c)},{"fight",error(net.fight,ref.at("fight"),c)},
        {"scan",error(net.scan,ref.at("scan"),c)},{"track",error(net.track,ref.at("track"),c)},
        {"probe",error(net.probe,ref.at("probe"),c)},{"skill",error(net.skill,ref.at("skill"),c)},
        {"priority",error(net.priority,ref.at("priority"))},{"response",error(net.response,ref.at("response"))},
        {"maneuver",error(net.maneuver,ref.at("maneuver"))},{"coordination",error(net.coordination,ref.at("coordination"))},
        {"tactics",error(net.tactics,ref.at("tactics"))},{"utility",error(net.utility,ref.at("utility"))},
        {"pursuit",error(net.pursuit,ref.at("pursuit"))},{"navigation",error(net.navigation,ref.at("navigation"))},
        {"trajectory",error(net.trajectory,ref.at("trajectory"))},{"strategy",error(net.strategy,ref.at("strategy"))},
        {"adaptation",error(net.adaptation,ref.at("adaptation"))},{"survey",error(net.survey,ref.at("survey"))},
        {"formation",error(net.formation,ref.at("formation"))},{"posture",error(net.posture,ref.at("posture"))},
        {"opportunity",error(net.opportunity,ref.at("opportunity"))},{"commitment",error(net.commitment,ref.at("commitment"))},
        {"exchange",error(net.exchange,ref.at("exchange"))},{"relay",error(net.relay,ref.at("relay"))},
        {"escort",error(net.escort,ref.at("escort"))},{"departure",error(net.departure,ref.at("departure"))},
        {"dispatch",error(net.dispatch,ref.at("dispatch"))},{"consult",error(net.consult,ref.at("consult"))},
        {"balance",error(net.balance,ref.at("balance"))},{"detour",error(net.detour,ref.at("detour"))},
        {"footing",error(net.footing,ref.at("footing"))},{"recovery",error(net.recovery,ref.at("recovery"))},
        {"patrol",error(net.patrol,ref.at("patrol"))},
        {"stabilize",error(net.stabilize,ref.at("stabilize"))},
        {"release",error(net.release,ref.at("release"))},
        {"attention_in",error(net.attention.l1,ref.at("attention_in"))},
        {"attention_hidden",error(net.attention.l2,ref.at("attention_hidden"))},
        {"aperture",error(net.attention.out,ref.at("aperture"))},
        {"retention_in",error(net.retention.l1,ref.at("retention_in"))},
        {"retention_hidden",error(net.retention.l2,ref.at("retention_hidden"))},
        {"evict",error(net.retention.out,ref.at("evict"))},
        {"attention",error(net.attention,ref.at("attention"),c)},
        {"retention",error(net.retention,ref.at("retention"),c)},
        {"bearing_in",error(net.bearing.l1,ref.at("bearing_in"))},
        {"bearing_hidden",error(net.bearing.l2,ref.at("bearing_hidden"))},
        {"orientation",error(net.bearing.out,ref.at("orientation"))},
        {"bearing",error(net.bearing,ref.at("bearing"),c)},
        {"support_in",error(net.support.l1,ref.at("support_in"))},
        {"support_hidden",error(net.support.l2,ref.at("support_hidden"))},
        {"rendezvous",error(net.support.out,ref.at("rendezvous"))},
        {"support",error(net.support,ref.at("support"),c)},
        {"incantation",error(net.incantation,ref.at("incantation"))}};
    double diff=0;
    const auto &h=ref.at("history");
    for(unsigned sample=0;sample<2;++sample) {
        ai::AutonomousMemory state{};
        for(unsigned t=0;t<52;++t) {
            ai::AutonomousOutput out{};
            auto y=net.history.step(h.at("x").at(t).at(sample).get<field::Vec<8>>(),state,out);
            diff=std::max(diff,difference(y,h.at("y").at(t).at(sample)));
            state=out.memory;
        }
        for(unsigned layer=0;layer<6;++layer) {
            field::Vec<16> v;
            std::copy_n(state.begin()+16*layer,v.size(),v.begin());
            diff=std::max(diff,difference(v,h.at("final").at(layer).at(sample)));
        }
        diff=std::max(diff,difference(field::Vec<2>{state[state.size()-2],state.back()},h.at("final").at(6).at(sample)));
        for(auto i=state.begin()+96;i!=state.end()-2;++i) check(*i==0,"Spurious state");
    }
    e["history"]=diff;
    emit(run,role,{{"max_abs",e},{"largest_error_pair",{c.expected,c.actual}},{"max_scaled_error",c.relative},
        {"button_sign_rank_sign_or_argmax_checks",c.tests},{"decision_changes",c.changed}});
    check(!c.changed && c.relative<.000035 && diff<.000035,"Head decisions or normalized parity failed");
    for(const auto &v:e)check(v.get<double>()<.00035,"Round-trip parity failed");
}
auto policy(const Run &run,unsigned role,J &trace) {
    return [&run,role,&trace](const ai::AutonomousInput &input,ai::field::Requests *requests=nullptr){
        check(input.model==role,"Wrong role");
        field::Decision d;
        auto output=field::predict(*run.banks[role],input,d);
        if(requests)*requests=d.requests();
        if(run.trace) {
            const auto &s=input.observation.typed.self;
            trace.push_back({{"focus",d.focus},{"goal",d.goal},{"plan",d.plan},{"history",d.history},
                {"stealth",input.observation.self[field::Sneaking]},
                {"can_sprint",input.observation.self[ai::AutoSprintCapacity]},
                {"weapon_phase",input.observation.self[ai::AutoAbilityBegin+25]},
                {"search_ready",input.observation.self[field::SearchReady]},
                {"reply",input.observation.self[field::ReplyStatus]},
                {"modes",d.modes},{"strategy",d.strategy},{"tactics",d.tactics},
                {"skill",d.skill},{"considered",d.considered},{"skill_target",d.skill_target},
                {"skill_output",d.skill_output},{"exchange",d.equipment},{"probe",unsigned(d.probe)},
                {"sweep",unsigned(d.sweep)},{"mask",input.observation.trigger_mask},
                {"planning",d.planning},{"traveling",d.traveling},{"fighting",d.fighting},
                {"look",{output.heads[0].real(),output.heads[0].imag()}},
                {"move",{output.heads[1].real(),output.heads[1].imag()}},
                {"requested",s.requested},{"accepted",s.accepted},{"logits",output.request_logits}});
        }
        return output;
    };
}
void arena(const Run &run,unsigned role) {
    micro::Session session(run.root/"assets",{field::idle_radius});
    for(unsigned i=0;i<run.count;++i) for(unsigned scenario=0;scenario<10;++scenario) {
        if(run.task=="relief" && scenario!=unsigned(micro::Scenario::DefendPost))continue;
        if((run.task=="raw")!=(scenario==2)) continue;
        micro::Spec spec{role,(run.split<<30)|(run.seed+i*101+scenario*11),micro::Split(run.split),
            micro::Scenario(scenario),run.split*4+i%4,i*10+scenario,24};
        spec.distant_defense=run.task=="relief";
        J trace=J::array();
        auto forward=policy(run,role,trace);
        auto e=session.run_field(spec,[&](const auto &input,auto &requests){return forward(input,&requests);});
        auto &m=e.metrics;
        check(m.at("missed_native_decisions")==0 && m.at("accepted_training_updates")==0 &&
            m.at("recurrent_continuity_max_error")==0 && m.at("teacher_actions_executed")==false,
            "Invalid arena episode");
        m.erase("decision_context");
        if(run.trace)m["trace"]=std::move(trace);
        emit(run,role,std::move(m));
    }
}
void recall(const Run &run,unsigned role,const fs::path &folder) {
    // The world epoch is part of the comparison. The Python driver replays
    // the identical list of cases in a fresh process for each treatment.
    memory::Session session(run.root/"assets",{field::idle_radius});
    const unsigned cue=number(run.task.substr(run.task.size()-1));
    const auto op=run.task.substr(0,run.task.size()-1);
    check((cue==1 || cue==2) && (op=="prefix" || op=="memory" || op=="zero" || op=="swap"),
        "Unknown paired treatment");
    for(unsigned i=0;i<run.count;++i) {
        memory::Control ctrl;
        ctrl.source_policy_identity={{"format",field::version},{"bank",std::to_string(run.banks[role]->digest)},
            {"native","Field"},{"idle_radius",field::idle_radius}};
        memory::Spec spec{role,(run.split<<30)|(run.seed+i*101),memory::Split(run.split),
            run.split*4+i%4,i,12,cue,10+10*(i%3),bool(i%2),bool((i/2)%2)};
        J trace=J::array();
        auto forward=policy(run,role,trace);
        const auto file=[&](unsigned c) {return "r"+std::to_string(role)+"-i"+std::to_string(i)+"-c"+std::to_string(c);};
        if(op=="prefix") {
            ctrl.prefix_only=true;
            auto episode=session.run(spec,memory::Mode::Frozen,forward,ctrl);
            const auto base=file(cue);
            const auto binary=folder/(base+".bin"),metadata=folder/(base+".json");
            memory::write_pair_reference(binary,metadata,episode);
            emit(run,role,{{"prefix",base},{"binary",typed_growth::file_sha256(binary)},
                {"metadata",typed_growth::file_sha256(metadata)}});
            continue;
        }
        const auto read=[&](unsigned c) {
            const auto base=file(c);
            J pins;std::ifstream stream(folder/(base+".pins"));stream>>pins;
            check(pins.at("prefix")==base,"Unexpected prefix identity");
            return std::make_unique<memory::Episode>(memory::read_pair_reference(folder/(base+".bin"),
                folder/(base+".json"),{pins.at("binary"),pins.at("metadata"),typed_growth::verify_file_sha256,false}));
        };
        const auto own=read(cue),other=read(3-cue);
        auto proof=memory::compare_release_pair(*own,*other);
        check(memory::case_key(own->spec)==memory::case_key(spec) &&
            own->metrics.at("source_policy_identity")==ctrl.source_policy_identity,"Pair scope or model mismatch");
        ctrl.release_guard=[&](const memory::ReleaseSnapshot &live) {
            auto snapshot=std::make_unique<memory::Episode>(*own);
            snapshot->release=live;
            memory::compare_release_pair(*snapshot,*other);
            return std::memcmp(live.native_input.memory.data(),own->release->native_input.memory.data(),
                sizeof(ai::AutonomousMemory))==0;
        };
        if(op=="zero")ctrl.diagnostic=memory::Diagnostic::ZeroAtRelease;
        if(op=="swap") {
            ctrl.diagnostic=memory::Diagnostic::OppositeCueAtRelease;
            ctrl.opposite_cue_memory=other->release->native_input.memory;
        }
        auto episode=session.run(spec,memory::Mode::Frozen,forward,ctrl);
        auto &m=episode.metrics;
        m["pair_proof"]=proof;
        m["pair_current_packet_qualified"]=true;
        m.erase("raw_inference_or_teacher_output_diagnostics");
        if(run.trace)m["trace"]=std::move(trace);
        emit(run,role,std::move(m));
    }
}
}
// A single, long-lived, train-only simulator. Recreate the world, learner
// and recurrent state every episode, including when reusing the same bank.
// The immutable source is never changed. Only the skip layers are writable.
void evaluate_candidates(const Run &base) {
    check(!base.trace && !base.split,"Evolution is restricted to training");
    for(std::string line;std::getline(std::cin,line);) {
        const auto job=J::parse(line);
        auto run=base;
        run.task=job.at("task").get<std::string>();
        run.seed=job.at("seed").get<unsigned>();
        run.count=job.at("count").get<unsigned>();
        const auto role=job.at("role").get<unsigned>();
        check(run.seed<1000000000 && run.count && run.count<1000 && run.banks.at(role),"Bad training episode");
        for(const auto &patch:job.at("patches")) {
            const auto index=patch.at("role").get<unsigned>();
            check(bool(base.banks.at(index)),"Untrained role");
            auto bank=std::make_shared<field::Bank>(*base.banks[index]);
            auto &weights=bank->weights;
            constexpr auto start=offsetof(field::Weights,priority);
            auto bytes=std::as_writable_bytes(std::span(&weights,1)).subspan(start);
            for(const auto &item:patch.at("replace")) {
                const unsigned offset=item.at(0).get<unsigned>();
                const auto value=item.at(1).get<float>();
                check(std::isfinite(value) && std::abs(value)<=64 && offset<bytes.size()/sizeof(float),
                      "Invalid proposed coefficient");
                std::memcpy(bytes.data()+offset*sizeof(float),&value,sizeof(float));
            }
            bank->digest=field::parameter_digest(weights);
            run.banks[index]=std::move(bank);
        }
        const auto kind=run.task.substr(0,run.task.find('-'));
        if(run.task=="batch")training_batch(run,role,job);
        else if(kind=="duel" || kind=="cross" || kind=="squad" || kind=="contest" || kind=="defense" || kind=="recover" ||
           kind=="hold" || kind=="reinforce" || kind=="split")team(run,role);
        else if(kind=="marks")marksmanship(run,role);
        else if(kind=="contacts" || kind=="mixed" || kind=="live" || kind=="tracking")drill(run,role);
        else throw std::runtime_error("Unknown native training case");
    }
}
int start(int argc,char **argv) {
    check(argc>=8 && argc<=10,"Usage: curved_field_lab ROOT MODELS TASK ROLE|all BASE_SEED COUNT SPLIT [REFERENCE_DIR|OPPONENT] [trace|--case-threads=N]");
    unsigned threads=1;
    constexpr std::string_view flag="--case-threads=";
    if(argc>8 && std::string_view(argv[argc-1]).starts_with(flag)) {
        threads=number(std::string_view(argv[--argc]).substr(flag.size()));
        check(threads>=1 && threads<=4,"Expected 1 to 4 case threads");
    }
    Run run;
    run.root=argv[1];run.folder=argv[2];run.banks=field::load_roster(run.folder);
    run.task=argv[3];run.seed=number(argv[5]);run.count=number(argv[6]);run.split=number(argv[7]);
    check(run.count && run.count<100000 && run.seed<1000000000 && run.split<=2,"Invalid case partition");
    run.trace=argc>=9 && std::string_view(argv[argc-1])=="trace";
    const bool opposed=run.task.find("-spar")!=std::string::npos || run.task=="evaluate";
    const bool opponent_folder=opposed && argc-int(run.trace)==9;
    if(opposed)run.opponent=opponent_folder?field::load_roster(argv[8]):run.banks;
    const bool paired=run.task.starts_with("prefix") || run.task.starts_with("memory") ||
        run.task.starts_with("zero") || run.task.starts_with("swap");
    check(run.task=="verify"?argc==9 && !run.trace:argc==8+int(paired)+int(run.trace)+int(opponent_folder),
          "Invalid optional argument");
    if(run.task=="evaluate") {
        check(threads==1 && std::string_view(argv[4])=="all","Expected source roster and serial training interface");
        evaluate_candidates(run);return 0;
    }
    const auto kind=run.task.substr(0,run.task.find('-'));
    const bool group=kind=="squad" || kind=="contest" || kind=="split" || kind=="hold" || kind=="reinforce";
    const bool compact=group || kind=="duel" || kind=="cross" || kind=="defense" || kind=="recover";
    check(threads==1 || compact || run.task.starts_with("marks-"),
          "Case threads require compact skirmishes or the bow range");
    const auto one=[&](unsigned role) {
        check(run.banks.at(role)!=nullptr,"Role outside roster");
        if(run.task=="verify")verify(run,role,argv[8]);
        else if(paired)recall(run,role,argv[8]);
        else if(run.task=="micro" || run.task=="raw" || run.task=="relief")arena(run,role);
        else if(kind=="marks" && threads>1)validation_batch(run,role,threads);
        else if(kind=="marks")marksmanship(run,role);
        else if(kind=="triage")triage(run,role);
        else if(kind=="relay")relay(run,role);
        else if(kind=="crowd")crowd(run,role);
        else if(kind=="approach")approach(run,role);
        else if(compact && threads>1)validation_batch(run,role,threads);
        else if(compact)team(run,role);
        else drill(run,role);
    };
    if(group) {
        check(std::string_view(argv[4])=="all","Team exercises require the full roster");
        one(0);
    }
    else if(std::string_view(argv[4])=="all") for(auto role:field::roles)one(role);
    else one(number(argv[4]));
    return 0;
}
}
int main(int argc,char **argv) try {return curved::field_lab::start(argc,argv);}
catch(const curved::typed_microarena::AdmissionError &e) {
    std::cerr<<e.what()<<" "<<e.diagnostics.dump()<<std::endl;
    return 2;
} catch(const std::exception &e) {std::cerr<<e.what()<<std::endl;return 1;}
