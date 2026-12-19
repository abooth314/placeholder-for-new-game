#include "ai/combat_learner.hpp"
#include "app/training_metrics.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
namespace {
namespace ai=curved::combat_ai;
unsigned checks=0;
void require(bool condition,const char *message) {++checks;if(!condition) throw std::runtime_error(message);}
class Capture final:public ai::Compute {
public:
    bool accept=false,pair_support=true,ready=false,report_scores=false;
    unsigned pair_attempts=0,pair_submissions=0,single_submissions=0;
    bool retained_bow=false,first_anchor_only=false;
    std::vector<ai::AutonomousInput> inputs;
    std::span<const float> candidate;
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>) override{return false;}
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override{return ai::Poll::Failed;}
    bool submit_training(const ai::Weights&,const ai::Weights&,std::span<const ai::Sequence>) override{return false;}
    ai::Poll read_training(ai::Weights&) override{return ai::Poll::Failed;}
    bool submit_autonomous_inference(std::span<const ai::ModelBank>,std::span<const ai::AutonomousInput> batch) override {
        inputs.assign(batch.begin(),batch.end());return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> batch) override {
        for(unsigned i=0;i<batch.size();++i) {
            batch[i]={};batch[i].typed_clocked=true;
            if(report_scores) {
                batch[i].request_logits[ai::AutoJump]=-3.5f;batch[i].request_logits[16]=1.25f;
                batch[i].heads.back()={.75f,0};
            }
            for(unsigned j=0;j<batch[i].memory.size();++j) batch[i].memory[j]=inputs[i].observation.self[2]+1+float(j)*.001f;
        }
        return ai::Poll::Ready;
    }
    bool submit_autonomous_training(std::span<const float> weights,const ai::AutonomousSequence &sequence,unsigned model,std::uint64_t) override {
        return inspect(weights,std::span(&sequence,1),model);
    }
    bool submit_autonomous_training_batch(std::span<const float> weights,std::span<const ai::AutonomousSequence> sequences,unsigned model,std::uint64_t revision) override {
        if(sequences.size()==2) ++pair_attempts;
        if(!pair_support) return Compute::submit_autonomous_training_batch(weights,sequences,model,revision);
        return inspect(weights,sequences,model);
    }
    bool inspect(std::span<const float> weights,std::span<const ai::AutonomousSequence> sequences,unsigned model) {
        if(!accept) return false;
        require(sequences.size()==1 || sequences.size()==2,"Replay batch must have one or two independent sequences");
        const unsigned learn=sequences.size()==2?16:32;
        std::array<float,2> episodes{},sources{};
        std::array<std::array<bool,2>,2> negative{},positive{};
        unsigned learning=0;bool draw=false,release=false,hold=false;
        for(unsigned s=0;s<sequences.size();++s) {
            const auto &sequence=sequences[s];const ai::AutonomousReplayStep *first=nullptr,*previous=nullptr;
            unsigned loss_rows=0;
            for(unsigned i=0;i<sequence.steps.size();++i) {
                const auto &step=sequence.steps[i];
                if(i>ai::autonomous_burn_in+learn) require(!step.active,"Paired trailing frames must stay inactive");
                if(!step.active) continue;
                require(step.supervised,"Paired experiment must never mix policy rows into teacher loss");
                require(step.reward==0 && step.behavior.log_probability==0,"Labels cannot fabricate RL credit/probabilities");
                require(step.observation.self[0]==float(model),"Replay must preserve class ownership");
                if(!first) {first=&step;episodes[s]=step.observation.self[1];sources[s]=step.observation.self[3];}
                require(step.observation.self[1]==episodes[s] && step.observation.self[3]==sources[s],"Sequence crossed episode or supervised-source boundary");
                if(previous) require(step.observation.self[2]==previous->observation.self[2]+1,"Sequence lost its contiguous native context");
                previous=&step;
                if(i>=ai::autonomous_burn_in && i<ai::autonomous_burn_in+learn) {
                    ++loss_rows;
                    for(unsigned axis=0;axis<2;++axis) {
                        negative[s][axis]|=step.behavior.controls[axis]<=-ai::supervised_steering_threshold;
                        positive[s][axis]|=step.behavior.controls[axis]>=ai::supervised_steering_threshold;
                    }
                    draw|=(step.behavior.semantic_requests&(1U<<ai::AutoPrimary))!=0;
                    release|=(step.behavior.semantic_requests&(1U<<ai::AutoRelease))!=0;
                    hold|=step.behavior.semantic_requests==0;
                }
            }
            require(first!=nullptr,"Sequence must contain real observations");
            const float decision=first->observation.self[2];
            if(first_anchor_only && sequences.size()==2) {
                require(decision==0 && sequence.steps[ai::autonomous_burn_in].active &&
                    sequence.steps[ai::autonomous_burn_in].observation.self[2]==0,
                    "The first-decision anchor must remain in the loss window");
                for(unsigned i=0;i<ai::autonomous_burn_in;++i)
                    require(!sequence.steps[i].active,"A chain-start anchor must preserve padded burn-in");
            }
            for(unsigned j=0;j<sequence.initial_memory.size();++j)
                require(sequence.initial_memory[j]==(decision==0?0.f:decision+float(j)*.001f),"Sequence must retain the exact incoming native memory of its first real row");
            if(sequences.size()==2) require(loss_rows==16,"Each paired trajectory must supply sixteen actual learning rows");
            learning+=loss_rows;
        }
        if(sequences.size()==2) {
            require(episodes[0]!=episodes[1],"Opposing labels must come from different episode chains");
            require(sources[0]==sources[1],"Paired trajectories must share the same supervised source");
            require((negative[0][0] && positive[1][0]) || (negative[0][1] && positive[1][1]),"Opposite signed anchor labels must both occur inside their own loss windows");
            require(learning==32,"Two trajectories must preserve exactly thirty-two learning decisions");
            ++pair_submissions;
        } else {++single_submissions;retained_bow|=draw && release && hold;}
        candidate=weights;ready=true;return true;
    }
    ai::Poll read_autonomous_training(std::span<float> weights) override {
        if(!ready) return ai::Poll::Failed;
        std::ranges::copy(candidate,weights.begin());ready=false;return ai::Poll::Ready;
    }
    std::string_view device() const override{return "Paired trajectory contract fixture";}
};
void teacher_boundary(const std::filesystem::path &root) {
    using namespace ai;
    auto backend=std::make_unique<Capture>();backend->report_scores=true;
    Learner learner(load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(backend),
                    {.weights=WeightSet::AutonomousTypedClocked});
    learner.mode(Mode::Learn);learner.set_fast_forward(true);
    auto sample=std::make_unique<Sample>();sample->actor=921;sample->faction=0;sample->input.model=1;
    learner.inspect_actor(sample->actor);
    auto &o=sample->autonomous_observation;o.typed.self.valid=1;o.self[AutoClass]=1;
    o.weapon_mask=(1U<<unsigned(Intent::BothBumpers))|(1U<<unsigned(Intent::Rune));
    o.trigger_mask=(1U<<AutoBothBumpers)|(1U<<AutoJump)|(1U<<AutoSprint);
    sample->autonomous_teaching=AutonomousTeaching{{},true};
    auto &demo=sample->autonomous_teaching->action;
    demo.weapon=unsigned(Intent::Mount); // out of range, adjacent to BothBumpers
    demo.semantic_requests=(1U<<AutoJump)|(1U<<AutoGuardButton)|(1U<<15);
    demo.triggers=1U<<AutoSprint;
    learner.tick(3,std::span(sample.get(),1));
    const auto *choice=learner.last_choice(sample->actor);
    require(choice && choice->autonomous,"No typed teacher action");
    const auto first=*choice->autonomous;
    demo={};demo.weapon=unsigned(Intent::Rune);
    o.self[AutoCommandAccepted]=1;
    o.typed.self.measurement_known=1;o.typed.self.measurement_seconds=.1f;
    o.typed.self.accepted=1U<<AutoJump;
    learner.tick(6,std::span(sample.get(),1));
    const auto &d=learner.stats().autonomous_controls[0][1];
    const auto *trace=learner.inspection();
    require(trace && trace->autonomous && trace->autonomous->teacher_executed &&
            trace->autonomous->output.heads.back().real()==.75f && trace->autonomous->behavior.value==0 &&
            !d.behavior_log_probability.count,"Teacher action confused with policy prediction");
    std::cout<<"Teacher weapon "<<first.weapon<<", triggers "<<first.triggers<<", semantic "<<first.semantic_requests
             <<", reported Sprint/Rune "<<d.semantic_pressed[AutoSprint]<<"/"<<d.semantic_pressed[16]
             <<", receipts "<<d.receipt_observations<<'\n';
    require(first.weapon==0 && first.triggers==((1U<<AutoJump)|(1U<<AutoSprint)) &&
            first.semantic_requests==first.triggers,"Executed teacher buttons disagree with the typed label");
    require(d.semantic_pressed[AutoJump]==1 && d.semantic_pressed[AutoSprint]==1 && d.semantic_pressed[16]==1 &&
            !d.semantic_pressed[AutoGuardButton] && !d.semantic_pressed[15] && !d.semantic_pressed[AutoBothBumpers],
            "Diagnostic lost a teacher button or reported a masked label");
    require(d.receipt_observations==1 && d.semantic_accepted[AutoJump]==1,"Receipt inferred from age instead of measurement validity");
    const auto metrics=curved::training_learner_metrics(learner).at("classes").at(learner.profiles()[1].base).at("learn");
    const auto &jump=metrics.at("buttons").at("jump");
    const auto &rune=metrics.at("semantic_requests").at("rune");
    std::cout<<"Jump diagnostics "<<jump.dump()<<", Rune "<<rune.dump()<<"\n";
    require(!jump.contains("score_magnitude_squared") && jump.at("request_logit").at("mean")==-3.5 &&
            !metrics.contains("weapon_choices"),"Typed report labelled a real logit as a squared magnitude or a categorical action");
    require(rune.at("request_logit").at("mean")==1.25 && rune.at("pressed")==1 &&
            std::abs(rune.at("press_probability").at("mean").get<float>()-typed_sigmoid(1.25f))<1.e-6f,
            "Typed report dropped the extra request scores");
    const auto misses=learner.stats().missed;
    sample->input.model=classes;learner.tick(9,std::span(sample.get(),1));sample->input.model=1;
    demo.move={0,std::numeric_limits<float>::infinity()};learner.tick(12,std::span(sample.get(),1));demo.move={};
    auto &row=o.objects[63];row[AutoPresent]=row[AutoFocusEligible]=1;o.typed.objects[63].valid=1;
    sample->autonomous_ids[63]=11;o.typed.objects[63].identity=12;
    learner.tick(15,std::span(sample.get(),1));
    o.typed.objects[63].identity=11;
    o.objects[0][AutoPresent]=1;sample->autonomous_ids[0]=o.typed.objects[0].identity=11;
    o.typed.objects[0].valid=o.typed.objects[0].actor=1;
    learner.tick(18,std::span(sample.get(),1));
    require(learner.stats().missed==misses+4 && learner.last_choice(sample->actor)->tick==6,
            "Invalid role, nonfinite teacher or ambiguous object identity reached the learner");
    o.objects[0][AutoPresent]=0;demo.focus_index=63;
    o.self[AutoClass]=2;learner.tick(21,std::span(sample.get(),1));o.self[AutoClass]=1;
    require(learner.stats().missed==misses+5 && learner.last_choice(sample->actor)->tick==6,
            "An observation from another pilot class reached this bank");
    learner.tick(24,std::span(sample.get(),1));
    require(learner.last_choice(sample->actor)->autonomous->focus_id==11,"Recovered last pointer failed identity binding");
}
void collect(ai::Learner &learner,unsigned episodes,bool single_chain=false,bool first_only=false) {
    learner.mode(ai::Mode::Learn);learner.set_fast_forward(true);
    std::array<ai::Sample,2> samples{};
    for(unsigned episode=0;episode<episodes;++episode) {
        for(unsigned decision=0;decision<80;++decision) {
            for(unsigned model=0;model<samples.size();++model) {
                auto &sample=samples[model];sample.actor=810+model;sample.faction=0;sample.input.model=model;
                auto &o=sample.autonomous_observation;o.self[0]=float(model);o.self[1]=float(episode);o.self[2]=float(decision);o.self[3]=single_chain?1.f:float(episode%2);
                o.self[ai::AutoLookRateLimit]=4;o.typed.self.valid=1;o.self[ai::AutoClass]=float(model);
                o.weapon_mask=(1U<<unsigned(ai::Intent::Route))|(1U<<unsigned(ai::Intent::Primary))|(1U<<unsigned(ai::Intent::Release));
                ai::AutonomousAction action;const unsigned quadrant=single_chain?(decision/20)%4:(episode/2)%4;
                action.look={quadrant<2?-1.5f:1.5f,quadrant%2?-1.5f:1.5f};
                if(first_only && decision!=0) action.look={};
                action.weapon=decision%8==2?unsigned(ai::Intent::Primary):decision%8==6?unsigned(ai::Intent::Release):0;
                sample.autonomous_teaching=ai::AutonomousTeaching{action,single_chain || episode%2==0};
            }
            learner.tick(3+decision*3,samples);
        }
        learner.end_world();
    }
    for(unsigned model=0;model<samples.size();++model) learner.demonstration_replay_period(model,1);
}
void paired(const std::filesystem::path &root) {
    auto backend=std::make_unique<Capture>();auto *capture=backend.get();
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(backend),
        {.weights=ai::WeightSet::AutonomousTypedClocked,.supervised_sampling=ai::SupervisedReplaySampling::PairedTrajectories,.accepted_updates_per_class_limit=16});
    collect(learner,8);capture->accept=true;
    std::array<std::array<std::array<unsigned,3>,2>,2> counts{};
    std::array<std::uint64_t,2> seen{};
    for(unsigned n=0;n<128;++n) {
        learner.tick(100000+n*30,{});require(learner.settle(),"Paired training must settle at the boundary");
        for(unsigned model=0;model<2;++model) {
            const auto &d=learner.stats().autonomous_completed_batches[model];if(!d.accepted || d.sequence==seen[model]) continue;seen[model]=d.sequence;
            require(d.supervised_source>=1 && d.supervised_source<=2,"Paired source must remain explicit");
            ++counts[model][d.supervised_source-1][d.paired_axis];
            require(d.sequence_count==(d.paired_axis?2U:1U),"Sequence count must match accepted sampler receipt");
            if(d.paired_axis) {
                require(d.learning_steps==32 && d.sequence_learning_steps==std::array<unsigned,2>{16,16},"Diagnostic loss rows must exclude each bootstrap");
                require(d.sequence_chain_ids[0]!=0 && d.sequence_chain_ids[0]!=d.sequence_chain_ids[1],"Diagnostic chains must be stable and distinct");
                require(d.steering_labels[2*(d.paired_axis-1)]>0 && d.steering_labels[2*(d.paired_axis-1)+1]>0,"Diagnostic signed labels must aggregate both trajectories");
            } else require(d.label_events>0,"Reserved original sampler half must preserve bow events");
        }
    }
    for(unsigned model=0;model<2;++model) {
        require(learner.stats().updates[model]==16,"Accepted update budgets must be exact per class");
        for(const auto &source:counts[model]) require(source==std::array<unsigned,3>{4,2,2},"Every source must retain half events and cycle paired yaw/pitch by accepted updates");
    }
    require(capture->retained_bow && capture->pair_submissions==16,"Paired experiment must retain bow cycles and one accepted step per pair");
}
void fallback(const std::filesystem::path &root) {
    auto backend=std::make_unique<Capture>();auto *capture=backend.get();
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(backend),
        {.weights=ai::WeightSet::AutonomousTypedClocked,.supervised_sampling=ai::SupervisedReplaySampling::PairedTrajectories,.accepted_updates_per_class_limit=4});
    collect(learner,1,true);capture->accept=true;
    for(unsigned n=0;n<32;++n) {learner.tick(200000+n*30,{});require(learner.settle(),"Fallback training must settle");}
    require(capture->pair_attempts==0 && capture->single_submissions==8,"One chain with both signs must fall back to original sequences");
    require(capture->retained_bow,"Missing independent pair must preserve original bow lessons");
}
void first_decision_anchors(const std::filesystem::path &root) {
    auto backend=std::make_unique<Capture>();auto *capture=backend.get();
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(backend),
        {.weights=ai::WeightSet::AutonomousTypedClocked,.supervised_sampling=ai::SupervisedReplaySampling::PairedTrajectories,.accepted_updates_per_class_limit=4});
    collect(learner,8,false,true);capture->first_anchor_only=true;capture->accept=true;
    for(unsigned n=0;n<32;++n) {learner.tick(250000+n*30,{});require(learner.settle(),"Chain-start paired training must settle");}
    require(capture->pair_submissions==4,"Each source/class must admit opposing first-decision-only anchors");
    for(unsigned model=0;model<2;++model) {
        const auto &d=learner.stats().autonomous_completed_batches[model];
        require(d.accepted && d.paired_axis==1 && d.paired_attempts==1 && d.paired_fallbacks==0,
                "Chain-start pair must be accepted without silent event fallback");
        require(d.sequence_mean_look_targets[0][0]<0 && d.sequence_mean_look_targets[1][0]>0,
                "Opposing first anchors must retain their signed sequence mean targets");
    }
}
void unsupported(const std::filesystem::path &root) {
    auto backend=std::make_unique<Capture>();auto *capture=backend.get();
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(backend),
        {.weights=ai::WeightSet::AutonomousTypedClocked,.supervised_sampling=ai::SupervisedReplaySampling::PairedTrajectories,.accepted_updates_per_class_limit=4});
    collect(learner,8);capture->accept=true;capture->pair_support=false;
    for(unsigned n=0;n<16;++n) {learner.tick(300000+n*30,{});require(learner.settle(),"Unsupported paired submission must reject safely");}
    require(capture->pair_attempts>0 && capture->pair_submissions==0,"Base compute must reject unsupported multi-sequence batches");
    require(learner.stats().updates[0]==2 && learner.stats().updates[1]==2,"Rejected pairs cannot advance accepted source phase or class budgets");
    capture->pair_support=true;
    for(unsigned n=0;n<16;++n) {learner.tick(400000+n*30,{});require(learner.settle(),"Supported retry must settle");}
    require(learner.stats().updates[0]==4 && learner.stats().updates[1]==4,"Enabling backend support must resume the unchanged accepted phase");
}
}
int main(int argc,char **argv) {
    try {require(argc==2,"Pass repository root");teacher_boundary(argv[1]);paired(argv[1]);fallback(argv[1]);first_decision_anchors(argv[1]);unsupported(argv[1]);std::cout<<"typed_paired_replay_checks="<<checks<<'\n';return 0;}
    catch(const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}
}
