#pragma once
// Offline tool diagnostics only. Counterfactual observations are never commands
// or native combat trials. No parameters, encoders or activation rules change.
#include "ai/typed_activation_dataset.hpp"
#include "ai/typed_activation_lab.hpp"
#include "ai/typed_io.hpp"
#include "ai/typed_policy.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>
namespace curved::combat_ai {
namespace activation_metrics {
using Json=nlohmann::json;
using Z=std::complex<float>;
using Vector=std::vector<double>;
using Matrix=std::vector<Vector>;
inline void require_finite_json(const Json &value) {
    if(value.is_number_float() && !std::isfinite(value.get<double>())) throw std::runtime_error("Nonfinite activation probe metric");
    if(value.is_structured()) for(const auto &child:value) require_finite_json(child);
}
inline double dot(const Vector &a,const Vector &b) {
    double sum=0;for(unsigned i=0;i<a.size();++i) sum+=a[i]*b[i];return sum;
}
inline Vector solve(const Matrix &a,const Vector &y) {
    const unsigned n=static_cast<unsigned>(y.size());Matrix l(n,Vector(n));
    for(unsigned i=0;i<n;++i) for(unsigned j=0;j<=i;++j) {
        double q=a[i][j];for(unsigned k=0;k<j;++k) q-=l[i][k]*l[j][k];
        if(i==j) {if(!(q>0) || !std::isfinite(q)) throw std::runtime_error("Probe ridge kernel is not positive definite");l[i][j]=std::sqrt(q);}
        else l[i][j]=q/l[j][j];
    }
    Vector z(n),x(n);
    for(unsigned i=0;i<n;++i) {double q=y[i];for(unsigned j=0;j<i;++j) q-=l[i][j]*z[j];z[i]=q/l[i][i];}
    for(unsigned back=n;back-->0;) {double q=z[back];for(unsigned j=back+1;j<n;++j) q-=l[j][back]*x[j];x[back]=q/l[back][back];}
    return x;
}
inline Vector flatten(std::span<const Z> values) {
    Vector v;v.reserve(2*values.size());for(auto z:values) {v.push_back(z.real());v.push_back(z.imag());}return v;
}
inline unsigned field(std::string_view name) {
    const auto &schema=typed_feature_schema();const auto found=std::ranges::find(schema,std::string(name),&TypedFeature::name);
    if(found==schema.end()) throw std::logic_error("Missing controlled-probe input field");return static_cast<unsigned>(found-schema.begin());
}
struct Frame {
    std::array<Vector,3> representation;
    AutonomousOutput output{};
    std::vector<Z> nodes;
    std::vector<Z> encoder_input;
};
struct Example {
    std::array<Vector,3> representation;
    Vector raw;
    std::array<double,2> target{};
    bool train=false;
};
inline Frame evaluate(std::span<const float> weights,std::uint32_t mask,const AutonomousInput &input,bool direct_lstm_output=false,bool lstm_only=false,TypedInputView input_view=TypedInputView::Full,
        const TypedActivationDistribution *dense_distribution=nullptr) {
    const auto &g=reduced_graph(direct_lstm_output,lstm_only);
    Frame frame;frame.nodes.resize(g.nodes);
    frame.encoder_input.resize(typed_input_columns);encode_typed_observation(input.observation,frame.encoder_input);
    frame.output=reduced_typed_reference(weights,input,mask,frame.nodes,direct_lstm_output,lstm_only,input_view,dense_distribution);
    for(auto z:frame.nodes) if(!std::isfinite(z.real()) || !std::isfinite(z.imag())) throw std::runtime_error("Nonfinite reduced diagnostic node");
    for(auto z:frame.output.heads) if(!std::isfinite(z.real()) || !std::isfinite(z.imag())) throw std::runtime_error("Nonfinite reduced diagnostic output");
    for(float x:frame.output.memory) if(!std::isfinite(x)) throw std::runtime_error("Nonfinite reduced diagnostic memory");
    if(!lstm_only) frame.representation[0]=flatten(std::span(frame.nodes).subspan(g.matrices[0].output,g.matrices[0].rows));
    frame.representation[1]=flatten(std::span(frame.nodes).subspan(g.stages[0].hidden,typed_width));
    if(g.has_final_dense) frame.representation[2]=flatten(std::span(frame.nodes).subspan(g.matrices[g.final_dense_matrix].output,g.matrices[g.final_dense_matrix].rows));
    return frame;
}
inline Json decode(std::span<const Example> examples,unsigned dimensions,bool circular,bool signed_score=false) {
    Json layers=Json::object();constexpr std::array names{"raw_control","dense1","lstm_hidden","dense2"};
    for(unsigned layer=0;layer<names.size();++layer) {
        const auto feature=[&](const Example &e)->const Vector& {return layer==0?e.raw:e.representation[layer-1];};
        if(feature(examples.front()).empty()) continue;
        std::vector<const Example*> train,test;for(const auto &e:examples) (e.train?train:test).push_back(&e);
        const unsigned n=static_cast<unsigned>(train.size()),d=static_cast<unsigned>(feature(*train.front()).size());
        Vector mean(d);for(const auto *e:train) for(unsigned k=0;k<d;++k) mean[k]+=feature(*e)[k]/n;
        Matrix centered(n,Vector(d));for(unsigned i=0;i<n;++i) for(unsigned k=0;k<d;++k) centered[i][k]=feature(*train[i])[k]-mean[k];
        Matrix kernel(n,Vector(n));double trace=0;
        for(unsigned i=0;i<n;++i) for(unsigned j=0;j<n;++j) {kernel[i][j]=dot(centered[i],centered[j]);if(i==j) trace+=kernel[i][j]/n;}
        const double penalty=std::max(1e-12,1e-4*trace);for(unsigned i=0;i<n;++i) kernel[i][i]+=penalty;
        Matrix weights(dimensions,Vector(d));Vector target_mean(dimensions);Json axes=Json::array();
        Matrix predictions(test.size(),Vector(dimensions));
        for(unsigned axis=0;axis<dimensions;++axis) {
            for(const auto *e:train) target_mean[axis]+=e->target[axis]/n;
            Vector y(n);for(unsigned i=0;i<n;++i) y[i]=train[i]->target[axis]-target_mean[axis];
            const auto alpha=solve(kernel,y);
            for(unsigned k=0;k<d;++k) for(unsigned i=0;i<n;++i) weights[axis][k]+=alpha[i]*centered[i][k];
            Json splits=Json::object();
            for(unsigned split=0;split<2;++split) {
                const auto &set=split==0?train:test;double error=0,variance=0,ym=0;unsigned correct=0;
                for(const auto *e:set) ym+=e->target[axis]/set.size();
                for(unsigned i=0;i<set.size();++i) {
                    const auto &x=feature(*set[i]);double p=target_mean[axis];for(unsigned k=0;k<d;++k) p+=weights[axis][k]*(x[k]-mean[k]);
                    const double target=set[i]->target[axis];error+=(p-target)*(p-target);variance+=(target-ym)*(target-ym);correct+=p*target>0;
                    if(split==1) predictions[i][axis]=p;
                }
                splits[split==0?"train":"held_out"]={{"count",set.size()},{"rmse",std::sqrt(error/set.size())},{"r2",variance>1e-20?Json(1-error/variance):Json(nullptr)},
                    {"sign_accuracy",signed_score?Json(double(correct)/set.size()):Json(nullptr)}};
            }
            splits["weight_norm"]=std::sqrt(dot(weights[axis],weights[axis]));axes.push_back(std::move(splits));
        }
        Json result={{"feature_count",d},{"train_count",train.size()},{"held_out_count",test.size()},{"ridge_fraction",1e-4},{"ridge_penalty",penalty},
            {"train_feature_mean_norm",std::sqrt(dot(mean,mean))},{"train_centered_spread_norm_rms",std::sqrt(trace)},{"axes",std::move(axes)}};
        if(circular) {
            double angular=0,squared=0,magnitude_sum=0,minimum_magnitude=1e300;unsigned defined=0,low_magnitude=0;
            constexpr double undefined_threshold=1e-6,low_threshold=.1;
            for(unsigned i=0;i<test.size();++i) {
                const double magnitude=std::hypot(predictions[i][0],predictions[i][1]);
                magnitude_sum+=magnitude;minimum_magnitude=std::min(minimum_magnitude,magnitude);low_magnitude+=magnitude<low_threshold;
                if(magnitude<undefined_threshold) continue;
                ++defined;
                const double predicted=std::atan2(predictions[i][1],predictions[i][0]),actual=std::atan2(test[i]->target[1],test[i]->target[0]);
                const double error=std::abs(std::remainder(predicted-actual,2*std::numbers::pi));angular+=error;squared+=error*error;
            }
            result["decoded_direction"]={{"undefined_magnitude_threshold",undefined_threshold},{"low_magnitude_threshold",low_threshold},
                {"defined_count",defined},{"undefined_count",test.size()-defined},{"low_magnitude_count",low_magnitude},
                {"mean_magnitude",magnitude_sum/test.size()},{"minimum_magnitude",minimum_magnitude}};
            result["held_out_circular_mean_abs_radians"]=defined?Json(angular/defined):Json(nullptr);
            result["held_out_circular_rmse_radians"]=defined?Json(std::sqrt(squared/defined)):Json(nullptr);
            result["circular_angle_denominator"]=defined;
        }
        layers[names[layer]]=std::move(result);
    }
    return layers;
}
inline Example example(Frame &&frame,Vector raw,std::array<double,2> target,bool train) {
    return {std::move(frame.representation),std::move(raw),target,train};
}
inline Json statistics(const std::vector<Frame> &frames,std::uint32_t mask,bool direct_lstm_output=false,bool lstm_only=false,
        const TypedActivationDistribution *dense_distribution=nullptr) {
    Json result;const auto config=lstm_only?TypedActivationLabConfig{}:typed_activation_lab_config(mask,direct_lstm_output);const auto &graph=reduced_graph(direct_lstm_output,lstm_only);
    validate_typed_activation_distribution(graph,mask,dense_distribution);
    result["source"]="unaltered_native_dataset_observations_zero_incoming_memory";
    result["dense_activation_counts"]=config.dense_neuron_counts;
    if(lstm_only)result["dense_activation_counts"]=Json::array();else if(direct_lstm_output) result["dense_activation_counts"].erase(1);
    if(dense_distribution) {
        result["dense_activation_counts"]=Json::array({dense_distribution->counts()});
        result["dense_activation_exclusive_ends"]=Json::array({dense_distribution->end_rows()});
        result["dense_activation_count_order"]=typed_activation_lab_names;
        result["dense_row_assignment"]="canonical-contiguous-explicit-counts-v1";
    }
    Json layers=Json::object();constexpr std::array names{"dense1","lstm_hidden","dense2"};
    for(unsigned layer=0;layer<3;++layer) {
        const unsigned count=static_cast<unsigned>(frames.front().representation[layer].size());Vector mean(count);
        if(!count) continue;
        double energy=0,maximum=0;std::uint64_t zeros=0,negative=0;
        for(const auto &frame:frames) for(unsigned i=0;i<count;++i) {const double x=frame.representation[layer][i];mean[i]+=x/frames.size();energy+=x*x;maximum=std::max(maximum,std::abs(x));zeros+=x==0;negative+=x<0;}
        double spread=0;for(const auto &frame:frames) for(unsigned i=0;i<count;++i) {const double delta=frame.representation[layer][i]-mean[i];spread+=delta*delta/frames.size();}
        layers[names[layer]]={{"complex_units",count/2},{"magnitude_rms",std::sqrt(2*energy/(frames.size()*count))},{"vector_norm_rms",std::sqrt(energy/frames.size())},
            {"mean_feature_baseline_norm",std::sqrt(dot(mean,mean))},{"centered_spread_norm_rms",std::sqrt(spread)},{"component_abs_max",maximum},
            {"exact_zero_component_fraction",double(zeros)/(frames.size()*count)},{"negative_component_fraction",double(negative)/(frames.size()*count)}};
    }
    result["representations"]=std::move(layers);Json groups=Json::array();
    for(unsigned layer=0;layer<(lstm_only?0U:direct_lstm_output?1U:2U);++layer) {
        const auto &matrix=graph.matrices[layer==0?0:graph.final_dense_matrix];Json values=Json::object();
        double total_energy=0;for(const auto &frame:frames) for(unsigned row=0;row<matrix.rows;++row) {
            const auto z=frame.nodes[matrix.output+row];total_energy+=double(z.real())*z.real()+double(z.imag())*z.imag();
        }
        for(unsigned group=0;group<5;++group) {
            double energy=0,maxmag=0;std::uint64_t count=0,zero_units=0,saturated=0;
            for(const auto &frame:frames) for(unsigned row=0;row<matrix.rows;++row) if((dense_distribution?dense_distribution->activation(row):typed_masked_activation_group(row,matrix.rows,mask))==typed_activation_lab_order[group]) {
                const auto z=frame.nodes[matrix.output+row];const double magnitude=std::hypot(double(z.real()),double(z.imag()));energy+=magnitude*magnitude;maxmag=std::max(maxmag,magnitude);++count;zero_units+=z==Z{};
                if(group==0) saturated+=std::abs(frame.nodes[matrix.pre+row])>=3;
            }
            values[typed_activation_lab_names[group]]={{"sampled_units",count},{"magnitude_rms",count?Json(std::sqrt(energy/count)):Json(nullptr)},
                {"magnitude_max",maxmag},{"zero_unit_fraction",count?Json(double(zero_units)/count):Json(nullptr)},
                {"total_squarednorm_fraction",total_energy>0?Json(energy/total_energy):Json(nullptr)},
                {"radial_pre_radius_ge3_fraction",group==0 && count?Json(double(saturated)/count):Json(nullptr)}};
        }
        groups.push_back(std::move(values));
    }
    result["dense_groups"]=std::move(groups);Json gates=Json::object();constexpr std::array gate_names{"input","forget","output"};const auto &stage=graph.stages[0];
    for(unsigned gate=0;gate<3;++gate) {
        double mean=0,maxlogit=0;std::uint64_t low=0,high=0,positive_rounded=0;
        for(const auto &frame:frames) for(unsigned row=0;row<typed_width;++row) {const float logit=frame.nodes[stage.gates+gate*typed_width+row].real(),value=typed_sigmoid(logit);mean+=value;maxlogit=std::max(maxlogit,double(std::abs(logit)));low+=value<.01f;high+=value>.99f;positive_rounded+=value==1.f;}
        const double count=double(frames.size())*typed_width;gates[gate_names[gate]]={{"mean",mean/count},{"below_0_01_fraction",low/count},{"above_0_99_fraction",high/count},{"rounded_exactly_one_fraction",positive_rounded/count},{"maximum_abs_logit",maxlogit}};
    }
    double hidden=0,cell=0;for(const auto &frame:frames) for(unsigned row=0;row<typed_width;++row) {
        const auto h=frame.nodes[stage.hidden+row],c=frame.nodes[stage.cell+row];
        hidden+=double(h.real())*h.real()+double(h.imag())*h.imag();cell+=double(c.real())*c.real()+double(c.imag())*c.imag();
    }
    result["lstm"]={{"gates",std::move(gates)},{"hidden_norm_rms",std::sqrt(hidden/frames.size())},{"cell_norm_rms",std::sqrt(cell/frames.size())}};
    return result;
}
} // namespace activation_metrics

inline nlohmann::json typed_activation_probe_metrics(std::span<const float> weights,std::uint32_t mask,
        std::span<const activation_dataset::Record> records,unsigned sample_count=16,bool direct_lstm_output=false,bool lstm_only=false,TypedInputView input_view=TypedInputView::Full,
        const TypedActivationDistribution *dense_distribution=nullptr) {
    using namespace activation_metrics;
    if(records.size()!=activation_dataset::episodes*activation_dataset::decisions || (sample_count!=8 && sample_count!=16 && sample_count!=32))
        throw std::invalid_argument("Activation probes require640 native records and8/16/32 total controlled examples");
    if(!valid_reduced_typed_weights(weights,direct_lstm_output,lstm_only)) throw std::invalid_argument("Invalid reduced diagnostic weights");
    if(lstm_only){if(mask)throw std::invalid_argument("LSTM-only probes have no dense activation mask");}else typed_activation_lab_config(mask,direct_lstm_output);
    validate_typed_activation_distribution(reduced_graph(direct_lstm_output,lstm_only),mask,dense_distribution);
    const auto evaluate=[&](std::span<const float> w,std::uint32_t m,const AutonomousInput &input) {return activation_metrics::evaluate(w,m,input,direct_lstm_output,lstm_only,input_view,dense_distribution);};
    const unsigned pitch_field=field("self.pitch"),health_field=field("self.health"),grounded_field=field("self.grounded"),yaw_field=field("self.yaw");
    Json report={{"schema",2},{"protocol_id","counterfactual-factorial-controls-v2"},{"mask",mask},{"probe_source","counterfactual_features_based_on_native_observations_not_native_combat"},
        {"sample_count_total",sample_count},{"train_count",sample_count/2},{"held_out_count",sample_count/2},
        {"ridge_policy","train-only centering; fixed1e-4 mean training centered kernel diagonal; numerical floor1e-12"},
        {"memory_policy","zero incoming for static probes; actual recurrent memory carried for temporal probes"},
        {"nonfinite_policy","throw on any nonfinite node/output/memory; no score substitution"}};
    report["input_view"]=typed_input_view_name(input_view);
    if(dense_distribution) {
        report["dense_activation_counts"]=Json::array({dense_distribution->counts()});
        report["dense_activation_exclusive_ends"]=Json::array({dense_distribution->end_rows()});
        report["dense_activation_count_order"]=typed_activation_lab_names;
        report["dense_row_assignment"]="canonical-contiguous-explicit-counts-v1";
    }
    report["raw_control_scope"]="unaltered encoder control; hidden representations use selected input view, including deliberately removed cues";
    std::vector<Frame> native;std::vector<Example> phase,pool,flag,phase_control,pool_control,flag_control;
    std::array<std::vector<Example>,4> delayed,reset_delayed,shuffled_delayed;
    // Fixed, independent within-split derangements. A cue never crosses the
    // train/held-out boundary, and masks cannot change the probe assignment.
    std::array<std::vector<unsigned>,2> cue_permutations;
    for(unsigned split=0;split<2;++split) {
        auto &permutation=cue_permutations[split];const unsigned n=sample_count/2;permutation.resize(n);
        for(unsigned i=0;i<n;++i) permutation[i]=i;
        std::mt19937 random(710231U+split*983U);
        bool deranged=false;
        for(unsigned attempt=0;attempt<64 && !deranged;++attempt) {
            for(unsigned i=n;i>1;--i) std::swap(permutation[i-1],permutation[random()%i]);
            deranged=true;for(unsigned i=0;i<n;++i) deranged&=permutation[i]!=i;
        }
        if(!deranged) for(unsigned i=0;i<n;++i) permutation[i]=(i+1)%n;
    }
    constexpr std::array<unsigned,4> delays{1,4,8,16};double raw_pitch_error=0,raw_capacity_error=0,raw_fullness_error=0,raw_flag_error=0;
    Json bases=Json::array(),pool_bases=Json::array();std::uint64_t reference_calls=0;
    for(unsigned i=0;i<sample_count;++i) {
        const bool training=i%2==0;const unsigned nuisance_count=std::min(4U,sample_count/4);
        const unsigned nuisance=(i/2)%nuisance_count,episode=training?nuisance:4+nuisance,decision=0;
        const auto &record=records[episode*activation_dataset::decisions+decision];bases.push_back({{"episode",episode},{"decision",decision},{"seed",record.seed},{"split",training?"train":"held_out"}});
        auto input=std::make_unique<AutonomousInput>();input->observation=record.observation;input->model=record.role;
        native.push_back(evaluate(weights,mask,*input));++reference_calls;
        const double theta=-1.2+2.4*(i+.5)/sample_count;
        input->observation.self[AutoPitch]=static_cast<float>(theta);
        auto phase_frame=evaluate(weights,mask,*input);++reference_calls;
        const auto z=phase_frame.encoder_input[pitch_field];raw_pitch_error=std::max(raw_pitch_error,std::abs(std::remainder(std::arg(z)-theta,2*std::numbers::pi)));
        const std::array<double,2> target{std::cos(theta),std::sin(theta)};
        phase.push_back(example(Frame(phase_frame),{z.real(),z.imag()},target,training));
        input->memory=phase_frame.output.memory;input->observation.self[AutoPitch]=0;
        auto reset_input=std::make_unique<AutonomousInput>(*input);reset_input->memory={};
        const auto reset_frame=evaluate(weights,mask,*reset_input);++reference_calls;
        const auto neutral_pitch=reset_frame.encoder_input[pitch_field];
        phase_control.push_back(example(Frame(reset_frame),{neutral_pitch.real(),neutral_pitch.imag()},target,training));
        const auto same_present=[&](const Frame &frame) {
            if(!std::ranges::equal(std::span(frame.nodes).first(typed_input_columns),std::span(reset_frame.nodes).first(typed_input_columns)))
                throw std::runtime_error("Temporal control changed the final present observation");
        };
        for(unsigned delay=1;delay<=16;++delay) {
            auto frame=evaluate(weights,mask,*input);++reference_calls;input->memory=frame.output.memory;
            for(unsigned at=0;at<delays.size();++at) if(delay==delays[at]) {
                same_present(frame);const auto raw=frame.encoder_input[pitch_field];
                delayed[at].push_back(example(std::move(frame),{raw.real(),raw.imag()},target,training));
                reset_delayed[at].push_back(example(Frame(reset_frame),{raw.real(),raw.imag()},target,training));break;
            }
        }
        input->memory={};input->observation=record.observation;
        const unsigned split=training?0:1,cue_index=2*cue_permutations[split][i/2]+(training?0:1);
        input->observation.self[AutoPitch]=static_cast<float>(-1.2+2.4*(cue_index+.5)/sample_count);
        const auto shuffled_cue=evaluate(weights,mask,*input);++reference_calls;input->memory=shuffled_cue.output.memory;
        input->observation.self[AutoPitch]=0;
        for(unsigned delay=1;delay<=16;++delay) {
            auto frame=evaluate(weights,mask,*input);++reference_calls;input->memory=frame.output.memory;
            for(unsigned at=0;at<delays.size();++at) if(delay==delays[at]) {
                same_present(frame);const auto raw=frame.encoder_input[pitch_field];
                shuffled_delayed[at].push_back(example(std::move(frame),{raw.real(),raw.imag()},target,training));break;
            }
        }
        input->memory={};input->observation=record.observation;
        // Each nuisance background receives the complete2x2 factor grid.
        // Assigning capacity by j%levels while background uses j%nuisances
        // would confound capacity with episode identity even at larger N.
        const unsigned j=i/2,pool_nuisance=j/4,pool_episode=training?pool_nuisance:4+pool_nuisance;
        input->observation=records[pool_episode*activation_dataset::decisions].observation;
        const double capacity=j%2?200.:50.,fullness=(j/2)%2?.9:.15;
        pool_bases.push_back({{"episode",pool_episode},{"decision",0},{"split",training?"train":"held_out"},{"capacity",capacity},{"fullness",fullness}});
        input->observation.self[AutoMaxHealth]=static_cast<float>(capacity);input->observation.self[AutoHealth]=static_cast<float>(capacity*fullness);
        auto pool_frame=evaluate(weights,mask,*input);++reference_calls;const auto health=pool_frame.encoder_input[health_field];const double radius=.5*std::asinh(capacity/100.);
        const auto measured_fullness=typed_feature_phase(TypedFeatureKind::Pool,health)/std::numbers::pi;
        raw_capacity_error=std::max(raw_capacity_error,std::abs(double(std::abs(health))-radius));raw_fullness_error=std::max(raw_fullness_error,std::abs(measured_fullness-fullness));
        pool.push_back(example(std::move(pool_frame),{double(std::abs(health)),measured_fullness},{radius,fullness},training));
        input->observation=records[pool_episode*activation_dataset::decisions].observation;input->observation.self[AutoMaxHealth]=100;input->observation.self[AutoHealth]=50;
        auto pool_neutral=evaluate(weights,mask,*input);++reference_calls;const auto neutral_health=pool_neutral.encoder_input[health_field];
        pool_control.push_back(example(std::move(pool_neutral),{double(std::abs(neutral_health)),typed_feature_phase(TypedFeatureKind::Pool,neutral_health)/std::numbers::pi},{radius,fullness},training));
        input->observation=record.observation;const double sign=(i/(2*nuisance_count))%2?1:-1;input->observation.self[AutoGrounded]=sign>0?1.f:0.f;
        auto flag_frame=evaluate(weights,mask,*input);++reference_calls;const auto value=flag_frame.encoder_input[grounded_field];raw_flag_error=std::max(raw_flag_error,std::abs(value.real()-sign));
        flag.push_back(example(std::move(flag_frame),{value.real(),value.imag()},{sign,0},training));
        input->observation.self[AutoGrounded]=0;auto flag_neutral=evaluate(weights,mask,*input);++reference_calls;
        const auto neutral_flag=flag_neutral.encoder_input[grounded_field];
        flag_control.push_back(example(std::move(flag_neutral),{neutral_flag.real(),neutral_flag.imag()},{sign,0},training));
    }
    report["nuisance_bases"]=std::move(bases);report["native_zero_memory_statistics"]=statistics(native,mask,direct_lstm_output,lstm_only,dense_distribution);
    report["encoder_controls"]={{"phase_max_angle_error_radians",raw_pitch_error},{"pool_max_radius_error",raw_capacity_error},{"pool_max_fullness_error",raw_fullness_error},{"signed_flag_max_error",raw_flag_error},
        {"passed",raw_pitch_error<1e-5 && raw_capacity_error<1e-5 && raw_fullness_error<1e-5 && raw_flag_error==0},
        {"pool_raw_decoder_features","known encoding inverse: magnitude and angle/pi; not an extra network input"}};
    report["phase_pitch"]={{"legal_range",{-1.2,1.2}},{"targets",{"cos_pitch","sin_pitch"}},{"split","interleaved pitch values; distinct train/held-out native episode nuisance bases"},
        {"decoders",decode(phase,2,true)},{"phase_removed_nuisance_control",decode(phase_control,2,true)}};
    report["factorized_health_pool"]={{"targets",{"capacity_asinh_radius","fullness_fraction"}},{"design","Cartesian capacity/fullness grid, same factors tested across distinct held-out episode bases"},
        {"nuisance_bases",pool_bases},{"nuisance_episodes_per_split",sample_count/8},{"complete_factor_grid_per_background",true},
        {"decoders",decode(pool,2,false)},{"factors_removed_nuisance_control",decode(pool_control,2,false)}};
    report["signed_grounded_flag"]={{"targets",{"false_minus_one_true_plus_one"}},{"decoders",decode(flag,1,false,true)},
        {"flag_removed_nuisance_control",decode(flag_control,1,false,true)}};
    report["exposure_caveats"]={"Examples share at most four native episodes per split and are not independent native trials.",
        "Pool factors use a complete2x2 grid on each of1/2/4 distinct nuisance episodes per split; factor-removed controls retain those backgrounds.",
        "Interleaved phase values test interpolation; pool values recur across splits, so these are nuisance-transfer tests, not unseen-capacity extrapolation.",
        "A defined constant mean direction is not information retention: inspect component R2, errors, predicted magnitudes and no-cue/reset/shuffled controls together."};
    Json recall=Json::array();for(unsigned at=0;at<delays.size();++at) recall.push_back({{"neutral_decisions",delays[at]},
        {"cue","counterfactual own pitch phase once"},{"neutral","own pitch zero; other nuisance features unchanged; recurrent output memory carried"},
        {"present_observation_identical_across_controls",true},{"decoders",decode(delayed[at],2,true)},
        {"reset_state_no_memory_control",decode(reset_delayed[at],2,true)},
        {"shuffled_cue_history_control",decode(shuffled_delayed[at],2,true)}});
    report["temporal_phase_recall"]=std::move(recall);
    report["temporal_shuffled_cue_permutations"]={{"train",cue_permutations[0]},{"held_out",cue_permutations[1]},
        {"targets","original unshuffled cue; distinct fixed within-split derangements; no cue crosses the split"},
        {"caveat","small finite permutations can retain accidental decodability; compare controls and sample counts rather than require a particular chance score"}};
    auto local=std::make_unique<AutonomousInput>();local->observation=records.front().observation;local->model=records.front().role;
    Json response=Json::object();
    for(unsigned axis=0;axis<2;++axis) {
        auto low=std::make_unique<AutonomousInput>(*local),high=std::make_unique<AutonomousInput>(*local);
        constexpr float delta=.02f;
        if(axis==1) {low->observation.self[AutoPitch]-=delta;high->observation.self[AutoPitch]+=delta;}
        else {low->observation.self[AutoYaw]-=delta;high->observation.self[AutoYaw]+=delta;}
        const auto a=evaluate(weights,mask,*low),b=evaluate(weights,mask,*high);reference_calls+=2;
        const float av=axis?a.output.heads[0].imag():a.output.heads[0].real(),bv=axis?b.output.heads[0].imag():b.output.heads[0].real();
        const double rate=std::max(0.f,local->observation.self[AutoLookRateLimit]);
        response[axis?"own_pitch":"own_yaw"]={{"counterfactual_delta_radians",2*delta},{"requested_rate_low",rate*std::tanh(av)},{"requested_rate_high",rate*std::tanh(bv)},
            {"requested_rate_difference",rate*(std::tanh(bv)-std::tanh(av))},{"latent_difference",bv-av},{"source","same zero memory; own pose feature counterfactual, no native target/body simulation"}};
    }
    local->observation.self[AutoYaw]=std::numbers::pi_v<float>-.0001f;const auto wrap_low=evaluate(weights,mask,*local);
    local->observation.self[AutoYaw]=-std::numbers::pi_v<float>+.0001f;const auto wrap_high=evaluate(weights,mask,*local);reference_calls+=2;
    Json wrap=Json::object();wrap["epsilon_radians"]=.0001;wrap["raw_yaw_complex_distance"]=std::abs(wrap_low.encoder_input[yaw_field]-wrap_high.encoder_input[yaw_field]);
    for(unsigned layer=0;layer<(direct_lstm_output?2U:3U);++layer) {if(wrap_low.representation[layer].empty())continue;double distance=0;for(unsigned i=0;i<wrap_low.representation[layer].size();++i) {const double d=wrap_low.representation[layer][i]-wrap_high.representation[layer][i];distance+=d*d;}wrap[std::array{"dense1","lstm_hidden","dense2"}[layer]]=std::sqrt(distance);}
    wrap["output_look_latent_distance"]=std::abs(wrap_low.output.heads[0]-wrap_high.output.heads[0]);report["phase_wrap_continuity"]=std::move(wrap);
    report["local_output_responses"]=std::move(response);report["cpu_reference_calls"]=reference_calls;report["native_combat_outcome_measured"]=false;
    require_finite_json(report);
    return report;
}
} // namespace curved::combat_ai

