#pragma once
#include "ai/combat_types.hpp"
#include "ai/typed_observation.hpp"
#include <array>
#include <complex>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

namespace curved::combat_ai {
constexpr bool autonomous_family(WeightSet family) {
    return family == WeightSet::AutonomousComplex || family == WeightSet::AutonomousComplexIndependent ||
           family == WeightSet::AutonomousComplexIndependentGrokfast || family == WeightSet::AutonomousTypedClocked;
}
inline constexpr unsigned autonomous_self_values = 256, autonomous_object_values = 64;
inline constexpr unsigned autonomous_objects = 64, autonomous_actor_rows = 25, autonomous_none = autonomous_objects;
inline constexpr unsigned autonomous_weapons = 32, autonomous_triggers = 14;
inline constexpr unsigned autonomous_burn_in = 16, autonomous_learn_steps = 32;
inline constexpr unsigned autonomous_sequence_steps = autonomous_burn_in + autonomous_learn_steps + 1;
inline constexpr unsigned autonomous_fast = 384, autonomous_slow = 256;
inline constexpr unsigned autonomous_memory = autonomous_fast + autonomous_slow;
inline constexpr unsigned autonomous_memory_floats = 4 * autonomous_memory;
using AutonomousMemory = std::array<float, typed_state_floats>;
// Opt-in typed motor decoder. This is outside the observation/output/weight
// ABI; default zero preserves the literal legacy radial-tanh implementation.
struct TypedControlOptions {
    float body_idle_radius=0.f;
};
inline constexpr unsigned autonomous_goal_period = 10;
inline constexpr unsigned autonomous_replay_records_per_class = 512, autonomous_retained_records_per_class = 512;
// Button scores are squared complex magnitudes. Preserve the strict Frozen
// radius-two boundary and low zero-output exploration; fresh biases give 9.5%.
inline constexpr float autonomous_trigger_threshold_squared = 4.f, autonomous_trigger_slope = 1.5f;
inline constexpr float autonomous_trigger_initial_squared = 2.5f;

// Values are physical body-local observations. Adjacent values form complex
// coordinates; no native aim/error/alignment/lead channel is part of this ABI.
enum AutonomousSelf : unsigned {
    AutoHealth, AutoMaxHealth, AutoResource, AutoMaxResource, AutoStamina, AutoMaxStamina,
    AutoYaw, AutoPitch, AutoVelocityForward, AutoVelocityRight, AutoVelocityUp, AutoGrounded,
    AutoPlatformForward, AutoPlatformRight, AutoPlatformUp, AutoPlatformPresent,
    // Forward capacity is (base + delta) * 8 m/s. The delta stays unclamped.
    // The first pair is (base, available forward minus base) in units of 8 m/s.
    AutoBaseWalkSpeed, AutoEffectiveForwardSpeed, AutoEffectiveSideSpeed, AutoLookRateLimit,
    AutoJumpCapacity, AutoSprintCapacity, AutoSwimCapacity, AutoFlyCapacity,
    AutoMounted, AutoMountCasting, AutoMountTime, AutoMountAvailable,
    AutoWaterDepth, AutoBreath, AutoVehicle, AutoSeat,
    AutoWindup, AutoRecovery, AutoDraw, AutoGuard, AutoDisabled, AutoRecoil,
    AutoLastLookYaw, AutoLastLookPitch, AutoLastMoveForward, AutoLastMoveRight,
    AutoMeasuredYaw, AutoMeasuredPitch, AutoMeasuredForward, AutoMeasuredRight,
    AutoMeasuredUp, AutoCommandAccepted, AutoLastWeapon, AutoLastTriggers,
    AutoClass, AutoFaction, AutoLifeSeedReal, AutoLifeSeedImag,
    AutoTerrainBegin = 64, AutoAbilityBegin = 160, AutoOutcomeBegin = 208,
    AutoContextBegin = 232
};
enum AutonomousObject : unsigned {
    AutoPresent, AutoKind, AutoForward, AutoRight, AutoUp, AutoDistance,
    AutoObjectVelocityForward, AutoObjectVelocityRight, AutoObjectVelocityUp, AutoAge,
    AutoRelation, AutoVisible, AutoHealthFraction, AutoHealthCapacity,
    AutoFacingYaw, AutoFacingPitch, AutoRadius, AutoReach,
    AutoClassId, AutoWeaponKind, AutoGuardRaised, AutoDrawing,
    AutoWindupLeft, AutoRecoveryLeft, AutoAirborne, AutoMountedContact,
    AutoFocusEligible, AutoGoalEligible, AutoUseEligible, AutoOccupied,
    AutoIdLow, AutoIdHigh, AutoStateBegin = 32
};
enum class AutonomousObjectKind : unsigned { Actor = 1, Objective, Pickup, Vehicle, Seat, Interactable, Navigation };
enum AutonomousTrigger : unsigned {
    AutoJump, AutoSprint, AutoGuardButton, AutoUse, AutoRelease, AutoMount,
    AutoPrimary, AutoSecondary, AutoQuick, AutoRightBumper, AutoLeftBumper, AutoBothBumpers, AutoDismount, AutoFollowRoute
};
struct AutonomousObservation {
    std::array<float, autonomous_self_values> self{};
    std::array<std::array<float, autonomous_object_values>, autonomous_objects> objects{};
    std::uint32_t weapon_mask = 1;
    std::uint32_t trigger_mask = (1U << autonomous_triggers) - 1;
    TypedFacts typed{};
};
struct AutonomousAction {
    // yaw + i*pitch in radians/second; forward + i*right in the unit disc.
    std::complex<float> look{}, move{};
    std::uint32_t weapon = 0, triggers = 0;
    unsigned focus_index = autonomous_none, goal_index = autonomous_none;
    std::uint64_t focus_id = 0, goal_id = 0, use_id = 0;
    bool goal_changed = false;
    std::uint32_t semantic_requests = 0;
    bool pressed(AutonomousTrigger trigger) const { return (triggers & (1U << trigger)) != 0; }
};
// Training-only labels, excluded from the physical observation ABI. A
// counterfactual label teaches a learner-visited state without taking control.
struct AutonomousTeaching { AutonomousAction action{}; bool execute = false; };
// Stored actions are stochastic latent controls, before physical squashing.
// Behavior probabilities include exactly the available heads and goal cadence.
struct AutonomousBehavior {
    std::array<float, 4> controls{};
    float log_probability = 0, value = 0;
    std::uint32_t weapon = 0, triggers = 0;
    unsigned focus = autonomous_none, goal = autonomous_none;
    unsigned goal_active = 0;
    std::uint32_t semantic_requests = 0;
};
struct AutonomousInput {
    AutonomousObservation observation{};
    AutonomousMemory memory{};
    unsigned model = 0;
};
inline constexpr unsigned autonomous_head_rows = 2 + autonomous_weapons + autonomous_triggers + 1;
struct AutonomousOutput {
    std::array<std::complex<float>, autonomous_head_rows> heads{};
    std::array<float, autonomous_objects + 1> focus_logits{}, goal_logits{};
    AutonomousMemory memory{};
    std::array<float, typed_requests> request_logits{};
    std::array<float, 2> clock_periods{}, clock_openness{};
    bool typed_clocked = false;
};
struct AutonomousReplayStep {
    AutonomousObservation observation{};
    AutonomousBehavior behavior{};
    float reward = 0, discount = 0;
    unsigned active = 0;
    // Supervised labels never use behavior probabilities, rewards or value loss.
    unsigned supervised = 0;
};
struct AutonomousSequence {
    std::array<AutonomousReplayStep, autonomous_sequence_steps> steps{};
    AutonomousMemory initial_memory{};
    // CPU observer metadata, excluded from neural inputs and GPU replay rows.
    std::uint64_t first_tick = 0, last_tick = 0;
};
enum AutonomousTrainingMetric : unsigned {
    AutoTrainSteps, AutoTrainMeanRho, AutoTrainMinRho, AutoTrainLogRatio,
    AutoTrainValue, AutoTrainTarget, AutoTrainAdvantage, AutoTrainValueLoss,
    AutoTrainPolicyLoss, AutoTrainReward, AutoTrainPositive, AutoTrainNegative,
    AutoTrainClippedRatio, AutoTrainMaxControlMean, AutoTrainButtonEntropy, AutoTrainLogProbability,
    AutoTrainDemonstrationSteps, AutoTrainDemonstrationLoss,
    autonomous_training_metrics
};
struct AutonomousTrainingDiagnostics {
    std::array<float, autonomous_training_metrics> values{};
    bool valid = false;
};
// Packed FP32 pairs; offsets count complex coefficients, never scalar floats.
struct AutonomousLayout {
    static constexpr unsigned self_width = 128, object_width = 32, reads = 4, read_width = 96;
    static constexpr unsigned observation_width = 512, fusion_width = 768, fast = 384, slow = 256;
    static constexpr unsigned residual_input = 1024, residual_shared = 1024, residual_private = 384;
    static constexpr unsigned residual = residual_shared + residual_private;
    static constexpr unsigned self_offset = 0;
    static constexpr unsigned query_offset = self_offset + self_width * (self_width + 1);
    static constexpr unsigned read_offset = query_offset + reads * object_width * (self_width + 1);
    static constexpr unsigned fusion_offset = read_offset + reads * read_width * (object_width + 1);
    static constexpr unsigned fusion_down_offset = fusion_offset + fusion_width * (observation_width + 1);
    static constexpr unsigned fast_offset = fusion_down_offset + fast * (fusion_width + 1);
    static constexpr unsigned slow_offset = fast_offset + 4 * fast * (2 * fast + 1);
    static constexpr unsigned residual_offset = slow_offset + 4 * slow * (2 * fast + slow + 1);
    static constexpr unsigned gate_offset = residual_offset + residual * (residual_input + 1);
    static constexpr unsigned project_offset = gate_offset + residual * (residual_input + 1);
    static constexpr unsigned head_offset = project_offset + fast * (residual + 1);
    static constexpr unsigned pointer_offset = head_offset + autonomous_head_rows * (fast + 1);
    static constexpr unsigned parameters = pointer_offset + 2 * (object_width + 1) * (fast + 1);
    static constexpr unsigned core_coefficients = 689280 + 1181184 + 1049600 + 3427456;
    static constexpr bool private_parameter(unsigned index) {
        if (index >= head_offset) return true;
        if (index >= residual_offset && index < project_offset)
            return ((index - residual_offset) % (residual * (residual_input + 1))) /
                (residual_input + 1) >= residual_shared;
        if (index >= project_offset && index < head_offset)
            return (index - project_offset) % (residual + 1) >= residual_shared &&
                   (index - project_offset) % (residual + 1) < residual;
        return false;
    }
    static constexpr unsigned private_coefficients = 2 * residual_private * (residual_input + 1) +
        fast * residual_private + autonomous_head_rows * (fast + 1) + 2 * (object_width + 1) * (fast + 1);
    static constexpr unsigned shared_coefficients = parameters - private_coefficients;
};
static_assert(AutonomousLayout::core_coefficients == 6347520);
void initialize_autonomous_weights(std::span<float> weights, std::uint32_t seed);
float autonomous_trigger_probability(std::complex<float> output);
AutonomousAction sample_autonomous_action(const AutonomousObservation &, const AutonomousOutput &,
                                         bool learning, bool choose_goal, unsigned retained_goal,
                                         std::mt19937 &, AutonomousBehavior &);
// Scalar reference is for numerical verification, not a gameplay fallback.
AutonomousOutput autonomous_reference(std::span<const float> weights, const AutonomousInput &input);
} // namespace curved::combat_ai
