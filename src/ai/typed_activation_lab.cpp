#include "ai/typed_activation_lab.hpp"
#include "ai/combat_observation.hpp"
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <stdexcept>
namespace curved::combat_ai {
TypedActivationLabConfig typed_activation_lab_config(std::uint32_t mask,bool direct_lstm_output) {
    if(mask==0 || (mask&~typed_activation_lab_full_mask)!=0)
        throw std::invalid_argument("Reduced activation lab requires a nonempty subset of the five canonical activations");
    constexpr auto &names=typed_activation_lab_names;
    TypedActivationLabConfig config;config.mask=mask;
    config.id=std::string(direct_lstm_output?"typed-reduced-direct-activations-v1-mask-":"typed-reduced-activations-v1-mask-")+(mask<10?std::string("0"):std::string{})+std::to_string(mask);
    for(unsigned i=0;i<names.size();++i) if(mask&(1U<<i)) {
        if(!config.label.empty()) config.label+='+';
        config.label+=names[i];
    }
    const std::array<unsigned,2> widths{768,direct_lstm_output?0U:384U};
    for(unsigned layer=0;layer<widths.size();++layer) for(unsigned row=0;row<widths[layer];++row) {
        const auto activation=typed_masked_activation_group(row,widths[layer],mask);
        const auto found=std::ranges::find(typed_activation_lab_order,activation);
        if(found==typed_activation_lab_order.end()) throw std::logic_error("Reduced activation helper returned a noncanonical activation");
        ++config.dense_neuron_counts[layer][static_cast<unsigned>(found-typed_activation_lab_order.begin())];
    }
    return config;
}
std::array<TypedActivationLabConfig,31> typed_activation_lab_configs(bool direct_lstm_output) {
    std::array<TypedActivationLabConfig,31> configurations;
    for(unsigned mask=1;mask<=configurations.size();++mask) configurations[mask-1]=typed_activation_lab_config(mask,direct_lstm_output);
    return configurations;
}
TypedActivationLabProtocol typed_activation_lab_protocol(std::uint32_t seed,unsigned class_index,bool direct_lstm_output,bool lstm_only) {
    if(class_index>=classes) throw std::invalid_argument("Reduced activation lab class index is out of range");
    static_assert(typed_input_columns==13590 && typed_width==384);
    static_assert(reduced_typed_graph.stage_count==1 && reduced_typed_graph.clock_count==0);
    static_assert(reduced_typed_graph.matrices[0].rows==768 && reduced_typed_graph.matrices[2].rows==384);
    TypedActivationLabProtocol protocol;protocol.seed=seed;protocol.class_index=class_index;
    protocol.class_seed=seed+983U*class_index;protocol.real_parameters=TypedReducedLayout::real_parameters;
    if(direct_lstm_output) {
        protocol.direct_lstm_output=true;protocol.graph_id="typed-reduced-13590-768-lstm384-direct-v1";
        protocol.dense_widths[1]=0;protocol.real_parameters=TypedDirectReducedLayout::real_parameters;
    }
    if(lstm_only) {
        protocol.lstm_only=protocol.direct_lstm_output=true;protocol.graph_id=typed_lstm_only_graph_id;
        protocol.dense_widths={0,0};protocol.real_parameters=TypedLstmOnlyLayout::real_parameters;
        protocol.initialization="raw-input-fanin-matched-recurrence-heads-v1";
        protocol.row_assignment="none-no-dense-layers";
    }
    return protocol;
}
} // namespace curved::combat_ai
