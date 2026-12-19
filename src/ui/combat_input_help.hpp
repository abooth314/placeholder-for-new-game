#pragma once
#include "ai/combat_observation.hpp"
#include <string>
#include <string_view>

namespace curved::bot_ui {
inline std::string_view scalar_info(unsigned field) {
    using namespace combat_ai;
    constexpr std::array self{
        "Current health / effective maximum health. Zero means no health remains.",
        "Current class ability resource / its effective capacity: Mana, Rage, Focus or Energy as configured.",
        "Current stamina / effective maximum stamina.", "Morale divided by 1.25, bounded to the observation range.",
        "Native movement speed divided by 8 m/s.", "Signed rightward tangent velocity divided by 8 m/s.",
        "Signed forward tangent velocity divided by 8 m/s.", "Normal vertical velocity divided by 10 m/s; positive is rising.",
        "Seconds until the primary attack cooldown ends, divided by 3.", "Seconds spent in the current native weapon phase, divided by 1.",
        "Seconds until Secondary is ready, divided by 4.", "Remaining native stagger or Sap disable time, divided by 1 second.",
        "Native shield raise fraction; zero is lowered and one fully raised.", "One while the actor lacks ground support and is airborne.",
        "One while native sprinting is active.", "One while the native Sneak stance is active.",
        "One when native Vanish is ready for use.", "Remaining Vanish cover ticks divided by 30.",
        "Remaining active Ward health divided by 60; zero when no Ward is active.",
        "Remaining active Aegis health divided by 60; zero when no Aegis is active.",
        "One-hot native weapon state: idle.", "One-hot native weapon state: melee blade action.",
        "One-hot native weapon state: drawing a bow.", "One-hot native weapon state: loading a siege weapon.",
        "One-hot native weapon state: charging magic.", "One-hot native weapon state: recovering from an action.",
        "One when a current eligible enemy supplied the engagement observations; zero means no current enemy.",
        "Current enemy distance divided by 60 m without saturation. Values above one distinguish distant targets. Check Enemy detected before interpreting an empty engagement.",
        "Signed enemy distance beyond native primary reach, divided by max(2 m, reach) and bounded to [-1, 1].",
        "Sine of the enemy bearing in the actor's tangent frame; rightward is positive.",
        "Cosine of the enemy bearing in the actor's tangent frame; forward is positive.",
        "Enemy height relative to this actor, divided by 6 m and bounded to [-1, 1].",
        "Enemy rightward tangent velocity transported to this actor's frame, divided by 8 m/s and bounded to [-1, 1].",
        "Enemy forward tangent velocity transported to this actor's frame, divided by 8 m/s and bounded to [-1, 1].",
        "Enemy current health / effective maximum health from the current engagement observation.",
        "Enemy native shield raise fraction.", "Enemy blade wind-up time remaining, on the native attack-timing scale.",
        "Enemy weapon recovery time remaining, on the native recovery scale.", "Elapsed time in the enemy's current native weapon phase.",
        "One when the observed current enemy is airborne.", "Remaining native finisher opportunity, on its observation time scale.",
        "Enemy facing cosine toward the bot: +1 faces it and -1 faces away.", "One when the current enemy lies inside the attack's native minimum range.",
        "One when the current enemy has native melee capability.", "One when an eligible healing patient supplied the following patient fields.",
        "Healing patient's current health / effective maximum health.", "Healing patient distance on the native patient-distance scale.",
        "Remaining observed Ward on the healing patient.", "One when a native Ward opportunity is available.",
        "One when an eligible enemy keep supplied the keep fields.", "Enemy keep health fraction.",
        "Enemy keep distance divided by 60 m, bounded to one.", "One while the native recent-hit indication remains active.",
        "One when native route or local movement is currently active.", "One when the latest native movement attempt was blocked.",
        "One while an accepted native movement step is in progress.", "One when the primary action passes its current native readiness checks.",
        "One when native sprint admission has enough stamina, or sprinting is already active.",
        "One when the primary action's configured resource cost can be paid.",
        "Native primary attack reach divided by 60 m and bounded to one.",
        "Native primary minimum range divided by 16 m and bounded to one.",
        "Observed local squad strength ratio divided by two and bounded to one.",
        "Previous executed combat intent encoded as a fraction of the intent count. Mount has a dedicated -0.5 marker.",
        "Count of nearby Aegis allies or eligible siege targets, using the existing tactical observation scale."};
    static_assert(self.size() == Health);
    if (field < self.size()) return self[field];
    if (field >= Health && field < AimPitch)
        return "Logarithmically scaled current or effective maximum actor pool: log(1 + points) / log(1 + maximum supported pool).";
    switch (field) {
    case AimPitch: return "Native facing pitch divided by 1.45 radians. Positive looks upward.";
    case AimYawError: return "The legacy held-look yaw scalar encoder column is zero. Current look yaw enters through its circular observation.";
    case AimPitchError: return "Held-look requested pitch minus native facing pitch, divided by 1.45 radians.";
    case AimHit: return "One when the native rune first-solid trace hit a surface. Zero means the placement hit fields are unavailable.";
    case AimRight: return "Rune trace hit's rightward offset in the bot's tangent frame, divided by native rune range.";
    case AimUp: return "Rune trace hit's upward tangent offset, divided by native rune range.";
    case AimForward: return "Rune trace hit's forward tangent offset, divided by native rune range. Duel/Gated pair it with the rightward offset.";
    case AimRange: return "Native distance from the actor to the rune trace hit divided by native rune range.";
    case AimFooting: return "One when the native rune preview found valid supported footing at its hit.";
    case AimFits: return "One when the complete rune footprint passes native placement checks at the preview hit.";
    case ProjectileThreat: return "One when a native hostile projectile forecast supplied the following approach fields.";
    case ProjectileRight: return "Threatening projectile forecast point's rightward tangent offset divided by 24 m.";
    case ProjectileUp: return "Threatening projectile forecast point's upward tangent offset divided by 24 m.";
    case ProjectileForward: return "Threatening projectile forecast point's forward tangent offset divided by 24 m. Duel/Gated pair it with the rightward offset.";
    case ProjectileTime: return "Predicted time until the projectile's closest approach divided by 0.85 seconds.";
    case ProjectileMiss: return "Predicted native projectile miss distance divided by 2 m.";
    case ObjectiveRange: return "Native distance to the assigned objective divided by 90 m, bounded to one. The duty flags mark an available assignment.";
    case ObjectiveContested: return "One when the native match driver reports the assigned objective under contest or attack.";
    case ObjectiveDeadline: return "Seconds remaining before the objective's native deadline divided by 60. Zero means no future deadline is supplied.";
    case ChannelRemaining: return "Seconds remaining in the allied objective interaction divided by eight. Interpret with Allied channeler present.";
    case HasChanneler: return "One when the objective has an allied actor currently channeling its native interaction.";
    case Rotation: return "One when the native team planner offers an alternative objective assignment. The destination and report fields describe that offer.";
    case TravelTime: return "Estimated native travel time to the offered destination divided by 90 seconds, bounded to one.";
    case DestinationDeadline: return "Offered destination's remaining deadline divided by 90 seconds, bounded to the observation range.";
    case ReportAge: return "Age of the team report for this offered destination divided by 24 seconds, bounded to one.";
    case ReportCount: return "Observed actor count in the destination report divided by ten, bounded to one.";
    case LocalReserve: return "Native planner's local reserve estimate divided by ten, bounded to one.";
    case Responders: return "Allies already responding to the offered assignment divided by ten, bounded to one.";
    case DestinationCoverage: return "Native planner's estimate of destination defenders divided by ten, bounded to one.";
    case DestinationContested: return "One when the native planner reports the offered destination under contest or attack.";
    case LocalHealers: return "Native planner's estimate of nearby allied healers divided by four, bounded to one.";
    case DestinationOwned: return "One when the offered destination is currently owned by this actor's faction.";
    case AimAlignedAlly: return "One when the nearest visible non-neutral contact inside the native aim cone is currently friendly. Current diplomacy determines the flag, independent of its retained slot group.";
    case AimAlignedHostile: return "One when the nearest visible non-neutral contact inside the native aim cone is currently hostile. The cone uses its confirmed native position, including beyond 45 m.";
    case AimAlignedShield: return "Native shield-raise fraction of the nearest visible ally or enemy within the aim cone; zero when no such contact is present.";
    case AimAlignedDistance: return "Native distance to the nearest visible ally or enemy in the aim cone divided by 60 m, without saturation. Check the ally/enemy alignment flags for availability.";
    default: break;
    }
    if (field >= StepLeft && field <= StepForward)
        return "One when the native collision, support and movement checks allow this local step.";
    if (field >= ProjectileThreat && field <= ProjectileMiss)
        return "Nearest threatening native projectile forecast. Position is in the bot's tangent frame; timing and miss distance describe predicted closest approach. Incoming projectile marks availability.";
    if (field >= ObjectiveRight && field <= ObjectiveForward)
        return "Assigned objective's signed tangent-frame offset divided by 60 m, bounded to [-1, 1]. The duty flags mark an available assignment.";
    if (field >= ObjectiveHold && field <= ObjectiveRecover)
        return "One-hot native objective duty identified by this row: hold, assault, escort, carry or recover. All duty flags are zero when no assignment is available.";
    if (field >= ChannelRight && field <= ChannelForward)
        return "Allied objective channeler's signed tangent-frame offset divided by 30 m, bounded to [-1, 1]. Allied channeler present marks availability.";
    if (field >= DestinationRight && field <= DestinationForward)
        return "Offered destination's signed tangent-frame offset divided by 400 m, bounded to [-1, 1]. Rotation offered marks availability.";
    if (field == FriendlyContacts || field == HostileContacts)
        return "Currently refreshed retained contacts divided by ten. This is limited by contact slots; separate search-area actor counts include confirmed actors beyond those slots.";
    if (field >= HasObjectiveFlag && field <= EnemyCloseToWinning)
        return "Native match-driver ownership or score context. Ownership flags describe the assigned goal; progress values compare each side with its victory condition.";
    if (field >= StepRise && field < AbilityCooldown)
        return "Signed native floor rise for the corresponding left, right, back or forward step divided by 1.25 m, bounded to [-1, 1].";
    if (field == SenseEffects) return "One when the inspection reply contains the requested buffs and debuffs for its actor ID.";
    if (field == SenseCover) return "One when the inspection reply contains native cover/walkability probes for its actor ID.";
    if (field == SenseAge) return "Age of the saved inspection reply in ticks divided by 180, bounded to the observation range.";
    if (field >= SenseRight && field <= SenseForward)
        return "Saved inspected-actor position relative to the bot in its tangent frame, divided by 45 m and bounded to [-1, 1]. The reply status marks whether it is current or remembered.";
    return "Scalar observation from the saved native decision. Its label identifies the reported quantity; no learned activation or probability is implied.";
}

inline std::string_view contact_info(unsigned field) {
    using namespace combat_ai;
    switch (field) {
    case Present: return "One when a lifetime actor ID occupies this retained contact slot; empty rows are zero padded.";
    case Visible: return "One only when this contact received a successful current observation. Hidden enemy and neutral records retain their last observed data.";
    case EverSeen: return "One after this contact has had a successful sighting; zero for an unused or never-observed record.";
    case SightingAge: return "Ticks since the last successful sighting divided by 180 plus those elapsed ticks. It approaches one as the memory gets older.";
    case TrackAge: return "Ticks since this lifetime actor was admitted divided by 900, bounded to one.";
    case CurrentTarget: return "One when this retained actor ID was the current target used by the saved decision.";
    case HealthFraction: return "Last observed current health / effective maximum health. Hidden actors do not receive fresh pool values.";
    case GuardRaised: return "Last observed native shield raise fraction: zero lowered, one fully raised.";
    case Windup: return "Remaining observed blade wind-up seconds divided by 0.65.";
    case Recovery: return "Remaining observed weapon-recovery seconds divided by 0.7.";
    case Airborne: return "One when the actor was airborne at its last successful observation.";
    case Warded: return "Last observed active Ward health divided by 60.";
    case Aegis: return "Last observed active Aegis health divided by 60.";
    case Human: return "One when the observed actor is controlled by a human player.";
    case FieldBot: return "One when the observed actor is an AI-controlled field combatant.";
    case Npc: return "One when the actor is neither a human-controlled character nor an AI field combatant.";
    case Melee: return "One when the observed definition exposes native melee capability.";
    case Ranged: return "One when the observed primary action fires a projectile or has hostile spell damage.";
    case Shield: return "One when the observed definition exposes a physical shield.";
    case Healer: return "One when the observed definition exposes native healing capability.";
    case Siege: return "One when the observed definition exposes native siege capability.";
    case Stealth: return "One when the observed definition exposes native Sneak capability.";
    case Mechanical: return "One when the observed actor definition is mechanical.";
    case Radius: return "Observed native body radius divided by two metres.";
    case ArmorFactor: return "Native damage factor of this bot's primary damage type against the observed armor, divided by two.";
    case JudgmentCaster: return "One when the observed definition can cast native Judgment.";
    case RuneCaster: return "One when the observed definition can prepare a native ground rune.";
    case Warder: return "One when the observed definition and attack can create a native Ward.";
    case Drawing: return "Observed seconds until a draw, load or charge is fully prepared, divided by one second.";
    case TimeInAction: return "Elapsed seconds in the observed actor's native weapon phase, bounded by one second.";
    case Reacquisitions: return "Successful reacquisitions after a sight gap, capped at eight and divided by eight.";
    case PreviousSightingAge: return "Age of the previous successful sighting in ticks divided by 180.";
    case ObservedDamage: return "Health-fraction loss between the previous two successful observations. Healing can make it negative.";
    case ObservedMovement: return "Native distance traveled between the previous two successful observations, divided by twelve metres.";
    default: return "Last successfully observed contact feature. Hidden contacts keep their saved value; this row is not live information through obstructions.";
    }
}

inline std::pair<std::string, std::string> terrain_info(unsigned field) {
    using namespace combat_ai;
    const auto point = [&](unsigned first, std::string name) -> std::pair<std::string, std::string> {
        constexpr std::array axes{"present", "right", "forward", "height"};
        const auto component = (field - first) % PointFeatures;
        return {name + " " + axes[component], component == PointPresent ?
            "One when this native point is available; zero means its remaining coordinates are padding." :
            "Native point relative to the actor: right/forward use x / (16 m + |x|); normal height uses x / (4 m + |x|). This is not a screen-space coordinate."};
    };
    if (field >= TerrainTargets && field < TerrainResultKind) {
        constexpr std::array targets{"Waypoint", "Objective", "Contact", "Ahead", "Left", "Right", "Below", "Above"};
        return point(TerrainTargets, std::string("Probe ") + targets[(field - TerrainTargets) / PointFeatures]);
    }
    if (field >= TerrainPath && field < TerrainFeatures) {
        const auto index = (field - TerrainPath) / PointFeatures;
        return point(TerrainPath, index < path_samples ? "Route sample " + std::to_string(index + 1) :
                     index == path_samples ? "Next route turn" : "Route floor change");
    }
    if (field >= ActiveWaypoint && field < ActiveTurnDistance) return point(ActiveWaypoint, "Active waypoint");
    if (field >= TerrainResultPoint && field < TerrainResultBelow) return point(TerrainResultPoint, "Reply point");
    if (field >= MapId0 && field < ArenaContext)
        return {std::string(field < ModeId0 ? "Map ID part " : "Mode ID part ") +
                    std::to_string(field < ModeId0 ? field - MapId0 + 1 : field - ModeId0 + 1),
                "One exact unsigned 16-bit portion of the stable map or mode identity, divided by 65536. Adjacent parts can share a complex input."};
    switch (field) {
    case MapX: return {"Map X", "Intrinsic map-chart X, encoded x / (64 m + |x|). Native geometry owns physical movement."};
    case MapY: return {"Map Y", "Intrinsic map-chart Y, encoded y / (64 m + |y|). This is not a screen coordinate."};
    case MapZ: return {"Map height", "Native normal height encoded z / (32 m + |z|)."};
    case MapYawSin: return {"Map heading sine", "Sine of native body yaw in the map frame. This remains one component of the model's existing terrain-input packing."};
    case MapYawCos: return {"Map heading cosine", "Cosine of native body yaw in the map frame. This remains one component of the model's existing terrain-input packing."};
    case CurvatureXY: return {"Curvature XY", "Signed native plane curvature encoded k / (1/2304 + |k|). Negative hyperbolic, zero flat, positive spherical."};
    case CurvatureXZ: return {"Curvature XZ", "Signed native plane curvature encoded k / (1/2304 + |k|)."};
    case CurvatureYZ: return {"Curvature YZ", "Signed native plane curvature encoded k / (1/2304 + |k|)."};
    case MapClosedGround: return {"Closed ground", "One when the authored map uses a closed ground surface."};
    case ArenaContext: return {"Arena context", "One when native Arena rules supply the following life/time context."};
    case ArenaLives: return {"Arena lives", "Lives remaining encoded n / (4 + n); -1 denotes unlimited lives."};
    case ArenaTimeLeft: return {"Arena time", "Seconds remaining encoded t / (60 + t); -1 denotes unlimited time."};
    case ActiveTurnDistance: return {"Waypoint turn distance", "Native route distance to the next turn encoded d / (16 m + d)."};
    case ActiveFloorDistance: return {"Waypoint floor-change distance", "Native route distance to a support/grade change encoded d / (16 m + d)."};
    case CanProbeTerrain: return {"Can probe floor", "One when a native Floor inspection request is available."};
    case CanProbeRoute: return {"Can probe route", "One when a native Route inspection is available; airborne actors or actors in a movement step cannot start this probe."};
    case CanProbeView: return {"Can probe view", "One when the actor has an available native view origin for a View request."};
    case TerrainResultKind: return {"Reply kind", "Native reply kind: 1 Floor, 2 Route, 3 View; zero means no reply."};
    case TerrainResultStatus: return {"Reply status", "Native TerrainReply enum divided by its enum count. Distinguishes ready, pending, unreachable, busy, out-of-range and stale results."};
    case TerrainResultAge: return {"Reply age", "Seconds since the native reply encoded t / (1 second + t). This is saved with the model decision."};
    case TerrainResultBelow: return {"Reply floor below", "Normal height of the native support below, encoded z / (32 m + |z|). Interpret only with the below-available flag."};
    case TerrainResultAbove: return {"Reply floor above", "Normal height of the next native support above, encoded z / (32 m + |z|). Interpret only with the above-available flag."};
    case TerrainResultHasBelow: return {"Floor below available", "One when the reply contains a native support below its query point."};
    case TerrainResultHasAbove: return {"Floor above available", "One when the reply contains a native support above its query point."};
    case TerrainResultDirect: return {"Direct walk result", "+1 means direct native walking is clear; -1 blocked; zero means no direct-walk answer was supplied."};
    case TerrainResultVisible: return {"View result", "+1 means native sight is clear; -1 blocked; zero means no sight answer was supplied."};
    case TerrainResultCover: return {"View cover", "Native cover result for the View reply. Reply kind and status indicate whether this measurement is available."};
    case TerrainResultLength: return {"Route length", "Native supported route length encoded d / (32 m + d). It is not ambient straight-line distance."};
    case TerrainResultTravelTime: return {"Route travel time", "Native route travel-time estimate encoded t / (20 seconds + t)."};
    default: return {"Reserved terrain input", "Unused padding in the existing terrain encoder layout. Zero carries no measurement."};
    }
}
} // namespace curved::bot_ui
