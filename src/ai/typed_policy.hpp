#pragma once
#include "ai/autonomous_policy.hpp"
#include "ai/typed_activations.hpp"
#include "ai/typed_activation_distribution.hpp"
#include "ai/typed_input_view.hpp"
#include <array>

namespace curved::combat_ai {
inline constexpr unsigned typed_width = 384, typed_head_rows = 4 + typed_requests + 1;
inline constexpr unsigned typed_pointer_rows = 2 * (typed_object_columns + 1);
inline constexpr float typed_clock_min = 2.f, typed_clock_max = 32.f, typed_clock_leak = .1f;
enum class TypedMatrixKind : unsigned { Mixed, Lstm, Real, Complex };
// Validation-only timing ablation. Ordinary construction keeps learned clocks.
enum class TypedClockMode { Learned, EveryDecision };
struct TypedMatrix {
    unsigned weights=0,input=0,output=0,pre=0,columns=0,rows=0;
    TypedMatrixKind kind=TypedMatrixKind::Complex;
    bool operator==(const TypedMatrix&) const=default;
};
struct TypedLstmStage {
    unsigned input=0,gates=0,cell_candidate=0,hidden_candidate=0,cell=0,hidden=0;
    unsigned matrix=0,clock=0;
    unsigned dense_matrix=~0U,source=0,input_width=0;
    bool operator==(const TypedLstmStage&) const=default;
};
struct TypedGraph {
    std::array<TypedMatrix,9> matrices{};
    std::array<TypedLstmStage,3> stages{};
    unsigned clock=0,clock_gradient=0,pointer_logits=0,nodes=0,clock_weights=0,parameters=0;
    std::array<unsigned,9> feature_mean_offsets{};
    unsigned feature_mean_columns=0;
    unsigned stage_count=3,matrix_count=9,active_state_cells=3*typed_width;
    unsigned final_dense_matrix=6,head_matrix=7,pointer_matrix=8,clock_count=2;
    bool has_final_dense=true;
    bool operator==(const TypedGraph&) const=default;
};
consteval TypedGraph make_typed_graph(bool reduced=false,bool direct_lstm_output=false,bool lstm_only=false,unsigned laboratory_stages=0) {
    TypedGraph g;
    if(reduced) {g.stage_count=1;g.matrix_count=5;g.active_state_cells=typed_width;g.final_dense_matrix=2;g.head_matrix=3;g.pointer_matrix=4;g.clock_count=0;}
    if(reduced && direct_lstm_output) {g.has_final_dense=false;g.matrix_count=4;g.final_dense_matrix=~0U;g.head_matrix=2;g.pointer_matrix=3;}
    if(reduced && lstm_only) {g.has_final_dense=false;g.matrix_count=3;g.final_dense_matrix=~0U;g.head_matrix=1;g.pointer_matrix=2;}
    if(laboratory_stages) {
        if(laboratory_stages>3 || reduced || direct_lstm_output || lstm_only)
            throw "Invalid staged laboratory graph";
        g.stage_count=laboratory_stages;g.matrix_count=2*laboratory_stages+3;
        g.active_state_cells=laboratory_stages*typed_width;g.clock_count=0;
        g.final_dense_matrix=2*laboratory_stages;g.head_matrix=g.final_dense_matrix+1;
        g.pointer_matrix=g.final_dense_matrix+2;
    }
    unsigned node=typed_input_columns,weights=0,matrix=0;
    const auto add=[&](unsigned input,unsigned cols,unsigned rows,TypedMatrixKind kind) {
        const unsigned at=matrix++;
        g.feature_mean_offsets[at]=g.feature_mean_columns;
        if(kind==TypedMatrixKind::Mixed || kind==TypedMatrixKind::Lstm) g.feature_mean_columns+=cols;
        g.matrices[at]={weights,input,node,node+rows,cols,rows,kind};
        weights+=rows*(cols+1);node+=2*rows;return at;
    };
    constexpr std::array dense{768U,512U,512U,384U};
    unsigned input=0;
    for(unsigned j=0;j<g.stage_count;++j) {
        auto &s=g.stages[j];s.source=input;s.input_width=j?typed_width:typed_input_columns;
        if(!lstm_only) {
            s.dense_matrix=add(input,s.input_width,dense[j],TypedMatrixKind::Mixed);
            s.source=g.matrices[s.dense_matrix].output;s.input_width=dense[j];
        }
        s.input=node;node+=s.input_width+typed_width;
        s.matrix=add(s.input,s.input_width+typed_width,4*typed_width,TypedMatrixKind::Lstm);
        s.gates=g.matrices[s.matrix].output;
        s.cell_candidate=node;node+=typed_width;s.hidden_candidate=node;node+=typed_width;
        s.cell=node;node+=typed_width;s.hidden=node;node+=typed_width;
        input=s.hidden;
    }
    if(g.has_final_dense) {
        const auto d=add(input,typed_width,dense[3],TypedMatrixKind::Mixed);
        input=g.matrices[d].output;
    }
    add(input,dense[3],typed_head_rows,TypedMatrixKind::Real);
    add(input,dense[3],typed_pointer_rows,TypedMatrixKind::Complex);
    if(g.clock_count) {
        g.clock=node;node+=2;g.clock_gradient=node++;
        g.stages[1].clock=g.clock;g.stages[2].clock=g.clock+1;
    }
    g.pointer_logits=node;node+=130;
    g.nodes=node;if(g.clock_count) g.clock_weights=weights++;g.parameters=weights;return g;
}
inline constexpr TypedGraph typed_graph=make_typed_graph();
inline constexpr TypedGraph reduced_typed_graph=make_typed_graph(true);
inline constexpr TypedGraph direct_reduced_typed_graph=make_typed_graph(true,true);
inline constexpr TypedGraph lstm_only_typed_graph=make_typed_graph(true,true,true);
inline constexpr std::array typed_lab_graphs{make_typed_graph(false,false,false,1),
    make_typed_graph(false,false,false,2),make_typed_graph(false,false,false,3)};
inline const TypedGraph &typed_lab_graph(unsigned recurrent_stages=1) {
    if(!recurrent_stages || recurrent_stages>typed_lab_graphs.size())
        throw std::invalid_argument("Laboratory graph requires one, two or three recurrent stages");
    return typed_lab_graphs[recurrent_stages-1];
}
inline void validate_typed_lab_graph(const TypedGraph &graph) {
    for(const auto &known:typed_lab_graphs)if(graph==known)return;
    throw std::invalid_argument("Expected a registered fixed-cadence staged laboratory graph");
}
// Dense4 is the final projection in every staged graph, even with only LSTM1.
inline unsigned typed_dense_matrix(const TypedGraph &graph,unsigned dense_layer) {
    if(dense_layer==4)return graph.has_final_dense?graph.final_dense_matrix:~0U;
    if(dense_layer>=1 && dense_layer<=graph.stage_count)return graph.stages[dense_layer-1].dense_matrix;
    return ~0U;
}
inline TypedDenseDistributions typed_lab_dense_distributions(const TypedGraph &graph) {
    validate_typed_lab_graph(graph);
    TypedDenseDistributions result{};
    for(unsigned i=0;i<graph.matrix_count;++i)if(graph.matrices[i].kind==TypedMatrixKind::Mixed)
        result[i]=TypedActivationDistribution::canonical_subset(graph.matrices[i].rows,31);
    return result;
}
inline void validate_typed_dense_distributions(const TypedGraph &graph,const TypedDenseDistributions &distributions) {
    if(graph.matrix_count>graph.matrices.size())throw std::invalid_argument("Invalid Dense matrix descriptor count");
    for(unsigned i=0;i<distributions.size();++i) {
        const bool dense=i<graph.matrix_count && graph.matrices[i].kind==TypedMatrixKind::Mixed;
        if(bool(distributions[i])!=dense || (dense && distributions[i]->width()!=graph.matrices[i].rows))
            throw std::invalid_argument("Each Dense matrix requires its own matching distribution; other matrices require none");
    }
}
inline constexpr const TypedGraph &reduced_graph(bool direct_lstm_output=false,bool lstm_only=false) {
    return lstm_only?lstm_only_typed_graph:direct_lstm_output?direct_reduced_typed_graph:reduced_typed_graph;
}
// Custom row counts are a direct single-Dense laboratory intervention only.
// Shared by CPU reference, diagnostics and GPU source generation so a caller
// cannot silently apply a width768 distribution to another graph or mask.
inline void validate_typed_activation_distribution(const TypedGraph &graph,std::uint32_t mask,
        const TypedActivationDistribution *distribution) {
    if(!distribution) return;
    if(graph.stage_count!=1 || graph.matrix_count!=4 || graph.has_final_dense || graph.clock_count!=0 ||
       graph.active_state_cells!=typed_width || graph.parameters!=direct_reduced_typed_graph.parameters ||
       graph.stages[0].dense_matrix!=0 || graph.stages[0].input_width!=768 ||
       graph.matrices[0].kind!=TypedMatrixKind::Mixed || graph.matrices[0].columns!=typed_input_columns ||
       graph.matrices[0].rows!=768 || distribution->width()!=768)
        throw std::invalid_argument("Custom activation counts require the direct single-Dense768 laboratory graph");
    for(unsigned i=1;i<graph.matrix_count;++i) if(graph.matrices[i].kind==TypedMatrixKind::Mixed)
        throw std::invalid_argument("Custom activation counts require exactly one Dense matrix");
    if(mask!=distribution->support_mask())
        throw std::invalid_argument("Custom activation count support must match the activation mask");
}
struct TypedLayout {
    static constexpr unsigned parameters=typed_graph.parameters;
    static constexpr unsigned real_parameters=2*parameters;
    static constexpr unsigned memory=typed_state_cells;
};
struct TypedReducedLayout {
    static constexpr unsigned parameters=reduced_typed_graph.parameters;
    static constexpr unsigned real_parameters=2*parameters;
    static constexpr unsigned memory=typed_width;
};
struct TypedDirectReducedLayout {
    static constexpr unsigned parameters=direct_reduced_typed_graph.parameters;
    static constexpr unsigned real_parameters=2*parameters;
    static constexpr unsigned memory=typed_width;
};
struct TypedLstmOnlyLayout {
    static constexpr unsigned parameters=lstm_only_typed_graph.parameters;
    static constexpr unsigned real_parameters=2*parameters;
    static constexpr unsigned memory=typed_width;
};
// Validation laboratory only: matched raw Mixed-gain initialization across all
// masks, and one384-cell recurrent stage inside the ordinary state envelope.
void initialize_reduced_typed_weights(std::span<float>,std::uint32_t seed,std::uint32_t activation_mask,bool direct_lstm_output=false,bool lstm_only=false);
bool valid_reduced_typed_weights(std::span<const float>,bool direct_lstm_output=false,bool lstm_only=false);
void initialize_typed_lab_weights(std::span<float>,std::uint32_t seed,const TypedGraph &);
bool valid_typed_lab_weights(std::span<const float>,const TypedGraph &);
AutonomousOutput typed_lab_reference(std::span<const float>,const AutonomousInput &,const TypedGraph &,
    const TypedDenseDistributions &,std::span<std::complex<float>> nodes_out={},TypedInputView input_view=TypedInputView::Full);
AutonomousOutput reduced_typed_reference(std::span<const float>,const AutonomousInput &,
    std::uint32_t activation_mask,std::span<std::complex<float>> nodes_out={},bool direct_lstm_output=false,bool lstm_only=false,TypedInputView input_view=TypedInputView::Full,
    const TypedActivationDistribution *dense_distribution=nullptr);
float typed_clock_period(float theta);
float typed_clock_gate(float phase);
float typed_clock_gate_derivative(float phase);
float typed_clock_phase_derivative(float theta);
void initialize_typed_weights(std::span<float>,std::uint32_t seed,TypedActivation dense_activation=TypedActivation::Mixed);
// Optional bounded node capture is for offline diagnostics. Inference and
// training do not call the CPU reference or allocate diagnostic storage.
AutonomousOutput typed_reference(std::span<const float>,const AutonomousInput &,
                                std::span<std::complex<float>> nodes_out={},
                                TypedClockMode clock_mode=TypedClockMode::Learned,
                                TypedActivation dense_activation=TypedActivation::Mixed);
void validate_typed_control_options(const TypedControlOptions &,bool typed_clocked=true);
std::complex<float> decode_typed_body_move(std::complex<float> sampled_latent,const TypedControlOptions & = {});
std::complex<float> encode_typed_body_move(std::complex<float> physical_move,const TypedControlOptions & = {});
// Supervised-label adapter only; never retarget sampled actor-critic behavior.
// Copies all fields; changes only body controls through source decode and
// destination inverse. Identical contracts return the original bits untouched.
AutonomousBehavior retarget_typed_body_behavior(const AutonomousBehavior &,const TypedControlOptions &source,
                                               const TypedControlOptions &destination);
AutonomousAction sample_typed_action(const AutonomousObservation &,const AutonomousOutput &,bool learning,
                                    bool choose_goal,unsigned retained_goal,std::mt19937 &,AutonomousBehavior &,
                                    const TypedControlOptions & = {});
void typed_teaching_behavior(const AutonomousObservation &,const AutonomousAction &,bool choose_goal,
                            AutonomousBehavior &,const TypedControlOptions & = {});
std::uint32_t typed_action_requests(const AutonomousAction &);
} // namespace curved::combat_ai
