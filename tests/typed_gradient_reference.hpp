#pragma once
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <optional>
#include <vector>

// Numerical-loss oracle uses FP64 accumulation and recurrent state. FP32 losses
// cannot resolve the small clock derivatives by subtraction reliably.
namespace typed_test {
using namespace curved::combat_ai;
using D=std::complex<double>;
inline double sigmoid(double x) { return x>=0?1./(1.+std::exp(-x)):std::exp(x)/(1.+std::exp(x)); }
inline double memory_gate(double x) { return sigmoid(x); }
inline D activate(D z,TypedActivation kind) {
    const double r=std::abs(z);
    switch(kind) {
    case TypedActivation::RadialTanh: return z*(r>1.e-6?std::tanh(r)/r:1.-r*r/3.);
    case TypedActivation::SplitSiLU: return {z.real()*sigmoid(z.real()),z.imag()*sigmoid(z.imag())};
    case TypedActivation::CReLU: return {std::max(0.,z.real()),std::max(0.,z.imag())};
    case TypedActivation::Cardioid: return .5*(1.+z.real()/std::sqrt(std::norm(z)+1.e-8))*z;
    default: return z;
    }
}
inline double loss(std::span<const float> weights,const AutonomousSequence &sequence,const AutonomousInput &detached,
        std::span<D> feature_means={},std::optional<std::pair<unsigned,D>> bias_shift={},
        TypedActivation dense_activation=TypedActivation::Mixed,const TypedGraph &graph=typed_graph,std::uint32_t activation_mask=0,TypedInputView input_view=TypedInputView::Full,bool aim_only=false,bool bow_only=false,double look_loss_weight=1.,
        const TypedActivationDistribution *dense_distribution=nullptr,const TypedDenseDistributions *dense_distributions=nullptr) {
    validate_typed_activation_distribution(graph,activation_mask,dense_distribution);
    if(dense_distributions)validate_typed_dense_distributions(graph,*dense_distributions);
    std::vector<double> memory(detached.memory.begin(),detached.memory.end());
    std::vector<D> nodes(graph.nodes);auto packet=std::make_unique<TypedPacket>();
    const auto weight=[&](unsigned at) { return D{weights[2*at],weights[2*at+1]}+
        (bias_shift && bias_shift->first==at?bias_shift->second:D{}); };
    const auto previous=[&](unsigned at) { return D{memory[2*at],memory[2*at+1]}; };
    const auto store=[&](unsigned at,D z) { memory[2*at]=z.real();memory[2*at+1]=z.imag(); };
    const auto dense=[&](unsigned index) {
        const auto &m=graph.matrices[index];
        if(!feature_means.empty() && (m.kind==TypedMatrixKind::Mixed || m.kind==TypedMatrixKind::Lstm))
            for(unsigned c=0;c<m.columns;++c) feature_means[graph.feature_mean_offsets[index]+c]+=nodes[m.input+c];
        for(unsigned row=0;row<m.rows;++row) {
            const bool real=m.kind==TypedMatrixKind::Real || (m.kind==TypedMatrixKind::Lstm && row<3*typed_width);
            D sum=weight(m.weights+row*(m.columns+1)+m.columns);if(real) sum.imag(0);
            for(unsigned c=0;c<m.columns;++c) {
                const auto w=weight(m.weights+row*(m.columns+1)+c),x=nodes[m.input+c];
                sum+=real?D{std::real(std::conj(w)*x),0}:w*x;
            }
            nodes[m.output+row]=m.kind==TypedMatrixKind::Mixed?
                activate(sum,dense_distributions?(*dense_distributions)[index]->activation(row):dense_distribution?dense_distribution->activation(row):
                    (activation_mask?typed_masked_activation_group(row,m.rows,activation_mask):typed_dense_activation(row,m.rows,dense_activation))):sum;
        }
    };
    double result=0;unsigned count=0;
    for(unsigned t=autonomous_burn_in;t<autonomous_burn_in+autonomous_learn_steps;++t) {
        const auto &step=sequence.steps[t];if(!step.active) continue;
        encode_typed_observation(step.observation,*packet);
        apply_typed_input_view(*packet,input_view);
        std::copy(packet->begin(),packet->end(),nodes.begin());
        for(unsigned j=0;j<graph.stage_count;++j) {
            const auto &s=graph.stages[j];if(s.dense_matrix!=~0U)dense(s.dense_matrix);
            std::copy_n(nodes.begin()+s.source,s.input_width,nodes.begin()+s.input);
            for(unsigned i=0;i<typed_width;++i) nodes[s.input+s.input_width+i]=previous(j*typed_width+i);
            dense(s.matrix);double k=1;
            if(j && graph.clock_count) {
                const double theta=j==1?weight(graph.clock_weights).real():weight(graph.clock_weights).imag();
                const double period=2.+30.*sigmoid(theta);
                double phase=memory[4*typed_state_cells+j-1]+1./period;phase-=std::floor(phase);
                memory[4*typed_state_cells+j-1]=phase;
                const double q=.5*(1.+std::cos(2.*std::numbers::pi*phase));
                k=double(typed_clock_leak)+(1.-double(typed_clock_leak))*q*q;
            }
            for(unsigned i=0;i<typed_width;++i) {
                const double ig=memory_gate(nodes[s.gates+i].real()),fg=memory_gate(nodes[s.gates+typed_width+i].real());
                const double og=memory_gate(nodes[s.gates+2*typed_width+i].real());
                const auto oldc=previous(typed_state_cells+j*typed_width+i),oldh=previous(j*typed_width+i);
                const auto z=nodes[s.gates+3*typed_width+i];
                const auto expose=[](D v){return activate(v,TypedActivation::RadialTanh);};
                const auto ch=fg*oldc+ig*expose(z);
                const auto hh=og*expose(ch);
                nodes[s.cell+i]=k*ch+(1.-k)*oldc;nodes[s.hidden+i]=k*hh+(1.-k)*oldh;
            }
            for(unsigned i=0;i<typed_width;++i) {
                store(j*typed_width+i,nodes[s.hidden+i]);store(typed_state_cells+j*typed_width+i,nodes[s.cell+i]);
            }
        }
        if(graph.has_final_dense) dense(graph.final_dense_matrix);
        dense(graph.head_matrix);dense(graph.pointer_matrix);
        const auto head=graph.matrices[graph.head_matrix].output,query=graph.matrices[graph.pointer_matrix].output;
        for(unsigned i=0;i<(bow_only?0U:aim_only?2U:4U);++i) { const double e=nodes[head+i].real()-step.behavior.controls[i];result+=.5*(i<2?look_loss_weight:1.)*e*e; }
        if(aim_only){++count;continue;}
        const auto mask=typed_request_mask(step.observation);
        for(unsigned i=0;i<typed_requests;++i) if(mask&(1U<<i)) {
            const double z=nodes[head+4+i].real(),target=(step.behavior.semantic_requests&(1U<<i))?1.:0.;
            result+=(target>0?1.:.125)*(std::max(z,0.)-target*z+std::log1p(std::exp(-std::abs(z))));
        }
        for(unsigned h=0;h<2;++h) if(!h || step.behavior.goal_active) {
            std::array<double,65> scores;double maximum=-1.e30;
            for(unsigned row=0;row<=64;++row) {
                double value=0;
                if(row==64) value=nodes[query+h*(typed_object_columns+1)+typed_object_columns].real();
                else if(step.observation.objects[row][AutoPresent]<=0 || step.observation.objects[row][h?AutoGoalEligible:AutoFocusEligible]<=0) value=-1.e30;
                else for(unsigned c=0;c<typed_object_columns;++c)
                    value+=std::real(std::conj(nodes[query+h*(typed_object_columns+1)+c])*nodes[typed_self_columns+row*typed_object_columns+c])/
                        std::sqrt(double(typed_object_columns));
                scores[row]=value;maximum=std::max(maximum,value);
            }
            const auto chosen=h?step.behavior.goal:step.behavior.focus;
            double rest=0;
            for(unsigned i=0;i<scores.size();++i) if(i!=chosen) rest+=std::exp(scores[i]-maximum);
            const double gap=maximum-scores[chosen];
            result+=gap==0?std::log1p(rest):gap+std::log(rest+std::exp(-gap));
        }
        ++count;
    }
    for(auto &mean:feature_means) mean/=std::max(1U,count);
    return result/std::max(1U,count);
}
} // namespace typed_test
