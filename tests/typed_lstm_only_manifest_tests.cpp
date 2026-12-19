#include "ai/typed_activation_lab.hpp"
#include "app/typed_gpu_program.hpp"
#include "../tools/typed_activation_native_config.hpp"
#include <iostream>
#include <stdexcept>

// Header-only qualification: no GPU context, network banks or gameplay world.
// Safe to prepare and inspect while another frozen executable trains.
using namespace curved::combat_ai;
int main() {try {
    constexpr auto &g=lstm_only_typed_graph;constexpr auto &stage=g.stages[0];
    static_assert(g.stage_count==1&&g.matrix_count==3&&g.clock_count==0&&g.active_state_cells==384);
    static_assert(!g.has_final_dense&&stage.dense_matrix==~0U&&stage.source==0&&stage.input_width==typed_input_columns);
    static_assert(stage.matrix==0&&g.matrices[0].columns==typed_input_columns+typed_width&&g.matrices[0].rows==4*typed_width);
    static_assert(g.head_matrix==1&&g.pointer_matrix==2&&g.matrices[1].input==stage.hidden&&g.matrices[2].input==stage.hidden);
    static_assert(TypedLayout::real_parameters==31348842&&TypedReducedLayout::real_parameters==25049192&&TypedDirectReducedLayout::real_parameters==24753512);
    static_assert(TypedLstmOnlyLayout::real_parameters==43266920);
    static_assert(g.feature_mean_columns==typed_input_columns+typed_width);
    for(unsigned i=0;i<g.matrix_count;++i)if(g.matrices[i].kind==TypedMatrixKind::Mixed)throw std::runtime_error("Unexpected dense activation matrix");
    for(unsigned role:{0U,1U})curved::activation_lab_native::validate_configuration(role,8,961331,TypedLstmOnlyLayout::real_parameters,true,true);
    bool rejected=false;try{curved::activation_lab_native::validate_configuration(1,8,961331,TypedDirectReducedLayout::real_parameters,true,true);}catch(const std::invalid_argument&){rejected=true;}
    if(!rejected)throw std::runtime_error("Native trial accepted the smaller dense graph bank");
    const auto source=curved::typed_gpu_detail::shader_source(TypedClockMode::EveryDecision,TypedActivation::Mixed,g,0);
    if(source.find("StageDenseWidth[3]={13590,0,0}")==std::string::npos||source.find("StageDense[3]={0,0,0}")==std::string::npos)
        throw std::runtime_error("GPU descriptor did not route raw input into the LSTM");
    std::cout<<"{\"graph_id\":\""<<typed_lstm_only_graph_id<<"\",\"input_columns\":"<<typed_input_columns
        <<",\"dense_layers\":0,\"lstm_cells\":384,\"weighted_matrices\":3,\"real_parameters\":"<<TypedLstmOnlyLayout::real_parameters
        <<",\"fp32_weight_bytes\":"<<4ULL*TypedLstmOnlyLayout::real_parameters<<",\"clock_parameters\":0,\"structural_checks_passed\":true}\n";
    return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
