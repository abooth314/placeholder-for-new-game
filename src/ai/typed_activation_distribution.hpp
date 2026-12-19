#pragma once
#include "ai/typed_activations.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>

namespace curved::combat_ai {
// Validation-laboratory row routing only. Counts never select initialization
// gains: every candidate must retain the existing matched raw Mixed initializer.
// The order is the subset-bit order, NOT TypedActivation's enum numeric order.
class TypedActivationDistribution {
public:
    using Counts=std::array<std::uint32_t,5>;
    inline static constexpr std::array kinds{TypedActivation::RadialTanh,
        TypedActivation::SplitSiLU,TypedActivation::CReLU,TypedActivation::Cardioid,
        TypedActivation::Linear};

    // A missing dense layer is represented by no distribution, not width zero.
    // Unsigned integer counts admit zero-sized groups but no fractional counts.
    constexpr TypedActivationDistribution(std::uint32_t width,Counts counts)
        :width_(width),counts_(counts) {
        if(!width) throw std::invalid_argument("Typed activation distribution requires a nonzero width");
        std::uint64_t total=0;
        for(unsigned i=0;i<counts.size();++i) {
            total+=counts[i];
            if(total>width) throw std::invalid_argument("Typed activation counts exceed layer width");
            ends_[i]=static_cast<std::uint32_t>(total);
        }
        if(total!=width) throw std::invalid_argument("Typed activation counts must sum exactly to layer width");
    }

    // Exact conversion of the existing cumulative-floor 2:2:2:1:1 rule.
    // Flooring each individual quota would lose rows for many subsets.
    static constexpr TypedActivationDistribution canonical_subset(std::uint32_t width,std::uint32_t mask) {
        if(!mask || (mask&~31U)) throw std::invalid_argument("Invalid typed activation subset");
        constexpr Counts weights{2,2,2,1,1};
        unsigned total=0,cumulative=0;
        for(unsigned i=0;i<weights.size();++i) if(mask&(1U<<i)) total+=weights[i];
        Counts counts{};
        std::uint32_t previous=0;
        for(unsigned i=0;i<weights.size();++i) if(mask&(1U<<i)) {
            cumulative+=weights[i];
            const auto end=static_cast<std::uint32_t>((std::uint64_t(width)*cumulative)/total);
            counts[i]=end-previous;
            previous=end;
        }
        return TypedActivationDistribution(width,counts);
    }

    constexpr std::uint32_t width() const noexcept { return width_; }
    constexpr const Counts &counts() const noexcept { return counts_; }
    // Exclusive cumulative ends are ready to emit as shader uint metadata.
    constexpr const Counts &end_rows() const noexcept { return ends_; }
    // Actual nonzero support; at tiny widths a requested canonical subset can
    // contain a selected type that receives zero rows after integer rounding.
    constexpr std::uint32_t support_mask() const noexcept {
        std::uint32_t mask=0;
        for(unsigned i=0;i<counts_.size();++i) if(counts_[i]) mask|=1U<<i;
        return mask;
    }
    constexpr TypedActivation activation(std::uint32_t row) const {
        if(row>=width_) throw std::invalid_argument("Typed activation row is outside layer width");
        for(unsigned i=0;i<ends_.size();++i) if(row<ends_[i]) return kinds[i];
        throw std::logic_error("Validated typed activation distribution has no row owner");
    }

private:
    std::uint32_t width_;
    Counts counts_,ends_{};
};
// Tool-only distributions are indexed by the owning weighted matrix, never by
// width: two later Dense layers can both have512 rows and different functions.
using TypedDenseDistributions=std::array<std::optional<TypedActivationDistribution>,9>;
} // namespace curved::combat_ai
