#include "ui/combat_target_debug.hpp"
#include "ui/combat_signal.hpp"
#include "ui/combat_request_debug.hpp"
#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include "ui/native_debug_draw.hpp"
#include "ui/ref_id.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

namespace curved {
namespace {
using namespace combat_ai;
constexpr ImU32 ally_ink = IM_COL32(106, 224, 156, 245), hostile_ink = IM_COL32(255, 113, 110, 245),
                neutral_ink = IM_COL32(124, 191, 250, 245), focus_ink = IM_COL32(255, 223, 122, 255),
                lower_ink = IM_COL32(113, 220, 230, 235), upper_ink = IM_COL32(178, 162, 249, 225);

ImU32 relation_ink(int relation) { return relation > 0 ? ally_ink : relation < 0 ? hostile_ink : neutral_ink; }
const char *relation_name(int relation) { return relation > 0 ? "Ally" : relation < 0 ? "Hostile" : "Neutral"; }
double age(std::uint64_t now, std::uint64_t then) { return (now - std::min(now, then)) * limits::step; }
bool seen_at_latest_sample(const Actor &observer, const CombatContactMemory &contact) {
    return !contact.confirmed_dead && observer.combat_search.observation_tick &&
           contact.last_seen == observer.combat_search.observation_tick;
}
std::string slot_name(unsigned slot) {
    char name[12];
    std::snprintf(name, sizeof(name), "S%02u", slot + 1);
    return name;
}

void hint(const char *text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("%s", text);
}

void colored_label(ImU32 color, const char *text) {
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(color), "%s", text);
}

std::vector<h3::Vec> lifted(const h3::Space &space, std::span<const h3::Vec> ground, double height) {
    std::vector<h3::Vec> result;
    result.reserve(ground.size());
    for (const auto point : ground)
        result.push_back(space.lift(point, height));
    return result;
}
} // namespace

CombatSearchWire combat_search_wire(const h3::Space &space, const combat_ai::SearchGeometry &geometry) {
    const auto &volume = geometry.volume;
    CombatSearchWire wire;
    // A sphere can clip a requested height interval entirely beyond a normal
    // pole. The native query is empty; do not lift its inverted height bounds.
    if (volume.min_height > volume.max_height || volume.min_radius > volume.max_radius)
        return wire;
    constexpr double epsilon = 1e-7;
    const auto arc = [&](double radius, double half_width) {
        const double circle_radius = space.flat() ? radius :
            space.radius() * std::abs(space.sine(radius / space.radius()));
        const auto panels = std::clamp(static_cast<unsigned>(std::ceil(2 * half_width * circle_radius / .6)), 2U, 768U);
        std::vector<h3::Vec> points;
        points.reserve(panels + 1);
        for (unsigned i = 0; i <= panels; ++i) {
            const double angle = std::lerp(-half_width, half_width, static_cast<double>(i) / panels);
            points.push_back(space.exp(geometry.ground,
                (geometry.frame.north * std::cos(angle) + geometry.frame.east * std::sin(angle)) * radius));
        }
        return points;
    };
    std::vector<std::vector<h3::Vec>> ground;
    if (volume.min_radius > epsilon)
        ground.push_back(arc(volume.min_radius, volume.near_half_width));
    if (volume.max_radius - volume.min_radius > epsilon || volume.min_radius < epsilon)
        ground.push_back(arc(volume.max_radius, volume.far_half_width));
    // A zero inner radius has no near arc. Full-circle footprints have no side
    // boundary at their angular seam, so avoid inventing a pair of radial walls.
    const double near_width = volume.min_radius < epsilon ? volume.far_half_width : volume.near_half_width;
    if (volume.max_radius - volume.min_radius > epsilon &&
        (near_width < std::numbers::pi - epsilon || volume.far_half_width < std::numbers::pi - epsilon)) {
        ground.push_back(native_debug_geodesic(space, geometry.near_left, geometry.far_left));
        ground.push_back(native_debug_geodesic(space, geometry.near_right, geometry.far_right));
    }
    const double lower = geometry.origin_height + volume.min_height, upper = geometry.origin_height + volume.max_height;
    std::vector<h3::Vec> anchors;
    for (const auto &curve : ground) {
        wire.lower.push_back(lifted(space, curve, lower));
        wire.upper.push_back(lifted(space, curve, upper));
        for (unsigned quarter = 0; quarter <= 4; ++quarter) {
            const auto point = curve[(curve.size() - 1) * quarter / 4];
            if (std::ranges::none_of(anchors, [&](h3::Vec other) { return space.dist(point, other) < 1e-5; }))
                anchors.push_back(point);
        }
    }
    for (const auto base : anchors)
        wire.uprights.push_back(native_debug_geodesic(space, space.lift(base, lower), space.lift(base, upper)));
    const double bearing_length = std::clamp(volume.max_radius * .18, 1., 5.);
    const auto tip = space.exp(geometry.ground, geometry.frame.north * bearing_length);
    wire.bearing = lifted(space, native_debug_geodesic(space, geometry.ground, tip), geometry.origin_height + .08);
    // Arrowhead legs use the native transported ground frame at the tip.
    const auto tip_frame = space.transport_frame(geometry.ground, tip, geometry.frame);
    for (const double side : {-1., 1.}) {
        const auto wing = space.exp(tip, tip_frame.north * (-bearing_length * .22) + tip_frame.east * (side * bearing_length * .12));
        wire.bearing.push_back(space.lift(wing, geometry.origin_height + .08));
        wire.bearing.push_back(space.lift(tip, geometry.origin_height + .08));
    }
    return wire;
}

void draw_combat_perception_outputs(const combat_ai::DecisionTrace &trace) {
    using namespace combat_ai;
    if (!trace.perception || !ImGui::CollapsingHeader("Search and slot retention"))
        return;
    const auto &choice = *trace.perception;
    ImGui::TextWrapped("Requested controls from this saved decision. The debug wireframe shows the last executed sweep.");
    if (ImGui::BeginTable("Search policy", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Control");
        ImGui::TableSetupColumn("Mean");
        ImGui::TableSetupColumn("Requested");
        ImGui::TableHeadersRow();
        constexpr std::array labels{"Near arc", "Far arc", "Center direction", "Relative heights"};
        for (unsigned row = 0; row < labels.size(); ++row) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(labels[row]);
            hint(row < 2 ? "Magnitude sets radius (up to 500 m). Reversed near/far radii prioritize farther contacts. Phase zero means full-circle coverage; half-width is pi minus absolute phase." :
                 row == 2 ? "Forward + i right relative to the scan body's heading. Magnitude is discarded; a near-zero vector preserves the prior direction." :
                            "Real and imaginary entries hold lower and upper normal-height controls, each scaled by 60 m. Height biases lower normally, higher when reversed, within at most 5 m of distance priority.");
            for (const auto *controls : {&trace.output.search, &choice.search}) {
                ImGui::TableNextColumn();
                bot_ui::text((*controls)[row * 2], (*controls)[row * 2 + 1],
                             row < 3 ? bot_ui::Form::Polar : bot_ui::Form::Rectangular);
                bot_ui::hint(row < 2 ? "Magnitude encodes radius / 500 m; phase encodes half-width 180° minus absolute phase. These are the model's arc controls, not the area's center bearing." :
                    row == 2 ? "Unit phase points the scan relative to the body. Positive degrees turn right; decoding ignores magnitude." :
                    "Real is the lower-height control and imaginary is the upper-height control, each in units of 60 m.");
            }
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Retention choices bind the actor IDs saved with this decision.");
    if (ImGui::BeginTable("Retention policy", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Slot");
        ImGui::TableSetupColumn("Description");
        ImGui::TableSetupColumn("Actor");
        ImGui::TableSetupColumn("Score");
        ImGui::TableSetupColumn("Choice");
        ImGui::TableHeadersRow();
        for (unsigned slot = 0; slot < observed_contact_count; ++slot) {
            const auto ref = choice.contacts[slot];
            const int relation = ref && trace.contacts[slot] == ref ?
                static_cast<int>(trace.input.observation[contact_offset(slot) + Relation]) :
                slot < contacts_per_side ? 1 : slot < contact_count ? -1 : 0;
            const auto meaning = "Stable retained slot " + slot_name(slot) +
                ". Keep preserves the last-seen record; Release frees this exact saved actor ID for a later admission. Empty slots have no actor to release.";
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(slot_name(slot).c_str());
            bot_ui::hint(meaning);
            ImGui::TableNextColumn();
            ImGui::TextWrapped("%s", bot_ui::contact(slot, relation).c_str());
            bot_ui::hint(meaning);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(ref ? format_ref_id(ref).c_str() : "Empty");
            bot_ui::hint(meaning);
            ImGui::TableNextColumn();
            ImGui::Text("%.5g", static_cast<double>(trace.output.retention[slot]));
            bot_ui::hint("Retention logit: higher values favor keeping a contact. Learn samples release choices; this is not a target score or probability.");
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(!ref ? "Empty" : choice.release_mask & (1U << slot) ? "Release" : "Keep");
            bot_ui::hint(meaning);
        }
        ImGui::EndTable();
    }
}

void draw_combat_perception_inputs(const combat_ai::DecisionTrace &trace) {
    using namespace combat_ai;
    if (!ImGui::TreeNode("Search, heading, mount and water inputs"))
        return;
    constexpr std::array labels{"Target yaw cosine", "Target yaw sine", "Look yaw cosine", "Look yaw sine",
        "Near arc real", "Near arc imaginary", "Far arc real", "Far arc imaginary", "Direction real", "Direction imaginary",
        "Lower height control", "Upper height control", "Sweep age", "Sweep due", "Allied slot occupancy", "Hostile slot occupancy",
        "Neutral slot occupancy", "Allies found", "Hostiles found", "Neutrals found", "Allies admitted", "Hostiles admitted",
        "Neutrals admitted", "Allies deferred", "Hostiles deferred", "Neutrals deferred", "Mounted", "Mounting",
        "Mount cast time left", "Mount available", "Water real", "Water imaginary",
        "Friendly actors in search", "Visible enemies in search", "Visible neutrals in search"};
    static_assert(labels.size() == ObservationFeatures - TerrainFeatures);
    constexpr std::array pair_labels{"Near arc", "Far arc", "Search direction", "Lower + i upper height",
        "Sweep age + i due", "Friendly + i enemy occupancy", "Neutral occupancy + i friendlies found",
        "Enemies + i neutrals found", "Friendly + i enemy admissions", "Neutral admissions + i friendly capacity",
        "Enemy + i neutral capacity", "Mounted + i mounting", "Mount cast time + i availability"};
    constexpr std::array meanings{
        "Inner search boundary. Magnitude times 500 m gives ground radius; phase gives half-width 180° minus absolute phase. Zero phase means a full circle. A zero radius starts at the scanner. Reversing near/far radii requests farthest-first admission.",
        "Outer search boundary. Magnitude times 500 m gives ground radius, capped at 500 m. Phase gives half-width 180° minus absolute phase. The separate search direction orients the footprint. Native geometry may constrain the executed shape.",
        "Unit complex bearing relative to the scanner's body: 0° forward, positive toward its right. Magnitude is ignored when decoded. A near-zero value preserves the previous valid direction.",
        "One rectangular input with independent lower (real) and upper (imaginary) normal-height bounds. Multiply each by 60 m relative to the scanner's feet. Reversed controls favor higher candidates.",
        "Real: elapsed ticks since the executed sweep divided by 30 plus elapsed ticks. Imaginary: 1 when a new perception decision is due. This is an input pair, not a direction.",
        "Real: occupied friendly-admission slots / 10. Imaginary: occupied enemy-admission slots / 10. Occupancy counts retained identities, including last-seen or known-dead records until release.",
        "Real: occupied neutral-admission slots / 5. Imaginary: newly found friendly actors / 10 in this sweep. These are separate measurements packed into one complex channel.",
        "Real: newly found enemies / 10. Imaginary: newly found neutrals / 5 in this sweep. These admission counters are capacity-limited; the three area counts below are independent of slot capacity.",
        "Real: friendly admissions / 10. Imaginary: enemy admissions / 10 since this sweep began. An admission fills an empty retained slot.",
        "Real: neutral admissions / 5. Imaginary: 1 when the friendly group has no free retained slot. A capacity flag does not reveal unseen actors.",
        "Real: enemy-group capacity flag. Imaginary: neutral-group capacity flag. One means that group has no free retained slots; zero means admission capacity remains.",
        "Real: 1 while riding. Imaginary: 1 during a native mount cast. These independent state flags share one complex input.",
        "Real: remaining mount-cast seconds / 3. Imaginary: 1 when native support, combat, indoor and mode rules permit beginning a mount cast after stopping."};
    static_assert(pair_labels.size() * 2 == search_context_features && meanings.size() == pair_labels.size());
    constexpr const char *heading_help = "Unit complex heading. Real is cosine and imaginary is sine of the angle. Shows magnitude and phase in degrees; this representation remains in use after Fourier aim removal. A zero vector means no heading was supplied.";
    constexpr const char *water_help = "One polar water/breath input. Magnitude 0.5 = dry, 1 = wet/surface, 1.5 = mouth submerged. Angle 0° = empty breath and 90° = full breath. Tiny real values near 90° are floating-point cosine roundoff.";
    const auto &input = trace.input.observation;
    const bool complex = trace.layers.components == 2;
    bot_ui::hint("Each row is one model input channel. Complex channels show both components; polar rows show magnitude and phase in degrees. Some rectangular pairs contain two independent scalar measurements.");
    if (ImGui::BeginTable("Perception observations", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Input", ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        if (complex) {
            bot_ui::value("Target yaw phase", input[TargetYawCos], heading_help, input[TargetYawSin], bot_ui::Form::Polar);
            bot_ui::value("Look yaw phase", input[LookYawCos], heading_help, input[LookYawSin], bot_ui::Form::Polar);
            for (unsigned pair = 0; pair < pair_labels.size(); ++pair) {
                const unsigned first = SearchNearReal + 2 * pair;
                bot_ui::value(pair_labels[pair], input[first], meanings[pair], input[first + 1],
                              pair < 3 ? bot_ui::Form::Polar : bot_ui::Form::Rectangular);
            }
            bot_ui::value("Water and breath", input[OwnWaterReal], water_help, input[OwnWaterImaginary], bot_ui::Form::Polar);
        } else {
            for (unsigned i = 0; i < SearchFriendlyCount - TerrainFeatures; ++i) {
                const char *meaning = i < 4 ? heading_help : i < OwnWaterReal - TerrainFeatures ? meanings[(i - 4) / 2] : water_help;
                bot_ui::value(labels[i], input[TerrainFeatures + i], meaning);
            }
        }
        constexpr std::array count_help{
            "Friendly actors inside the last executed native search footprint, before retained-slot limits. Line of sight is not required for friendlies. The scanner itself is excluded.",
            "Enemies confirmed in line of sight inside the executed footprint, before the ten enemy-slot cap. Hidden or unconfirmed actors do not count. Counts can be a lower bound while budgeted sight refreshes are pending.",
            "Neutral actors confirmed in line of sight inside the executed footprint, before the five neutral-slot cap. Last-seen memory alone never increases this live count. Unknown sight is excluded."};
        for (unsigned group = 0; group < search_count_features; ++group) {
            const auto raw = input[SearchFriendlyCount + group];
            const auto explanation = std::string(count_help[group]) + " Scalar model value is actor count / 384; current count: " +
                                     std::to_string(static_cast<unsigned>(std::lround(raw * search_count_scale))) + ".";
            bot_ui::value(labels[SearchFriendlyCount - TerrainFeatures + group], raw, explanation);
        }
        ImGui::EndTable();
    }
    ImGui::TreePop();
}

void draw_combat_target_details(const World &world, const Actor &actor, const DecisionTrace *trace,
                                bool &show_empty_slots) {
    using namespace combat_ai;
    if (!ImGui::CollapsingHeader("Targeting debug", ImGuiTreeNodeFlags_DefaultOpen))
        return;
    ImGui::TextWrapped("Rings: physical actors. Small markers: last seen.");
    hint("This debug overlay can show a retained actor's physical position even when the AI cannot currently see it. It does not feed that position into the model.");
    colored_label(ally_ink, "Ally");
    ImGui::SameLine();
    colored_label(hostile_ink, "Hostile");
    ImGui::SameLine();
    colored_label(neutral_ink, "Neutral");
    ImGui::SameLine();
    colored_label(focus_ink, "Focus");
    ImGui::TextDisabled("Solid: seen at latest sample. Dashed: stale.");
    const auto now = world.stats().ticks;
    const auto &search = actor.combat_search;
    if (search.geometry) {
        const auto &volume = search.geometry->volume;
        ImGui::Text("Sweep #%llu   %.2fs ago", static_cast<unsigned long long>(search.scan_serial), age(now, search.sweep_tick));
        hint("Serial and simulation age of the last executed search volume. Requested controls from a later model decision can still be pending.");
        hint("The wireframe stays at the recorded scan origin and body heading. It does not move with the actor between sweeps.");
        ImGui::Text("Radii %.2f - %.2f m", volume.min_radius, volume.max_radius);
        hint("Executed inner and outer ground-distance bounds in native metres. Native geometry can shorten a requested radius.");
        ImGui::Text("Fill slots: %s", volume.farthest_first ? "farthest first" : "nearest first");
        hint("Admission priority requested by ordering the near/far radius controls. Occupied retained slots do not reorder or evict themselves.");
        ImGui::TextDisabled("Height: %s (up to 5 m distance bias)", volume.highest_first ? "higher first" : "lower first");
        ImGui::Text("Near %.1f deg   Far %.1f deg", volume.near_half_width * 360. / std::numbers::pi,
                    volume.far_half_width * 360. / std::numbers::pi);
        hint("These are full angular widths. Phase zero decodes to a full 360-degree arc.");
        ImGui::Text("Height %+.2f to %+.2f m | Bearing %+.1f deg", volume.min_height, volume.max_height,
                    std::arg(volume.direction) * 180. / std::numbers::pi);
        hint("Normal-height bounds are relative to the scan actor's feet. Bearing is relative to its body heading at that scan.");
        if (volume.min_height > volume.max_height)
            ImGui::TextDisabled("Empty height interval after native bounds.");
        colored_label(lower_ink, "Lower bound");
        ImGui::SameLine();
        colored_label(upper_ink, "Upper bound");
        if (ImGui::TreeNode("Scan details")) {
            const auto &space = world.terrain().space();
            ImGui::Text("Origin now %.2f m from body", space.dist(search.geometry->origin, actor.position));
            hint("Native distance the body has moved from the recorded scan origin. The wireframe and census still use that executed footprint until the next sweep.");
            ImGui::Text("Candidates %u/%u/%u  Admitted %u/%u/%u", search.found[0], search.found[1], search.found[2],
                        search.admitted[0], search.admitted[1], search.admitted[2]);
            hint("Counts are allies / hostiles / neutrals from the recorded sweep. Admission can be limited by occupied slots and sight checks.");
            ImGui::Text("Deferred candidates %u/%u/%u", search.deferred[0], search.deferred[1], search.deferred[2]);
            hint("Friendly/enemy/neutral capacity flags: one means that group has no free retained slot. This does not imply a hidden actor was discovered.");
            ImGui::Text("In shape: %u friendly / %u visible enemy / %u visible neutral", search.area_count[0], search.area_count[1], search.area_count[2]);
            hint("Current confirmed actors inside this executed native shape, before retained-slot caps. Friendlies need no LOS; enemies and neutrals require current sight proofs. Pending sight checks can make their counts lower bounds.");
            ImGui::TreePop();
        }
    } else {
        ImGui::TextDisabled("No executed search sweep recorded for this AI.");
    }
    if (search.pending && (search.geometry || search.decision_tick || trace))
        ImGui::TextDisabled("Search update pending the next sweep.");
    if (search.observation_tick)
        ImGui::TextDisabled("Latest observation %.2fs ago", age(now, search.observation_tick));
    if (actor.target) {
        ImGui::Text("Current focus  %s", format_ref_id(actor.target.ref).c_str());
        if (std::ranges::none_of(actor.combat_contacts, [&](const auto &record) { return record.ref == actor.target.ref; }))
            ImGui::TextDisabled("Focus is outside the retained slots.");
    } else
        ImGui::TextDisabled("Current focus  none");
    if (trace) {
        ImGui::TextDisabled("Model snapshot: tick %llu, %.2fs ago", static_cast<unsigned long long>(trace->tick), age(now, trace->tick));
        hint("The Inputs and Target tabs describe this completed model decision. Its slot occupants can differ from the current retained list below.");
        if (trace->current_target != actor.target.ref)
            ImGui::TextDisabled("Snapshot focus  %s", trace->current_target ? format_ref_id(trace->current_target).c_str() : "none");
    }

    const auto count = std::min<std::size_t>(actor.combat_contacts.size(), observed_contact_count);
    unsigned occupied = 0;
    for (std::size_t i = 0; i < count; ++i)
        occupied += actor.combat_contacts[i].ref != 0;
    ImGui::Text("Retained slots: %u / %u", occupied, observed_contact_count);
    hint("Slots keep their identity through range, sight and relationship changes. Empty entries are available for admission. Only a policy release removes a retained contact.");
    ImGui::SameLine();
    ImGui::Checkbox("Empty slots", &show_empty_slots);
    hint("Show all native slots, including empty rows. Occupied slots keep their original labels and order in both views.");
    ImGui::BeginChild("Retained slots", {0, ImGui::GetFontSize() * 9.f}, ImGuiChildFlags_Borders);
    if (ImGui::BeginTable("Contact slots", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Slot", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 2.5f);
        ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Retained actor", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("Observation", ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableHeadersRow();
        for (unsigned slot = 0; slot < observed_contact_count; ++slot) {
            const auto *contact = slot < count ? &actor.combat_contacts[slot] : nullptr;
            if ((!contact || !contact->ref) && !show_empty_slots)
                continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(slot_name(slot).c_str());
            bot_ui::hint("Stable observation slot. Slot labels stay in numerical order and keep their identity until the policy releases the actor.");
            ImGui::TableNextColumn();
            const int current_relation = contact && contact->ref ? world.relation(actor.faction, contact->faction) :
                slot < contacts_per_side ? 1 : slot < contact_count ? -1 : 0;
            ImGui::TextWrapped("%s", bot_ui::contact(slot, current_relation).c_str());
            bot_ui::hint("Current relationship followed by the slot's number within its original admission group. The S label remains stable when diplomacy changes.");
            if (!contact || !contact->ref) {
                ImGui::TableNextColumn();
                ImGui::TextDisabled("Empty");
                bot_ui::hint("No retained actor. The model's contact record is padded with zeros and cannot be targeted or released.");
                ImGui::TableNextColumn();
                continue;
            }
            const auto *physical = world.inspect(world.resolve(contact->ref));
            const bool seen = seen_at_latest_sample(actor, *contact);
            const int relation = world.relation(actor.faction, contact->faction);
            ImGui::TableNextColumn();
            ImGui::PushTextWrapPos(0.f);
            colored_label(relation_ink(relation), format_ref_id(contact->ref).c_str());
            ImGui::PopTextWrapPos();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                ImGui::SetTooltip("%s. %s", relation_name(relation), physical ?
                    "Physical actor exists; the ring follows its actual feet." : "Physical actor removed; its last observed marker remains.");
            if (actor.target.ref == contact->ref) {
                ImGui::SameLine();
                colored_label(focus_ink, "*");
                bot_ui::hint("This retained actor is the bot's current native target.");
            }
            ImGui::TableNextColumn();
            if (contact->confirmed_dead)
                ImGui::TextUnformatted("Known dead");
            else if (seen)
                ImGui::Text("Seen %.2fs ago", age(now, contact->last_seen));
            else
                ImGui::Text("Stale %.2fs", age(now, contact->last_seen));
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                ImGui::SetTooltip("Last seen %.2fs ago. Last successful sample %.2fs ago.",
                    age(now, contact->last_seen), age(now, contact->sampled));
            if (!physical) {
                ImGui::TextDisabled("Removed");
                hint("A removed physical actor can keep its last observed contact record until the policy releases the saved lifetime ID.");
            }
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
    ImGui::Separator();
}

void draw_combat_target_overlay(const World &world, const Actor &actor, const Camera &camera,
                                CombatRequestDebugState &requests) {
    using namespace combat_ai;
    const auto display = ImGui::GetIO().DisplaySize;
    NativeDebugDraw draw(*ImGui::GetBackgroundDrawList(), camera, static_cast<int>(std::round(display.x)),
                         static_cast<int>(std::round(display.y)), ImGui::GetFontSize() / 20.f);
    const auto &space = world.terrain().space();
    bool at_scan_origin = false;
    if (actor.combat_search.geometry) {
        const auto wire = combat_search_wire(space, *actor.combat_search.geometry);
        for (const auto &line : wire.lower)
            draw.curve(line, lower_ink);
        for (const auto &line : wire.upper)
            draw.curve(line, upper_ink);
        for (const auto &line : wire.uprights)
            draw.curve(line, IM_COL32(173, 201, 239, 230), 1.35f);
        draw.curve(wire.bearing, focus_ink, 1.8f);
        at_scan_origin = space.dist(actor.position, actor.combat_search.geometry->origin) < .4;
        if (!at_scan_origin)
            draw.label(space.offset(actor.combat_search.geometry->origin, 0, .22, 0), "scan origin", lower_ink);
    }
    const double selected_radius = std::max(.9, world.catalog().units.at(actor.base).radius + .25);
    draw.curve(native_debug_foot_ring(space, actor.position, selected_radius), IM_COL32(241, 240, 210, 245), 1.8f);
    draw.label(space.offset(actor.position, 0, .18, 0), at_scan_origin ? "selected AI / scan origin" : "selected AI",
                IM_COL32(241, 240, 210, 245));
    const auto count = std::min<std::size_t>(actor.combat_contacts.size(), observed_contact_count);
    bool focus_in_slots = false;
    for (unsigned slot = 0; slot < count; ++slot) {
        const auto &contact = actor.combat_contacts[slot];
        if (!contact.ref)
            continue;
        const auto *physical = world.inspect(world.resolve(contact.ref));
        const bool seen = seen_at_latest_sample(actor, contact);
        const auto color = relation_ink(world.relation(actor.faction, contact.faction));
        const auto name = slot_name(slot);
        const bool focus = actor.target.ref == contact.ref;
        focus_in_slots = focus_in_slots || focus;
        if (physical) {
            const double radius = std::max(.72, world.catalog().units.at(physical->base).radius + .15);
            draw.curve(native_debug_foot_ring(space, physical->position, radius), color, 1.8f, !seen);
            if (focus)
                draw.curve(native_debug_foot_ring(space, physical->position, radius + .22), focus_ink, 2.f);
            draw.label(space.offset(physical->position, 0, .12, 0), name + (focus ? " / focus" : ""), color);
        }
        if ((!seen || !physical) && space.valid(contact.point) && (!physical || space.dist(contact.point, physical->position) > .8)) {
            auto label = name + " last seen";
            if (contact.confirmed_dead)
                label += " / known dead";
            draw.curve(native_debug_foot_ring(space, contact.point, .30), color, 1.2f, true);
            draw.label(space.offset(contact.point, 0, .12, 0), label, color);
        }
    }
    if (actor.target && !focus_in_slots)
        if (const auto *target = world.inspect(actor.target)) {
            const double radius = std::max(.9, world.catalog().units.at(target->base).radius + .25);
            draw.curve(native_debug_foot_ring(space, target->position, radius), focus_ink, 2.f);
            draw.label(space.offset(target->position, 0, .12, 0), "focus / outside slots", focus_ink);
        }
    update_combat_request_debug(requests, world, actor);
    draw_combat_request_overlay(requests, world, actor, draw);
}
} // namespace curved
