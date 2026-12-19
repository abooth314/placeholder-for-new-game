#pragma once
#include "ai/combat_observation.hpp"
#include "ai/combat_types.hpp"
#include "ai/autonomous_policy.hpp"
#include "ai/typed_policy.hpp"
#include <array>
#include <complex>
#include <cstdint>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

namespace curved::combat_ai {
inline constexpr unsigned actions = 32, contact_width = 8;
inline constexpr unsigned hold_aim = actions, aim_choices = 9, score_count = actions + aim_choices;
inline constexpr double coarse_aim_step = .115, fine_aim_step = .018;
enum ComplexAimHead : unsigned { CoarseSensitivity, FineSensitivity, PositiveDirection, NegativeDirection, AimLock, PitchLock, ComplexAimHeads };
inline constexpr unsigned complex_aim_inputs = 3;
inline constexpr unsigned legacy_complex_aim_inputs = 2, legacy_complex_aim_heads = 5;
inline constexpr unsigned retention_rows = 1 + contact_features;
inline constexpr float search_deviation = .08f, perception_gradient_weight = .02f;
struct AimStep { double yaw, pitch; };
inline constexpr std::array<AimStep, aim_choices> aim_steps{{
    {0, 0}, {-coarse_aim_step, 0}, {coarse_aim_step, 0}, {0, coarse_aim_step}, {0, -coarse_aim_step},
    {-fine_aim_step, 0}, {fine_aim_step, 0}, {0, fine_aim_step}, {0, -fine_aim_step}}};
inline constexpr unsigned effect_width = 6, effect_groups = 4;
inline constexpr unsigned contact_context_count = 2;
inline constexpr unsigned contact_context_offset = scalar_features + 2 * contact_width + effect_groups * effect_width;
inline constexpr std::array sense_contact_features{CurrentTarget, Range, Right, Forward, HealthFraction,
                                                  GuardRaised, Visible, Ranged, Summoned};
inline constexpr unsigned sense_key_features = sense_contact_features.size() + 1;
inline constexpr unsigned first_neutral_request = 1 + 2 * contact_count;
inline constexpr unsigned first_neutral_cover_request = first_neutral_request + neutral_contacts;
inline constexpr unsigned first_terrain_request = first_neutral_cover_request + neutral_contacts;
inline constexpr unsigned terrain_sense_actions = terrain_kinds * terrain_targets;
inline constexpr unsigned sense_actions = first_terrain_request + terrain_sense_actions;
inline constexpr unsigned sense_rows = 1 + 2 * (1 + sense_key_features);
constexpr bool sense_terrain(unsigned request) { return request >= first_terrain_request && request < sense_actions; }
constexpr unsigned sense_terrain_target(unsigned request) { return (request - first_terrain_request) % terrain_targets; }
constexpr SenseKind sense_terrain_kind(unsigned request) {
    return static_cast<SenseKind>(static_cast<unsigned>(SenseKind::Floor) + (request - first_terrain_request) / terrain_targets);
}
constexpr bool sense_cover(unsigned request) {
    return (request > contact_count && request < first_neutral_request) ||
           (request >= first_neutral_cover_request && request < first_terrain_request);
}
constexpr unsigned sense_contact(unsigned request) {
    return request >= first_neutral_cover_request ? contact_count + request - first_neutral_cover_request :
           request >= first_neutral_request ? contact_count + request - first_neutral_request : (request - 1) % contact_count;
}
inline constexpr unsigned focus_actions = 1 + observed_contact_count, focus_rows = 2 + contact_features;
constexpr unsigned focus_contact(unsigned option) {
    const auto index = option - 1;
    return index < contacts_per_side ? contacts_per_side + index : index < contact_count ? index - contacts_per_side : index;
}
inline constexpr unsigned encode_offset = 0;
enum class ComplexInput { None, Cartesian, Bearing };
// One rotation coefficient and two complex input weights per pair of cells.
inline constexpr unsigned complex_weights_per_pair = 5;
inline constexpr unsigned legacy_fourier_parameters = 33;
inline constexpr unsigned complex_contact_features = 3;
inline constexpr unsigned complex_contact_parameters = contact_width * complex_contact_features;
inline constexpr unsigned attention_axes = 2, attention_query_inputs = 3, attention_key_inputs = 4;
inline constexpr unsigned attention_weights_per_head = attention_axes * (attention_query_inputs + attention_key_inputs + 2);
inline constexpr unsigned timing_features = (EnemyDisableLeft - OwnWindupLeft + 1) / 2;
struct NetworkLayout {
    unsigned width;
    unsigned encoded_features;
    ComplexInput complex_input = ComplexInput::None;
    bool full_complex = false;
    bool duel = false;
    bool gated_residual = false;
    unsigned contact_columns = contact_features;
    bool complex_aim = false;
    bool terrain_sensing = false;
    bool perception = false;
    bool mounting = false;
    bool water_input = false;
    // Read-only historical layout: v19 and earlier stored a Fourier aim branch.
    bool legacy_fourier = false;
    bool search_counts = false;
    bool autonomous = false;
    unsigned extra_width = width / 2, memory_width = width + 2 * extra_width;
    unsigned lstm_offset = width * (encoded_features + 1);
    unsigned extra_lstm_offset = lstm_offset + 4 * width * (2 * width + 1);
    unsigned extra_lstm_parameters = 4 * extra_width * (width + extra_width + 1);
    unsigned decide_offset = extra_lstm_offset + 2 * extra_lstm_parameters;
    unsigned residual_width = gated_residual ? 2080 : duel ? 2304 : full_complex ? 288 : 0;
    unsigned residual_private_width = gated_residual ? 1792 : duel ? 2048 : full_complex ? 32 : 0;
    unsigned residual_columns = memory_width + width + 1;
    unsigned residual_offset = decide_offset + width * (memory_width + 1);
    unsigned residual_gate_offset = residual_offset + residual_width * residual_columns;
    unsigned residual_projection_offset = residual_gate_offset + (gated_residual ? residual_width * residual_columns : 0);
    unsigned output_offset = residual_projection_offset + (full_complex ? width * (residual_width + 1) : 0);
    unsigned contact_encoder_offset = output_offset + actions * (width + 1);
    unsigned effect_encoder_offset = contact_encoder_offset + contact_width * (contact_columns + 1);
    unsigned sense_offset = effect_encoder_offset + effect_width * (EffectFeatures + 1);
    unsigned focus_offset = sense_offset + sense_rows * (width + 1);
    unsigned aim_offset = focus_offset + (2 + contact_columns) * (width + 1);
    unsigned aim_row_size = width + 3;
    unsigned base_parameters = aim_offset + aim_choices * aim_row_size;
    unsigned complex_parameters = complex_input == ComplexInput::None ? 0 : (extra_width / 2) * complex_weights_per_pair;
    unsigned attention_parameters = duel ? contact_width * attention_weights_per_head : 0;
    unsigned contact_geometry_offset = base_parameters + complex_parameters + (legacy_fourier ? legacy_fourier_parameters : 0);
    unsigned complex_aim_offset = contact_geometry_offset + (full_complex ? complex_contact_parameters : 0) +
        attention_parameters + (legacy_fourier && duel ? width + 1 : 0);
    unsigned terrain_sense_offset = complex_aim_offset +
        (complex_aim ? (perception ? ComplexAimHeads : legacy_complex_aim_heads) * (width + 1) : 0);
    unsigned search_offset = terrain_sense_offset + (terrain_sensing ? terrain_sense_actions * (width + 1) : 0);
    unsigned search_rows = full_complex ? search_values / 2 : search_values;
    unsigned retention_offset = search_offset + (perception ? search_rows * (width + 1) : 0);
    unsigned parameters = retention_offset + (perception ? (1 + contact_columns) * (width + 1) : 0);

    constexpr unsigned components() const { return full_complex ? 2 : 1; }
    constexpr unsigned perception_columns() const {
        const unsigned context = search_context_features - (mounting ? 0 : mount_context_features);
        return perception ? (full_complex ? (circular_features + context + 1) / 2
                                         : contact_width + circular_features + context) : 0;
    }
    constexpr unsigned water_columns() const { return water_input ? (full_complex ? 1 : 2) : 0; }
    constexpr unsigned count_columns() const { return search_counts ? search_count_features : 0; }
    constexpr unsigned count_column() const { return encoded_features - count_columns(); }
    constexpr unsigned water_column() const { return count_column() - water_columns(); }
    constexpr unsigned perception_column() const { return water_column() - perception_columns(); }
    constexpr unsigned terrain_column() const { return perception_column() - (terrain_sensing ? terrain_input_columns : 0); }
    constexpr unsigned complex_aim_column() const {
        return terrain_column() - (complex_aim ? (perception ? complex_aim_inputs : legacy_complex_aim_inputs) : 0);
    }
    constexpr unsigned life_seed_column() const { return complex_aim_column() - 2; }
    constexpr unsigned combat_column() const { return complex_aim_column() - 1; }
    constexpr unsigned memory_words() const { return memory_width * components(); }
    constexpr unsigned weight_words() const { return parameters * components(); }
    constexpr unsigned trace_values() const { return encoded_features + 2 * width + 4 * memory_width + residual_width; }
    constexpr unsigned complex_aim_output() const {
        return score_count + 2 * memory_words() + sense_actions + focus_actions;
    }
    constexpr unsigned perception_output() const { return complex_aim_output() + 2 * ComplexAimHeads * complex_aim; }
    constexpr unsigned output_words() const { return perception_output() + (perception ? search_values + observed_contact_count : 0); }

    constexpr unsigned score_row(unsigned score) const {
        return score < actions ? output_offset + score * (width + 1) : aim_offset + (score - hold_aim) * aim_row_size;
    }
};

enum class NetworkSize {
    Compact, Cells96, Cells128, Cells384, ComplexCartesian384, ComplexBearing384, FullComplex384, FullComplexDuel,
    FullComplexGated, AutonomousComplex, AutonomousTypedClocked
};
inline constexpr unsigned full_encoded_features = contact_context_offset + contact_context_count * contact_width + 2;
inline constexpr unsigned duel_encoded_features = full_encoded_features + contact_width + timing_features + complex_aim_inputs +
                                                   terrain_input_columns;
inline constexpr unsigned real_perception_columns = contact_width + circular_features + search_context_features;
inline constexpr unsigned complex_perception_columns = (circular_features + search_context_features + 1) / 2;
inline constexpr std::array network_layouts{
    NetworkLayout{32, full_encoded_features + real_perception_columns + 2 + search_count_features, ComplexInput::None, false, false, false, contact_features, false, false, true, true, true, false, true},
    NetworkLayout{48, contact_context_offset + 2 + real_perception_columns + 2 + search_count_features, ComplexInput::None, false, false, false, contact_features, false, false, true, true, true, false, true},
    NetworkLayout{64, contact_context_offset + 2 + real_perception_columns + 2 + search_count_features, ComplexInput::None, false, false, false, contact_features, false, false, true, true, true, false, true},
    NetworkLayout{192, full_encoded_features + real_perception_columns + 2 + search_count_features, ComplexInput::None, false, false, false, contact_features, false, false, true, true, true, false, true},
    NetworkLayout{192, full_encoded_features + real_perception_columns + 2 + search_count_features, ComplexInput::Cartesian, false, false, false, contact_features, false, false, true, true, true, false, true},
    NetworkLayout{192, full_encoded_features + real_perception_columns + 2 + search_count_features, ComplexInput::Bearing, false, false, false, contact_features, false, false, true, true, true, false, true},
    NetworkLayout{192, full_encoded_features + contact_width + complex_aim_inputs + complex_perception_columns + 1 + search_count_features, ComplexInput::None, true, false, false, contact_features, true, false, true, true, true, false, true},
    NetworkLayout{192, duel_encoded_features + complex_perception_columns + 1 + search_count_features, ComplexInput::None, true, true, false, contact_features, true, true, true, true, true, false, true},
    NetworkLayout{192, duel_encoded_features + complex_perception_columns + 1 + search_count_features, ComplexInput::None, true, true, true, contact_features, true, true, true, true, true, false, true},
    NetworkLayout{.width = 384, .encoded_features = 512, .full_complex = true, .autonomous = true,
                  .extra_width = 0, .memory_width = autonomous_memory,
                  .base_parameters = AutonomousLayout::parameters, .parameters = AutonomousLayout::parameters},
    NetworkLayout{.width = 384, .encoded_features = typed_input_columns, .full_complex = true, .autonomous = true,
                  .extra_width = 0, .memory_width = typed_state_cells,
                  .base_parameters = TypedLayout::parameters, .parameters = TypedLayout::parameters}};
constexpr const NetworkLayout &network_layout(NetworkSize size) {
    return network_layouts[static_cast<unsigned>(size)];
}

// Compact types and offsets are also the DirectCompute buffer layout.
inline constexpr auto compact_layout = network_layout(NetworkSize::Compact);
inline constexpr unsigned width = compact_layout.width, extra_width = compact_layout.extra_width;
inline constexpr unsigned memory_width = compact_layout.memory_width, encoded_features = compact_layout.encoded_features;
inline constexpr unsigned lstm_offset = compact_layout.lstm_offset, extra_lstm_offset = compact_layout.extra_lstm_offset;
inline constexpr unsigned extra_lstm_parameters = compact_layout.extra_lstm_parameters;
inline constexpr unsigned decide_offset = compact_layout.decide_offset, output_offset = compact_layout.output_offset;
inline constexpr unsigned contact_encoder_offset = compact_layout.contact_encoder_offset;
inline constexpr unsigned effect_encoder_offset = compact_layout.effect_encoder_offset;
inline constexpr unsigned sense_offset = compact_layout.sense_offset, focus_offset = compact_layout.focus_offset;
inline constexpr unsigned aim_offset = compact_layout.aim_offset, aim_row_size = compact_layout.aim_row_size;
inline constexpr unsigned parameters = compact_layout.parameters;
constexpr unsigned score_row_offset(unsigned score) {
    return compact_layout.score_row(score);
}
inline constexpr unsigned burn_in = 6, learn_steps = 10, sequence_steps = burn_in + learn_steps + 1;
inline constexpr unsigned training_batch = 8;
inline constexpr float learning_rate = .004f;
inline constexpr float grokfast_decay = .98f, grokfast_gain = 2.f;
inline constexpr float aim_alignment_weight = .5f, aim_adjustment_limit = .008f;
inline constexpr unsigned fourier_aim_inputs = 6, fourier_aim_frequencies = 8;
inline constexpr unsigned fourier_aim_parameters = fourier_aim_frequencies * (fourier_aim_inputs + 4);
// Yaw and pitch inputs are in units of pi radians.
inline constexpr float fourier_aim_limit = .10f / std::numbers::pi_v<float>;

using Weights = std::array<float, parameters>;
using AimScores = std::array<float, aim_choices>;
using AimCorrection = std::array<float, 2>;
using AimVector = std::complex<double>;
using ComplexAimOutput = std::array<AimVector, ComplexAimHeads>;
struct AimRateChoice {
    unsigned score = hold_aim;
    AimVector rate{};
};
struct TrainingScratch {
    Weights gradient, candidate;
};
template <unsigned Cells>
struct RecurrentState {
    std::array<float, Cells> hidden{}, cell{};
};
using Memory = RecurrentState<memory_width>;
struct NetworkInput {
    Observation observation{};
    Memory memory{};
    unsigned model = 0, focus_mask = 0;
};
template <unsigned Cells>
struct PolicyOutput {
    std::array<float, score_count> scores{};
    RecurrentState<Cells> memory{};
    std::array<float, sense_actions> sense_scores{};
    std::array<float, focus_actions> focus_scores{};
    SearchControls search = default_search_controls;
    std::array<float, observed_contact_count> retention = [] {
        std::array<float, observed_contact_count> values{};
        values.fill(4.f);
        return values;
    }();
};
using NetworkOutput = PolicyOutput<memory_width>;
template <NetworkLayout Layout>
struct LayerValues {
    std::array<float, Layout.encoded_features> dense_input;
    std::array<float, Layout.width> encoded, decision;
    std::array<float, Layout.memory_width> input_gate, forget_gate, candidate, output_gate;
};
using NetworkLayers = LayerValues<compact_layout>;
struct NetworkTrace {
    std::vector<float> dense_input, encoded, decision, residual, input_gate, forget_gate, candidate, output_gate;
    std::vector<float> previous_hidden, previous_cell, hidden, cell;
    unsigned components = 1;
};
struct ReplayStep {
    Observation observation{};
    unsigned mask = 0, action = actions;
    float reward = 0, discount = 0;
    unsigned sense = sense_actions;
    unsigned practice_action = score_count;
    unsigned focus_mask = 0, focus = focus_actions;
    unsigned aim_mask = 0, aim = hold_aim;
    AimObjective aim_objective = AimObjective::Combat;
    // Fourier uses the first two entries for corrections. Complex steering uses them for the future error in units of pi.
    AimScores aim_targets{};
    unsigned perception_active = 0, release_mask = 0; // bit 0: retention, bit 1: exploratory query
    SearchControls search_action{};
    float perception_log_probability = 0;
};
using Sequence = std::array<ReplayStep, sequence_steps>;
static_assert(sizeof(NetworkInput) == (features + 2 * memory_width + 2) * sizeof(float));
static_assert(sizeof(NetworkOutput) == (score_count + 2 * memory_width + sense_actions + focus_actions + search_values + observed_contact_count) * sizeof(float));
static_assert(sizeof(ReplayStep) == (features + 22 + aim_choices) * sizeof(float));

// A single training coordinator can reuse these workers and partial gradients.
class CpuTrainingWorkers {
  public:
    CpuTrainingWorkers();
    ~CpuTrainingWorkers();
    void batch_gradient(NetworkSize size, std::span<const float> online, std::span<const float> target,
                        std::span<const Sequence> batch, std::span<float> gradient);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

Weights initial_weights(std::uint32_t seed);
NetworkOutput infer(const Weights &weights, const NetworkInput &input, NetworkLayers *layers = nullptr);
Weights train(const Weights &online, const Weights &target, std::span<const Sequence> batch,
              CpuTrainingWorkers *workers = nullptr);
bool train_cpu_batch(const Weights &online, const Weights &target, std::span<const Sequence> batch,
                     TrainingScratch &scratch, float rate_scale, std::optional<Weights> *average,
                     CpuTrainingWorkers *workers = nullptr);
void initialize_cpu_weights(NetworkSize size, std::span<float> weights, std::uint32_t seed);
void initialize_complex_weights(NetworkSize size, std::span<float> weights, std::uint32_t seed);
void initialize_fourier_aim(std::span<float> weights, std::uint32_t seed);
NetworkOutput infer_cpu_network(NetworkSize size, std::span<const float> weights, const NetworkInput &input,
                                std::span<float> hidden, std::span<float> cell, NetworkTrace *trace = nullptr);
bool train_cpu_network(NetworkSize size, std::span<const float> online, std::span<const float> target,
                       std::span<const Sequence> batch, std::span<float> gradient, std::span<float> candidate,
                       float rate_scale, std::vector<float> *average, CpuTrainingWorkers *workers = nullptr);
unsigned training_examples(std::span<const Sequence> batch);
float training_rate(std::span<const Sequence> batch);
unsigned best_action(const NetworkOutput &output, unsigned mask);
AimScores geometric_aim_scores(float yaw_error, float pitch_error);
AimScores policy_aim_scores(const NetworkOutput &output, const AimScores &reference, AimObjective objective);
AimScores corrected_aim_scores(const AimScores &reference, const AimCorrection &correction);
AimScores fourier_aim_scores(const AimScores &reference, std::span<const float> weights, const Observation &observation);
AimVector aim_error_vector(const AimScores &reference);
float perception_log_probability(const SearchControls &means, std::span<const float, observed_contact_count> retention,
                                 const SearchControls &action, unsigned release_mask, const Observation &observation,
                                 bool explore_search = true);
AimRateChoice select_aim_rate(const AimScores &reference, const AimScores &proposals, unsigned mask,
                              double decision_seconds, double maximum_rate);
AimRateChoice select_complex_aim_rate(const ComplexAimOutput &output, AimVector observed_error, unsigned mask,
                                      double decision_seconds, double maximum_rate);
unsigned best_aim(std::span<const float, aim_choices> scores, unsigned mask);
unsigned best_aim(const NetworkOutput &output, unsigned mask);
bool available_sense(const Observation &observation, unsigned request);
unsigned best_sense(const NetworkOutput &output, const Observation &observation);
unsigned best_focus(const NetworkOutput &output, unsigned mask);
} // namespace curved::combat_ai
