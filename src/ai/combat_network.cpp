#include "ai/combat_network.hpp"
#include "ai/policy_loss.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cassert>
#include <cmath>
#include <condition_variable>
#include <exception>
#include <numbers>
#include <mutex>
#include <random>
#include <stdexcept>
#include <thread>

namespace curved::combat_ai {
namespace {
struct Branch { unsigned size, first, offset; };
template <NetworkLayout Layout>
constexpr std::array branches{
    Branch{Layout.width, 0, Layout.lstm_offset},
    Branch{Layout.extra_width, Layout.width, Layout.extra_lstm_offset},
    Branch{Layout.extra_width, Layout.width + Layout.extra_width, Layout.extra_lstm_offset + Layout.extra_lstm_parameters}};
template <NetworkLayout Layout>
struct Activations {
    std::array<float, Layout.width> encoded{}, decision{};
    std::array<float, Layout.memory_width> input{}, forget{}, candidate{}, expose{};
    PolicyOutput<Layout.memory_width> output;
};
using ContactContext = std::array<unsigned, contact_context_count>;

constexpr std::array<float, 3> aim_coefficients(AimStep step) {
    constexpr double scale = .35;
    return {float(-scale * (step.yaw * step.yaw + step.pitch * step.pitch)),
            float(scale * 2 * std::numbers::pi * step.yaw), float(scale * 2 * std::numbers::pi * step.pitch)};
}

constexpr std::array<unsigned, fourier_aim_inputs> fourier_input_features{
    TargetBearingSin, TargetBearingCos, TargetPitchError, TargetRange, TargetVelocityRight, TargetVelocityForward};
constexpr unsigned fourier_frequency_weights = fourier_aim_inputs * fourier_aim_frequencies;
constexpr unsigned fourier_features = 2 * fourier_aim_frequencies;

struct FourierAimValues {
    std::array<float, fourier_aim_inputs> input{};
    std::array<float, fourier_features> features{};
    std::array<float, 2> correction{};
};

FourierAimValues evaluate_fourier_aim(std::span<const float> weights, const Observation &observation) {
    assert(weights.size() == fourier_aim_parameters);
    FourierAimValues values;
    for (unsigned i = 0; i < values.input.size(); ++i)
        values.input[i] = observation[fourier_input_features[i]];
    for (unsigned i = 0; i < fourier_aim_frequencies; ++i) {
        float phase = 0;
        for (unsigned j = 0; j < values.input.size(); ++j)
            phase += weights[i * fourier_aim_inputs + j] * values.input[j];
        values.features[2 * i] = std::sin(phase);
        values.features[2 * i + 1] = std::cos(phase) - 1.f;
    }
    for (unsigned axis = 0; axis < values.correction.size(); ++axis)
        for (unsigned j = 0; j < values.features.size(); ++j)
            values.correction[axis] += weights[fourier_frequency_weights + axis * fourier_features + j] * values.features[j];
    return values;
}

void fourier_aim_gradient(std::span<const float> weights, const ReplayStep &sample, std::span<float> gradient) {
    const auto values = evaluate_fourier_aim(weights, sample.observation);
    std::array<float, fourier_features> feature_gradient{};
    for (unsigned axis = 0; axis < values.correction.size(); ++axis) {
        const float error = aim_alignment_weight * std::clamp(values.correction[axis] - sample.aim_targets[axis], -1.f, 1.f);
        for (unsigned j = 0; j < values.features.size(); ++j) {
            const unsigned index = fourier_frequency_weights + axis * fourier_features + j;
            gradient[index] += error * values.features[j];
            feature_gradient[j] += error * weights[index];
        }
    }
    for (unsigned i = 0; i < fourier_aim_frequencies; ++i) {
        const float phase_gradient = feature_gradient[2 * i] * (values.features[2 * i + 1] + 1.f) -
                                     feature_gradient[2 * i + 1] * values.features[2 * i];
        for (unsigned j = 0; j < values.input.size(); ++j)
            gradient[i * fourier_aim_inputs + j] += phase_gradient * values.input[j];
    }
}

float accumulate_products(float sum, const float *row, const float *input, unsigned count) {
    // Independent FP32 sums let the compiler vectorize the dense layers.
    std::array<float, 8> lanes{};
    unsigned j = 0;
    for (; j + lanes.size() <= count; j += lanes.size())
        for (unsigned lane = 0; lane < lanes.size(); ++lane)
            lanes[lane] += row[j + lane] * input[j + lane];
    for (const auto lane : lanes)
        sum += lane;
    for (; j < count; ++j)
        sum += row[j] * input[j];
    return sum;
}

template <std::size_t N>
float affine(const float *row, const std::array<float, N> &input) {
    return accumulate_products(row[N], row, input.data(), N);
}

float sigmoid(float x) { return 1.f / (1.f + std::exp(-x)); }

unsigned best_masked_score(std::span<const float> scores, unsigned mask);
unsigned select_sense(std::span<const float, sense_actions> scores, const Observation &observation);

template <NetworkLayout Layout>
float contact_activation(std::span<const float> weights, const Observation &observation, unsigned contact, unsigned channel) {
    const unsigned feature = contact_offset(contact);
    const unsigned row = Layout.contact_encoder_offset + channel * (contact_features + 1);
    float sum = weights[row + contact_features];
    for (unsigned i = 0; i < contact_features; ++i)
        sum += weights[row + i] * observation[feature + i];
    return sum;
}

template <NetworkLayout Layout>
float effect_activation(std::span<const float> weights, const float *effect, unsigned channel) {
    const auto *row = weights.data() + Layout.effect_encoder_offset + channel * (EffectFeatures + 1);
    float sum = row[EffectFeatures];
    for (unsigned i = 0; i < EffectFeatures; ++i)
        sum += row[i] * effect[i];
    return sum;
}

ContactContext contact_context(const Observation &observation) {
    ContactContext selected{observed_contact_count, observed_contact_count};
    for (unsigned c = 0; c < observed_contact_count; ++c) {
        const auto *row = observation.data() + contact_offset(c);
        if (row[Present] <= 0 || row[Visible] <= 0 || row[Relation] >= 0 || row[KnownDead] > 0)
            continue;
        if (row[CurrentTarget] > 0) {
            if (selected[0] == observed_contact_count)
                selected[0] = c;
        } else if (selected[1] == observed_contact_count || row[Range] < observation[contact_offset(selected[1]) + Range])
            selected[1] = c;
    }
    return selected;
}

template <NetworkLayout Layout>
ContactContext observed_context(const Observation &observation) {
    if constexpr (Layout.life_seed_column() >= contact_context_offset + 2 * contact_width)
        return contact_context(observation);
    return {observed_contact_count, observed_contact_count};
}

struct ComplexValue {
    float real, imag;

    ComplexValue operator*(ComplexValue other) const {
        return {real * other.real - imag * other.imag, real * other.imag + imag * other.real};
    }
    ComplexValue conjugate() const { return {real, -imag}; }
};

using ComplexFeatures = std::array<ComplexValue, 2>;

template <ComplexInput Encoding>
ComplexFeatures complex_features(const Observation &observation, const ContactContext &contacts) {
    const auto contact = contacts[0] < observed_contact_count ? contacts[0] : contacts[1];
    if (contact == observed_contact_count)
        return {};
    const auto *row = observation.data() + contact_offset(contact);
    const ComplexValue position{row[Forward], row[Right]}, velocity{row[VelocityForward], row[VelocityRight]};
    if constexpr (Encoding == ComplexInput::Bearing) {
        const float radius = std::sqrt(std::max(1e-8f, position.real * position.real + position.imag * position.imag));
        const float inverse = 1.f / radius;
        const ComplexValue bearing{position.real * inverse, position.imag * inverse};
        return {bearing, bearing.conjugate() * velocity};
    }
    return {position, velocity};
}

struct CellRotation {
    ComplexValue value;
    float angle_derivative;
};

CellRotation cell_rotation(float phase) {
    // Unit complex phase exp(i * 2 atan(phase)), computed without trigonometry.
    const float square = phase * phase;
    const float inverse = 1.f / (1.f + square);
    return {{(1.f - square) * inverse, 2.f * phase * inverse}, 2.f * inverse};
}

template <NetworkLayout Layout>
void complex_branch_forward(std::span<const float> weights, const ComplexFeatures &features,
                            const RecurrentState<Layout.memory_width> &previous, Activations<Layout> &step) {
    constexpr auto branch = branches<Layout>.back();
    auto &memory = step.output.memory;
    for (unsigned lane = 0; lane < branch.size; lane += 2) {
        const unsigned a = branch.first + lane, b = a + 1;
        const auto *pair = weights.data() + Layout.base_parameters + (lane / 2) * complex_weights_per_pair;
        const ComplexValue carry{step.forget[a] * previous.cell[a], step.forget[b] * previous.cell[b]};
        const auto rotated = cell_rotation(pair[0]).value * carry;
        const auto position = ComplexValue{pair[1], pair[2]} * features[0];
        const auto velocity = ComplexValue{pair[3], pair[4]} * features[1];
        step.candidate[a] = std::tanh(step.candidate[a] + (position.real + velocity.real));
        step.candidate[b] = std::tanh(step.candidate[b] + (position.imag + velocity.imag));
        memory.cell[a] = rotated.real + step.input[a] * step.candidate[a];
        memory.cell[b] = rotated.imag + step.input[b] * step.candidate[b];
        memory.hidden[a] = step.expose[a] * std::tanh(memory.cell[a]);
        memory.hidden[b] = step.expose[b] * std::tanh(memory.cell[b]);
    }
}

template <NetworkLayout Layout>
void complex_branch_gradient(std::span<const float> weights, const ComplexFeatures &features,
                             const RecurrentState<Layout.memory_width> &previous, const Activations<Layout> &step,
                             std::span<const float> cell_grad, std::span<float> retained_grad, std::span<float> gradient) {
    constexpr auto branch = branches<Layout>.back();
    for (unsigned lane = 0; lane < branch.size; lane += 2) {
        const unsigned a = branch.first + lane, b = a + 1;
        const unsigned offset = Layout.base_parameters + (lane / 2) * complex_weights_per_pair;
        const auto rotation = cell_rotation(weights[offset]);
        const ComplexValue carry{step.forget[a] * previous.cell[a], step.forget[b] * previous.cell[b]};
        const auto rotated = rotation.value * carry;
        const ComplexValue delta{cell_grad[a], cell_grad[b]};
        gradient[offset] += rotation.angle_derivative * (delta.imag * rotated.real - delta.real * rotated.imag);
        const auto prior = rotation.value.conjugate() * delta;
        retained_grad[lane] = prior.real;
        retained_grad[lane + 1] = prior.imag;
        const ComplexValue write{delta.real * step.input[a] * (1.f - step.candidate[a] * step.candidate[a]),
                                 delta.imag * step.input[b] * (1.f - step.candidate[b] * step.candidate[b])};
        for (unsigned i = 0; i < features.size(); ++i) {
            const auto weight = features[i].conjugate() * write;
            gradient[offset + 1 + 2 * i] += weight.real;
            gradient[offset + 2 + 2 * i] += weight.imag;
        }
    }
}

template <NetworkLayout Layout>
auto encode_input(std::span<const float> weights, const Observation &observation, const ContactContext &contacts) {
    std::array<float, Layout.encoded_features> input{};
    std::copy_n(observation.begin(), scalar_features, input.begin());
    input[TargetYawError] = input[AimYawError] = 0;
    if constexpr (Layout.perception) {
        std::copy_n(observation.begin() + TargetYawCos, circular_features,
                    input.begin() + Layout.perception_column() + contact_width);
        std::copy_n(observation.begin() + SearchNearReal, search_context_features,
                    input.begin() + Layout.perception_column() + contact_width + circular_features);
    }
    input[Layout.life_seed_column()] = observation[LifeSeed];
    input[Layout.combat_column()] = observation[OwnCombat];
    if constexpr (Layout.water_input) {
        input[Layout.water_column()] = observation[OwnWaterReal];
        input[Layout.water_column() + 1] = observation[OwnWaterImaginary];
    }
    if constexpr (Layout.search_counts)
        std::copy_n(observation.begin() + SearchFriendlyCount, search_count_features, input.begin() + Layout.count_column());
    for (unsigned c = 0; c < observed_contact_count; ++c) {
        if (observation[contact_offset(c) + Present] <= 0)
            continue;
        const unsigned group = contact_group(c);
        auto *context = c == contacts[0] ? input.data() + contact_context_offset :
                        c == contacts[1] ? input.data() + contact_context_offset + contact_width : nullptr;
        for (unsigned j = 0; j < contact_width; ++j) {
            const float value = std::max(0.f, contact_activation<Layout>(weights, observation, c, j));
            const unsigned pool = group == neutral_group ? Layout.perception_column() : scalar_features + group * contact_width;
            input[pool + j] += .25f * value;
            if (context)
                context[j] = value;
        }
    }
    for (unsigned side = 0; side < effect_groups; ++side)
        for (unsigned c = 0; c < observed_effects_per_side; ++c) {
            const auto *effect = observation.data() + PositiveEffects + (side * observed_effects_per_side + c) * EffectFeatures;
            if (effect[EffectStacks] <= 0)
                continue;
            for (unsigned j = 0; j < effect_width; ++j)
                input[scalar_features + 2 * contact_width + side * effect_width + j] +=
                    .25f * std::max(0.f, effect_activation<Layout>(weights, effect, j));
        }
    return input;
}

float sense_key(const Observation &observation, unsigned contact, unsigned key) {
    return key < sense_contact_features.size() ? observation[contact_offset(contact) + sense_contact_features[key]] :
           observation[contact_offset(contact) + Relation];
}

unsigned sense_row(unsigned request) {
    return request ? 1 + (sense_cover(request) ? 1 + sense_key_features : 0) : 0;
}

template <NetworkLayout Layout>
void score_requests(std::span<const float> weights, const Observation &observation, Activations<Layout> &step) {
    std::array<float, sense_rows> rows;
    for (unsigned i = 0; i < rows.size(); ++i)
        rows[i] = affine(&weights[Layout.sense_offset + i * (Layout.width + 1)], step.decision);
    step.output.sense_scores[0] = rows[0];
    for (unsigned request = 1; request < first_terrain_request; ++request) {
        if (!available_sense(observation, request))
            continue;
        const unsigned contact = sense_contact(request);
        const unsigned row = sense_row(request);
        float score = rows[row];
        for (unsigned key = 0; key < sense_key_features; ++key)
            score += sense_key(observation, contact, key) * rows[row + 1 + key];
        step.output.sense_scores[request] = score;
    }
}

template <NetworkLayout Layout>
void score_focus(std::span<const float> weights, const Observation &observation, unsigned mask, Activations<Layout> &step) {
    if (mask & 1U)
        step.output.focus_scores[0] = affine(&weights[Layout.focus_offset], step.decision);
    if (!(mask & ~1U))
        return;

    // All hostile contacts share one scorer conditioned on the current decision state.
    const float bias = affine(&weights[Layout.focus_offset + Layout.width + 1], step.decision);
    std::array<float, contact_features> coefficients;
    for (unsigned i = 0; i < coefficients.size(); ++i)
        coefficients[i] = affine(&weights[Layout.focus_offset + (i + 2) * (Layout.width + 1)], step.decision);
    for (unsigned option = 1; option < focus_actions; ++option) {
        if (!(mask & (1U << option)))
            continue;
        const auto *contact = observation.data() + contact_offset(focus_contact(option));
        float score = bias;
        for (unsigned i = 0; i < coefficients.size(); ++i)
            score += coefficients[i] * contact[i];
        step.output.focus_scores[option] = score;
    }
}

template <NetworkLayout Layout>
void score_perception(std::span<const float> weights, const Observation &observation, Activations<Layout> &step) {
    for (unsigned i = 0; i < search_values; ++i)
        step.output.search[i] = default_search_controls[i] +
            affine(&weights[Layout.search_offset + i * (Layout.width + 1)], step.decision);
    std::array<float, retention_rows> coefficients{};
    for (unsigned i = 0; i < coefficients.size(); ++i)
        coefficients[i] = affine(&weights[Layout.retention_offset + i * (Layout.width + 1)], step.decision);
    for (unsigned contact = 0; contact < observed_contact_count; ++contact) {
        float score = 4.f + coefficients[0];
        const auto *row = observation.data() + contact_offset(contact);
        for (unsigned i = 0; i < contact_features; ++i)
            score += coefficients[i + 1] * row[i];
        step.output.retention[contact] = score;
    }
}

template <NetworkLayout Layout>
Activations<Layout> forward(std::span<const float> weights, const Observation &observation, const RecurrentState<Layout.memory_width> &previous,
                            unsigned focus_mask, LayerValues<Layout> *layers = nullptr) {
    Activations<Layout> step;
    const auto contacts = observed_context<Layout>(observation);
    const auto input = encode_input<Layout>(weights, observation, contacts);
    for (unsigned j = 0; j < Layout.width; ++j)
        step.encoded[j] = std::max(0.f, affine(&weights[encode_offset + j * (Layout.encoded_features + 1)], input));
    auto &memory = step.output.memory;
    for (const auto branch : branches<Layout>) {
        const unsigned columns = Layout.width + branch.size;
        std::array<float, 2 * Layout.width> recurrent_input;
        std::ranges::copy(step.encoded, recurrent_input.begin());
        std::copy_n(previous.hidden.begin() + branch.first, branch.size, recurrent_input.begin() + Layout.width);
        const bool complex_branch = Layout.complex_input != ComplexInput::None && branch.first == branches<Layout>.back().first;
        for (unsigned j = 0; j < branch.size; ++j) {
            const auto gate = [&](unsigned g) {
                const auto *row = &weights[branch.offset + (g * branch.size + j) * (columns + 1)];
                return accumulate_products(row[columns], row, recurrent_input.data(), columns);
            };
            const unsigned i = branch.first + j;
            step.input[i] = sigmoid(gate(0));
            step.forget[i] = sigmoid(gate(1));
            step.expose[i] = sigmoid(gate(3));
            const float candidate = gate(2);
            if (complex_branch) {
                step.candidate[i] = candidate;
                continue;
            }
            step.candidate[i] = std::tanh(candidate);
            memory.cell[i] = step.forget[i] * previous.cell[i] + step.input[i] * step.candidate[i];
            memory.hidden[i] = step.expose[i] * std::tanh(memory.cell[i]);
        }
        if constexpr (Layout.complex_input != ComplexInput::None)
            if (complex_branch)
                complex_branch_forward<Layout>(weights, complex_features<Layout.complex_input>(observation, contacts), previous, step);
    }
    for (unsigned j = 0; j < Layout.width; ++j)
        step.decision[j] = std::max(0.f, affine(&weights[Layout.decide_offset + j * (Layout.memory_width + 1)], memory.hidden));
    for (unsigned j = 0; j < score_count; ++j)
        step.output.scores[j] = affine(&weights[Layout.score_row(j)], step.decision);
    for (unsigned j = hold_aim; j < score_count; ++j) {
        const unsigned row = Layout.score_row(j);
        step.output.scores[j] += weights[row + Layout.width + 1] * (observation[TargetYawSin] / std::numbers::pi_v<float>) +
                                 weights[row + Layout.width + 2] * observation[TargetPitchError];
    }
    score_requests<Layout>(weights, observation, step);
    score_focus<Layout>(weights, observation, focus_mask, step);
    score_perception<Layout>(weights, observation, step);
    if (layers)
        *layers = {input, step.encoded, step.decision, step.input, step.forget, step.candidate, step.expose};
    return step;
}

template <NetworkLayout Layout>
void sequence_gradient(std::span<const float> online, std::span<const float> target,
                       const Sequence &sequence, std::span<float> gradient) {
    std::array<Activations<Layout>, sequence_steps> history;
    RecurrentState<Layout.memory_width> current{}, target_memory{};
    std::array<float, sequence_steps> best_target{};
    for (unsigned t = 0; t < sequence_steps; ++t) {
        if (!sequence[t].mask) {
            history[t] = {};
            current = target_memory = {};
            continue;
        }
        const auto &sample = sequence[t];
        history[t] = forward<Layout>(online, sample.observation, current, sample.focus_mask);
        current = history[t].output.memory;
        const auto next = forward<Layout>(target, sample.observation, target_memory, sample.focus_mask).output;
        target_memory = next.memory;
        const auto choice = best_masked_score(std::span(history[t].output.scores).template first<actions>(), sample.mask);
        if (choice < actions) {
            best_target[t] = next.scores[choice];
            if (sample.aim_mask && sample.aim_objective == AimObjective::Combat)
                best_target[t] += next.scores[best_aim(std::span(history[t].output.scores).template subspan<hold_aim>(), sample.aim_mask)];
            if (sequence[t].sense < first_terrain_request)
                best_target[t] += next.sense_scores[select_sense(history[t].output.sense_scores, sample.observation)];
            if (sample.focus < focus_actions) {
                const auto focus = best_masked_score(history[t].output.focus_scores, sample.focus_mask);
                if (focus < focus_actions)
                    best_target[t] += next.focus_scores[focus];
            }
        }
    }
    std::array<float, Layout.memory_width> hidden_grad{}, cell_grad{};
    for (unsigned t = sequence_steps - 1; t-- > burn_in;) {
        const auto &sample = sequence[t];
        const auto &step = history[t];
        const auto &previous = history[t - 1].output.memory;
        std::array<float, Layout.width> decision_grad{}, encoded_grad{};
        std::array<float, Layout.memory_width> previous_grad{};
        const auto output_gradient = [&](unsigned row, float amount) {
            for (unsigned j = 0; j < Layout.width; ++j) {
                gradient[row + j] += amount * step.decision[j];
                decision_grad[j] += amount * online[row + j];
            }
            gradient[row + Layout.width] += amount;
        };
        const auto score_gradient = [&](unsigned score, float amount) {
            const auto row = Layout.score_row(score);
            output_gradient(row, amount);
            if (score >= hold_aim) {
                gradient[row + Layout.width + 1] += amount * sample.observation[TargetYawSin] / std::numbers::pi_v<float>;
                gradient[row + Layout.width + 2] += amount * sample.observation[TargetPitchError];
            }
        };
        if (sample.action < actions) {
            const float expected = sample.reward + sample.discount * best_target[t + 1];
            const bool sensing = sample.sense < first_terrain_request;
            const float sense_value = sensing ? step.output.sense_scores[sample.sense] : 0.f;
            const float focus_value = sample.focus < focus_actions ? step.output.focus_scores[sample.focus] : 0.f;
            const bool combat_aim = sample.aim_mask && sample.aim_objective == AimObjective::Combat;
            const float aim_value = combat_aim ? step.output.scores[sample.aim] : 0.f;
            const float scale = sample.practice_action < score_count ? .25f : 1.f;
            const float error = scale * std::clamp(step.output.scores[sample.action] + aim_value +
                                                  sense_value + focus_value - expected, -1.f, 1.f);
            if (sample.perception_active) {
                const float advantage = std::clamp(expected - step.output.scores[sample.action] - aim_value -
                                                    sense_value - focus_value, -1.f, 1.f);
                const float log_probability = perception_log_probability(step.output.search, step.output.retention,
                    sample.search_action, sample.release_mask, sample.observation, (sample.perception_active & 2U) != 0);
                const float importance = std::exp(std::clamp(log_probability - sample.perception_log_probability, -2.f, 2.f));
                const float amount = perception_gradient_weight * advantage * importance;
                if (sample.perception_active & 2U)
                    for (unsigned i = 0; i < search_values; ++i)
                        output_gradient(Layout.search_offset + i * (Layout.width + 1),
                            std::clamp(amount * (step.output.search[i] - sample.search_action[i]) /
                                       (search_deviation * search_deviation), -1.f, 1.f));
                for (unsigned contact = 0; contact < observed_contact_count; ++contact) {
                    const auto *row = sample.observation.data() + contact_offset(contact);
                    if (!row[Present])
                        continue;
                    const bool kept = (sample.release_mask & (1U << contact)) == 0;
                    const float retention_error = amount * policy_loss::binary_gradient(step.output.retention[contact], kept);
                    output_gradient(Layout.retention_offset, retention_error);
                    for (unsigned i = 0; i < contact_features; ++i)
                        output_gradient(Layout.retention_offset + (i + 1) * (Layout.width + 1), retention_error * row[i]);
                }
            }
            score_gradient(sample.action, error);
            if (combat_aim)
                score_gradient(sample.aim, error);
            if (sensing) {
                const unsigned row = Layout.sense_offset + sense_row(sample.sense) * (Layout.width + 1);
                output_gradient(row, error);
                if (sample.sense) {
                    const unsigned contact = sense_contact(sample.sense);
                    for (unsigned key = 0; key < sense_key_features; ++key)
                        output_gradient(row + (1 + key) * (Layout.width + 1), error * sense_key(sample.observation, contact, key));
                }
            }
            if (sample.focus == 0) {
                output_gradient(Layout.focus_offset, error);
            } else if (sample.focus < focus_actions) {
                output_gradient(Layout.focus_offset + Layout.width + 1, error);
                const auto *contact = sample.observation.data() + contact_offset(focus_contact(sample.focus));
                for (unsigned i = 0; i < contact_features; ++i)
                    output_gradient(Layout.focus_offset + (i + 2) * (Layout.width + 1), error * contact[i]);
            }
        }
        if (sample.aim_mask && sample.aim_objective == AimObjective::Alignment) {
            const auto legal = sample.aim_mask | 1U;
            const float scale = aim_alignment_weight / std::popcount(legal);
            for (unsigned i = 0; i < aim_choices; ++i) {
                if (legal & (1U << i)) {
                    const float error = step.output.scores[hold_aim + i] - sample.aim_targets[i];
                    score_gradient(hold_aim + i, scale * std::clamp(error, -1.f, 1.f));
                }
            }
        }
        if constexpr (Layout.width == network_layout(NetworkSize::Cells384).width) {
            if (sample.aim_mask && sample.aim_objective == AimObjective::Fourier && online.size() > Layout.parameters)
                fourier_aim_gradient(online.subspan(Layout.parameters), sample, gradient.subspan(Layout.parameters));
        }
        const auto practice = sample.practice_action;
        unsigned other = score_count;
        if (practice < actions && (sample.mask & (1U << practice))) {
            const auto alternative = best_masked_score(std::span(step.output.scores).template first<actions>(),
                                                       sample.mask & ~(1U << practice));
            if (alternative < actions)
                other = alternative;
        } else if (sample.aim_objective == AimObjective::Combat && practice > hold_aim && practice < score_count &&
                   (sample.aim_mask & (1U << (practice - hold_aim)))) {
            other = best_aim(std::span(step.output.scores).template subspan<hold_aim>(),
                             sample.aim_mask & ~(1U << (practice - hold_aim)));
        }
        if (other < score_count) {
            const auto pressure = 2.f * std::clamp(.3f + step.output.scores[other] - step.output.scores[practice], 0.f, 1.f);
            score_gradient(practice, -pressure);
            score_gradient(other, pressure);
        }
        for (unsigned i = 0; i < Layout.width; ++i) {
            const float error = step.decision[i] > 0 ? decision_grad[i] : 0;
            const unsigned row = Layout.decide_offset + i * (Layout.memory_width + 1);
            for (unsigned j = 0; j < Layout.memory_width; ++j) {
                gradient[row + j] += error * step.output.memory.hidden[j];
                hidden_grad[j] += error * online[row + j];
            }
            gradient[row + Layout.memory_width] += error;
        }
        const auto contacts = observed_context<Layout>(sample.observation);
        for (const auto branch : branches<Layout>) {
            const unsigned columns = Layout.width + branch.size;
            std::array<float, Layout.width> tanh_cell, retained_grad;
            for (unsigned lane = 0; lane < branch.size; ++lane) {
                const unsigned i = branch.first + lane;
                const float exposed = std::tanh(step.output.memory.cell[i]);
                tanh_cell[lane] = exposed;
                cell_grad[i] += hidden_grad[i] * step.expose[i] * (1 - exposed * exposed);
                retained_grad[lane] = cell_grad[i];
            }
            if constexpr (Layout.complex_input != ComplexInput::None)
                if (branch.first == branches<Layout>.back().first)
                    complex_branch_gradient<Layout>(online, complex_features<Layout.complex_input>(sample.observation, contacts),
                                                    previous, step, cell_grad, retained_grad, gradient);
            for (unsigned lane = 0; lane < branch.size; ++lane) {
                const unsigned i = branch.first + lane;
                const float cell = cell_grad[i];
                const float in = step.input[i], forget = step.forget[i], candidate = step.candidate[i], expose = step.expose[i];
                const std::array errors{cell * candidate * in * (1 - in),
                                        retained_grad[lane] * previous.cell[i] * forget * (1 - forget),
                                        cell * in * (1 - candidate * candidate),
                                        hidden_grad[i] * tanh_cell[lane] * expose * (1 - expose)};
                cell_grad[i] = retained_grad[lane] * forget;
                for (unsigned g = 0; g < errors.size(); ++g) {
                    const float error = errors[g];
                    const unsigned row = branch.offset + (g * branch.size + lane) * (columns + 1);
                    for (unsigned j = 0; j < Layout.width; ++j) {
                        gradient[row + j] += error * step.encoded[j];
                        encoded_grad[j] += error * online[row + j];
                    }
                    for (unsigned j = 0; j < branch.size; ++j) {
                        gradient[row + Layout.width + j] += error * previous.hidden[branch.first + j];
                        previous_grad[branch.first + j] += error * online[row + Layout.width + j];
                    }
                    gradient[row + columns] += error;
                }
            }
        }
        hidden_grad = previous_grad;
        const auto input = encode_input<Layout>(online, sample.observation, contacts);
        std::array<float, Layout.encoded_features - scalar_features> input_grad{};
        for (unsigned i = 0; i < Layout.width; ++i) {
            const float error = step.encoded[i] > 0 ? encoded_grad[i] : 0;
            const unsigned row = encode_offset + i * (Layout.encoded_features + 1);
            for (unsigned j = 0; j < Layout.encoded_features; ++j)
                gradient[row + j] += error * input[j];
            gradient[row + Layout.encoded_features] += error;
            for (unsigned j = 0; j < input_grad.size(); ++j)
                input_grad[j] += error * online[row + scalar_features + j];
        }
        for (unsigned c = 0; c < observed_contact_count; ++c) {
            const unsigned feature = contact_offset(c);
            if (sample.observation[feature + Present] <= 0)
                continue;
            const unsigned group = contact_group(c);
            for (unsigned j = 0; j < contact_width; ++j) {
                if (contact_activation<Layout>(online, sample.observation, c, j) <= 0)
                    continue;
                const unsigned pool = group == neutral_group ? Layout.perception_column() - scalar_features : group * contact_width;
                float error = .25f * input_grad[pool + j];
                constexpr unsigned context = contact_context_offset - scalar_features;
                if (c == contacts[0])
                    error += input_grad[context + j];
                if (c == contacts[1])
                    error += input_grad[context + contact_width + j];
                const unsigned row = Layout.contact_encoder_offset + j * (contact_features + 1);
                for (unsigned f = 0; f < contact_features; ++f)
                    gradient[row + f] += error * sample.observation[feature + f];
                gradient[row + contact_features] += error;
            }
        }
        for (unsigned side = 0; side < effect_groups; ++side)
            for (unsigned c = 0; c < observed_effects_per_side; ++c) {
                const auto *effect = sample.observation.data() + PositiveEffects +
                                     (side * observed_effects_per_side + c) * EffectFeatures;
                if (effect[EffectStacks] <= 0)
                    continue;
                for (unsigned j = 0; j < effect_width; ++j) {
                    if (effect_activation<Layout>(online, effect, j) <= 0)
                        continue;
                    const float error = .25f * input_grad[2 * contact_width + side * effect_width + j];
                    const unsigned row = Layout.effect_encoder_offset + j * (EffectFeatures + 1);
                    for (unsigned f = 0; f < EffectFeatures; ++f)
                        gradient[row + f] += error * effect[f];
                    gradient[row + EffectFeatures] += error;
                }
            }
    }
}

template <NetworkLayout Layout>
void initialize(std::span<float> weights, std::uint32_t seed) {
    std::mt19937 random(seed);
    constexpr unsigned components = Layout.components();
    const auto uniform = [&] { return static_cast<float>(random() >> 8) * (1.f / 16777216.f); };
    if constexpr (Layout.full_complex) {
        for (auto &weight : weights)
            weight = (2 * uniform() - 1) * .005f;
    } else {
        std::ranges::fill(weights, 0.f);
    }
    std::ranges::fill(weights.subspan(Layout.search_offset * components), 0.f);
    const auto layer = [&](unsigned offset, unsigned in, unsigned out, float scale, unsigned stride = 0) {
        const float radius = scale * std::sqrt((6.f / components) / static_cast<float>(in + out));
        const unsigned columns = stride ? stride : in + 1;
        for (unsigned row = 0; row < out; ++row)
            for (unsigned col = 0; col < in; ++col)
                for (unsigned part = 0; part < components; ++part)
                    weights[components * (offset + row * columns + col) + part] = (2 * uniform() - 1) * radius;
    };
    const auto real = [&](unsigned parameter) -> float & { return weights[components * parameter]; };
    layer(encode_offset, Layout.full_complex ? Layout.encoded_features : contact_context_offset,
          Layout.width, 1, Layout.encoded_features + 1);
    layer(Layout.contact_encoder_offset, ContactCombat, contact_width, .65f, contact_features + 1);
    for (unsigned row = 0; row < contact_width; ++row) {
        const auto combat = components * (Layout.contact_encoder_offset + row * (contact_features + 1) + ContactCombat);
        std::ranges::fill(weights.subspan(combat, components), 0.f);
    }
    layer(Layout.effect_encoder_offset, EffectFeatures, effect_width, .65f);
    for (unsigned j = 0; j < effect_width; ++j)
        real(Layout.effect_encoder_offset + j * (EffectFeatures + 1) + EffectFeatures) += .06f;
    for (const auto branch : branches<Layout>) {
        const unsigned columns = Layout.width + branch.size;
        layer(branch.offset, columns, 4 * branch.size, 1);
        for (unsigned j = 0; j < branch.size; ++j) {
            const auto bias = branch.offset + (branch.size + j) * (columns + 1) + columns;
            if constexpr (Layout.duel) {
                if (branch.first == Layout.width + Layout.extra_width) {
                    // The gated experiment spreads its slow memories over
                    // four to forty-eight decisions; Duel retains four to sixteen.
                    // Forty-eight keeps the logit inside the checkpoint's [-4, 4] bound.
                    const float span = 4.f * std::pow(Layout.gated_residual ? 12.f : 4.f,
                                                     static_cast<float>(j) / (branch.size - 1));
                    const float retained = std::exp(-1.f / span);
                    real(bias) = std::log(retained / (1.f - retained));
                    weights[components * bias + 1] = .25f * (2 * uniform() - 1);
                    continue;
                }
            }
            real(bias) += branch.first == 0 ? 1.f : branch.first == Layout.width ? 1.4f : 1.8f;
        }
    }
    layer(Layout.decide_offset, Layout.memory_width, Layout.width, 1);
    if constexpr (Layout.full_complex) {
        layer(Layout.residual_offset, Layout.residual_columns - 1, Layout.residual_width, 1);
        if constexpr (Layout.gated_residual) {
            layer(Layout.residual_gate_offset, Layout.residual_columns - 1, Layout.residual_width, .5f);
            // Start each complex gate half-open with zero rotation. Both
            // components remain trainable, including their input projections.
            for (unsigned j = 0; j < Layout.residual_width; ++j) {
                const auto bias = components * (Layout.residual_gate_offset + (j + 1) * Layout.residual_columns - 1);
                weights[bias] = weights[bias + 1] = 0.f;
            }
        }
        layer(Layout.residual_projection_offset, Layout.residual_width, Layout.width, .5f);
    }
    layer(Layout.output_offset, Layout.width, actions, .1f);
    real(Layout.output_offset + Layout.width) += .045f; // Begin near the native policy.
    // Begin with small corrections toward the selected enemy. These weights are
    // trainable, including the preference to hold aim and the recurrent inputs.
    for (unsigned i = 0; i < aim_choices; ++i) {
        const auto coefficients = aim_coefficients(aim_steps[i]);
        const auto first = Layout.score_row(hold_aim + i) + Layout.width;
        for (unsigned j = 0; j < coefficients.size(); ++j)
            real(first + j) += coefficients[j];
    }
    real(Layout.sense_offset + Layout.width) += .012f; // Explore requests in Learn before preferring them in Frozen.
    real(Layout.focus_offset + Layout.width) += .015f;
    if constexpr (Layout.full_complex) {
        constexpr auto geometry = Layout.contact_geometry_offset;
        for (auto &weight : weights.subspan(components * geometry, components * complex_contact_parameters))
            weight = (2 * uniform() - 1) * .08f;
        if constexpr (Layout.duel) {
            constexpr auto attention = geometry + complex_contact_parameters;
            for (unsigned head = 0; head < contact_width; ++head) {
                const unsigned row = attention + head * attention_weights_per_head;
                layer(row, attention_query_inputs, attention_axes, .35f);
                layer(row + attention_axes * (attention_query_inputs + 1), attention_key_inputs, attention_axes, .35f);
            }
        }
        if constexpr (Layout.complex_aim)
            std::ranges::fill(weights.subspan(Layout.complex_aim_offset * components), 0.f);
    }
}

template <typename Function>
decltype(auto) with_layout(NetworkSize size, Function function) {
    switch (size) {
    case NetworkSize::Compact: return function.template operator()<network_layout(NetworkSize::Compact)>();
    case NetworkSize::Cells96: return function.template operator()<network_layout(NetworkSize::Cells96)>();
    case NetworkSize::Cells128: return function.template operator()<network_layout(NetworkSize::Cells128)>();
    case NetworkSize::Cells384: return function.template operator()<network_layout(NetworkSize::Cells384)>();
    case NetworkSize::ComplexCartesian384: return function.template operator()<network_layout(NetworkSize::ComplexCartesian384)>();
    case NetworkSize::ComplexBearing384: return function.template operator()<network_layout(NetworkSize::ComplexBearing384)>();
    case NetworkSize::FullComplex384:
    case NetworkSize::FullComplexDuel:
    case NetworkSize::FullComplexGated:
    case NetworkSize::AutonomousComplex:
    case NetworkSize::AutonomousTypedClocked: throw std::invalid_argument("The full complex combat network requires DirectCompute");
    }
    std::terminate();
}
unsigned best_masked_score(std::span<const float> scores, unsigned mask) {
    const auto end = static_cast<unsigned>(scores.size());
    unsigned choice = end;
    for (unsigned i = 0; i < end; ++i)
        if ((mask & (1U << i)) && std::isfinite(scores[i]) && (choice == end || scores[i] > scores[choice]))
            choice = i;
    return choice;
}

unsigned select_sense(std::span<const float, sense_actions> scores, const Observation &observation) {
    unsigned choice = 0;
    for (unsigned request = 1; request < first_terrain_request; ++request)
        if (available_sense(observation, request) && std::isfinite(scores[request]) &&
            (!std::isfinite(scores[choice]) || scores[request] > scores[choice]))
            choice = request;
    return choice;
}
} // namespace

Weights initial_weights(std::uint32_t seed) {
    Weights weights;
    initialize<compact_layout>(weights, seed);
    return weights;
}

NetworkOutput infer(const Weights &weights, const NetworkInput &input, NetworkLayers *layers) {
    return forward<compact_layout>(weights, input.observation, input.memory, input.focus_mask, layers).output;
}

void initialize_cpu_weights(NetworkSize size, std::span<float> weights, std::uint32_t seed) {
    with_layout(size, [&]<NetworkLayout Layout> {
        assert(weights.size() == Layout.parameters);
        initialize<Layout>(weights, seed);
    });
}

void initialize_complex_weights(NetworkSize size, std::span<float> weights, std::uint32_t seed) {
    assert(network_layout(size).full_complex && weights.size() == network_layout(size).weight_words());
    if (size == NetworkSize::FullComplexGated)
        initialize<network_layout(NetworkSize::FullComplexGated)>(weights, seed);
    else if (size == NetworkSize::FullComplexDuel)
        initialize<network_layout(NetworkSize::FullComplexDuel)>(weights, seed);
    else
        initialize<network_layout(NetworkSize::FullComplex384)>(weights, seed);
}

void initialize_fourier_aim(std::span<float> weights, std::uint32_t seed) {
    assert(weights.size() == fourier_aim_parameters);
    std::mt19937 random(seed);
    for (auto &weight : weights.first(fourier_frequency_weights)) {
        const auto uniform = static_cast<float>(random() >> 8) * (1.f / 16777216.f);
        weight = (2.f * uniform - 1.f) * .45f;
    }
    std::ranges::fill(weights.subspan(fourier_frequency_weights), 0.f);
}

NetworkOutput infer_cpu_network(NetworkSize size, std::span<const float> weights, const NetworkInput &input,
                                std::span<float> hidden, std::span<float> cell, NetworkTrace *trace) {
    return with_layout(size, [&]<NetworkLayout Layout> {
        assert(weights.size() == Layout.parameters);
        assert(hidden.size() == Layout.memory_width && cell.size() == Layout.memory_width);
        RecurrentState<Layout.memory_width> previous;
        std::ranges::copy(hidden, previous.hidden.begin());
        std::ranges::copy(cell, previous.cell.begin());
        LayerValues<Layout> layers;
        const auto output = forward<Layout>(weights, input.observation, previous, input.focus_mask, trace ? &layers : nullptr).output;
        std::ranges::copy(output.memory.hidden, hidden.begin());
        std::ranges::copy(output.memory.cell, cell.begin());
        if (trace) {
            const auto save = [](auto &to, const auto &from) { to.assign(from.begin(), from.end()); };
            save(trace->dense_input, layers.dense_input);
            save(trace->encoded, layers.encoded);
            save(trace->decision, layers.decision);
            save(trace->input_gate, layers.input_gate);
            save(trace->forget_gate, layers.forget_gate);
            save(trace->candidate, layers.candidate);
            save(trace->output_gate, layers.output_gate);
            save(trace->previous_hidden, previous.hidden);
            save(trace->previous_cell, previous.cell);
            save(trace->hidden, output.memory.hidden);
            save(trace->cell, output.memory.cell);
        }
        if constexpr (Layout.memory_width == memory_width)
            return output;
        else
            return NetworkOutput{.scores = output.scores, .sense_scores = output.sense_scores, .focus_scores = output.focus_scores,
                                 .search = output.search, .retention = output.retention};
    });
}

unsigned best_action(const NetworkOutput &output, unsigned mask) {
    return best_masked_score(std::span(output.scores).first<actions>(), mask);
}

AimScores geometric_aim_scores(float yaw_error, float pitch_error) {
    AimScores scores;
    for (unsigned i = 0; i < aim_choices; ++i) {
        const auto [bias, yaw, pitch] = aim_coefficients(aim_steps[i]);
        scores[i] = bias + (yaw * yaw_error + pitch * pitch_error);
    }
    return scores;
}

AimScores corrected_aim_scores(const AimScores &reference, const AimCorrection &correction) {
    auto scores = reference;
    for (unsigned i = 0; i < aim_choices; ++i) {
        const auto coefficients = aim_coefficients(aim_steps[i]);
        scores[i] += coefficients[1] * correction[0] + coefficients[2] * correction[1];
    }
    return scores;
}

AimScores fourier_aim_scores(const AimScores &reference, std::span<const float> weights, const Observation &observation) {
    auto correction = evaluate_fourier_aim(weights, observation).correction;
    for (auto &angle : correction)
        angle = fourier_aim_limit * std::clamp(angle, -1.f, 1.f);
    return corrected_aim_scores(reference, correction);
}

AimScores policy_aim_scores(const NetworkOutput &output, const AimScores &reference, AimObjective objective) {
    if (objective == AimObjective::Fixed)
        return reference;
    AimScores scores;
    std::copy_n(output.scores.begin() + hold_aim, aim_choices, scores.begin());
    if (objective == AimObjective::Alignment)
        for (unsigned i = 0; i < aim_choices; ++i) {
            const float adjustment = std::isfinite(scores[i]) ? scores[i] - reference[i] : 0.f;
            scores[i] = reference[i] + std::clamp(adjustment, -aim_adjustment_limit, aim_adjustment_limit);
        }
    return scores;
}

namespace {
AimVector aim_pair(const AimScores &scores, unsigned first, double step) {
    // The opposing geometric scores differ by 4 * .35 * step * angle.
    const AimVector positive{scores[first + 1], scores[first + 2]};
    const AimVector negative{scores[first], scores[first + 3]};
    return (positive - negative) / (4. * .35 * step);
}

AimVector limit_aim(AimVector angle, double limit) {
    const double size = std::abs(angle);
    return size > limit ? angle * (limit / size) : angle;
}
constexpr double aim_lock_tolerance = .003; // About 0.17 degrees.

AimRateChoice compete_aim_rates(AimVector error, AimVector coarse, AimVector fine, unsigned mask,
                               double decision_seconds, double maximum_rate) {
    constexpr double coarse_cost = .055 * .055;
    AimRateChoice result;
    double best_gain = 0.;
    const double budget = decision_seconds * maximum_rate;
    for (const unsigned first : {5u, 1u}) {
        const bool precise = first == 5;
        const auto candidate = precise ? fine : coarse;
        if (!std::isfinite(std::abs(candidate)))
            continue;
        const unsigned yaw = first + (candidate.real() > 0 ? 1 : 0);
        const unsigned pitch = first + (candidate.imag() > 0 ? 2 : 3);
        const AimVector legal{mask & (1u << yaw) ? candidate.real() : 0., mask & (1u << pitch) ? candidate.imag() : 0.};
        const auto delta = limit_aim(legal, precise ? std::min(budget, fine_aim_step) : budget);
        const double gain = std::norm(error) - std::norm(error - delta) - (precise ? 0. : coarse_cost);
        if (gain > best_gain) {
            best_gain = gain;
            const bool yaw = std::abs(delta.real()) >= std::abs(delta.imag());
            const unsigned direction = yaw ? (delta.real() > 0 ? 1u : 0u) : (delta.imag() > 0 ? 2u : 3u);
            result = {hold_aim + first + direction, delta / decision_seconds};
        }
    }
    return result;
}
} // namespace

AimVector aim_error_vector(const AimScores &reference) { return aim_pair(reference, 1, coarse_aim_step); }

float perception_log_probability(const SearchControls &means, std::span<const float, observed_contact_count> retention,
                                 const SearchControls &action, unsigned release_mask, const Observation &observation,
                                 bool explore_search) {
    float result = 0;
    for (unsigned i = 0; explore_search && i < search_values; ++i) {
        const float difference = (action[i] - means[i]) / search_deviation;
        result -= .5f * difference * difference;
    }
    for (unsigned contact = 0; contact < observed_contact_count; ++contact) {
        if (!observation[contact_offset(contact) + Present])
            continue;
        const float value = std::clamp(retention[contact], -40.f, 40.f);
        const bool released = release_mask & (1U << contact);
        const float signed_value = released ? value : -value;
        result -= std::max(signed_value, 0.f) + std::log1p(std::exp(-std::abs(signed_value)));
    }
    return result;
}

AimRateChoice select_aim_rate(const AimScores &reference, const AimScores &proposals, unsigned mask,
                              double decision_seconds, double maximum_rate) {
    auto error = aim_error_vector(reference);
    if (!std::isfinite(std::abs(error)) || !(decision_seconds > 0) || !(maximum_rate > 0))
        return {};
    error.real(std::remainder(error.real(), 2 * std::numbers::pi));
    if (std::abs(error) <= aim_lock_tolerance)
        return {};
    const auto proposal = [&](unsigned first, double step) {
        const auto adjustment = aim_pair(proposals, first, step) - aim_pair(reference, first, step);
        return error + limit_aim(adjustment, std::min(fine_aim_step, .5 * std::abs(error)));
    };
    return compete_aim_rates(error, proposal(1, coarse_aim_step), proposal(5, fine_aim_step),
                             mask, decision_seconds, maximum_rate);
}

AimRateChoice select_complex_aim_rate(const ComplexAimOutput &output, AimVector observed_error, unsigned mask,
                                      double decision_seconds, double maximum_rate) {
    if (!mask || !(decision_seconds > 0) || !(maximum_rate > 0) || !std::isfinite(std::abs(observed_error)) ||
        !std::ranges::all_of(output, [](auto value) { return std::isfinite(std::abs(value)); }))
        return {};
    constexpr double tau = 2 * std::numbers::pi;
    const auto direction = output[AimLock];
    const double yaw = std::abs(direction) > 1e-7 ? std::arg(direction) : observed_error.real();
    // The phase predicts yaw. Pitch retains its bounded signed representation.
    AimVector correction{yaw - observed_error.real(), output[PitchLock].real() * fine_aim_step - observed_error.imag()};
    correction.real(std::remainder(correction.real(), tau));
    auto error = observed_error + limit_aim(correction, .10);
    error.real(std::remainder(error.real(), tau));
    if (std::abs(error) <= aim_lock_tolerance)
        return {};

    const auto unit_components = [](AimVector value) {
        return AimVector{std::clamp(value.real(), 0., 1.), std::clamp(value.imag(), 0., 1.)};
    };
    const auto drive = unit_components(output[PositiveDirection]) - unit_components(output[NegativeDirection]);
    const auto signed_speed = [&](double strength, double direction) {
        return direction == 0. ? 0. : std::copysign(strength, direction);
    };
    const auto proposal = [&](unsigned head, double limit) {
        const auto sensitivity = unit_components(output[head]);
        return limit * AimVector{signed_speed(sensitivity.real(), drive.real()),
                                 signed_speed(sensitivity.imag(), drive.imag())};
    };
    const auto budget = decision_seconds * maximum_rate;
    return compete_aim_rates(error, proposal(CoarseSensitivity, budget),
        proposal(FineSensitivity, std::min(budget, fine_aim_step)), mask, decision_seconds, maximum_rate);
}

unsigned best_aim(std::span<const float, aim_choices> scores, unsigned mask) {
    const auto choice = best_masked_score(scores, mask | 1U);
    return choice < aim_choices ? hold_aim + choice : hold_aim;
}

unsigned best_aim(const NetworkOutput &output, unsigned mask) {
    return best_aim(std::span(output.scores).subspan<hold_aim>(), mask);
}

unsigned best_focus(const NetworkOutput &output, unsigned mask) { return best_masked_score(output.focus_scores, mask); }

bool available_sense(const Observation &observation, unsigned request) {
    if (request == 0)
        return true;
    if (request >= sense_actions)
        return false;
    if (sense_terrain(request)) {
        const unsigned kind = (request - first_terrain_request) / terrain_targets;
        return observation[CanProbeTerrain + kind] > 0 &&
               observation[terrain_target_offset(sense_terrain_target(request)) + PointPresent] > 0;
    }
    const unsigned contact = sense_contact(request);
    const auto *row = observation.data() + contact_offset(contact);
    const bool ally = row[Relation] > 0;
    return row[Present] > 0 && row[KnownDead] <= 0 &&
           (sense_cover(request) ? !ally && row[Visible] > 0 : ally || row[Visible] > 0);
}

unsigned best_sense(const NetworkOutput &output, const Observation &observation) {
    return select_sense(output.sense_scores, observation);
}

unsigned training_examples(std::span<const Sequence> batch) {
    unsigned count = 0;
    for (const auto &sequence : batch)
        for (unsigned t = burn_in; t < sequence_steps - 1; ++t)
            count += sequence[t].action < actions;
    return count;
}

float training_rate(std::span<const Sequence> batch) {
    for (const auto &sequence : batch)
        for (unsigned t = burn_in; t < sequence_steps - 1; ++t)
            if (sequence[t].practice_action < score_count)
                return .018f;
    return learning_rate;
}

namespace {
template <NetworkLayout Layout>
void batch_gradient(std::span<const float> online, std::span<const float> target,
                    std::span<const Sequence> batch, std::span<float> gradient) {
    std::ranges::fill(gradient, 0.f);
    for (const auto &sequence : batch)
        sequence_gradient<Layout>(online, target, sequence, gradient);
}

void apply_gradient(std::span<const float> online, std::span<const float> gradient, unsigned count,
                    float rate, std::span<float> updated) {
    for (std::size_t i = 0; i < online.size(); ++i)
        updated[i] = std::clamp(online[i] - rate * std::clamp(gradient[i] / count, -1.f, 1.f), -4.f, 4.f);
}

template <typename Accumulate>
bool train_batch(std::span<const float> online, std::span<const float> target, std::span<const Sequence> batch,
                 std::span<float> gradient, std::span<float> candidate, float rate_scale,
                 std::span<float> average, bool has_average, Accumulate accumulate) {
    auto count = training_examples(batch);
    if (!count)
        return false;
    accumulate(online, target, batch, gradient);
    if (!std::ranges::all_of(gradient, [](float value) { return std::isfinite(value); }))
        return false;
    if (!average.empty()) {
        for (auto &value : gradient)
            value /= count;
        if (has_average)
            for (std::size_t i = 0; i < gradient.size(); ++i)
                average[i] = grokfast_decay * average[i] + (1.f - grokfast_decay) * gradient[i];
        else
            std::ranges::copy(gradient, average.begin());
        for (std::size_t i = 0; i < gradient.size(); ++i)
            gradient[i] += grokfast_gain * average[i];
        count = 1;
    }
    apply_gradient(online, gradient, count, training_rate(batch) * rate_scale, candidate);
    return true;
}
} // namespace

struct CpuTrainingWorkers::Impl {
    using Gradient = decltype(&sequence_gradient<compact_layout>);
    std::array<std::thread, training_batch - 1> threads;
    unsigned count = 0;
    std::array<std::vector<float>, training_batch> partials;
    std::span<const float> online, target;
    std::span<const Sequence> batch;
    Gradient gradient = nullptr;
    std::mutex mutex;
    std::condition_variable ready, finished;
    std::atomic_size_t next{0};
    unsigned generation = 0, pending = 0;
    bool stopping = false;

    Impl() {
        const auto concurrency = std::thread::hardware_concurrency();
        // Keep a logical CPU for the simulation and one for the coordinator.
        const auto desired = std::min(concurrency, training_batch + 1);
        try {
            for (; count + 2 < desired; ++count)
                threads[count] = std::thread([this] { worker(); });
        } catch (const std::system_error &) {
            // Use the workers that started, or the serial path.
        }
    }

    ~Impl() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        ready.notify_all();
        for (unsigned i = 0; i < count; ++i)
            threads[i].join();
    }

    void evaluate() {
        for (auto index = next.fetch_add(1, std::memory_order_relaxed); index < batch.size();
             index = next.fetch_add(1, std::memory_order_relaxed)) {
            auto &partial = partials[index];
            std::ranges::fill(partial, 0.f);
            gradient(online, target, batch[index], partial);
        }
    }

    void worker() {
        unsigned seen = 0;
        std::unique_lock lock(mutex);
        for (;;) {
            ready.wait(lock, [&] { return stopping || seen != generation; });
            if (stopping)
                return;
            seen = generation;
            lock.unlock();
            evaluate();
            lock.lock();
            if (--pending == 0)
                finished.notify_one();
        }
    }

    void run(std::span<const float> weights, std::span<const float> target_weights,
             std::span<const Sequence> sequences, std::span<float> result, Gradient compute) {
        for (auto &partial : std::span(partials).first(sequences.size()))
            partial.resize(result.size());
        {
            std::lock_guard lock(mutex);
            online = weights;
            target = target_weights;
            batch = sequences;
            gradient = compute;
            next.store(0, std::memory_order_relaxed);
            pending = count;
            ++generation;
        }
        ready.notify_all();
        evaluate();
        {
            std::unique_lock lock(mutex);
            finished.wait(lock, [&] { return pending == 0; });
        }
        // Reduce in replay order, independent of which worker ran a sequence.
        std::ranges::copy(partials.front(), result.begin());
        for (const auto &partial : std::span(partials).subspan(1, sequences.size() - 1))
            for (std::size_t i = 0; i < result.size(); ++i)
                result[i] += partial[i];
    }
};

CpuTrainingWorkers::CpuTrainingWorkers() : impl_(std::make_unique<Impl>()) {}
CpuTrainingWorkers::~CpuTrainingWorkers() = default;

void CpuTrainingWorkers::batch_gradient(NetworkSize size, std::span<const float> online,
                                        std::span<const float> target, std::span<const Sequence> batch,
                                        std::span<float> gradient) {
    with_layout(size, [&]<NetworkLayout Layout> {
        if (impl_->count && batch.size() > 1 && batch.size() <= training_batch)
            impl_->run(online, target, batch, gradient, &sequence_gradient<Layout>);
        else
            combat_ai::batch_gradient<Layout>(online, target, batch, gradient);
    });
}

Weights train(const Weights &online, const Weights &target, std::span<const Sequence> batch,
              CpuTrainingWorkers *workers) {
    const auto count = training_examples(batch);
    if (!count)
        return online;
    Weights gradient, updated;
    if (workers)
        workers->batch_gradient(NetworkSize::Compact, online, target, batch, gradient);
    else
        batch_gradient<compact_layout>(online, target, batch, gradient);
    apply_gradient(online, gradient, count, training_rate(batch), updated);
    return updated;
}

bool train_cpu_batch(const Weights &online, const Weights &target, std::span<const Sequence> batch,
                     TrainingScratch &scratch, float rate_scale, std::optional<Weights> *average,
                     CpuTrainingWorkers *workers) {
    const bool has_average = average && average->has_value();
    if (average && !has_average)
        average->emplace();
    const bool trained = train_batch(online, target, batch, scratch.gradient, scratch.candidate, rate_scale,
                                    average ? std::span<float>(average->value()) : std::span<float>{},
                                    has_average, [workers](auto weights, auto target, auto batch, auto gradient) {
        if (workers)
            workers->batch_gradient(NetworkSize::Compact, weights, target, batch, gradient);
        else
            batch_gradient<compact_layout>(weights, target, batch, gradient);
    });
    if (!trained && average && !has_average)
        average->reset();
    return trained;
}

bool train_cpu_network(NetworkSize size, std::span<const float> online, std::span<const float> target,
                       std::span<const Sequence> batch, std::span<float> gradient, std::span<float> candidate,
                       float rate_scale, std::vector<float> *average, CpuTrainingWorkers *workers) {
    return with_layout(size, [&]<NetworkLayout Layout> {
        assert(online.size() == Layout.parameters ||
               (size == NetworkSize::Cells384 && online.size() == Layout.parameters + fourier_aim_parameters));
        assert(target.size() == online.size() && gradient.size() == online.size() && candidate.size() == online.size());
        const bool has_average = average && !average->empty();
        if (average && !has_average)
            average->resize(online.size());
        const bool trained = train_batch(online, target, batch, gradient, candidate, rate_scale,
                                         average ? std::span<float>(*average) : std::span<float>{}, has_average,
            [workers, size](auto weights, auto target, auto batch, auto partial) {
                if (workers)
                    workers->batch_gradient(size, weights, target, batch, partial);
                else
                    batch_gradient<Layout>(weights, target, batch, partial);
            });
        if (!trained && average && !has_average)
            average->clear();
        return trained;
    });
}
} // namespace curved::combat_ai
