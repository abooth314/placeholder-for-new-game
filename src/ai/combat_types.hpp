#pragma once
#include "core/config.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace curved::combat_ai {
enum class Mode { Off, Frozen, Learn };
enum class ObjectiveRetention { Outcome, Goal };
using FactionModes = std::array<Mode, max_factions>;
inline constexpr std::array<std::string_view, 3> mode_names{"off", "frozen", "learn"};
constexpr std::optional<Mode> mode_from_name(std::string_view name) {
    for (unsigned i = 0; i < mode_names.size(); ++i)
        if (mode_names[i] == name)
            return static_cast<Mode>(i);
    return {};
}
constexpr std::string_view mode_name(Mode mode) { return mode_names[static_cast<unsigned>(mode)]; }

enum class WeightSet {
    Standard, Grokfast, Standard57k, Standard93k, Wide673k, Grokfast858k, GrokfastFourierAim,
    GrokfastComplexCartesian, GrokfastComplexBearing, GrokfastFullComplex, GrokfastFullComplexDuel,
    GrokfastFullComplexGated, AutonomousComplex, AutonomousComplexIndependent, AutonomousComplexIndependentGrokfast,
    AutonomousTypedClocked
};
inline constexpr std::array<std::string_view, 16> weight_set_names{
    "standard", "grokfast", "standard-57k", "standard-93k", "wide-673k", "grokfast-858k", "grokfast-fourier-aim",
    "grokfast-complex-cartesian", "grokfast-complex-bearing", "grokfast-full-complex", "grokfast-full-complex-duel",
    "grokfast-full-complex-gated", "autonomous-complex-v1", "autonomous-complex-independent-v1",
    "autonomous-complex-independent-grokfast-v1", "autonomous-typed-clocked-v1"};
constexpr std::optional<WeightSet> weight_set_from_name(std::string_view name) {
    for (unsigned i = 0; i < weight_set_names.size(); ++i)
        if (weight_set_names[i] == name)
            return static_cast<WeightSet>(i);
    return {};
}
constexpr std::string_view weight_set_name(WeightSet weights) {
    return weight_set_names[static_cast<unsigned>(weights)];
}

enum class AimObjective : unsigned { Combat, Alignment, Fixed, Fourier, Complex };
inline constexpr std::array<std::string_view, 5> aim_objective_names{"combat", "alignment", "fixed", "fourier", "complex"};

constexpr std::optional<AimObjective> aim_objective_from_name(std::string_view name) {
    for (unsigned i = 0; i < aim_objective_names.size(); ++i)
        if (aim_objective_names[i] == name)
            return static_cast<AimObjective>(i);
    return {};
}

constexpr std::string_view aim_objective_name(AimObjective objective) {
    return aim_objective_names[static_cast<unsigned>(objective)];
}

enum class Intent : unsigned {
    // Route retains the first output slot of v4 checkpoints.
    Route, Native = Route, Wait, Primary, Close, Left, Right, Backstep, Jump, Sprint, Guard,
    Quick, Heal, Ward, Rune, Sneak, Vanish, Bombard, Thrust,
    AimLeft, AimRight, AimUp, AimDown, FineLeft, FineRight, FineUp, FineDown, Release, Secondary, Rotate,
    RightBumper, LeftBumper, BothBumpers, Mount, Count
};

constexpr bool is_aim_intent(Intent intent) {
    return intent >= Intent::AimLeft && intent <= Intent::FineDown;
}

struct Credit {
    static constexpr std::uint64_t objective_tag = std::uint64_t{1} << 63;
    std::uint64_t serial = 0;
    unsigned model = 0;
    std::uint32_t learner = 0;
    std::uint64_t aim_serial = 0;
    float impact_scale = 1.f;
    std::uint64_t source = 0;
    explicit operator bool() const { return serial != 0; }
    bool rotation() const { return (serial & objective_tag) != 0; }
};
} // namespace curved::combat_ai
