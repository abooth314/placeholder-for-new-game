#pragma once
#include "ai/typed_activation_dataset.hpp"
#include "ai/typed_policy.hpp"
#include "typed_focus_routing.hpp"
#include <nlohmann/json.hpp>
#include <cmath>
#include <string>
#include <vector>

namespace curved::activation_lab {
// Counterfactual dynamics only: no World is created and no command is executed.
// The two branches have identical histories until a legal own-pitch phase step.
template<class Inference>
nlohmann::json pitch_step_response(const combat_ai::activation_dataset::Record &record,
        const combat_ai::TypedGraph &graph,Inference &&inference) {
    namespace ai=combat_ai;
    using Json=nlohmann::json;
    if(record.label.focus>=64||graph.stage_count<1||graph.stage_count>3)
        throw std::invalid_argument("Step probe requires a selected actor and one to three LSTM stages");
    constexpr unsigned history=64,samples=128;
    std::array<ai::AutonomousInput,2> inputs;
    std::array<ai::AutonomousOutput,2> outputs;
    for(auto &input:inputs){input.model=record.role;input.observation=activation_lab_native::focus_canonical_observation(record.observation,record.label.focus);input.observation.self[ai::AutoPitch]=0;}
    const auto signature=[](std::span<const float> values){std::uint64_t hash=14695981039346656037ULL;
        for(auto byte:std::as_bytes(values)){hash^=std::to_integer<unsigned char>(byte);hash*=1099511628211ULL;}return std::to_string(hash);};
    const auto memory_norm=[](const auto &a,const auto &b,unsigned first){double sum=0;
        for(unsigned j=0;j<2*ai::typed_width;++j){const double delta=double(b[first+j])-a[first+j];sum+=delta*delta;}return std::sqrt(sum);};
    Json trace=Json::array();std::array<std::vector<double>,3> hidden,cell;
    for(unsigned step=0;step<samples;++step) {
        if(step==history)inputs[1].observation.self[ai::AutoPitch]=.2f;
        inference(std::span<const ai::AutonomousInput>(inputs),std::span<ai::AutonomousOutput>(outputs));
        for(const auto &out:outputs) {
            if(!out.typed_clocked)throw std::runtime_error("Step probe requires typed recurrent outputs");
            for(float value:out.memory)if(!std::isfinite(value))throw std::runtime_error("Nonfinite step-probe memory");
            for(auto z:out.heads)if(!std::isfinite(z.real())||!std::isfinite(z.imag()))throw std::runtime_error("Nonfinite step-probe head");
            for(float value:out.request_logits)if(!std::isfinite(value))throw std::runtime_error("Nonfinite step-probe request");
            for(float value:out.focus_logits)if(!std::isfinite(value))throw std::runtime_error("Nonfinite step-probe focus");
            for(float value:out.goal_logits)if(!std::isfinite(value))throw std::runtime_error("Nonfinite step-probe goal");
            for(float value:out.clock_periods)if(!std::isfinite(value))throw std::runtime_error("Nonfinite step-probe clock");
            for(float value:out.clock_openness)if(!std::isfinite(value))throw std::runtime_error("Nonfinite step-probe clock");
        }
        if(step<history&&activation_lab_native::output_signature(outputs[0])!=activation_lab_native::output_signature(outputs[1]))
            throw std::runtime_error("Paired step-probe histories differ before the intervention");
        Json stages=Json::array();
        for(unsigned stage=0;stage<graph.stage_count;++stage) {
            const unsigned h=2*stage*ai::typed_width,c=2*(ai::typed_state_cells+stage*ai::typed_width);
            const double dh=memory_norm(outputs[0].memory,outputs[1].memory,h),dc=memory_norm(outputs[0].memory,outputs[1].memory,c);
            if(step>=history){hidden[stage].push_back(dh);cell[stage].push_back(dc);}
            stages.push_back({{"stage",stage},{"hidden_delta_norm",dh},{"cell_delta_norm",dc},
                {"baseline_hidden_signature",signature(std::span(outputs[0].memory).subspan(h,2*ai::typed_width))},
                {"stepped_hidden_signature",signature(std::span(outputs[1].memory).subspan(h,2*ai::typed_width))},
                {"baseline_cell_signature",signature(std::span(outputs[0].memory).subspan(c,2*ai::typed_width))},
                {"stepped_cell_signature",signature(std::span(outputs[1].memory).subspan(c,2*ai::typed_width))}});
        }
        const float rate=inputs[0].observation.self[ai::AutoLookRateLimit];
        trace.push_back({{"decision",step},{"stepped",step>=history},{"stages",std::move(stages)},
            {"baseline_look_rate",{rate*std::tanh(outputs[0].heads[0].real()),rate*std::tanh(outputs[0].heads[0].imag())}},
            {"stepped_look_rate",{rate*std::tanh(outputs[1].heads[0].real()),rate*std::tanh(outputs[1].heads[0].imag())}}});
        for(unsigned branch=0;branch<2;++branch)inputs[branch].memory=outputs[branch].memory;
    }
    const auto summarize=[](const std::vector<double> &values){
        const double final=values.back();double peak=0;Json half=nullptr;
        for(unsigned at=0;at<values.size();++at){peak=std::max(peak,values[at]);if(final>1e-8&&half.is_null()&&values[at]>=.5*final)half=at;}
        return Json{{"last_sample_delta_norm",final},{"peak_delta_norm",peak},{"first_offset_at_half_last_sample_norm",half}};
    };
    Json summary=Json::array();for(unsigned stage=0;stage<graph.stage_count;++stage)
        summary.push_back({{"stage",stage},{"hidden",summarize(hidden[stage])},{"cell",summarize(cell[stage])}});
    return {{"protocol","paired-own-pitch-step-v1"},{"history_decisions",history},{"total_decisions_per_branch",samples},
        {"pitch_before",0},{"pitch_after",.2},{"nominal_decision_seconds",.1},{"initial_memory","zero; every returned component then carried independently"},
        {"context","teacher-selected source actor projected to slot0 for this counterfactual probe only"},{"source_episode",record.episode},{"source_seed",record.seed},
        {"identical_before_step",true},{"native_outcome_measured",false},{"summary",std::move(summary)},{"trace",std::move(trace)},
        {"limits",{"One native nuisance background, not independent combat trials or an activation ranking.",
            "Last sample is a finite horizon, not an asserted steady state. Half-last-sample crossings need not describe monotone responses.",
            "State signatures allow retained-stage comparison across graphs; actual head rates may use different readout mappings."}}};
}
}
