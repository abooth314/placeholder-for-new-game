#include "app/training_episode.hpp"
#include "app/guided_curriculum.hpp"
#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include "sim/autonomous_demonstration.hpp"
#include <algorithm>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace {
using namespace curved;
namespace ai=combat_ai;
unsigned checks=0;
void require(bool value,const char *message) { ++checks;if(!value) throw std::runtime_error(message); }
class CaptureCompute final:public ai::Compute {
  public:
    std::vector<ai::AutonomousInput> inputs;unsigned supervised=0,rl=0;
    bool accept=false,ready=false,check_markers=false,typed=false;
    std::vector<float> candidate;
    std::array<std::array<unsigned,2>,ai::classes> selected{};
    bool archer_cycle=false,archer_context=false;
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>) override { return false; }
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override { return ai::Poll::Failed; }
    bool submit_training(const ai::Weights &,const ai::Weights &,std::span<const ai::Sequence>) override {return false;}
    ai::Poll read_training(ai::Weights &) override {return ai::Poll::Failed;}
    bool submit_autonomous_inference(std::span<const ai::ModelBank>,std::span<const ai::AutonomousInput> batch) override {
        inputs.assign(batch.begin(),batch.end());return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> batch) override {
        for(auto &value:batch) {value={};value.typed_clocked=typed;}
        return ai::Poll::Ready;
    }
    bool submit_autonomous_training(std::span<const float> weights,const ai::AutonomousSequence &batch,unsigned model,std::uint64_t) override {
        bool teacher=false,policy=false;
        bool draw=false,release=false,hold=false;unsigned active=0;float episode=-1,previous=-1;
        for(unsigned index=0;index<batch.steps.size();++index) if(const auto &row=batch.steps[index];row.active) {
            ++active;
            if(check_markers) {
                require(row.observation.self[0]==float(model),"A recurrent sequence crossed class ownership");
                if(episode<0) episode=row.observation.self[1];
                require(row.observation.self[1]==episode,"A recurrent sequence crossed episode boundaries");
                require(previous<0 || row.observation.self[2]==previous+1,"Recurrent rows lost contiguous context");
                previous=row.observation.self[2];
            }
            if(row.supervised) {
                teacher=true;require(row.behavior.log_probability==0 && row.reward==0,"A demonstration has no sampled probability or RL reward");
                if(index>=ai::autonomous_burn_in && index<ai::autonomous_burn_in+ai::autonomous_learn_steps) {
                    draw|=row.behavior.weapon==unsigned(ai::Intent::Primary) || (row.behavior.semantic_requests&(1U<<ai::AutoPrimary));
                    release|=row.behavior.weapon==unsigned(ai::Intent::Release) || (row.behavior.semantic_requests&(1U<<ai::AutoRelease));
                    hold|=row.behavior.weapon==unsigned(ai::Intent::Route) && row.behavior.semantic_requests==0;
                }
            } else {policy=true;require(std::isfinite(row.behavior.log_probability),"Policy rows retain genuine finite sampled behavior probabilities");}
        }
        require(!(teacher && policy),"Supervised and sampled sequences have separate owners");
        supervised+=teacher;rl+=policy;
        if(!accept) return false;
        if(teacher && model==1) {archer_cycle|=draw && release && hold;archer_context|=active>ai::autonomous_learn_steps;}
        candidate.assign(weights.begin(),weights.end());ready=true;return true;
    }
    ai::Poll read_autonomous_training(std::span<float> weights) override {
        if(!ready) return ai::Poll::Failed;
        std::ranges::copy(candidate,weights.begin());ready=false;return ai::Poll::Ready;
    }
    std::string_view device() const override {return "Native teacher/replay contract fixture";}
};
void retained_native_labels(const std::filesystem::path &root) {
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    auto backend=std::make_unique<CaptureCompute>();auto *capture=backend.get();
    ai::Learner learner(profiles,{},std::move(backend),{.weights=ai::WeightSet::AutonomousComplex});
    TrainingEpisodeSpec spec{TrainingLesson::SkillCombat,18239,0,0,0};spec.phase=TrainingPhase::Demonstration;
    auto episode=make_training_episode(root/"assets",spec,learner);episode->world().set_fast_forward(true);
    while(!episode->finished()) episode->step();
    require(episode->metrics().at("per_class").at("core:archer").at("success").get<bool>(),"Retention fixture requires a successful native bow demonstration");
    learner.end_world();
    const auto recovery_before=learner.stats().recovery_labels[1];
    spec.phase=TrainingPhase::Practice;
    for(unsigned i=0;i<3;++i) {
        ++spec.seed;require(episode->reset(spec),"Retention fixture could not reset native episode");episode->world().set_fast_forward(true);
        while(!episode->finished()) episode->step();learner.end_world();
    }
    require(learner.stats().recovery_labels[1]-recovery_before>512,"Recovery must overflow the old shared supervised capacity");
    capture->accept=true;
    std::array<std::uint64_t,ai::classes> seen{};
    for(unsigned n=0;n<240;++n) {
        learner.tick(10000+n*30,{});
        for(unsigned model=0;model<ai::classes;++model) {
            const auto &batch=learner.stats().autonomous_completed_batches[model];
            if(!batch.accepted || batch.sequence==seen[model]) continue;seen[model]=batch.sequence;
            if(batch.supervised_source) {
                ++capture->selected[model][batch.supervised_source-1];
                require(batch.executed_records>0 && batch.recovery_records>0,"Both bounded supervised sources must remain resident");
                require(batch.replay_records<=512 && batch.executed_records<=512 && batch.recovery_records<=512,"Supervised storage must stay bounded per source/class");
                if(batch.supervised_source==1 && model==1)
                    require(batch.label_events>0,"Event sampling must retain demonstrated weapon transitions");
            }
        }
        bool covered=capture->archer_cycle && capture->archer_context;
        for(unsigned model=0;model<ai::classes;++model) if(model!=4)
            covered &= capture->selected[model][0]>=2 && capture->selected[model][1]>=2;
        if(covered) break;
    }
    require(capture->archer_cycle && capture->archer_context,"Executed bow draw/hold/release with recurrent context must actually train after recovery overflow");
    for(unsigned model=0;model<ai::classes;++model) if(model!=4)
        require(capture->selected[model][0]>=2 && capture->selected[model][1]>=2,"Every active class must sample both executed and recovery sources");
    for(unsigned model=0;model<ai::classes;++model) if(model!=4)
        require(std::abs(int(capture->selected[model][0])-int(capture->selected[model][1]))<=1,"Accepted source balance must be independent for each class");
    require(capture->rl>0,"Ordinary policy replay must remain available alongside supervised replay");
}
void label_sequence_boundaries(const std::filesystem::path &root) {
    auto backend=std::make_unique<CaptureCompute>();auto *capture=backend.get();capture->check_markers=true;
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(backend),{.weights=ai::WeightSet::AutonomousComplex});
    learner.mode(ai::Mode::Learn);
    std::array<ai::Sample,2> samples{};
    for(unsigned episode=0;episode<4;++episode) {
        for(unsigned decision=0;decision<180;++decision) {
            for(unsigned model=0;model<samples.size();++model) {
                auto &sample=samples[model];sample.actor=42+model;sample.faction=0;sample.input.model=model;
                auto &observation=sample.autonomous_observation;observation.self[0]=float(model);observation.self[1]=float(episode);observation.self[2]=float(decision);
                observation.weapon_mask=(1U<<unsigned(ai::Intent::Route))|(1U<<unsigned(ai::Intent::Primary))|(1U<<unsigned(ai::Intent::Release));
                ai::AutonomousAction action;action.weapon=decision%8==0?unsigned(ai::Intent::Primary):decision%8==4?unsigned(ai::Intent::Release):0;
                sample.autonomous_teaching=ai::AutonomousTeaching{action,episode==0};
            }
            learner.tick(3+decision*3,samples);
        }
        learner.end_world();
    }
    capture->accept=true;
    for(unsigned n=0;n<80;++n) learner.tick(10000+n*30,{});
    require(learner.stats().demonstration_updates[0]>0 && learner.stats().demonstration_updates[1]>0,"Boundary checks must inspect accepted supervised selections for both classes");
    require(learner.settle(),"Mixed replay must settle before changing its curriculum period");
    const auto policy_before=capture->rl,labels_before=capture->supervised;
    for(unsigned model=0;model<samples.size();++model) learner.demonstration_replay_period(model,1);
    for(unsigned n=0;n<96;++n) learner.tick(100000+n*30,{});
    require(learner.settle(),"Supervised foundation replay must settle");
    require(capture->supervised>labels_before,"Imitation-first period must actually train available labels");
    require(capture->rl==policy_before,"Imitation-first period must not interleave policy replay while labels are available");
    const auto updates=learner.training_updates();
    learner.mode(ai::Mode::Frozen);
    for(unsigned n=0;n<16;++n) learner.tick(200000+n*30,{});
    require(learner.training_updates()==updates,"Frozen validation must remain frozen after imitation-only training");
}
void steering_replay_coverage(const std::filesystem::path &root,unsigned followup) {
    auto backend=std::make_unique<CaptureCompute>();auto *capture=backend.get();capture->check_markers=true;
    capture->typed=true;
    ai::Learner learner(ai::load_profiles(root/"assets/core/combat_ai.lua"),{},std::move(backend),
        {.weights=ai::WeightSet::AutonomousTypedClocked,.supervised_sampling=ai::SupervisedReplaySampling::SteeringCoverage,
         .accepted_updates_per_class_limit=64,.steering_followup_decisions=followup});
    learner.mode(ai::Mode::Learn);
    std::array<ai::Sample,2> samples{};
    for(unsigned episode=0;episode<16;++episode) {
        const unsigned quadrant=(episode/2)%4;
        for(unsigned decision=0;decision<80;++decision) {
            for(unsigned model=0;model<samples.size();++model) {
                auto &sample=samples[model];sample.actor=840+model;sample.faction=0;sample.input.model=model;
                auto &o=sample.autonomous_observation;o.self[0]=float(model);o.self[1]=float(episode);o.self[2]=float(decision);
                o.self[ai::AutoLookRateLimit]=4;o.typed.self.valid=1;o.self[ai::AutoClass]=float(model);
                o.weapon_mask=(1U<<unsigned(ai::Intent::Route))|(1U<<unsigned(ai::Intent::Primary))|(1U<<unsigned(ai::Intent::Release));
                ai::AutonomousAction action;
                if(decision<10) action.look={quadrant<2?-1.5f:1.5f,quadrant%2?-1.5f:1.5f};
                action.weapon=decision%8==2?unsigned(ai::Intent::Primary):decision%8==6?unsigned(ai::Intent::Release):0;
                sample.autonomous_teaching=ai::AutonomousTeaching{action,episode%2==0};
            }
            learner.tick(3+decision*3,samples);
        }
        learner.end_world();
    }
    capture->accept=true;
    for(unsigned model=0;model<samples.size();++model) learner.demonstration_replay_period(model,1);
    std::array<std::array<std::array<unsigned,5>,2>,2> counts{};
    std::array<std::uint64_t,2> seen{};
    unsigned early=0;
    for(unsigned n=0;n<256;++n) {
        learner.tick(100000+n*30,{});require(learner.settle(),"Steering coverage batch must settle");
        for(unsigned model=0;model<samples.size();++model) {
            const auto &batch=learner.stats().autonomous_completed_batches[model];
            if(!batch.accepted || batch.sequence==seen[model]) continue;
            seen[model]=batch.sequence;
            require(batch.supervised_source>=1 && batch.supervised_source<=2,"Steering coverage must preserve both supervised owners");
            require(batch.steering_bucket<=4,"Unknown steering selection bucket");
            ++counts[model][batch.supervised_source-1][batch.steering_bucket];
            if(batch.steering_bucket) {
                require(batch.steering_labels[batch.steering_bucket-1]>0,"Selected correction must occur in the learning window, not only burn-in");
                require(batch.early_supervised_steps>0,"Large early corrections must retain their real episode-start records");
                early+=batch.early_supervised_steps;
            } else require(batch.label_events>0,"Event half must retain the existing bow transitions");
        }
    }
    for(const auto &model:counts) for(const auto &source:model) {
        for(unsigned bucket=1;bucket<source.size();++bucket)
            require(source[bucket]>=4,"Each class and supervised source must train both signs of yaw and pitch");
        const auto directional=source[1]+source[2]+source[3]+source[4];
        require(std::abs(int(source[0])-int(directional))<=1,"Accepted sampling must reserve half its budget for button events");
    }
    require(early>64,"Steering selections must substantially expose the early correction interval");
    require(capture->archer_cycle && capture->archer_context,"Steering coverage must retain complete bow cycles and recurrent context");
    for(unsigned model=0;model<samples.size();++model)
        require(learner.stats().updates[model]==64,"Validation cap must enforce exactly equal accepted class budgets");
}
void scheduler() {
    nlohmann::json evidence=nlohmann::json::object();
    for(std::uint64_t cursor=0;cursor<100;++cursor) {
        const auto plan=guided_curriculum_plan(cursor,evidence,true);
        require(plan.episode.lesson==TrainingLesson::SkillCombat || cursor%48==1,"Foundations stay active before mastery, with bounded wider probes");
        require((plan.episode.seed&0xc0000000U)==(plan.held_out?0x40000000U:0),"Training and Frozen validation seeds have distinct domains");
        require(guided_curriculum_plan(cursor,evidence,true).episode.seed==plan.episode.seed,"Guided seeds resume deterministically");
    }
    auto plan=guided_curriculum_plan(6,evidence,true);require(plan.held_out,"The first unaided validation follows practice");
    nlohmann::json metrics{{"per_class",{{"test:class",{{"model",0},{"success",true}}}}}};
    auto demonstration=plan;demonstration.episode.phase=TrainingPhase::Demonstration;
    record_guided_curriculum(evidence,demonstration,metrics);require(evidence.empty(),"Teacher success cannot promote difficulty");
    for(unsigned i=0;i<39;++i) record_guided_curriculum(evidence,plan,metrics);
    require(evidence["combat"]["0"]["level"]==0,"Promotion needs forty independent trials");
    record_guided_curriculum(evidence,plan,metrics);
    require(evidence["combat"]["0"]["level"]==1,"Native Frozen success can promote the relevant class");
    require(guided_curriculum_plan(0,{},false).episode.phase==TrainingPhase::Practice,"The matched practice-only baseline has no teacher phase");
}
void teacher_reacquisition() {
    ai::AutonomousObservation observation;
    observation.self[ai::AutoLookRateLimit]=4;
    observation.self[ai::AutoPitch]=1.4f;
    observation.weapon_mask=(1U<<unsigned(ai::Intent::Primary))|(1U<<unsigned(ai::Intent::Release));
    const h3::Space space{128,h3::Geometry::Flat};const AttackDef attack{};
    const auto action=[&] {return autonomous_demonstration(observation,space,space.from_fermi(0,0),attack,AutonomousExercise::Combat);};
    auto result=action();
    require(result.look.imag()<0 && result.look.real()>0,"Lost-target teacher must level pitch and search instead of teaching idle steering");
    require(result.focus_index==ai::autonomous_none && result.weapon==0,"Search must not invent a target or attack");
    auto &row=observation.objects[0];row[ai::AutoPresent]=1;row[ai::AutoRelation]=-1;
    row[ai::AutoRight]=-8;row[ai::AutoForward]=2;row[ai::AutoDistance]=8.25f;row[ai::AutoAge]=.5f;
    observation.typed.objects[0].direction_known=1;
    result=action();
    require(result.look.real()<0 && result.look.imag()<0,"Teacher must turn toward the permitted last-seen bearing");
    require(result.focus_index==ai::autonomous_none && result.weapon==0,"Remembered target must remain ineligible for a live attack");
    row[ai::AutoRight]=8;observation.self[ai::AutoPitch]=-1.4f;
    result=action();require(result.look.real()>0 && result.look.imag()>0,"Recovery must depend on bearing and signed pitch");
    observation.typed.objects[0].direction_known=0;row[ai::AutoRight]=-8;
    result=action();require(result.look.real()>0,"Ambiguous direction must use search rather than invent a cached bearing");
    observation.typed.objects[0].direction_known=1;row[ai::AutoAge]=20;
    result=action();require(result.look.real()>0,"Expired cached contact must not override search");
    require(std::abs(result.look)<=3.4f+1.e-5f,"Teacher search must respect native look-rate bounds");
}
void native_lessons(const std::filesystem::path &root) {
    const auto profiles=ai::load_profiles(root/"assets/core/combat_ai.lua");
    auto compute=std::make_unique<CaptureCompute>();auto *capture=compute.get();
    ai::Learner learner(profiles,{},std::move(compute),{.weights=ai::WeightSet::AutonomousComplex});
    for(const auto lesson:{TrainingLesson::SkillCombat,TrainingLesson::SkillNavigation,TrainingLesson::SkillRiding,TrainingLesson::SkillWater}) {
        for(unsigned level=0;level<=(lesson==TrainingLesson::SkillCombat?4U:2U);++level) {
            TrainingEpisodeSpec spec{lesson,18239+level,0,0,0};spec.phase=TrainingPhase::Demonstration;spec.class_levels.fill(level);
            auto episode=make_training_episode(root/"assets",spec,learner);episode->world().set_fast_forward(true);
            if(lesson==TrainingLesson::SkillCombat && level==0) for(auto handle:episode->world().actors())
                if(const auto *actor=episode->world().inspect(handle);actor && actor->faction==0)
                    require(std::abs(actor->facing_pitch)>=.35 && std::abs(actor->facing_pitch)<=1.05,
                            "Combat demonstration must begin with a real bounded pitch error");
            for(unsigned tick=0;!episode->finished() && tick<1500;++tick) episode->step();
            const auto report=episode->metrics();std::cout<<report.dump()<<std::endl;
            require(report.at("per_class").size()==6,"All six humanoid classes train concurrently");
            for(const auto &[name,result]:report.at("per_class").items()) {
                if(!result.at("success").get<bool>()) std::cerr<<"native teacher failed "<<name<<" "<<report.dump()<<std::endl;
                require(result.at("success").get<bool>(),"The teacher must demonstrate an actual native lesson outcome");
                if(lesson==TrainingLesson::SkillNavigation && level==2)
                    require(result.at("route_failed_ticks").get<unsigned>()>0,"Advanced navigation must exercise a genuine failed route and recovery");
            }
            require(learner.settle(),"Native lesson compute drains at its boundary");learner.end_world();
            spec.seed+=19;
            require(episode->reset(spec),"Compatible lessons reuse immutable terrain/catalog assets");
            require(episode->world().stats().ticks==0,"Reset actors and physical outcomes cannot leak between episodes");
        }
    }
    require(capture->supervised>0,"Demonstrations reach the distinct supervised replay pool");
    TrainingEpisodeSpec frozen{TrainingLesson::SkillCombat,0x4000a83U,0,0,0};frozen.phase=TrainingPhase::Validation;
    const auto labels=learner.stats().demonstration_decisions;const auto digest=learner.digest();
    auto episode=make_training_episode(root/"assets",frozen,learner);episode->world().set_fast_forward(true);
    while(!episode->finished()) episode->step();
    require(learner.stats().demonstration_decisions==labels && learner.digest()==digest,"Frozen validation has no teacher or weight changes");
    require(episode->metrics().at("hits")==0,"A no-action Frozen policy gets no teacher-generated hits");
}
}
int main(int argc,char **argv) {
    try {if(argc!=2) throw std::runtime_error("Pass repository root");scheduler();teacher_reacquisition();native_lessons(argv[1]);retained_native_labels(argv[1]);label_sequence_boundaries(argv[1]);steering_replay_coverage(argv[1],16);steering_replay_coverage(argv[1],3);
        std::cout<<"guided_native_checks="<<checks<<std::endl;return 0;
    } catch(const std::exception &error) {std::cerr<<error.what()<<std::endl;return 1;}
}
