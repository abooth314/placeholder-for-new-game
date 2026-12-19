#pragma once
#include "ai/typed_policy.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace curved::typed_growth {
inline nlohmann::json coefficient_validation_diagnostics(std::span<const float> values,const combat_ai::TypedGraph &graph,
                                                        std::span<const float> previous={}) {
    using Json=nlohmann::json;
    Json result{{"schema","typed-coefficient-validation-diagnostic-v1"},{"words",values.size()},{"expected_words",2*graph.parameters},
        {"finite_bound",8},{"raw_core_bias_magnitude_exempt",true},{"nonfinite_components",0},{"out_of_bound_components",0},
        {"violations",Json::array()},{"matrices",Json::array()}};
    if(values.size()!=2*graph.parameters){result["valid"]=false;result["reason"]="bank_size";return result;}
    unsigned nonfinite=0,out_of_bounds=0;
    for(unsigned mi=0;mi<graph.matrix_count;++mi) {
        const auto &m=graph.matrices[mi];unsigned bad_finite=0,bad_nonfinite=0;double maximum=0,bounded_maximum=0;
        for(unsigned row=0;row<m.rows;++row)for(unsigned col=0;col<=m.columns;++col)for(unsigned part=0;part<2;++part) {
            const unsigned word=2*(m.weights+row*(m.columns+1)+col)+part;const float value=values[word];
            const bool raw_bias=(m.kind==combat_ai::TypedMatrixKind::Mixed||m.kind==combat_ai::TypedMatrixKind::Lstm)&&col==m.columns;
            const bool finite=std::isfinite(value),bad_bound=finite&&!raw_bias&&std::abs(value)>8;
            if(finite){maximum=std::max(maximum,double(std::abs(value)));if(!raw_bias)bounded_maximum=std::max(bounded_maximum,double(std::abs(value)));}
            bad_nonfinite+=!finite;bad_finite+=bad_bound;
            if((!finite||bad_bound)&&result["violations"].size()<16) {
                Json violation{{"matrix",mi},{"kind",static_cast<unsigned>(m.kind)},{"row",row},{"column",col},{"bias",col==m.columns},
                    {"component",part==0?"real":"imaginary"},{"real_float_index",word},{"reason",finite?"finite_component_outside_bound":"nonfinite"}};
                violation["value"]=finite?Json(value):Json(std::isnan(value)?"NaN":value>0?"+Infinity":"-Infinity");
                if(previous.size()==values.size())violation["previous_value"]=std::isfinite(previous[word])?Json(previous[word]):Json("nonfinite");
                result["violations"].push_back(std::move(violation));
            }
        }
        nonfinite+=bad_nonfinite;out_of_bounds+=bad_finite;
        result["matrices"].push_back({{"matrix",mi},{"kind",static_cast<unsigned>(m.kind)},{"nonfinite_components",bad_nonfinite},
            {"out_of_bound_components",bad_finite},{"maximum_finite_absolute_component",maximum},{"maximum_bounded_finite_absolute_component",bounded_maximum}});
    }
    result["nonfinite_components"]=nonfinite;result["out_of_bound_components"]=out_of_bounds;result["valid"]=nonfinite==0&&out_of_bounds==0;
    return result;
}
namespace growth_diagnostics_detail {
namespace ai=combat_ai;
using Json=nlohmann::json;
using Complex=std::complex<float>;
inline void finite(double value){if(!std::isfinite(value))throw std::runtime_error("Nonfinite growth diagnostic observation");}
inline double magnitude(Complex value){finite(value.real());finite(value.imag());return std::hypot(double(value.real()),double(value.imag()));}

inline Json distribution(std::span<const double> values) {
    if(values.empty())return {{"count",0},{"minimum",nullptr},{"p10",nullptr},{"median",nullptr},{"p90",nullptr},
        {"maximum",nullptr},{"mean",nullptr},{"rms",nullptr},{"standard_deviation",nullptr}};
    std::vector<double> ordered(values.begin(),values.end());double sum=0,squares=0;
    for(double value:values){finite(value);sum+=value;squares+=value*value;}
    std::sort(ordered.begin(),ordered.end());
    const auto quantile=[&](double fraction){const double position=fraction*double(ordered.size()-1);const auto low=static_cast<std::size_t>(position);
        const auto high=std::min(low+1,ordered.size()-1);return ordered[low]+(position-double(low))*(ordered[high]-ordered[low]);};
    const double mean=sum/double(values.size());double centered=0;
    for(double value:values)centered+=(value-mean)*(value-mean);
    return {{"count",values.size()},{"minimum",ordered.front()},{"p10",quantile(.1)},{"median",quantile(.5)},
        {"p90",quantile(.9)},{"maximum",ordered.back()},{"mean",mean},{"rms",std::sqrt(squares/double(values.size()))},
        {"standard_deviation",std::sqrt(centered/double(values.size()))}};
}

inline Json paired_activation(std::span<const Complex> pre,std::span<const Complex> post,double epsilon=1.e-6) {
    if(pre.size()!=post.size()||!std::isfinite(epsilon)||epsilon<=0)throw std::invalid_argument("Invalid paired activation diagnostics");
    std::vector<double> before,after;before.reserve(pre.size());after.reserve(pre.size());
    unsigned zero=0,near_zero=0,zero_components=0,suppressed=0,input_phase=0,output_phase=0,paired=0;
    double cos_sum=0,sin_sum=0,absolute=0,squared=0;
    for(unsigned i=0;i<pre.size();++i) {
        const double a=magnitude(pre[i]),b=magnitude(post[i]);before.push_back(a);after.push_back(b);
        zero+=post[i].real()==0&&post[i].imag()==0;near_zero+=b<=epsilon;
        zero_components+=(post[i].real()==0)+(post[i].imag()==0);
        input_phase+=a>epsilon;output_phase+=b>epsilon;suppressed+=a>epsilon&&b<=epsilon;
        if(a>epsilon&&b>epsilon) {
            // Widen before multiplying: finite FP32 magnitudes can overflow a
            // FP32 complex product even though their angles remain defined.
            const std::complex<double> x(pre[i]),y(post[i]);const auto product=y*std::conj(x);
            const double delta=std::atan2(product.imag(),product.real());
            cos_sum+=std::cos(delta);sin_sum+=std::sin(delta);absolute+=std::abs(delta);squared+=delta*delta;++paired;
        }
    }
    const auto fraction=[&](unsigned count)->Json{return pre.empty()?Json(nullptr):Json(double(count)/double(pre.size()));};
    const double coherence=paired?std::clamp(std::hypot(cos_sum,sin_sum)/double(paired),0.,1.):0;
    return {{"units",pre.size()},{"pre_magnitude",distribution(before)},{"post_magnitude",distribution(after)},
        {"exact_zero_output_count",zero},{"exact_zero_output_fraction",fraction(zero)},
        {"near_zero_output_count",near_zero},{"near_zero_output_fraction",fraction(near_zero)},
        {"zero_component_fraction",pre.empty()?Json(nullptr):Json(double(zero_components)/(2.*double(pre.size())))},
        {"nonzero_input_suppressed_count",suppressed},{"nonzero_input_suppressed_fraction",fraction(suppressed)},
        {"dead_neuron_fraction",nullptr},{"dead_neuron_status","Single-input zeros are an inactivity proxy; persistent dead units are not identified"},
        {"phase_epsilon",epsilon},{"pre_phase_valid_count",input_phase},{"post_phase_valid_count",output_phase},
        {"paired_phase_valid_count",paired},{"paired_phase_undefined_count",pre.size()-paired},
        {"phase_change_coherence",paired?Json(coherence):Json(nullptr)},
        {"mean_angular_drift_radians",paired&&coherence>1.e-12?Json(std::atan2(sin_sum,cos_sum)):Json(nullptr)},
        {"mean_absolute_angular_drift_radians",paired?Json(absolute/double(paired)):Json(nullptr)},
        {"angular_drift_rms_radians",paired?Json(std::sqrt(squared/double(paired))):Json(nullptr)},
        {"phase_scope","Circular pre/post change across valid units in this one observation; not a temporal retention score"}};
}

inline Json gate_distribution(std::span<const Complex> logits) {
    std::vector<double> pre,post;pre.reserve(logits.size());post.reserve(logits.size());unsigned low=0,high=0;
    for(auto z:logits){finite(z.real());finite(z.imag());const double x=z.real();const double s=x>=0?1./(1.+std::exp(-x)):std::exp(x)/(1.+std::exp(x));
        pre.push_back(x);post.push_back(s);low+=s<.01;high+=s>.99;}
    return {{"pre_logit",distribution(pre)},{"sigmoid",distribution(post)},
        {"below_0_01_count",low},{"above_0_99_count",high},
        {"saturation_fraction",logits.empty()?Json(nullptr):Json(double(low+high)/double(logits.size()))}};
}

inline Json compare_output(const ai::AutonomousOutput &cpu,const ai::AutonomousOutput &gpu,double tolerance=3.e-4) {
    if(!cpu.typed_clocked||!gpu.typed_clocked||!std::isfinite(tolerance)||tolerance<=0)
        throw std::invalid_argument("Output diagnostics require two typed outputs and a finite positive tolerance");
    const auto difference=[](float a,float b){finite(a);finite(b);return std::abs(double(a)-double(b));};
    double heads=0,requests=0,focus=0,goal=0,memory=0,clocks=0;
    for(unsigned i=0;i<cpu.heads.size();++i)heads=std::max({heads,difference(cpu.heads[i].real(),gpu.heads[i].real()),difference(cpu.heads[i].imag(),gpu.heads[i].imag())});
    for(unsigned i=0;i<ai::typed_requests;++i)requests=std::max(requests,difference(cpu.request_logits[i],gpu.request_logits[i]));
    for(unsigned i=0;i<65;++i){focus=std::max(focus,difference(cpu.focus_logits[i],gpu.focus_logits[i]));goal=std::max(goal,difference(cpu.goal_logits[i],gpu.goal_logits[i]));}
    for(unsigned i=0;i<ai::typed_state_floats;++i)memory=std::max(memory,difference(cpu.memory[i],gpu.memory[i]));
    for(unsigned i=0;i<2;++i)clocks=std::max({clocks,difference(cpu.clock_periods[i],gpu.clock_periods[i]),difference(cpu.clock_openness[i],gpu.clock_openness[i])});
    const double maximum=std::max({heads,requests,focus,goal,memory,clocks});
    return {{"provided",true},{"heads_max_absolute_error",heads},{"requests_max_absolute_error",requests},{"focus_logits_max_absolute_error",focus},
        {"goal_logits_max_absolute_error",goal},{"memory_max_absolute_error",memory},{"clocks_max_absolute_error",clocks},
        {"maximum_absolute_error",maximum},{"reference_tolerance",tolerance},{"within_reference_tolerance",maximum<=tolerance},
        {"scope","Caller-supplied actual GPU output must match these weights and this exact incoming input/memory"}};
}
} // namespace growth_diagnostics_detail

// One bounded CPU forward capture only: no GPU submissions, training, labels,
// bank mutation or changes to the caller's recurrent state. Sample a few trusted
// contexts per candidate; this is separate from native physical fitness.
inline nlohmann::json activation_diagnostics(std::span<const float> weights,const combat_ai::AutonomousInput &input,
        const combat_ai::TypedGraph &graph,const combat_ai::TypedDenseDistributions &counts,
        const combat_ai::AutonomousOutput *actual_gpu_output=nullptr) {
    namespace ai=combat_ai;namespace detail=growth_diagnostics_detail;using Json=nlohmann::json;
    const auto began=std::chrono::steady_clock::now();ai::validate_typed_lab_graph(graph);ai::validate_typed_dense_distributions(graph,counts);
    std::vector<std::complex<float>> nodes(graph.nodes);const auto reference_began=std::chrono::steady_clock::now();
    const auto output=ai::typed_lab_reference(weights,input,graph,counts,nodes);
    const double reference_seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-reference_began).count();
    for(auto z:nodes)(void)detail::magnitude(z);
    Json result{{"schema","typed-growth-activation-diagnostics-v1"},{"role",input.model},{"recurrent_stages",graph.stage_count},
        {"input_view","full"},{"sample_count",1},{"cpu_reference_seconds",reference_seconds},
        {"scope","One current-weight CPU observer at the original incoming recurrent state; no hidden labels or physical fitness score"},
        {"phase_interpretation","Phase change, attenuation and zero outputs are descriptive observations; native outcomes decide usefulness"},
        {"count_order",{"radial-tanh","split-silu","crelu","cardioid","linear"}},
        {"dense",Json::object()},{"lstm",Json::array()}};
    constexpr std::array names{"radial-tanh","split-silu","crelu","cardioid","linear"};
    const auto node_span=std::span<const std::complex<float>>(nodes);
    for(unsigned layer=1;layer<=4;++layer)if(const auto matrix=ai::typed_dense_matrix(graph,layer);matrix!=~0U) {
        const auto &m=graph.matrices[matrix];const auto &distribution=*counts[matrix];Json groups=Json::object();unsigned begin=0;
        for(unsigned group=0;group<5;++group){const unsigned count=distribution.counts()[group];
            groups[names[group]]=detail::paired_activation(node_span.subspan(m.pre+begin,count),node_span.subspan(m.output+begin,count));begin+=count;}
        result["dense"]["D"+std::to_string(layer)]={{"matrix",matrix},{"width",m.rows},{"counts",distribution.counts()},
            {"exclusive_group_ends",distribution.end_rows()},{"groups",groups}};
    }
    for(unsigned stage=0;stage<graph.stage_count;++stage) {
        const auto &s=graph.stages[stage];Json gates=Json::object();constexpr std::array gate_names{"input","forget","output"};
        for(unsigned gate=0;gate<3;++gate)gates[gate_names[gate]]=detail::gate_distribution(node_span.subspan(s.gates+gate*ai::typed_width,ai::typed_width));
        std::vector<std::complex<float>> candidate(ai::typed_width),previous_hidden(ai::typed_width),previous_cell(ai::typed_width);
        const auto candidate_pre=node_span.subspan(s.gates+3*ai::typed_width,ai::typed_width);
        for(unsigned i=0;i<ai::typed_width;++i){candidate[i]=ai::typed_activate(candidate_pre[i],ai::TypedActivation::RadialTanh);
            const unsigned h=2*(stage*ai::typed_width+i),c=2*(ai::typed_state_cells+stage*ai::typed_width+i);
            previous_hidden[i]={input.memory[h],input.memory[h+1]};previous_cell[i]={input.memory[c],input.memory[c+1]};}
        result["lstm"].push_back({{"stage",stage+1},{"matrix",s.matrix},{"gates",gates},
            {"radial_candidate",detail::paired_activation(candidate_pre,candidate)},
            {"cell_to_exposed_hidden",detail::paired_activation(node_span.subspan(s.cell,ai::typed_width),node_span.subspan(s.hidden,ai::typed_width))},
            {"incoming_to_outgoing_hidden",detail::paired_activation(previous_hidden,node_span.subspan(s.hidden,ai::typed_width))},
            {"incoming_to_outgoing_cell",detail::paired_activation(previous_cell,node_span.subspan(s.cell,ai::typed_width))}});
    }
    if(actual_gpu_output)result["actual_gpu_comparison"]=detail::compare_output(output,*actual_gpu_output);
    else result["actual_gpu_comparison"]={{"provided",false},{"status","No actual GPU output supplied; CPU observer only"}};
    result["observer_seconds"]=std::chrono::duration<double>(std::chrono::steady_clock::now()-began).count();return result;
}
} // namespace curved::typed_growth
