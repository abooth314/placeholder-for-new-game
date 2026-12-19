#pragma once
#include "ai/typed_policy.hpp"
#include "ai/combat_observation.hpp"
#include <stdexcept>
#include <string_view>

namespace curved::activation_lab_native {
struct Scenario {
    std::string_view name;
    unsigned lesson_level=0;
    bool moving=false,contacts=false,freeze_target=false;
};
inline Scenario scenario_configuration(std::string_view name) {
    if(name=="foundation")return {name,0,false,false,false};
    if(name=="tracking")return {name,3,true,false,false};
    if(name=="distractors")return {name,3,false,true,true};
    if(name=="contacts")return {name,3,true,true,false};
    throw std::invalid_argument("Expected foundation, tracking, distractors or contacts scenario");
}
// Shared by preflight, the native evaluator and the lightweight GPU tests.
// The selected graph must own the supplied single-class coefficient span.
inline void validate_configuration(unsigned role,unsigned seed_count,std::uint32_t first_seed,std::size_t real_parameters,bool direct_lstm_output=false,bool lstm_only=false,bool full_stack=false,bool experimental_siege=false) {
    namespace ai=combat_ai;
    const auto &graph=full_stack?ai::typed_graph:ai::reduced_graph(direct_lstm_output,lstm_only);
    if(role>=ai::classes || (role==4&&!(experimental_siege&&full_stack)) || (experimental_siege&&role!=4) || !seed_count || seed_count>32 || first_seed>0x7fffffffU-seed_count || real_parameters!=2*graph.parameters || (full_stack&&(direct_lstm_output||lstm_only)))
        throw std::invalid_argument("Invalid native activation trial role, seed count or graph bank size");
    for(unsigned i=0;i<seed_count;++i)if(first_seed+i>=348171U && first_seed+i<348175U)
        throw std::invalid_argument("Native evaluation seed overlaps teacher validation seeds");
}
} // namespace curved::activation_lab_native
