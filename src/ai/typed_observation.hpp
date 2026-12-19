#pragma once
#include <array>
#include <complex>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace curved::combat_ai {
// This schema belongs to the new model only. Legacy physical observations retain
// their meanings; these receipts supply facts the old packed pairs did not carry.
inline constexpr unsigned typed_requests = 21;
inline constexpr unsigned typed_self_columns = 534, typed_object_columns = 204;
inline constexpr unsigned typed_object_count = 64;
inline constexpr unsigned typed_input_columns = typed_self_columns + typed_object_count * typed_object_columns;
inline constexpr unsigned typed_state_cells = 3 * 384, typed_state_floats = 4 * typed_state_cells + 2;
inline constexpr std::uint32_t typed_schema_version = 1;

enum class TypedFeatureKind : unsigned { Scalar, Boolean, Angle, Vector, Pool, Timer, Category, Identity, Terrain, Padding };
struct TypedFeature {
    std::string name;
    TypedFeatureKind kind = TypedFeatureKind::Scalar;
    bool real = true;
};
enum TypedTimer : unsigned {
    TypedMount, TypedWindup, TypedRecovery, TypedWeaponPhase, TypedDisable, TypedRecoil,
    TypedAbility0, TypedAbility1, TypedAbility2, TypedPrimaryCooldown, TypedSecondaryCooldown,
    TypedRuneHold, typed_timer_count
};
struct TypedInterval {
    float remaining = 0, duration = 0;
    std::uint32_t duration_known = 0, active = 0;
};
struct TypedAbility {
    // Resource kind is native Pool + 1; zero means no resource requirement.
    float cost = 0, capacity = 0, cooldown = 0, current = 0;
    std::uint32_t resource = 0, present = 0, cost_known = 0;
    std::uint32_t kind = 0;
    std::uint64_t identity = 0;
};
struct TypedSelfFacts {
    std::uint32_t valid = 0, resource = 0, water_present = 0, water_mode = 0, submerged = 0;
    float breath_capacity = 0, measurement_seconds = 0;
    std::uint32_t measurement_known = 0, requested = 0, accepted = 0;
    std::array<std::uint32_t, 24> support{};
    std::array<TypedInterval, typed_timer_count> timers{};
    std::array<TypedAbility, 4> abilities{}; // three extra abilities and the primary attack
    std::uint64_t faction = 0;
    float combat_seconds = 0, idle_seconds = 0;
    std::uint32_t in_combat = 0;
    std::uint32_t capabilities = 0;
};
struct TypedObjectFacts {
    std::uint64_t identity = 0, parent = 0;
    std::uint32_t valid = 0, actor = 0, direction_known = 0, velocity_known = 0;
    std::uint32_t state_known = 0, orientation_known = 0, fine_kind = 0, knowledge = 0;
    std::uint32_t current_goal = 0, current_focus = 0;
    float stamina_capacity = 0, windup_duration = 0, recovery_duration = 0, phase_duration = 0;
    std::uint32_t windup_known = 0, recovery_known = 0, phase_known = 0;
    float scene_seconds = 0;
    float combat_seconds = 0, idle_seconds = 0;
    std::uint32_t in_combat = 0;
    std::uint32_t capabilities = 0;
    std::int32_t variant = 0;
};
struct TypedFacts {
    TypedSelfFacts self{};
    std::array<TypedObjectFacts, typed_object_count> objects{};
};
struct AutonomousObservation;
using TypedPacket = std::array<std::complex<float>, typed_input_columns>;

float typed_compress(float value, float scale);
std::complex<float> typed_pool(float current, float capacity, float scale);
std::complex<float> typed_timer(float remaining, float duration, float scale);
std::complex<float> typed_terrain(float height, bool clear);
std::complex<float> typed_identity(std::uint64_t key, unsigned stream);
std::uint32_t typed_request_mask(const AutonomousObservation &);
void encode_typed_observation(const AutonomousObservation &, std::span<std::complex<float>>);
const std::vector<TypedFeature> &typed_feature_schema();
// Counts are exposed for schema qualification; padding must stay explicitly named.
std::array<unsigned, 2> typed_used_columns();
void typed_retain_slots(std::span<std::uint64_t>,std::span<const std::uint64_t> admitted);
unsigned typed_bind_slot(std::span<std::uint64_t>,std::uint64_t identity);
} // namespace curved::combat_ai
