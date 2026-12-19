#pragma once
#include "core/ability_slot.hpp"
#include "core/combat_effect.hpp"
#include "core/ground_effect.hpp"
#include "ai/combat_perception.hpp"
#include "math/hyperbolic.hpp"
#include <array>
#include <span>

namespace curved::combat_ai {
inline constexpr unsigned contacts_per_side = 10, contact_count = 2 * contacts_per_side;
inline constexpr unsigned neutral_contacts = 5, observed_contact_count = contact_count + neutral_contacts;
inline constexpr unsigned neutral_group = 2;
inline constexpr std::array contact_group_size{contacts_per_side, contacts_per_side, neutral_contacts};
inline constexpr unsigned classes = 7;
inline constexpr unsigned contact_life = 180;
inline constexpr unsigned observed_effects_per_side = 10;
inline constexpr unsigned observed_ground_effects = 4;
enum class SenseKind : unsigned { None, Effects, Cover, Floor, Route, View, Count };
enum class TerrainTarget : unsigned { Waypoint, Objective, Contact, Ahead, Left, Right, Below, Above, Count };
enum class TerrainReply : unsigned { None, Ready, NoSupport, Pending, Unreachable, Busy, OutOfRange, Stale, Count };
inline constexpr unsigned terrain_targets = static_cast<unsigned>(TerrainTarget::Count);
inline constexpr unsigned terrain_kinds = static_cast<unsigned>(SenseKind::Count) - static_cast<unsigned>(SenseKind::Floor);
inline constexpr unsigned path_samples = 5, path_points = path_samples + 2;
constexpr bool terrain_sense(SenseKind kind) { return kind >= SenseKind::Floor && kind < SenseKind::Count; }
struct SenseRequest {
    SenseKind kind = SenseKind::None;
    std::uint64_t target = 0;
    TerrainTarget slot = TerrainTarget::Waypoint;
    h3::Vec point{}, view_from{};
    std::uint64_t geometry_revision = 0;
};
// The two exact fractions retain every bit. A permutation spreads out nearby IDs.
constexpr std::array<float, 2> effect_identity(CombatEffectId id) {
    const std::uint32_t value = id * 0x9e3779b1U;
    return {static_cast<float>(value & 0xffffU) / 65536.f, static_cast<float>(value >> 16) / 65536.f};
}

enum EffectFeature : unsigned {
    EffectIdLow, EffectIdHigh, EffectDuration, EffectStacks, EffectData0, EffectData1, EffectFeatures
};

enum GroundEffectFeature : unsigned {
    GroundId0, GroundType = GroundId0 + 4, GroundFaction, GroundRelation, GroundRight, GroundUp, GroundForward,
    GroundArmDelay, GroundRemaining, GroundTriggerRadius, GroundEffectRadius, GroundDamage, GroundEffectFeatures
};

constexpr float ground_type_value(GroundEffectType type) { return static_cast<unsigned>(type) / 32.f; }

// Preserve all 64 bits, with successive instances spread across the input range.
inline constexpr std::uint64_t ground_id_multiplier = 0x9e3779b97f4a7c15ULL;
constexpr std::array<float, 4> ground_effect_identity(GroundEffectId id) {
    const auto bits = id * ground_id_multiplier;
    std::array<float, 4> parts{};
    for (unsigned i = 0; i < parts.size(); ++i)
        parts[i] = static_cast<float>((bits >> (16 * i)) & 0xffffU) / 65536.f;
    return parts;
}

constexpr GroundEffectId ground_effect_id(std::span<const float, 4> parts) {
    constexpr std::uint64_t inverse = 0xf1de83e19937733dULL;
    static_assert(inverse * ground_id_multiplier == 1);
    std::uint64_t bits = 0;
    for (unsigned i = 0; i < parts.size(); ++i)
        bits |= static_cast<std::uint64_t>(parts[i] * 65536.f) << (16 * i);
    return bits * inverse;
}

// The first 64 scalars describe the bot and its immediate engagement.
enum Feature : unsigned {
    AbilityResourceFraction = 1,
    TargetRange = 27, TargetBearingSin = 29, TargetBearingCos, TargetVelocityRight = 32, TargetVelocityForward,
    EnemyFacing = 41,
    Health = 64, MaxHealth, AbilityResource, AbilityResourceCapacity, Stamina, MaxStamina,
    AimPitch, AimYawError, AimPitchError, AimHit, AimRight, AimUp, AimForward, AimRange, AimFooting, AimFits,
    StepLeft, StepRight, StepBack, StepForward, ProjectileThreat, ProjectileRight, ProjectileUp,
    ProjectileForward, ProjectileTime, ProjectileMiss,
    ObjectiveRight, ObjectiveUp, ObjectiveForward, ObjectiveRange, ObjectiveHold, ObjectiveAssault,
    ObjectiveEscort, ObjectiveCarry, ObjectiveRecover, ObjectiveContested, ObjectiveDeadline,
    ChannelRight, ChannelUp, ChannelForward, ChannelRemaining, HasChanneler,
    Rotation, DestinationRight, DestinationUp, DestinationForward, TravelTime, DestinationDeadline,
    ReportAge, ReportCount, LocalReserve, Responders, DestinationCoverage, DestinationContested,
    LocalHealers, DestinationOwned, FriendlyContacts, HostileContacts, AimAlignedAlly, AimAlignedHostile,
    AimAlignedShield, AimAlignedDistance, HasObjectiveFlag, GoalOwned, GoalEnemyOwned, GoalUnclaimed,
    CloseToWinning, EnemyCloseToWinning, EnemyFacingSide,
    CoverHere, CoverLeft, CoverRight, CoverBack, CoverForward, StepRise,
    AbilityCooldown = StepRise + 4, AbilityManaCost = AbilityCooldown + extra_ability_slots,
    AbilityReach = AbilityManaCost + extra_ability_slots,
    ArrowShieldHit = AbilityReach + extra_ability_slots, AbsorptionShield, HealingAbsorb, PatientHealingAbsorb,
    OwnFaction, SenseStatus, SenseEffects, SenseCover, SenseAge, SenseId0,
    SenseRight = SenseId0 + 4, SenseUp, SenseForward, SenseHere,
    SenseReplySlot = SenseHere + 5, SenseFaction, RuneHoldRemaining, FirstGroundEffect,
    TargetYawError = FirstGroundEffect + observed_ground_effects * GroundEffectFeatures,
    TargetPitchError, ScalarFeatures
};

constexpr unsigned ground_effect_offset(unsigned row) { return FirstGroundEffect + row * GroundEffectFeatures; }

enum ContactFeature : unsigned {
    Present, Visible, EverSeen, SightingAge, TrackAge, CurrentTarget,
    Right, Up, Forward, Range, VelocityRight, VelocityUp, VelocityForward,
    HealthFraction, CurrentHealth, HealthCapacity, CurrentResource, ResourceCapacity, CurrentStamina, StaminaCapacity,
    GuardRaised, Windup, Recovery, Airborne, Warded, Aegis,
    Human, FieldBot, Npc, FirstClass, UnknownClass = FirstClass + classes,
    Melee, Ranged, Shield, Healer, Siege, Stealth, Mechanical, Reach, Radius, ArmorFactor, Facing,
    JudgmentCaster, RuneCaster, Warder, Drawing, TimeInAction, Reacquisitions,
    PreviousRight, PreviousUp, PreviousForward, PreviousSightingAge, ObservedDamage, ObservedMovement,
    FacingSide, Summoned, ContactCombat, KnownDead, Relation, ContactId0,
    ContactMounted = ContactId0 + 4, ContactMountCasting, ContactFeatures
};
inline constexpr unsigned pre_mount_contact_features = ContactMounted;
inline constexpr unsigned legacy_contact_features = static_cast<unsigned>(ContactCombat) + 1;
inline constexpr unsigned scalar_features = ScalarFeatures, contact_features = ContactFeatures;
inline constexpr unsigned PositiveEffects = scalar_features + contact_count * contact_features;
inline constexpr unsigned NegativeEffects = PositiveEffects + observed_effects_per_side * EffectFeatures;
inline constexpr unsigned SensePositiveEffects = NegativeEffects + observed_effects_per_side * EffectFeatures;
inline constexpr unsigned SenseNegativeEffects = SensePositiveEffects + observed_effects_per_side * EffectFeatures;
inline constexpr unsigned LifeSeed = SenseNegativeEffects + observed_effects_per_side * EffectFeatures;
inline constexpr unsigned LifeSeedImaginary = LifeSeed + 1;
inline constexpr unsigned SenseReplyGroup = LifeSeedImaginary + 1;
inline constexpr unsigned NeutralContacts = SenseReplyGroup + 1;
enum TimingFeature : unsigned {
    OwnWindupLeft = NeutralContacts + neutral_contacts * contact_features, OwnRecoveryLeft,
    OwnGuardBreakLeft, EnemyGuardBreakLeft, OwnRecoilLeft, EnemyRecoilLeft, OwnDisableLeft, EnemyDisableLeft,
    OwnCombat
};
enum SteeringFeature : unsigned {
    SteeringYawError = OwnCombat + 1, SteeringPitchError, SteeringYawMotion, SteeringPitchMotion,
    SteeringTurnBudget
};
enum TerrainPointFeature : unsigned { PointPresent, PointRight, PointForward, PointUp, PointFeatures };
enum TerrainFeature : unsigned {
    MapX = SteeringTurnBudget + 1, MapY, MapZ, MapYawSin, MapYawCos,
    CurvatureXY, CurvatureXZ, CurvatureYZ, MapClosedGround, MapId0,
    ModeId0 = MapId0 + 4, ArenaContext = ModeId0 + 4, ArenaLives, ArenaTimeLeft,
    ActiveWaypoint, ActiveTurnDistance = ActiveWaypoint + PointFeatures, ActiveFloorDistance,
    CanProbeTerrain, CanProbeRoute, CanProbeView, TerrainTargets,
    TerrainResultKind = TerrainTargets + terrain_targets * PointFeatures, TerrainResultStatus, TerrainResultAge,
    TerrainResultPoint, TerrainResultBelow = TerrainResultPoint + PointFeatures, TerrainResultAbove,
    TerrainResultHasBelow, TerrainResultHasAbove, TerrainResultDirect,
    TerrainResultVisible, TerrainResultCover, TerrainResultLength, TerrainResultTravelTime,
    TerrainPath, TerrainFeatures = TerrainPath + path_points * PointFeatures,
    TargetYawCos = TerrainFeatures, TargetYawSin, LookYawCos, LookYawSin,
    SearchNearReal, SearchNearImaginary, SearchFarReal, SearchFarImaginary,
    SearchDirectionReal, SearchDirectionImaginary, SearchMinHeight, SearchMaxHeight,
    SearchAge, SearchDue, SearchOccupancy, SearchFound = SearchOccupancy + 3,
    SearchAdmitted = SearchFound + 3, SearchDeferred = SearchAdmitted + 3,
    OwnMounted = SearchDeferred + 3, OwnMountCasting, OwnMountRemaining, OwnMountAvailable,
    OwnWaterReal, OwnWaterImaginary,
    SearchFriendlyCount, SearchHostileCount, SearchNeutralCount, ObservationFeatures
};
constexpr unsigned terrain_target_offset(unsigned slot) { return TerrainTargets + slot * PointFeatures; }
constexpr unsigned terrain_path_offset(unsigned slot) { return TerrainPath + slot * PointFeatures; }
inline constexpr unsigned terrain_input_columns = (TerrainFeatures - MapX + 1) / 2;
inline constexpr unsigned circular_features = 4;
inline constexpr unsigned search_context_features = OwnWaterReal - SearchNearReal;
inline constexpr unsigned mount_context_features = OwnWaterReal - OwnMounted;
inline constexpr unsigned search_count_features = 3;
inline constexpr float search_count_scale = 384.f;
inline constexpr unsigned features = ObservationFeatures;
using Observation = std::array<float, features>;
constexpr unsigned contact_offset(unsigned index) {
    return index < contact_count ? scalar_features + index * contact_features
                                 : NeutralContacts + (index - contact_count) * contact_features;
}
constexpr unsigned contact_group(unsigned index) {
    return index < contacts_per_side ? 0 : index < contact_count ? 1 : neutral_group;
}
} // namespace curved::combat_ai
