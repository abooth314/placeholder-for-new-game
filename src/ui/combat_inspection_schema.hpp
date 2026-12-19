#pragma once
#include "ui/combat_input_help.hpp"
#include <array>
namespace curved::combat_inspection {
using namespace combat_ai;
constexpr std::array terrain_request_names{"Floor", "Route", "View"};
constexpr std::array terrain_target_names{"Next waypoint", "Objective", "Contact", "Ahead", "Left", "Right",
                                          "Lower floor", "Upper floor"};
constexpr std::array terrain_reply_names{"None", "Ready", "No support", "Pending", "Unreachable", "Busy",
                                         "Out of range", "Stale"};
static_assert(terrain_request_names.size() == terrain_kinds && terrain_target_names.size() == terrain_targets &&
              terrain_reply_names.size() == static_cast<unsigned>(TerrainReply::Count));

inline unsigned terrain_kind_index(SenseKind kind) {
    return static_cast<unsigned>(kind) - static_cast<unsigned>(SenseKind::Floor);
}

constexpr const char *scalar_labels[]{
    "Health fraction", "Ability resource fraction", "Stamina fraction", "Morale", "Movement speed", "Rightward speed",
    "Forward speed", "Vertical speed", "Primary cooldown", "Time in weapon action", "Secondary cooldown",
    "Stagger time left", "Guard raised", "Airborne", "Sprinting", "Sneaking", "Vanish ready", "Vanish cover left",
    "Ward remaining", "Aegis remaining", "Weapon idle", "Blade action", "Drawing bow", "Loading siege weapon",
    "Charging magic", "Weapon recovering",
    "Enemy detected", "Enemy distance", "Enemy distance beyond reach", "Enemy bearing sine", "Enemy bearing cosine",
    "Enemy vertical offset", "Enemy rightward speed", "Enemy forward speed", "Enemy health fraction", "Enemy guard raised",
    "Enemy blade time left", "Enemy recovery left", "Enemy time in action", "Enemy airborne", "Finisher time left",
    "Enemy facing toward bot", "Enemy inside minimum range", "Enemy has melee", "Healing target detected",
    "Patient health fraction", "Patient distance", "Patient Ward left", "Ward candidate available", "Enemy keep detected",
    "Enemy keep health fraction", "Enemy keep distance", "Recently hurt", "Moving", "Movement blocked", "Step in progress",
    "Primary ready", "Stamina sufficient", "Mana sufficient", "Primary reach", "Primary minimum range",
    "Squad strength ratio", "Previous intent", "Aegis allies / siege targets",
    "Current health", "Maximum health", "Current ability resource", "Maximum ability resource", "Current stamina", "Maximum stamina",
    "Aim pitch", "Aim yaw error", "Aim pitch error", "Aim ray hit", "Aim hit right", "Aim hit up", "Aim hit forward",
    "Aim hit distance", "Aim point has footing", "Rune fits",
    "Can step left", "Can step right", "Can step back", "Can step forward", "Incoming projectile", "Projectile right",
    "Projectile up", "Projectile forward", "Projectile time to approach", "Projectile predicted miss distance",
    "Objective right", "Objective up", "Objective forward", "Objective distance", "Duty: hold", "Duty: assault",
    "Duty: escort", "Duty: carry", "Duty: recover", "Objective contested", "Objective time left", "Channeler right",
    "Channeler up", "Channeler forward", "Channel time left", "Allied channeler present",
    "Rotation offered", "Destination right", "Destination up", "Destination forward", "Travel time", "Destination time left",
    "Report age", "Report count", "Local reserve", "Responders", "Destination defenders", "Destination contested",
    "Local healers", "Destination owned", "Friendly contacts", "Visible hostile contacts", "Ally in aim cone", "Enemy in aim cone",
    "Aligned contact guard raise", "Distance to aligned contact", "Objective has ownership", "Objective held by us", "Objective held by enemy",
    "Objective unclaimed", "Our progress toward victory", "Enemy progress toward victory", "Enemy facing side",
    "Cover here", "Cover left", "Cover right", "Cover behind", "Cover ahead", "Step left rise", "Step right rise",
    "Step back rise", "Step forward rise", "RB cooldown", "LB cooldown", "RB+LB cooldown", "RB resource cost", "LB resource cost",
    "RB+LB resource cost", "RB reach", "LB reach", "RB+LB reach", "Recent arrow on shield", "Damage absorption",
    "Healing absorption", "Patient healing absorption", "Own faction", "Reply status", "Effects reply", "Cover reply",
    "Reply age", "Actor ID bits 0-15", "Actor ID bits 16-31", "Actor ID bits 32-47", "Actor ID bits 48-63",
    "Reply contact right", "Reply contact up", "Reply contact forward", "Queried cover here", "Queried cover left",
    "Queried cover right", "Queried cover behind", "Queried cover ahead", "Reply contact slot", "Reply faction"};
static_assert(std::size(scalar_labels) == RuneHoldRemaining);

constexpr const char *contact_labels[]{
    "Present", "Visible", "Seen before", "Time since sighting", "Time tracked", "Current target", "Right offset",
    "Up offset", "Forward offset", "Distance", "Rightward speed", "Vertical speed", "Forward speed", "Health fraction",
    "Current health", "Maximum health", "Current ability resource", "Maximum ability resource", "Current stamina", "Maximum stamina",
    "Guard raised", "Blade wind-up left", "Recovery left", "Airborne", "Ward remaining", "Aegis remaining",
    "Human controlled", "Field bot", "NPC", "Class 0", "Class 1", "Class 2", "Class 3", "Class 4", "Class 5", "Class 6",
    "Unrecognized class", "Has melee", "Primary can fire a projectile", "Has shield", "Can heal", "Siege", "Has stealth", "Mechanical",
    "Weapon reach", "Body radius", "Armor damage factor", "Facing toward bot", "Can cast Judgment", "Can place rune",
    "Can cast Ward", "Time until prepared", "Time in action", "Reacquisitions", "Previous right offset", "Previous up offset",
    "Previous forward offset", "Time since previous sighting", "Observed health lost", "Observed movement", "Facing side", "Summoned",
    "Combat duration", "Known dead", "Relationship", "Actor ID bits 0-15", "Actor ID bits 16-31",
    "Actor ID bits 32-47", "Actor ID bits 48-63", "Mounted", "Mounting"};
static_assert(std::size(contact_labels) == contact_features);
constexpr auto combat_duration_help =
    "Outside combat, counts down from 0 toward -1. In combat, starts at 0.1 and approaches 1.";

constexpr const char *action_help[]{
    "Continue the assigned native route.", "Hold position for this decision.", "Use the class's primary attack or begin a weapon wind-up.",
    "Move toward the enemy.", "Take a short step left.", "Take a short step right.", "Take a short step back.",
    "Jump from valid footing.", "Close distance with a sprint.", "Raise or hold the physical shield.",
    "Use a quick attack or release early where supported.", "Use the class's healing action.", "Cast a damage-absorbing Ward.",
    "Begin holding the rune preview. Adjust aim, then choose Release to place it.", "Enter or leave Sneak.", "Activate Vanish when available.",
    "Use a siege attack against a structure.", "Step into a thrust attack.", "Turn aim left.", "Turn aim right.",
    "Raise aim.", "Lower aim.", "Fine-adjust aim left.", "Fine-adjust aim right.", "Fine-adjust aim up.",
    "Fine-adjust aim down.", "Release the held weapon or ground ability.", "Use the class's Secondary ability.",
    "Volunteer for the offered objective assignment.", "Use the configured RB ability.", "Use the configured LB ability.",
    "Use the configured combined bumper ability.", "Stop and begin the native mount cast, or dismount if riding."};
static_assert(std::size(action_help) == intent_names.size());

inline std::string_view scalar_help(unsigned i) {
    if (i >= CoverHere && i <= CoverForward)
        return "Cover from the main ranged threat. 0 = unknown, 0.25 = exposed, 0.5 = partial, 0.75 = full.";
    if (i >= SenseHere && i < SenseReplySlot)
        return "Cover from the inspected contact. -1 = impassable, 0 = unknown, 0.25 = exposed, 0.5 = partial, 0.75 = full.";
    if ((i >= Health && i < AimPitch) || (i >= AbsorptionShield && i <= PatientHealingAbsorb))
        return "Log-scaled amount. Larger values mean more points.";
    if (i == EnemyFacingSide)
        return "Signed side in the enemy's frame. Positive means the bot is to the enemy's right.";
    if (i == EnemyFacing)
        return "Cosine of the enemy's heading toward the bot. +1 faces the bot and -1 faces away.";
    if (i == OwnFaction || i == SenseFaction)
        return "Encoded as (faction index + 1) / 16. Zero means no faction was supplied.";
    if (i == SenseStatus)
        return "0 = no reply, 1 = current, 0.5 = remembered position, -1 = unavailable.";
    if (i >= SenseId0 && i < SenseRight)
        return "Unsigned 16-bit piece of the actor's stable ID, divided by 65536.";
    if (i == SenseReplySlot)
        return "Normalized current slot. Full Complex also receives the group. Zero means the subject has no current slot.";
    if (i >= AbilityCooldown && i < ArrowShieldHit)
        return i < AbilityManaCost ? "Seconds remaining divided by 30." :
               i < AbilityReach ? "Cost as a fraction of the class resource capacity." : "Native reach divided by 60 metres.";
    if (i == ArrowShieldHit)
        return "Starts at 1 when an arrow strikes the bot's physical shield and decays to zero.";
    if (i == ProjectileTime)
        return "Estimated seconds before closest approach, scaled by 0.85 seconds.";
    if (i >= AimAlignedAlly && i <= AimAlignedDistance)
        return bot_ui::scalar_info(i);
    return bot_ui::scalar_info(i);
}

inline const char *ground_effect_name(GroundEffectType type) {
    switch (type) {
    case GroundEffectType::Rune: return "Proximity rune";
    case GroundEffectType::Swiftness: return "Swiftness";
    case GroundEffectType::Renewal: return "Renewal";
    case GroundEffectType::Fury: return "Fury";
    case GroundEffectType::Consecration: return "Consecration";
    default: return "Ground effect";
    }
}

inline const char *effect_name(std::uint32_t id) {
    switch (id) {
    case ward_effect: return "Ward";
    case aegis_effect: return "Aegis";
    case judgment_effect: return "Judgment";
    case healing_absorb_effect: return "Healing absorption";
    case sneak_effect: return "Sneak";
    case vanish_effect: return "Vanish";
    case summoned_effect: return "Summoned";
    case renew_effect: return "Renew";
    case mending_effect: return "Prayer of Mending";
    case sacrifice_effect: return "Blessing of Sacrifice";
    case sap_effect: return "Sap";
    case frost_nova_effect: return "Frost Nova";
    case concussive_effect: return "Concussive Shot";
    case dazed_effect: return "Dazed";
    case glory_effect: return "Word of Glory";
    default: return "Effect";
    }
}

inline std::string_view contact_help(unsigned feature) {
    if ((feature >= Right && feature <= Forward) || (feature >= PreviousRight && feature <= PreviousForward))
        return "Signed offset from the bot in its local frame, divided by 45 metres.";
    if (feature >= VelocityRight && feature <= VelocityForward)
        return "Velocity in the bot's local frame, divided by 12 metres per second.";
    if (feature == Range)
        return "Distance divided by 60 metres. Values above 1 distinguish contacts beyond 60 metres.";
    if (feature == Reach)
        return "Distance divided by 60 metres.";
    if (feature >= CurrentHealth && feature <= StaminaCapacity)
        return "Log-scaled amount. Larger values mean more points.";
    if (feature == Facing)
        return "Cosine of the contact's heading toward the bot. +1 faces the bot and -1 faces away.";
    if (feature == FacingSide)
        return "Positive means the bot is to the contact's right.";
    if (feature >= FirstClass && feature <= UnknownClass)
        return "1 identifies this contact's class and 0 leaves it unselected.";
    if (feature == Summoned)
        return "1 when an active Summoned effect marks the contact.";
    if (feature == ContactCombat)
        return combat_duration_help;
    if (feature == KnownDead)
        return "The AI has observed this actor dead. The retained slot remains occupied until released.";
    if (feature == Relation)
        return "Relationship recorded for this retained actor: -1 hostile, 0 neutral, +1 allied. A relationship change does not move its slot.";
    if (feature == ContactMounted || feature == ContactMountCasting)
        return "1 when observed riding or casting a mount. Unseen contacts retain their last observed state.";
    if (feature >= ContactId0 && feature < ContactMounted)
        return "16-bit piece of the permuted lifetime actor ID, divided by 65536. The slot heading shows its resolved actor ID.";
    return bot_ui::contact_info(feature);
}

}
