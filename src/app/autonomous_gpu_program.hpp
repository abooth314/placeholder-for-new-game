#pragma once
#include "ai/autonomous_graph.hpp"
#include "app/autonomous_gpu_shaders.hpp"
#include "app/policy_loss_shaders.hpp"
#include <array>
#include <cstddef>
#include <string>

namespace curved::autonomous_gpu_detail {
inline std::string shader_source() {
    using namespace combat_ai;
    namespace graph=combat_ai::autonomous_graph;
    std::string result;
    const auto define=[&](const char *name,auto value) { result+="#define "+std::string(name)+" "+std::to_string(value)+"\n"; };
    define("NODE_COUNT",graph::Nodes);define("INPUT_FLOATS",graph::input_floats);define("OUTPUT_FLOATS",graph::output_floats);
    define("REPLAY_FLOATS",graph::replay_floats);define("OBSERVATION_FLOATS",graph::observation_floats);
    define("SELF_FLOATS",autonomous_self_values);define("OBJECT_FLOATS",autonomous_object_values);define("BURN_IN",autonomous_burn_in);
    define("PARAMETERS",AutonomousLayout::parameters);define("HEAD_ROWS",autonomous_head_rows);define("TRIGGERS",autonomous_triggers);
    define("TRIGGER_THRESHOLD_SQUARED",autonomous_trigger_threshold_squared);define("TRIGGER_SLOPE",autonomous_trigger_slope);
    define("WEAPON_MASK",offsetof(AutonomousObservation,weapon_mask)/4);define("TRIGGER_MASK",offsetof(AutonomousObservation,trigger_mask)/4);
    define("BEHAVIOR",offsetof(AutonomousReplayStep,behavior)/4);define("REWARD",offsetof(AutonomousReplayStep,reward)/4);
    define("DISCOUNT",offsetof(AutonomousReplayStep,discount)/4);define("ACTIVE",offsetof(AutonomousReplayStep,active)/4);
    define("SUPERVISED",offsetof(AutonomousReplayStep,supervised)/4);
    define("PRESENT",AutoPresent);define("FOCUS_ELIGIBLE",AutoFocusEligible);define("GOAL_ELIGIBLE",AutoGoalEligible);
    define("RESIDUAL_WEIGHT",AutonomousLayout::residual_offset);define("PROJECT_WEIGHT",AutonomousLayout::project_offset);define("HEAD_WEIGHT",AutonomousLayout::head_offset);
    const std::array names{"RAW_SELF","SELF","QUERY","POOL","READ","OBSERVATION","FUSION","ENCODED","FAST_INPUT","FAST_GATE","FAST_CELL","FAST_HIDDEN",
        "SLOW_INPUT","SLOW_GATE","SLOW_CELL","SLOW_HIDDEN","JOIN","UP","GATE","PRODUCT","PROJECT","DECISION","HEADS","POINTER","POINTER_LOGITS","ATTENTION"};
    const std::array values{graph::RawSelf,graph::Self,graph::Query,graph::Pool,graph::Read,graph::Observation,graph::Fusion,graph::Encoded,
        graph::FastInput,graph::FastGate,graph::FastCell,graph::FastHidden,graph::SlowInput,graph::SlowGate,graph::SlowCell,graph::SlowHidden,
        graph::Join,graph::Up,graph::Gate,graph::Product,graph::Project,graph::Decision,graph::Heads,graph::Pointer,graph::PointerLogits,graph::Attention};
    for(unsigned i=0;i<names.size();++i) define(names[i],values[i]);
    result+=autonomous_gpu_shader;
    result+=binary_loss_shader;
    result+=categorical_loss_shader;
    result+=autonomous_gpu_training_shader;
    return result;
}
} // namespace curved::autonomous_gpu_detail
