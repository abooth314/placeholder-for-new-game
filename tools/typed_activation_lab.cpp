#include "ai/typed_activation_lab.hpp"
#include "ai/typed_activation_dataset.hpp"
#include "ai/typed_policy.hpp"
#include "ai/policy_loss.hpp"
#include "app/typed_gpu.hpp"
#include "typed_activation_metrics.hpp"
#include "typed_activation_native.hpp"
#include "typed_readout_fit.hpp"
#include "typed_standardized_readout.hpp"
#include "typed_step_probe.hpp"
#include "typed_query_transfer.hpp"
#include "typed_lab_wait.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#endif

namespace ai=curved::combat_ai;
namespace data=ai::activation_dataset;
namespace fs=std::filesystem;
using J=nlohmann::json;
using Clock=std::chrono::steady_clock;
void require(bool value,const char *message){if(!value)throw std::runtime_error(message);}
// One invocation owns this polling utility; native policy evaluation retains
// its existing scheduler. This does not alter a process-wide timer setting.
thread_local curved::activation_lab::PollWait *gpu_poll_wait=nullptr;
template<class F> void wait_gpu(F poll){
    const auto deadline=Clock::now()+std::chrono::seconds(240);
    for(;;){const auto state=poll();if(state==ai::Poll::Ready)return;
        require(state==ai::Poll::Busy,"Activation lab GPU operation failed");
        require(Clock::now()<deadline,"Activation lab GPU operation timed out");
        if(gpu_poll_wait)gpu_poll_wait->pause();else std::this_thread::sleep_for(std::chrono::milliseconds(1));}
}
fs::path inside(const fs::path &base,const fs::path &path){
    const auto b=fs::weakly_canonical(base),p=fs::weakly_canonical(fs::absolute(path));const auto r=p.lexically_relative(b);
    require(!r.empty()&&!r.is_absolute()&&std::ranges::none_of(r,[](const auto &part){return part=="..";}),"Output must remain inside activation laboratory");return p;
}
void save(const fs::path &path,const J &j){fs::create_directories(path.parent_path());std::ofstream stream(path);stream<<j.dump(2)<<'\n';require(bool(stream),"Cannot write lab receipt");}
std::string hash(std::span<const float> w){std::ostringstream s;s<<std::hex<<std::setfill('0')<<std::setw(16)<<ai::hash_bytes(std::as_bytes(w));return s.str();}
bool constant_focus_query(std::span<const float> weights,const ai::TypedGraph &graph){
    return curved::activation_lab_native::constant_focus_query(weights,graph);
}
std::uint64_t peak_ram(){
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS p{};if(GetProcessMemoryInfo(GetCurrentProcess(),&p,sizeof(p)))return p.PeakWorkingSetSize;
#endif
    return 0;
}
J protocol_json(std::uint32_t seed,unsigned role,bool direct_lstm_output,bool save_weights,bool lstm_only=false){const auto p=ai::typed_activation_lab_protocol(seed,role,direct_lstm_output,lstm_only);
    J widths=J::array();for(auto width:p.dense_widths)if(width)widths.push_back(width);
    return {{"version",p.version},{"graph_id",p.graph_id},{"initialization",p.initialization},{"row_assignment",p.row_assignment},
        {"input_columns",p.input_columns},{"dense_widths",widths},{"lstm_cells",p.lstm_width},
        {"real_parameters_per_class",p.real_parameters},{"seed",p.seed},{"class_seed",p.class_seed},{"class",p.class_index},
        {"shared_subset_in_both_dense_layers",!direct_lstm_output},{"direct_lstm_output",direct_lstm_output},{"lstm_only",lstm_only},{"lstm_nonlinearities","sigmoid gates; radial tanh candidate and exposed cell"},
        {"clock_parameters",0},{"checkpoints_exported",save_weights?1:0},{"weight_format",save_weights?"tool-only raw FP32 with graph and hash in receipt":"none"}};
}
J config_json(const ai::TypedActivationLabConfig &c,bool direct_lstm_output=false,bool lstm_only=false){J names=J::array();for(unsigned k=0;k<5;++k)if(c.mask&(1U<<k))names.push_back(ai::typed_activation_lab_names[k]);
    J counts=c.dense_neuron_counts;if(lstm_only)counts=J::array();else if(direct_lstm_output)counts.erase(1);
    return {{"id",c.id},{"mask",c.mask},{"label",c.label},{"activations",names},{"dense_neuron_counts",counts},
        {"count_order",ai::typed_activation_lab_names}};
}
J fraction(std::uint64_t a,std::uint64_t b){return b?J(double(a)/b):J(nullptr);}
struct ChannelScore {
    std::uint64_t rows=0,active=0,correct=0,saturated=0;
    double latent_squared=0,physical_squared=0,physical_absolute=0,physical_bias=0;
    void observe(double prediction,double target,double physical,double expected){
        ++rows;latent_squared+=std::pow(prediction-target,2);physical_squared+=std::pow(physical-expected,2);
        physical_absolute+=std::abs(physical-expected);physical_bias+=physical-expected;saturated+=std::abs(prediction)>3;
        if(std::abs(target)>.01){++active;correct+=prediction*target>0;}
    }
    J json()const{return {{"rows",rows},{"latent_rmse",rows?J(std::sqrt(latent_squared/rows)):J(nullptr)},
        {"physical_rmse",rows?J(std::sqrt(physical_squared/rows)):J(nullptr)},
        {"physical_mae",rows?J(physical_absolute/rows):J(nullptr)},{"physical_bias",rows?J(physical_bias/rows):J(nullptr)},
        {"active_target_rows",active},{"direction_accuracy",fraction(correct,active)},{"latent_abs_above_3_fraction",fraction(saturated,rows)}};}
};
struct RequestScore {
    std::uint64_t rows=0,tp=0,fp=0,tn=0,fn=0;
    double bce=0,brier=0,positive_brier=0,negative_brier=0;
    void observe(double z,bool target){++rows;
        bce+=std::max(z,0.)-double(target)*z+std::log1p(std::exp(-std::abs(z)));
        const double e=std::pow(ai::policy_loss::binary_gradient(z,target),2);brier+=e;
        if(target){positive_brier+=e;if(z>0)++tp;else++fn;}else{negative_brier+=e;if(z>0)++fp;else++tn;}}
    J json()const{return {{"eligible",rows},{"positive_targets",tp+fn},{"negative_targets",fp+tn},{"predicted_positive",tp+fp},
        {"tp",tp},{"fp",fp},{"tn",tn},{"fn",fn},{"precision",fraction(tp,tp+fp)},{"recall",fraction(tp,tp+fn)},
        {"specificity",fraction(tn,tn+fp)},{"false_positive_rate",fraction(fp,fp+tn)},
        {"bce",rows?J(bce/rows):J(nullptr)},{"brier",rows?J(brier/rows):J(nullptr)},
        {"positive_brier",tp+fn?J(positive_brier/(tp+fn)):J(nullptr)},{"negative_brier",fp+tn?J(negative_brier/(fp+tn)):J(nullptr)}};}
};
struct Score {
    std::array<ChannelScore,4> channels{};std::array<RequestScore,ai::typed_requests> request_heads{};
    std::uint64_t rows=0,look_sign_correct=0,look_sign_count=0,request_eligible=0,request_positive=0,tp=0,fp=0,tn=0,fn=0,focus_rows=0,focus_correct=0,goal_rows=0,goal_correct=0;
    double look_latent=0,look_rate=0,movement=0,request_bce=0,request_brier=0,focus_ce=0,goal_ce=0;
    void observe(const data::Record &r,const ai::AutonomousOutput &o){
        ++rows;const auto &b=r.label;const std::array means{o.heads[0].real(),o.heads[0].imag(),o.heads[1].real(),o.heads[1].imag()};
        const auto squash_move=[](double x,double y){const double length=std::hypot(x,y),scale=length>1.e-8?std::tanh(length)/length:1.;return std::array{x*scale,y*scale};};
        const auto predicted_move=squash_move(means[2],means[3]),expected_move=squash_move(b.controls[2],b.controls[3]);
        for(unsigned k=0;k<4;++k){require(std::isfinite(means[k]),"Nonfinite action output");const double e=means[k]-b.controls[k];
            const double rate=std::max(0.f,r.observation.self[ai::AutoLookRateLimit]);
            channels[k].observe(means[k],b.controls[k],k<2?rate*std::tanh(means[k]):predicted_move[k-2],k<2?rate*std::tanh(b.controls[k]):expected_move[k-2]);
            if(k<2){look_latent+=e*e;const double rate=r.observation.self[ai::AutoLookRateLimit];look_rate+=std::pow(rate*(std::tanh(means[k])-std::tanh(b.controls[k])),2);
                if(std::abs(b.controls[k])>.01){++look_sign_count;look_sign_correct+=means[k]*b.controls[k]>0;}}
            else movement+=e*e;
        }
        const auto mask=ai::typed_request_mask(r.observation);
        for(unsigned k=0;k<ai::typed_requests;++k)if(mask&(1U<<k)){
            const double z=o.request_logits[k],target=(b.semantic_requests&(1U<<k))?1.:0.;
            require(std::isfinite(z),"Nonfinite request output");++request_eligible;request_positive+=target>0;
            request_heads[k].observe(z,target>0);
            request_bce+=(target>0?1.:.125)*(std::max(z,0.)-target*z+std::log1p(std::exp(-std::abs(z))));
            request_brier+=std::pow(ai::policy_loss::binary_gradient(z,target>0),2);
            const bool selected=z>0;if(target>0){tp+=selected;fn+=!selected;}else{fp+=selected;tn+=!selected;}
        }
        const auto pointer=[&](const auto &scores,unsigned target,bool goal){
            double maximum=-1.e30;unsigned best=64;
            for(unsigned i=0;i<65;++i){require(std::isfinite(scores[i]),"Nonfinite pointer output");if(scores[i]>maximum){maximum=scores[i];best=i;}}
            ai::policy_loss::Categorical<double> distribution{best,maximum};
            for(unsigned i=0;i<65;++i) if(i==64 || scores[i]!=-1.e30f) distribution.add(i,scores[i]);
            const double loss=distribution.loss(scores[target]);
            if(goal){++goal_rows;goal_correct+=best==target;goal_ce+=loss;}else{++focus_rows;focus_correct+=best==target;focus_ce+=loss;}
        };
        pointer(o.focus_logits,b.focus,false);if(b.goal_active)pointer(o.goal_logits,b.goal,true);
    }
    J json()const{const auto ratio=fraction;J control=J::object(),requests=J::array();
        constexpr std::array names{"yaw","pitch","move_forward","move_right"};
        for(unsigned k=0;k<4;++k){control[names[k]]=channels[k].json();control[names[k]]["physical_units"]=k<2?"radians_per_second":"unit_disc_component";}
        for(unsigned k=0;k<ai::typed_requests;++k){auto head=request_heads[k].json();head["request_index"]=k;requests.push_back(head);}
        return {{"rows",rows},{"control_heads",control},{"request_heads",requests},{"request_threshold","logit > 0; eligible requests only"},
            {"look_latent_rmse",rows?std::sqrt(look_latent/(2*rows)):0},{"look_rate_rmse_rad_s",rows?std::sqrt(look_rate/(2*rows)):0},
            {"look_direction_accuracy",ratio(look_sign_correct,look_sign_count)},{"look_direction_samples",look_sign_count},
            {"movement_latent_rmse",rows?std::sqrt(movement/(2*rows)):0},{"request_eligible",request_eligible},{"request_positives",request_positive},
            {"request_weighted_bce",request_eligible?request_bce/request_eligible:0},{"request_bce_weights",{{"positive",1.0},{"negative",0.125}}},{"request_brier",request_eligible?request_brier/request_eligible:0},
            {"requests",{{"tp",tp},{"fp",fp},{"tn",tn},{"fn",fn},{"precision",ratio(tp,tp+fp)},{"recall",ratio(tp,tp+fn)},{"false_positive_rate",ratio(fp,fp+tn)}}},
            {"focus_rows",focus_rows},{"focus_accuracy",ratio(focus_correct,focus_rows)},{"focus_cross_entropy",focus_rows?focus_ce/focus_rows:0},
            {"goal_rows",goal_rows},{"goal_accuracy",ratio(goal_correct,goal_rows)},{"goal_cross_entropy",goal_rows?goal_ce/goal_rows:0}};
    }
};
void infer(ai::Compute &gpu,std::span<const float> weights,std::uint64_t revision,std::span<const ai::AutonomousInput> inputs,std::span<ai::AutonomousOutput> outputs){
    require(gpu.submit_autonomous_weights_inference(weights,revision,inputs),"Raw class-bank inference rejected");wait_gpu([&]{return gpu.read_autonomous_inference(outputs);});
}
J fit_readout_heads(ai::Compute &gpu,std::span<float> weights,std::uint64_t revision,
                   std::span<const data::Record> primary,const std::vector<std::vector<data::Record>> &auxiliary,const ai::TypedGraph &graph,double feature_floor=.05,double readout_l2=.01,bool bounded_l2=false,bool all_offered=false,bool fit_bow_only=false,double negative_weight=.125,bool standardized_sidecar=false) {
    const auto &head=graph.matrices[graph.head_matrix];
    require((graph.stage_count==3||(!graph.has_final_dense&&graph.stage_count==1))&&head.columns==ai::typed_width,"Readout fit requires the full or direct single-LSTM graph");
    constexpr unsigned features=2*ai::typed_width;
    std::vector<unsigned> selected{0,1,4+ai::AutoPrimary,4+ai::AutoRelease};
    if(fit_bow_only)selected={4+ai::AutoPrimary,4+ai::AutoRelease};
    if(all_offered){selected.clear();for(unsigned row=0;row<ai::typed_head_rows-1;++row)selected.push_back(row);}
    struct Cached {std::vector<double> x;std::array<double,4> target;unsigned mask,requests;};
    std::vector<Cached> cached;
    std::vector<std::span<const data::Record>> pools{primary};for(const auto &extra:auxiliary)pools.push_back(extra);
    double feature_error=0;
    for(auto pool:pools) {
        std::array<ai::AutonomousInput,4> inputs;std::array<ai::AutonomousOutput,4> outputs;
        for(auto &input:inputs)input.model=pool.front().role;
        for(unsigned t=0;t<data::decisions;++t) {
            for(unsigned e=0;e<4;++e)inputs[e].observation=pool[e*data::decisions+t].observation;
            infer(gpu,weights,revision,inputs,outputs);
            std::vector<float> captured;
            if(graph.stage_count==3){captured.resize(4*features);wait_gpu([&]{return gpu.read_autonomous_readout_features(captured);});}
            for(unsigned e=0;e<4;++e) {
                const auto &r=pool[e*data::decisions+t];const auto &o=outputs[e];
                Cached row;row.x.resize(features+1);row.x[0]=1;for(unsigned j=0;j<features;++j)row.x[j+1]=captured.empty()?o.memory[j]:captured[e*features+j];
                row.target={r.label.controls[0],r.label.controls[1],r.label.controls[2],r.label.controls[3]};
                row.mask=ai::typed_request_mask(r.observation);row.requests=r.label.semantic_requests;
                for(unsigned h=0;h<selected.size();++h){const unsigned index=selected[h],start=2*(head.weights+index*(head.columns+1));double predicted=weights[start+features];
                    const double actual=index<4?(index%2?o.heads[index/2].imag():o.heads[index/2].real()):o.request_logits[index-4];
                    for(unsigned j=0;j<features;++j)predicted+=weights[start+j]*row.x[j+1];feature_error=std::max(feature_error,std::abs(predicted-actual));}
                cached.push_back(std::move(row));inputs[e].memory=o.memory;
            }
        }
    }
    require(feature_error<1e-4,"Cached outgoing memory does not reproduce direct real-head GPU outputs");
    std::vector<double> mean(features+1),scale(features+1,1),observed_standard_deviation;
    for(unsigned j=1;j<=features;++j){for(const auto &r:cached)mean[j]+=r.x[j];mean[j]/=cached.size();double variance=0;
        for(const auto &r:cached)variance+=(r.x[j]-mean[j])*(r.x[j]-mean[j]);const double sd=std::sqrt(variance/cached.size());observed_standard_deviation.push_back(sd);scale[j]=std::max(feature_floor,sd);}
    std::sort(observed_standard_deviation.begin(),observed_standard_deviation.end());
    for(auto &r:cached)for(unsigned j=1;j<=features;++j)r.x[j]=(r.x[j]-mean[j])/scale[j];
    const auto before_hash=hash(weights);std::vector<std::vector<float>> original(selected.size()),fitted(selected.size());J fits=J::array();
    J standardized{{"schema","typed-standardized-readout-v1"},{"source_weights_hash",before_hash},
        {"mean",std::vector<float>(mean.begin()+1,mean.end())},{"scale",std::vector<float>(scale.begin()+1,scale.end())},{"heads",J::array()},
        {"execution","GPU recurrent backbone, FP32 normalization and head coefficients, CPU double accumulation"},
        {"normalization_constants_trainable",false},{"held_out_labels_used",false}};
    for(unsigned h=0;h<selected.size();++h) {
        const bool logistic=selected[h]>=4;const unsigned request=logistic?selected[h]-4:0;
        std::vector<curved::readout_fit::Sample> samples;
        for(const auto &r:cached)if(!logistic||(r.mask&(1U<<request))){const double target=logistic?((r.requests&(1U<<request))?1.:0.):r.target[selected[h]];samples.push_back({r.x,target,logistic&&target==0?negative_weight:1.});}
        if(samples.empty()){fits.push_back({{"head_row",selected[h]},{"training_rows",0},{"skipped_unoffered",true},{"coefficients_unchanged",true}});continue;}
        std::cout<<"Fitting readout row"<<selected[h]<<" with"<<samples.size()<<" training rows\n"<<std::flush;
        const auto positives=std::count_if(samples.begin(),samples.end(),[](const auto &sample){return sample.target==1;});
        const bool constant_only=all_offered&&logistic&&(positives==0||positives==samples.size());
        curved::readout_fit::RawResult raw_fit;curved::readout_fit::ConstantResult constant;
        if(constant_only){constant=curved::readout_fit::fit_constant(samples);raw_fit.raw.assign(features+1,0);raw_fit.raw[0]=constant.intercept;
            raw_fit.standardized.coefficients=raw_fit.raw;raw_fit.standardized.loss=constant.loss;raw_fit.standardized.max_gradient=constant.projected_gradient;}
        else raw_fit=curved::readout_fit::fit_raw(samples,mean,scale,readout_l2,logistic,bounded_l2);
        const auto &fit=raw_fit.standardized;
        std::cout<<"Converged row"<<selected[h]<<" in"<<fit.iterations<<" iterations; max gradient"<<fit.max_gradient<<'\n'<<std::flush;
        const unsigned start=2*(head.weights+selected[h]*(head.columns+1));
        original[h]=std::vector<float>(weights.begin()+start,weights.begin()+start+features+1);fitted[h]=original[h];
        const double intercept=raw_fit.raw[0];
        if(!standardized_sidecar){for(unsigned j=1;j<=features;++j)fitted[h][j-1]=static_cast<float>(raw_fit.raw[j]);fitted[h][features]=static_cast<float>(intercept);}
        std::vector<float> stored(fit.coefficients.begin(),fit.coefficients.end());
        if(standardized_sidecar){require(std::ranges::all_of(stored,[](float value){return std::isfinite(value)&&std::abs(value)<=8;}),"Standardized learned readout exceeds coefficient bounds");
            standardized["heads"].push_back({{"head_row",selected[h]},{"coefficients",stored}});}
        if(standardized_sidecar)std::cout<<"Standardized readout row"<<selected[h]<<" stored coefficient max "<<std::abs(*std::max_element(stored.begin(),stored.end(),[](float a,float b){return std::abs(a)<std::abs(b);}))<<"; equivalent unfolded raw bias "<<intercept<<'\n';
        else std::cout<<"Raw readout row"<<selected[h]<<" bias "<<intercept<<", coefficient max "<<std::abs(*std::max_element(fitted[h].begin(),fitted[h].end(),[](float a,float b){return std::abs(a)<std::abs(b);}))<<'\n';
        double roundoff=0;
        for(const auto &sample:samples){double raw=standardized_sidecar?stored[0]:fitted[h][features];for(unsigned j=1;j<=features;++j){const double feature=sample.x[j]*scale[j]+mean[j];
                raw+=standardized_sidecar?stored[j]*(feature-float(mean[j]))/float(scale[j]):fitted[h][j-1]*feature;}
            roundoff=std::max(roundoff,std::abs(raw-curved::readout_fit::dot(sample.x,fit.coefficients)));}
        require(roundoff<1e-3,"FP32 readout conversion does not preserve fitted predictions");
        fits.push_back({{"head_row",selected[h]},{"objective",constant_only?"constant eligible label; intercept-only half-count prior":logistic?"eligible weighted BCE":"latent squared error"},
            {"negative_label_weight",logistic?J(negative_weight):J(nullptr)},
            {"constant_label_only",constant_only},{"positive_training_rows",logistic?J(positives):J(nullptr)},{"half_count_prior",constant_only?J(.5):J(nullptr)},
            {"selected_standardized_l2_penalty",constant_only?J(nullptr):J(raw_fit.penalty)},{"penalty_trials_l2_max_raw_coefficient",raw_fit.penalty_trials},
            {"training_rows",samples.size()},{"iterations",fit.iterations},{"penalized_loss",fit.loss},{"max_standardized_gradient",constant_only?J(nullptr):J(fit.max_gradient)},
            {"projected_intercept_gradient",constant_only?J(constant.projected_gradient):J(nullptr)},{"max_fp32_prediction_roundoff",roundoff}});
        std::copy(fitted[h].begin(),fitted[h].end(),weights.begin()+start);
    }
    for(unsigned h=0;h<selected.size();++h){const unsigned start=2*(head.weights+selected[h]*(head.columns+1));std::copy(original[h].begin(),original[h].end(),weights.begin()+start);}
    require(hash(weights)==before_hash,"Readout fit changed coefficients outside the fitted real heads");
    for(unsigned h=0;h<selected.size();++h){const unsigned start=2*(head.weights+selected[h]*(head.columns+1));std::copy(fitted[h].begin(),fitted[h].end(),weights.begin()+start);}
    require(graph.stage_count==3?ai::valid_model_weights(weights,ai::combat_model(ai::WeightSet::AutonomousTypedClocked)):ai::valid_reduced_typed_weights(weights,true),"Readout fit exceeds existing finite coefficient bounds");
    J summary{{"method","training-only convex regularized output-head fit on frozen own-recurrent GPU features"},
        {"gpu_gradient_updates",0},{"training_episode_count",4*pools.size()},{"training_rows",cached.size()},{"held_out_labels_used",false},
        {"all_other_coefficients_unchanged",true},{"selected_real_head_rows",selected},{"all_offered_heads",all_offered},{"bow_heads_only",fit_bow_only},{"negative_label_weight",negative_weight},{"standardized_l2_penalty",readout_l2},{"bound_adaptive_l2",bounded_l2},{"feature_standard_deviation_floor",feature_floor},
        {"raw_feature_standard_deviation",{{"minimum",observed_standard_deviation.front()},{"median",observed_standard_deviation[features/2]},{"maximum",observed_standard_deviation.back()},
            {"columns_below_floor",std::count_if(observed_standard_deviation.begin(),observed_standard_deviation.end(),[&](double x){return x<feature_floor;})}}},
        {"cached_features",features},{"max_cached_feature_gpu_head_error",feature_error},{"fits",fits}};
    if(standardized_sidecar){require(hash(weights)==before_hash,"Standardized sidecar rewrote the underlying GPU bank");
        summary["standardized_readout"]=standardized;summary["underlying_bank_all_bytes_unchanged"]=true;summary["extra_fixed_normalization_constants"]=2*features;
        summary["extra_learned_head_parameters"]=standardized["heads"].size()*(features+1);}
    return summary;
}
J fit_static_focus_query(std::span<float> weights,const ai::TypedGraph &graph,std::span<const data::Record> primary,
                         const std::vector<std::vector<data::Record>> &auxiliary,ai::TypedInputView view) {
    constexpr unsigned columns=2*ai::typed_object_columns,dimensions=columns+2;
    std::vector<curved::readout_fit::Sample> samples;const auto &schema=ai::typed_feature_schema();
    std::array<bool,ai::typed_object_columns> excluded{};
    for(unsigned c=0;c<excluded.size();++c){const auto &name=schema[ai::typed_self_columns+c].name;
        excluded[c]=name.find("current.focus")!=std::string::npos||name.find("current.goal")!=std::string::npos||name.find("identity")!=std::string::npos;}
    std::vector<std::span<const data::Record>> pools{primary};for(const auto &pool:auxiliary)pools.push_back(pool);
    for(auto pool:pools)for(const auto &record:pool.first(data::train_episodes*data::decisions)){
        ai::TypedPacket packet;ai::encode_typed_observation(record.observation,packet);ai::apply_typed_input_view(packet,view);
        for(unsigned object=0;object<=64;++object){if(object<64&&(record.observation.objects[object][ai::AutoPresent]<=0||record.observation.objects[object][ai::AutoFocusEligible]<=0))continue;
            curved::readout_fit::Sample sample;sample.x.assign(dimensions,0);sample.x[0]=1;
            if(object==64)sample.x.back()=1;
            else for(unsigned c=0;c<ai::typed_object_columns;++c)if(!excluded[c]){const auto z=packet[ai::typed_self_columns+object*ai::typed_object_columns+c];sample.x[1+2*c]=z.real();sample.x[2+2*c]=z.imag();}
            sample.target=object==record.label.focus?1:0;sample.weight=1;samples.push_back(std::move(sample));}
    }
    std::vector<double> mean(dimensions),scale(dimensions,1);
    for(unsigned j=1;j<dimensions;++j){for(const auto &s:samples)mean[j]+=s.x[j];mean[j]/=samples.size();double variance=0;
        for(const auto &s:samples)variance+=(s.x[j]-mean[j])*(s.x[j]-mean[j]);scale[j]=std::max(.05,std::sqrt(variance/samples.size()));}
    for(auto &s:samples)for(unsigned j=1;j<dimensions;++j)s.x[j]=(s.x[j]-mean[j])/scale[j];
    const auto fit=curved::readout_fit::fit_raw(samples,mean,scale,.01,true,false);
    std::vector<float> query(2*(ai::typed_object_columns+1));const double pointer_scale=1/std::sqrt(double(ai::typed_object_columns));
    for(unsigned c=0;c<ai::typed_object_columns;++c){query[2*c]=static_cast<float>(fit.raw[1+2*c]/pointer_scale);query[2*c+1]=static_cast<float>(fit.raw[2+2*c]/pointer_scale);}
    query[columns]=static_cast<float>(fit.raw.back());
    const float maximum=std::abs(*std::max_element(query.begin(),query.end(),[](float a,float b){return std::abs(a)<std::abs(b);}));
    const float temperature_scale=maximum>8?8/maximum:1;for(auto &value:query)value*=temperature_scale;
    double conversion_error=0;
    for(const auto &sample:samples){
        double actual=sample.x.back()*scale.back()+mean.back();actual*=query[columns];
        for(unsigned c=0;c<columns;++c)actual+=(sample.x[1+c]*scale[1+c]+mean[1+c])*query[c]*pointer_scale;
        const double expected=(curved::readout_fit::dot(sample.x,fit.standardized.coefficients)-fit.raw[0])*temperature_scale;
        conversion_error=std::max(conversion_error,std::abs(actual-expected));
        require(std::abs(actual-expected)<2e-5*(1+std::abs(expected)),"Static focus FP32 query conversion changed candidate scores");
    }
    const auto before=hash(weights);const auto &pointer=graph.matrices[graph.pointer_matrix];const unsigned start=2*pointer.weights,words=2*(ai::typed_object_columns+1)*(pointer.columns+1);
    std::vector<float> original(weights.begin()+start,weights.begin()+start+words);std::fill_n(weights.begin()+start,words,0);
    for(unsigned row=0;row<=ai::typed_object_columns;++row){const auto offset=2*(pointer.weights+row*(pointer.columns+1)+pointer.columns);weights[offset]=query[2*row];weights[offset+1]=query[2*row+1];}
    std::vector<float> fitted(weights.begin()+start,weights.begin()+start+words);std::copy(original.begin(),original.end(),weights.begin()+start);require(hash(weights)==before,"Static focus fit changed another parameter block");std::copy(fitted.begin(),fitted.end(),weights.begin()+start);
    require(graph.stage_count==3?ai::valid_model_weights(weights,ai::combat_model(ai::WeightSet::AutonomousTypedClocked)):ai::valid_reduced_typed_weights(weights,true),"Static focus query exceeds finite bounds");
    return {{"method","training-only shared linear candidate scorer, stored as a constant complex focus query"},{"training_candidate_rows",samples.size()},
        {"training_episode_count",4*pools.size()},{"held_out_labels_used",false},{"identity_and_current_selection_features_excluded",true},
        {"all_other_parameter_blocks_unchanged",true},{"focus_query_input_weights_zero",true},{"max_standardized_gradient",fit.standardized.max_gradient},
        {"standardized_l2_penalty",fit.penalty},{"max_fp32_candidate_score_conversion_error",conversion_error},
        {"positive_argmax_preserving_temperature_scale",temperature_scale},{"sampling_calibration_qualified",false},{"discarded_common_score_intercept",fit.raw[0]},
        {"constant_query_capsule",{{"schema","typed-constant-focus-query-v1"},{"biases",query},{"fnv1a64",hash(query)}}}};
}
J calibrate_bow_biases(ai::Compute &gpu,std::span<float> weights,std::uint64_t revision,std::span<const data::Record> records,const ai::TypedGraph &graph,bool balance_labels,bool fit_threshold){
    constexpr std::array<unsigned,2> requests{ai::AutoPrimary,ai::AutoRelease};
    std::array<std::vector<std::pair<double,bool>>,2> samples;std::array<ai::AutonomousInput,4> inputs;std::array<ai::AutonomousOutput,4> outputs;
    for(auto &input:inputs)input.model=records.front().role;
    for(unsigned t=0;t<data::decisions;++t){for(unsigned e=0;e<4;++e)inputs[e].observation=records[e*data::decisions+t].observation;
        infer(gpu,weights,revision,inputs,outputs);
        for(unsigned e=0;e<4;++e){const auto &r=records[e*data::decisions+t];const auto mask=ai::typed_request_mask(r.observation);
            for(unsigned j=0;j<2;++j)if(mask&(1U<<requests[j]))samples[j].emplace_back(outputs[e].request_logits[requests[j]],(r.label.semantic_requests&(1U<<requests[j]))!=0);
            inputs[e].memory=outputs[e].memory;}}
    const auto before_hash=hash(weights);const auto &head=graph.matrices[graph.head_matrix];std::array<unsigned,2> indices{};std::array<float,2> original{},fitted{};J heads=J::array();
    for(unsigned j=0;j<2;++j){const auto &rows=samples[j];const auto positive=std::count_if(rows.begin(),rows.end(),[](const auto &r){return r.second;});
        require(positive>0&&positive<rows.size(),"Finite bow-bias calibration needs positive and negative eligible training labels");
        const double negative_weight=balance_labels?double(positive)/(rows.size()-positive):.125;
        const auto derivative=[&](double delta){double sum=0;for(auto [z,y]:rows)sum+=(y?1.:negative_weight)*ai::policy_loss::binary_gradient(z+delta,y);return sum;};
        const auto loss=[&](double delta){double sum=0;for(auto [z,y]:rows){z+=delta;sum+=(y?1.:negative_weight)*(std::max(z,0.)-double(y)*z+std::log1p(std::exp(-std::abs(z))));}return sum/rows.size();};
        double low=-64,high=64;require(derivative(low)<0&&derivative(high)>0,"Bow-bias optimum is outside the bounded bracket");
        for(unsigned iteration=0;iteration<100;++iteration){const double mid=(low+high)*.5;if(derivative(mid)>0)high=mid;else low=mid;}
        const auto accuracy=[&](double delta){double tp=0,tn=0;for(auto [z,y]:rows){tp+=y&&z+delta>0;tn+=!y&&z+delta<=0;}return .5*(tp/positive+tn/(rows.size()-positive));};
        double auc=0;for(auto [p,py]:rows)if(py)for(auto [n,ny]:rows)if(!ny)auc+=p>n?1:p==n?.5:0;auc/=double(positive)*(rows.size()-positive);
        double chosen=(low+high)*.5;
        if(fit_threshold){std::vector<double> sorted;for(auto [z,y]:rows)sorted.push_back(z);std::sort(sorted.begin(),sorted.end());
            std::vector<double> thresholds{sorted.front()-1,sorted.back()+1};for(unsigned i=1;i<sorted.size();++i)if(sorted[i]!=sorted[i-1])thresholds.push_back(.5*(sorted[i]+sorted[i-1]));
            double best=-1,threshold=-1.e30;for(double value:thresholds){const double score=accuracy(-value);if(score>best+1e-12||(std::abs(score-best)<=1e-12&&value>threshold)){best=score;threshold=value;}}chosen=-threshold;}
        const auto index=2*(head.weights+(4+requests[j])*(head.columns+1)+head.columns);indices[j]=index;original[j]=weights[index];fitted[j]=float(double(original[j])+chosen);weights[index]=fitted[j];
        const double delta=double(fitted[j])-original[j];heads.push_back({{"request_index",requests[j]},{"eligible_training_rows",rows.size()},{"positive_training_rows",positive},
            {"negative_label_weight",negative_weight},{"before_bias",original[j]},{"after_bias",fitted[j]},{"real_parameter_index",index},{"mean_weighted_bce_before",loss(0)},{"mean_weighted_bce_after",loss(delta)},{"mean_derivative_after",derivative(delta)/rows.size()},
            {"training_roc_auc",auc},{"training_balanced_accuracy_before",accuracy(0)},{"training_balanced_accuracy_after",accuracy(delta)}});}
    for(unsigned j=0;j<2;++j)weights[indices[j]]=original[j];require(hash(weights)==before_hash,"Calibration changed parameters other than the two bow biases");
    for(unsigned j=0;j<2;++j)weights[indices[j]]=fitted[j];
    return {{"method",fit_threshold?"training-only balanced-accuracy threshold; conservative tie break":"convex weighted-BCE intercept optimum on training episodes only"},{"label_balance",balance_labels?"equal aggregate positive/negative training weight per head":"original negative weight0.125"},{"training_episodes",4},{"held_out_labels_used",false},
        {"all_other_coefficients_unchanged",true},{"gpu_gradient_updates",0},{"heads",heads}};
}
J evaluate(ai::Compute &gpu,std::span<const float> w,std::uint64_t revision,std::span<const data::Record> records,unsigned first,const curved::activation_lab::StandardizedReadout *standardized=nullptr){
    std::array<ai::AutonomousInput,4> inputs;std::array<ai::AutonomousOutput,4> outputs;std::array<Score,4> episode,opening,late,large;Score all,large_all;
    for(unsigned t=0;t<data::decisions;++t){for(unsigned e=0;e<4;++e){const auto &r=records[(first+e)*data::decisions+t];inputs[e].model=r.role;inputs[e].observation=r.observation;}
        infer(gpu,w,revision,inputs,outputs);
        if(standardized){std::array<float,4*curved::activation_lab::StandardizedReadout::width> features{};wait_gpu([&]{return gpu.read_autonomous_readout_features(features);});
            for(unsigned e=0;e<4;++e)standardized->apply(std::span(features).subspan(e*standardized->width,standardized->width),outputs[e]);}
        for(unsigned e=0;e<4;++e){const auto &r=records[(first+e)*data::decisions+t];episode[e].observe(r,outputs[e]);all.observe(r,outputs[e]);(t<16?opening[e]:late[e]).observe(r,outputs[e]);
            if(r.observation.self[ai::AutoLookRateLimit]*std::max(std::abs(std::tanh(r.label.controls[0])),std::abs(std::tanh(r.label.controls[1])))>=.3f){large[e].observe(r,outputs[e]);large_all.observe(r,outputs[e]);}inputs[e].memory=outputs[e].memory;}
    }
    J per=J::array();for(unsigned e=0;e<4;++e)per.push_back({{"episode",first+e},{"seed",records[(first+e)*data::decisions].seed},{"all",episode[e].json()},{"opening_0_15",opening[e].json()},{"later_16_79",late[e].json()},{"large_corrections",large[e].json()}});
    return {{"scope",first?"held-out teacher-trajectory imitation, not autonomous native combat":"training teacher-trajectory imitation, not autonomous native combat"},{"cpu_standardized_output_heads",standardized!=nullptr},{"aggregate",all.json()},{"large_corrections",large_all.json()},{"episodes",per}};
}
unsigned learning_start(unsigned update,bool balanced){constexpr std::array starts{0U,0U,16U,48U};return balanced?starts[(update/4)%4]:((update/4)%4)*16;}
struct ReplayWindow {unsigned episode,start,rows;};
std::vector<ReplayWindow> replay_windows(unsigned update,std::string_view replay){
    if(replay=="opposed" || replay=="parallel"){
        // Both arms deliver exactly the same rows at the same update budget.
        // Only which episode shares a gradient/optimizer step differs.
        constexpr std::array starts{0U,0U,16U,32U,48U,64U};
        const unsigned pair=update%2,start=starts[(update/2)%starts.size()];
        if(replay=="opposed")return {{pair,start,16},{3-pair,start,16}};
        return {{2*pair,start,16},{2*pair+1,start,16}};
    }
    return {{update%4,learning_start(update,replay=="balanced"),32}};
}
std::unique_ptr<ai::AutonomousSequence> training_sequence(ai::Compute &gpu,std::span<const float> w,std::uint64_t revision,std::span<const data::Record> records,ReplayWindow window){
    const auto [episode,start,rows]=window;const unsigned burn_start=start>=16?start-16:0;
    ai::AutonomousInput input;input.model=records.front().role;std::array<ai::AutonomousOutput,1> output;
    for(unsigned t=0;t<burn_start;++t){input.observation=records[episode*80+t].observation;infer(gpu,w,revision,std::span(&input,1),output);input.memory=output[0].memory;}
    auto s=std::make_unique<ai::AutonomousSequence>();s->initial_memory=input.memory;
    for(unsigned t=burn_start;t<start;++t){auto &step=s->steps[16-(start-t)];step.active=1;step.observation=records[episode*80+t].observation;}
    for(unsigned t=0;t<rows;++t){auto &step=s->steps[16+t];const auto &r=records[episode*80+start+t];step.active=step.supervised=1;step.observation=r.observation;step.behavior=r.label;}
    if(start+rows<80){s->steps[16+rows].active=1;s->steps[16+rows].observation=records[episode*80+start+rows].observation;}
    return s;
}
int main(int argc,char **argv){try{
    require(argc>1,"Pass ROOT [--prepare-only] [--mask 1..31|--all] [--updates N] [--dataset FILE] [--output DIR]");
    const auto root=fs::canonical(argv[1]),base=root/"out/activation-lab-20261120";fs::path output=base/"prepared",dataset=base/"native-teacher.bin",ready,start_file;
    std::uint32_t seed=386031,eval_seed=784901;unsigned role=1,updates=32,mask=31,probe_samples=16,native_episodes=4;std::string scenario="foundation";bool prepare=false,all_masks=false,benchmark=false,probes=false,initial_probes=false,native=false;fs::path prefix_from;double readout_floor=.05,readout_l2=.01,final_dense_gain=1;
    float look_loss_weight=1.f;
    double readout_negative_weight=.125;bool fit_bow_readouts=false,fit_standardized=false;fs::path standardized_file;
    auto focus_routing=curved::activation_lab_native::FocusRouting::None;fs::path selector_file;bool canonical_training=false,siege_experiment=false,resident_selector=false,ignore_focus_marker=false,static_focus_fit=false;
    std::string head_diagnostic;
    bool step_probe=false,activation_study=false,high_resolution_poll=false;fs::path focus_query_from;
    std::optional<ai::TypedActivationDistribution> dense_distribution;
    bool direct_lstm_output=false,save_weights=false,lstm_only=false,mask_specified=false,corrective_starts=false,fit_readouts=false,full_stack=false,bounded_l2=false,expand_view=false,mixed_scenarios=false,all_offered=false,allow_prefix_class_transfer=false;
    ai::TypedInputView input_view=ai::TypedInputView::Full;bool aim_only=false,bow_only=false,teacher_bow=false,view_intervention=false,center_heads=false,calibrate_bow=false,balance_bow_labels=false,threshold_bow=false;std::string replay="uniform";fs::path weights_in;std::vector<fs::path> auxiliary_datasets;
    for(int i=2;i<argc;++i){const std::string arg=argv[i];const auto next=[&](){require(i+1<argc,"Missing lab option value");return std::string(argv[++i]);};
        if(arg=="--prepare-only")prepare=true;else if(arg=="--all")all_masks=true;else if(arg=="--benchmark")benchmark=true;else if(arg=="--probes")probes=true;
        else if(arg=="--direct-lstm-output")direct_lstm_output=true;else if(arg=="--save-weights")save_weights=true;
        else if(arg=="--lstm-only")lstm_only=true;
        else if(arg=="--full-stack")full_stack=true;
        else if(arg=="--prefix-from")prefix_from=next();
        else if(arg=="--allow-prefix-class-transfer")allow_prefix_class_transfer=true;
        else if(arg=="--readout-sd-floor")readout_floor=std::stod(next());
        else if(arg=="--readout-l2")readout_l2=std::stod(next());
        else if(arg=="--readout-negative-weight")readout_negative_weight=std::stod(next());
        else if(arg=="--final-dense-gain")final_dense_gain=std::stod(next());
        else if(arg=="--teacher-bow")teacher_bow=true;
        else if(arg=="--native-head-diagnostic")head_diagnostic=next();
        else if(arg=="--step-response-probe")step_probe=true;
        else if(arg=="--activation-study")activation_study=true;
        else if(arg=="--high-resolution-poll")high_resolution_poll=true;
        else if(arg=="--focus-query-from")focus_query_from=next();
        else if(arg=="--activation-counts"){
            const auto text=next();ai::TypedActivationDistribution::Counts counts{};std::size_t begin=0;
            for(unsigned i=0;i<counts.size();++i){const auto comma=text.find(',',begin);
                require((i+1<counts.size())==(comma!=std::string::npos),"Activation counts require exactly five comma-separated integers");
                const auto end=comma==std::string::npos?text.size():comma;
                const auto parsed=std::from_chars(text.data()+begin,text.data()+end,counts[i]);
                require(begin<end&&parsed.ec==std::errc{}&&parsed.ptr==text.data()+end,"Invalid activation neuron count");begin=end+1;
            }
            dense_distribution.emplace(768,counts);
        }
        else if(arg=="--native-corrective-starts")corrective_starts=true;
        else if(arg=="--native-focus-canonical")focus_routing=curved::activation_lab_native::FocusRouting::Canonical;
        else if(arg=="--native-focus-peek")focus_routing=curved::activation_lab_native::FocusRouting::Peek;
        else if(arg=="--native-selector-weights")selector_file=next();
        else if(arg=="--resident-selector-cache")resident_selector=true;
        else if(arg=="--selector-ignore-current-focus")ignore_focus_marker=true;
        else if(arg=="--fit-static-focus-query")static_focus_fit=true;
        else if(arg=="--canonical-training-inputs")canonical_training=true;
        else if(arg=="--siege-experiment")siege_experiment=true;
        else if(arg=="--view-intervention")view_intervention=true;
        else if(arg=="--center-heads")center_heads=true;
        else if(arg=="--fit-readouts")fit_readouts=true;
        else if(arg=="--fit-bow-readouts"){fit_readouts=true;fit_bow_readouts=true;}
        else if(arg=="--fit-standardized-readouts"){fit_readouts=true;fit_standardized=true;}
        else if(arg=="--native-standardized-readouts")standardized_file=next();
        else if(arg=="--bounded-readout-l2")bounded_l2=true;
        else if(arg=="--fit-all-offered-heads")all_offered=true;
        else if(arg=="--expand-input-view")expand_view=true;
        else if(arg=="--mixed-scenario-data")mixed_scenarios=true;
        else if(arg=="--calibrate-bow-biases")calibrate_bow=true;
        else if(arg=="--balance-bow-calibration")balance_bow_labels=true;
        else if(arg=="--threshold-bow-calibration")threshold_bow=true;
        else if(arg=="--look-loss-weight")look_loss_weight=std::stof(next());
        else if(arg=="--weights-in")weights_in=next();
        else if(arg=="--auxiliary-dataset")auxiliary_datasets.emplace_back(next());
        else if(arg=="--input-view"){const auto value=next();require(value=="full"||value=="archer-minimal"||value=="archer-contacts","Expected full, archer-minimal or archer-contacts input view");input_view=value=="full"?ai::TypedInputView::Full:value=="archer-minimal"?ai::TypedInputView::ArcherMinimal:ai::TypedInputView::ArcherContacts;}
        else if(arg=="--objective"){const auto value=next();require(value=="joint"||value=="aim-only"||value=="bow-only","Expected joint, aim-only or bow-only objective");aim_only=value=="aim-only";bow_only=value=="bow-only";}
        else if(arg=="--replay"){replay=next();require(replay=="uniform"||replay=="balanced"||replay=="opposed"||replay=="parallel","Expected uniform, balanced, opposed or parallel replay");}
        else if(arg=="--initial-probes"){probes=true;initial_probes=true;}else if(arg=="--native")native=true;
        else if(arg=="--mask"){mask=std::stoul(next());mask_specified=true;}else if(arg=="--updates")updates=std::stoul(next());else if(arg=="--seed")seed=std::stoul(next());
        else if(arg=="--eval-seed")eval_seed=std::stoul(next());else if(arg=="--native-episodes")native_episodes=std::stoul(next());
        else if(arg=="--scenario")scenario=next();
        else if(arg=="--class")role=std::stoul(next());else if(arg=="--probe-samples")probe_samples=std::stoul(next());else if(arg=="--dataset")dataset=next();
        else if(arg=="--output")output=next();else if(arg=="--ready-file")ready=next();else if(arg=="--start-file")start_file=next();else throw std::runtime_error("Unknown lab option: "+arg);
    }
    curved::activation_lab::PollWait poll_wait(high_resolution_poll);gpu_poll_wait=&poll_wait;
    output=inside(base,output);require((data::humanoid(role)||(siege_experiment&&role==4))&&updates<=256&&(probe_samples==8||probe_samples==16||probe_samples==32),"Invalid bounded class/budget/probe count");
    if(activation_study){
        require(data::humanoid(role)&&!full_stack&&!lstm_only&&!all_masks&&!prepare&&!benchmark&&!bow_only&&!fit_standardized&&standardized_file.empty()&&!teacher_bow&&head_diagnostic.empty()&&!step_probe&&!corrective_starts&&!static_focus_fit&&!calibrate_bow&&!view_intervention&&!expand_view&&weights_in.empty()&&prefix_from.empty()&&!focus_query_from.empty()&&updates>0&&input_view==ai::TypedInputView::Full&&scenario=="foundation"&&selector_file.empty(),"Activation study requires one fresh full-input direct-LSTM humanoid bank, fixed query source and positive updates; incompatible interventions are excluded");
        direct_lstm_output=aim_only=fit_readouts=all_offered=bounded_l2=canonical_training=native=true;
        focus_routing=curved::activation_lab_native::FocusRouting::Canonical;
    }
    require(focus_query_from.empty()||activation_study,"Fresh query transfer requires the explicit activation-study protocol");
    if(dense_distribution){require(!full_stack&&!lstm_only&&direct_lstm_output&&!all_masks,"Explicit counts require one direct single-Dense graph");
        require(!mask_specified||mask==dense_distribution->support_mask(),"Activation mask differs from explicit count support");mask=dense_distribution->support_mask();}
    require(!siege_experiment||(role==4&&full_stack&&scenario=="foundation"),"Initial siege experiments require full role4 and foundation physical fixture");
    if(lstm_only){require(!all_masks&&(!mask_specified||mask==0),"LSTM-only has one configuration; dense masks and --all are inapplicable");mask=0;direct_lstm_output=true;}
    require(!full_stack||(!direct_lstm_output&&!lstm_only&&!all_masks&&mask==31&&!prepare&&!probes&&!calibrate_bow),"Full-stack lab currently requires the complete mixed graph, no reduced flags, preparation, calibration or reduced probes");
    require(prefix_from.empty()||(full_stack&&weights_in.empty()),"Prefix transfer requires the full graph and no competing warm-start bank");
    require(!allow_prefix_class_transfer||!prefix_from.empty(),"Cross-class prefix transfer requires an explicit source");
    require(!expand_view||(!weights_in.empty()&&prefix_from.empty()&&!view_intervention&&input_view==ai::TypedInputView::ArcherContacts),"View expansion requires a saved minimal bank, contacts view and no other view intervention");
    require(std::isfinite(readout_floor)&&readout_floor>=1e-6&&readout_floor<=1&&std::isfinite(readout_l2)&&readout_l2>=1e-6&&readout_l2<=10,"Readout scaling/penalty outside finite laboratory bounds");
    require(fit_readouts||(readout_floor==.05&&readout_l2==.01&&readout_negative_weight==.125&&!bounded_l2&&!all_offered),"Readout fit options require --fit-readouts");
    require(std::isfinite(readout_negative_weight)&&readout_negative_weight>0&&readout_negative_weight<=8,"Readout negative-label weight must be finite in0..8");
    require(!fit_bow_readouts||(!all_offered&&role==1),"Bow-head-only fitting requires Archer and excludes all-head fitting");
    require(!fit_standardized||(full_stack&&!bounded_l2&&!save_weights),"Standardized fitting stores explicit extra heads in its JSON receipt, requires the full graph and excludes raw-bound adaptation or saving a misleading raw bank");
    require(standardized_file.empty()||((native||step_probe)&&full_stack&&updates==0&&!weights_in.empty()&&!fit_readouts&&!teacher_bow),"Standardized heads require a saved frozen full bank and native evaluation or a counterfactual step probe");
    require(!step_probe||(benchmark&&updates==0&&role==1&&!weights_in.empty()&&!native&&!fit_readouts&&!save_weights&&!static_focus_fit&&!calibrate_bow&&!prepare&&!probes&&!lstm_only&&(full_stack||direct_lstm_output)&&input_view==ai::TypedInputView::ArcherContacts),"Step probe requires one saved contact-view Archer full/direct bank, --benchmark, zero updates and no native/training/saving interventions");
    require(std::isfinite(final_dense_gain)&&final_dense_gain>=1&&final_dense_gain<=32&&(final_dense_gain==1||(full_stack&&weights_in.empty())),"Final dense initialization gain requires a fresh full graph and finite gain1..32");
    require(!native||(!benchmark&&!all_masks),"Native comparisons require one mask per fresh process to match world identity order");
    require(!save_weights||!all_masks,"Saved weights require one mask per output directory");
    require(!teacher_bow||(native&&role==1),"Teacher-bow assistance is an explicit Archer native diagnostic only");
    require(head_diagnostic.empty()||((head_diagnostic=="aim"||head_diagnostic=="requests"||head_diagnostic=="both")&&native&&role==1&&updates==0&&!weights_in.empty()&&focus_routing==curved::activation_lab_native::FocusRouting::Canonical&&selector_file.empty()&&!teacher_bow&&standardized_file.empty()),"Head diagnostics require an explicit frozen canonical Archer bank and aim, requests or both; they do not qualify autonomous skill");
    require(focus_routing==curved::activation_lab_native::FocusRouting::None||activation_study||(native&&updates==0&&!weights_in.empty()&&!teacher_bow&&!fit_readouts&&!save_weights),"Focus routing requires saved frozen weights or the explicit activation-study train/freeze protocol");
    require(selector_file.empty()||(focus_routing!=curved::activation_lab_native::FocusRouting::None&&full_stack),"Separate selector requires a full frozen routing trial");
    require(!resident_selector||!selector_file.empty(),"Resident selector cache requires explicit separate selector weights");
    require(!ignore_focus_marker||!selector_file.empty(),"Selector focus-marker ablation requires explicit selector weights");
    const bool static_focus_view=(full_stack&&input_view==ai::TypedInputView::Full)||
        (role==1&&(full_stack||(direct_lstm_output&&!lstm_only))&&input_view==ai::TypedInputView::ArcherContacts);
    require(!static_focus_fit||(static_focus_view&&updates==0&&!native&&!prepare&&!weights_in.empty()&&!fit_readouts&&!calibrate_bow&&!canonical_training),"Static focus fit requires a saved full-view full bank or contact-view Archer full/direct bank, and no other training/native intervention");
    require(!canonical_training||activation_study||(!native&&(full_stack||(direct_lstm_output&&!lstm_only))&&!weights_in.empty()&&(fit_readouts||updates>0)),"Canonical teacher inputs require saved training banks or the explicit activation-study protocol");
    require(!corrective_starts||(native&&(role==0||role==1)),"Corrective native starts currently admit Swordsman and Archer only");
    require(!view_intervention||(updates==0&&!weights_in.empty()),"Input-view intervention is inference-only and requires saved weights");
    require(!calibrate_bow||(updates==0&&!weights_in.empty()&&role==1&&!aim_only&&auxiliary_datasets.empty()),"Bow-bias calibration requires a saved Archer bank, zero GPU updates and one training dataset");
    require(!balance_bow_labels||calibrate_bow,"Balanced bow calibration requires the explicit calibration flag");
    require(!threshold_bow||(calibrate_bow&&!balance_bow_labels),"Threshold calibration is separate from balanced-BCE calibration");
    require(!fit_readouts||activation_study||(updates==0&&(full_stack||!weights_in.empty())&&(full_stack||direct_lstm_output)&&!lstm_only&&!aim_only&&!bow_only&&!calibrate_bow&&!view_intervention),"Readout fitting needs a saved bank or the explicit activation-study train/freeze protocol");
    (void)curved::activation_lab_native::scenario_configuration(scenario);
    std::array<bool,320> exposed{};for(unsigned u=0;u<updates;++u)for(auto window:replay_windows(u,replay))for(unsigned t=0;t<window.rows;++t)exposed[window.episode*80+window.start+t]=true;
    const auto &graph=full_stack?ai::typed_graph:ai::reduced_graph(direct_lstm_output,lstm_only);
    ai::validate_typed_activation_distribution(graph,mask,dense_distribution?&*dense_distribution:nullptr);
    const auto valid_weights=[&](std::span<const float> w){return full_stack?ai::valid_model_weights(w,ai::combat_model(ai::WeightSet::AutonomousTypedClocked)):ai::valid_reduced_typed_weights(w,direct_lstm_output,lstm_only);};
    if(native)curved::activation_lab_native::validate_configuration(role,native_episodes,eval_seed,2*graph.parameters,direct_lstm_output,lstm_only,full_stack,siege_experiment);
    std::vector<ai::TypedActivationLabConfig> configs;
    if(lstm_only){ai::TypedActivationLabConfig c;c.id=ai::typed_lstm_only_graph_id;c.label="lstm-only-fixed-nonlinearities";configs.push_back(c);}
    else {const auto choices=ai::typed_activation_lab_configs(direct_lstm_output);configs.assign(choices.begin(),choices.end());}
    if(full_stack){configs={ai::typed_activation_lab_config(31)};configs.front().id="typed-full-three-lstm-mixed-fixed-v1";}
    const auto configuration=[&](const ai::TypedActivationLabConfig &c){auto j=config_json(c,direct_lstm_output,lstm_only);if(full_stack){j["dense_neuron_counts"]=J::array();for(unsigned width:{768U,512U,512U,384U}){std::array<unsigned,5> counts{};for(unsigned row=0;row<width;++row){const auto activation=ai::typed_dense_activation(row,width,ai::TypedActivation::Mixed);const auto index=std::find(ai::typed_activation_lab_order.begin(),ai::typed_activation_lab_order.end(),activation)-ai::typed_activation_lab_order.begin();++counts[index];}j["dense_neuron_counts"].push_back(counts);}}
        if(dense_distribution){j["dense_neuron_counts"]={dense_distribution->counts()};j["row_assignment"]="explicit-contiguous-five-counts-v1";j["exclusive_group_ends"]=dense_distribution->end_rows();std::string id=c.id+"-counts";for(auto n:dense_distribution->counts())id+='-'+std::to_string(n);j["id"]=std::move(id);}return j;};
    J report{{"protocol",protocol_json(seed,role,direct_lstm_output,save_weights,lstm_only)},{"configurations",J::array()},{"results",J::array()},
        {"training",{{"accepted_updates_per_mask",updates},{"learning_rows_per_update",32},{"train_episodes",4},{"available_train_rows",320},
            {"distinct_train_rows_exposed",std::count(exposed.begin(),exposed.end(),true)},{"total_supervised_row_presentations",32*updates},
            {"windows","learning starts0,16,32,48; own current-weight prefix reconstructed from episode start"},{"optimizer","Grokfast decay.98 gain2, centered Adam .0005, core warmup16"}}},
        {"limits",{"Readiness and supervised screening; no autonomous native policy qualification","Held-out teacher episodes are validation for31-way selection; confirm on fresh seeds and initialization","Matched raw Mixed-gain initialization isolates activation routing, not optimal per-function variance"}}};
    if(dense_distribution){report["protocol"]["row_assignment"]="explicit-contiguous-five-counts-v1";report["protocol"]["dense_activation_counts"]=dense_distribution->counts();}
    report["protocol"]["gpu_poll_wait"]=high_resolution_poll?"scoped-high-resolution-waitable-timer-1ms":"standard-sleep-1ms";
    if(full_stack){auto &p=report["protocol"];p["graph_id"]="typed-full-three-lstm-mixed-fixed-v1";p["dense_widths"]={768,512,512,384};p["lstm_stages"]=3;p["real_parameters_per_class"]=2*graph.parameters;p["clock_parameters"]=2;p["clock_parameters_trainable"]=false;p["shared_subset_in_both_dense_layers"]=false;report["limits"]={"Full complex graph with three fixed-timing LSTM stages; mixed activations in all four dense layers","All-class competency requires separate native qualification; siege is not admitted by this drill"};}
    if(lstm_only)report["limits"]={"LSTM-only changes architecture and parameter count, not a dense activation ablation","New raw-input coefficients use fan-in scaling; recurrent coefficients, gate biases and heads match the original seed","Readiness only until numerical, GPU and native qualification completes; no competency claim"};
    const auto &columns=ai::typed_input_view_columns(input_view);J kept=J::array();for(auto col:columns)kept.push_back(ai::typed_feature_schema()[col].name);
    report["input_ablation"]={{"name",ai::typed_input_view_name(input_view)},{"retained_complex_columns",columns.size()},{"total_complex_columns",ai::typed_input_columns},{"ordered_feature_names",kept},
        {"tensor_sizes_and_initial_coefficients_unchanged",true},{"scope","encoder packet and pointer keys; native legality masks remain authoritative"}};
    report["training"]["objective"]=bow_only?"bow-only":aim_only?"aim-only":"joint";report["training"]["replay"]=replay;
    const bool paired=replay=="opposed"||replay=="parallel";
    report["training"]["window_starts"]=paired?J{0,0,16,32,48,64}:replay=="balanced"?J{0,0,16,48}:J{0,16,32,48};
    report["training"]["sequences_per_update"]=paired?2:1;report["training"]["learning_rows_per_sequence"]=paired?16:32;
    report["training"]["windows"]=paired?"two16-row sequences with own current-weight prefix/burn-in; matched row exposure in opposed/parallel arms":"one32-row sequence with own current-weight prefix/burn-in";
    report["training"]["optimizer_state"]=weights_in.empty()?"fresh":"fresh optimizer with explicitly loaded trained weights";
    report["training"]["real_head_optimizer_coordinates"]=center_heads?"accepted feature-mean centered gradients with matching raw-bias compensation":"original uncentered real heads";
    report["training"]["bow_bias_calibration"]=calibrate_bow;
    report["training"]["look_loss_weight"]=look_loss_weight;
    report["training"]["convex_frozen_readout_fit"]=fit_readouts;
    if(fit_readouts)report["training"]["objective"]="frozen-readout-fit";
    if(activation_study){
        report["training"]["objective"]="fresh aim-only GPU training followed by frozen all-offered action-head fit";
        report["protocol"]["activation_study"]={{"schema",1},{"shared_architecture","Input -> Dense768 -> LSTM384 -> Output"},
            {"independent_class_weights",true},{"native_case_order",{"foundation","contacts"}},
            {"weights_retained",save_weights},{"query_source_fixed_across_activation_candidates",true}};
        report["limits"]={"Training and output fitting use training splits only; native cases execute frozen weights without teacher actions.",
            "Subset screening is model selection; final conclusions require untouched world seeds and initialization replication.",
            "Matched raw initialization isolates the activation assignment under this protocol, not a universal optimum."};
    }
    if(fit_readouts)report["training"]["readout_negative_label_weight"]=readout_negative_weight;
    report["training"]["standardized_output_sidecar_fit"]=fit_standardized;
    report["training"]["gpu_training_resources_allocated"]=updates>0;
    if(!head_diagnostic.empty()){
        report["native_head_diagnostic"]=head_diagnostic;
        report["limits"].push_back("Explicit expert output intervention with frozen neural representation, memory and learned selection; assisted outcomes do not qualify autonomous competency");
    }
    if(static_focus_fit)report["training"]["objective"]="static-focus-query-fit";
    for(const auto &c:configs){auto j=configuration(c);report["configurations"].push_back(j);if(prepare)save(output/"configs"/(c.id+".json"),{{"protocol",report["protocol"]},{"configuration",j}});}
    if(prepare){report["ready_configurations"]=configs.size();save(output/"manifest.json",report);std::cout<<"Prepared "<<configs.size()<<" reduced configurations\n";return 0;}
    auto records=data::read(root,dataset,siege_experiment);require(records.front().role==role,"Dataset class differs from requested class");
    auto manifest=dataset;manifest.replace_extension(".json");std::ifstream meta_file(manifest);J meta;meta_file>>meta;
    require(bool(meta_file)&&meta.value("scenario",std::string("foundation"))==scenario,"Dataset manifest scenario mismatch");
    require(meta.value("experimental_siege",false)==siege_experiment,"Dataset siege harness differs from selected experiment");
    require(!static_focus_fit||!meta.contains("behavior"),"Static focus fit requires teacher-selected targets, not model-conditioned labels");
    if(siege_experiment) {
        constexpr unsigned bombard_request=ai::autonomous_triggers+5;
        require(meta.at("label_coverage").at("eligible_by_request").at(bombard_request).get<unsigned>()>0&&
            meta.at("label_coverage").at("positive_by_request").at(bombard_request).get<unsigned>()>0&&
            meta.at("label_coverage").at("positive_by_request").at(ai::AutoRelease).get<unsigned>()>0,
            "Siege fixture has no eligible positive Bombard/Release labels; diagnose admission before training");
        const auto &episodes=meta.at("episode_rows");require(episodes.size()==data::episodes&&std::ranges::all_of(episodes,[](const J &episode){return episode.value("primary_target_applied_damage",0.)>0;}),
            "Initial siege training requires teacher-controlled physical damage in every source fixture episode");
    }
    report["protocol"]["experimental_siege"]=siege_experiment;
    require(std::stoull(meta.at("records_fnv1a64").get<std::string>(),nullptr,16)==data::digest(records),"Dataset manifest content digest mismatch");
    require(!paired||meta.value("balanced_initial_corrections",false),"Paired comparison requires native quadrant-balanced episode order");
    report["dataset"]={{"path",dataset.string()},{"records",records.size()},{"digest_fnv1a",data::digest(records)},{"scenario",scenario}};
    if(native)for(const auto &r:records)require((r.seed&0x7fffffffU)<eval_seed||(r.seed&0x7fffffffU)>=eval_seed+native_episodes,"Native evaluation overlaps source dataset seeds");
    std::vector<std::vector<data::Record>> auxiliary_records;J dataset_cycle=J::array({dataset.string()});
    for(const auto &path:auxiliary_datasets){auto extra=data::read(root,path,siege_experiment);require(extra.front().role==role,"Auxiliary dataset class differs");
        auto receipt=path;receipt.replace_extension(".json");std::ifstream stream(receipt);J metadata;stream>>metadata;
        const auto extra_scenario=metadata.value("scenario",std::string("foundation"));(void)curved::activation_lab_native::scenario_configuration(extra_scenario);
        require(bool(stream)&&metadata.value("experimental_siege",false)==siege_experiment&&(mixed_scenarios||extra_scenario==scenario)&&std::stoull(metadata.at("records_fnv1a64").get<std::string>(),nullptr,16)==data::digest(extra),"Auxiliary dataset receipt mismatch");
        require(!static_focus_fit||!metadata.contains("behavior"),"Static focus fit excludes model-conditioned auxiliary target labels");
        if(native)for(const auto &r:extra)require((r.seed&0x7fffffffU)<eval_seed||(r.seed&0x7fffffffU)>=eval_seed+native_episodes,"Native evaluation overlaps auxiliary dataset seeds");
        report["auxiliary_datasets"].push_back({{"path",path.string()},{"scenario",extra_scenario},{"records",extra.size()},{"digest_fnv1a",data::digest(extra)}});dataset_cycle.push_back(path.string());auxiliary_records.push_back(std::move(extra));}
    report["training"]["canonical_target_inputs"]=canonical_training;
    report["training"]["current_pass_canonical_target_inputs"]=canonical_training;
    report["training"]["teacher_validation_input_route"]=canonical_training?"teacher-selected target projected to slot0":"original observed packet";
    if(focus_routing!=curved::activation_lab_native::FocusRouting::None)
        report["limits"].push_back("Offline teacher-trajectory metrics use original packets; native two-pass routing is applied only in native evaluation. Use native steering observers and physical outcomes for the executed policy.");
    if(canonical_training) {
        const auto project=[](std::vector<data::Record> &pool){for(auto &r:pool){const auto selected=r.label.focus;
            r.observation=curved::activation_lab_native::focus_canonical_observation(r.observation,selected);
            r.label.focus=selected<64?0:64;r.label.goal=r.label.goal==selected&&selected<64?0:64;}};
        project(records);for(auto &pool:auxiliary_records)project(pool);
        report["training"]["canonical_input_protocol"]="Only in-memory training/teacher-validation copies; teacher-selected object moves to slot0, other objects zero; physical source datasets unchanged. Autonomous qualification must use a separate learned selector or a verified constant same-bank query on original inputs, never these labels.";
    }
    const unsigned dataset_block=paired?12:16;
    const auto dataset_slot=[&](unsigned update){return (update/dataset_block)%(auxiliary_records.size()+1);};
    const auto training_records=[&](unsigned update)->std::span<const data::Record>{const auto index=dataset_slot(update);return index?std::span<const data::Record>(auxiliary_records[index-1]):std::span<const data::Record>(records);};
    report["training"]["dataset_cycle"]=dataset_cycle;
    report["training"]["mixed_scenario_data"]=mixed_scenarios;
    {
        unsigned rows=0,focus_rows=0,velocity_known_rows=0,moving_rows=0;float peak_speed=0;
        std::array<unsigned,25> focus_slots{};std::array<unsigned,65> expert_focus{};
        const auto inspect_cues=[&](std::span<const data::Record> pool){for(const auto &r:pool.first(data::train_episodes*data::decisions)){
            ++rows;bool has_focus=false,has_velocity=false,moving=false;
            if(r.label.focus<65)++expert_focus[r.label.focus];
            for(unsigned slot=0;slot<25;++slot)if(r.observation.objects[slot][ai::AutoPresent]>0){
                const auto &f=r.observation.typed.objects[slot];const auto &o=r.observation.objects[slot];
                if(f.valid&&f.current_focus){has_focus=true;++focus_slots[slot];}
                if(f.velocity_known){has_velocity=true;const float speed=std::sqrt(o[ai::AutoObjectVelocityForward]*o[ai::AutoObjectVelocityForward]+o[ai::AutoObjectVelocityRight]*o[ai::AutoObjectVelocityRight]+o[ai::AutoObjectVelocityUp]*o[ai::AutoObjectVelocityUp]);peak_speed=std::max(peak_speed,speed);moving|=speed>.25f;}
            }
            focus_rows+=has_focus;velocity_known_rows+=has_velocity;moving_rows+=moving;
        }};
        inspect_cues(records);for(const auto &extra:auxiliary_records)inspect_cues(extra);
        report["training"]["available_cue_coverage"]={{"scope","available training episodes only, before replay exposure"},{"rows",rows},{"current_focus_rows",focus_rows},
            {"current_focus_slots",focus_slots},{"known_actor_velocity_rows",velocity_known_rows},{"moving_actor_rows",moving_rows},{"peak_observed_actor_speed_m_s",peak_speed},{"expert_focus_by_slot",expert_focus}};
    }
    report["training"]["dataset_cycle_block_updates"]=dataset_block;
    if(!auxiliary_records.empty()){std::vector<std::array<bool,320>> exposure(auxiliary_records.size()+1);for(unsigned u=0;u<updates;++u)for(auto window:replay_windows(u,replay))for(unsigned t=0;t<window.rows;++t)exposure[dataset_slot(u)][window.episode*80+window.start+t]=true;
        unsigned distinct=0;J per_pool=J::array();for(const auto &pool:exposure){const unsigned count=std::count(pool.begin(),pool.end(),true);per_pool.push_back(count);distinct+=count;}report["training"]["distinct_train_rows_exposed"]=distinct;report["training"]["train_rows_exposed_by_dataset_slot"]=per_pool;report["training"]["available_train_rows"]=320*exposure.size();}
    J signed_coverage={{"yaw_negative_large",0},{"yaw_positive_large",0},{"pitch_negative_large",0},{"pitch_positive_large",0},{"primary_positive",0},{"release_positive",0},{"opening_rows",0}};
    for(unsigned u=0;u<updates;++u)for(auto window:replay_windows(u,replay))for(unsigned t=0;t<window.rows;++t){const unsigned at=window.start+t;const auto &r=training_records(u)[window.episode*80+at];
        for(unsigned axis=0;axis<2;++axis){const float rate=r.observation.self[ai::AutoLookRateLimit]*std::tanh(r.label.controls[axis]);if(std::abs(rate)>=.3f){const std::string key=std::string(axis?"pitch_":"yaw_")+(rate>0?"positive_large":"negative_large");signed_coverage[key]=signed_coverage[key].get<unsigned>()+1;}}
        for(const auto [name,bit]:std::array{std::pair{"primary_positive",6U},std::pair{"release_positive",4U}})if(r.label.semantic_requests&(1U<<bit))signed_coverage[name]=signed_coverage[name].get<unsigned>()+1;
        if(at<16)signed_coverage["opening_rows"]=signed_coverage["opening_rows"].get<unsigned>()+1;}
    report["training"]["delivered_label_coverage"]=signed_coverage;
    if(paired){J step_means=J::array();for(unsigned u=0;u<updates;++u){std::array<double,2> sum{};unsigned count=0;J windows=J::array();
        for(auto window:replay_windows(u,replay)){windows.push_back({{"episode",window.episode},{"start",window.start},{"rows",window.rows}});
            for(unsigned t=0;t<window.rows;++t){const auto &r=training_records(u)[window.episode*80+window.start+t];for(unsigned axis=0;axis<2;++axis)sum[axis]+=r.label.controls[axis];++count;}}
        require(count==32,"Paired comparison changed supervised row budget");step_means.push_back({{"update",u},{"windows",windows},{"mean_look_latents",J{sum[0]/count,sum[1]/count}}});}
        report["training"]["optimizer_step_labels"]=step_means;}
    require(lstm_only||all_masks||mask>=1&&mask<=31,"Invalid activation mask");
    for(const auto &config:configs){if(!all_masks&&config.mask!=mask)continue;const auto began=Clock::now();std::string error;
        const auto waits_before=poll_wait.wait_count();const auto wait_seconds_before=poll_wait.wait_seconds();
        const curved::TypedLabOptions options{
            .input_view=input_view,.aim_only=aim_only,.center_heads=center_heads,.bow_only=bow_only,
            .look_loss_weight=look_loss_weight,
            .capture_readout_features=full_stack&&(fit_readouts||!standardized_file.empty()),
            .allow_secondary_raw_bank=resident_selector,.dense_distribution=dense_distribution};
        auto gpu=full_stack?curved::make_typed_gpu(error,updates>0,{},ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,options):curved::make_reduced_typed_gpu(error,updates>0,config.mask,{},direct_lstm_output,lstm_only,options);if(!gpu)throw std::runtime_error(error);gpu->configure_autonomous_training(false,true);
        std::vector<float> weights(2*graph.parameters),candidate(weights.size());if(full_stack)ai::initialize_typed_weights(weights,seed+983U*role);else ai::initialize_reduced_typed_weights(weights,seed+983U*role,config.mask,direct_lstm_output,lstm_only);
        if(!prefix_from.empty()){
            const auto file=inside(base,prefix_from);
            std::ifstream receipt(file.parent_path()/"results.json");J prior;receipt>>prior;const auto &ancestor=prior.at("results").at(0);
            const auto source_id=prior["protocol"].value("graph_id",std::string{});const bool source_full=source_id=="typed-full-three-lstm-mixed-fixed-v1";
            const bool source_direct=source_id=="typed-reduced-13590-768-lstm384-direct-v1";
            const bool source_sandwich=source_id=="typed-reduced-13590-768-lstm384-384-v1";
            require(source_full||source_direct||source_sandwich,"Unsupported prefix source graph");
            const auto &source_graph=source_full?ai::typed_graph:ai::reduced_graph(source_direct);
            require(fs::file_size(file)==2*source_graph.parameters*sizeof(float),"Prefix source byte count differs from its graph");
            std::vector<float> source(2*source_graph.parameters);std::ifstream stream(file,std::ios::binary);stream.read(reinterpret_cast<char*>(source.data()),source.size()*sizeof(float));
            require(bool(stream)&&(source_full?ai::valid_model_weights(source,ai::combat_model(ai::WeightSet::AutonomousTypedClocked)):ai::valid_reduced_typed_weights(source,source_direct)),"Invalid prefix source weights");
            const unsigned source_class=ancestor["class"].get<unsigned>();
            require(prior.value("completed",false)&&!prior["protocol"].value("lstm_only",false)&&prior["protocol"]["class"]==source_class&&(source_class==role||allow_prefix_class_transfer)&&source_class<ai::classes&&ancestor["configuration"]["mask"]==31&&ancestor["final_hash"]==hash(source)&&prior["input_ablation"]["name"]==ai::typed_input_view_name(input_view)&&ancestor["configuration"]["dense_neuron_counts"][0]==configuration(config)["dense_neuron_counts"][0],"Prefix source lineage, class, view, activation counts or digest differs");
            const unsigned words=2*graph.matrices[2].weights;
            require(words==2*source_graph.matrices[2].weights&&graph.matrices[0].rows==source_graph.matrices[0].rows&&graph.matrices[1].columns==source_graph.matrices[1].columns,"Prefix graph layouts differ");
            const auto before=hash(weights);std::copy_n(source.begin(),words,weights.begin());require(valid_weights(weights),"Transferred prefix violates full bank bounds");
            report["prefix_transfer"]={{"path",file.string()},{"source_hash",hash(source)},{"source_graph",prior["protocol"]["graph_id"]},{"matrices",2},{"real_parameters",words},
                {"source_class",source_class},{"destination_class",role},{"cross_class",source_class!=role},{"runtime_parameter_sharing",false},
                {"description","trained first Dense768 and LSTM384; remaining full-stack coefficients retain fresh initialization"},{"before_full_hash",before},{"after_full_hash",hash(weights)}};
        }
        if(final_dense_gain!=1){const auto &dense=graph.matrices[graph.final_dense_matrix];const unsigned start=2*dense.weights,words=2*dense.rows*(dense.columns+1);const auto before=hash(weights);
            for(unsigned i=0;i<words;++i)weights[start+i]=static_cast<float>(weights[start+i]*final_dense_gain);
            require(valid_weights(weights),"Final dense initialization gain exceeds existing coefficient bounds");
            report["final_dense_gain_intervention"]={{"gain",final_dense_gain},{"matrix",graph.final_dense_matrix},{"first_real_parameter",start},{"real_parameters",words},
                {"before_hash",before},{"after_hash",hash(weights)},{"scope","scaled final Dense384 coefficients and biases before activation; all other coefficients unchanged"}};}
        if(!weights_in.empty()){const auto file=inside(base,weights_in);require(fs::file_size(file)==weights.size()*sizeof(float),"Warm-start weight byte count differs from graph");std::ifstream stream(file,std::ios::binary);stream.read(reinterpret_cast<char*>(weights.data()),weights.size()*sizeof(float));require(bool(stream)&&valid_weights(weights),"Invalid warm-start weight bank");
            std::ifstream prior_file(file.parent_path()/"results.json");J prior;prior_file>>prior;const auto &source=prior.at("results").at(0);
            require(prior["protocol"]["graph_id"]==report["protocol"]["graph_id"]&&source["class"]==role&&source["configuration"]["mask"]==config.mask&&source["final_hash"]==hash(weights)&&source["configuration"]["dense_neuron_counts"]==configuration(config)["dense_neuron_counts"],"Warm-start lineage, activation counts or content differs");
            require(expand_view?prior["input_ablation"]["name"]=="archer-minimal":view_intervention||prior["input_ablation"]["name"]==report["input_ablation"]["name"],"Warm start changed the selected input view");
            const bool source_canonical=prior["training"].value("canonical_target_inputs",false);
            require(!fit_bow_readouts||!source_canonical||canonical_training,"Bow-only refitting must retain the source steering input route");
            if(source_canonical&&updates==0&&!fit_readouts){
                report["training"]["canonical_target_inputs"]=true;
                report["training"]["canonical_control_route_inherited"]=true;
            }
            require(!native||!prior["training"].value("canonical_target_inputs",false)||!selector_file.empty()||
                (focus_routing==curved::activation_lab_native::FocusRouting::Canonical&&constant_focus_query(weights,graph)),"Canonical-trained controls require a separate learned selector or a verified state-independent same-bank query with canonical routing");
            report["warm_start"]={{"path",file.string()},{"hash",hash(weights)},{"prior_accepted_updates",source["accepted"]},{"prior_objective",prior["training"]["objective"]},
                {"inference_only_input_view_intervention",view_intervention},{"source_input_view",prior["input_ablation"]["name"]},{"active_input_view",report["input_ablation"]["name"]}};
            if(expand_view){const auto before=hash(weights);const auto changed=ai::expand_typed_input_view(weights,graph,ai::TypedInputView::ArcherMinimal,input_view);require(valid_weights(weights),"Invalid expanded-view bank");
                report["input_view_expansion"]={{"source", "archer-minimal"},{"destination","archer-contacts"},{"before_hash",before},{"after_hash",hash(weights)},
                    {"input_complex_coefficients_zeroed",changed.input_complex_coefficients},{"pointer_complex_coefficients_zeroed",changed.pointer_complex_coefficients},
                    {"scope","new focus/velocity input coefficients and corresponding query rows begin at zero; ordinary defaults unchanged"}};}}
        J result{{"configuration",configuration(config)},{"class",role},{"device",gpu->device()},{"initial_hash",hash(weights)},{"accepted",0},{"rejected",0}};
        if(!focus_query_from.empty()){
            const auto file=inside(base,focus_query_from);std::ifstream metadata(file);J prior;metadata>>prior;
            const auto &source_result=prior.at("results").at(0),&fit=source_result.at("static_focus_fit"),&capsule=fit.at("constant_query_capsule");
            require(bool(metadata)&&prior.value("completed",false)&&source_result["class"]==role&&prior["protocol"]["class"]==role&&
                prior["input_ablation"]["name"]==ai::typed_input_view_name(input_view)&&fit["focus_query_input_weights_zero"].get<bool>()&&
                !fit["held_out_labels_used"].get<bool>()&&capsule["schema"]=="typed-constant-focus-query-v1","Query-source class, view, completion or training provenance differs");
            const auto biases=capsule.at("biases").get<std::vector<float>>();require(capsule["fnv1a64"]==hash(biases),"Query-capsule content digest differs");
            const auto before=hash(weights);const auto words=curved::activation_lab_native::install_constant_focus_biases(weights,graph,biases);
            require(valid_weights(weights),"Transferred query violates destination bank bounds");
            result["raw_initialized_hash"]=before;result["initial_hash"]=hash(weights);
            result["focus_query_transfer"]={{"path",file.string()},{"capsule_fnv1a64",hash(biases)},
                {"real_words",words},{"same_class",true},{"same_input_view",true},{"state_independent",true},{"all_other_blocks_unchanged",true}};
        }
        std::unique_ptr<curved::activation_lab::StandardizedReadout> standardized;
        if(!standardized_file.empty()){
            const auto file=inside(base,standardized_file);std::ifstream stream(file);J prior;stream>>prior;const auto &source=prior.at("results").at(0);const auto &mapping=source.at("readout_fit").at("standardized_readout");
            require(bool(stream)&&prior.value("completed",false)&&prior["protocol"]["graph_id"]==report["protocol"]["graph_id"]&&source["class"]==role&&source["configuration"]["mask"]==config.mask&&
                prior["input_ablation"]["name"]==report["input_ablation"]["name"]&&mapping["source_weights_hash"]==hash(weights)&&!mapping.value("held_out_labels_used",true),"Standardized readout bank, class, view, graph identity or training-only provenance differs");
            require(!prior["training"].value("canonical_target_inputs",false)||step_probe||(focus_routing==curved::activation_lab_native::FocusRouting::Canonical&&(!selector_file.empty()||constant_focus_query(weights,graph))),"Canonical standardized heads require canonical inputs and a separate selector or verified constant same-bank query");
            standardized=std::make_unique<curved::activation_lab::StandardizedReadout>(curved::activation_lab::StandardizedReadout::load(mapping));
            result["standardized_readout_source"]={{"path",file.string()},{"source_bank_hash",hash(weights)},{"execution",mapping["execution"]}};
        }
        const auto &control_matrix=graph.matrices[graph.head_matrix];const unsigned frozen_words=2*(control_matrix.weights+4*(control_matrix.columns+1));
        result["focus_query_input_weights_all_zero"]=constant_focus_query(weights,graph);
        const auto frozen_hash=bow_only||calibrate_bow?hash(std::span<const float>(weights).first(frozen_words)):std::string{};
        const auto progress=[&](std::string_view phase,unsigned accepted,unsigned episodes=0){save(output/"progress.json",{
            {"phase",phase},{"accepted_updates",accepted},{"planned_updates",updates},{"native_episodes_completed",episodes},{"native_episodes_planned",native?native_episodes*(activation_study?2:1):0},
            {"input_view",ai::typed_input_view_name(input_view)},{"objective",fit_readouts?"frozen-readout-fit":bow_only?"bow-only":aim_only?"aim-only":"joint"},{"teacher_bow",teacher_bow},
            {"checkpoint_saved",fs::exists(output/"final-weights.f32")}});};
        const auto &head=graph.matrices[graph.head_matrix];const unsigned value=2*(head.weights+(ai::typed_head_rows-1)*(head.columns+1));
        std::vector<float> original_value(weights.begin()+value,weights.begin()+value+2*(head.columns+1));std::uint64_t revision=1;
        progress("initial_teacher_validation",0);
        if(!benchmark){result["before_train"]=evaluate(*gpu,weights,revision,records,0,standardized.get());result["before_held_out"]=evaluate(*gpu,weights,revision,records,4,standardized.get());}
        if(!benchmark)for(const auto &extra:auxiliary_records)result["before_auxiliary"].push_back({{"train",evaluate(*gpu,weights,revision,extra,0,standardized.get())},{"held_out",evaluate(*gpu,weights,revision,extra,4,standardized.get())}});
        if(initial_probes&&!benchmark){progress("initial_phase_probes",0);result["initial_capability_probes"]=ai::typed_activation_probe_metrics(weights,config.mask,records,probe_samples,direct_lstm_output,lstm_only,input_view,dense_distribution?&*dense_distribution:nullptr);}
        if(!ready.empty())save(inside(base,ready),{{"ready",true},{"mask",config.mask},{"gpu_buffer_bytes",gpu->autonomous_allocated_bytes()}});
        if(!start_file.empty()){const auto marker=inside(base,start_file);const auto deadline=Clock::now()+std::chrono::seconds(300);while(!fs::exists(marker)){require(Clock::now()<deadline,"Benchmark start barrier timed out");std::this_thread::sleep_for(std::chrono::milliseconds(5));}}
        const auto train_began=Clock::now();J losses=J::array();
        for(unsigned u=0;u<updates;++u){std::vector<ai::AutonomousSequence> sequences;for(auto window:replay_windows(u,replay))sequences.push_back(*training_sequence(*gpu,weights,revision,training_records(u),window));
            require(gpu->submit_autonomous_training_batch(weights,sequences,role,revision),"Reduced training submission rejected");wait_gpu([&]{return gpu->read_autonomous_training(candidate);});
            const auto d=gpu->autonomous_training_diagnostics();require(d.valid&&d.values[ai::AutoTrainDemonstrationSteps]==32&&d.values[ai::AutoTrainSteps]==0,"Invalid supervised batch metrics");
            require(valid_weights(candidate),"Nonfinite or invalid graph candidate");gpu->commit_autonomous_update(++revision);weights.swap(candidate);
            losses.push_back(d.values[ai::AutoTrainDemonstrationLoss]);result["accepted"]=u+1;
            progress("training",u+1);
        }
        result["gpu_training_seconds"]=std::chrono::duration<double>(Clock::now()-train_began).count();
        const auto head_fit_began=Clock::now();
        if(fit_readouts){progress("fitting_frozen_readout_heads",0);result["readout_fit"]=fit_readout_heads(*gpu,weights,revision,records,auxiliary_records,graph,readout_floor,readout_l2,bounded_l2,all_offered,fit_bow_readouts,readout_negative_weight,fit_standardized);++revision;
            if(fit_standardized)standardized=std::make_unique<curved::activation_lab::StandardizedReadout>(curved::activation_lab::StandardizedReadout::load(result["readout_fit"]["standardized_readout"]));}
        if(fit_readouts)result["frozen_head_fit_seconds"]=std::chrono::duration<double>(Clock::now()-head_fit_began).count();
        if(static_focus_fit){progress("fitting_static_focus_query",0);result["static_focus_fit"]=fit_static_focus_query(weights,graph,records,auxiliary_records,input_view);++revision;}
        if(calibrate_bow){progress("training_only_bow_bias_calibration",0);result["bow_bias_calibration"]=calibrate_bow_biases(*gpu,weights,revision,records,graph,balance_bow_labels,threshold_bow);++revision;
            require(ai::valid_reduced_typed_weights(weights,direct_lstm_output,lstm_only),"Calibrated bow biases exceed valid bank bounds");}
        const double train_seconds=std::chrono::duration<double>(Clock::now()-train_began).count();result["train_seconds"]=train_seconds;result["updates_per_second"]=updates?J(updates/train_seconds):J(nullptr);
        result["training_loss_by_update"]=losses;result["final_hash"]=hash(weights);result["value_head_unchanged"]=std::equal(original_value.begin(),original_value.end(),weights.begin()+value);require(result["value_head_unchanged"].get<bool>(),"Supervised lab trained value head");
        if(bow_only||calibrate_bow){const auto after=hash(std::span<const float>(weights).first(frozen_words));require(after==frozen_hash,"Bow-only training changed backbone/look/movement coefficients");
            result["frozen_aim"]={{"real_parameters",frozen_words},{"before_fnv1a64",frozen_hash},{"after_fnv1a64",after},{"bitwise_unchanged",true}};}
        if(!benchmark){progress("held_out_validation",updates);result["after_train"]=evaluate(*gpu,weights,revision,records,0,standardized.get());result["after_held_out"]=evaluate(*gpu,weights,revision,records,4,standardized.get());if(probes){progress("phase_probes",updates);result["capability_probes"]=ai::typed_activation_probe_metrics(weights,config.mask,records,probe_samples,direct_lstm_output,lstm_only,input_view,dense_distribution?&*dense_distribution:nullptr);}}
        if(!benchmark)for(const auto &extra:auxiliary_records)result["after_auxiliary"].push_back({{"train",evaluate(*gpu,weights,revision,extra,0,standardized.get())},{"held_out",evaluate(*gpu,weights,revision,extra,4,standardized.get())}});
        if(step_probe){progress("counterfactual_step_response",0);
            const auto run=[&](std::span<const ai::AutonomousInput> inputs,std::span<ai::AutonomousOutput> outputs){
                infer(*gpu,weights,revision,inputs,outputs);
                if(standardized){std::vector<float> features(inputs.size()*curved::activation_lab::StandardizedReadout::width);
                    wait_gpu([&]{return gpu->read_autonomous_readout_features(features);});
                    for(unsigned i=0;i<outputs.size();++i)standardized->apply(std::span(features).subspan(i*curved::activation_lab::StandardizedReadout::width,curved::activation_lab::StandardizedReadout::width),outputs[i]);}
            };
            result["counterfactual_step_response"]=curved::activation_lab::pitch_step_response(records.front(),graph,run);
        }
        if(save_weights) {
            fs::create_directories(output);const auto path=output/"final-weights.f32";
            std::ofstream stream(path,std::ios::binary);stream.write(reinterpret_cast<const char*>(weights.data()),static_cast<std::streamsize>(weights.size()*sizeof(float)));stream.close();
            require(bool(stream),"Cannot save tool-only trained weights");
            result["saved_weights"]={{"path",path.string()},{"format","raw-fp32-little-endian"},{"real_parameters",weights.size()},{"bytes",weights.size()*sizeof(float)},{"hash_fnv1a64",hash(weights)},{"player_checkpoint_compatible",false}};
        }
        if(save_weights){report["completed"]=false;report["results"]={result};save(output/"results.json",report);report["results"]=J::array();}
        if(native){
            std::vector<float> selector_weights;
            if(!selector_file.empty()) {
                const auto file=inside(base,selector_file);require(fs::file_size(file)==weights.size()*sizeof(float),"Selector graph byte count differs");
                selector_weights.resize(weights.size());std::ifstream stream(file,std::ios::binary);stream.read(reinterpret_cast<char*>(selector_weights.data()),selector_weights.size()*sizeof(float));
                require(bool(stream)&&valid_weights(selector_weights),"Invalid separate selector coefficients");
                std::ifstream receipt(file.parent_path()/"results.json");J prior;receipt>>prior;const auto &source=prior.at("results").at(0);
                require(prior.value("completed",false)&&prior["protocol"]["graph_id"]==report["protocol"]["graph_id"]&&source["class"]==role&&source["configuration"]["mask"]==config.mask&&source["configuration"]["dense_neuron_counts"]==configuration(config)["dense_neuron_counts"]&&
                    source["final_hash"]==hash(selector_weights)&&prior["input_ablation"]["name"]==ai::typed_input_view_name(input_view)&&!prior["training"].value("canonical_target_inputs",false),"Separate selector lineage, class, view or digest differs");
                result["separate_selector"]={{"path",file.string()},{"hash",hash(selector_weights)},{"frozen",true},{"own_recurrent_state",true},{"real_parameters",selector_weights.size()}};
            }
            if(activation_study){result["native_suites"]=J::array();unsigned completed=0;
                for(const auto &native_case:{std::string("foundation"),std::string("contacts")}){
                    progress("native_evaluation",updates,completed);
                    auto outcome=curved::activation_lab_native::evaluate(root,role,*gpu,weights,revision,native_episodes,eval_seed,native_case,true,false,false,
                        [&](unsigned done){progress("native_evaluation",updates,completed+done);},false,false,focus_routing);
                    require(outcome["updates"]==0&&!outcome["teacher_enabled"].get<bool>(),"Activation-study native case was not frozen and independent");
                    result["native_suites"].push_back({{"scenario",native_case},{"outcome",std::move(outcome)}});completed+=native_episodes;
                }
            }else{progress("native_evaluation",updates);result["native_frozen"]=curved::activation_lab_native::evaluate(root,role,*gpu,weights,revision,native_episodes,eval_seed,scenario,direct_lstm_output,lstm_only,teacher_bow,[&](unsigned done){progress("native_evaluation",updates,done);},corrective_starts,full_stack,focus_routing,selector_weights,siege_experiment,resident_selector,ignore_focus_marker,standardized.get(),head_diagnostic);}
        }
        result["declared_gpu_buffer_bytes"]=gpu->autonomous_allocated_bytes();result["peak_process_ram_bytes"]=peak_ram();result["total_seconds"]=std::chrono::duration<double>(Clock::now()-began).count();
        result["gpu_poll_wait"]={{"mode",report["protocol"]["gpu_poll_wait"]},{"calls",poll_wait.wait_count()-waits_before},{"seconds",poll_wait.wait_seconds()-wait_seconds_before}};
        report["results"].push_back(result);save(output/"results.json",report);std::cout<<"Completed mask"<<config.mask<<" updates"<<updates<<" train_seconds"<<train_seconds<<'\n'<<std::flush;
        progress("complete",updates,native?native_episodes*(activation_study?2:1):0);
    }
    report["completed"]=true;save(output/"results.json",report);return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
