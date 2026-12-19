#pragma once
#include "ai/combat_learner.hpp"
#include "ai/typed_policy.hpp"
#include "sim/autonomous_demonstration.hpp"
#include "sim/world.hpp"
#include <nlohmann/json.hpp>
#include <functional>

// Observer-only native evaluation. Teacher commands and perturbed observations
// are measured here and are never submitted to the running world or learner.
namespace curved::steering_probe {
namespace ai=combat_ai;
using Json=nlohmann::json;
struct Trial {
    unsigned observations=0,visible=0,aligned=0;
    Json first_command=Json::array(),responses=Json::array();
    double maximum_reference_error=0;
    template<class Teacher> void observe(const ai::AutonomousInput &input,const ai::AutonomousOutput &output,
                 Teacher teacher,ai::Compute &compute,std::vector<float> &weights,bool response,
                 ai::TypedClockMode clock_mode=ai::TypedClockMode::Learned) {
        const struct {
            const ai::AutonomousObservation &observation;
            const ai::AutonomousMemory &initial_memory;
            const ai::AutonomousOutput &output;
        } snapshot{input.observation,input.memory,output};
        const auto taught=teacher(snapshot.observation);
        ++observations;
        const bool seen=taught.focus_index<ai::autonomous_actor_rows;
        visible+=seen;
        // Native teacher uses gain3 on each signed look error. The stationary
        // ranged task admits a shot inside0.035rad on both axes.
        aligned+=seen && std::abs(taught.look.real())<=.105f && std::abs(taught.look.imag())<=.105f;
        const float rate=snapshot.observation.self[ai::AutoLookRateLimit];
        const auto command=[&](const auto &out) {
            return std::array{rate*std::tanh(out.heads[0].real()),rate*std::tanh(out.heads[0].imag())};
        };
        if(observations==1) first_command=command(snapshot.output);
        if(!response || observations!=1 || !seen) return;
        if(weights.empty()) {
            weights.resize(ai::TypedLayout::real_parameters);
            if(!compute.read_autonomous_weights(input.model,weights)) throw std::runtime_error("Steering evaluation needs its exact resident bank");
        }
        ai::AutonomousInput original=input;
        const auto reference=ai::typed_reference(weights,original,{},clock_mode);
        for(unsigned i=0;i<ai::typed_state_floats;++i) {
            if(!std::isfinite(reference.memory[i]) || !std::isfinite(snapshot.output.memory[i]))
                throw std::runtime_error("Nonfinite steering reference state");
            maximum_reference_error=std::max(maximum_reference_error,double(std::abs(reference.memory[i]-snapshot.output.memory[i])));
        }
        if(maximum_reference_error>.01) throw std::runtime_error("Steering CPU/native incoming-state parity failed");
        for(const auto feature:{"bearing","pitch"}) {
            auto low=original,high=original;
            for(auto *input:{&low,&high}) {
                const float shift=input==&low?-.12f:.12f;
                if(std::string_view(feature)=="pitch") input->observation.self[ai::AutoPitch]+=shift;
                else {
                    auto &object=input->observation.objects[taught.focus_index];
                    const auto rotated=std::complex<float>{object[ai::AutoForward],object[ai::AutoRight]}*std::polar(1.f,shift);
                    object[ai::AutoForward]=rotated.real();object[ai::AutoRight]=rotated.imag();
                }
            }
            const auto teacher_low=teacher(low.observation).look,teacher_high=teacher(high.observation).look;
            for(unsigned step=1;step<=8;++step) {
                const auto l=ai::typed_reference(weights,low,{},clock_mode),h=ai::typed_reference(weights,high,{},clock_mode);
                low.memory=l.memory;high.memory=h.memory;
                if(step!=1 && step!=8) continue;
                const auto lc=command(l),hc=command(h);
                responses.push_back({{"feature",feature},{"step",step},{"low",lc},{"high",hc},
                    {"model_delta",{hc[0]-lc[0],hc[1]-lc[1]}},
                    {"teacher_delta",{teacher_high.real()-teacher_low.real(),teacher_high.imag()-teacher_low.imag()}}});
            }
        }
    }
    Json metrics(unsigned model) const {
        return {{"model",model},{"observed_decisions",observations},{"visible_decisions",visible},
            {"aligned_decisions",aligned},{"decision_time_inside_tolerance",.1*aligned},
            {"aligned_fraction",observations?double(aligned)/observations:0},
            {"first_look_command",first_command},{"responses",responses},
            {"maximum_cpu_native_memory_error",maximum_reference_error}};
    }
};
class ObserverCompute final:public ai::Compute {
  public:
    explicit ObserverCompute(std::unique_ptr<ai::Compute> inner):inner_(std::move(inner)) {}
    World *world=nullptr;ai::Learner *learner=nullptr;Trial *trial=nullptr;
    std::vector<float> *weights=nullptr;unsigned model=1;bool responses=false;
    ai::TypedClockMode clock_mode=ai::TypedClockMode::Learned;
    bool submit_inference(std::span<const ai::ModelBank>,std::span<const ai::NetworkInput>) override {return false;}
    ai::Poll read_inference(std::span<ai::NetworkOutput>) override {return ai::Poll::Failed;}
    bool submit_training(const ai::Weights &,const ai::Weights &,std::span<const ai::Sequence>) override {return false;}
    ai::Poll read_training(ai::Weights &) override {return ai::Poll::Failed;}
    void prepare_training() override {inner_->prepare_training();}
    void configure_autonomous_training(bool shared,bool filtered) override {inner_->configure_autonomous_training(shared,filtered);}
    std::string_view device() const override {return inner_->device();}
    bool submit_autonomous_inference(std::span<const ai::ModelBank> banks,std::span<const ai::AutonomousInput> batch) override {
        if(!inner_->submit_autonomous_inference(banks,batch)) return false;
        pending_.reset();
        if(!world || !learner || !trial) return true;
        for(unsigned i=0;i<batch.size();++i) if(batch[i].model%ai::classes==model) {
            for(auto actor:world->actors()) if(const auto *body=world->inspect(actor);body && body->faction==0) {
                unsigned role=ai::classes;
                if(!learner->profile(body->base,role) || role!=model) continue;
                const auto *attack=&world->catalog().attacks.at(world->catalog().units.at(body->base).attack);
                // Preserve the authoritative pose at observation submission,
                // before asynchronous inference or the next physics step.
                const auto teacher=[space=&world->terrain().space(),feet=body->position,attack](const ai::AutonomousObservation &o) {
                    return autonomous_demonstration(o,*space,feet,*attack,AutonomousExercise::Combat);
                };
                pending_=std::make_unique<Captured>();pending_->input=batch[i];pending_->index=i;pending_->teacher=teacher;
                return true;
            }
            throw std::runtime_error("Steering observation has no matching native actor");
        }
        return true;
    }
    ai::Poll read_autonomous_inference(std::span<ai::AutonomousOutput> out) override {
        const auto result=inner_->read_autonomous_inference(out);
        if(result==ai::Poll::Ready && pending_) {
            if(!trial || !weights || pending_->index>=out.size()) throw std::runtime_error("Lost steering observation owner");
            trial->observe(pending_->input,out[pending_->index],pending_->teacher,*inner_,*weights,responses,clock_mode);
            pending_.reset();
        }
        return result;
    }
    bool submit_autonomous_training(std::span<const float> weights,const ai::AutonomousSequence &sequence,unsigned role,std::uint64_t revision) override {
        return inner_->submit_autonomous_training(weights,sequence,role,revision);
    }
    bool submit_autonomous_training_batch(std::span<const float> weights,std::span<const ai::AutonomousSequence> sequences,unsigned role,std::uint64_t revision) override {
        return inner_->submit_autonomous_training_batch(weights,sequences,role,revision);
    }
    ai::Poll read_autonomous_training(std::span<float> out) override {return inner_->read_autonomous_training(out);}
    void commit_autonomous_update(std::uint64_t revision) override {inner_->commit_autonomous_update(revision);}
    ai::AutonomousTrainingDiagnostics autonomous_training_diagnostics() const override {return inner_->autonomous_training_diagnostics();}
    bool read_autonomous_average(unsigned role,std::span<float> out) override {return inner_->read_autonomous_average(role,out);}
    bool read_autonomous_weights(unsigned role,std::span<float> out) override {return inner_->read_autonomous_weights(role,out);}
    unsigned autonomous_inference_capacity() const override {return inner_->autonomous_inference_capacity();}
    unsigned autonomous_resident_banks() const override {return inner_->autonomous_resident_banks();}
    std::uint64_t autonomous_allocated_bytes() const override {return inner_->autonomous_allocated_bytes();}
  private:
    struct Captured {
        ai::AutonomousInput input;unsigned index=0;
        std::function<ai::AutonomousAction(const ai::AutonomousObservation &)> teacher;
    };
    std::unique_ptr<ai::Compute> inner_;std::unique_ptr<Captured> pending_;
};
}
