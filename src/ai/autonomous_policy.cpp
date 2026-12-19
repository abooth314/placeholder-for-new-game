#include "ai/autonomous_policy.hpp"
#include "ai/policy_loss.hpp"
#include "ai/autonomous_graph.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace curved::combat_ai {
namespace {
using Z = std::complex<float>;
float sigmoid(float x) { return 1.f / (1.f + std::exp(-std::clamp(x, -40.f, 40.f))); }
float norm_input(float x) { return std::isfinite(x) ? .5f * std::asinh(x) : 0.f; }
Z activate(Z z, unsigned kind) {
    if (kind == autonomous_graph::Tanh) return {std::tanh(z.real()), std::tanh(z.imag())};
    if (kind == autonomous_graph::RadialGate) return std::polar(sigmoid(z.real()), .25f * std::tanh(z.imag()));
    return z;
}
Z pair(std::span<const float> values, unsigned i) { return {values[2*i], values[2*i+1]}; }
float uniform(std::mt19937 &random) { return (static_cast<double>(random()) + .5) / 4294967296.; }
unsigned categorical(std::span<const float> scores, std::span<const bool> legal, bool learning,
                     std::mt19937 &random, float &logp) {
    float max = -std::numeric_limits<float>::infinity();
    unsigned best = 0;
    for (unsigned i=0;i<scores.size();++i)
        if (legal[i] && std::isfinite(scores[i]) && scores[i] > max) { max=scores[i]; best=i; }
    if (!std::isfinite(max)) return best;
    policy_loss::Categorical<float> distribution{best,max};
    float sum=0;
    for (unsigned i=0;i<scores.size();++i) if (legal[i]) sum += distribution.add(i,scores[i]);
    if (learning) {
        float draw=uniform(random)*sum;
        for (unsigned i=0;i<scores.size();++i) if (legal[i]) {
            draw -= std::exp(scores[i]-max);
            if (draw<=0) { best=i; break; }
        }
    }
    logp -= distribution.loss(scores[best]);
    return best;
}
}
void initialize_autonomous_weights(std::span<float> weights, std::uint32_t seed) {
    if (weights.size()!=2*AutonomousLayout::parameters) throw std::invalid_argument("Invalid autonomous weights");
    std::mt19937 random(seed);
    for (const auto &layer: autonomous_graph::layers) {
        std::normal_distribution<float> normal(0.f, std::sqrt(.5f/layer.columns));
        for (unsigned row=0;row<layer.rows;++row)
            for (unsigned col=0;col<=layer.columns;++col) {
                const unsigned at=2*(layer.weights+row*(layer.columns+1)+col);
                weights[at]=col==layer.columns?0.f:normal(random);
                weights[at+1]=col==layer.columns?0.f:normal(random);
            }
    }
    // Forget gates initialize a range of retention times; both blocks still
    // execute on every decision and every coefficient remains trainable.
    for (const auto [offset,cells,inputs,low,high]: std::array{
            std::tuple{AutonomousLayout::fast_offset,384U,768U,2.f,16.f},
            std::tuple{AutonomousLayout::slow_offset,256U,1024U,16.f,160.f}})
        for (unsigned row=0;row<cells;++row) {
            const float time=low*std::pow(high/low,static_cast<float>(row)/std::max(1U,cells-1));
            const float f=std::exp(-1.f/time);
            weights[2*(offset+(cells+row)*(inputs+1)+inputs)]=std::log(f/(1-f));
        }
    // Neutral physical controls at initialization, independent of the random
    // perception/recurrent features. No target, direction, or aim solution is
    // encoded here. The actor-critic can train every coefficient normally.
    std::fill_n(weights.begin()+2*AutonomousLayout::head_offset,
                2*2*(AutonomousLayout::fast+1),0.f);
    std::uniform_real_distribution<float> phase(-3.14159265358979323846f,3.14159265358979323846f);
    for(unsigned i=0;i<autonomous_triggers;++i) {
        const auto first=2*(AutonomousLayout::head_offset+(2+autonomous_weapons+i)*(AutonomousLayout::fast+1));
        std::fill_n(weights.begin()+first,2*(AutonomousLayout::fast+1),0.f);
        const auto bias=std::polar(std::sqrt(autonomous_trigger_initial_squared),phase(random));
        const unsigned at=2*(AutonomousLayout::head_offset+(2+autonomous_weapons+i)*(AutonomousLayout::fast+1)+AutonomousLayout::fast);
        weights[at]=bias.real();weights[at+1]=bias.imag();
    }
}

float autonomous_trigger_probability(std::complex<float> output) {
    return std::clamp(sigmoid(autonomous_trigger_slope*(std::norm(output)-autonomous_trigger_threshold_squared)),1e-6f,1-1e-6f);
}

AutonomousAction sample_autonomous_action(const AutonomousObservation &obs, const AutonomousOutput &out,
                                         bool learning, bool choose_goal, unsigned retained_goal,
                                         std::mt19937 &random, AutonomousBehavior &behavior) {
    AutonomousAction action;
    behavior={};
    constexpr float deviation=.35f, pi=3.14159265358979323846f;
    std::normal_distribution<float> normal(0.f,deviation);
    for (unsigned i=0;i<4;++i) {
        const auto head=out.heads[i/2];
        const float mean=i%2?head.imag():head.real();
        const float latent=std::isfinite(mean)?mean+(learning?normal(random):0.f):0.f;
        behavior.controls[i]=latent;
        const float d=(latent-mean)/deviation;
        behavior.log_probability += -.5f*d*d-std::log(deviation*std::sqrt(2*pi));
    }
    action.look={std::tanh(behavior.controls[0]),std::tanh(behavior.controls[1])};
    action.move={std::tanh(behavior.controls[2]),std::tanh(behavior.controls[3])};
    action.look *= std::max(0.f,obs.self[AutoLookRateLimit])/std::max(1.f,std::abs(action.look));
    action.move /= std::max(1.f,std::abs(action.move));
    std::array<float,autonomous_weapons> scores;
    std::array<bool,autonomous_weapons> legal{};
    for (unsigned i=0;i<scores.size();++i) { scores[i]=out.heads[2+i].real(); legal[i]=(obs.weapon_mask&(1U<<i))!=0; }
    if (!obs.weapon_mask) legal[0]=true;
    behavior.weapon=action.weapon=categorical(scores,legal,learning,random,behavior.log_probability);
    for (unsigned i=0;i<autonomous_triggers;++i) if (obs.trigger_mask&(1U<<i)) {
        const float p=autonomous_trigger_probability(out.heads[2+autonomous_weapons+i]);
        const bool selected=learning?uniform(random)<p:std::norm(out.heads[2+autonomous_weapons+i])>autonomous_trigger_threshold_squared;
        if (selected) action.triggers|=1U<<i;
        behavior.log_probability += std::log(selected?p:1-p);
    }
    behavior.triggers=action.triggers;
    std::array<bool,autonomous_objects+1> pointer_legal{};
    pointer_legal.back()=true;
    for (unsigned i=0;i<autonomous_objects;++i)
        pointer_legal[i]=obs.objects[i][AutoPresent]>0 && obs.objects[i][AutoFocusEligible]>0;
    behavior.focus=action.focus_index=categorical(out.focus_logits,pointer_legal,learning,random,behavior.log_probability);
    behavior.goal_active=choose_goal;
    if (choose_goal) {
        for (unsigned i=0;i<autonomous_objects;++i)
            pointer_legal[i]=obs.objects[i][AutoPresent]>0 && obs.objects[i][AutoGoalEligible]>0;
        behavior.goal=categorical(out.goal_logits,pointer_legal,learning,random,behavior.log_probability);
    } else behavior.goal=retained_goal;
    action.goal_index=behavior.goal;
    behavior.value=out.heads.back().real();
    return action;
}

AutonomousOutput autonomous_reference(std::span<const float> weights, const AutonomousInput &input) {
    using namespace autonomous_graph;
    if (weights.size()!=2*L::parameters) throw std::invalid_argument("Invalid autonomous reference weights");
    std::vector<Z> nodes(Nodes);
    for (unsigned i=0;i<128;++i) nodes[RawSelf+i]={norm_input(input.observation.self[2*i]),norm_input(input.observation.self[2*i+1])};
    const auto dense=[&](unsigned which) {
        const auto &l=layers[which];
        for (unsigned r=0;r<l.rows;++r) {
            Z value=pair(weights,l.weights+r*(l.columns+1)+l.columns);
            for (unsigned c=0;c<l.columns;++c) value+=pair(weights,l.weights+r*(l.columns+1)+c)*nodes[l.input+c];
            nodes[l.output+r]=activate(value,l.activation);
        }
    };
    const auto object=[&](unsigned row,unsigned col) {
        const auto &values=input.observation.objects[row];
        return Z{norm_input(values[2*col]),norm_input(values[2*col+1])};
    };
    dense(0); dense(1);
    for (unsigned h=0;h<4;++h) {
        std::array<float,64> logits{};
        float maximum=-1e30f;
        for (unsigned r=0;r<64;++r) {
            if (input.observation.objects[r][AutoPresent]<=0) { logits[r]=-1e30f; continue; }
            for (unsigned c=0;c<32;++c) logits[r]+=(std::conj(nodes[Query+h*32+c])*object(r,c)).real()/std::sqrt(32.f);
            maximum=std::max(maximum,logits[r]);
        }
        float sum=0;
        for (unsigned r=0;r<64;++r) if (input.observation.objects[r][AutoPresent]>0) sum+=(logits[r]=std::exp(logits[r]-maximum));
        for (unsigned r=0;r<64;++r) if (input.observation.objects[r][AutoPresent]>0 && sum>0)
            for (unsigned c=0;c<32;++c) nodes[Pool+h*32+c]+=logits[r]/sum*object(r,c);
        dense(2+h);
    }
    std::copy_n(nodes.begin()+Read,384,nodes.begin()+Observation);
    std::copy_n(nodes.begin()+Self,128,nodes.begin()+Observation+384);
    dense(6); dense(7);
    std::copy_n(nodes.begin()+Encoded,384,nodes.begin()+FastInput);
    for (unsigned i=0;i<384;++i) nodes[FastInput+384+i]=pair(input.memory,i);
    const auto lstm=[&](unsigned cells,unsigned gate,unsigned cell,unsigned hidden,unsigned memory) {
        for (unsigned i=0;i<cells;++i) {
            const auto in=activate(nodes[gate+i],RadialGate), forget=activate(nodes[gate+cells+i],RadialGate);
            const auto candidate=activate(nodes[gate+2*cells+i],Tanh), out=activate(nodes[gate+3*cells+i],RadialGate);
            nodes[cell+i]=forget*pair(input.memory,autonomous_memory+memory+i)+in*candidate;
            nodes[hidden+i]=out*activate(nodes[cell+i],Tanh);
        }
    };
    dense(8); lstm(384,FastGate,FastCell,FastHidden,0);
    std::copy_n(nodes.begin()+Encoded,384,nodes.begin()+SlowInput);
    std::copy_n(nodes.begin()+FastHidden,384,nodes.begin()+SlowInput+384);
    for(unsigned i=0;i<256;++i) nodes[SlowInput+768+i]=pair(input.memory,384+i);
    dense(9); lstm(256,SlowGate,SlowCell,SlowHidden,384);
    std::copy_n(nodes.begin()+Encoded,384,nodes.begin()+Join);
    std::copy_n(nodes.begin()+FastHidden,384,nodes.begin()+Join+384);
    std::copy_n(nodes.begin()+SlowHidden,256,nodes.begin()+Join+768);
    dense(10); dense(11);
    for(unsigned i=0;i<1408;++i) nodes[Product+i]=nodes[Up+i]*nodes[Gate+i];
    dense(12);
    for(unsigned i=0;i<384;++i) nodes[Decision+i]=activate(nodes[Project+i]+nodes[Encoded+i],Tanh);
    dense(13); dense(14);
    AutonomousOutput result;
    std::copy_n(nodes.begin()+Heads,autonomous_head_rows,result.heads.begin());
    for (unsigned head=0;head<2;++head) {
        auto &scores=head?result.goal_logits:result.focus_logits;
        for (unsigned row=0;row<64;++row) {
            if(input.observation.objects[row][AutoPresent]<=0 || input.observation.objects[row][head?AutoGoalEligible:AutoFocusEligible]<=0) { scores[row]=-1e30f; continue; }
            for(unsigned c=0;c<32;++c) scores[row]+=(std::conj(nodes[Pointer+head*33+c])*object(row,c)).real()/std::sqrt(32.f);
        }
        scores.back()=nodes[Pointer+head*33+32].real();
    }
    for(unsigned i=0;i<autonomous_memory;++i) {
        const Z hidden=nodes[(i<384?FastHidden:SlowHidden)+(i<384?i:i-384)];
        const Z cell=nodes[(i<384?FastCell:SlowCell)+(i<384?i:i-384)];
        result.memory[2*i]=hidden.real(); result.memory[2*i+1]=hidden.imag();
        result.memory[2*(autonomous_memory+i)]=cell.real(); result.memory[2*(autonomous_memory+i)+1]=cell.imag();
    }
    return result;
}
} // namespace curved::combat_ai
