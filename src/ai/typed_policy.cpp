#include "ai/typed_policy.hpp"
#include "ai/typed_io.hpp"
#include "ai/policy_loss.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <stdexcept>

namespace curved::combat_ai {
namespace {
using Z=std::complex<float>;
Z pair(std::span<const float> v,unsigned i) { return {v[2*i],v[2*i+1]}; }
void set(std::span<float> v,unsigned i,Z z) { v[2*i]=z.real();v[2*i+1]=z.imag(); }
unsigned pointer(const AutonomousObservation &o,const std::array<float,65> &scores,bool goal,bool learning,
                 std::mt19937 &random,float &logp) {
    float maximum=-std::numeric_limits<float>::infinity();
    std::array<float,65> probability{};
    const auto legal=[&](unsigned i) { return typed_pointer_eligible(o,i,goal); };
    unsigned best=64;
    for(unsigned i=0;i<65;++i) if(legal(i) && scores[i]>maximum) { maximum=scores[i];best=i; }
    policy_loss::Categorical<float> distribution{best,maximum};
    float sum=0;
    for(unsigned i=0;i<65;++i) if(legal(i)) sum+=(probability[i]=distribution.add(i,scores[i]));
    if(learning) {
        float draw=std::uniform_real_distribution<float>(0,sum)(random);
        for(unsigned i=0;i<65;++i) if(legal(i) && probability[i]>0) { draw-=probability[i];if(draw<=0) { best=i;break; } }
    }
    logp-=distribution.loss(scores[best]);return best;
}
}
float typed_clock_period(float theta) { return typed_clock_min+(typed_clock_max-typed_clock_min)*typed_sigmoid(theta); }
float typed_clock_gate(float phase) {
    const float q=.5f*(1.f+std::cos(2.f*std::numbers::pi_v<float>*phase));
    return typed_clock_leak+(1.f-typed_clock_leak)*q*q;
}
float typed_clock_gate_derivative(float phase) {
    const float angle=2.f*std::numbers::pi_v<float>*phase,q=.5f*(1.f+std::cos(angle));
    return -2.f*std::numbers::pi_v<float>*(1.f-typed_clock_leak)*q*std::sin(angle);
}
float typed_clock_phase_derivative(float theta) {
    const float s=typed_sigmoid(theta),tau=typed_clock_period(theta);
    return -(typed_clock_max-typed_clock_min)*s*(1.f-s)/(tau*tau);
}
namespace {
void initialize_graph_weights(const TypedGraph &graph,std::span<float> weights,std::uint32_t seed,TypedActivation dense_activation) {
    if(static_cast<unsigned>(dense_activation)>static_cast<unsigned>(TypedActivation::Mixed)) throw std::invalid_argument("Invalid typed dense activation mode");
    if(weights.size()!=2*graph.parameters) throw std::invalid_argument("Typed weight size mismatch");
    std::mt19937 random(seed);
    for(unsigned mi=0;mi<graph.matrix_count;++mi) {
        const auto &m=graph.matrices[mi];
        for(unsigned row=0;row<m.rows;++row) {
            const bool real=m.kind==TypedMatrixKind::Real || (m.kind==TypedMatrixKind::Lstm && row<3*typed_width);
            const auto group=m.kind==TypedMatrixKind::Mixed?typed_dense_activation(row,m.rows,dense_activation):TypedActivation::Linear;
            const float gain=group==TypedActivation::CReLU?1.41421356f:group==TypedActivation::SplitSiLU?1.3f:
                group==TypedActivation::Cardioid?1.2f:group==TypedActivation::Linear?.7f:1.f;
            std::normal_distribution<float> normal(0,gain*std::sqrt((real?1.f:.5f)/m.columns));
            for(unsigned col=0;col<m.columns;++col) set(weights,m.weights+row*(m.columns+1)+col,{normal(random),normal(random)});
            Z bias{};
            if(m.kind==TypedMatrixKind::Lstm) {
                if(row<typed_width) bias.real(-1.f);
                else if(row<2*typed_width) {
                    const float time=2.f*std::pow(4.f,static_cast<float>(row-typed_width)/(typed_width-1));
                    const float f=std::exp(-1.f/time);bias.real(std::log(f/(1.f-f)));
                }
            }
            if(m.kind==TypedMatrixKind::Real) {
                const float scale=row<4?.01f:.05f;
                for(unsigned col=0;col<m.columns;++col) set(weights,m.weights+row*(m.columns+1)+col,
                    pair(weights,m.weights+row*(m.columns+1)+col)*scale);
                if(row>=4 && row<4+typed_requests)
                    bias.real(std::log(.025f/.975f)+.01f*normal(random));
            }
            set(weights,m.weights+row*(m.columns+1)+m.columns,bias);
        }
    }
    const auto theta=[](float period) { const float q=(period-typed_clock_min)/(typed_clock_max-typed_clock_min);return std::log(q/(1.f-q)); };
    if(graph.clock_count) set(weights,graph.clock_weights,{theta(4.f),theta(16.f)});
}

} // namespace
void initialize_typed_weights(std::span<float> weights,std::uint32_t seed,TypedActivation dense_activation) {
    initialize_graph_weights(typed_graph,weights,seed,dense_activation);
}
void initialize_reduced_typed_weights(std::span<float> weights,std::uint32_t seed,std::uint32_t mask,bool direct_lstm_output,bool lstm_only) {
    if(lstm_only) {
        if(mask) throw std::invalid_argument("LSTM-only graphs have no dense activation mask");
        initialize_graph_weights(lstm_only_typed_graph,weights,seed,TypedActivation::Mixed);
        std::vector<float> original(TypedDirectReducedLayout::real_parameters);
        initialize_reduced_typed_weights(original,seed,31,true);
        const auto &to=lstm_only_typed_graph.matrices[0],&from=direct_reduced_typed_graph.matrices[1];
        for(unsigned row=0;row<to.rows;++row) {
            std::copy_n(original.begin()+2*(from.weights+row*(from.columns+1)+from.columns-typed_width),
                2*(typed_width+1),weights.begin()+2*(to.weights+row*(to.columns+1)+to.columns-typed_width));
        }
        for(unsigned i=1;i<3;++i) {
            const auto &a=lstm_only_typed_graph.matrices[i],&b=direct_reduced_typed_graph.matrices[i+1];
            std::copy_n(original.begin()+2*b.weights,2*a.rows*(a.columns+1),weights.begin()+2*a.weights);
        }
        return;
    }
    (void)typed_masked_activation_group(0,768,mask);
    if(!direct_lstm_output) {initialize_graph_weights(reduced_typed_graph,weights,seed,TypedActivation::Mixed);return;}
    if(weights.size()!=TypedDirectReducedLayout::real_parameters) throw std::invalid_argument("Direct reduced weight size mismatch");
    // Retained matrices, including the heads, exactly match the sandwich
    // initializer. Removing a random draw must not change head coefficients.
    std::vector<float> sandwich(TypedReducedLayout::real_parameters);
    initialize_graph_weights(reduced_typed_graph,sandwich,seed,TypedActivation::Mixed);
    for(unsigned target=0;target<direct_reduced_typed_graph.matrix_count;++target) {
        const auto &to=direct_reduced_typed_graph.matrices[target];
        const auto &from=reduced_typed_graph.matrices[target<2?target:target+1];
        std::copy_n(sandwich.begin()+2*from.weights,2*to.rows*(to.columns+1),weights.begin()+2*to.weights);
    }
}
namespace {
bool valid_graph_weights(std::span<const float> weights,const TypedGraph &graph) {
    if(weights.size()!=2*graph.parameters) return false;
    for(unsigned mi=0;mi<graph.matrix_count;++mi) {const auto &m=graph.matrices[mi];
        for(unsigned row=0;row<m.rows;++row) for(unsigned col=0;col<=m.columns;++col) for(unsigned part=0;part<2;++part) {
            const float x=weights[2*(m.weights+row*(m.columns+1)+col)+part];
            const bool raw_core_bias=(m.kind==TypedMatrixKind::Mixed || m.kind==TypedMatrixKind::Lstm) && col==m.columns;
            if(!std::isfinite(x) || (!raw_core_bias && std::abs(x)>8)) return false;
        }
    }return true;
}
}
bool valid_reduced_typed_weights(std::span<const float> weights,bool direct_lstm_output,bool lstm_only) {
    return valid_graph_weights(weights,reduced_graph(direct_lstm_output,lstm_only));
}
void initialize_typed_lab_weights(std::span<float> weights,std::uint32_t seed,const TypedGraph &graph) {
    validate_typed_lab_graph(graph);initialize_graph_weights(graph,weights,seed,TypedActivation::Mixed);
}
bool valid_typed_lab_weights(std::span<const float> weights,const TypedGraph &graph) {
    validate_typed_lab_graph(graph);return valid_graph_weights(weights,graph);
}

namespace {
AutonomousOutput graph_reference(const TypedGraph &graph,std::span<const float> weights,const AutonomousInput &input,std::span<Z> nodes_out,TypedClockMode clock_mode,TypedActivation dense_activation,std::uint32_t activation_mask,TypedInputView input_view=TypedInputView::Full,const TypedActivationDistribution *dense_distribution=nullptr,const TypedDenseDistributions *dense_distributions=nullptr) {
    if(static_cast<unsigned>(dense_activation)>static_cast<unsigned>(TypedActivation::Mixed)) throw std::invalid_argument("Invalid typed dense activation mode");
    validate_typed_activation_distribution(graph,activation_mask,dense_distribution);
    if(dense_distributions)validate_typed_dense_distributions(graph,*dense_distributions);
    if(weights.size()!=2*graph.parameters) throw std::invalid_argument("Typed reference weights mismatch");
    if(!std::ranges::all_of(input.memory,[](float x){return std::isfinite(x);}))
        throw std::invalid_argument("Nonfinite typed recurrent input");
    if(!nodes_out.empty() && nodes_out.size()!=graph.nodes) throw std::invalid_argument("Typed reference node capture size mismatch");
    std::vector<Z> nodes(graph.nodes);
    encode_typed_observation(input.observation,std::span(nodes).first(typed_input_columns));
    apply_typed_input_view(std::span(nodes).first(typed_input_columns),input_view);
    const auto dense=[&](unsigned index) {
        const auto &m=graph.matrices[index];
        for(unsigned r=0;r<m.rows;++r) {
            const bool real=m.kind==TypedMatrixKind::Real || (m.kind==TypedMatrixKind::Lstm && r<3*typed_width);
            Z sum=pair(weights,m.weights+r*(m.columns+1)+m.columns);
            if(real) sum.imag(0);
            for(unsigned c=0;c<m.columns;++c) {
                const Z w=pair(weights,m.weights+r*(m.columns+1)+c),x=nodes[m.input+c];
                sum+=real?Z{std::real(std::conj(w)*x),0}:w*x;
            }
            nodes[m.pre+r]=sum;
            nodes[m.output+r]=m.kind==TypedMatrixKind::Mixed?
                typed_activate(sum,dense_distributions?(*dense_distributions)[index]->activation(r):dense_distribution?dense_distribution->activation(r):
                    (activation_mask?typed_masked_activation_group(r,m.rows,activation_mask):typed_dense_activation(r,m.rows,dense_activation))):sum;
        }
    };
    AutonomousOutput result{};result.typed_clocked=true;
    const Z theta=graph.clock_count?pair(weights,graph.clock_weights):Z{};
    for(unsigned j=0;j<graph.stage_count;++j) {
        const auto &s=graph.stages[j];
        if(s.dense_matrix!=~0U) dense(s.dense_matrix);
        std::copy_n(nodes.begin()+s.source,s.input_width,nodes.begin()+s.input);
        for(unsigned i=0;i<typed_width;++i) nodes[s.input+s.input_width+i]=pair(input.memory,j*typed_width+i);
        dense(s.matrix);
        float k=1;
        if(j && graph.clock_count) {
            const bool fixed=clock_mode==TypedClockMode::EveryDecision;
            const float t=j==1?theta.real():theta.imag(),period=fixed?1.f:typed_clock_period(t);
            float phase=input.memory[4*typed_state_cells+j-1];
            if(!fixed) {phase+=1.f/period;phase-=std::floor(phase);}
            nodes[s.clock]={phase,fixed?1.f:typed_clock_gate(phase)};k=nodes[s.clock].imag();
            result.memory[4*typed_state_cells+j-1]=phase;
            result.clock_periods[j-1]=period;result.clock_openness[j-1]=k;
        }
        for(unsigned i=0;i<typed_width;++i) {
            const auto gate=[](float x){return typed_sigmoid(x);};
            const float ig=gate(nodes[s.gates+i].real()),fg=gate(nodes[s.gates+typed_width+i].real());
            const float og=gate(nodes[s.gates+2*typed_width+i].real());
            const auto expose=[](Z x){return typed_activate(x,TypedActivation::RadialTanh);};
            const Z candidate=expose(nodes[s.gates+3*typed_width+i]);
            const Z oldc=pair(input.memory,typed_state_cells+j*typed_width+i),oldh=pair(input.memory,j*typed_width+i);
            const Z ch=fg*oldc+ig*candidate,hh=og*expose(ch);
            nodes[s.cell_candidate+i]=ch;nodes[s.hidden_candidate+i]=hh;
            nodes[s.cell+i]=k*ch+(1-k)*oldc;nodes[s.hidden+i]=k*hh+(1-k)*oldh;
            set(result.memory,j*typed_width+i,nodes[s.hidden+i]);
            set(result.memory,typed_state_cells+j*typed_width+i,nodes[s.cell+i]);
        }
    }
    if(graph.has_final_dense) dense(graph.final_dense_matrix);
    dense(graph.head_matrix);dense(graph.pointer_matrix);
    const auto heads=graph.matrices[graph.head_matrix].output,query=graph.matrices[graph.pointer_matrix].output;
    result.heads[0]={nodes[heads].real(),nodes[heads+1].real()};result.heads[1]={nodes[heads+2].real(),nodes[heads+3].real()};
    for(unsigned i=0;i<typed_requests;++i) {
        result.request_logits[i]=nodes[heads+4+i].real();
        if(i<autonomous_triggers) result.heads[2+autonomous_weapons+i]={result.request_logits[i],0};
    }
    result.heads.back()={nodes[heads+typed_head_rows-1].real(),0};
    const float scale=1.f/std::sqrt(static_cast<float>(typed_object_columns));
    for(unsigned h=0;h<2;++h) for(unsigned row=0;row<=64;++row) {
        float score=0;
        if(row==64) score=nodes[query+h*(typed_object_columns+1)+typed_object_columns].real();
        else if(!typed_pointer_eligible(input.observation,row,h!=0)) score=-1.e30f;
        else for(unsigned c=0;c<typed_object_columns;++c)
            score+=std::real(std::conj(nodes[query+h*(typed_object_columns+1)+c])*
                            nodes[typed_self_columns+row*typed_object_columns+c])*scale;
        (h?result.goal_logits:result.focus_logits)[row]=score;
    }
    if(!finite_typed_output(result)) throw std::runtime_error("Nonfinite typed reference output");
    if(!nodes_out.empty()) std::copy(nodes.begin(),nodes.end(),nodes_out.begin());
    return result;
}

} // namespace
AutonomousOutput typed_reference(std::span<const float> weights,const AutonomousInput &input,std::span<Z> nodes,TypedClockMode clock_mode,TypedActivation dense_activation) {
    return graph_reference(typed_graph,weights,input,nodes,clock_mode,dense_activation,0);
}
AutonomousOutput reduced_typed_reference(std::span<const float> weights,const AutonomousInput &input,std::uint32_t mask,std::span<Z> nodes,bool direct_lstm_output,bool lstm_only,TypedInputView input_view,const TypedActivationDistribution *dense_distribution) {
    if(lstm_only) {if(mask) throw std::invalid_argument("LSTM-only graphs have no dense activation mask");}
    else (void)typed_masked_activation_group(0,768,mask);
    return graph_reference(reduced_graph(direct_lstm_output,lstm_only),weights,input,nodes,TypedClockMode::EveryDecision,TypedActivation::Mixed,mask,input_view,dense_distribution);
}
AutonomousOutput typed_lab_reference(std::span<const float> weights,const AutonomousInput &input,const TypedGraph &graph,
        const TypedDenseDistributions &distributions,std::span<Z> nodes,TypedInputView input_view) {
    validate_typed_lab_graph(graph);
    return graph_reference(graph,weights,input,nodes,TypedClockMode::EveryDecision,TypedActivation::Mixed,0,input_view,nullptr,&distributions);
}

void validate_typed_control_options(const TypedControlOptions &options,bool typed_clocked) {
    if(!std::isfinite(options.body_idle_radius)||options.body_idle_radius<0.f||options.body_idle_radius>4.f)
        throw std::invalid_argument("Typed body idle radius must be finite and within 0..4 latent units");
    if(options.body_idle_radius>0.f&&!typed_clocked)
        throw std::invalid_argument("Nonzero body idle radius requires the Typed Clocked family");
}
Z decode_typed_body_move(Z latent,const TypedControlOptions &options) {
    validate_typed_control_options(options);
    if(!std::isfinite(latent.real())||!std::isfinite(latent.imag()))throw std::invalid_argument("Nonfinite typed body latent");
    if(options.body_idle_radius==0.f) {
        const float length=std::abs(latent);
        if(std::isfinite(length)) return length>1.e-8f?latent*(std::tanh(length)/length):latent;
    }
    const double radius=std::hypot(double(latent.real()),double(latent.imag()));
    if(radius<=double(options.body_idle_radius))return {};
    const double scale=std::tanh(radius-double(options.body_idle_radius))/radius;
    return {float(double(latent.real())*scale),float(double(latent.imag())*scale)};
}
Z encode_typed_body_move(Z physical,const TypedControlOptions &options) {
    validate_typed_control_options(options);
    if(!std::isfinite(physical.real())||!std::isfinite(physical.imag()))throw std::invalid_argument("Nonfinite typed physical move");
    if(options.body_idle_radius==0.f) {
        const float length=std::abs(physical);
        if(std::isfinite(length)) {
            const float scale=length>1.e-8f?std::atanh(std::min(.98f,length))/length:1.f;
            return {physical.real()*scale,physical.imag()*scale};
        }
    }
    const double length=std::hypot(double(physical.real()),double(physical.imag()));
    if(length==0.)return {};
    double radius=double(options.body_idle_radius)+std::atanh(std::min(double(.98f),length));
    const auto at=[&](double r){return Z{float(double(physical.real())*(r/length)),float(double(physical.imag())*(r/length))};};
    Z result=at(radius);
    // FP32 rounding of a tiny nonzero inverse may land on the closed idle
    // boundary. Choose the next representable outside radius, rather than
    // silently labeling a nonzero command as idle. Quantization is reported.
    for(unsigned retry=0;std::hypot(double(result.real()),double(result.imag()))<=double(options.body_idle_radius)&&retry<8;++retry) {
        radius=std::nextafter(float(radius),std::numeric_limits<float>::infinity());result=at(radius);
    }
    if(std::hypot(double(result.real()),double(result.imag()))<=double(options.body_idle_radius))
        throw std::runtime_error("Cannot represent typed nonzero movement outside idle boundary");
    return result;
}
AutonomousBehavior retarget_typed_body_behavior(const AutonomousBehavior &source,const TypedControlOptions &from,const TypedControlOptions &to) {
    validate_typed_control_options(from);validate_typed_control_options(to);
    auto result=source;if(from.body_idle_radius==to.body_idle_radius)return result;
    const auto body=encode_typed_body_move(decode_typed_body_move({source.controls[2],source.controls[3]},from),to);
    result.controls[2]=body.real();result.controls[3]=body.imag();return result;
}
void typed_teaching_behavior(const AutonomousObservation &o,const AutonomousAction &action,bool choose_goal,AutonomousBehavior &b,const TypedControlOptions &options) {
    const float rate=o.self[AutoLookRateLimit];
    if(!std::isfinite(rate) || !std::isfinite(action.look.real()) || !std::isfinite(action.look.imag()))
        throw std::invalid_argument("Nonfinite typed teaching look");
    const auto body=encode_typed_body_move(action.move,options);
    b={};
    if(rate>0) {
        b.controls[0]=std::atanh(std::clamp(action.look.real()/rate,-.98f,.98f));
        b.controls[1]=std::atanh(std::clamp(action.look.imag()/rate,-.98f,.98f));
    }
    b.controls[2]=body.real();b.controls[3]=body.imag();
    b.semantic_requests=typed_action_requests(action)&typed_request_mask(o);
    b.triggers=b.semantic_requests&((1U<<autonomous_triggers)-1);b.weapon=0;
    b.focus=typed_pointer_or_none(o,action.focus_index,false);
    b.goal=typed_pointer_or_none(o,action.goal_index,true);b.goal_active=choose_goal;
}
AutonomousAction sample_typed_action(const AutonomousObservation &o,const AutonomousOutput &out,bool learning,
                                    bool choose_goal,unsigned retained,std::mt19937 &random,AutonomousBehavior &b,const TypedControlOptions &options) {
    validate_typed_control_options(options);
    if(!finite_typed_output(out) || !std::isfinite(o.self[AutoLookRateLimit]))
        throw std::invalid_argument("Nonfinite typed sampling input");
    b={};
    AutonomousAction action;std::normal_distribution<float> noise(0,.35f);
    const std::array means{out.heads[0].real(),out.heads[0].imag(),out.heads[1].real(),out.heads[1].imag()};
    for(unsigned i=0;i<4;++i) {
        b.controls[i]=means[i]+(learning?noise(random):0.f);
        const float error=(b.controls[i]-means[i])/.35f;
        b.log_probability+=-.5f*error*error-std::log(.35f*std::sqrt(2.f*std::numbers::pi_v<float>));
    }
    const float rate=std::max(0.f,o.self[AutoLookRateLimit]);
    action.look={rate*std::tanh(b.controls[0]),rate*std::tanh(b.controls[1])};
    action.move=decode_typed_body_move({b.controls[2],b.controls[3]},options);
    const auto mask=typed_request_mask(o);std::uniform_real_distribution<float> uniform(0,1);
    for(unsigned i=0;i<typed_requests;++i) if(mask&(1U<<i)) {
        const float p=std::clamp(typed_sigmoid(out.request_logits[i]),1.e-6f,1.f-1.e-6f);
        const bool selected=learning?uniform(random)<p:out.request_logits[i]>0;
        if(selected) action.semantic_requests|=1U<<i;
        b.log_probability+=std::log(selected?p:1.f-p);
    }
    action.triggers=action.semantic_requests&((1U<<autonomous_triggers)-1);
    b.semantic_requests=action.semantic_requests;b.triggers=action.triggers;b.weapon=0;
    b.focus=action.focus_index=pointer(o,out.focus_logits,false,learning,random,b.log_probability);
    b.goal_active=choose_goal;
    b.goal=action.goal_index=choose_goal?pointer(o,out.goal_logits,true,learning,random,b.log_probability):typed_pointer_or_none(o,retained,true);
    b.value=out.heads.back().real();return action;
}
} // namespace curved::combat_ai
