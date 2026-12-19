#pragma once

namespace curved {
// The C++ backend passes the network dimensions and weight offsets as macros.
inline constexpr auto combat_gpu_shader = R"HLSL(
#define MEMORY_WORDS (MEMORY_WIDTH * (1 + FULL_COMPLEX))
#define INPUT_STRIDE (FEATURES + 2 * MEMORY_WORDS + 2)
#define REPLAY_STRIDE (FEATURES + 22 + AIM_CHOICES)
#define REPLAY_PERCEPTION (FEATURES + 11 + AIM_CHOICES)
#define REPLAY_RELEASE (REPLAY_PERCEPTION + 1)
#define REPLAY_SEARCH (REPLAY_PERCEPTION + 2)
#define REPLAY_PERCEPTION_LOGP (REPLAY_SEARCH + SEARCH_VALUES)
#define SEARCH_SIGMA .08
#define PERCEPTION_WEIGHT .02
#define REPLAY_FOCUS_MASK (FEATURES + 6)
#define REPLAY_FOCUS (FEATURES + 7)
#define REPLAY_AIM_MASK (FEATURES + 8)
#define REPLAY_AIM (FEATURES + 9)
#define REPLAY_AIM_OBJECTIVE (FEATURES + 10)
#define REPLAY_AIM_TARGETS (FEATURES + 11)
#define HOLD_AIM ACTIONS
#define SCORE_COUNT (ACTIONS + AIM_CHOICES)
#define LEARN_STEPS (SEQUENCE - BURN_IN - 1)
#define SENSE_KIND_ROWS (SENSE_KEYS + 1)
#define SENSE_ROWS (1 + 2 * SENSE_KIND_ROWS)
#define TOTAL_CONTACTS (2 * CONTACTS)
#define FIRST_NEUTRAL_REQUEST (1 + 2 * TOTAL_CONTACTS)
#define CONTACT_CONTEXT_OFFSET (SCALARS + 2 * CONTACT_WIDTH + EFFECT_GROUPS * EFFECT_WIDTH)
#define FOCUS_ACTIONS (1 + OBSERVED_CONTACTS)
#define FOCUS_ROWS (2 + CONTACT_FEATURES)
#if TERRAIN_SENSING
#define MODEL_SENSE_ACTIONS SENSE_ACTIONS
#else
#define MODEL_SENSE_ACTIONS FIRST_TERRAIN_REQUEST
#endif
#define OUTPUT_STEERING (SCORE_COUNT + 2 * MEMORY_WORDS + SENSE_ACTIONS + FOCUS_ACTIONS)
#define OUTPUT_PERCEPTION (OUTPUT_STEERING + 2 * STEERING_HEADS * COMPLEX_AIM)
#define OUTPUT_STRIDE (OUTPUT_PERCEPTION + SEARCH_VALUES + OBSERVED_CONTACTS)
#define FIRST_NEUTRAL_COVER (FIRST_NEUTRAL_REQUEST + NEUTRAL_CONTACTS)
#define RETENTION_ROWS (1 + CONTACT_FEATURES)
#define SPARSE_OFFSET (WIDE * OUTPUT_OFFSET)
#define GRADIENT_STRIDE (PARAMETERS - SPARSE_OFFSET)
#define GRADIENT(base, p) result[(base) + (p) - SPARSE_OFFSET]
#define NO_RESIDUAL_HISTORY 0xffffffffu
float sigmoid(float x) { return 1.0 / (1.0 + exp(-x)); }

#if COMPLEX_KIND || FULL_COMPLEX
float2 complex_mul(float2 a, float2 b) {
    return float2(a.x*b.x - a.y*b.y, a.x*b.y + a.y*b.x);
}
#endif

#if FULL_COMPLEX
typedef float2 Value;
struct Gates { float4 real_part, imag_part; };

Value lift(float x) { return float2(x, 0); }
Value product(Value x, Value y) { return complex_mul(x, y); }
// Gradients use real and imaginary coordinates for the real-valued loss.
Value adjoint(Value x, Value error) { return complex_mul(float2(x.x, -x.y), error); }
float project_score(Value x) { return x.x + .5 * x.y; }
Value score_error(float x) { return float2(x, .5 * x); }
Value relu_error(Value activated, Value error) {
    return float2(activated.x > 0 ? error.x : 0, activated.y > 0 ? error.y : 0);
}

// The modulus is the sigmoid of the real coordinate. The imaginary coordinate
// rotates the gate. Forgetting remains contractive for any phase.
Value recurrent_gate(Value x) {
    return sigmoid(x.x) * float2(1, x.y) * rsqrt(1 + x.y * x.y);
}
Value recurrent_gate_error(Value gate, Value error) {
    const float square = dot(gate, gate);
    const float phase_derivative = gate.x * gate.x / max(square, 1e-24);
    return float2(dot(gate, error) * (1 - sqrt(square)),
                  (gate.x * error.y - gate.y * error.x) * phase_derivative);
}
Gates make_gates(Value input_gate, Value forget_gate, Value candidate, Value output_gate) {
    Gates g;
    g.real_part = float4(input_gate.x, forget_gate.x, candidate.x, output_gate.x);
    g.imag_part = float4(input_gate.y, forget_gate.y, candidate.y, output_gate.y);
    return g;
}
Value gate_at(Gates g, uint k) { return float2(g.real_part[k], g.imag_part[k]); }
Gates add_gates(Gates a, Gates b) {
    Gates g;
    g.real_part = a.real_part + b.real_part;
    g.imag_part = a.imag_part + b.imag_part;
    return g;
}
Gates accumulate_gates(Gates sum, Gates w, Value x) {
    sum.real_part += w.real_part * x.x - w.imag_part * x.y;
    sum.imag_part += w.real_part * x.y + w.imag_part * x.x;
    return sum;
}
Value gate_adjoint(Gates w, Gates error) {
    return float2(dot(w.real_part, error.real_part) + dot(w.imag_part, error.imag_part),
                  dot(w.real_part, error.imag_part) - dot(w.imag_part, error.real_part));
}
#else
typedef float Value;
typedef float4 Gates;
Value lift(float x) { return x; }
Value product(Value x, Value y) { return x * y; }
Value adjoint(Value x, Value error) { return x * error; }
float project_score(Value x) { return x; }
Value score_error(float x) { return x; }
Value relu_error(Value activated, Value error) { return activated > 0 ? error : 0; }
Value recurrent_gate(Value x) { return sigmoid(x); }
Value recurrent_gate_error(Value gate, Value error) { return error * gate * (1 - gate); }
Gates make_gates(Value a, Value b, Value c, Value d) { return float4(a, b, c, d); }
Value gate_at(Gates g, uint k) { return g[k]; }
Gates add_gates(Gates a, Gates b) { return a + b; }
Gates accumulate_gates(Gates sum, Gates w, Value x) { return sum + w * x; }
Value gate_adjoint(Gates w, Gates error) { return dot(w, error); }
#endif

Value dense_activation(Value z) {
#if DUEL
    // Bounds magnitude while keeping the direction in the complex plane.
    return z * rsqrt(1 + dot(z, z));
#else
    return max(0, z);
#endif
}

Value dense_error(Value activation, Value error) {
#if DUEL
    return sqrt(max(0, 1 - dot(activation, activation))) * (error - activation * dot(activation, error));
#else
    return relu_error(activation, error);
#endif
}

StructuredBuffer<Value> weights : register(t0);
StructuredBuffer<uint> input_rows : register(t1);
StructuredBuffer<uint> replay : register(t2);
StructuredBuffer<Value> gradients : register(t3);
StructuredBuffer<Value> forward_weights : register(t4);
StructuredBuffer<Value> replay_history : register(t5);
StructuredBuffer<Value> prepared_inputs : register(t6);
StructuredBuffer<Value> rollout_rows : register(t7);
StructuredBuffer<Value> resident_average : register(t8);
StructuredBuffer<uint> shared_flags : register(t9);
RWStructuredBuffer<float> output_rows : register(u0);
#if FULL_COMPLEX
RWStructuredBuffer<Value> model_rows : register(u5);
#if GATED_RESIDUAL
// Keep the complete contact and mount observations below the cs_5_0 shared
// memory limit. Seven tiles cover all 2080 channels, with 64 in the last tile.
#define RESIDUAL_TILE (MEMORY_WIDTH - 48)
#elif RESIDUAL_WIDTH > MEMORY_WIDTH
#define RESIDUAL_TILE MEMORY_WIDTH
#else
#define RESIDUAL_TILE RESIDUAL_WIDTH
#endif
groupshared Value residual[RESIDUAL_TILE];
groupshared Value residual_error[RESIDUAL_TILE];
#if GATED_RESIDUAL
groupshared Value residual_gate_error[RESIDUAL_TILE];
#endif
#define CONTACT_GEOMETRY_OFFSET BASE_PARAMETERS
#define CONTACT_GEOMETRY_PARAMETERS (CONTACT_WIDTH * CONTACT_GEOMETRY_FEATURES)
#define ATTENTION_OFFSET (CONTACT_GEOMETRY_OFFSET + CONTACT_GEOMETRY_PARAMETERS)
#define CONTACT_GEOMETRY_END (ATTENTION_OFFSET + ATTENTION_PARAMETERS)
#define NEUTRAL_POOL_OFFSET (CONTACT_CONTEXT_OFFSET + 2 * CONTACT_WIDTH)
#define TIMING_OFFSET (NEUTRAL_POOL_OFFSET + CONTACT_WIDTH)
#endif
RWStructuredBuffer<Value> result : register(u1);
RWStructuredBuffer<Value> history : register(u2);
RWStructuredBuffer<Value> rollout : register(u3);
RWStructuredBuffer<Value> average_rows : register(u4);
cbuffer Batch : register(b0) {
    uint count;
    uint examples;
    float learning_rate;
    uint grokfast_mode;
    float ema_decay;
    float ema_gain;
    float alignment_weight;
    uint weight_offset;
    uint ema_role;
    uint ema_shared;
    uint live_roles;
    uint trace_row;
};

groupshared float observation[FEATURES];
groupshared Value input_features[ENCODED_FEATURES];
groupshared Value encode_error[WIDTH];
groupshared Value encoded[WIDTH];
groupshared Value hidden[MEMORY_WIDTH];
groupshared Value cell[MEMORY_WIDTH];
groupshared Value decision[WIDTH];
groupshared float scores[SCORE_COUNT];
groupshared Value sense_coefficients[SENSE_ROWS];
groupshared float sense_scores[MODEL_SENSE_ACTIONS];
groupshared Value focus_coefficients[FOCUS_ROWS];
groupshared float focus_scores[FOCUS_ACTIONS];
groupshared Value retention_coefficients[RETENTION_ROWS];
groupshared float search_means[SEARCH_VALUES], retention_scores[OBSERVED_CONTACTS];
groupshared float search_error[SEARCH_VALUES], retention_error[OBSERVED_CONTACTS];
#if COMPLEX_KIND
groupshared float4 complex_input;
groupshared float paired_values[MEMORY_BLOCK];

float2 phase_rotation(float phase) {
    float square = phase * phase;
    return float2(1 - square, 2 * phase) / (1 + square);
}

uint complex_offset(uint lane) {
    return BASE_PARAMETERS + (lane / 2) * 5;
}

float4 projected_complex_input(uint2 contacts) {
    const uint contact = contacts.x < OBSERVED_CONTACTS ? contacts.x : contacts.y;
    if (contact == OBSERVED_CONTACTS)
        return 0;
    const uint row = SCALARS + contact * CONTACT_FEATURES;
    const float2 position = float2(observation[row + SENSE_FORWARD], observation[row + SENSE_RIGHT]);
    const float2 velocity = float2(observation[row + VELOCITY_FORWARD], observation[row + VELOCITY_RIGHT]);
#if COMPLEX_KIND == 2
    const float2 bearing = position * rsqrt(max(1e-8, dot(position, position)));
    return float4(bearing, complex_mul(float2(bearing.x, -bearing.y), velocity));
#else
    return float4(position, velocity);
#endif
}
#endif

static const uint contact_key_columns[SENSE_KEYS - 1] = {
    SENSE_TARGET, SENSE_RANGE, SENSE_RIGHT, SENSE_FORWARD, SENSE_HEALTH,
    SENSE_GUARD, SENSE_VISIBLE, SENSE_RANGED, SENSE_SUMMONED
};

uint score_row_offset(uint score) {
    return score < ACTIONS ? OUTPUT_OFFSET + score * (WIDTH + 1) : AIM_OFFSET + (score - HOLD_AIM) * (WIDTH + 3);
}

uint best_masked_score(uint mask) {
    uint choice = SCORE_COUNT;
    float top = -3.402823e38;
    for (uint a = 0; a < ACTIONS; ++a)
        if ((mask & (1u << a)) != 0 && scores[a] > top) {
            choice = a;
            top = scores[a];
        }
    return choice;
}

uint best_aim_score(uint mask) {
    uint choice = HOLD_AIM;
    for (uint a = 1; a < AIM_CHOICES; ++a)
        if ((mask & (1u << a)) != 0 && scores[HOLD_AIM + a] > scores[choice])
            choice = HOLD_AIM + a;
    return choice;
}

Value contact_value(uint feature, uint column) {
#if FULL_COMPLEX
    // Pair horizontal quantities in the observer's tangent frame.
    if (column == SENSE_FORWARD)
        return float2(observation[feature + SENSE_FORWARD], observation[feature + SENSE_RIGHT]);
    if (column == VELOCITY_FORWARD)
        return float2(observation[feature + VELOCITY_FORWARD], observation[feature + VELOCITY_RIGHT]);
    if (column == CONTACT_FACING)
        return float2(observation[feature + CONTACT_FACING], observation[feature + CONTACT_FACING_SIDE]);
#endif
    return lift(observation[feature + column]);
}

Value scalar_value(uint column) {
    if (column == TARGET_YAW) {
#if FULL_COMPLEX
        return float2(observation[TARGET_YAW_COS], observation[TARGET_YAW_COS + 1]);
#else
        return 0;
#endif
    }
    if (column == LOOK_YAW_ERROR)
        return 0;
#if DUEL
    if (column == 6) // Own forward and right velocity.
        return float2(observation[6], observation[5]);
    if (column == AIM_FORWARD)
        return float2(observation[AIM_FORWARD], observation[AIM_RIGHT]);
    if (column == PROJECTILE_FORWARD)
        return float2(observation[PROJECTILE_FORWARD], observation[PROJECTILE_RIGHT]);
    if (column == OBJECTIVE_FORWARD)
        return float2(observation[OBJECTIVE_FORWARD], observation[OBJECTIVE_RIGHT]);
    if (column == CHANNEL_FORWARD)
        return float2(observation[CHANNEL_FORWARD], observation[CHANNEL_RIGHT]);
    if (column == DESTINATION_FORWARD)
        return float2(observation[DESTINATION_FORWARD], observation[DESTINATION_RIGHT]);
    if (column >= FIRST_GROUND_EFFECT && column < FIRST_GROUND_EFFECT + GROUND_EFFECTS * GROUND_EFFECT_STRIDE &&
        (column - FIRST_GROUND_EFFECT) % GROUND_EFFECT_STRIDE == GROUND_FORWARD)
        return float2(observation[column], observation[column - GROUND_FORWARD + GROUND_RIGHT]);
#endif
#if FULL_COMPLEX
    if (column == TARGET_BEARING_COS)
        return float2(observation[TARGET_BEARING_COS], observation[TARGET_BEARING_SIN]);
    if (column == TARGET_VELOCITY_FORWARD)
        return float2(observation[TARGET_VELOCITY_FORWARD], observation[TARGET_VELOCITY_RIGHT]);
    if (column == SENSE_REPLY_SLOT)
        return float2(observation[SENSE_REPLY_SLOT], observation[SENSE_REPLY_GROUP]);
#endif
    return lift(observation[column]);
}

#if FULL_COMPLEX
void contact_geometry(uint feature, out Value geometry[CONTACT_GEOMETRY_FEATURES]) {
    const Value position = contact_value(feature, SENSE_FORWARD);
    const Value bearing = position * rsqrt(max(1e-8, dot(position, position)));
    const Value facing = contact_value(feature, CONTACT_FACING);
    // Second harmonics distinguish the front/back axis from the sides. The
    // conjugate bearing also expresses motion along and across the sightline.
    geometry[0] = product(bearing, bearing);
    geometry[1] = product(facing, facing);
    geometry[2] = adjoint(bearing, contact_value(feature, VELOCITY_FORWARD));
}
#endif

Value contact_activation(uint base, uint row, uint feature) {
    Value sum = weights[base + row + CONTACT_FEATURES];
    for (uint k = 0; k < CONTACT_FEATURES; ++k)
        sum += product(weights[base + row + k], contact_value(feature, k));
#if FULL_COMPLEX
    const uint extra = CONTACT_GEOMETRY_OFFSET +
        (row - CONTACT_OFFSET) / (CONTACT_FEATURES + 1) * CONTACT_GEOMETRY_FEATURES;
    Value geometry[CONTACT_GEOMETRY_FEATURES];
    contact_geometry(feature, geometry);
    [unroll] for (uint k = 0; k < CONTACT_GEOMETRY_FEATURES; ++k)
        sum += product(weights[base + extra + k], geometry[k]);
#endif
    return sum;
}

#if DUEL
#define QUERY_STRIDE (QUERY_INPUTS + 1)
#define KEY_STRIDE (KEY_INPUTS + 1)
#define ATTENTION_HEAD (2 * (QUERY_STRIDE + KEY_STRIDE))

Value query_input(uint k) {
    if (k == 0)
        return scalar_value(TARGET_BEARING_COS);
    if (k == 1)
        return scalar_value(6);
    return float2(observation[8], observation[TIMING_OBSERVATIONS + 1]);
}

Value key_input(uint feature, uint k) {
    if (k == 0)
        return contact_value(feature, SENSE_FORWARD);
    if (k == 1)
        return contact_value(feature, VELOCITY_FORWARD);
    if (k == 2)
        return contact_value(feature, CONTACT_FACING);
    return float2(observation[feature + CONTACT_WINDUP], observation[feature + CONTACT_RECOVERY]);
}

struct Direction {
    float4 unit;
    float scale;
};

Direction normalized_direction(float4 z) {
    Direction direction;
    direction.scale = rsqrt(.0025 + dot(z, z));
    direction.unit = direction.scale * z;
    return direction;
}

Direction contact_query(uint row) {
    Value first = weights[row + QUERY_INPUTS], second = weights[row + QUERY_STRIDE + QUERY_INPUTS];
    [unroll] for (uint k = 0; k < QUERY_INPUTS; ++k) {
        const Value z = query_input(k);
        first += product(weights[row + k], z);
        second += product(weights[row + QUERY_STRIDE + k], z);
    }
    return normalized_direction(float4(first, second));
}

Direction contact_attention_key(uint row, uint feature) {
    Value first = weights[row + KEY_INPUTS], second = weights[row + KEY_STRIDE + KEY_INPUTS];
    [unroll] for (uint k = 0; k < KEY_INPUTS; ++k) {
        const Value z = key_input(feature, k);
        first += product(weights[row + k], z);
        second += product(weights[row + KEY_STRIDE + k], z);
    }
    return normalized_direction(float4(first, second));
}

float contact_attention(Direction query, Direction key) {
    // Real Hermitian cosine gates the complex value. An isolated opponent's
    // weight can vary because the contacts do not compete in a softmax.
    return sigmoid(2 * dot(query.unit, key.unit));
}

Value attended_contact(uint base, uint row, uint feature, uint attention, Direction query) {
    const float gate = contact_attention(query, contact_attention_key(base + attention + 2 * QUERY_STRIDE, feature));
    return .5 * gate * dense_activation(contact_activation(base, row, feature));
}
#endif

uint contact_feature_offset(uint contact) {
    return contact < TOTAL_CONTACTS ? SCALARS + contact * CONTACT_FEATURES :
           NEUTRAL_OBSERVATIONS + (contact - TOTAL_CONTACTS) * CONTACT_FEATURES;
}

Value effect_activation(uint base, uint row, uint feature) {
    Value sum = weights[base + row + EFFECT_FEATURES];
    for (uint k = 0; k < EFFECT_FEATURES; ++k)
        sum += weights[base + row + k] * observation[feature + k];
    return sum;
}

uint2 contact_context() {
    uint2 selected = uint2(OBSERVED_CONTACTS, OBSERVED_CONTACTS);
    float nearest = 3.402823e38;
    for (uint c = 0; c < OBSERVED_CONTACTS; ++c) {
        const uint feature = contact_feature_offset(c);
        if (observation[feature] <= 0 || observation[feature + SENSE_VISIBLE] <= 0 ||
            observation[feature + CONTACT_RELATION] >= 0 || observation[feature + CONTACT_DEAD] > 0)
            continue;
        if (observation[feature + SENSE_TARGET] > 0) {
            if (selected.x == OBSERVED_CONTACTS)
                selected.x = c;
        } else if (selected.y == OBSERVED_CONTACTS || observation[feature + SENSE_RANGE] < nearest) {
            selected.y = c;
            nearest = observation[feature + SENSE_RANGE];
        }
    }
    return selected;
}

void encode_input(uint j, uint base) {
#if COMPLEX_KIND
    if (j == 0)
        complex_input = projected_complex_input(contact_context());
#endif
    for (uint k = j; k < SCALARS; k += MEMORY_WIDTH)
        input_features[k] = scalar_value(k);
    if (j < 3)
        input_features[COUNT_COLUMN + j] = lift(observation[SEARCH_COUNTS + j]);
#if TERRAIN_SENSING
    if (j < TERRAIN_COLUMNS) {
        const uint raw = TERRAIN_OBSERVATION + 2 * j;
        input_features[TERRAIN_COLUMN + j] = float2(observation[raw], raw + 1 < FEATURES ? observation[raw + 1] : 0);
    }
#endif
    if (j == 0) {
#if FULL_COMPLEX
        input_features[LIFE_SEED_COLUMN] = float2(observation[LIFE_SEED], observation[LIFE_SEED_IMAGINARY]);
        input_features[COMBAT_COLUMN] = float2(observation[OWN_COMBAT], 0);
        input_features[WATER_COLUMN] = float2(observation[WATER_REAL], observation[WATER_IMAGINARY]);
#else
        input_features[LIFE_SEED_COLUMN] = observation[LIFE_SEED];
        input_features[COMBAT_COLUMN] = observation[OWN_COMBAT];
        input_features[WATER_COLUMN] = observation[WATER_REAL];
        input_features[WATER_COLUMN + 1] = observation[WATER_IMAGINARY];
#endif
#if COMPLEX_AIM
        const float yaw = 3.14159265358979323846 * observation[STEERING_YAW_ERROR];
        const float motion = 3.14159265358979323846 * observation[STEERING_YAW_MOTION];
        input_features[STEERING_COLUMN] = float2(cos(yaw), sin(yaw));
        input_features[STEERING_COLUMN + 1] = float2(observation[STEERING_YAW_ERROR + 1], observation[STEERING_YAW_MOTION + 1]);
        input_features[STEERING_COLUMN + 2] = float2(cos(motion), sin(motion));
#endif
    }
#if FULL_COMPLEX
    if (j < 2)
        input_features[PERCEPTION_COLUMN + j] = float2(observation[TARGET_YAW_COS + 2 * j], observation[TARGET_YAW_COS + 2 * j + 1]);
    for (uint k = j; k < (SEARCH_CONTEXT_FEATURES + 1) / 2; k += MEMORY_WIDTH) {
        const uint raw = SEARCH_CONTEXT + 2 * k;
        input_features[PERCEPTION_COLUMN + 2 + k] = float2(observation[raw], raw + 1 < SEARCH_CONTEXT + SEARCH_CONTEXT_FEATURES ? observation[raw + 1] : 0);
    }
#else
    if (j < CONTACT_WIDTH) {
        float pool = 0;
        const uint row = CONTACT_OFFSET + j * (CONTACT_FEATURES + 1);
        for (uint c = TOTAL_CONTACTS; c < OBSERVED_CONTACTS; ++c) {
            const uint feature = contact_feature_offset(c);
            if (observation[feature] > 0)
                pool += .25 * max(0, contact_activation(base, row, feature));
        }
        input_features[PERCEPTION_COLUMN + j] = pool;
    }
    if (j < 4)
        input_features[PERCEPTION_COLUMN + CONTACT_WIDTH + j] = observation[TARGET_YAW_COS + j];
    for (uint k = j; k < SEARCH_CONTEXT_FEATURES; k += MEMORY_WIDTH)
        input_features[PERCEPTION_COLUMN + CONTACT_WIDTH + 4 + k] = observation[SEARCH_CONTEXT + k];
#endif
    if (j < 2 * CONTACT_WIDTH) {
        uint start = j / CONTACT_WIDTH * CONTACTS;
        uint row = CONTACT_OFFSET + (j % CONTACT_WIDTH) * (CONTACT_FEATURES + 1);
        Value pool = 0;
#if DUEL
        const uint attention = ATTENTION_OFFSET + (j % CONTACT_WIDTH) * ATTENTION_HEAD;
        const Direction query = contact_query(base + attention);
#endif
        for (uint c = start; c < start + CONTACTS; ++c) {
            uint feature = SCALARS + c * CONTACT_FEATURES;
            if (observation[feature] > 0)
#if DUEL
                pool += attended_contact(base, row, feature, attention, query);
#else
                pool += .25 * max(0, contact_activation(base, row, feature));
#endif
        }
        input_features[SCALARS + j] = pool;
    }
    if (j >= 2 * CONTACT_WIDTH && j < 2 * CONTACT_WIDTH + EFFECT_GROUPS * EFFECT_WIDTH) {
        uint channel = j - 2 * CONTACT_WIDTH;
        uint start = channel / EFFECT_WIDTH * EFFECTS;
        uint row = EFFECT_OFFSET + (channel % EFFECT_WIDTH) * (EFFECT_FEATURES + 1);
        Value pool = 0;
        for (uint c = start; c < start + EFFECTS; ++c) {
            uint feature = EFFECT_OBSERVATIONS + c * EFFECT_FEATURES;
            if (observation[feature + EFFECT_STACKS] > 0)
                pool += .25 * max(0, effect_activation(base, row, feature));
        }
        input_features[SCALARS + j] = pool;
    }
    const uint index = SCALARS + j;
    if (index >= CONTACT_CONTEXT_OFFSET && index < min(LIFE_SEED_COLUMN, CONTACT_CONTEXT_OFFSET + 2 * CONTACT_WIDTH)) {
        const uint channel = index - CONTACT_CONTEXT_OFFSET;
        const uint2 contacts = contact_context();
        const uint contact = contacts[channel / CONTACT_WIDTH];
        Value value = 0;
        if (contact < OBSERVED_CONTACTS) {
            const uint row = CONTACT_OFFSET + (channel % CONTACT_WIDTH) * (CONTACT_FEATURES + 1);
            value = dense_activation(contact_activation(base, row, contact_feature_offset(contact)));
        }
        input_features[index] = value;
    }
#if FULL_COMPLEX
    if (index >= NEUTRAL_POOL_OFFSET && index < NEUTRAL_POOL_OFFSET + CONTACT_WIDTH) {
        const uint row = CONTACT_OFFSET + (index - NEUTRAL_POOL_OFFSET) * (CONTACT_FEATURES + 1);
        Value pool = 0;
#if DUEL
        const uint attention = ATTENTION_OFFSET + (index - NEUTRAL_POOL_OFFSET) * ATTENTION_HEAD;
        const Direction query = contact_query(base + attention);
#endif
        for (uint c = 0; c < NEUTRAL_CONTACTS; ++c) {
            const uint feature = NEUTRAL_OBSERVATIONS + c * CONTACT_FEATURES;
            if (observation[feature] > 0)
#if DUEL
                pool += attended_contact(base, row, feature, attention, query);
#else
                pool += .25 * max(0, contact_activation(base, row, feature));
#endif
        }
        input_features[index] = pool;
    }
#if DUEL
    if (index >= TIMING_OFFSET && index < TIMING_OFFSET + TIMING_FEATURES) {
        const uint raw = TIMING_OBSERVATIONS + 2 * (index - TIMING_OFFSET);
        input_features[index] = float2(observation[raw], observation[raw + 1]);
    }
#endif
#endif
    GroupMemoryBarrierWithGroupSync();
}

uint block_start(uint j) {
    return j < WIDTH ? 0 : WIDTH + (j - WIDTH) / MEMORY_BLOCK * MEMORY_BLOCK;
}

uint block_size(uint j) { return j < WIDTH ? WIDTH : MEMORY_BLOCK; }

uint recurrent_row(uint j, uint gate) {
    const uint first = block_start(j);
    const uint cells = block_size(j);
    const uint offset = j < WIDTH ? LSTM_OFFSET : EXTRA_LSTM_OFFSET +
                        (first - WIDTH) * 4 * (WIDTH + MEMORY_BLOCK + 1);
    return offset + (gate * cells + j - first) * (WIDTH + cells + 1);
}

#if WIDE
struct DenseBlock { uint offset; uint columns; uint rows; };

DenseBlock dense_block(uint p) {
    DenseBlock block;
    if (p < LSTM_OFFSET) {
        block.offset = 0;
        block.columns = ENCODED_FEATURES + 1;
        block.rows = WIDTH;
    } else if (p < EXTRA_LSTM_OFFSET) {
        block.offset = LSTM_OFFSET;
        block.columns = 2 * WIDTH + 1;
        block.rows = 4 * WIDTH;
    } else if (p < DECIDE_OFFSET) {
        block.columns = WIDTH + MEMORY_BLOCK + 1;
        block.rows = 4 * MEMORY_BLOCK;
        const uint size = block.columns * block.rows;
        block.offset = EXTRA_LSTM_OFFSET + ((p - EXTRA_LSTM_OFFSET) / size) * size;
    }
#if FULL_COMPLEX
    else if (p >= RESIDUAL_OFFSET) {
        const bool projection = p >= RESIDUAL_PROJECTION_OFFSET;
        block.offset = projection ? RESIDUAL_PROJECTION_OFFSET : RESIDUAL_OFFSET;
#if GATED_RESIDUAL
        if (!projection && p >= RESIDUAL_GATE_OFFSET)
            block.offset = RESIDUAL_GATE_OFFSET;
#endif
        block.columns = projection ? RESIDUAL_WIDTH + 1 : MEMORY_WIDTH + WIDTH + 1;
        block.rows = projection ? WIDTH : RESIDUAL_WIDTH;
    }
#endif
    else {
        block.offset = DECIDE_OFFSET;
        block.columns = MEMORY_WIDTH + 1;
        block.rows = WIDTH;
    }
    return block;
}

// Transpose the dense row blocks once per uploaded model revision. The
// forward pass reads contiguous weights across lanes, while the backward
// pass uses the original layout for the transposed matrix-vector products.
[numthreads(128, 1, 1)]
void pack_forward(uint3 id : SV_DispatchThreadID) {
    const uint p = id.x;
    if (p >= OUTPUT_OFFSET)
        return;
    const DenseBlock block = dense_block(p);
    const uint local = p - block.offset;
    const uint row = local % block.rows, col = local / block.rows;
    result[weight_offset + p] = weights[weight_offset + block.offset + row * block.columns + col];
}
#endif

// Every candidate uses the same state-conditioned scorer for its request kind.
bool sense_cover(uint option) {
    return (option > TOTAL_CONTACTS && option < FIRST_NEUTRAL_REQUEST) ||
           (option >= FIRST_NEUTRAL_COVER && option < FIRST_TERRAIN_REQUEST);
}
uint sense_contact(uint option) {
    return option >= FIRST_NEUTRAL_COVER ? TOTAL_CONTACTS + option - FIRST_NEUTRAL_COVER :
           option >= FIRST_NEUTRAL_REQUEST ? TOTAL_CONTACTS + option - FIRST_NEUTRAL_REQUEST : (option - 1) % TOTAL_CONTACTS;
}
uint sense_row(uint option) { return 1 + (sense_cover(option) ? SENSE_KIND_ROWS : 0); }
uint focus_feature(uint option) {
    const uint index = option - 1;
    const uint contact = index < CONTACTS ? CONTACTS + index : index < TOTAL_CONTACTS ? index - CONTACTS : index;
    return contact_feature_offset(contact);
}

Value contact_key(uint contact, uint key) {
    if (key == SENSE_KEYS - 1) {
#if FULL_COMPLEX
        if (observation[contact_feature_offset(contact) + CONTACT_RELATION] == 0)
            return float2(0, 1);
#endif
        return lift(observation[contact_feature_offset(contact) + CONTACT_RELATION]);
    }
    return contact_value(contact_feature_offset(contact), contact_key_columns[key]);
}

bool sense_available(uint option) {
    if (option == 0)
        return true;
    if (option >= FIRST_TERRAIN_REQUEST) {
#if TERRAIN_SENSING
        const uint probe = option - FIRST_TERRAIN_REQUEST;
        return observation[TERRAIN_READY + probe / TERRAIN_TARGET_COUNT] > 0 &&
               observation[TERRAIN_TARGET_OFFSET + (probe % TERRAIN_TARGET_COUNT) * TERRAIN_POINT_FEATURES] > 0;
#else
        return false;
#endif
    }
    const uint contact = sense_contact(option);
    const uint feature = contact_feature_offset(contact);
    const bool ally = observation[feature + CONTACT_RELATION] > 0;
    return observation[feature] > 0 && observation[feature + CONTACT_DEAD] <= 0 &&
           (sense_cover(option) ? !ally && observation[feature + SENSE_VISIBLE] > 0 : ally || observation[feature + SENSE_VISIBLE] > 0);
}

Value decision_affine(uint row) {
    Value sum = weights[row + WIDTH];
    for (uint k = 0; k < WIDTH; ++k)
        sum += product(weights[row + k], decision[k]);
    return sum;
}

float search_prior(uint component) {
    return component == 2 || component == 4 || component == 7 ? 1 : component == 6 ? -1 : 0;
}

void score_perception(uint j, uint base) {
#if FULL_COMPLEX
    if (j < SEARCH_VALUES / 2) {
        const Value value = decision_affine(base + SEARCH_OFFSET + j * (WIDTH + 1));
        search_means[2 * j] = search_prior(2 * j) + value.x;
        search_means[2 * j + 1] = search_prior(2 * j + 1) + value.y;
    }
#else
    if (j < SEARCH_VALUES)
        search_means[j] = search_prior(j) + decision_affine(base + SEARCH_OFFSET + j * (WIDTH + 1));
#endif
    for (uint row = j; row < RETENTION_ROWS; row += MEMORY_WIDTH)
        retention_coefficients[row] = decision_affine(base + RETENTION_OFFSET + row * (WIDTH + 1));
    GroupMemoryBarrierWithGroupSync();
    if (j < OBSERVED_CONTACTS) {
        Value value = retention_coefficients[0];
        const uint feature = contact_feature_offset(j);
        for (uint k = 0; k < CONTACT_FEATURES; ++k)
            value += product(retention_coefficients[k + 1], contact_value(feature, k));
        retention_scores[j] = 4 + project_score(value);
    }
    GroupMemoryBarrierWithGroupSync();
}

float perception_log_probability(uint sample) {
    float probability = 0;
    for (uint k = 0; (replay[sample + REPLAY_PERCEPTION] & 2u) != 0 && k < SEARCH_VALUES; ++k) {
        const float difference = (asfloat(replay[sample + REPLAY_SEARCH + k]) - search_means[k]) / SEARCH_SIGMA;
        probability -= .5 * difference * difference;
    }
    const uint released = replay[sample + REPLAY_RELEASE];
    for (uint c = 0; c < OBSERVED_CONTACTS; ++c) {
        if (observation[contact_feature_offset(c)] <= 0)
            continue;
        const float score = clamp(retention_scores[c], -40, 40);
        float unused;
        probability -= binary_loss(score, (released & (1u << c)) == 0, unused);
    }
    return probability;
}

#if COMPLEX_AIM
uint steering_row(uint head) { return STEERING_OFFSET + head * (WIDTH + 1); }

Value steering_prior(uint head, Value error) {
    // Error arrives in units of pi. Sensitivities spend a fraction of the
    // angular budget on each axis. Direction and lock use one fine turn as their unit.
    const Value angles = 3.14159265358979323846 * error;
    if (head == STEERING_HEADS - 2)
        return float2(cos(angles.x), sin(angles.x));
    if (head == PITCH_LOCK)
        return float2(angles.y / AIM_FINE_STEP, 0);
    const float budget = observation[STEERING_TURN_BUDGET];
    if (head == COARSE_SENSITIVITY || head == FINE_SENSITIVITY) {
        const float limit = head == COARSE_SENSITIVITY ? budget : min(budget, AIM_FINE_STEP);
        return abs(angles) / max(max(limit, length(angles)), 1e-6);
    }
    const Value fine_error = angles / AIM_FINE_STEP;
    if (head == POSITIVE_DIRECTION)
        return saturate(fine_error);
    if (head == NEGATIVE_DIRECTION)
        return saturate(-fine_error);
    return fine_error;
}

Value steering_prediction(uint base, uint head) {
    const Value error = float2(observation[STEERING_YAW_ERROR], observation[STEERING_YAW_ERROR + 1]);
    return steering_prior(head, error) + decision_affine(base + steering_row(head));
}
#endif

Value train_output_row(uint grad, uint row, uint thread, Value activation, Value error) {
    GRADIENT(grad, row + thread) += adjoint(activation, error);
    if (thread == 0)
        GRADIENT(grad, row + WIDTH) += error;
    return adjoint(weights[row + thread], error);
}

Value train_score_row(uint grad, uint score, uint thread, Value activation, Value error) {
    const uint row = score_row_offset(score);
    if (score >= HOLD_AIM && thread == 0) {
        GRADIENT(grad, row + WIDTH + 1) += error * (observation[TARGET_YAW_COS + 1] / 3.14159265358979323846);
        GRADIENT(grad, row + WIDTH + 2) += error * observation[TARGET_PITCH];
    }
    return train_output_row(grad, row, thread, activation, error);
}

#if WIDE
#define PREPARED_ENCODED ENCODED_FEATURES
#define PREPARED_GATE (PREPARED_ENCODED + WIDTH)
#define PREPARED_COMPLEX (PREPARED_GATE + 4 * MEMORY_WIDTH)
#define PREPARED_STRIDE (PREPARED_COMPLEX + 4)
#endif

void encode_dense(uint j, uint base) {
    if (j < WIDTH) {
#if WIDE
        const uint row = base + j;
        Value sum = forward_weights[row + ENCODED_FEATURES * WIDTH];
        for (uint k = 0; k < ENCODED_FEATURES; ++k)
            sum += product(forward_weights[row + k * WIDTH], input_features[k]);
#else
        const uint row = base + j * (ENCODED_FEATURES + 1);
        float sum = weights[row + ENCODED_FEATURES];
        for (uint k = 0; k < ENCODED_FEATURES; ++k)
            sum += weights[row + k] * input_features[k];
#endif
        encoded[j] = dense_activation(sum);
    }
    GroupMemoryBarrierWithGroupSync();
}

#if WIDE
Gates wide_gate_weights(uint row, uint cells) {
    return make_gates(forward_weights[row], forward_weights[row + cells],
                      forward_weights[row + 2 * cells], forward_weights[row + 3 * cells]);
}

Gates project_gate_inputs(uint j, uint base) {
    const uint first = block_start(j);
    const uint cells = block_size(j);
    const uint stride = 4 * cells;
    const uint row = base + recurrent_row(first, 0) + j - first;
    Gates lo = wide_gate_weights(row + (WIDTH + cells) * stride, cells), hi = (Gates)0;
    for (uint k = 0; k < WIDTH; k += 2) {
        lo = accumulate_gates(lo, wide_gate_weights(row + k * stride, cells), encoded[k]);
        hi = accumulate_gates(hi, wide_gate_weights(row + (k + 1) * stride, cells), encoded[k + 1]);
    }
    return add_gates(lo, hi);
}

// The input projection depends on the observation only. Prepare every step
// and both networks across the GPU before entering the sequential recurrence.
[numthreads(MEMORY_WIDTH, 1, 1)]
void prepare_replay(uint3 group : SV_GroupID, uint j : SV_GroupIndex) {
    const uint sample = group.x / 2 * REPLAY_STRIDE;
    if (replay[sample + FEATURES] == 0)
        return;
    const uint base = (group.x & 1u) == 0 ? 0 : weight_offset;
    const uint start = group.x * PREPARED_STRIDE;
    for (uint k = j; k < FEATURES; k += MEMORY_WIDTH)
        observation[k] = asfloat(replay[sample + k]);
    GroupMemoryBarrierWithGroupSync();
    encode_input(j, base);
    encode_dense(j, base);
    const Gates gates = project_gate_inputs(j, base);
    [unroll] for (uint g = 0; g < 4; ++g)
        history[start + PREPARED_GATE + 4 * j + g] = gate_at(gates, g);
    if (j < WIDTH)
        history[start + PREPARED_ENCODED + j] = encoded[j];
    for (uint k = j; k < ENCODED_FEATURES; k += MEMORY_WIDTH)
        history[start + k] = input_features[k];
#if COMPLEX_KIND
    if (j < 4)
        history[start + PREPARED_COMPLEX + j] = complex_input[j];
#endif
}
#endif

Gates recurrent_gates(uint j, uint base, Gates sums) {
    Value gate[4];
    uint row;
    Value sum;
    const uint first = block_start(j);
    const uint cells = block_size(j);
#if WIDE
    const uint stride = 4 * cells;
    const uint recurrent = base + recurrent_row(first, 0) + j - first + WIDTH * stride;
    Gates other = (Gates)0;
    for (uint k = 0; k < cells; k += 2) {
        sums = accumulate_gates(sums, wide_gate_weights(recurrent + k * stride, cells), hidden[first + k]);
        other = accumulate_gates(other, wide_gate_weights(recurrent + (k + 1) * stride, cells), hidden[first + k + 1]);
    }
    sums = add_gates(sums, other);
#endif
    [unroll] for (uint g = 0; g < 4; ++g) {
#if WIDE
        sum = gate_at(sums, g);
#else
        row = base + recurrent_row(j, g);
        sum = weights[row + WIDTH + cells];
        for (uint k = 0; k < WIDTH; ++k)
            sum += weights[row + k] * encoded[k];
        for (uint unit = 0; unit < cells; ++unit)
            sum += weights[row + WIDTH + unit] * hidden[first + unit];
#endif
#if COMPLEX_KIND
        if (g == 2 && j >= WIDTH + MEMORY_BLOCK) {
            const uint p = base + complex_offset(j - WIDTH - MEMORY_BLOCK);
            const float2 position = complex_mul(float2(weights[p + 1], weights[p + 2]), complex_input.xy);
            const float2 velocity = complex_mul(float2(weights[p + 3], weights[p + 4]), complex_input.zw);
            sum += (j & 1u) == 0 ? position.x + velocity.x : position.y + velocity.y;
        }
#endif
        if (g == 2) {
#if DUEL
            gate[g] = j >= WIDTH + MEMORY_BLOCK ? dense_activation(sum) : tanh(sum);
#else
            gate[g] = tanh(sum);
#endif
        } else {
            gate[g] = recurrent_gate(sum);
        }
    }
    return make_gates(gate[0], gate[1], gate[2], gate[3]);
}

void recurrent_step(uint j, uint base, Gates sums, bool active, out Gates gate) {
    gate = (Gates)0;
    if (active)
        gate = recurrent_gates(j, base, sums);
#if COMPLEX_KIND
    const uint complex_lane = j - WIDTH - MEMORY_BLOCK;
    if (active && j >= WIDTH + MEMORY_BLOCK)
        paired_values[complex_lane] = gate.y * cell[j];
#endif
    GroupMemoryBarrierWithGroupSync();
    if (active) {
        Value carried = product(gate_at(gate, 1), cell[j]);
#if COMPLEX_KIND
        if (j >= WIDTH + MEMORY_BLOCK) {
            const uint first_lane = complex_lane & ~1u;
            const float2 prior = float2(paired_values[first_lane], paired_values[first_lane + 1]);
            const float2 rotated = complex_mul(phase_rotation(weights[base + complex_offset(complex_lane)]), prior);
            carried = (j & 1u) == 0 ? rotated.x : rotated.y;
        }
#endif
        Value write = product(gate_at(gate, 0), gate_at(gate, 2));
#if DUEL
        if (j >= WIDTH + MEMORY_BLOCK) {
            Value forget = gate_at(gate, 1);
            // A long retention time also reduces the variance of each write.
            write *= sqrt(max(.001, 1 - dot(forget, forget)));
        }
#endif
        cell[j] = carried + write;
#if DUEL
        const Value exposed = j >= WIDTH + MEMORY_BLOCK ? dense_activation(cell[j]) : tanh(cell[j]);
#else
        const Value exposed = tanh(cell[j]);
#endif
        hidden[j] = product(gate_at(gate, 3), exposed);
    }
    GroupMemoryBarrierWithGroupSync();
}

void score_state(uint j, uint base, uint focus_mask, uint residual_history, uint residual_internal) {
    uint row;
    Value sum = 0;
    if (j < WIDTH) {
#if WIDE
        row = base + DECIDE_OFFSET + j;
        sum = forward_weights[row + MEMORY_WIDTH * WIDTH];
        for (uint k = 0; k < MEMORY_WIDTH; ++k)
            sum += product(forward_weights[row + k * WIDTH], hidden[k]);
#else
        row = base + DECIDE_OFFSET + j * (MEMORY_WIDTH + 1);
        sum = weights[row + MEMORY_WIDTH];
        for (uint k = 0; k < MEMORY_WIDTH; ++k)
            sum += weights[row + k] * hidden[k];
#endif
#if FULL_COMPLEX
        row = base + RESIDUAL_PROJECTION_OFFSET + j;
        sum += forward_weights[row + RESIDUAL_WIDTH * WIDTH];
#endif
    }
#if FULL_COMPLEX
    // Bound groupshared use even when the class decision layer has thousands of channels.
    for (uint tile = 0; tile < RESIDUAL_WIDTH; tile += RESIDUAL_TILE) {
        const uint channel = tile + j;
        const uint length = min(RESIDUAL_TILE, RESIDUAL_WIDTH - tile);
        if (j < length) {
            const uint residual_row = base + RESIDUAL_OFFSET + channel;
            Value activation = forward_weights[residual_row + (MEMORY_WIDTH + WIDTH) * RESIDUAL_WIDTH];
            for (uint k = 0; k < MEMORY_WIDTH; ++k)
                activation += product(forward_weights[residual_row + k * RESIDUAL_WIDTH], hidden[k]);
            for (uint k = 0; k < WIDTH; ++k)
                activation += product(forward_weights[residual_row + (MEMORY_WIDTH + k) * RESIDUAL_WIDTH], encoded[k]);
            const Value value = dense_activation(activation);
#if GATED_RESIDUAL
            const uint gate_row = base + RESIDUAL_GATE_OFFSET + channel;
            Value gate_sum = forward_weights[gate_row + (MEMORY_WIDTH + WIDTH) * RESIDUAL_WIDTH];
            for (uint k = 0; k < MEMORY_WIDTH; ++k)
                gate_sum += product(forward_weights[gate_row + k * RESIDUAL_WIDTH], hidden[k]);
            for (uint k = 0; k < WIDTH; ++k)
                gate_sum += product(forward_weights[gate_row + (MEMORY_WIDTH + k) * RESIDUAL_WIDTH], encoded[k]);
            const Value gate = recurrent_gate(gate_sum);
            residual[j] = product(value, gate);
            if (residual_internal != NO_RESIDUAL_HISTORY) {
                history[residual_internal + channel] = value;
                history[residual_internal + RESIDUAL_WIDTH + channel] = gate;
            }
#else
            residual[j] = value;
#endif
            if (residual_history != NO_RESIDUAL_HISTORY)
                history[residual_history + channel] = residual[j];
        }
        GroupMemoryBarrierWithGroupSync();
        if (j < WIDTH) {
            const uint projection = base + RESIDUAL_PROJECTION_OFFSET + j + tile * WIDTH;
            for (uint k = 0; k < length; ++k)
                sum += product(forward_weights[projection + k * WIDTH], residual[k]);
        }
        GroupMemoryBarrierWithGroupSync();
    }
#endif
    if (j < WIDTH)
        decision[j] = dense_activation(sum);
    GroupMemoryBarrierWithGroupSync();
    if (j < SCORE_COUNT) {
        row = base + score_row_offset(j);
        sum = decision_affine(row);
        if (j >= HOLD_AIM)
            sum += weights[row + WIDTH + 1] * (observation[TARGET_YAW_COS + 1] / 3.14159265358979323846) +
                   weights[row + WIDTH + 2] * observation[TARGET_PITCH];
        scores[j] = project_score(sum);
    }
    if (j < SENSE_ROWS)
        sense_coefficients[j] = decision_affine(base + SENSE_OFFSET + j * (WIDTH + 1));
    if (j == 0 && (focus_mask & 1u) != 0)
        focus_coefficients[0] = decision_affine(base + FOCUS_OFFSET);
    if ((focus_mask & ~1u) != 0)
        for (uint k = j == 0 ? MEMORY_WIDTH : j; k < FOCUS_ROWS; k += MEMORY_WIDTH)
            focus_coefficients[k] = decision_affine(base + FOCUS_OFFSET + k * (WIDTH + 1));
    GroupMemoryBarrierWithGroupSync();
    if (j == 0) {
        sense_scores[0] = project_score(sense_coefficients[0]);
    } else if (j < MODEL_SENSE_ACTIONS && sense_available(j)) {
#if TERRAIN_SENSING
        if (j >= FIRST_TERRAIN_REQUEST) {
            const uint probe_row = TERRAIN_SENSE_OFFSET + (j - FIRST_TERRAIN_REQUEST) * (WIDTH + 1);
            sense_scores[j] = project_score(sense_coefficients[0] + decision_affine(base + probe_row));
        } else
#endif
        {
            row = sense_row(j);
            sum = sense_coefficients[row];
            const uint contact = sense_contact(j);
            [unroll] for (uint k = 0; k < SENSE_KEYS; ++k)
                sum += product(sense_coefficients[row + 1 + k], contact_key(contact, k));
            sense_scores[j] = project_score(sum);
        }
    } else if (j < MODEL_SENSE_ACTIONS) {
        sense_scores[j] = 0;
    }
    if (j < FOCUS_ACTIONS) {
        sum = 0;
        if ((focus_mask & (1u << j)) != 0) {
            sum = focus_coefficients[j == 0 ? 0 : 1];
            if (j != 0) {
                uint feature = focus_feature(j);
                for (uint k = 0; k < CONTACT_FEATURES; ++k)
                    sum += product(focus_coefficients[k + 2], contact_value(feature, k));
            }
        }
        focus_scores[j] = project_score(sum);
    }
    GroupMemoryBarrierWithGroupSync();
    score_perception(j, base);
}

void forward(uint j, uint base, uint focus_mask, uint residual_history, out Gates gate) {
    encode_input(j, base);
    encode_dense(j, base);
    Gates sums = (Gates)0;
#if WIDE
    sums = project_gate_inputs(j, base);
#endif
    recurrent_step(j, base, sums, true, gate);
    score_state(j, base, focus_mask, residual_history, NO_RESIDUAL_HISTORY);
}

[numthreads(MEMORY_WIDTH, 1, 1)]
void inference(uint3 group : SV_GroupID, uint j : SV_GroupIndex) {
    const uint index = group.x;
    const uint start = index * INPUT_STRIDE;
    for (uint k = j; k < FEATURES; k += MEMORY_WIDTH)
        observation[k] = asfloat(input_rows[start + k]);
#if FULL_COMPLEX
    const uint hidden_word = start + FEATURES + 2 * j;
    const uint cell_word = hidden_word + MEMORY_WORDS;
    hidden[j] = asfloat(uint2(input_rows[hidden_word], input_rows[hidden_word + 1]));
    cell[j] = asfloat(uint2(input_rows[cell_word], input_rows[cell_word + 1]));
#else
    hidden[j] = asfloat(input_rows[start + FEATURES + j]);
    cell[j] = asfloat(input_rows[start + FEATURES + MEMORY_WIDTH + j]);
#endif
    GroupMemoryBarrierWithGroupSync();
    Gates gate;
    const uint base = input_rows[start + INPUT_STRIDE - 2] * PARAMETERS;
    uint residual_history = NO_RESIDUAL_HISTORY;
#if FULL_COMPLEX
    if (index == trace_row)
        residual_history = ENCODED_FEATURES + 2 * WIDTH + 4 * MEMORY_WIDTH;
#endif
    forward(j, base, input_rows[start + INPUT_STRIDE - 1], residual_history, gate);
    const uint out_row = index * OUTPUT_STRIDE;
#if FULL_COMPLEX
    output_rows[out_row + SCORE_COUNT + 2 * j] = hidden[j].x;
    output_rows[out_row + SCORE_COUNT + 2 * j + 1] = hidden[j].y;
    output_rows[out_row + SCORE_COUNT + MEMORY_WORDS + 2 * j] = cell[j].x;
    output_rows[out_row + SCORE_COUNT + MEMORY_WORDS + 2 * j + 1] = cell[j].y;
#if COMPLEX_AIM
    if (j < STEERING_HEADS) {
        const Value proposal = steering_prediction(base, j);
        output_rows[out_row + OUTPUT_STEERING + 2 * j] = proposal.x;
        output_rows[out_row + OUTPUT_STEERING + 2 * j + 1] = proposal.y;
    }
#endif
    if (index == trace_row) {
        for (uint k = j; k < ENCODED_FEATURES; k += MEMORY_WIDTH)
            history[k] = input_features[k];
        if (j < WIDTH) {
            history[ENCODED_FEATURES + j] = encoded[j];
            history[ENCODED_FEATURES + WIDTH + j] = decision[j];
        }
        [unroll] for (uint g = 0; g < 4; ++g)
            history[ENCODED_FEATURES + 2 * WIDTH + g * MEMORY_WIDTH + j] = gate_at(gate, g);
    }
#else
    output_rows[out_row + SCORE_COUNT + j] = hidden[j];
    output_rows[out_row + SCORE_COUNT + MEMORY_WIDTH + j] = cell[j];
#endif
    if (j < SEARCH_VALUES)
        output_rows[out_row + OUTPUT_PERCEPTION + j] = search_means[j];
    if (j < OBSERVED_CONTACTS)
        output_rows[out_row + OUTPUT_PERCEPTION + SEARCH_VALUES + j] = retention_scores[j];
    if (j < SCORE_COUNT)
        output_rows[out_row + j] = scores[j];
    if (j < MODEL_SENSE_ACTIONS)
        output_rows[out_row + SCORE_COUNT + 2 * MEMORY_WORDS + j] = sense_scores[j];
#if !TERRAIN_SENSING
    if (j < SENSE_ACTIONS - FIRST_TERRAIN_REQUEST)
        output_rows[out_row + SCORE_COUNT + 2 * MEMORY_WORDS + FIRST_TERRAIN_REQUEST + j] = 0;
#endif
    if (j < FOCUS_ACTIONS)
        output_rows[out_row + SCORE_COUNT + 2 * MEMORY_WORDS + SENSE_ACTIONS + j] = focus_scores[j];
}

// Burn-in and the final target evaluation need no backward activations.
#if WIDE
#define H_INPUT 0
#define H_ENCODED (H_INPUT + LEARN_STEPS * ENCODED_FEATURES)
#define H_HIDDEN (H_ENCODED + LEARN_STEPS * WIDTH)
#define H_CELL (H_HIDDEN + (LEARN_STEPS + 1) * MEMORY_WIDTH)
#define H_DECISION (H_CELL + (LEARN_STEPS + 1) * MEMORY_WIDTH)
#define H_GATE (H_DECISION + LEARN_STEPS * WIDTH)
#define H_DECISION_ERROR (H_GATE + LEARN_STEPS * MEMORY_WIDTH * 4)
#define H_GATE_ERROR (H_DECISION_ERROR + LEARN_STEPS * WIDTH)
#define H_ENCODE_ERROR (H_GATE_ERROR + LEARN_STEPS * MEMORY_WIDTH * 4)
#define H_COMPLEX (H_ENCODE_ERROR + LEARN_STEPS * WIDTH)
#define H_SPARSE_ENCODE (H_COMPLEX + LEARN_STEPS * 4)
#define CONTACT_EFFECT_STRIDE (SENSE_OFFSET - CONTACT_OFFSET)
#if FULL_COMPLEX
#define SPARSE_ENCODE_STRIDE (CONTACT_EFFECT_STRIDE + CONTACT_GEOMETRY_PARAMETERS + ATTENTION_PARAMETERS)
#else
#define SPARSE_ENCODE_STRIDE CONTACT_EFFECT_STRIDE
#endif
#define H_RESIDUAL (H_SPARSE_ENCODE + LEARN_STEPS * SPARSE_ENCODE_STRIDE)
#define H_RESIDUAL_ERROR (H_RESIDUAL + LEARN_STEPS * RESIDUAL_WIDTH)
#define H_RESIDUAL_INTERNAL (H_RESIDUAL_ERROR + LEARN_STEPS * RESIDUAL_WIDTH)
#define H_RESIDUAL_GATE_ERROR (H_RESIDUAL_INTERNAL + GATED_RESIDUAL * LEARN_STEPS * 2 * RESIDUAL_WIDTH)
#define HISTORY_STRIDE (H_RESIDUAL_GATE_ERROR + GATED_RESIDUAL * LEARN_STEPS * RESIDUAL_WIDTH)
#define R_SCORES MEMORY_WIDTH
#define R_SENSE (R_SCORES + SCORE_COUNT)
#define R_FOCUS (R_SENSE + SENSE_ACTIONS)
#define ROLLOUT_STRIDE (R_FOCUS + FOCUS_ACTIONS)
#define SAVED_ENCODED(j) history[history_start + H_ENCODED + (j)]
#define SAVED_HIDDEN(j) history[history_start + H_HIDDEN + (j)]
#define SAVED_CELL(j) history[history_start + H_CELL + (j)]
#define SAVED_DECISION(j) history[history_start + H_DECISION + (j)]
#define STORE_GATE(j, value) write_gates(history_start + H_GATE + 4 * (j), value)
#define READ_GATE(j) read_gates(history_start + H_GATE + 4 * (j))

void write_gates(uint index, Gates value) {
    [unroll] for (uint k = 0; k < 4; ++k)
        history[index + k] = gate_at(value, k);
}

Gates read_gates(uint index) {
    return make_gates(history[index], history[index + 1], history[index + 2], history[index + 3]);
}
#else
groupshared float saved_encoded[LEARN_STEPS * WIDTH];
groupshared float saved_hidden[(LEARN_STEPS + 1) * MEMORY_WIDTH];
groupshared float saved_cell[(LEARN_STEPS + 1) * MEMORY_WIDTH];
groupshared float4 saved_gate[LEARN_STEPS * MEMORY_WIDTH];
#define SAVED_ENCODED(j) saved_encoded[(j)]
#define SAVED_HIDDEN(j) saved_hidden[(j)]
#define SAVED_CELL(j) saved_cell[(j)]
#define STORE_GATE(j, value) saved_gate[(j)] = (value)
#define READ_GATE(j) saved_gate[(j)]
#endif
groupshared float chosen_score[SEQUENCE];
groupshared float next_target[SEQUENCE];
groupshared uint best[SEQUENCE];
groupshared uint best_aim[SEQUENCE];
groupshared uint best_sense[SEQUENCE];
groupshared uint best_focus[SEQUENCE];
groupshared uint practice_other[LEARN_STEPS];
groupshared float practice_error[LEARN_STEPS];
groupshared float alignment_error[LEARN_STEPS * AIM_CHOICES];
groupshared float output_error;
groupshared Value decide_error[WIDTH];
groupshared Gates gate_error[MEMORY_WIDTH];
#if COMPLEX_AIM
groupshared Value steering_error[STEERING_HEADS];
#endif
#if DUEL
void train_contact_attention(uint grad, Direction query, Direction key, uint feature, float gate, float error) {
    const float delta = error * gate * (1 - gate);
    const float match = dot(query.unit, key.unit);
    const float4 dq = (delta * query.scale) * (key.unit - match * query.unit);
    const float4 dk = (delta * key.scale) * (query.unit - match * key.unit);
    const uint key_grad = grad + 2 * QUERY_STRIDE;
    [unroll] for (uint k = 0; k < QUERY_INPUTS; ++k) {
        const Value value = query_input(k);
        history[grad + k] += adjoint(value, dq.xy);
        history[grad + QUERY_STRIDE + k] += adjoint(value, dq.zw);
    }
    history[grad + QUERY_INPUTS] += dq.xy;
    history[grad + QUERY_STRIDE + QUERY_INPUTS] += dq.zw;
    [unroll] for (uint k = 0; k < KEY_INPUTS; ++k) {
        const Value value = key_input(feature, k);
        history[key_grad + k] += adjoint(value, dk.xy);
        history[key_grad + KEY_STRIDE + k] += adjoint(value, dk.zw);
    }
    history[key_grad + KEY_INPUTS] += dk.xy;
    history[key_grad + KEY_STRIDE + KEY_INPUTS] += dk.zw;
}
#endif

#if WIDE
#define ENCODER_GRAD(base, p) history[(base) + (p) - CONTACT_OFFSET]
#else
#define ENCODER_GRAD(base, p) GRADIENT(base, p)
#endif
void encoder_gradients(uint j, uint grad) {
    uint row;
    if (j < CONTACT_WIDTH) {
        row = CONTACT_OFFSET + j * (CONTACT_FEATURES + 1);
#if WIDE
        for (uint k = 0; k <= CONTACT_FEATURES; ++k)
            ENCODER_GRAD(grad, row + k) = 0;
#endif
        const uint2 contacts = contact_context();
        Value focus_error = 0, nearby_error = 0;
        for (uint k = 0; k < WIDTH; ++k) {
            const uint input = k * (ENCODED_FEATURES + 1) + CONTACT_CONTEXT_OFFSET + j;
            focus_error += adjoint(weights[input], encode_error[k]);
            nearby_error += adjoint(weights[input + CONTACT_WIDTH], encode_error[k]);
        }
#if FULL_COMPLEX
        const uint extra = grad + CONTACT_EFFECT_STRIDE + j * CONTACT_GEOMETRY_FEATURES;
        [unroll] for (uint k = 0; k < CONTACT_GEOMETRY_FEATURES; ++k)
            history[extra + k] = 0;
#endif
#if DUEL
        const uint attention = ATTENTION_OFFSET + j * ATTENTION_HEAD;
        const Direction query = contact_query(attention);
        const uint attention_grad = grad + CONTACT_EFFECT_STRIDE + CONTACT_GEOMETRY_PARAMETERS + j * ATTENTION_HEAD;
        [unroll] for (uint k = 0; k < ATTENTION_HEAD; ++k)
            history[attention_grad + k] = 0;
#endif
        for (uint side = 0; side < 3; ++side) {
            Value pooled_error = 0;
            const uint column = side < 2 ? SCALARS + side * CONTACT_WIDTH + j :
#if FULL_COMPLEX
                NEUTRAL_POOL_OFFSET + j;
#else
                PERCEPTION_COLUMN + j;
#endif
            for (uint k = 0; k < WIDTH; ++k)
                pooled_error += adjoint(weights[k * (ENCODED_FEATURES + 1) + column], encode_error[k]);
            const uint end = side == 2 ? TOTAL_CONTACTS + NEUTRAL_CONTACTS : (side + 1) * CONTACTS;
            for (uint c = side * CONTACTS; c < end; ++c) {
                const uint feature = contact_feature_offset(c);
                if (observation[feature] > 0) {
                    const Value activation = dense_activation(contact_activation(0, row, feature));
#if DUEL
                    const Direction key = contact_attention_key(attention + 2 * QUERY_STRIDE, feature);
                    const float gate = contact_attention(query, key);
                    train_contact_attention(attention_grad, query, key, feature, gate, dot(activation, pooled_error));
                    Value error = .5 * gate * pooled_error;
#else
                    Value error = .25 * pooled_error;
#endif
                    if (c == contacts.x)
                        error += focus_error;
                    if (c == contacts.y)
                        error += nearby_error;
                    error = dense_error(activation, error);
                    for (uint k = 0; k < CONTACT_FEATURES; ++k)
                        ENCODER_GRAD(grad, row + k) += adjoint(contact_value(feature, k), error);
                    ENCODER_GRAD(grad, row + CONTACT_FEATURES) += error;
#if FULL_COMPLEX
                    Value geometry[CONTACT_GEOMETRY_FEATURES];
                    contact_geometry(feature, geometry);
                    [unroll] for (uint k = 0; k < CONTACT_GEOMETRY_FEATURES; ++k)
                        history[extra + k] += adjoint(geometry[k], error);
#endif
                }
            }
        }
    }
    if (j < EFFECT_WIDTH) {
        row = EFFECT_OFFSET + j * (EFFECT_FEATURES + 1);
#if WIDE
        for (uint k = 0; k <= EFFECT_FEATURES; ++k)
            ENCODER_GRAD(grad, row + k) = 0;
#endif
        for (uint side = 0; side < EFFECT_GROUPS; ++side) {
            Value pooled_error = 0;
            for (uint k = 0; k < WIDTH; ++k)
                pooled_error += adjoint(weights[k * (ENCODED_FEATURES + 1) +
                    SCALARS + 2 * CONTACT_WIDTH + side * EFFECT_WIDTH + j], encode_error[k]);
            pooled_error *= .25;
            for (uint c = side * EFFECTS; c < (side + 1) * EFFECTS; ++c) {
                uint feature = EFFECT_OBSERVATIONS + c * EFFECT_FEATURES;
                if (observation[feature + EFFECT_STACKS] > 0) {
                    const Value error = relu_error(effect_activation(0, row, feature), pooled_error);
                    for (uint k = 0; k < EFFECT_FEATURES; ++k)
                        ENCODER_GRAD(grad, row + k) += error * observation[feature + k];
                    ENCODER_GRAD(grad, row + EFFECT_FEATURES) += error;
                }
            }
        }
    }
}

#if WIDE
Gates prepared_gates(uint p) {
    return make_gates(prepared_inputs[p], prepared_inputs[p + 1], prepared_inputs[p + 2], prepared_inputs[p + 3]);
}

// Each branch sees the common encoder but its hidden state is independent.
// Run all three branches for online and target networks across workgroups.
[numthreads(WIDTH, 1, 1)]
void rollout_replay(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint branch = group.x % 3, trajectory = group.x / 3;
    const uint sequence = trajectory / 2, bank = trajectory & 1u;
    const uint first = branch == 0 ? 0 : WIDTH + (branch - 1) * MEMORY_BLOCK;
    const uint j = first + lane, base = bank == 0 ? 0 : weight_offset;
    const bool active = lane < (branch == 0 ? WIDTH : MEMORY_BLOCK);
    const uint history_start = sequence * HISTORY_STRIDE;
    if (active)
        hidden[j] = cell[j] = 0;
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint t = 0; t < SEQUENCE; ++t) {
        const uint step = sequence * SEQUENCE + t;
        const uint prepared = 2 * step + bank;
        const uint input_offset = prepared * PREPARED_STRIDE;
        const bool valid = replay[step * REPLAY_STRIDE + FEATURES] != 0;
        Gates gate = (Gates)0;
        if (valid) {
#if COMPLEX_KIND
            if (branch == 2) {
                if (lane == 0)
                    complex_input = prepared_gates(input_offset + PREPARED_COMPLEX);
                GroupMemoryBarrierWithGroupSync();
            }
#endif
            Gates sums = (Gates)0;
            if (active)
                sums = prepared_gates(input_offset + PREPARED_GATE + 4 * j);
            recurrent_step(j, base, sums, active, gate);
        } else {
            if (active)
                hidden[j] = cell[j] = 0;
            GroupMemoryBarrierWithGroupSync();
        }
        if (active) {
            rollout[prepared * ROLLOUT_STRIDE + j] = hidden[j];
            if (bank == 0 && t + 1 >= BURN_IN && t + 1 < SEQUENCE) {
                const uint offset = (t + 1 - BURN_IN) * MEMORY_WIDTH + j;
                SAVED_HIDDEN(offset) = hidden[j];
                SAVED_CELL(offset) = cell[j];
                if (t >= BURN_IN)
                    STORE_GATE(offset - MEMORY_WIDTH, gate);
            }
        }
    }
}

// Score online decisions in the learnable suffix and both networks at each
// lookahead. Burn-in reconstructs the recurrent state in rollout_replay.
[numthreads(MEMORY_WIDTH, 1, 1)]
void score_replay(uint3 group : SV_GroupID, uint j : SV_GroupIndex) {
    const uint rows_per_sequence = 2 * LEARN_STEPS + 1;
    const uint row = group.x % rows_per_sequence, bank = row & 1u;
    const uint t = BURN_IN + (row + 1) / 2;
    const uint step = (group.x / rows_per_sequence) * SEQUENCE + t;
    const uint sample = step * REPLAY_STRIDE;
    const bool valid = replay[sample + FEATURES] != 0;
    const uint start = (2 * step + bank) * ROLLOUT_STRIDE;
    const uint prepared = (2 * step + bank) * PREPARED_STRIDE;
    const bool save = bank == 0 && t + 1 < SEQUENCE;
    const uint frame = t - BURN_IN, history_start = (step / SEQUENCE) * HISTORY_STRIDE;
    if (valid) {
        for (uint k = j; k < FEATURES; k += MEMORY_WIDTH)
            observation[k] = asfloat(replay[sample + k]);
        hidden[j] = rollout[start + j];
#if FULL_COMPLEX
        if (j < WIDTH)
            encoded[j] = prepared_inputs[prepared + PREPARED_ENCODED + j];
#endif
        GroupMemoryBarrierWithGroupSync();
        score_state(j, bank == 0 ? 0 : weight_offset, replay[sample + REPLAY_FOCUS_MASK],
                    save ? history_start + H_RESIDUAL + frame * RESIDUAL_WIDTH : NO_RESIDUAL_HISTORY,
                    save && GATED_RESIDUAL ? history_start + H_RESIDUAL_INTERNAL + frame * 2 * RESIDUAL_WIDTH : NO_RESIDUAL_HISTORY);
        if (j < SCORE_COUNT)
            rollout[start + R_SCORES + j] = lift(scores[j]);
        if (j < MODEL_SENSE_ACTIONS)
            rollout[start + R_SENSE + j] = lift(sense_scores[j]);
        if (j < FOCUS_ACTIONS)
            rollout[start + R_FOCUS + j] = lift(focus_scores[j]);
    }
    if (save) {
        if (j < WIDTH) {
            SAVED_ENCODED(frame * WIDTH + j) = valid ? prepared_inputs[prepared + PREPARED_ENCODED + j] : 0;
            SAVED_DECISION(frame * WIDTH + j) = valid ? decision[j] : 0;
        }
        for (uint k = j; k < ENCODED_FEATURES; k += MEMORY_WIDTH)
            history[history_start + H_INPUT + frame * ENCODED_FEATURES + k] = valid ? prepared_inputs[prepared + k] : 0;
#if COMPLEX_KIND
        if (j == 0)
            write_gates(history_start + H_COMPLEX + frame * 4, valid ? prepared_gates(prepared + PREPARED_COMPLEX) : 0);
#endif
#if FULL_COMPLEX
        if (!valid)
            for (uint k = j; k < RESIDUAL_WIDTH; k += MEMORY_WIDTH) {
                history[history_start + H_RESIDUAL + frame * RESIDUAL_WIDTH + k] = 0;
#if GATED_RESIDUAL
                history[history_start + H_RESIDUAL_INTERNAL + frame * 2 * RESIDUAL_WIDTH + k] = 0;
                history[history_start + H_RESIDUAL_INTERNAL + (frame * 2 + 1) * RESIDUAL_WIDTH + k] = 0;
#endif
            }
#endif
    }
}
#endif

[numthreads(MEMORY_WIDTH, 1, 1)]
void backprop(uint3 group : SV_GroupID, uint j : SV_GroupIndex) {
    uint start = group.x * SEQUENCE * REPLAY_STRIDE;
    uint grad = group.x * GRADIENT_STRIDE;
#if WIDE
    const uint history_start = group.x * HISTORY_STRIDE;
#endif
    for (uint p = SPARSE_OFFSET + j; p < PARAMETERS; p += MEMORY_WIDTH)
        GRADIENT(grad, p) = 0;
#if !WIDE
    hidden[j] = cell[j] = 0;
#endif
    AllMemoryBarrierWithGroupSync();
    [loop] for (uint t = WIDE * BURN_IN; t < SEQUENCE; ++t) {
        uint sample = start + t * REPLAY_STRIDE;
        uint mask = replay[sample + FEATURES];
        uint focus_mask = replay[sample + REPLAY_FOCUS_MASK];
        uint aim_mask = replay[sample + REPLAY_AIM_MASK];
        uint aim_objective = replay[sample + REPLAY_AIM_OBJECTIVE];
        bool combat_aim = aim_mask != 0 && aim_objective == AIM_COMBAT;
#if !WIDE
        Gates gate = (Gates)0;
#endif
        if (mask != 0) {
            for (uint k = j; k < FEATURES; k += MEMORY_WIDTH)
                observation[k] = asfloat(replay[sample + k]);
#if WIDE
            const uint offset = 2 * (group.x * SEQUENCE + t) * ROLLOUT_STRIDE;
            if (j < SCORE_COUNT)
                scores[j] = project_score(rollout_rows[offset + R_SCORES + j]);
            if (j < MODEL_SENSE_ACTIONS)
                sense_scores[j] = project_score(rollout_rows[offset + R_SENSE + j]);
            if (j < FOCUS_ACTIONS)
                focus_scores[j] = project_score(rollout_rows[offset + R_FOCUS + j]);
#endif
            GroupMemoryBarrierWithGroupSync();
#if !WIDE
            forward(j, 0, focus_mask, NO_RESIDUAL_HISTORY, gate);
#endif
            if (j == 0) {
                best[t] = best_masked_score(mask);
                best_aim[t] = combat_aim && best[t] < ACTIONS ? best_aim_score(aim_mask) : SCORE_COUNT;
                uint action = replay[sample + FEATURES + 1];
                chosen_score[t] = action < ACTIONS ? scores[min(action, ACTIONS - 1)] : 0;
                if (action < ACTIONS && combat_aim)
                    chosen_score[t] += scores[replay[sample + REPLAY_AIM]];
                float top;
                uint sense = replay[sample + FEATURES + 4];
                best_sense[t] = SENSE_ACTIONS;
                if (action < ACTIONS && sense < MODEL_SENSE_ACTIONS)
                    chosen_score[t] += sense_scores[sense];
                if (best[t] < ACTIONS && sense < MODEL_SENSE_ACTIONS) {
                    best_sense[t] = 0;
                    top = sense_scores[0];
                    for (uint s = 1; s < MODEL_SENSE_ACTIONS; ++s)
                        if (sense_scores[s] > top && sense_available(s)) {
                            best_sense[t] = s;
                            top = sense_scores[s];
                        }
                }
                uint focus = replay[sample + REPLAY_FOCUS];
                best_focus[t] = FOCUS_ACTIONS;
                if (action < ACTIONS && focus < FOCUS_ACTIONS)
                    chosen_score[t] += focus_scores[focus];
                if (best[t] < ACTIONS && focus < FOCUS_ACTIONS) {
                    top = -3.402823e38;
                    for (uint f = 0; f < FOCUS_ACTIONS; ++f)
                        if ((focus_mask & (1u << f)) != 0 && focus_scores[f] > top) {
                            best_focus[t] = f;
                            top = focus_scores[f];
                        }
                }
            }
        } else {
#if !WIDE
            hidden[j] = cell[j] = 0;
            if (j < WIDTH)
                encoded[j] = decision[j] = 0;
#endif
            if (j == 0) {
                best[t] = ACTIONS;
                best_aim[t] = SCORE_COUNT;
                best_sense[t] = SENSE_ACTIONS;
                best_focus[t] = FOCUS_ACTIONS;
                chosen_score[t] = 0;
            }
        }
        if (j == 0 && t >= BURN_IN && t + 1 < SEQUENCE) {
            const uint frame = t - BURN_IN;
            const uint practice = replay[sample + FEATURES + 5];
            uint other = SCORE_COUNT;
            float pressure = 0;
            if (practice < ACTIONS && (mask & (1u << practice)) != 0)
                other = best_masked_score(mask & ~(1u << practice));
            else if (combat_aim && practice > HOLD_AIM && practice < SCORE_COUNT &&
                     (aim_mask & (1u << (practice - HOLD_AIM))) != 0)
                other = best_aim_score(aim_mask & ~(1u << (practice - HOLD_AIM)));
            if (other < SCORE_COUNT)
                pressure = 2 * clamp(.3 + scores[other] - scores[practice], 0, 1);
            practice_other[frame] = other;
            practice_error[frame] = pressure;
        }
#if WIDE
        if (t >= BURN_IN && t + 1 < SEQUENCE && j < AIM_CHOICES && aim_mask != 0 && aim_objective == AIM_ALIGNMENT) {
            const uint legal = aim_mask | 1u;
            const float error = scores[HOLD_AIM + j] - asfloat(replay[sample + REPLAY_AIM_TARGETS + j]);
            alignment_error[(t - BURN_IN) * AIM_CHOICES + j] =
                (legal & (1u << j)) != 0 ? alignment_weight / countbits(legal) * clamp(error, -1, 1) : 0;
        }
#else
        if (t + 1 >= BURN_IN && t + 1 < SEQUENCE) {
            const uint recurrent_frame = (t + 1 - BURN_IN) * MEMORY_WIDTH;
            SAVED_HIDDEN(recurrent_frame + j) = hidden[j];
            SAVED_CELL(recurrent_frame + j) = cell[j];
            if (t >= BURN_IN) {
                STORE_GATE(recurrent_frame - MEMORY_WIDTH + j, gate);
                if (j < AIM_CHOICES && aim_mask != 0 && aim_objective == AIM_ALIGNMENT) {
                    const uint legal = aim_mask | 1u;
                    const float error = scores[HOLD_AIM + j] - asfloat(replay[sample + REPLAY_AIM_TARGETS + j]);
                    alignment_error[(t - BURN_IN) * AIM_CHOICES + j] =
                        (legal & (1u << j)) != 0 ? alignment_weight / countbits(legal) * clamp(error, -1, 1) : 0;
                }
                if (j < WIDTH) {
                    const uint frame = (t - BURN_IN) * WIDTH;
                    SAVED_ENCODED(frame + j) = encoded[j];
                }
            }
        }
#endif
        GroupMemoryBarrierWithGroupSync();
    }
#if WIDE
    if (j > BURN_IN && j < SEQUENCE) {
        const uint start = (2 * (group.x * SEQUENCE + j) + 1) * ROLLOUT_STRIDE;
        float target = 0;
        if (best[j] < ACTIONS)
            target += project_score(rollout_rows[start + R_SCORES + best[j]]);
        if (best_aim[j] < SCORE_COUNT)
            target += project_score(rollout_rows[start + R_SCORES + best_aim[j]]);
        if (best_sense[j] < SENSE_ACTIONS)
            target += project_score(rollout_rows[start + R_SENSE + best_sense[j]]);
        if (best_focus[j] < FOCUS_ACTIONS)
            target += project_score(rollout_rows[start + R_FOCUS + best_focus[j]]);
        next_target[j] = target;
    }
    AllMemoryBarrierWithGroupSync();
#else
    hidden[j] = 0;
    cell[j] = 0;
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint lookahead = 0; lookahead < SEQUENCE; ++lookahead) {
        uint sample = start + lookahead * REPLAY_STRIDE;
        if (replay[sample + FEATURES] != 0) {
            for (uint k = j; k < FEATURES; k += MEMORY_WIDTH)
                observation[k] = asfloat(replay[sample + k]);
            GroupMemoryBarrierWithGroupSync();
            float4 gate;
            forward(j, PARAMETERS, replay[sample + REPLAY_FOCUS_MASK], NO_RESIDUAL_HISTORY, gate);
        } else {
            hidden[j] = cell[j] = 0;
        }
        if (j == 0) {
            next_target[lookahead] = best[lookahead] < ACTIONS ? scores[min(best[lookahead], ACTIONS - 1)] : 0;
            if (best_aim[lookahead] < SCORE_COUNT)
                next_target[lookahead] += scores[best_aim[lookahead]];
            if (best_sense[lookahead] < SENSE_ACTIONS)
                next_target[lookahead] += sense_scores[best_sense[lookahead]];
            if (best_focus[lookahead] < FOCUS_ACTIONS)
                next_target[lookahead] += focus_scores[best_focus[lookahead]];
        }
        GroupMemoryBarrierWithGroupSync();
    }
#endif
    Value hidden_gradient = 0, cell_gradient = 0;
    [loop] for (int step = SEQUENCE - 2; step >= BURN_IN; --step) {
        const uint frame = (step - BURN_IN) * WIDTH;
        const uint previous = (step - BURN_IN) * MEMORY_WIDTH;
        const uint current = previous + MEMORY_WIDTH;
        uint sample = start + step * REPLAY_STRIDE;
        uint action = replay[sample + FEATURES + 1];
        uint aim_mask = replay[sample + REPLAY_AIM_MASK];
        uint aim_objective = replay[sample + REPLAY_AIM_OBJECTIVE];
        uint row = OUTPUT_OFFSET + min(action, ACTIONS - 1) * (WIDTH + 1);
        if (j == 0) {
            const float scale = replay[sample + FEATURES + 5] < SCORE_COUNT ? .25 : 1;
            output_error = action < ACTIONS ? scale * clamp(chosen_score[step] - (asfloat(replay[sample + FEATURES + 2]) +
                                                     asfloat(replay[sample + FEATURES + 3]) * next_target[step + 1]), -1, 1) : 0;
        }
        for (uint raw = j; raw < FEATURES; raw += MEMORY_WIDTH)
            observation[raw] = asfloat(replay[sample + raw]);
        if (j < WIDTH) {
#if WIDE
            decision[j] = SAVED_DECISION(frame + j);
#else
            // Recompute this small projection from the saved recurrent state.
            // Keeping every projection would exceed cs_5_0 shared memory.
            const uint projection = DECIDE_OFFSET + j * (MEMORY_WIDTH + 1);
            float sum = weights[projection + MEMORY_WIDTH];
            for (uint k = 0; k < MEMORY_WIDTH; ++k)
                sum += weights[projection + k] * SAVED_HIDDEN(current + k);
            decision[j] = max(0, sum);
#endif
        }
        GroupMemoryBarrierWithGroupSync();
        if (action < ACTIONS && replay[sample + REPLAY_PERCEPTION] != 0) {
            score_perception(j, 0);
            if (j == 0) {
                const float expected = asfloat(replay[sample + FEATURES + 2]) +
                    asfloat(replay[sample + FEATURES + 3]) * next_target[step + 1];
                const float advantage = clamp(expected - chosen_score[step], -1, 1);
                const float importance = exp(clamp(perception_log_probability(sample) -
                    asfloat(replay[sample + REPLAY_PERCEPTION_LOGP]), -2, 2));
                const float amount = PERCEPTION_WEIGHT * advantage * importance;
                for (uint k = 0; k < SEARCH_VALUES; ++k)
                    search_error[k] = (replay[sample + REPLAY_PERCEPTION] & 2u) != 0 ?
                        clamp(amount * (search_means[k] - asfloat(replay[sample + REPLAY_SEARCH + k])) /
                                            (SEARCH_SIGMA * SEARCH_SIGMA), -1, 1) : 0;
                for (uint c = 0; c < OBSERVED_CONTACTS; ++c) {
                    const bool kept = (replay[sample + REPLAY_RELEASE] & (1u << c)) == 0;
                    float derivative;
                    binary_loss(retention_scores[c], kept, derivative);
                    retention_error[c] = observation[contact_feature_offset(c)] > 0
                        ? amount * derivative : 0;
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();
#if COMPLEX_AIM
        if (j < STEERING_HEADS && aim_mask != 0 && aim_objective == AIM_COMPLEX) {
            const Value target = asfloat(uint2(replay[sample + REPLAY_AIM_TARGETS], replay[sample + REPLAY_AIM_TARGETS + 1]));
            const Value prediction = steering_prediction(0, j);
            Value error = prediction - steering_prior(j, target);
            if (j == STEERING_HEADS - 2) {
                const float magnitude = max(length(prediction), 1e-6);
                const Value direction = prediction / magnitude;
                error = direction - steering_prior(j, target);
                error = (error - direction * dot(direction, error)) / magnitude + .01 * (magnitude - 1) * direction;
            }
            steering_error[j] = (alignment_weight / STEERING_HEADS) * clamp(error, -1, 1);
        }
        GroupMemoryBarrierWithGroupSync();
#endif
        if (j < WIDTH) {
            const Value activation = decision[j];
            const Value delta = score_error(output_error);
            Value decision_grad = train_output_row(grad, row, j, activation, delta);
            if (action < ACTIONS && replay[sample + REPLAY_PERCEPTION] != 0) {
#if FULL_COMPLEX
                for (uint head = 0; head < SEARCH_VALUES / 2; ++head)
                    decision_grad += train_output_row(grad, SEARCH_OFFSET + head * (WIDTH + 1), j, activation,
                        float2(search_error[2 * head], search_error[2 * head + 1]));
#else
                for (uint head = 0; head < SEARCH_VALUES; ++head)
                    decision_grad += train_output_row(grad, SEARCH_OFFSET + head * (WIDTH + 1), j, activation, search_error[head]);
#endif
                Value bias_error = 0;
                for (uint contact = 0; contact < OBSERVED_CONTACTS; ++contact)
                    bias_error += score_error(retention_error[contact]);
                decision_grad += train_output_row(grad, RETENTION_OFFSET, j, activation, bias_error);
                for (uint k = 0; k < CONTACT_FEATURES; ++k) {
                    Value error = 0;
                    for (uint contact = 0; contact < OBSERVED_CONTACTS; ++contact)
                        error += adjoint(contact_value(contact_feature_offset(contact), k), score_error(retention_error[contact]));
                    decision_grad += train_output_row(grad, RETENTION_OFFSET + (k + 1) * (WIDTH + 1), j, activation, error);
                }
            }

            if (action < ACTIONS && aim_mask != 0 && aim_objective == AIM_COMBAT) {
                const uint aim = replay[sample + REPLAY_AIM];
                decision_grad += train_score_row(grad, aim, j, activation, delta);
            }
            if (aim_mask != 0 && aim_objective == AIM_ALIGNMENT)
                for (uint a = 0; a < AIM_CHOICES; ++a)
                    decision_grad += train_score_row(grad, HOLD_AIM + a, j, activation,
                        score_error(alignment_error[(step - BURN_IN) * AIM_CHOICES + a]));
            const uint practice = replay[sample + FEATURES + 5];
            const uint other = practice_other[step - BURN_IN];
            if (other < SCORE_COUNT) {
                const Value pressure = score_error(practice_error[step - BURN_IN]);
                decision_grad += train_score_row(grad, practice, j, activation, -pressure);
                decision_grad += train_score_row(grad, other, j, activation, pressure);
            }
            const uint sense = replay[sample + FEATURES + 4];
#if TERRAIN_SENSING
            if (action < ACTIONS && sense >= FIRST_TERRAIN_REQUEST && sense < SENSE_ACTIONS) {
                const uint probe_row = TERRAIN_SENSE_OFFSET + (sense - FIRST_TERRAIN_REQUEST) * (WIDTH + 1);
                decision_grad += train_output_row(grad, SENSE_OFFSET, j, activation, delta);
                decision_grad += train_output_row(grad, probe_row, j, activation, delta);
            }
#endif
            if (action < ACTIONS && sense < FIRST_TERRAIN_REQUEST) {
                const uint first_sense_row = sense == 0 ? 0 : sense_row(sense);
                const uint first_row = SENSE_OFFSET + first_sense_row * (WIDTH + 1);
                decision_grad += train_output_row(grad, first_row, j, activation, delta);
                if (sense != 0)
                    for (uint key = 0; key < SENSE_KEYS; ++key)
                        decision_grad += train_output_row(grad, first_row + (key + 1) * (WIDTH + 1), j, activation,
                            adjoint(contact_key(sense_contact(sense), key), delta));
            }
            const uint focus = replay[sample + REPLAY_FOCUS];
            if (action < ACTIONS && focus < FOCUS_ACTIONS) {
                const uint first_row = FOCUS_OFFSET + (focus == 0 ? 0 : WIDTH + 1);
                decision_grad += train_output_row(grad, first_row, j, activation, delta);
                if (focus != 0) {
                    const uint feature = focus_feature(focus);
                    for (uint k = 0; k < CONTACT_FEATURES; ++k)
                        decision_grad += train_output_row(grad, FOCUS_OFFSET + (k + 2) * (WIDTH + 1), j, activation,
                            adjoint(contact_value(feature, k), delta));
                }
            }
#if COMPLEX_AIM
            if (aim_mask != 0 && aim_objective == AIM_COMPLEX)
                [unroll] for (uint head = 0; head < STEERING_HEADS; ++head)
                    decision_grad += train_output_row(grad, steering_row(head), j, activation, steering_error[head]);
#endif
            decide_error[j] = dense_error(activation, decision_grad);
        }
        GroupMemoryBarrierWithGroupSync();

        if (j < WIDTH) {
#if WIDE
            history[history_start + H_DECISION_ERROR + frame + j] = decide_error[j];
#else
            row = DECIDE_OFFSET + j * (MEMORY_WIDTH + 1);
            for (uint unit = 0; unit < MEMORY_WIDTH; ++unit)
                GRADIENT(grad, row + unit) += decide_error[j] * SAVED_HIDDEN(current + unit);
            GRADIENT(grad, row + MEMORY_WIDTH) += decide_error[j];
#endif
        }
        for (uint k = 0; k < WIDTH; ++k)
            hidden_gradient += adjoint(weights[DECIDE_OFFSET + k * (MEMORY_WIDTH + 1) + j], decide_error[k]);
#if FULL_COMPLEX
        for (uint tile = 0; tile < RESIDUAL_WIDTH; tile += RESIDUAL_TILE) {
            const uint channel = tile + j;
            const uint length = min(RESIDUAL_TILE, RESIDUAL_WIDTH - tile);
            if (j < length) {
                Value error = 0;
                for (uint k = 0; k < WIDTH; ++k)
                    error += adjoint(weights[RESIDUAL_PROJECTION_OFFSET + k * (RESIDUAL_WIDTH + 1) + channel], decide_error[k]);
                const uint slot = (step - BURN_IN) * RESIDUAL_WIDTH + channel;
#if GATED_RESIDUAL
                const uint internal = history_start + H_RESIDUAL_INTERNAL + (step - BURN_IN) * 2 * RESIDUAL_WIDTH + channel;
                const Value value = history[internal], gate = history[internal + RESIDUAL_WIDTH];
                const Value gate_delta = recurrent_gate_error(gate, adjoint(value, error));
                residual_gate_error[j] = gate_delta;
                history[history_start + H_RESIDUAL_GATE_ERROR + slot] = gate_delta;
                error = dense_error(value, adjoint(gate, error));
#else
                error = dense_error(history[history_start + H_RESIDUAL + slot], error);
#endif
                residual_error[j] = error;
                history[history_start + H_RESIDUAL_ERROR + slot] = error;
            }
            GroupMemoryBarrierWithGroupSync();
            for (uint k = 0; k < length; ++k) {
                hidden_gradient += adjoint(weights[RESIDUAL_OFFSET + (tile + k) * (MEMORY_WIDTH + WIDTH + 1) + j], residual_error[k]);
#if GATED_RESIDUAL
                hidden_gradient += adjoint(weights[RESIDUAL_GATE_OFFSET + (tile + k) * (MEMORY_WIDTH + WIDTH + 1) + j], residual_gate_error[k]);
#endif
            }
            GroupMemoryBarrierWithGroupSync();
        }
#endif
        Gates gate = READ_GATE(previous + j);
        const Value input_gate = gate_at(gate, 0), forget_gate = gate_at(gate, 1);
        const Value candidate = gate_at(gate, 2), output_gate = gate_at(gate, 3);
#if DUEL
        const bool normalized_memory = j >= WIDTH + MEMORY_BLOCK;
        const Value exposed = normalized_memory ? dense_activation(SAVED_CELL(current + j)) : tanh(SAVED_CELL(current + j));
        const Value expose_error = adjoint(output_gate, hidden_gradient);
        const Value dc = cell_gradient + (normalized_memory ? dense_error(exposed, expose_error) : expose_error * (1 - exposed * exposed));
#else
        const Value exposed = tanh(SAVED_CELL(current + j));
        const Value dc = cell_gradient + adjoint(output_gate, hidden_gradient) * (1 - exposed * exposed);
#endif
        Value carried_delta = dc;
#if COMPLEX_KIND
        const uint complex_lane = j - WIDTH - MEMORY_BLOCK;
        if (j >= WIDTH + MEMORY_BLOCK)
            paired_values[complex_lane] = dc;
        GroupMemoryBarrierWithGroupSync();
        if (j >= WIDTH + MEMORY_BLOCK) {
            const uint first_lane = complex_lane & ~1u;
            const float2 delta = float2(paired_values[first_lane], paired_values[first_lane + 1]);
            const uint p = complex_offset(complex_lane);
            const float phase = weights[p];
            const float2 rotation = phase_rotation(phase);
            const float2 prior = complex_mul(float2(rotation.x, -rotation.y), delta);
            carried_delta = (j & 1u) == 0 ? prior.x : prior.y;
            if ((j & 1u) == 0) {
                const float4 neighbor_gate = READ_GATE(previous + j + 1);
                const float2 carry = float2(gate.y * SAVED_CELL(previous + j),
                                            neighbor_gate.y * SAVED_CELL(previous + j + 1));
                const float2 rotated = complex_mul(rotation, carry);
                const float2 write = delta * float2(gate.x * (1 - gate.z * gate.z),
                                                   neighbor_gate.x * (1 - neighbor_gate.z * neighbor_gate.z));
                const float4 input = read_gates(history_start + H_COMPLEX + (step - BURN_IN) * 4);
                const float2 position = complex_mul(float2(input.x, -input.y), write);
                const float2 velocity = complex_mul(float2(input.z, -input.w), write);
                GRADIENT(grad, p) += (2 / (1 + phase * phase)) * (delta.y * rotated.x - delta.x * rotated.y);
                GRADIENT(grad, p + 1) += position.x;
                GRADIENT(grad, p + 2) += position.y;
                GRADIENT(grad, p + 3) += velocity.x;
                GRADIENT(grad, p + 4) += velocity.y;
            }
        }
#endif
        Value write_delta = dc;
        Value forget_error = adjoint(SAVED_CELL(previous + j), carried_delta);
#if DUEL
        if (normalized_memory) {
            const float variance = 1 - dot(forget_gate, forget_gate);
            const float scale = sqrt(max(.001, variance));
            write_delta *= scale;
            if (variance > .001)
                forget_error -= forget_gate * (dot(product(input_gate, candidate), dc) / scale);
        }
#endif
        const Value proposal_error = adjoint(input_gate, write_delta);
        Value candidate_error = proposal_error * (1 - candidate * candidate);
#if DUEL
        if (normalized_memory)
            candidate_error = dense_error(candidate, proposal_error);
#endif
        gate_error[j] = make_gates(recurrent_gate_error(input_gate, adjoint(candidate, write_delta)),
                                   recurrent_gate_error(forget_gate, forget_error), candidate_error,
                                   recurrent_gate_error(output_gate, adjoint(exposed, hidden_gradient)));
        cell_gradient = adjoint(forget_gate, carried_delta);
#if WIDE
        write_gates(history_start + H_GATE_ERROR + 4 * (previous + j), gate_error[j]);
#endif
        GroupMemoryBarrierWithGroupSync();

        hidden_gradient = 0;
        const uint first = block_start(j);
        const uint cells = block_size(j);
#if WIDE
        const uint columns = WIDTH + cells + 1;
        const uint plane = cells * columns;
        uint memory_row = recurrent_row(first, 0) + WIDTH + j - first;
        for (uint recurrent = first; recurrent < first + cells; ++recurrent, memory_row += columns) {
            const Gates w = make_gates(weights[memory_row], weights[memory_row + plane],
                                   weights[memory_row + 2 * plane], weights[memory_row + 3 * plane]);
            hidden_gradient += gate_adjoint(w, gate_error[recurrent]);
        }
#else
        [unroll] for (uint g = 0; g < 4; ++g) {
            row = recurrent_row(j, g);
            const float error = gate_error[j][g];
            for (uint col = 0; col < WIDTH; ++col)
                GRADIENT(grad, row + col) += error * SAVED_ENCODED(frame + col);
            for (uint recurrent = first; recurrent < first + cells; ++recurrent) {
                GRADIENT(grad, row + WIDTH + recurrent - first) += error * SAVED_HIDDEN(previous + recurrent);
                hidden_gradient += gate_error[recurrent][g] * weights[recurrent_row(recurrent, g) + WIDTH + j - first];
            }
            GRADIENT(grad, row + WIDTH + cells) += error;
        }
        float encoded_gradient = 0;
        if (j < WIDTH)
            for (uint unit_row = 0; unit_row < MEMORY_WIDTH; ++unit_row)
                [unroll] for (uint gate_index = 0; gate_index < 4; ++gate_index)
                    encoded_gradient += gate_error[unit_row][gate_index] * weights[recurrent_row(unit_row, gate_index) + j];
        encode_input(j, 0);
        if (j < WIDTH) {
            const float error = SAVED_ENCODED(frame + j) > 0 ? encoded_gradient : 0;
            encode_error[j] = error;
            row = j * (ENCODED_FEATURES + 1);
            for (uint k = 0; k < ENCODED_FEATURES; ++k)
                GRADIENT(grad, row + k) += error * input_features[k];
            GRADIENT(grad, row + ENCODED_FEATURES) += error;
        }
        GroupMemoryBarrierWithGroupSync();
        encoder_gradients(j, grad);
#endif
        DeviceMemoryBarrierWithGroupSync();
    }
}

#if WIDE
bool is_shared_weight(uint p) {
    return ema_shared != 0 && (shared_flags[p / 32] & (1u << (p % 32))) != 0;
}

uint average_index(uint p) {
    return (is_shared_weight(p) ? CLASSES : ema_role) * PARAMETERS + p;
}

[numthreads(128, 1, 1)]
void commit_update(uint3 id : SV_DispatchThreadID) {
    const uint p = id.x;
    if (p >= PARAMETERS)
        return;
    const bool shared_weight = is_shared_weight(p);
    if (grokfast_mode >= 3)
        average_rows[(shared_weight ? CLASSES : ema_role) * PARAMETERS + p] = weights[PARAMETERS + p];
    const uint affected = shared_weight ? live_roles : live_roles & (1u << ema_role);
    if (affected == 0)
        return;
    Value value = weights[p];
#if !FULL_COMPLEX
    if (shared_weight) {
        const float previous = forward_weights[p];
        precise float difference = value - previous;
        precise float increment = (1.0 / (CLASSES - 1)) * difference;
        value = previous + increment;
    }
#endif
    uint packed = 0;
    if (p < OUTPUT_OFFSET) {
        const DenseBlock block = dense_block(p);
        const uint local = p - block.offset;
        packed = block.offset + (local % block.columns) * block.rows + local / block.columns;
    }
    [unroll] for (uint role = 0; role < CLASSES; ++role)
        if ((affected & (1u << role)) != 0) {
            const uint start = role * PARAMETERS;
#if FULL_COMPLEX
            model_rows[start + p] = value;
#else
            output_rows[start + p] = value;
#endif
            if (p < OUTPUT_OFFSET)
                rollout[start + packed] = value;
        }
}

[numthreads(MEMORY_WIDTH, 1, 1)]
void backward_encoder(uint3 group : SV_GroupID, uint j : SV_GroupIndex) {
    const uint sequence = group.x / LEARN_STEPS, frame = group.x % LEARN_STEPS;
    const uint start = sequence * HISTORY_STRIDE;
    const uint sample = (sequence * SEQUENCE + BURN_IN + frame) * REPLAY_STRIDE;
    gate_error[j] = read_gates(start + H_GATE_ERROR + 4 * (frame * MEMORY_WIDTH + j));
    for (uint k = j; k < FEATURES; k += MEMORY_WIDTH)
        observation[k] = asfloat(replay[sample + k]);
    GroupMemoryBarrierWithGroupSync();
    if (j < WIDTH) {
        Value gradient = 0;
        [unroll] for (uint block = 0; block < 3; ++block) {
            const uint first = block == 0 ? 0 : WIDTH + (block - 1) * MEMORY_BLOCK;
            const uint cells = block == 0 ? WIDTH : MEMORY_BLOCK;
            const uint columns = WIDTH + cells + 1;
            const uint plane = cells * columns;
            uint row = recurrent_row(first, 0) + j;
            for (uint unit = first; unit < first + cells; ++unit, row += columns) {
                const Gates w = make_gates(weights[row], weights[row + plane], weights[row + 2 * plane], weights[row + 3 * plane]);
                gradient += gate_adjoint(w, gate_error[unit]);
            }
        }
#if FULL_COMPLEX
        const uint residual_delta = start + H_RESIDUAL_ERROR + frame * RESIDUAL_WIDTH;
        for (uint k = 0; k < RESIDUAL_WIDTH; ++k) {
            gradient += adjoint(weights[RESIDUAL_OFFSET + k * (MEMORY_WIDTH + WIDTH + 1) + MEMORY_WIDTH + j],
                                history[residual_delta + k]);
#if GATED_RESIDUAL
            gradient += adjoint(weights[RESIDUAL_GATE_OFFSET + k * (MEMORY_WIDTH + WIDTH + 1) + MEMORY_WIDTH + j],
                                history[start + H_RESIDUAL_GATE_ERROR + frame * RESIDUAL_WIDTH + k]);
#endif
        }
#endif
        const uint slot = frame * WIDTH + j;
        const Value error = dense_error(history[start + H_ENCODED + slot], gradient);
        encode_error[j] = error;
        history[start + H_ENCODE_ERROR + slot] = error;
    }
    GroupMemoryBarrierWithGroupSync();
    encoder_gradients(j, start + H_SPARSE_ENCODE + frame * SPARSE_ENCODE_STRIDE);
}

// Each lane owns a parameter. Form and reduce the dense outer products in
// parallel across the device, with adjacent lanes reading adjacent inputs.
Value dense_gradient(uint p) {
    const DenseBlock block = dense_block(p);
    const uint local = p - block.offset;
    const uint row = local / block.columns, col = local % block.columns;
    const bool bias = col + 1 == block.columns;
    uint activation, delta, activation_stride, delta_stride;
    if (p < LSTM_OFFSET) {
        activation = H_INPUT + col;
        activation_stride = ENCODED_FEATURES;
        delta = H_ENCODE_ERROR + row;
        delta_stride = WIDTH;
    } else if (p < DECIDE_OFFSET) {
        const uint cells = block.rows / 4;
        const uint first = block.offset == LSTM_OFFSET ? 0 :
            (block.offset == EXTRA_LSTM_OFFSET ? WIDTH : WIDTH + MEMORY_BLOCK);
        delta = H_GATE_ERROR + 4 * (first + row % cells) + row / cells;
        delta_stride = 4 * MEMORY_WIDTH;
        activation = col < WIDTH ? H_ENCODED + col : H_HIDDEN + first + col - WIDTH;
        activation_stride = col < WIDTH ? WIDTH : MEMORY_WIDTH;
    }
#if FULL_COMPLEX
    else if (p >= RESIDUAL_PROJECTION_OFFSET) {
        activation = H_RESIDUAL + col;
        activation_stride = RESIDUAL_WIDTH;
        delta = H_DECISION_ERROR + row;
        delta_stride = WIDTH;
    } else if (p >= RESIDUAL_OFFSET) {
        activation = col < MEMORY_WIDTH ? H_HIDDEN + MEMORY_WIDTH + col : H_ENCODED + col - MEMORY_WIDTH;
        activation_stride = col < MEMORY_WIDTH ? MEMORY_WIDTH : WIDTH;
        delta = H_RESIDUAL_ERROR + row;
#if GATED_RESIDUAL
        if (p >= RESIDUAL_GATE_OFFSET)
            delta = H_RESIDUAL_GATE_ERROR + row;
#endif
        delta_stride = RESIDUAL_WIDTH;
    }
#endif
    else {
        activation = H_HIDDEN + MEMORY_WIDTH + col;
        activation_stride = MEMORY_WIDTH;
        delta = H_DECISION_ERROR + row;
        delta_stride = WIDTH;
    }
    Value total = 0;
    for (uint s = 0; s < count; ++s) {
        const uint history_start = s * HISTORY_STRIDE;
        [unroll] for (uint t = 0; t < LEARN_STEPS; ++t) {
            const uint f = LEARN_STEPS - 1 - t;
            const Value value = bias ? lift(1) : replay_history[history_start + activation + f * activation_stride];
            total += adjoint(value, replay_history[history_start + delta + f * delta_stride]);
        }
    }
    return total;
}
#endif

[numthreads(128, 1, 1)]
void update(uint3 id : SV_DispatchThreadID) {
    const uint p = id.x;
    if (p >= PARAMETERS)
        return;
    Value sum = 0;
#if WIDE
    if (p < SPARSE_OFFSET)
        sum = dense_gradient(p);
    else if ((p >= CONTACT_OFFSET && p < SENSE_OFFSET)
#if FULL_COMPLEX
             || (p >= CONTACT_GEOMETRY_OFFSET && p < CONTACT_GEOMETRY_END)
#endif
    ) {
        uint column = p - CONTACT_OFFSET;
#if FULL_COMPLEX
        if (p >= CONTACT_GEOMETRY_OFFSET)
            column = CONTACT_EFFECT_STRIDE + p - CONTACT_GEOMETRY_OFFSET;
#endif
        for (uint s = 0; s < count; ++s)
            [unroll] for (uint t = 0; t < LEARN_STEPS; ++t)
                sum += replay_history[s * HISTORY_STRIDE + H_SPARSE_ENCODE +
                    (LEARN_STEPS - 1 - t) * SPARSE_ENCODE_STRIDE + column];
    }
    else
#endif
    for (uint s = 0; s < count; ++s)
        sum += gradients[s * GRADIENT_STRIDE + p - SPARSE_OFFSET];
    Value gradient = sum / max(1u, examples);
#if WIDE
    if (!all(isfinite(gradient))) {
        result[p] = gradient;
        if (grokfast_mode != 0)
            result[PARAMETERS + p] = gradient;
        return;
    }
#endif
    if (grokfast_mode != 0) {
        if (!all(isfinite(gradient))) {
            result[PARAMETERS + p] = gradient;
            result[p] = gradient;
            return;
        }
        Value average = gradient;
        if (grokfast_mode == 2)
            average = ema_decay * weights[(WIDE ? 1 : 2) * PARAMETERS + p] + (1.0 - ema_decay) * gradient;
#if WIDE
        if (grokfast_mode == 4)
            average = ema_decay * resident_average[average_index(p)] + (1.0 - ema_decay) * gradient;
        if (!all(isfinite(average))) {
            result[PARAMETERS + p] = average;
            result[p] = average;
            return;
        }
#endif
        result[PARAMETERS + p] = average;
        gradient += ema_gain * average;
    }
    Value updated = clamp(weights[p] - learning_rate * clamp(gradient, -1, 1), -4, 4);
#if FULL_COMPLEX
    if (is_shared_weight(p)) {
        precise Value difference = updated - weights[p];
        precise Value increment = (1.0 / (CLASSES - 1)) * difference;
        updated = weights[p] + increment;
    }
#endif
    result[p] = updated;
}
)HLSL";
} // namespace curved
