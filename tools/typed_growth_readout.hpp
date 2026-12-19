#pragma once
#include "ai/typed_policy.hpp"
#include "ai/combat_models.hpp"
#include "typed_readout_fit.hpp"
#include <nlohmann/json.hpp>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace curved::typed_growth {
namespace ai=combat_ai;
using Json=nlohmann::json;
struct ReadoutRow {
    std::vector<double> features;
    ai::AutonomousBehavior label{};
    std::uint32_t eligible=0;
};
struct ReadoutFitOptions {
    // Empty selects every non-critic real row, matching the legacy call.
    std::vector<unsigned> head_rows{};
    double negative_weight=.125;
    bool restore_request_class_mass=false;
    bool adapt_penalty_to_bounds=true;
};
// Features must be captured at graph.head.input. In particular, a nonlinear
// Dense4's outgoing vector is different from the recurrent memory vector.
class ReadoutCache {
public:
    void note_available(const ai::AutonomousObservation &observation,const ai::AutonomousBehavior &label) {
        ++available_rows_;const auto mask=ai::typed_request_mask(observation);
        for(unsigned k=0;k<ai::typed_requests;++k)if(mask&(1U<<k)) {
            ++available_eligible_[k];available_positive_[k]+=bool(label.semantic_requests&(1U<<k));
        }
    }
    void append(std::span<const float> weights,const ai::TypedGraph &graph,
                const ai::AutonomousObservation &observation,const ai::AutonomousBehavior &label,
                const ai::AutonomousOutput &output,std::span<const float> features) {
        const auto &head=graph.matrices[graph.head_matrix];
        if(features.size()!=2*head.columns || weights.size()!=2*graph.parameters)
            throw std::invalid_argument("Growth readout capture has the wrong graph dimensions");
        for(float x:features)if(!std::isfinite(x))throw std::runtime_error("Nonfinite captured readout feature");
        for(unsigned row=0;row<ai::typed_head_rows;++row) {
            const unsigned start=2*(head.weights+row*(head.columns+1));
            double predicted=weights[start+features.size()];
            for(unsigned j=0;j<features.size();++j)predicted+=weights[start+j]*double(features[j]);
            const double actual=row<4?(row%2?output.heads[row/2].imag():output.heads[row/2].real()):
                row<4+ai::typed_requests?output.request_logits[row-4]:output.heads.back().real();
            if(!std::isfinite(actual)||!std::isfinite(predicted))throw std::runtime_error("Nonfinite real head reconstruction");
            reconstruction_error_=std::max(reconstruction_error_,std::abs(actual-predicted));
            // An absolute plus relative bound permits normal FP32 accumulation
            // while rejecting incorrect feature coordinates, including Dense4.
            if(std::abs(actual-predicted)>1.e-4+2.e-5*std::abs(actual))
                throw std::runtime_error("Captured features do not reconstruct the actual GPU heads");
        }
        ReadoutRow row;row.features.reserve(features.size()+1);row.features.push_back(1);
        for(float x:features)row.features.push_back(x);
        row.label=label;row.eligible=ai::typed_request_mask(observation);rows_.push_back(std::move(row));
    }
    std::size_t size()const{return rows_.size();}
    Json fit(std::span<float> weights,const ai::TypedGraph &graph,double floor=.05,double penalty=.01,double negative_weight=.125)const {
        ReadoutFitOptions options;options.negative_weight=negative_weight;
        return fit_impl(weights,graph,options,floor,penalty,false);
    }
    Json fit(std::span<float> weights,const ai::TypedGraph &graph,const ReadoutFitOptions &options,double floor=.05,double penalty=.01)const {
        return fit_impl(weights,graph,options,floor,penalty,true);
    }
private:
    Json fit_impl(std::span<float> weights,const ai::TypedGraph &graph,const ReadoutFitOptions &options,
                  double floor,double penalty,bool diagnostics)const {
        const double negative_weight=options.negative_weight;
        if(rows_.empty()||!std::isfinite(floor)||floor<=0||!std::isfinite(penalty)||penalty<=0||
           !std::isfinite(negative_weight)||negative_weight<=0)
            throw std::invalid_argument("Invalid growth readout fit input");
        std::array<bool,ai::typed_head_rows-1> selected{};std::vector<unsigned> selected_rows;
        if(options.head_rows.empty())selected.fill(true);
        else for(unsigned row:options.head_rows) {
            if(row>=selected.size()||selected[row])throw std::invalid_argument("Readout head rows must be unique non-critic real rows");
            selected[row]=true;
        }
        std::uint32_t selected_mask=0;
        for(unsigned row=0;row<selected.size();++row)if(selected[row]){selected_rows.push_back(row);selected_mask|=1U<<row;}
        const auto &head=graph.matrices[graph.head_matrix];const unsigned columns=2*head.columns;
        if(rows_.front().features.size()!=columns+1||weights.size()!=2*graph.parameters)throw std::invalid_argument("Readout cache graph differs");
        std::vector<double> mean(columns+1),scale(columns+1,1),deviation;
        for(unsigned j=1;j<=columns;++j) {
            for(const auto &r:rows_)mean[j]+=r.features[j];mean[j]/=rows_.size();double variance=0;
            for(const auto &r:rows_)variance+=std::pow(r.features[j]-mean[j],2);
            const double sd=std::sqrt(variance/rows_.size());deviation.push_back(sd);scale[j]=std::max(floor,sd);
        }
        Json fits=Json::array();std::vector<std::pair<unsigned,std::vector<float>>> fitted;
        // The critic is deliberately excluded from supervised fitting. Query
        // heads are learned by the normal eligible pointer loss, not this fit.
        for(unsigned h=0;h<ai::typed_head_rows-1;++h) {
            if(!selected[h])continue;
            const bool logistic=h>=4;const unsigned request=logistic?h-4:0;
            std::vector<readout_fit::Sample> samples;unsigned positives=0;
            for(const auto &r:rows_) {
                if(logistic&&!(r.eligible&(1U<<request)))continue;
                const double target=logistic?double(bool(r.label.semantic_requests&(1U<<request))):r.label.controls[h];
                std::vector<double> x=r.features;
                for(unsigned j=1;j<=columns;++j)x[j]=(x[j]-mean[j])/scale[j];
                samples.push_back({std::move(x),target,logistic&&target==0?negative_weight:1.});
                positives+=target==1;
            }
            if(samples.empty()){
                Json skipped{{"head",h},{"eligible_rows",0},{"unchanged",true}};
                if(diagnostics&&logistic)skipped["request_weighting"]={{"available_eligible_rows",available_eligible_[request]},
                    {"available_positive_rows",available_positive_[request]},{"cached_eligible_rows",0},
                    {"restore_class_mass_requested",options.restore_request_class_mass},{"class_mass_correction_applied",false}};
                fits.push_back(std::move(skipped));continue;
            }
            if(logistic&&options.restore_request_class_mass&&
               (!available_eligible_[request]||positives>available_positive_[request]||
                samples.size()-positives>available_eligible_[request]-available_positive_[request]))
                throw std::invalid_argument("Class-mass restoration requires full available counts containing cached classes");
            const bool constant=logistic&&(positives==0||positives==samples.size());
            if(constant&&available_positive_[request]>0&&available_positive_[request]<available_eligible_[request]) {
                // Sparse sampling must never turn a rare positive Use, Mount
                // or Release label into an apparent always-negative head.
                Json skipped{{"head",h},{"eligible_rows",samples.size()},{"positive_rows",positives},
                    {"unchanged",true},{"skipped_due_to_missing_cached_label",true},
                    {"available_eligible_rows",available_eligible_[request]},{"available_positive_rows",available_positive_[request]}};
                if(diagnostics)skipped["request_weighting"]={{"cached_eligible_rows",samples.size()},
                    {"cached_positive_rows",positives},{"cached_negative_rows",samples.size()-positives},
                    {"available_eligible_rows",available_eligible_[request]},{"available_positive_rows",available_positive_[request]},
                    {"available_negative_rows",available_eligible_[request]-available_positive_[request]},
                    {"restore_class_mass_requested",options.restore_request_class_mass},{"class_mass_correction_applied",false},
                    {"reason","Missing cached class; preserve existing head"}};
                fits.push_back(std::move(skipped));
                continue;
            }
            Json weighting;
            if(logistic) {
                const unsigned cached=static_cast<unsigned>(samples.size()),negative=cached-positives;
                const unsigned available=available_eligible_[request],available_positive=available_positive_[request];
                const unsigned available_negative=available-available_positive;
                double positive_multiplier=1,negative_multiplier=negative_weight;
                if(options.restore_request_class_mass) {
                    if(!available||positives>available_positive||negative>available_negative)
                        throw std::invalid_argument("Class-mass restoration requires full available counts containing cached classes");
                    positive_multiplier=positives?(double(available_positive)/available)/(double(positives)/cached):0;
                    negative_multiplier=negative?negative_weight*((double(available_negative)/available)/(double(negative)/cached)):0;
                    for(auto &sample:samples)sample.weight=sample.target>0?positive_multiplier:negative_multiplier;
                }
                const double positive_mass=double(positives)/cached*positive_multiplier;
                const double negative_mass=double(negative)/cached*negative_multiplier;
                weighting={{"negative_weight",negative_weight},{"available_eligible_rows",available},
                    {"available_positive_rows",available_positive},{"available_negative_rows",available_negative},
                    {"cached_eligible_rows",cached},{"cached_positive_rows",positives},{"cached_negative_rows",negative},
                    {"positive_multiplier",positive_multiplier},{"negative_multiplier",negative_multiplier},
                    {"restore_class_mass_requested",options.restore_request_class_mass},
                    {"class_mass_correction_applied",options.restore_request_class_mass},
                    {"weighted_positive_loss_mass",positive_mass},{"weighted_negative_loss_mass",negative_mass},
                    {"weighted_total_loss_mass",positive_mass+negative_mass},
                    {"target_available_positive_mass",available?Json(double(available_positive)/available):Json(nullptr)},
                    {"target_available_negative_mass",available?Json(negative_weight*double(available_negative)/available):Json(nullptr)}};
            }
            readout_fit::RawResult result;
            if(constant) {
                const auto fit=readout_fit::fit_constant(samples);result.raw.assign(columns+1,0);result.raw[0]=fit.intercept;
                result.standardized.loss=fit.loss;result.standardized.max_gradient=fit.projected_gradient;
            }else result=readout_fit::fit_raw(samples,mean,scale,penalty,logistic,options.adapt_penalty_to_bounds);
            std::vector<float> raw(columns+1);
            for(unsigned j=0;j<columns;++j)raw[j]=static_cast<float>(result.raw[j+1]);
            raw[columns]=static_cast<float>(result.raw[0]);
            for(float x:raw)if(!std::isfinite(x)||std::abs(x)>8)
                throw std::runtime_error("Fitted real head violates native coefficient bounds");
            fitted.emplace_back(h,std::move(raw));
            Json head_fit{{"head",h},{"eligible_rows",samples.size()},{"positive_rows",logistic?Json(positives):Json(nullptr)},
                {"constant",constant},{"iterations",result.standardized.iterations},{"loss",result.standardized.loss},
                {"gradient_max",result.standardized.max_gradient},{"selected_penalty",result.penalty}};
            if(diagnostics) {
                if(logistic)head_fit["request_weighting"]=std::move(weighting);
                head_fit["requested_penalty"]=penalty;head_fit["penalty_trials"]=result.penalty_trials;
                head_fit["penalty_mode"]=constant?"intercept-only half-count smoothing":options.adapt_penalty_to_bounds?"adapt-to-native-bounds":"fixed";
            }
            fits.push_back(std::move(head_fit));
        }
        const auto before=ai::hash_bytes(std::as_bytes(std::span<const float>(weights)));
        for(const auto &[row,raw]:fitted) {
            const auto start=2*(head.weights+row*(head.columns+1));
            std::copy(raw.begin(),raw.end(),weights.begin()+start);
        }
        std::sort(deviation.begin(),deviation.end());
        Json summary{{"method","training-only convex fit on actual graph.head.input GPU features"},
            {"held_out_labels_used",false},{"rows",rows_.size()},{"features",columns},
            {"available_training_rows",available_rows_},{"available_request_eligible",available_eligible_},{"available_request_positive",available_positive_},
            {"maximum_gpu_head_reconstruction_error",reconstruction_error_},
            {"feature_sd_min",deviation.front()},{"feature_sd_median",deviation[columns/2]},
            {"feature_sd_max",deviation.back()},{"columns_below_floor",std::count_if(deviation.begin(),deviation.end(),[&](double x){return x<floor;})},
            {"before_fnv1a64",before},{"after_fnv1a64",ai::hash_bytes(std::as_bytes(std::span<const float>(weights)))},
            {"critic_trained",false},{"pointer_fit","normal GPU supervised pointer objective"},{"heads",fits}};
        if(diagnostics)summary["fit_options"]={{"selected_head_rows",selected_rows},{"head_row_mask",selected_mask},
            {"negative_weight",negative_weight},{"restore_request_class_mass",options.restore_request_class_mass},
            {"class_mass_scope","Restore full-available eligible class mass and data/L2 scale; feature-dependent cache is not conditionally unbiased"},
            {"adapt_penalty_to_bounds",options.adapt_penalty_to_bounds},{"requested_penalty",penalty},
            {"all_other_weights_preserved",true},{"critic_trainable",false}};
        return summary;
    }
private:
    std::vector<ReadoutRow> rows_;
    unsigned available_rows_=0;
    std::array<unsigned,ai::typed_requests> available_eligible_{},available_positive_{};
    double reconstruction_error_=0;
};
} // namespace curved::typed_growth
