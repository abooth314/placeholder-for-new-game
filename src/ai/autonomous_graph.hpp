#pragma once
#include "ai/autonomous_policy.hpp"
namespace curved::combat_ai::autonomous_graph {
using L = AutonomousLayout;
enum Node : unsigned {
    RawSelf = 0, Self = RawSelf + 128, Query = Self + 128, Pool = Query + 128,
    Read = Pool + 128, Observation = Read + 384, Fusion = Observation + 512,
    Encoded = Fusion + 768, FastInput = Encoded + 384, FastGate = FastInput + 768,
    FastCell = FastGate + 1536, FastHidden = FastCell + 384,
    SlowInput = FastHidden + 384, SlowGate = SlowInput + 1024,
    SlowCell = SlowGate + 1024, SlowHidden = SlowCell + 256,
    Join = SlowHidden + 256, Up = Join + 1024, Gate = Up + 1408,
    Product = Gate + 1408, Project = Product + 1408, Decision = Project + 384,
    Heads = Decision + 384, Pointer = Heads + autonomous_head_rows,
    PointerLogits = Pointer + 66, Attention = PointerLogits + 130, Nodes = Attention + 256
};
enum Activation : unsigned { Linear, Tanh, RadialGate };
struct Layer { unsigned weights, input, output, columns, rows, activation; };
inline constexpr std::array layers{
    Layer{L::self_offset, RawSelf, Self, 128, 128, Tanh},
    Layer{L::query_offset, Self, Query, 128, 128, Linear},
    Layer{L::read_offset, Pool, Read, 32, 96, Tanh},
    Layer{L::read_offset + 96 * 33, Pool + 32, Read + 96, 32, 96, Tanh},
    Layer{L::read_offset + 2 * 96 * 33, Pool + 64, Read + 192, 32, 96, Tanh},
    Layer{L::read_offset + 3 * 96 * 33, Pool + 96, Read + 288, 32, 96, Tanh},
    Layer{L::fusion_offset, Observation, Fusion, 512, 768, Tanh},
    Layer{L::fusion_down_offset, Fusion, Encoded, 768, 384, Tanh},
    Layer{L::fast_offset, FastInput, FastGate, 768, 1536, Linear},
    Layer{L::slow_offset, SlowInput, SlowGate, 1024, 1024, Linear},
    Layer{L::residual_offset, Join, Up, 1024, 1408, Tanh},
    Layer{L::gate_offset, Join, Gate, 1024, 1408, RadialGate},
    Layer{L::project_offset, Product, Project, 1408, 384, Linear},
    Layer{L::head_offset, Decision, Heads, 384, autonomous_head_rows, Linear},
    Layer{L::pointer_offset, Decision, Pointer, 384, 66, Linear}
};
inline constexpr unsigned initial_state_floats = autonomous_memory_floats;
inline constexpr unsigned observation_floats = sizeof(AutonomousObservation) / sizeof(float);
inline constexpr unsigned input_floats = sizeof(AutonomousInput) / sizeof(float);
inline constexpr unsigned output_floats = sizeof(AutonomousOutput) / sizeof(float);
inline constexpr unsigned replay_floats = sizeof(AutonomousReplayStep) / sizeof(float);
static_assert(L::head_offset - L::fusion_offset == L::core_coefficients);
static_assert(sizeof(std::complex<float>) == 2 * sizeof(float));
} // namespace curved::combat_ai::autonomous_graph
