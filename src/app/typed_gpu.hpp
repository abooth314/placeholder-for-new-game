#pragma once
#include "ai/combat_learner.hpp"
#include "ai/typed_policy.hpp"
#include <optional>
namespace curved {
// Experimental filters are selected only by native validation tools. Ordinary
// game construction retains the original slow-gradient Grokfast settings.
enum class TypedGradientComponent { SlowMean, FastResidual };
struct TypedGradientFilter {
    TypedGradientComponent component=TypedGradientComponent::SlowMean;
    float decay=combat_ai::grokfast_decay,gain=combat_ai::grokfast_gain;
};
struct TypedLabOptions {
    combat_ai::TypedInputView input_view=combat_ai::TypedInputView::Full;
    bool aim_only=false;
    bool center_heads=false;
    bool bow_only=false;
    float look_loss_weight=1.f;
    bool capture_readout_features=false;
    // Staged LAB only; fixed shader specialization for this backend lifetime.
    // Bits0..25 freeze complete Real-output rows (complex coefficients+bias).
    // Loss/backprop remain active. There is deliberately no row-unfreeze API.
    std::uint32_t frozen_real_head_rows=0;
    // Staged g1 LAB only: 0 or2 complete final Dense4 rows, immutable.
    // Requires the canonical last two units to be linear. Backprop is active.
    unsigned frozen_final_dense_tail_rows=0;
    // Tool-only second resident raw bank, addressed as class + classes.
    bool allow_secondary_raw_bank=false;
    // Tool-only explicit row counts; absent retains the original mask routing.
    std::optional<combat_ai::TypedActivationDistribution> dense_distribution{};
    // Staged laboratory factory only: independent owning-matrix distributions
    // and an initial trainability mask, subsequently configurable per class.
    std::optional<combat_ai::TypedDenseDistributions> dense_distributions{};
    std::optional<std::uint32_t> trainable_matrices{};
};
struct TypedLabMatrixState {
    std::uint64_t steps=0,value_steps=0;
    bool average_initialized=false;
    unsigned weight_words=0,feature_words=0;
    std::uint64_t weights_hash=0,first_moment_hash=0,second_moment_hash=0;
    std::uint64_t gradient_average_hash=0,feature_mean_hash=0;
    bool operator==(const TypedLabMatrixState&) const=default;
};
// Hashes of selected accepted Real-head row bytes, ascending row order.
// Feature means/counters/EMA initialization are shared by the matrix and are
// intentionally not represented as per-row optimizer clocks.
struct TypedLabHeadRowsState {
    std::uint32_t row_mask=0;
    unsigned weight_words=0;
    std::uint64_t weights_hash=0,first_moment_hash=0,second_moment_hash=0,gradient_average_hash=0;
    bool operator==(const TypedLabHeadRowsState&) const=default;
};
// Accepted final-Dense tail only. Shared feature means, matrix clocks and
// average-initialized flags are not per-row state and are not represented here.
struct TypedLabDenseTailState {
    unsigned first_row=0,row_count=0,weight_words=0;
    std::uint64_t weights_hash=0,first_moment_hash=0,second_moment_hash=0,gradient_average_hash=0;
    bool operator==(const TypedLabDenseTailState&) const=default;
};
class TypedLabCompute:public combat_ai::Compute {
public:
    virtual bool set_trainable_matrices(unsigned role,std::uint32_t mask)=0;
    virtual std::uint32_t trainable_matrices(unsigned role) const=0;
    virtual bool read_matrix_state(unsigned role,unsigned matrix,TypedLabMatrixState &)=0;
    virtual bool discard_lab_update()=0;
    virtual std::uint32_t frozen_real_head_rows() const=0;
    virtual bool read_real_head_rows_state(unsigned role,std::uint32_t rows,TypedLabHeadRowsState &)=0;
    virtual unsigned frozen_final_dense_tail_rows() const=0;
    virtual bool read_final_dense_tail_state(unsigned role,TypedLabDenseTailState &)=0;
};
// Fixed-cadence staged graph with isolated per-matrix optimizer clocks. Root
// tools retain the derived pointer for quiescent phase changes/state receipts.
std::unique_ptr<TypedLabCompute> make_typed_lab_gpu(std::string &error,bool training,
    const combat_ai::TypedGraph &,TypedLabOptions options={},TypedGradientFilter filter={});
std::unique_ptr<combat_ai::Compute> make_typed_gpu(std::string &error,bool training,TypedGradientFilter filter={},
    combat_ai::TypedClockMode clock_mode=combat_ai::TypedClockMode::Learned,
    combat_ai::TypedActivation dense_activation=combat_ai::TypedActivation::Mixed,TypedLabOptions options={});
// Reduced validation graph; masks use canonical radial/silu/crelu/cardioid/linear bits.
std::unique_ptr<combat_ai::Compute> make_reduced_typed_gpu(std::string &error,bool training,
    std::uint32_t activation_mask,TypedGradientFilter filter={},bool direct_lstm_output=false,bool lstm_only=false,TypedLabOptions options={});
}
