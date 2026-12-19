#include "ai/typed_activation_distribution.hpp"
#include "ai/typed_policy.hpp"
#include "app/typed_gpu_program.hpp"
#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
namespace ai=curved::combat_ai;
using Distribution=ai::TypedActivationDistribution;
using Counts=Distribution::Counts;
unsigned checks=0;
void require(bool value,const char *message) { ++checks;if(!value) throw std::runtime_error(message); }
template<class F> void rejects(F action,const char *message) {
    bool rejected=false;
    try {action();} catch(const std::invalid_argument&) {rejected=true;}
    require(rejected,message);
}

void explicit_examples() {
    // Hand-counted irregular groups: rows 0, [1..3], [4..6]. Repeated
    // cumulative ends must never allocate a row to the two zero groups.
    const Distribution d(7,{1,0,3,0,3});
    require(d.width()==7 && d.counts()==Counts{1,0,3,0,3},"Custom counts changed");
    require(d.end_rows()==Counts{1,1,4,4,7},"Exclusive boundaries are wrong");
    require(d.support_mask()==21,"Support bits must follow canonical order");
    const std::array expected{ai::TypedActivation::RadialTanh,ai::TypedActivation::CReLU,
        ai::TypedActivation::CReLU,ai::TypedActivation::CReLU,ai::TypedActivation::Linear,
        ai::TypedActivation::Linear,ai::TypedActivation::Linear};
    for(unsigned row=0;row<expected.size();++row)
        require(d.activation(row)==expected[row],"Custom row has the wrong activation");
    rejects([&]{(void)d.activation(7);},"One-past row must be rejected");
    rejects([&]{(void)d.activation(std::numeric_limits<std::uint32_t>::max());},"Maximum out-of-range row must be rejected");

    constexpr Distribution full(768,{192,192,192,96,96});
    static_assert(full.end_rows()==Counts{192,384,576,672,768});
    static_assert(full.activation(0)==ai::TypedActivation::RadialTanh);
    static_assert(full.activation(767)==ai::TypedActivation::Linear);
    for(unsigned row=0;row<768;++row)
        require(full.activation(row)==ai::typed_activation_group(row,768),"Full mixture changed original row routing");
    require(Distribution::canonical_subset(7,31).counts()==Counts{1,2,2,1,1},"Cumulative-floor remainder allocation changed");
    require(Distribution::canonical_subset(1,31).counts()==Counts{0,0,0,0,1},"Tiny-width rounding changed");
    require(Distribution::canonical_subset(1,31).support_mask()==16,"Actual support must omit zero-row selected groups");
    for(unsigned group=0;group<5;++group) {
        Counts only{};only[group]=768;
        const Distribution pure(768,only);
        require(pure.support_mask()==(1U<<group),"Pure group support is wrong");
        for(unsigned row:{0U,383U,767U})
            require(pure.activation(row)==Distribution::kinds[group],"Pure group boundary routing is wrong");
    }
}

void canonical_agreement() {
    // Independently enumerated expected allocations include the non-integral
    // total-weight-five/seven subsets, where remainder placement matters.
    constexpr std::array<Counts,31> expected768{{
        {768,0,0,0,0},{0,768,0,0,0},{384,384,0,0,0},{0,0,768,0,0},
        {384,0,384,0,0},{0,384,384,0,0},{256,256,256,0,0},{0,0,0,768,0},
        {512,0,0,256,0},{0,512,0,256,0},{307,307,0,154,0},{0,0,512,256,0},
        {307,0,307,154,0},{0,307,307,154,0},{219,219,220,110,0},{0,0,0,0,768},
        {512,0,0,0,256},{0,512,0,0,256},{307,307,0,0,154},{0,0,512,0,256},
        {307,0,307,0,154},{0,307,307,0,154},{219,219,220,0,110},{0,0,0,384,384},
        {384,0,0,192,192},{0,384,0,192,192},{256,256,0,128,128},{0,0,384,192,192},
        {256,0,256,128,128},{0,256,256,128,128},{192,192,192,96,96}
    }};
    constexpr std::array<Counts,31> expected384{{
        {384,0,0,0,0},{0,384,0,0,0},{192,192,0,0,0},{0,0,384,0,0},
        {192,0,192,0,0},{0,192,192,0,0},{128,128,128,0,0},{0,0,0,384,0},
        {256,0,0,128,0},{0,256,0,128,0},{153,154,0,77,0},{0,0,256,128,0},
        {153,0,154,77,0},{0,153,154,77,0},{109,110,110,55,0},{0,0,0,0,384},
        {256,0,0,0,128},{0,256,0,0,128},{153,154,0,0,77},{0,0,256,0,128},
        {153,0,154,0,77},{0,153,154,0,77},{109,110,110,0,55},{0,0,0,192,192},
        {192,0,0,96,96},{0,192,0,96,96},{128,128,0,64,64},{0,0,192,96,96},
        {128,0,128,64,64},{0,128,128,64,64},{96,96,96,48,48}
    }};
    for(unsigned width:{768U,384U}) for(unsigned mask=1;mask<=31;++mask) {
        const auto d=Distribution::canonical_subset(width,mask);
        require(d.counts()==(width==768?expected768:expected384)[mask-1],"Canonical counts differ from explicit expected table");
        require(d.support_mask()==mask,"Study-width subset lost or invented a group");
        Counts histogram{};
        for(unsigned row=0;row<width;++row) {
            const auto activation=d.activation(row);
            require(activation==ai::typed_masked_activation_group(row,width,mask),"Canonical conversion differs from existing backend helper");
            for(unsigned group=0;group<5;++group) if(activation==Distribution::kinds[group]) ++histogram[group];
        }
        require(histogram==d.counts(),"Row histogram does not equal metadata counts");
        require(d.end_rows().back()==width,"Final exclusive end must equal width");
        for(unsigned group=0;group<5;++group) {
            const auto end=d.end_rows()[group],count=d.counts()[group];
            if(!count) continue;
            require(d.activation(end-count)==Distribution::kinds[group],"First group row is wrong");
            require(d.activation(end-1)==Distribution::kinds[group],"Last group row is wrong");
        }
    }
}

void validation_and_large_integers() {
    rejects([]{(void)Distribution(0,{0,0,0,0,0});},"Zero-width layer must be rejected");
    rejects([]{(void)Distribution(768,{0,0,0,0,0});},"All-zero counts must be rejected");
    rejects([]{(void)Distribution(768,{192,192,192,96,95});},"One missing row must be rejected");
    rejects([]{(void)Distribution(768,{192,192,192,96,97});},"One excess row must be rejected");
    constexpr auto maximum=std::numeric_limits<std::uint32_t>::max();
    rejects([]{(void)Distribution(1,{maximum,2,0,0,0});},"32-bit sum wrap must not pass validation");
    rejects([]{(void)Distribution(maximum,{maximum,maximum,maximum,maximum,maximum});},"Large count sum must be rejected without overflow");
    const Distribution large(maximum,{maximum-1,0,0,0,1});
    require(large.end_rows()==Counts{maximum-1,maximum-1,maximum-1,maximum-1,maximum},"Large exclusive ends wrapped");
    require(large.activation(maximum-2)==ai::TypedActivation::RadialTanh && large.activation(maximum-1)==ai::TypedActivation::Linear,"Large row boundary wrapped");
    require(Distribution::canonical_subset(maximum,31).counts()==Counts{1073741823,1073741824,1073741824,536870912,536870912},"Canonical width multiplication overflowed");
    rejects([]{(void)Distribution::canonical_subset(0,31);},"Canonical zero width must be rejected");
    for(auto mask:{0U,32U,0x80000001U,maximum})
        rejects([&]{(void)Distribution::canonical_subset(768,mask);},"Invalid canonical subset must be rejected");
}

void direct_graph_and_shader_metadata() {
    // Irregular ends exercise repeated boundaries and the enum/count-order
    // difference (linear is kind0, although it occupies the fifth count slot).
    const Distribution custom(768,{1,0,3,0,764});
    ai::validate_typed_activation_distribution(ai::direct_reduced_typed_graph,21,&custom);
    rejects([&]{ai::validate_typed_activation_distribution(ai::typed_graph,21,&custom);},"Production graph accepted custom counts");
    rejects([&]{ai::validate_typed_activation_distribution(ai::reduced_typed_graph,21,&custom);},"Sandwich graph accepted custom counts");
    rejects([&]{ai::validate_typed_activation_distribution(ai::lstm_only_typed_graph,21,&custom);},"LSTM-only graph accepted custom counts");
    rejects([&]{ai::validate_typed_activation_distribution(ai::direct_reduced_typed_graph,31,&custom);},"Custom support and mask conflict was accepted");
    const Distribution small(384,{1,0,3,0,380});
    rejects([&]{ai::validate_typed_activation_distribution(ai::direct_reduced_typed_graph,21,&small);},"Custom width mismatch was accepted");
    auto extra_dense=ai::direct_reduced_typed_graph;extra_dense.matrices[3].kind=ai::TypedMatrixKind::Mixed;
    rejects([&]{ai::validate_typed_activation_distribution(extra_dense,21,&custom);},"Extra Dense matrix was accepted");
    const auto source=curved::typed_gpu_detail::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,
        ai::direct_reduced_typed_graph,21,false,false,false,1.f,&custom);
    for(const auto *literal:{"#define DENSE_CUSTOM_COUNTS 1\n","#define DENSE_CUSTOM_WIDTH 768\n",
            "#define DENSE_END_RADIAL 1\n","#define DENSE_END_SILU 1\n","#define DENSE_END_CRELU 4\n",
            "#define DENSE_END_CARDIOID 4\n","#define DENSE_END_LINEAR 768\n"})
        require(source.find(literal)!=std::string::npos,"Custom shader metadata differs from explicit irregular boundaries");
    require(source.find("if(row<DENSE_END_RADIAL) return 1;")!=std::string::npos &&
        source.find("if(row<DENSE_END_CRELU) return 3;")!=std::string::npos,"Shader canonical kind mapping is wrong");
    const auto original=curved::typed_gpu_detail::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,
        ai::direct_reduced_typed_graph,21);
    require(original.find("#define DENSE_CUSTOM_COUNTS")==std::string::npos,"Default shader enabled custom routing");
    require(original.find("#define DENSE_MASK 21\n")!=std::string::npos,"Default shader lost subset routing");
    rejects([&]{(void)curved::typed_gpu_detail::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,
        ai::direct_reduced_typed_graph,31,false,false,false,1.f,&custom);},"Shader generator accepted conflicting support");
    // Every historical canonical subset is accepted by the direct override API.
    // Numeric CPU/GPU equivalence is a separate, resource-coordinated test.
    for(unsigned mask=1;mask<=31;++mask) {
        const auto canonical=Distribution::canonical_subset(768,mask);
        ai::validate_typed_activation_distribution(ai::direct_reduced_typed_graph,mask,&canonical);
        const auto generated=curved::typed_gpu_detail::shader_source(ai::TypedClockMode::EveryDecision,ai::TypedActivation::Mixed,
            ai::direct_reduced_typed_graph,mask,false,false,false,1.f,&canonical);
        require(generated.find("#define DENSE_END_LINEAR 768\n")!=std::string::npos,"Canonical override lost final width");
    }
}
}

int main() {
    try {explicit_examples();canonical_agreement();validation_and_large_integers();direct_graph_and_shader_metadata();
        std::cout<<"typed_activation_distribution_checks="<<checks<<'\n';return 0;}
    catch(const std::exception &error) {std::cerr<<error.what()<<'\n';return 1;}
}
