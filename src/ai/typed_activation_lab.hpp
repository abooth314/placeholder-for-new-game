#pragma once
#include "ai/typed_activations.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
namespace curved::combat_ai {
// Tool-only experiment metadata, not a public model/checkpoint identity.
inline constexpr std::uint32_t typed_activation_lab_version=1,typed_activation_lab_full_mask=31;
inline constexpr std::string_view typed_lstm_only_graph_id="typed-lstm-only-13590-lstm384-direct-v1";
inline constexpr std::array typed_activation_lab_order{TypedActivation::RadialTanh,TypedActivation::SplitSiLU,
    TypedActivation::CReLU,TypedActivation::Cardioid,TypedActivation::Linear};
inline constexpr std::array<unsigned,5> typed_activation_lab_proportions{2,2,2,1,1};
inline constexpr std::array<std::string_view,5> typed_activation_lab_names{
    "radial-tanh","split-silu","crelu","cardioid","linear"};
// The backend compares row<floor(width*cumulative_selected_weight/total)
// against canonical cumulative selected weights. Counts come from that exact
// helper, not an independently rounded quota table.
struct TypedActivationLabConfig {
    std::uint32_t mask=0;
    std::string id,label;
    std::array<std::array<unsigned,5>,2> dense_neuron_counts{};
};
struct TypedActivationLabProtocol {
    std::uint32_t version=typed_activation_lab_version;
    std::string_view graph_id="typed-reduced-13590-768-lstm384-384-v1";
    std::string_view initialization="matched-raw-mixed-gains-v1";
    std::string_view row_assignment="canonical-contiguous-cumulative-floor-2-2-2-1-1-v1";
    unsigned input_columns=13590,lstm_width=384;
    std::array<unsigned,2> dense_widths{768,384};
    unsigned real_parameters=0;
    std::uint32_t seed=0,class_seed=0;
    unsigned class_index=0;
    bool direct_lstm_output=false;
    bool lstm_only=false;
};
TypedActivationLabConfig typed_activation_lab_config(std::uint32_t mask,bool direct_lstm_output=false);
std::array<TypedActivationLabConfig,31> typed_activation_lab_configs(bool direct_lstm_output=false);
TypedActivationLabProtocol typed_activation_lab_protocol(std::uint32_t seed,unsigned class_index,bool direct_lstm_output=false,bool lstm_only=false);
} // namespace curved::combat_ai


