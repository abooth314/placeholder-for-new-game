#include "../tools/typed_growth_readout.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace ai=curved::combat_ai;
namespace growth=curved::typed_growth;
using Json=nlohmann::json;
constexpr unsigned mount_row=9;
void fit_require(bool condition,const char *message) {
    if(!condition)throw std::runtime_error(std::string("Readout options: ")+message);
}
template<class F>void fit_rejects(F call,const char *message) {
    bool rejected=false;try{call();}catch(const std::exception &){rejected=true;}fit_require(rejected,message);
}
struct FitFixture {
    ai::TypedGraph graph{};
    std::vector<float> weights;
    growth::ReadoutCache cache;
    FitFixture() {
        graph.matrix_count=1;graph.head_matrix=0;graph.parameters=2*ai::typed_head_rows;
        auto &head=graph.matrices[0];head.kind=ai::TypedMatrixKind::Real;head.rows=ai::typed_head_rows;head.columns=1;
        weights.resize(2*graph.parameters);
        for(unsigned row=0;row<ai::typed_head_rows;++row) {
            weights[4*row]=.03f*(row+1);weights[4*row+1]=-.02f;
            weights[4*row+2]=.01f*(row+1);weights[4*row+3]=-.0f;
        }
    }
    static ai::AutonomousObservation observation() {
        ai::AutonomousObservation result;result.weapon_mask=0;result.trigger_mask=1U<<ai::AutoMount;return result;
    }
    static ai::AutonomousBehavior label(bool positive) {
        ai::AutonomousBehavior result;if(positive)result.semantic_requests=1U<<ai::AutoMount;return result;
    }
    void available(unsigned positives,unsigned negatives) {
        const auto obs=observation();for(unsigned i=0;i<positives+negatives;++i)cache.note_available(obs,label(i<positives));
    }
    void append(bool positive,float feature=0) {
        const std::array<float,2> features{feature,0};ai::AutonomousOutput output;
        for(unsigned row=0;row<ai::typed_head_rows;++row) {
            const float value=weights[4*row]*feature+weights[4*row+2];
            if(row<4) {if(row%2)output.heads[row/2].imag(value);else output.heads[row/2].real(value);}
            else if(row<ai::typed_head_rows-1)output.request_logits[row-4]=value;
            else output.heads.back().real(value);
        }
        cache.append(weights,graph,observation(),label(positive),output,features);
    }
};
growth::ReadoutFitOptions mount_options(double alpha=.125,bool corrected=false) {
    growth::ReadoutFitOptions result;result.head_rows={mount_row};result.negative_weight=alpha;
    result.restore_request_class_mass=corrected;result.adapt_penalty_to_bounds=false;return result;
}
void other_rows_exact(const std::vector<float> &before,const std::vector<float> &after) {
    fit_require(before.size()==after.size(),"bank size changed");
    for(unsigned word=0;word<before.size();++word)if(word<4*mount_row||word>=4*mount_row+3)
        fit_require(std::bit_cast<std::uint32_t>(before[word])==std::bit_cast<std::uint32_t>(after[word]),
                    "unselected row, critic, or imaginary bias changed");
}
const Json &head(const Json &result) {
    fit_require(result.at("heads").size()==1&&result.at("heads").at(0).at("head")==mount_row,"selected head mask was not honored");
    return result.at("heads").at(0);
}
void class_mass_and_intercepts() {
    FitFixture fixture;fixture.available(10,90);
    for(unsigned t=0;t<8;++t)fixture.append(t<4);
    const auto original=fixture.weights;
    auto weighted=original;const auto weighted_report=fixture.cache.fit(weighted,fixture.graph,mount_options());
    fit_require(std::abs(weighted[4*mount_row+2]-std::log(8.))<2.e-6,"uncorrected intercept does not have8:1 weighted odds");
    other_rows_exact(original,weighted);
    auto corrected=original;const auto corrected_report=fixture.cache.fit(corrected,fixture.graph,mount_options(.125,true));
    const auto &mass=head(corrected_report).at("request_weighting");
    fit_require(std::abs(mass.at("positive_multiplier").get<double>()-.2)<1.e-12,"positive importance multiplier differs");
    fit_require(std::abs(mass.at("negative_multiplier").get<double>()-.225)<1.e-12,"negative importance multiplier differs");
    fit_require(std::abs(mass.at("weighted_positive_loss_mass").get<double>()-.1)<1.e-12&&
                std::abs(mass.at("weighted_negative_loss_mass").get<double>()-.1125)<1.e-12,
                "available class mass or loss/L2 scale was not restored");
    fit_require(std::abs(corrected[4*mount_row+2]-std::log(8./9.))<2.e-6,"corrected intercept differs from available weighted odds");
    other_rows_exact(original,corrected);
    auto neutral=original;const auto neutral_report=fixture.cache.fit(neutral,fixture.graph,mount_options(1,true));
    fit_require(std::abs(neutral[4*mount_row+2]-std::log(1./9.))<2.e-6,"unweighted corrected intercept differs from10% prevalence");
    other_rows_exact(original,neutral);
    fit_require(neutral_report.at("fit_options").at("head_row_mask")==1U<<mount_row,"reported row mask differs");
    fit_require(head(neutral_report).at("selected_penalty")==.01&&head(neutral_report).at("penalty_mode")=="fixed"&&
                head(neutral_report).at("penalty_trials").size()==1,"fixed penalty mode/trials not reported");
    fit_require(head(weighted_report).at("request_weighting").at("class_mass_correction_applied")==false,
                "legacy-compatible weighting was falsely marked corrected");
}
Json legacy_fields(Json report) {
    report.erase("fit_options");
    for(auto &fit:report["heads"])for(const char *key:{"request_weighting","requested_penalty","penalty_trials","penalty_mode"})fit.erase(key);
    return report;
}
void full_cache_and_legacy_defaults() {
    FitFixture fixture;fixture.available(10,90);for(unsigned i=0;i<100;++i)fixture.append(i<10);
    auto legacy=fixture.weights,ordinary=fixture.weights,corrected=fixture.weights;
    const auto old_report=fixture.cache.fit(legacy,fixture.graph);
    growth::ReadoutFitOptions options;
    const auto new_report=fixture.cache.fit(ordinary,fixture.graph,options);
    options.restore_request_class_mass=true;
    const auto full_report=fixture.cache.fit(corrected,fixture.graph,options);
    fit_require(legacy==ordinary&&legacy==corrected,"default or full-cache correction changed coefficients");
    fit_require(old_report==legacy_fields(new_report)&&old_report==legacy_fields(full_report),"legacy JSON fields changed");
    const auto &fits=full_report.at("heads");
    for(const auto &fit:fits)if(fit.at("head")==mount_row) {
        const auto &mass=fit.at("request_weighting");
        fit_require(mass.at("positive_multiplier")==1&&mass.at("negative_multiplier")==.125,"full-cache correction is not identity");
    }
}
void rare_guard_and_constant_labels() {
    for(bool missing_positive:{true,false}) {
        FitFixture fixture;fixture.available(5,5);for(unsigned i=0;i<4;++i)fixture.append(!missing_positive);
        const auto original=fixture.weights;const auto report=fixture.cache.fit(fixture.weights,fixture.graph,mount_options(.125,true));
        fit_require(fixture.weights==original&&head(report).at("skipped_due_to_missing_cached_label")==true,
                    "missing cached class overwrote rare-label head");
        fit_require(head(report).at("request_weighting").at("class_mass_correction_applied")==false,
                    "incomplete class cache claimed correction");
    }
    FitFixture constant;constant.available(0,20);for(unsigned i=0;i<5;++i)constant.append(false);
    const auto report=constant.cache.fit(constant.weights,constant.graph,mount_options(.125,true));
    fit_require(head(report).at("constant")==true,"genuine single-label head was not identified");
    fit_require(std::abs(constant.weights[4*mount_row+2]-std::log(.5/(5*.125+.5)))<2.e-6,
                "existing half-count smoothing changed");
}
void validation_and_penalty_modes() {
    FitFixture fixture;fixture.available(4,4);for(unsigned i=0;i<8;++i)fixture.append(i<4);
    const auto original=fixture.weights;
    for(const auto rows:{std::vector<unsigned>{9,9},std::vector<unsigned>{25},std::vector<unsigned>{26},
                         std::vector<unsigned>{std::numeric_limits<unsigned>::max()}}) {
        auto options=mount_options();options.head_rows=rows;
        fit_rejects([&]{(void)fixture.cache.fit(fixture.weights,fixture.graph,options);},"malformed/critic head mask admitted");
        fit_require(fixture.weights==original,"invalid mask partially changed bank");
    }
    auto bad=mount_options();bad.negative_weight=std::numeric_limits<double>::quiet_NaN();
    fit_rejects([&]{(void)fixture.cache.fit(fixture.weights,fixture.graph,bad);},"nonfinite negative weight admitted");
    bad.negative_weight=0;
    fit_rejects([&]{(void)fixture.cache.fit(fixture.weights,fixture.graph,bad);},"zero negative weight admitted");
    FitFixture unknown;unknown.append(true);unknown.append(false);
    fit_rejects([&]{(void)unknown.cache.fit(unknown.weights,unknown.graph,mount_options(.125,true));},"unknown full class mass admitted");
    FitFixture impossible;impossible.available(1,1);impossible.append(true);impossible.append(true);impossible.append(false);
    fit_rejects([&]{(void)impossible.cache.fit(impossible.weights,impossible.graph,mount_options(.125,true));},"cache larger than available class admitted");
    FitFixture steep;steep.available(4,4);for(unsigned i=0;i<8;++i)steep.append(i<4,i<4?.005f:-.005f);
    const auto saved=steep.weights;auto options=mount_options(1);
    fit_rejects([&]{(void)steep.cache.fit(steep.weights,steep.graph,options);},"fixed penalty silently adapted to native bounds");
    fit_require(steep.weights==saved,"infeasible fixed penalty partially changed bank");
    options.adapt_penalty_to_bounds=true;const auto report=steep.cache.fit(steep.weights,steep.graph,options);
    fit_require(head(report).at("selected_penalty").get<double>()>.01&&head(report).at("penalty_trials").size()>1,
                "adaptive bound ladder did not expose changed penalty/trials");
    other_rows_exact(saved,steep.weights);
}
} // namespace

void typed_growth_readout_options_tests() {
    class_mass_and_intercepts();full_cache_and_legacy_defaults();rare_guard_and_constant_labels();validation_and_penalty_modes();
}
