#pragma once
#include "ai/typed_policy.hpp"
#include <nlohmann/json.hpp>
#include <bit>
#include <iomanip>
#include <sstream>

namespace curved::typed_growth {
// Diagnostic signatures hash semantic encoded inputs and all model outputs.
// Padding bytes are excluded. They describe inference, not admitted commands.
class PolicyTrace {
public:
    void observe(const combat_ai::AutonomousInput &input,const combat_ai::AutonomousOutput &output) {
        combat_ai::TypedPacket packet{};combat_ai::encode_typed_observation(input.observation,packet);
        word(input_hash_,input.model);word(input_hash_,input.observation.weapon_mask);word(input_hash_,input.observation.trigger_mask);
        for(const auto &value:packet){real(input_hash_,value.real());real(input_hash_,value.imag());}
        for(float value:input.memory)real(input_hash_,value);
        word(output_hash_,output.typed_clocked);
        for(const auto &value:output.heads){real(output_hash_,value.real());real(output_hash_,value.imag());}
        for(float value:output.focus_logits)real(output_hash_,value);
        for(float value:output.goal_logits)real(output_hash_,value);
        for(float value:output.request_logits)real(output_hash_,value);
        for(float value:output.memory)real(output_hash_,value);
        ++decisions_;
        if(decisions_==32){prefix_input_=input_hash_;prefix_output_=output_hash_;}
    }
    nlohmann::json json()const {
        return {{"schema","typed-growth-policy-inference-signature-v1"},{"decisions",decisions_},
            {"encoded_inputs_and_incoming_memory_fnv1a64",hex(input_hash_)},
            {"all_model_heads_and_outgoing_memory_fnv1a64",hex(output_hash_)},
            {"first32_inputs_fnv1a64",decisions_>=32?nlohmann::json(hex(prefix_input_)):nlohmann::json(nullptr)},
            {"first32_outputs_fnv1a64",decisions_>=32?nlohmann::json(hex(prefix_output_)):nlohmann::json(nullptr)},
            {"semantics","Model inference; teacher takeover commands and native admission are separately recorded"}};
    }
private:
    static void word(std::uint64_t &hash,std::uint32_t value){for(unsigned i=0;i<4;++i){hash^=(value>>(8*i))&255U;hash*=1099511628211ULL;}}
    static void real(std::uint64_t &hash,float value){word(hash,std::bit_cast<std::uint32_t>(value));}
    static std::string hex(std::uint64_t value){std::ostringstream result;result<<std::hex<<std::setfill('0')<<std::setw(16)<<value;return result.str();}
    std::uint64_t input_hash_=14695981039346656037ULL,output_hash_=14695981039346656037ULL,prefix_input_=0,prefix_output_=0;
    unsigned decisions_=0;
};
} // namespace curved::typed_growth
