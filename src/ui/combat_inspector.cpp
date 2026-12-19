#include "ui/combat_inspector.hpp"
#include "ui/interface_combat.hpp"
#include "ui/combat_target_debug.hpp"
#include "ai/combat_learner.hpp"
#include "ai/typed_io.hpp"
#include "sim/world.hpp"
#include "ui/ref_id.hpp"
#include "ui/combat_signal.hpp"
#include "ui/combat_input_help.hpp"
#include <imgui.h>
#include <bit>
#include <cmath>
#include <numbers>
#include <cstdio>

namespace curved {
namespace {
using namespace combat_ai;

constexpr std::array terrain_request_names{"Floor", "Route", "View"};
constexpr std::array terrain_target_names{"Next waypoint", "Objective", "Contact", "Ahead", "Left", "Right",
                                          "Lower floor", "Upper floor"};
constexpr std::array terrain_reply_names{"None", "Ready", "No support", "Pending", "Unreachable", "Busy",
                                         "Out of range", "Stale"};
static_assert(terrain_request_names.size() == terrain_kinds && terrain_target_names.size() == terrain_targets &&
              terrain_reply_names.size() == static_cast<unsigned>(TerrainReply::Count));

unsigned terrain_kind_index(SenseKind kind) {
    return static_cast<unsigned>(kind) - static_cast<unsigned>(SenseKind::Floor);
}

void terrain_inputs(const Observation &input, const NetworkLayout &layout) {
    if (!ImGui::CollapsingHeader("Map and navigation"))
        return;
    bot_ui::hint("Actual saved terrain encoder inputs. Each complex row preserves the model's current component pairing; native point coordinates use the documented bounded encoding.");
    if (ImGui::BeginTable("Terrain encoder inputs", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Input", ImGuiTableColumnFlags_WidthStretch, 2.f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        const unsigned components = layout.components();
        for (unsigned first = MapX; first < TerrainFeatures; first += components) {
            const auto [name, meaning] = bot_ui::terrain_info(first);
            const bool paired = components == 2 && first + 1 < TerrainFeatures;
            const auto second = bot_ui::terrain_info(paired ? first + 1 : TerrainFeatures);
            const auto label = paired ? name + " + i " + second.first : name;
            const auto explanation = paired ? "Real: " + meaning + " Imaginary: " + second.second : meaning;
            bot_ui::value(label.c_str(), input[first], explanation,
                          components == 2 ? std::optional{paired ? input[first + 1] : 0.f} : std::nullopt);
        }
        ImGui::EndTable();
    }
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

void help(std::string_view text) {
    if (!text.empty() && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 25.f);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

bool begin_values(const char *id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        return false;
    ImGui::TableSetupColumn("Signal", ImGuiTableColumnFlags_WidthStretch, 3.f);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 1.f);
    return true;
}

void value_row(const char *label, float value, std::string_view explanation, std::optional<float> imaginary = {},
               bot_ui::Form form = bot_ui::Form::Rectangular) {
    bot_ui::value(label, value, explanation, imaginary, form);
}

std::string_view scalar_help(unsigned i) {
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

void scalars(const Observation &input, const NetworkLayout &layout, const char *label, unsigned first, unsigned end) {
    if (ImGui::TreeNode(label)) {
        if (begin_values("Scalars")) {
            for (unsigned i = first; i < end; ++i) {
                const char *name = scalar_labels[i];
                float real = input[i];
                std::optional<float> imaginary;
                auto form = bot_ui::Form::Rectangular;
                std::string explanation(scalar_help(i));
                if (i == AimYawError) {
                    name = "Reserved look-yaw scalar";
                    real = 0;
                    explanation = "This former wrapped-angle encoder column is fixed to zero. The held-look heading is supplied by the dedicated look-yaw phase input.";
                }
                if (layout.full_complex) {
                    if (i == TargetBearingCos) { name = "Enemy bearing phase"; imaginary = input[TargetBearingSin]; form = bot_ui::Form::Polar; }
                    if (i == TargetVelocityForward) { name = "Enemy forward + i right velocity"; imaginary = input[TargetVelocityRight]; }
                    if (i == SenseReplySlot) { name = "Reply slot + i group"; imaginary = input[SenseReplyGroup]; }
                    if (layout.duel) {
                        if (i == 6) { name = "Forward + i right velocity"; imaginary = input[5]; }
                        if (i == AimForward) { name = "Aim hit forward + i right"; imaginary = input[AimRight]; }
                        if (i == ProjectileForward) { name = "Projectile forward + i right"; imaginary = input[ProjectileRight]; }
                        if (i == ObjectiveForward) { name = "Objective forward + i right"; imaginary = input[ObjectiveRight]; }
                        if (i == ChannelForward) { name = "Channeler forward + i right"; imaginary = input[ChannelRight]; }
                        if (i == DestinationForward) { name = "Destination forward + i right"; imaginary = input[DestinationRight]; }
                    }
                    if (imaginary)
                        explanation += " One complete complex encoder channel; real and imaginary components are shown together. Separate scalar copies elsewhere are also inputs to the existing model.";
                }
                value_row(name, real, explanation, imaginary, form);
            }
            ImGui::EndTable();
        }
        ImGui::TreePop();
    }
}

const char *ground_effect_name(GroundEffectType type) {
    switch (type) {
    case GroundEffectType::Rune: return "Proximity rune";
    case GroundEffectType::Swiftness: return "Swiftness";
    case GroundEffectType::Renewal: return "Renewal";
    case GroundEffectType::Fury: return "Fury";
    case GroundEffectType::Consecration: return "Consecration";
    default: return "Ground effect";
    }
}

void ground_effects(const Observation &input, const World &world, const NetworkLayout &layout) {
    if (!ImGui::TreeNode("Ground effects"))
        return;
    constexpr const char *labels[]{"ID bits 0-15", "ID bits 16-31", "ID bits 32-47", "ID bits 48-63", "Effect type",
        "Placement faction", "Faction relation", "Right offset", "Vertical offset", "Forward offset",
        "Arming time left", "Lifetime left", "Trigger radius", "Effect radius", "Damage"};
    constexpr const char *tooltips[]{"Low 16 bits of the permuted instance ID divided by 65536.",
        "Second 16-bit piece of the permuted instance ID divided by 65536.",
        "Third 16-bit piece of the permuted instance ID divided by 65536.",
        "High 16 bits of the permuted instance ID divided by 65536.", "Effect type ID divided by 32.",
        "(Faction index + 1) / 16. Zero means unowned.", "The placement faction's relation to this bot. -1 hostile, 0 neutral, +1 allied.",
        "Signed right offset in the bot's frame, divided by 16 metres.", "Signed height offset, divided by 16 metres.",
        "Signed forward offset in the bot's frame, divided by 16 metres.",
        "Time until the effect arms, divided by 0.7 seconds. Zero means ready.",
        "Seconds left divided by 75. -1 means the effect persists until used or removed.",
        "Distance for activating the effect, divided by 8 metres.", "Area radius divided by 8 metres.",
        "Log-scaled base damage before armor and falloff. Runes only harm hostile actors."};
    static_assert(std::size(labels) == GroundEffectFeatures && std::size(tooltips) == GroundEffectFeatures);
    if (begin_values("Held ground ability")) {
        value_row("Rune hold time left", input[RuneHoldRemaining],
                  "Seconds available to aim and release, divided by 3. Zero means the bot isn't holding a rune.");
        ImGui::EndTable();
    }
    if (!input[ground_effect_offset(0) + GroundType])
        ImGui::TextDisabled("No visible ground effects");
    for (unsigned i = 0; i < observed_ground_effects; ++i) {
        const auto *row = input.data() + ground_effect_offset(i);
        if (!row[GroundType])
            break;
        const auto id = ground_effect_id(std::span<const float, 4>{row, 4});
        const auto type = static_cast<GroundEffectType>(row[GroundType] * 32.f);
        const int faction = static_cast<int>(row[GroundFaction] * 16.f) - 1;
        const char *team = world.valid_faction(faction) ? world.catalog().factions[faction].name.c_str() : "Unowned";
        ImGui::PushID(i);
        if (ImGui::TreeNode("Ground effect", "%s #%llu (%s)", ground_effect_name(type),
                            static_cast<unsigned long long>(id), team)) {
            if (begin_values("Ground details")) {
                for (unsigned field = 0; field < GroundEffectFeatures; ++field)
                    value_row(layout.duel && field == GroundForward ? "Forward + i right offset" : labels[field],
                              row[field], tooltips[field], layout.duel && field == GroundForward ?
                              std::optional{row[GroundRight]} : std::nullopt);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    ImGui::TreePop();
}

const char *effect_name(std::uint32_t id) {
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

void effects(const Observation &input, unsigned offset, const char *label) {
    if (!ImGui::TreeNode(label))
        return;
    constexpr const char *names[]{"ID low", "ID high", "Time left", "Stacks", "Data 0", "Data 1"};
    constexpr const char *meaning[]{"Low 16 bits of the permuted effect ID.", "High 16 bits of the permuted effect ID.",
        "Log-scaled time remaining. -1 means indefinite.", "Log-scaled stack count. Zero means this entry is empty.",
        "First payload value. For Ward, Aegis, and healing absorption, this is the remaining amount.",
        "Second payload value supplied by the effect."};
    constexpr std::uint32_t inverse = 0x0e8b2f51U;
    static_assert(inverse * 0x9e3779b1U == 1U);
    bool present = false;
    for (unsigned i = 0; i < observed_effects_per_side; ++i) {
        const auto *row = input.data() + offset + i * EffectFeatures;
        if (row[EffectStacks] <= 0)
            continue;
        present = true;
        const auto id = (static_cast<unsigned>(row[EffectIdLow] * 65536.f) |
                        (static_cast<unsigned>(row[EffectIdHigh] * 65536.f) << 16)) * inverse;
        ImGui::PushID(i);
        if (ImGui::TreeNode("Effect", "%s (%u)", effect_name(id), id)) {
            if (begin_values("Effect data")) {
                for (unsigned f = 0; f < EffectFeatures; ++f)
                    value_row(names[f], row[f], meaning[f]);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (!present)
        ImGui::TextDisabled("Empty");
    ImGui::TreePop();
}

std::string_view contact_help(unsigned feature) {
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

void contacts(const DecisionTrace &trace, std::span<const char *const, classes> class_names, unsigned first) {
    const unsigned group = first / contacts_per_side;
    constexpr std::array labels{"Contact slots S01-S10", "Contact slots S11-S20", "Contact slots S21-S25"};
    if (!ImGui::TreeNode(labels[group]))
        return;
    help("These are the contact rows saved with this decision. Unused slots are padded with zeros.");
    bool present = false;
    for (unsigned i = first; i < first + contact_group_size[group]; ++i) {
        const auto *row = trace.input.observation.data() + contact_offset(i);
        if (row[Present] <= 0) {
            ImGui::TextDisabled("%s  %s  Empty", bot_ui::slot(i).c_str(),
                bot_ui::contact(i, group == 0 ? 1 : group == 1 ? -1 : 0).c_str());
            help("Unused retained slot. Every input in this contact record is zero; this reserved slot can admit a newly detected actor.");
            continue;
        }
        present = true;
        const char *role = "Contact";
        for (unsigned model = 0; model < classes; ++model)
            if (row[FirstClass + model] > 0 && class_names[model])
                role = class_names[model];
        ImGui::PushID(i);
        const char *riding = row[ContactMounted] ? "Mounted" : row[ContactMountCasting] ? "Mounting" : "On foot";
        const bool open = ImGui::TreeNode("Contact", "S%02u. %s  %s  %s  |  %s%s", i + 1,
                                          bot_ui::contact(i, static_cast<int>(row[Relation])).c_str(), role,
                                          format_ref_id(trace.contacts[i]).c_str(), riding,
                                          row[Visible] ? "" : " (last seen)");
        help("Slot and actor ID at the time of observation. Unseen hostiles and neutrals carry their last observed values.");
        if (open) {
            if (begin_values("Contact data")) {
                for (unsigned f = 0; f < contact_features; ++f) {
                    const auto *label = f >= FirstClass && f < UnknownClass && class_names[f - FirstClass] ?
                        class_names[f - FirstClass] : contact_labels[f];
                    const bool complex = trace.layers.components == 2;
                    const bool paired = complex && (f == Forward || f == VelocityForward || f == Facing);
                    const unsigned imaginary = f == Forward ? Right : f == VelocityForward ? VelocityRight : FacingSide;
                    value_row(paired ? f == Forward ? "Forward + i right offset" : f == VelocityForward ?
                              "Forward + i right velocity" : "Facing phase" : label,
                              row[f], contact_help(f), paired ? std::optional{row[imaginary]} : std::nullopt,
                              paired && f == Facing ? bot_ui::Form::Polar : bot_ui::Form::Rectangular);
                }
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (!present)
        ImGui::TextDisabled("Empty");
    ImGui::TreePop();
}

void vector_values(const char *label, std::span<const float> values, const char *purpose, unsigned components,
                   unsigned polar_prefix = 0) {
    const auto size = values.size() / components;
    const bool open = ImGui::TreeNode(label, "%s (%zu)", label, size);
    help(purpose);
    if (!open)
        return;
    if (begin_values("Activations")) {
        for (unsigned i = 0; i < size; ++i) {
            char channel[24];
            std::snprintf(channel, sizeof(channel), "Channel %u", i);
            const auto word = i * components;
            value_row(channel, values[word], purpose, components == 2 ? std::optional{values[word + 1]} : std::nullopt,
                      i < polar_prefix ? bot_ui::Form::Polar : bot_ui::Form::Rectangular);
        }
        ImGui::EndTable();
    }
    ImGui::TreePop();
}

void network_layers(const DecisionTrace &trace, const NetworkLayout &layout) {
    const auto &layers = trace.layers;
    const auto components = layers.components;
    const bool duel = layout.duel;
    if (trace.gpu && components == 1) {
        ImGui::TextDisabled("Intermediate values use a CPU mirror");
        help("The mirror uses the exact input and weight revision submitted to the GPU. Memory and decision scores come from the live inference.");
    }
    if (ImGui::TreeNode("Input dense layer")) {
        ImGui::TextWrapped("Observations, pooled contacts and effects, and dedicated contact inputs.");
        const std::span input(layers.dense_input);
        const auto channels = [&](unsigned offset, unsigned count) { return input.subspan(components * offset, components * count); };
        constexpr const char *pool_labels[]{"Friendly contact pool", "Hostile contact pool", "Own buff pool", "Own debuff pool",
                                            "Inspected buff pool", "Inspected debuff pool"};
        unsigned offset = scalar_features;
        for (unsigned i = 0; i < std::size(pool_labels); ++i) {
            const unsigned count = i < 2 ? contact_width : effect_width;
            vector_values(pool_labels[i], channels(offset, count), duel && i < 2 ? "Phase-aware attention over contact rows." :
                          "Shared row encoder summed across the corresponding observations.", components);
            offset += count;
        }
        if (input.size() / components >= offset + 2 * contact_width) {
            vector_values("Current enemy", channels(offset, contact_width), "Encoded current target when visible.", components);
            vector_values("Other nearby enemy", channels(offset + contact_width, contact_width),
                          "Encoded nearest other visible enemy.", components);
        }
        if (components == 2)
            vector_values("Neutral contact pool", channels(offset + 2 * contact_width, contact_width),
                          duel ? "Phase-aware attention over nearby neutral contacts." :
                                 "Shared row encoder summed across nearby neutral contacts.", components);
        if (duel)
            vector_values("Weapon timing", channels(offset + 3 * contact_width, timing_features),
                          "Wind-up and recovery, followed by pairs of own and enemy guard break, recoil and disable times.", components);
        if (begin_values("Actor inputs")) {
            value_row("Life seed", trace.input.observation[LifeSeed],
                      "Sampled from the match seed and spawn identity. Each component is in [-1, 1).",
                      components == 2 ? std::optional{trace.input.observation[LifeSeedImaginary]} : std::nullopt);
            value_row("Combat duration", trace.input.observation[OwnCombat], combat_duration_help);
            if (layout.complex_aim) {
                const auto word = 2 * layout.complex_aim_column();
                if (layout.perception) {
                    value_row("Yaw error phase", input[word], "Unit complex native yaw error. Shows magnitude and phase in degrees; positive turns right.", input[word + 1], bot_ui::Form::Polar);
                    value_row("Pitch error + i motion", input[word + 2], "Real: native pitch error / pi. Imaginary: predicted pitch change over 100 ms / pi. These bounded scalars are not a pitch phase.", input[word + 3]);
                    value_row("Predicted yaw motion phase", input[word + 4],
                              "Unit complex predicted yaw change over the next 100 ms. Shows magnitude and phase in degrees.", input[word + 5], bot_ui::Form::Polar);
                } else {
                    value_row("Yaw + i pitch error", input[word], "Native angular error divided by pi.", input[word + 1]);
                    value_row("Yaw + i pitch motion", input[word + 2],
                              "Change over the next decision at observed velocities, in units of a coarse aim step.", input[word + 3]);
                }
            }
            ImGui::EndTable();
        }
        if (layout.perception)
            vector_values("Perception context", channels(layout.perception_column(), layout.perception_columns()),
                          "Circular headings, search controls, sweep age, occupancy and mount state. The first five complex channels are target yaw, look yaw, near arc, far arc and search direction; later channels are rectangular measurement pairs.", components,
                          components == 2 ? 5 : 0);
        if (begin_values("Water and search census encoder")) {
            const unsigned water = components * layout.water_column();
            value_row(components == 2 ? "Water and breath" : "Water real", input[water], "Water magnitude: 0.5 dry, 1 wet, 1.5 mouth submerged. Phase: 0° empty breath, 90° full breath.",
                      components == 2 ? std::optional{input[water + 1]} : std::nullopt, bot_ui::Form::Polar);
            if (components == 1)
                value_row("Water imaginary", input[water + 1], "Imaginary component of the water/breath polar observation, supplied as its own scalar in a real-valued model.");
            constexpr std::array names{"Friendly actors in search", "Visible enemies in search", "Visible neutrals in search"};
            for (unsigned group = 0; group < search_count_features; ++group)
                value_row(names[group], input[components * (layout.count_column() + group)],
                          "Independent scalar encoder channel: confirmed actors inside the executed footprint / 384, before retained-slot limits. Full Complex supplies zero imaginary component.");
            ImGui::EndTable();
        }
        vector_values("Dense output", layers.encoded, duel ? "Magnitude-bounded complex representation feeding all three LSTM blocks." :
                      "Learned representation with negative components clipped to zero. Feeds all three LSTM blocks.", components);
        ImGui::TreePop();
    }
    const auto main_width = static_cast<unsigned>(layers.encoded.size()) / components;
    const std::array sizes{main_width, main_width / 2, main_width / 2};
    unsigned first = 0;
    for (unsigned i = 0; i < sizes.size(); ++i) {
        const auto count = sizes[i];
        ImGui::PushID(i);
        const bool open = ImGui::TreeNode("LSTM", "LSTM block %u (%u cells)", i + 1, count);
        help("Learns what to remember across decisions. Each block receives the same dense output and its own previous state.");
        if (open) {
            const auto cells = [&](const char *label, const auto &values, const char *meaning) {
                vector_values(label, std::span(values).subspan(first * components, count * components), meaning, components,
                              components == 2 && (std::string_view(label) == "Input gate" || std::string_view(label) == "Forget gate" ||
                                                  std::string_view(label) == "Output gate") ? count : 0);
            };
            cells("Previous hidden state", layers.previous_hidden, "The block's previous output, supplied as recurrent input.");
            cells("Previous cell state", layers.previous_cell, "Memory carried in from the previous decision.");
            cells("Input gate", layers.input_gate, "Controls the new candidate write. Complex magnitude scales the write and phase rotates it; a real model uses a scalar gate.");
            cells("Forget gate", layers.forget_gate, "Controls carried memory. Complex magnitude below one decays the previous state while phase rotates it; a real model uses a scalar retention gate.");
            cells("Candidate", layers.candidate, "Proposed new information to store.");
            cells("Output gate", layers.output_gate, "Controls exposed hidden state. Complex magnitude scales it and phase rotates it; a real model uses a scalar output gate.");
            cells("New cell state", layers.cell, "The memory carried into the next decision.");
            cells("New hidden state", layers.hidden, "Feeds the decision dense layer and the next decision.");
            ImGui::TreePop();
        }
        ImGui::PopID();
        first += count;
    }
    if (ImGui::TreeNode("Decision dense layer")) {
        if (components == 2)
            vector_values("Parallel decision branch", layers.residual, "Combines the current encoder output with the new LSTM state.", components);
        vector_values("Dense output", layers.decision, "Learned representation feeding the combat, target and sensing scores.", components);
        ImGui::TreePop();
    }
}

void score_row(unsigned index, std::string_view label, float score, bool allowed, bool chosen,
               std::string_view explanation) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextDisabled("%u", index);
    help(explanation);
    ImGui::TableNextColumn();
    ImGui::TextWrapped("%.*s", static_cast<int>(label.size()), label.data());
    help(explanation);
    ImGui::TableNextColumn();
    ImGui::Text("%.5g", static_cast<double>(score));
    help("Raw learned preference, not a probability. Masked choices are excluded; Learn may explore an available lower score.");
    ImGui::TableNextColumn();
    if (chosen)
        ImGui::TextColored({.65f, .91f, .62f, 1.f}, "Chosen");
    else if (!allowed)
        ImGui::TextDisabled("Masked");
    else
        ImGui::TextUnformatted("Ready");
    help(chosen ? "The policy selected this output for the saved decision." : !allowed ?
         "Excluded by the native availability mask at this decision, regardless of score." :
         "Available for selection at this decision. The selected output can differ during exploration.");
}

bool begin_scores(const char *id) {
    if (!ImGui::BeginTable(id, 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        return false;
    ImGui::TableSetupColumn("Slot", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("Output", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Score", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.f);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 3.7f);
    ImGui::TableHeadersRow();
    return true;
}

void outputs(const DecisionTrace &trace, const Profile &profile, bool independent_aim) {
    draw_combat_perception_outputs(trace);
    if (trace.complex_aim && ImGui::CollapsingHeader("Complex aim", ImGuiTreeNodeFlags_DefaultOpen)) {
        const auto &aim = *trace.complex_aim;
        const auto rate = aim.turn_rate * (180. / std::numbers::pi);
        const char *choice = trace.aim == hold_aim ? "Hold" : trace.aim < hold_aim + 5 ? "Coarse" : "Fine";
        ImGui::Text("%s   %+.1f yaw, %+.1f pitch deg/s", choice, rate.real(), rate.imag());
        if (begin_values("Complex aim heads")) {
            constexpr std::array labels{"Coarse sensitivity", "Fine sensitivity", "Positive direction", "Negative direction",
                                        "Yaw hold phase", "Pitch hold error"};
            static_assert(labels.size() == ComplexAimHeads);
            for (unsigned i = 0; i < labels.size(); ++i) {
                const auto value = aim.heads[i];
                value_row(labels[i], static_cast<float>(value.real()),
                          i == AimLock ? "Yaw hold-error phase in degrees. Native decoding discards magnitude; a near-zero value falls back to the observed yaw error." :
                          i == PitchLock ? "Real is pitch hold error in units of one fine turn (0.018 radians). The native pitch decoder uses the real component; this is not an angular phase." :
                                         "GPU output. Real controls yaw and imaginary controls pitch. Sensitivities spend the native turn budget; direction heads are opposing axis proposals.",
                          static_cast<float>(value.imag()), i == AimLock ? bot_ui::Form::Polar : bot_ui::Form::Rectangular);
            }
            ImGui::EndTable();
        }
    }
    const bool action_open = ImGui::CollapsingHeader("Combat action scores", ImGuiTreeNodeFlags_DefaultOpen);
    help("Raw preferences from the combat head. Only unmasked actions can be chosen. Learn can explore a lower-scored action.");
    if (action_open && begin_scores("Actions")) {
        for (unsigned i = 0; i < actions; ++i) {
            const auto action = action_intent(profile, i);
            if (independent_aim && is_aim_intent(action))
                continue;
            const auto intent = static_cast<unsigned>(action);
            const bool assigned = i < profile_action_count(profile) || i == mount_action || i >= first_ability_action;
            score_row(i, assigned ? intent_names[intent] : "Unused", trace.output.scores[i], trace.mask & (1U << i),
                      trace.action == i, assigned ? action_help[intent] : "This class has no intent assigned to this output.");
        }
        ImGui::EndTable();
    }
    if (independent_aim && !trace.complex_aim && ImGui::CollapsingHeader("Aim scores", ImGuiTreeNodeFlags_DefaultOpen) && begin_scores("Aim")) {
        score_row(0, "Hold aim", trace.output.scores[hold_aim], trace.aim_mask != 0,
                  trace.aim_mask && trace.aim == hold_aim, "Keep the current requested heading and pitch.");
        for (unsigned i = 0; i < profile_action_count(profile); ++i) {
            const auto action = profile.intents[i];
            const auto intent = static_cast<unsigned>(action);
            if (is_aim_intent(action)) {
                const auto score = aim_score(action);
                const auto slot = score - hold_aim;
                score_row(slot, intent_names[intent], trace.output.scores[score], trace.aim_mask & (1U << slot),
                          trace.aim == score, action_help[intent]);
            }
        }
        ImGui::EndTable();
    }
    const bool sense_open = ImGui::CollapsingHeader("Sensing request scores");
    help("Scores for what to inspect next. Effects require an ally or a currently visible contact.");
    if (sense_open && begin_scores("Requests")) {
        const unsigned requests = trace.terrain_sensing ? sense_actions : first_terrain_request;
        std::vector<unsigned> order{0};
        for (unsigned slot = 0; slot < observed_contact_count; ++slot) {
            const auto effects = slot < contact_count ? slot + 1 : first_neutral_request + slot - contact_count;
            const auto cover = slot < contact_count ? 1 + contact_count + slot : first_neutral_cover_request + slot - contact_count;
            order.push_back(effects);
            order.push_back(cover);
        }
        for (unsigned request = first_terrain_request; request < requests; ++request)
            order.push_back(request);
        for (unsigned i : order) {
            if (sense_terrain(i)) {
                char label[56];
                std::snprintf(label, sizeof(label), "%s  %s", terrain_request_names[terrain_kind_index(sense_terrain_kind(i))],
                              terrain_target_names[sense_terrain_target(i)]);
                score_row(i, label, trace.output.sense_scores[i], trace.sense < sense_actions &&
                          available_sense(trace.input.observation, i), trace.sense == i, "Query native geometry at this point.");
                continue;
            }
            const unsigned contact = i ? sense_contact(i) : 0;
            char label[80] = "Skip request";
            if (i) {
                const auto *row = trace.input.observation.data() + contact_offset(contact);
                const int side = trace.contacts[contact] ? static_cast<int>(row[Relation]) :
                                 contact < contacts_per_side ? 1 : contact < contact_count ? -1 : 0;
                std::snprintf(label, sizeof(label), "%s S%02u — %s", sense_cover(i) ? "Cover" : "Effects", contact + 1,
                              bot_ui::contact(contact, side).c_str());
            }
            const bool allowed = trace.sense < sense_actions && available_sense(trace.input.observation, i) &&
                                 (!i || trace.contacts[contact]);
            score_row(i, label, trace.output.sense_scores[i], allowed, trace.sense == i,
                      i == 0 ? "Make no inspection request on this decision." :
                      sense_cover(i) ? "Probe walkability and cover from this hostile." :
                      "Request this contact's buffs and debuffs.");
        }
        ImGui::EndTable();
    }
}

void focus_outputs(const DecisionTrace &trace) {
    if (trace.current_target) {
        ImGui::Text("Current target %s", format_ref_id(trace.current_target).c_str());
        help("Lifetime actor ID used by this saved decision's combat and aim inputs. It can differ from the next selected target.");
        const auto &input = trace.input.observation;
        const double yaw = std::hypot(input[TargetYawCos], input[TargetYawSin]) > 1e-6 ?
            std::atan2(input[TargetYawSin], input[TargetYawCos]) * 180. / std::numbers::pi : input[TargetYawError] * 180.;
        ImGui::Text("Yaw error %+.1f°, pitch error %+.1f°", yaw,
                    trace.input.observation[TargetPitchError] * 180.f);
        help("Positive yaw turns right, and positive pitch looks up toward the current target.");
    }
    if (trace.next_target) {
        ImGui::Text("Selected for next decision %s", format_ref_id(trace.next_target).c_str());
        help("Target ID carried forward by the policy. Native live eligibility and visibility are checked again before a later decision uses it.");
    }
    if (!trace.input.focus_mask) {
        ImGui::TextDisabled("No target choice on this decision.");
        help("All target outputs are masked. Retained contacts remain visible in the table for inspection; no target switch was available.");
    }
    help("The next decision checks the selected actor against live combat rules. The current action uses this decision's inputs.");
    if (!ImGui::BeginTable("Targets", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
        return;
    ImGui::TableSetupColumn("Contact", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 3.f);
    ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Actor", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Score", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 7.f);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 4.5f);
    ImGui::TableHeadersRow();
    for (unsigned row = 0; row <= observed_contact_count; ++row) {
        const unsigned slot = row ? row - 1 : 0;
        const unsigned option = row ? bot_ui::focus_option(slot) : 0;
        const auto ref = row ? trace.contacts[slot] : trace.current_target;
        const auto *input = trace.input.observation.data() + contact_offset(slot);
        const int relation = row && ref ? static_cast<int>(input[Relation]) :
                             slot < contacts_per_side ? 1 : slot < contact_count ? -1 : 0;
        const bool allowed = trace.input.focus_mask & (1U << option);
        const bool selected = trace.focus == option;
        const std::string meaning = !row ? "Keep the current target for the next decision. The current action uses the saved target." :
            "Model target output " + std::to_string(option) + ". " + bot_ui::slot(slot) +
            " keeps its contact identity; the description uses its current saved relationship. " +
            (!ref ? "Empty slot: zero-padded model observation; no actor to select." : ref == trace.current_target ?
             "This is already the current target; use Keep current target." : !input[Visible] ?
             "Last-seen memory is retained, but switching requires current visibility." : relation != -1 ?
             "Only eligible hostiles can be selected as an attack target." :
             "A visible hostile; native combat eligibility and the saved availability mask govern selection.");
        const std::array<std::string, 5> cells{row ? bot_ui::slot(slot) : "Current",
            row ? bot_ui::contact(slot, relation) : "Keep current target", ref ? format_ref_id(ref) : "Empty",
            bot_ui::signal(trace.output.focus_scores[option]), selected ? "Chosen" : !ref ? "Empty" : allowed ? "Ready" : "Masked"};
        ImGui::TableNextRow();
        for (unsigned column = 0; column < cells.size(); ++column) {
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", cells[column].c_str());
            help(meaning);
        }
    }
    ImGui::EndTable();
}
} // namespace

namespace {
void autonomous_details(const DecisionTrace &decision,bool field_model) {
    const auto &trace=*decision.autonomous;
    const auto &action=trace.action;
    ImGui::TextDisabled("Tick %llu  |  %s",static_cast<unsigned long long>(decision.tick),
        field_model?"Field / CPU / Frozen":"GPU autonomous policy");
    if(field_model) ImGui::Text("Plan   %s   |   %s",field::plans.at(decision.field_decision.plan),
        field::skills.at(decision.field_decision.skill));
    if(field_model && decision.field_decision.consult_team) ImGui::TextUnformatted("Asked teammates about post coverage");
    ImGui::Text("Look  %+.3f yaw  %+.3f pitch rad/s",action.look.real(),action.look.imag());
    ImGui::Text("Move  %+.3f forward  %+.3f right",action.move.real(),action.move.imag());
    ImGui::Text("Focus %s",format_ref_id(action.focus_id).c_str());
    ImGui::Text("Goal %s%s",format_ref_id(action.goal_id).c_str(),action.goal_changed?" (changed)":"");
    ImGui::Text("Use %s",format_ref_id(action.use_id).c_str());
    help("Saved chosen identities and commands. Native movement, weapon and interaction rules validate their outcomes.");
    if(!ImGui::BeginTabBar("Autonomous details")) return;
    if(ImGui::BeginTabItem("Controls")) {
        if(begin_values("Autonomous direct controls")) {
            value_row("Look latent",trace.output.heads[0].real(),"Learned Gaussian mean before the physical look limit and smooth squashing.",trace.output.heads[0].imag());
            value_row("Movement latent",trace.output.heads[1].real(),"Learned forward and right Gaussian means before smooth squashing to the unit disc.",trace.output.heads[1].imag());
            if(!field_model)value_row("Value",trace.output.heads.back().real(),"Learned expected discounted combat and objective return.");
            if(!field_model && !trace.teacher_executed)
                value_row("Behavior log probability",trace.behavior.log_probability,"Log density of the sampled controls and selected available heads, retained with replay.");
            else if(trace.teacher_executed)
                value_row("Teacher control",1,"The teacher issued this action. The network prediction is shown for comparison.");
            ImGui::EndTable();
        }
        if(!trace.output.typed_clocked && ImGui::CollapsingHeader("Weapon choices",ImGuiTreeNodeFlags_DefaultOpen) && begin_scores("Autonomous weapon")) {
            for(unsigned i=0;i<autonomous_weapons;++i)
                score_row(i,intent_names[i],trace.output.heads[2+i].real(),trace.observation.weapon_mask&(1U<<i),action.weapon==i,
                          "Learned categorical weapon choice. Its native action must still pass the current body's availability checks.");
            ImGui::EndTable();
        }
        constexpr std::array trigger_names{"Jump","Sprint","Guard","Use","Release","Mount","Primary","Secondary","Quick",
                                            "Right bumper","Left bumper","Both bumpers","Dismount","Follow route"};
        static_assert(trigger_names.size()==autonomous_triggers);
        if(trace.output.typed_clocked && ImGui::CollapsingHeader("Canonical independent requests",ImGuiTreeNodeFlags_DefaultOpen) && begin_scores("Typed requests")) {
            constexpr std::array names{"Jump","Sprint","Guard","Use","Release","Mount","Primary","Secondary","Quick",
                "Right bumper","Left bumper","Both bumpers","Dismount","Follow route","Heal","Ward","Rune","Sneak","Vanish","Bombard","Thrust"};
            const auto mask=typed_request_mask(trace.observation);
            for(unsigned i=0;i<typed_requests;++i)
                score_row(i,names[i],trace.output.request_logits[i],mask&(1U<<i),action.semantic_requests&(1U<<i),
                    "Real request logit. Learn samples sigmoid(logit); Frozen requests it when logit is positive. Native aliases merge before admission.");
            ImGui::EndTable();
        }
        if(!trace.output.typed_clocked && ImGui::CollapsingHeader("Independent buttons",ImGuiTreeNodeFlags_DefaultOpen) && begin_scores("Autonomous buttons")) {
            for(unsigned i=0;i<autonomous_triggers;++i)
                score_row(i,trigger_names[i],std::norm(trace.output.heads[2+autonomous_weapons+i]),
                          trace.observation.trigger_mask&(1U<<i),action.triggers&(1U<<i),
                          "Magnitude squared above 4 requests this button in Frozen mode. Learn samples with probability sigmoid(1.5 times (magnitude squared - 4)). Use and other interactive edges are validated by the body controller.");
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Objects")) {
        help("Individual actor and scene rows saved for this decision. Coordinates and velocity are native measurements in the observer's frame. Empty rows cannot be selected.");
        if(ImGui::BeginTable("Autonomous objects",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Object");ImGui::TableSetupColumn("Forward / right / up");ImGui::TableSetupColumn("Focus");
            ImGui::TableSetupColumn("Goal");ImGui::TableSetupColumn("Chosen");ImGui::TableHeadersRow();
            for(unsigned i=0;i<=autonomous_objects;++i) {
                const bool none=i==autonomous_none;
                if(!none && trace.observation.objects[i][AutoPresent]<=0) continue;
                ImGui::TableNextRow();ImGui::TableNextColumn();
                if(none) ImGui::TextUnformatted("None");else ImGui::Text("%u %s",i,format_ref_id(trace.ids[i]).c_str());
                ImGui::TableNextColumn();
                if(!none) { const auto &row=trace.observation.objects[i];ImGui::Text("%.1f / %.1f / %.1f",row[AutoForward],row[AutoRight],row[AutoUp]); }
                ImGui::TableNextColumn();
                if(none || trace.observation.objects[i][AutoFocusEligible]>0) ImGui::Text("%.3f",trace.output.focus_logits[i]);else ImGui::TextDisabled("Masked");
                ImGui::TableNextColumn();
                if(none || trace.observation.objects[i][AutoGoalEligible]>0) ImGui::Text("%.3f",trace.output.goal_logits[i]);else ImGui::TextDisabled("Masked");
                ImGui::TableNextColumn();
                if(action.focus_index==i) ImGui::TextUnformatted("Focus");
                if(action.goal_index==i) ImGui::TextUnformatted("Goal");
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Self")) {
        ImGui::Text("Forward capacity %.2f m/s",8*(trace.observation.self[AutoBaseWalkSpeed]+trace.observation.self[AutoEffectiveForwardSpeed]));
        ImGui::Text("Side capacity %.2f m/s",8*trace.observation.self[AutoEffectiveSideSpeed]);
        ImGui::Text("Velocity %.2f forward / %.2f right / %.2f up m/s",trace.observation.self[AutoVelocityForward],trace.observation.self[AutoVelocityRight],trace.observation.self[AutoVelocityUp]);
        constexpr std::array names{"Health","Maximum health","Resource","Maximum resource","Stamina","Maximum stamina","Yaw","Pitch",
            "Velocity forward","Velocity right","Velocity up","Grounded","Platform forward","Platform right","Platform up","Platform present",
            "Base walk speed / 8","Forward speed delta / 8","Side speed / 8","Look limit rad/s","Jump capacity","Sprint capacity","Swim capacity","Fly capacity",
            "Mounted","Mount casting","Mount time","Mount available","Water depth","Breath","Vehicle","Seat",
            "Windup","Recovery","Draw","Guard","Disabled","Recoil","Last look yaw","Last look pitch","Last move forward","Last move right",
            "Measured yaw","Measured pitch","Measured forward","Measured right","Measured up","Command accepted","Last weapon","Last triggers",
            "Class","Faction","Life seed real","Life seed imaginary"};
        if(begin_values("Autonomous self observations")) {
            for(unsigned i=0;i<autonomous_self_values;++i) {
                const auto label=i<names.size()?std::string(names[i]):"Self channel "+std::to_string(i);
                value_row(label.c_str(),trace.observation.self[i],field_model?
                    "Physical channel before Field feature selection. Unused channels are zero. Only the first local support pair is sampled.":trace.output.typed_clocked?
                    "Physical source reading. The Typed inputs tab shows its actual semantic encoding; phase-bearing values are not componentwise compressed.":
                    "Raw measured input saved with this policy decision. The learned encoder applies 0.5 asinh independently to each scalar.");
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }
    if(ImGui::BeginTabItem("Memory")) {
        const auto memory=std::span(trace.output.memory);
        if(field_model) {
            for(unsigned stage=0;stage<3;++stage) {
                const auto name="LSTM "+std::to_string(stage+1);
                if(stage) ImGui::Text("%s  |  period %.3f decisions  |  openness %.3f  |  phase %.3f",name.c_str(),
                    trace.output.clock_periods[stage-1],trace.output.clock_openness[stage-1],memory[memory.size()-3+stage]);
                vector_values((name+" hidden (8 complex)").c_str(),memory.subspan(32*stage,16),"Output of this pilot's recurrent layer.",2);
                vector_values((name+" cell (8 complex)").c_str(),memory.subspan(32*stage+16,16),"Persistent state of this recurrent layer.",2);
            }
        } else if(trace.output.typed_clocked) {
            for(unsigned stage=0;stage<3;++stage) {
                const auto name="LSTM "+std::to_string(stage+1);
                if(stage) ImGui::Text("%s: period %.3f decisions, openness %.3f, phase %.3f",name.c_str(),
                    trace.output.clock_periods[stage-1],trace.output.clock_openness[stage-1],memory[4*typed_state_cells+stage-1]);
                vector_values((name+" hidden (384 complex)").c_str(),memory.subspan(2*stage*typed_width,2*typed_width),
                    "Complex hidden output. The deeper layers blend updates using learned periodic real gates.",2);
                vector_values((name+" cell (384 complex)").c_str(),memory.subspan(2*typed_state_cells+2*stage*typed_width,2*typed_width),
                    "Independent complex cell memory for this pilot and layer.",2);
            }
        } else {
            vector_values("Fast hidden (384 complex)",memory.first(768),"Fast recurrent output; updated on every decision.",2);
            vector_values("Slow hidden (256 complex)",memory.subspan(768,512),"Slow recurrent output; also updated on every decision.",2);
            vector_values("Fast cell",memory.subspan(1280,768),"Internal fast complex memory.",2);
            vector_values("Slow cell",memory.subspan(2048,512),"Internal slow complex memory.",2);
        }
        ImGui::EndTabItem();
    }
    if(field_model && ImGui::BeginTabItem("Sensing")) {
        const auto &s=trace.observation.self;
        constexpr std::array kinds{"None","Effects","Cover","Floor","Route","View"};
        ImGui::Text("Requested this decision   %s",kinds.at(static_cast<unsigned>(decision.request.kind)));
        constexpr double degrees=180./std::numbers::pi;
        if(decision.perception) {
            const auto v=decode_search_controls(decision.perception->search);
            ImGui::Text("Request   %.1f to %.1f m   |   heading %+.0f deg   |   arc %.0f to %.0f deg",
                v.min_radius,v.max_radius,std::arg(v.direction)*degrees,2*v.near_half_width*degrees,2*v.far_half_width*degrees);
            ImGui::Text("Height   %+.1f to %+.1f m   |   %s and %s first   |   release %d",
                v.min_height,v.max_height,v.farthest_first?"far":"near",v.highest_first?"high":"low",
                std::popcount(decision.perception->release_mask));
        }
        ImGui::Text("Last sweep   %+.0f deg from facing   |   %.0f deg wide",
            std::atan2(s[field::LastRight],s[field::LastForward])*degrees,2*s[field::LastArc]*degrees);
        ImGui::Text("Previous area   %.0f m   |   %.0f confirmed   |   %.0f new",s[field::Radius],s[field::Confirmed],s[field::Admitted]);
        ImGui::Text("Previous detail request   %s",kinds.at(static_cast<unsigned>(s[field::PreviousProbe])));
        if(s[field::HasEvidence])ImGui::Text("Last evidence   %.1f s ago   |   forward %+.1f m   right %+.1f m",
            s[field::EvidenceAge],s[field::EvidenceForward],s[field::EvidenceRight]);
        if(s[field::HasRune])ImGui::Text("Own rune   %s   |   forward %+.1f m   right %+.1f m",
            s[field::RuneArmed]?"armed":"arming",s[field::RuneForward],s[field::RuneRight]);
        if(s[field::ReplySlot]>0) {
            ImGui::Text("Reply for actor row %.0f",s[field::ReplySlot]-1);
            if(s[field::PreviousProbe]==static_cast<float>(SenseKind::Cover))
                ImGui::Text("Cover   left %.2f   here %.2f   right %.2f",s[field::CoverLeft],s[field::CoverHere],s[field::CoverRight]);
            else ImGui::Text("Positive effect   %s   |   Negative effect   %s",s[field::Positive]?"yes":"no",s[field::Negative]?"yes":"no");
        } else if(s[field::ReplyStatus]<0)ImGui::TextDisabled("Contact unavailable");
        if(s[field::TerrainKind]>0) {
            constexpr std::array status{"None","Ready","No support","Pending","Unreachable","Busy","Out of range","Stale"};
            ImGui::Text("Terrain response   %s   |   %s",kinds.at(static_cast<unsigned>(s[field::TerrainKind])),
                status.at(static_cast<unsigned>(s[field::TerrainStatus])));
            if(s[field::RouteLength]>0)ImGui::Text("Route length   %.2f m",s[field::RouteLength]);
        }
        ImGui::EndTabItem();
    }
    if(trace.output.typed_clocked && !field_model && ImGui::BeginTabItem("Typed inputs")) {
        static ImGuiTextFilter filter;filter.Draw("Find typed input");
        auto packet=std::make_unique<TypedPacket>();encode_typed_observation(trace.observation,*packet);
        const auto &schema=typed_feature_schema();std::vector<unsigned> visible;
        for(unsigned i=0;i<schema.size();++i) if(filter.PassFilter(schema[i].name.c_str())) visible.push_back(i);
        ImGui::Text("%u encoded columns; scalars occupy independent real columns",typed_input_columns);
        if(ImGui::BeginTable("Typed input values",6,ImGuiTableFlags_RowBg|ImGuiTableFlags_ScrollY|ImGuiTableFlags_SizingStretchProp,ImVec2(0,350))) {
            for(const char *name:{"Feature","Type","Real","Imaginary","Magnitude","Phase rad"}) ImGui::TableSetupColumn(name);
            ImGui::TableHeadersRow();ImGuiListClipper clipper;clipper.Begin(static_cast<int>(visible.size()));
            constexpr std::array kinds{"Scalar","Boolean","Angle","Vector","Pool","Timer","Category","Identity","Terrain","Padding"};
            while(clipper.Step()) for(int row=clipper.DisplayStart;row<clipper.DisplayEnd;++row) {
                const unsigned i=visible[row];const auto &f=schema[i];const auto z=(*packet)[i];
                ImGui::TableNextRow();ImGui::TableNextColumn();ImGui::TextUnformatted(f.name.c_str());
                ImGui::TableNextColumn();ImGui::TextUnformatted(kinds[static_cast<unsigned>(f.kind)]);
                ImGui::TableNextColumn();ImGui::Text("%+.5f",z.real());ImGui::TableNextColumn();ImGui::Text("%+.5f",z.imag());
                ImGui::TableNextColumn();ImGui::Text("%.5f",std::abs(z));ImGui::TableNextColumn();
                if(f.real || std::abs(z)==0) ImGui::TextDisabled("--");else ImGui::Text("%+.5f",typed_feature_phase(f.kind,z));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }
    if(field_model && ImGui::BeginTabItem("Activations")) {
        ImGui::TextWrapped("Field uses SiLU in its dense layers. Its memory uses real sigmoid gates and radial tanh on complex pairs. Both components share each gate. The two slower layers learn their own update periods.");
        ImGui::EndTabItem();
    }
    if(trace.output.typed_clocked && !field_model && ImGui::BeginTabItem("Activations")) {
        ImGui::TextWrapped("Typed inputs reach the first learned projection directly. Each dense stage contains parallel activation groups; real LSTM gates scale both components together.");
        constexpr std::array widths{768U,512U,512U,384U};
        for(unsigned i=0;i<widths.size();++i) ImGui::BulletText("Dense %u (%u): %u radial tanh, %u split SiLU, %u CReLU, %u cardioid, %u linear",
            i+1,widths[i],widths[i]/4,widths[i]/4,widths[i]/4,widths[i]/8,widths[i]/8);
        ImGui::TextWrapped("Radial tanh retains its preactivation phase. SiLU and CReLU learn component-sensitive patterns; cardioid gates magnitude by phase. Linear groups preserve an unrectified feature path. Cardioid uses a smooth origin regularization.");
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}
}

void draw_combat_inspector(CombatInspectorState &state, const World &world, Handle selected, bool visible,
                           const Camera &camera, float right_inset, AppRuntime *runtime) {
    const auto *bot = world.inspect(selected);
    const bool ai_actor = bot && bot->ai && bot->controller == Controller::SquadAI;
    state.select(ai_actor ? selected : Handle{});
    const bool field_bot = ai_actor && bot->role == ActorRole::Field;
    auto *learner = bot ? world.combat_ai_controller(bot->faction) : nullptr;
    unsigned model = 0;
    const auto *profile = field_bot && learner && world.combat_mode(bot->faction) != Mode::Off ?
        learner->profile(bot->base, model) : nullptr;
    for (auto *candidate : world.combat_ai_controllers())
        candidate->inspect_actor(candidate == learner && profile && visible ? selected.ref : 0);
    if (!ai_actor || !visible)
        return;

    if(runtime) {
        draw_content_combat_inspector(state,world,*bot,profile,profile?learner->inspection():nullptr,learner,*runtime,right_inset);
        if(state.drawing)draw_combat_target_overlay(world,*bot,camera,state.requests);
        return;
    }

    const auto display = ImGui::GetIO().DisplaySize;
    const auto font = ImGui::GetFontSize();
    const float margin = font * .7f, top = std::max(6.4f * font, display.y * .18f);
    const float panel_width = std::min(font * 25.f, display.x * .41f);
    const bool sandbox = right_inset > 0.f;
    const float bottom_space = sandbox ? 2.f * margin : 4.5f * font;
    ImGui::SetNextWindowPos({sandbox ? display.x - margin - right_inset : margin, top}, ImGuiCond_FirstUseEver,
                           {sandbox ? 1.f : 0.f, 0.f});
    ImGui::SetNextWindowSize({panel_width, std::max(125.f, display.y - top - bottom_space)}, ImGuiCond_FirstUseEver);
    const bool open = ImGui::Begin("Bot decisions", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    if (open) {
        ImGui::TextWrapped("%s  %s", world.chat_speaker(*bot).c_str(), format_ref_id(selected.ref).c_str());
        help("Native actor name and lifetime identity currently being inspected. Neural values below are from its most recently completed saved decision.");
        if (ImGui::Button(state.drawing ? "Debug: on###TargetingDebug" : "Debug###TargetingDebug"))
            state.drawing = !state.drawing;
        ImGui::SameLine();
        ImGui::TextDisabled(state.drawing ? "Live targeting overlay" : "Draw targeting overlay");
        help("Draw this AI's native search volume and retained contact slots. Resets off whenever the selected actor changes.");
        const auto *trace = profile ? learner->inspection() : nullptr;
        if (state.drawing) {
            update_combat_request_debug(state.requests, world, *bot);
            draw_combat_request_details(state.requests, world, *bot);
            draw_combat_target_details(world, *bot, trace, state.show_empty_slots);
        }
        if (!profile) {
            ImGui::TextWrapped("This bot uses scripted combat.");
        } else if (!trace) {
            ImGui::TextWrapped("Waiting for this bot's next neural decision. Resume the battle if paused.");
        } else if(trace->autonomous) {
            autonomous_details(*trace,learner->field_policy());
        } else {
            ImGui::TextDisabled("Tick %llu  |  %.2fs ago  |  %s", static_cast<unsigned long long>(trace->tick),
                                (world.stats().ticks - trace->tick) * limits::step, trace->gpu ? "GPU" : "CPU");
            help("The last completed decision captured for this bot. Idle bots can go without a neural decision.");
            const auto chosen = intent_names[static_cast<unsigned>(action_intent(*profile, trace->action))];
            ImGui::Text("Action: %.*s", static_cast<int>(chosen.size()), chosen.data());
            help("This is the action selected by the policy. Native rules still resolve it.");
            const auto &mount_input = trace->input.observation;
            if (mount_input[OwnMountCasting])
                ImGui::TextColored({.95f, .81f, .46f, 1}, "Mounting  %.1f s", mount_input[OwnMountRemaining] * 3.f);
            else
                ImGui::TextColored(mount_input[OwnMounted] ? ImVec4{.65f,.91f,.62f,1} : ImVec4{.75f,.79f,.83f,1},
                                   "%s", mount_input[OwnMounted] ? "Mounted" : "On foot");
            help("Mount state saved with this decision, before the selected action is resolved.");
            for (unsigned slot = 0; slot < observed_contact_count; ++slot)
                if (trace->current_target && trace->contacts[slot] == trace->current_target) {
                    const auto *row = mount_input.data() + contact_offset(slot);
                    ImGui::Text("Target: %s%s", row[ContactMounted] ? "Mounted" : row[ContactMountCasting] ? "Mounting" : "On foot",
                                row[Visible] ? "" : " (last seen)");
                    help("Current target's last observed native mount state. Last seen indicates retained memory rather than a live observation.");
                    break;
                }
            if (terrain_sense(trace->request.kind))
                ImGui::Text("Request %s  %s", terrain_request_names[terrain_kind_index(trace->request.kind)],
                            terrain_target_names[static_cast<unsigned>(trace->request.slot)]);
            else if (trace->request.target)
                ImGui::Text("Request: %s  %s", trace->request.kind == SenseKind::Effects ? "Effects" : "Cover",
                            format_ref_id(trace->request.target).c_str());
            else
                ImGui::TextDisabled("Request: %s", trace->sense < sense_actions ? "Skip" : "Unavailable");
            help("Inspection request selected by this saved model decision. Effects inspect a contact's buffs/debuffs, Cover probes that contact, and Floor/Route/View query native geometry.");
            if (ImGui::BeginTabBar("Decision details")) {
                if (ImGui::BeginTabItem("Outputs")) {
                    outputs(*trace, *profile, learner->independent_aim());
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Target")) {
                    focus_outputs(*trace);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Inputs")) {
                    const auto &input = trace->input.observation;
                    const auto &layout = network_layout(combat_model(learner->weight_set()).size);
                    ImGui::TextDisabled("Saved model inputs — one channel per row");
                    help("Values belong to the completed decision. Complex components are grouped using the actual encoder layout; independent real channels stay scalar. Retained hidden contacts use their last observed data.");
                    draw_combat_perception_inputs(*trace);
                    scalars(input, layout, "Self and attack timing", 0, 26);
                    scalars(input, layout, "Current engagement", 26, Health);
                    scalars(input, layout, "Resources, aim and footing", Health, ProjectileThreat);
                    scalars(input, layout, "Incoming projectile", ProjectileThreat, ObjectiveRight);
                    scalars(input, layout, "Objectives and contacts", ObjectiveRight, CoverHere);
                    scalars(input, layout, "Cover and abilities", CoverHere, OwnFaction);
                    scalars(input, layout, "Faction and inspection reply", OwnFaction, RuneHoldRemaining);
                    if (trace->terrain_sensing)
                        terrain_inputs(input, layout);
                    ground_effects(input, world, layout);
                    if (begin_values("Native target alignment")) {
                        value_row(layout.full_complex ? "Target yaw phase (engagement)" : "Reserved target-yaw scalar",
                                  layout.full_complex ? input[TargetYawCos] : 0.f,
                                  "This encoder column receives the unit target-yaw phase in Full Complex. Real-valued models fix the legacy scalar column to zero and use the dedicated circular observations.",
                                  layout.full_complex ? std::optional{input[TargetYawSin]} : std::nullopt, bot_ui::Form::Polar);
                        value_row("Target pitch error", input[TargetPitchError], "Native pitch error toward the current target divided by pi. Positive looks up. This bounded pitch error is a scalar, not a circular yaw phase.");
                        ImGui::EndTable();
                    }
                    std::array<const char *, classes> class_names{};
                    for (const auto &[base, unit] : world.catalog().units) {
                        unsigned class_index = 0;
                        if (learner->profile(base, class_index))
                            class_names[class_index] = unit.name.c_str();
                    }
                    contacts(*trace, class_names, 0);
                    contacts(*trace, class_names, contacts_per_side);
                    if (learner->observes_neutrals())
                        contacts(*trace, class_names, contact_count);
                    effects(input, PositiveEffects, "Own buffs");
                    effects(input, NegativeEffects, "Own debuffs");
                    effects(input, SensePositiveEffects, "Inspected buffs");
                    effects(input, SenseNegativeEffects, "Inspected debuffs");
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Layers")) {
                    network_layers(*trace, network_layout(combat_model(learner->weight_set()).size));
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
    }
    ImGui::End();
    if (state.drawing)
        draw_combat_target_overlay(world, *bot, camera, state.requests);
}
} // namespace curved
