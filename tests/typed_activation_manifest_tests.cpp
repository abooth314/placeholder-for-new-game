#include "ai/typed_activation_lab.hpp"
#include "ai/combat_observation.hpp"
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <iostream>
#include <numeric>
#include <set>
#include <stdexcept>
namespace {
namespace ai=curved::combat_ai;
unsigned checks=0;
void require(bool value,const char *message) {++checks;if(!value) throw std::runtime_error(message);}
template<class F> void rejects(F action,const char *message) {bool failed=false;try {action();}catch(const std::invalid_argument&){failed=true;}require(failed,message);}
void manifest() {
    const auto configs=ai::typed_activation_lab_configs();
    require(configs.size()==31,"Exactly31 nonempty subsets must be enumerated");
    std::set<std::string> ids,labels;std::array<unsigned,5> histogram{};
    for(unsigned i=0;i<configs.size();++i) {
        const auto &config=configs[i];require(config.mask==i+1,"Mask ordering must remain stable");
        require(ids.insert(config.id).second && labels.insert(config.label).second,"Every subset must have a unique stable ID and label");
        const auto again=ai::typed_activation_lab_config(config.mask);
        require(config.id==again.id && config.label==again.label && config.dense_neuron_counts==again.dense_neuron_counts,"Manifest generation must be deterministic");
        ++histogram[std::popcount(config.mask)-1];
        unsigned selected_weight=0;
        for(unsigned g=0;g<5;++g) if(config.mask&(1U<<g)) selected_weight+=ai::typed_activation_lab_proportions[g];
        for(unsigned layer=0;layer<2;++layer) {
            const unsigned width=layer==0?768:384;const auto &counts=config.dense_neuron_counts[layer];
            require(std::accumulate(counts.begin(),counts.end(),0U)==width,"Each dense layer must preserve its exact width");
            unsigned assigned=0;
            for(unsigned group=0;group<5;++group) {
                const bool selected=(config.mask&(1U<<group))!=0;
                require(selected?counts[group]>0:counts[group]==0,"Absent groups must own zero rows; every present group must own rows");
                const double ideal=selected?double(width)*ai::typed_activation_lab_proportions[group]/selected_weight:0.;
                require(std::abs(double(counts[group])-ideal)<=1.,"Renormalized counts must stay within one row of requested proportions");
                for(unsigned row=assigned;row<assigned+counts[group];++row)
                    require(ai::typed_masked_activation_group(row,width,config.mask)==ai::typed_activation_lab_order[group],"Manifest and backend assignment helper must agree on every row");
                assigned+=counts[group];
            }
            if(config.mask==31) {
                require(counts==std::array<unsigned,5>{width/4,width/4,width/4,width/8,width/8},"Full subset must match the original Mixed proportions");
                for(unsigned row=0;row<width;++row) require(ai::typed_masked_activation_group(row,width,31)==ai::typed_activation_group(row,width),"Full subset must reproduce original Mixed row identity");
            }
            if(std::popcount(config.mask)==1) {
                const unsigned selected=std::countr_zero(config.mask);
                require(counts[selected]==width,"A pure subset must assign its only activation to every dense row");
            }
        }
    }
    require(histogram==std::array<unsigned,5>{5,10,10,5,1},"Subset-size histogram must cover all combinatorial cases");
    rejects([]{ai::typed_activation_lab_config(0);},"Empty subset must be rejected");
    rejects([]{ai::typed_activation_lab_config(32);},"Unknown activation bits must be rejected");
    rejects([]{ai::typed_activation_lab_config(0x80000001U);},"Unknown bits cannot be silently ignored");
}
void protocol() {
    const auto p=ai::typed_activation_lab_protocol(12345,1);
    require(p.version==1 && p.graph_id=="typed-reduced-13590-768-lstm384-384-v1","Reduced architecture identity must be explicit and stable");
    require(p.input_columns==ai::typed_input_columns && p.dense_widths==std::array<unsigned,2>{768,384} && p.lstm_width==384,"Reduced lab must preserve authorized input and widths");
    require(p.real_parameters==ai::TypedReducedLayout::real_parameters && p.real_parameters<ai::TypedLayout::real_parameters,"Metadata must name the actual reduced parameter layout");
    require(p.initialization=="matched-raw-mixed-gains-v1","All masks must share one declared raw initialization convention");
    require(p.row_assignment=="canonical-contiguous-cumulative-floor-2-2-2-1-1-v1","Row rounding convention must remain explicit");
    require(p.seed==12345 && p.class_index==1 && p.class_seed==12345+983,"Class seeds must use the canonical independent offset");
    const auto q=ai::typed_activation_lab_protocol(12345,1);
    require(q.class_seed==p.class_seed && q.graph_id==p.graph_id,"Protocol metadata must reproduce deterministically");
    require(ai::typed_activation_lab_protocol(12345,0).class_seed!=p.class_seed,"Class seed offset must preserve independence");
    rejects([]{ai::typed_activation_lab_protocol(12345,ai::classes);},"Invalid class indices must be rejected");
    const auto direct=ai::typed_activation_lab_protocol(12345,1,true);
    const auto bare=ai::typed_activation_lab_protocol(12345,1,true,true);
    require(bare.lstm_only&&bare.direct_lstm_output&&bare.graph_id==ai::typed_lstm_only_graph_id&&bare.dense_widths==std::array<unsigned,2>{0,0},"LSTM-only metadata retained a dense layer");
    require(bare.real_parameters==ai::TypedLstmOnlyLayout::real_parameters&&bare.class_seed==direct.class_seed,"LSTM-only metadata changed class seed or bank size");
    require(direct.direct_lstm_output&&direct.graph_id=="typed-reduced-13590-768-lstm384-direct-v1"&&direct.dense_widths==std::array<unsigned,2>{768,0},"Direct graph metadata includes a removed layer");
    require(direct.real_parameters==ai::TypedDirectReducedLayout::real_parameters&&direct.real_parameters+2*384*(384+1)==p.real_parameters,"Direct graph must remove exactly one dense matrix");
    for(const auto &c:ai::typed_activation_lab_configs(true)){
        const auto original=ai::typed_activation_lab_config(c.mask);
        require(c.id!=original.id&&c.dense_neuron_counts[0]==original.dense_neuron_counts[0],"Direct activation identity or retained rows are wrong");
        require(std::accumulate(c.dense_neuron_counts[1].begin(),c.dense_neuron_counts[1].end(),0U)==0,"Direct manifest contains phantom dense rows");
    }
}
}
int main() {
    try {manifest();protocol();std::cout<<"typed_activation_manifest_checks="<<checks<<'\n';return 0;}
    catch(const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}
}



