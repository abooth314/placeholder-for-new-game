#pragma once
#include "ai/typed_policy.hpp"
#include "ai/typed_io.hpp"
#include "ai/combat_network.hpp"
#include "app/policy_loss_shaders.hpp"
#include "app/typed_gpu_shaders.hpp"
#include "app/typed_gpu_training_shaders.hpp"
#include <bit>
#include <string>

namespace curved::typed_gpu_detail {
using namespace combat_ai;
inline constexpr unsigned memory_offset=2*typed_input_columns;
inline constexpr unsigned mask_offset=memory_offset+typed_state_floats;
inline constexpr unsigned flags_offset=mask_offset+1;
inline constexpr unsigned input_floats=flags_offset+autonomous_objects;
inline constexpr unsigned behavior_offset=input_floats;
inline constexpr unsigned reward_offset=behavior_offset+10,discount_offset=reward_offset+1;
inline constexpr unsigned active_offset=discount_offset+1,supervised_offset=active_offset+1,replay_floats=supervised_offset+1;
inline constexpr unsigned pointer_columns=autonomous_objects+1;
inline constexpr unsigned output_memory_offset=typed_head_rows+2*pointer_columns;
inline constexpr unsigned output_floats=output_memory_offset+typed_state_floats+4;
// HLSL and v1 replay use these literal strides. Require a coordinated
// change to the shader, CPU packing and fixtures for a new output layout.
static_assert(typed_head_rows==26 && pointer_columns==65 && output_memory_offset==156);
static_assert(AutonomousMemory{}.size()==typed_state_floats);
struct Constants {
    unsigned begin=0,count=1,training=0,operation=0;
    unsigned weights=0,input=0,output=0,columns=0;
    unsigned rows=0,kind=0,first_weight=0,weight_count=0;
    unsigned stage=0,pre=0,grokfast_mode=0,value_step=0;
    float rate=.0005f,ema_decay=grokfast_decay,ema_gain=grokfast_gain,epsilon=1.e-8f;
    float beta1=.9f,beta2=.999f,inverse_bias1=1,inverse_bias2=1;
    // For critic/mean/update: count is independent sequences; learning_rows is
    // learning decisions per sequence (32 singleton, 16 paired).
    unsigned feature_mean_offset=0,learning_rows=autonomous_learn_steps;
    float prior_fraction=0,new_inverse=1;
};
static_assert(sizeof(Constants)==112);
inline void pack_input(const AutonomousObservation &observation,const AutonomousMemory *memory,std::span<float> out,TypedPacket &packet,TypedInputView input_view=TypedInputView::Full) {
    if(out.size()<input_floats)throw std::invalid_argument("Short Typed GPU input");
    encode_typed_observation(observation,packet);
    apply_typed_input_view(packet,input_view);
    for(unsigned i=0;i<typed_input_columns;++i) { out[2*i]=packet[i].real();out[2*i+1]=packet[i].imag(); }
    if(memory) std::copy(memory->begin(),memory->end(),out.begin()+memory_offset);
    out[mask_offset]=std::bit_cast<float>(typed_request_mask(observation));
    for(unsigned row=0;row<autonomous_objects;++row) {
        const unsigned flags=(typed_pointer_eligible(observation,row,false)?1U:0U)|
            (typed_pointer_eligible(observation,row,true)?2U:0U);
        out[flags_offset+row]=std::bit_cast<float>(flags);
    }
}
inline void pack_step(const AutonomousReplayStep &step,std::span<float> out,TypedPacket &packet,TypedInputView input_view=TypedInputView::Full) {
    if(out.size()<replay_floats)throw std::invalid_argument("Short Typed GPU replay step");
    pack_input(step.observation,nullptr,out,packet,input_view);const auto &b=step.behavior;
    std::copy(b.controls.begin(),b.controls.end(),out.begin()+behavior_offset);
    out[behavior_offset+4]=b.log_probability;out[behavior_offset+5]=b.value;
    out[behavior_offset+6]=std::bit_cast<float>(b.semantic_requests);
    out[behavior_offset+7]=std::bit_cast<float>(b.focus);out[behavior_offset+8]=std::bit_cast<float>(b.goal);
    out[behavior_offset+9]=std::bit_cast<float>(b.goal_active);
    out[reward_offset]=step.reward;out[discount_offset]=step.discount;
    out[active_offset]=std::bit_cast<float>(step.active);out[supervised_offset]=std::bit_cast<float>(step.supervised);
}
inline AutonomousOutput unpack_output(std::span<const float> values) {
    if(values.size()!=output_floats)throw std::invalid_argument("Wrong Typed GPU output size");
    AutonomousOutput out;out.typed_clocked=true;
    out.heads[0]={values[0],values[1]};out.heads[1]={values[2],values[3]};
    for(unsigned i=0;i<typed_requests;++i) {
        out.request_logits[i]=values[4+i];
        if(i<autonomous_triggers) out.heads[2+autonomous_weapons+i]={out.request_logits[i],0};
    }
    out.heads.back()={values[typed_head_rows-1],0};
    std::copy_n(values.begin()+typed_head_rows,pointer_columns,out.focus_logits.begin());
    std::copy_n(values.begin()+typed_head_rows+pointer_columns,pointer_columns,out.goal_logits.begin());
    std::copy_n(values.begin()+output_memory_offset,typed_state_floats,out.memory.begin());
    std::copy_n(values.begin()+output_memory_offset+typed_state_floats,2,out.clock_periods.begin());
    std::copy_n(values.begin()+output_memory_offset+typed_state_floats+2,2,out.clock_openness.begin());return out;
}
// Narrow LAB constraint, not a generic arbitrary-row freeze facility.
inline void validate_final_dense_tail_freeze(const TypedGraph &graph,
        const TypedDenseDistributions *distributions,bool matrix_optimizers,unsigned rows) {
    if(!rows)return;
    if(rows!=2 || !matrix_optimizers || graph!=typed_lab_graph(1) ||
       graph.matrices[graph.final_dense_matrix].rows!=384 || !distributions)
        throw std::invalid_argument("Final Dense tail freeze requires staged g1 LAB, two rows and explicit distributions");
    validate_typed_dense_distributions(graph,*distributions);
    const auto &d=*(*distributions)[graph.final_dense_matrix];
    if(d.counts()[4]<2 || d.activation(382)!=TypedActivation::Linear || d.activation(383)!=TypedActivation::Linear)
        throw std::invalid_argument("Frozen final Dense tail requires canonical last two linear units");
}
inline std::string shader_source(TypedClockMode clock_mode=TypedClockMode::Learned,TypedActivation dense_activation=TypedActivation::Mixed,
    const TypedGraph &graph=typed_graph,std::uint32_t activation_mask=0,bool aim_only=false,bool center_heads=false,bool bow_only=false,float look_loss_weight=1.f,
    const TypedActivationDistribution *dense_distribution=nullptr,const TypedDenseDistributions *dense_distributions=nullptr,bool matrix_optimizers=false,std::uint32_t frozen_real_head_rows=0,unsigned frozen_final_dense_tail_rows=0) {
    static_assert(typed_head_rows==26 && typed_head_rows<32);
    if((frozen_real_head_rows&~((1U<<typed_head_rows)-1U)) || (frozen_real_head_rows&&!matrix_optimizers))
        throw std::invalid_argument("Real-head row freeze requires valid fixed staged LAB bits0..25");
    validate_typed_activation_distribution(graph,activation_mask,dense_distribution);
    if(dense_distributions) {
        if(dense_distribution)throw std::invalid_argument("Legacy and per-matrix Dense distributions cannot be combined");
        validate_typed_dense_distributions(graph,*dense_distributions);
    }
    validate_final_dense_tail_freeze(graph,dense_distributions,matrix_optimizers,frozen_final_dense_tail_rows);
    std::string s;
    const auto define=[&](const char *name,auto value) { s+="#define "+std::string(name)+" "+std::to_string(value)+"\n"; };
    define("WIDTH",typed_width);define("STATE_CELLS",typed_state_cells);define("STATE_FLOATS",typed_state_floats);
    define("DENSE_MASK",activation_mask);
    if(matrix_optimizers)define("LAB_MATRIX_OPTIMIZERS",1);
    if(dense_distribution) {
        define("DENSE_CUSTOM_COUNTS",1);
        define("DENSE_CUSTOM_WIDTH",dense_distribution->width());
        constexpr std::array names{"DENSE_END_RADIAL","DENSE_END_SILU","DENSE_END_CRELU","DENSE_END_CARDIOID","DENSE_END_LINEAR"};
        for(unsigned i=0;i<names.size();++i) define(names[i],dense_distribution->end_rows()[i]);
    }
    if(dense_distributions) {
        define("DENSE_MATRIX_DISTRIBUTIONS",1);
        s+="uint lab_matrix_group_kind(uint row,uint matrix_pre) {\n";
        for(unsigned matrix=0;matrix<graph.matrix_count;++matrix)if((*dense_distributions)[matrix]) {
            const auto &distribution=*(*dense_distributions)[matrix];
            s+="if(matrix_pre=="+std::to_string(graph.matrices[matrix].pre)+"u) {\n";
            for(unsigned group=0;group<4;++group)
                s+="if(row<"+std::to_string(distribution.end_rows()[group])+"u) return "+
                    std::to_string(static_cast<unsigned>(TypedActivationDistribution::kinds[group]))+"u;\n";
            s+="return 0u; }\n";
        }
        s+="return 0u; }\n";
    }
    define("DEMONSTRATION_AIM_ONLY",aim_only?1:0);
    define("CENTER_REAL_HEADS",center_heads?1:0);
    define("DEMONSTRATION_BOW_ONLY",bow_only?1:0);
    define("LOOK_LOSS_WEIGHT",look_loss_weight);
    define("ACTIVE_STATE_CELLS",graph.active_state_cells);define("CLOCK_COUNT",graph.clock_count);
    define("DENSE_ACTIVATION",static_cast<unsigned>(dense_activation));
    define("FIXED_CLOCKS",clock_mode==TypedClockMode::EveryDecision?1:0);
    define("INPUT_COLUMNS",typed_input_columns);define("SELF_COLUMNS",typed_self_columns);define("OBJECT_COLUMNS",typed_object_columns);
    define("NODE_COUNT",graph.nodes);define("INPUT_FLOATS",input_floats);define("OUTPUT_FLOATS",output_floats);
    define("REPLAY_FLOATS",replay_floats);define("MEMORY_OFFSET",memory_offset);define("MASK_OFFSET",mask_offset);
    define("FLAGS_OFFSET",flags_offset);define("BEHAVIOR",behavior_offset);define("REWARD",reward_offset);
    define("DISCOUNT",discount_offset);define("ACTIVE",active_offset);define("SUPERVISED",supervised_offset);
    define("BURN_IN",autonomous_burn_in);define("LEARN_STEPS",autonomous_learn_steps);define("SEQUENCE_STEPS",autonomous_sequence_steps);
    define("CLOCK_NODE",graph.clock);define("CLOCK_GRADIENT",graph.clock_gradient);
    define("CLOCK_WEIGHT",graph.clock_weights);define("CLOCK_LEAK",typed_clock_leak);
    define("HEAD_NODE",graph.matrices[graph.head_matrix].output);define("HEAD_ROWS",typed_head_rows);define("REQUESTS",typed_requests);
    define("POINTER_NODE",graph.matrices[graph.pointer_matrix].output);define("POINTER_ROWS",typed_pointer_rows);
    define("POINTER_LOGITS",graph.pointer_logits);define("POINTER_SCALE",1.f/std::sqrt(static_cast<float>(typed_object_columns)));
    const auto array=[&](const char *name,const auto &values) {
        s+="static const uint "+std::string(name)+"[3]={";
        for(unsigned i=0;i<3;++i) s+=(i?",":"")+std::to_string(values[i]);s+="};\n";
    };
    array("StageDenseWidth",std::array{graph.stages[0].input_width,graph.stages[1].input_width,graph.stages[2].input_width});
    array("StageDense",std::array{graph.stages[0].source,graph.stages[1].source,graph.stages[2].source});
    const auto stages=[&](const char *name,auto member) {
        array(name,std::array{graph.stages[0].*member,graph.stages[1].*member,graph.stages[2].*member});
    };
    stages("StageInput",&TypedLstmStage::input);stages("StageGate",&TypedLstmStage::gates);
    stages("StageCell",&TypedLstmStage::cell);stages("StageHidden",&TypedLstmStage::hidden);
    stages("StageCellCandidate",&TypedLstmStage::cell_candidate);stages("StageHiddenCandidate",&TypedLstmStage::hidden_candidate);
    // Default0 returns the exact original generated source, with no new define
    // or branch in HLSL. Only a nonzero LAB specialization modifies two sites.
    s+=typed_gpu_shader;
    s+=binary_loss_shader;
    s+=categorical_loss_shader;
    if(!frozen_real_head_rows && !frozen_final_dense_tail_rows)return s+typed_gpu_training_shader;
    std::string training=typed_gpu_training_shader;
    const auto insert_after=[&](const std::string &anchor,const std::string &addition) {
        const auto at=training.find(anchor);
        if(at==std::string::npos || training.find(anchor,at+anchor.size())!=std::string::npos)
            throw std::logic_error("Fixed LAB row freeze shader anchor changed; review specialization");
        training.insert(at+anchor.size(),addition);
    };
    std::string row_guard;
    if(frozen_real_head_rows)row_guard+=std::string("\n    // LAB_FROZEN_REAL_HEAD_ROW: optimizer writes only; loss/backprop stay active.\n")+
        "    if(Kind==2 && WeightOffset=="+std::to_string(graph.matrices[graph.head_matrix].weights)+
        "u && ("+std::to_string(frozen_real_head_rows)+"u & (1u<<row))!=0) return;\n";
    if(frozen_final_dense_tail_rows)row_guard+=std::string("\n    // LAB_FROZEN_FINAL_DENSE_TAIL: complete row state only; loss/backprop stay active.\n")+
        "    if(Kind==0 && WeightOffset=="+std::to_string(graph.matrices[graph.final_dense_matrix].weights)+
        "u && row>=382u) return;\n";
    // Shift's row condition is uniform across all64 lanes and precedes barriers.
    insert_after("    const uint row=group.x,start=WeightOffset+row*(Columns+1);",row_guard);
    insert_after("    const uint row=Operation!=0?0:local/(Columns+1),col=Operation!=0?0:local%(Columns+1);",
        std::string("\n    if(Operation==0) {\n")+row_guard+"    }\n");
    return s+training;
}
} // namespace curved::typed_gpu_detail
