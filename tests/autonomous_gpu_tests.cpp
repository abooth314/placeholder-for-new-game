#include "ai/autonomous_policy.hpp"
#include "app/combat_gpu.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

namespace {
using namespace curved::combat_ai;
using Clock = std::chrono::steady_clock;
void require(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
template<class Read> double finish(Read read, std::chrono::seconds timeout, bool measure_latency = false) {
    const auto start = Clock::now();
    for (;;) {
        const auto result = read();
        if (result == Poll::Ready)
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        require(result != Poll::Failed, "GPU readback failed");
        require(Clock::now() - start < timeout, "GPU readback timed out");
        if (measure_latency) std::this_thread::yield();
        else std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}
AutonomousInput sample(unsigned variant) {
    AutonomousInput input;
    auto &observation = input.observation;
    observation.self[AutoBaseWalkSpeed] = .66f;
    observation.self[AutoEffectiveForwardSpeed] = -.15f + .2f * variant;
    observation.self[AutoLookRateLimit] = 4.f;
    observation.weapon_mask = 7;
    observation.trigger_mask = (1U << AutoUse) | (1U << AutoPrimary);
    for (unsigned i : {1U, 19U, 36U}) {
        auto &row = observation.objects[i];
        row[AutoPresent] = row[AutoFocusEligible] = row[AutoGoalEligible] = 1;
        row[AutoKind] = i == 36 ? 2.f : 1.f;
        row[AutoForward] = static_cast<float>(i) - 3.f;
        row[AutoRight] = variant ? 2.f : -2.f;
        row[AutoObjectVelocityRight] = i == 19 ? 3.f : .02f;
    }
    for (unsigned i = 0; i < input.memory.size(); ++i)
        input.memory[i] = .03f * std::sin(static_cast<float>((i + variant) % 257));
    return input;
}
float deviation(const AutonomousOutput &actual, const AutonomousOutput &expected) {
    float maximum = 0;
    const auto check = [&](float error) {
        require(std::isfinite(error), "Nonfinite GPU inference output");
        maximum = std::max(maximum, error);
    };
    for (unsigned n = 0; n < actual.heads.size(); ++n) check(std::abs(actual.heads[n] - expected.heads[n]));
    for (unsigned n = 0; n < actual.memory.size(); ++n) check(std::abs(actual.memory[n] - expected.memory[n]));
    for (unsigned n : {1U, 19U, 36U, autonomous_none}) {
        check(std::abs(actual.focus_logits[n] - expected.focus_logits[n]));
        check(std::abs(actual.goal_logits[n] - expected.goal_logits[n]));
    }
    return maximum;
}
void selection_test() {
    auto input = sample(0);
    AutonomousOutput output;
    output.heads[2 + autonomous_weapons + AutoUse] = {0, -2.2f};
    output.heads[2 + autonomous_weapons + AutoPrimary] = {1, 1};
    output.heads[2 + autonomous_weapons + AutoJump] = {8, 8};
    output.focus_logits[17] = 100;
    output.focus_logits[19] = 4;
    output.goal_logits[36] = 3;
    std::mt19937 random(81);
    AutonomousBehavior receipt;
    const auto decision = sample_autonomous_action(input.observation, output, false, true, autonomous_none, random, receipt);
    require(decision.pressed(AutoUse) && !decision.pressed(AutoPrimary) && !decision.pressed(AutoJump),
            "Magnitude or availability of a binary control was lost");
    require(decision.focus_index == 19 && decision.goal_index == 36, "Pointer masks or independent choices were lost");
}
void squared_button_gradient(Compute &device, std::span<const float> original) {
    std::vector<float> weights(original.begin(),original.end()), candidate(weights.size());
    const auto zero_head=[&](unsigned row) {
        const auto first=2*(AutonomousLayout::head_offset+row*(AutonomousLayout::fast+1));
        std::fill_n(weights.begin()+first,2*(AutonomousLayout::fast+1),0.f);
        return first+2*AutonomousLayout::fast;
    };
    zero_head(0); zero_head(1); zero_head(autonomous_head_rows-1);
    const auto bias=zero_head(2+autonomous_weapons+AutoUse);
    weights[bias]=weights[bias+1]=1.f;
    AutonomousInput input;input.observation.trigger_mask=1U<<AutoUse;
    const auto output=autonomous_reference(weights,input);
    const float p=autonomous_trigger_probability({1,1});
    auto replay=std::make_unique<AutonomousSequence>();std::mt19937 random(814);
    for(auto &step:replay->steps) {
        step.observation=input.observation;
        sample_autonomous_action(step.observation,output,true,false,autonomous_none,random,step.behavior);
        const bool selected=(step.behavior.triggers&(1U<<AutoUse))!=0;
        step.behavior.log_probability+=std::log(p)-std::log(selected?p:1-p);
        step.behavior.triggers=1U<<AutoUse;step.reward=.01f;step.active=1;
    }
    require(device.submit_autonomous_training(weights,*replay,0,~0ULL),"Squared-button derivative probe was rejected");
    finish([&]{return device.read_autonomous_training(candidate);},std::chrono::seconds(240));
    const float scalar=autonomous_trigger_slope*(-.01f*(1-p)+.002f*p*(1-p)*std::log(p/(1-p)));
    const float expected=1.f-.0005f*2*scalar;
    require(std::abs(candidate[bias]-expected)<3e-7f && std::abs(candidate[bias+1]-expected)<3e-7f,
            "GPU replay did not differentiate the sampled magnitude-squared button score on both axes");
    const auto observed=device.autonomous_training_diagnostics();
    require(observed.valid && observed.values[AutoTrainSteps]==32 && observed.values[AutoTrainPositive]==32 &&
        observed.values[AutoTrainNegative]==0 && std::abs(observed.values[AutoTrainMeanRho]-1)<2e-5f &&
        std::abs(observed.values[AutoTrainReward]-.01f)<1e-6f && std::abs(observed.values[AutoTrainValue])<1e-6f &&
        std::abs(observed.values[AutoTrainTarget]-.01f)<1e-6f && std::abs(observed.values[AutoTrainValueLoss]-.000025f)<1e-7f,
        "Observer GPU diagnostics disagree with the known zero-discount reward/value fixture");
    std::cout<<"squared_button_bias_expected="<<expected<<" actual="<<candidate[bias]<<','<<candidate[bias+1]<<std::endl;
    std::cout<<"gpu_diagnostics_steps="<<observed.values[AutoTrainSteps]<<" mean_reward="<<observed.values[AutoTrainReward]
        <<" value_loss="<<observed.values[AutoTrainValueLoss]<<std::endl;
}
void supervised_gradient(Compute &device,std::span<const float> original) {
    std::vector<float> weights(original.begin(),original.end()),candidate(weights.size());
    const auto first=2*AutonomousLayout::head_offset;
    std::fill_n(weights.begin()+first,2*(AutonomousLayout::fast+1),0.f);
    auto replay=std::make_unique<AutonomousSequence>();
    for(auto &row:replay->steps) {
        row.active=row.supervised=1;row.behavior.controls[0]=.4f;
        // Poisoned RL-only fields prove that this objective never consumes them.
        row.reward=row.behavior.log_probability=std::numeric_limits<float>::quiet_NaN();
    }
    require(device.submit_autonomous_training(weights,*replay,0,~0ULL),"Supervised sequence was rejected");
    finish([&]{return device.read_autonomous_training(candidate);},std::chrono::seconds(240));
    const auto bias=first+2*AutonomousLayout::fast;
    require(std::abs(candidate[bias]-.0002f)<2e-7f,"Supervised Huber control gradient disagrees with its analytical value");
    const auto value=2*(AutonomousLayout::head_offset+(autonomous_head_rows-1)*(AutonomousLayout::fast+1));
    for(unsigned i=0;i<2*(AutonomousLayout::fast+1);++i)
        require(candidate[value+i]==weights[value+i],"Demonstration fabricated a value gradient");
    const auto metrics=device.autonomous_training_diagnostics();
    require(metrics.valid && metrics.values[AutoTrainSteps]==0 && metrics.values[AutoTrainDemonstrationSteps]==32 &&
        metrics.values[AutoTrainValueLoss]==0 && std::isfinite(metrics.values[AutoTrainDemonstrationLoss]),
        "Demonstration and reinforcement-learning diagnostics were mixed");
    for(float value:candidate) require(std::isfinite(value),"RL-only poison reached supervised gradients");
    std::cout<<"supervised_control_bias="<<candidate[bias]<<" expected=0.0002 demo_loss="
        <<metrics.values[AutoTrainDemonstrationLoss]<<std::endl;
}
void grokfast_gradients(Compute &device,std::span<const float> original) {
    std::vector<float> weights(original.begin(),original.end()),candidate(weights.size()),average(weights.size());
    const auto first=2*AutonomousLayout::head_offset,bias=first+2*AutonomousLayout::fast;
    std::fill_n(weights.begin()+first,2*(AutonomousLayout::fast+1),0.f);
    auto replay=std::make_unique<AutonomousSequence>();
    const auto train=[&](unsigned role,float label) {
        for(auto &row:replay->steps) {row.active=row.supervised=1;row.behavior.controls[0]=label;}
        require(device.submit_autonomous_training(weights,*replay,role,~0ULL),"Grokfast probe rejected");
        finish([&]{return device.read_autonomous_training(candidate);},std::chrono::seconds(240));
    };
    train(0,.4f);
    require(std::abs(candidate[bias]-.0006f)<3e-7f,"First Grokfast gradient must seed EMA and apply gain 2");
    device.commit_autonomous_update(10);
    require(device.read_autonomous_average(0,average) && std::abs(average[bias]+.4f)<2e-6f,"First committed EMA differs");
    const auto before=hash_bytes(std::as_bytes(std::span(average)));
    train(1,-.2f); // Intentionally reject this candidate: no commit.
    require(device.read_autonomous_average(1,average) && std::ranges::all_of(average,[](float x){return x==0;}),
            "Rejected candidate changed persistent class EMA");
    train(1,-.2f);
    require(std::abs(candidate[bias]+.0003f)<3e-7f,"Another class inherited the first class's EMA");
    device.commit_autonomous_update(11);
    require(device.read_autonomous_average(1,average),"Second class EMA unavailable");
    const auto class_one_average=hash_bytes(std::as_bytes(std::span(average)));
    require(device.read_autonomous_average(0,average) && hash_bytes(std::as_bytes(std::span(average)))==before,
            "Training class one changed class zero's persistent optimizer state");
    train(0,-.2f);
    // g=+0.2; EMA=0.98*(-0.4)+0.02*(0.2)=-0.388; g+2*EMA=-0.576.
    require(std::abs(candidate[bias]-.000288f)<3e-7f,"Second Grokfast update did not use decay 0.98 and gain 2");
    device.commit_autonomous_update(12);
    require(device.read_autonomous_average(0,average) && std::abs(average[bias]+.388f)<2e-6f,
            "Second committed EMA differs from analytical recurrence");
    require(device.read_autonomous_average(1,average) && hash_bytes(std::as_bytes(std::span(average)))==class_one_average &&
            std::abs(average[bias]-.2f)<2e-6f,
            "Training class zero changed class one's persistent optimizer state");
    std::cout<<"PASS GPU Grokfast analytical first/second updates, rejection rollback and bidirectional class EMA isolation"<<std::endl;
}
}
int main(int argc, char **argv) {
    try {
        selection_test();
        std::string error;
        const bool benchmark = argc == 2 && std::string_view(argv[1]) == "--benchmark";
        auto device = curved::make_combat_gpu(error, false, NetworkSize::AutonomousComplex, !benchmark);
        if (!device) throw std::runtime_error(error);
        auto family=WeightSet::AutonomousComplex;
        if(argc==2 && !benchmark) {
            const auto selected=weight_set_from_name(argv[1]);
            require(selected && autonomous_family(*selected),"Expected an autonomous family ID");family=*selected;
        }
        const auto &spec = combat_model(family);
        device->configure_autonomous_training(spec.shared,spec.grokfast);
        std::cout << "device=" << device->device() << " coefficients_per_decision=" << AutonomousLayout::parameters
                  << " class_private=" << AutonomousLayout::private_coefficients
                  << " total_unique=" << spec.total_parameters() / 2 << std::endl;
        auto weights = std::make_unique<ModelWeights>(spec);
        auto original = (*weights)[0];
        initialize_autonomous_weights(original, 631);
        std::array<ModelBank, 1> banks{{{nullptr, 1, weights.get()}}};
        if (benchmark) {
            for (unsigned role = 1; role < classes; ++role)
                std::ranges::copy(original, (*weights)[role].begin());
            for (unsigned size : {1U, 8U, 32U, 64U}) {
                std::vector<AutonomousInput> actors(size);
                std::vector<AutonomousOutput> decisions(size);
                for (unsigned i = 0; i < size; ++i) {
                    actors[i] = sample(i);
                    actors[i].model = i % classes;
                }
                std::vector<double> timings;
                for (unsigned run = 0; run <= 12; ++run) {
                    const auto start = Clock::now();
                    require(device->submit_autonomous_inference(banks, actors), "GPU rejected benchmark batch");
                    finish([&] { return device->read_autonomous_inference(decisions); }, std::chrono::seconds(30), true);
                    if (run) timings.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
                }
                std::ranges::sort(timings);
                std::cout << "mixed_class_actors=" << size << " median_ms=" << (timings[5]+timings[6])/2
                          << " p95_ms=" << timings.back() << std::endl;
            }
            return 0;
        }
        std::array inputs{sample(0), sample(1)};
        std::array<AutonomousOutput, 2> outputs;
        const auto forward = [&]() {
            require(device->submit_autonomous_inference(banks, inputs), "GPU rejected inference");
            return finish([&] { return device->read_autonomous_inference(outputs); }, std::chrono::seconds(20));
        };
        forward();
        const auto start = Clock::now();
        forward();
        const auto batch_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        float maximum = 0;
        for (unsigned i = 0; i < inputs.size(); ++i)
            maximum = std::max(maximum, deviation(outputs[i], autonomous_reference(original, inputs[i])));
        std::cout << "forward_max_abs=" << maximum << " warm_batch_2_ms=" << batch_ms << std::endl;
        require(maximum < 2.e-4f, "CPU/GPU recurrent forward disagree");
        require(device->autonomous_inference_capacity()==8 && device->autonomous_resident_banks()==1 &&
            device->autonomous_allocated_bytes()>0,"Small lessons must allocate bounded active inference resources");
        std::cout<<"inference_capacity="<<device->autonomous_inference_capacity()<<" resident_banks="
            <<device->autonomous_resident_banks()<<" allocated_d3d_buffer_bytes="<<device->autonomous_allocated_bytes()<<std::endl;
        // A second resident class has a different private bias but shares the trunk.
        auto neighbor = (*weights)[1];
        std::ranges::copy(original, neighbor.begin());
        neighbor[2 * (AutonomousLayout::head_offset + AutonomousLayout::fast)] += .25f;
        for(unsigned role=2;role<classes;++role) std::ranges::copy(original,(*weights)[role].begin());
        // Production schedules different class subsets on different ticks.
        // All six must remain resident across those staggered decisions.
        for(unsigned round=0;round<3;++round) for(unsigned role:{0U,1U,2U,3U,4U,5U,6U}) {
            auto staggered=inputs[0];staggered.model=role;AutonomousOutput result;
            require(device->submit_autonomous_inference(banks,std::span(&staggered,1)),"Staggered class inference failed");
            finish([&]{return device->read_autonomous_inference(std::span(&result,1));},std::chrono::seconds(20));
        }
        require(device->autonomous_resident_banks()==7,"Staggered active classes thrashed GPU residency");
        std::cout<<"staggered_active_resident_banks="<<device->autonomous_resident_banks()<<std::endl;
        auto other = inputs[0];
        other.model = 1;
        AutonomousOutput other_output;
        const auto run_other = [&] {
            require(device->submit_autonomous_inference(banks, std::span(&other, 1)), "Second class upload failed");
            finish([&] { return device->read_autonomous_inference(std::span(&other_output, 1)); }, std::chrono::seconds(20));
        };
        run_other();
        require(deviation(other_output, autonomous_reference(neighbor, other)) < 2.e-4f, "Second class baseline differs");
        auto replay = std::make_unique<AutonomousSequence>();
        replay->initial_memory = inputs[0].memory;
        std::mt19937 random(712);
        for (unsigned t = 0; t < replay->steps.size(); ++t) {
            auto &step = replay->steps[t];
            step.observation = inputs[t % 2].observation;
            sample_autonomous_action(step.observation, outputs[t % 2], true, t % autonomous_goal_period == 0,
                                     36, random, step.behavior);
            step.reward = t == autonomous_sequence_steps - 2 ? 1.f : .02f;
            step.discount = t + 2 >= autonomous_sequence_steps ? 0.f : .99f;
            step.active = 1;
        }
        std::vector<float> candidate(original.size());
        std::array<std::uint64_t,classes> resident_before{};
        if(!spec.shared) for(unsigned role=0;role<classes;++role) {
            require(device->read_autonomous_weights(role,candidate),"Resident weight diagnostic unavailable");
            resident_before[role]=hash_bytes(std::as_bytes(std::span(candidate)));
        }
        const float initial_value = outputs[0].heads.back().real();
        require(device->submit_autonomous_training(original, *replay, 0, 1), "GPU rejected sequence");
        const auto train_ms = finish([&] { return device->read_autonomous_training(candidate); }, std::chrono::seconds(240));
        std::size_t shared = 0, private_count = 0;
        for (unsigned i = 0; i < AutonomousLayout::parameters; ++i) {
            require(std::isfinite(candidate[2*i]) && std::isfinite(candidate[2*i + 1]), "Update produced invalid weights");
            if (candidate[2*i] != original[2*i] || candidate[2*i + 1] != original[2*i + 1])
                ++(AutonomousLayout::private_parameter(i) ? private_count : shared);
        }
        std::cout << "training_ms=" << train_ms << " shared_changed=" << shared
                  << " class_private_changed=" << private_count << std::endl;
        require(shared && private_count, "Both class and shared layers must learn");
        device->commit_autonomous_update(++banks[0].revision);
        if(!spec.shared) {
            std::vector<float> resident(candidate.size());
            for(unsigned role=0;role<classes;++role) {
                require(device->read_autonomous_weights(role,resident),"Committed resident weight diagnostic unavailable");
                require(role==0?resident==candidate:hash_bytes(std::as_bytes(std::span(resident)))==resident_before[role],
                    "GPU commit changed an untouched complete class bank or lost the selected candidate");
            }
            std::cout<<"PASS exact GPU resident-bank isolation across all seven classes"<<std::endl;
        }
        forward();
        require(deviation(outputs[0], autonomous_reference(candidate, inputs[0])) < 2.e-4f,
                "Accepted weights were not applied to live inference");
        const auto updated_value = outputs[0].heads.back().real();
        std::cout << "probe_value_before=" << initial_value << " probe_value_after=" << updated_value << std::endl;
        require(updated_value > initial_value, "Critic failed to move toward the positive return");
        if(spec.shared) copy_shared_parameters(candidate, neighbor, NetworkSize::AutonomousComplex);
        run_other();
        require(deviation(other_output, autonomous_reference(neighbor, other)) < 2.e-4f,
                "Class update changed another class's independent policy or lost baseline sharing");
        // Force all other banks to stay resident across commit; verify every
        // untouched class against its original complete CPU bank.
        if(!spec.shared) for(unsigned role=1;role<classes;++role) {
            auto probe=inputs[0];probe.model=role;AutonomousOutput result;
            require(device->submit_autonomous_inference(banks,std::span(&probe,1)),"Independent class inference failed");
            finish([&]{return device->read_autonomous_inference(std::span(&result,1));},std::chrono::seconds(20));
            require(deviation(result,autonomous_reference((*weights)[role],probe))<2.e-4f,"Independent GPU publication changed another class");
        }
        if(spec.grokfast) {
            device.reset();
            device=curved::make_combat_gpu(error,false,NetworkSize::AutonomousComplex,true);
            require(bool(device),"Analytical Grokfast device unavailable");
            device->configure_autonomous_training(false,true);
            grokfast_gradients(*device,original);
        }
        else { squared_button_gradient(*device,original);supervised_gradient(*device,original); }
        return 0;
    } catch (const std::exception &failure) {
        std::cerr << failure.what() << std::endl;
        return 1;
    }
}
