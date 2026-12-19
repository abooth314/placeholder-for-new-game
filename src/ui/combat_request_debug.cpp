#include "ui/combat_request_debug.hpp"
#include "sim/world.hpp"
#include "ui/native_debug_draw.hpp"
#include "ui/ref_id.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace curved {
namespace {
using namespace combat_ai;
constexpr ImU32 route_ink = IM_COL32(255, 171, 66, 250), sample_ink = IM_COL32(255, 244, 185, 255),
                effects_ink = IM_COL32(255, 115, 226, 250);
constexpr std::array reply_names{"None", "Ready", "No support", "Pending", "Unreachable", "Busy", "Out of range", "Stale"};
static_assert(reply_names.size() == static_cast<unsigned>(TerrainReply::Count));
double age(std::uint64_t now, std::uint64_t tick) { return (now - std::min(now, tick)) * limits::step; }
bool same(h3::Vec a, h3::Vec b) { return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z; }
void help(const char *text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("%s", text);
}
} // namespace

void update_combat_request_debug(CombatRequestDebugState &state, const World &world, const Actor &actor) {
    const auto *reply = actor.combat_terrain ? &*actor.combat_terrain : nullptr;
    if (!reply || reply->request.kind != combat_ai::SenseKind::Route) {
        state.reset();
        return;
    }
    if (state.actor == actor.handle && state.tick == reply->tick && state.revision == world.geometry_revision() &&
        state.source_revision == reply->request.geometry_revision &&
        state.status == reply->status && state.vertices == reply->route.size() && same(state.goal, reply->goal))
        return;
    state.actor = actor.handle;
    state.tick = reply->tick;
    state.revision = world.geometry_revision();
    state.source_revision = reply->request.geometry_revision;
    state.status = reply->status;
    state.vertices = reply->route.size();
    state.goal = reply->goal;
    state.route = world.combat_route_drawing(actor.handle);
}

double combat_effects_debug_radius(const World &world, const Actor &target) {
    // Outside both the ordinary relation ring and its additional focus ring.
    return std::max(.72, world.catalog().units.at(target.base).radius + .15) + .55;
}

void draw_combat_request_details(const CombatRequestDebugState &state, const World &world, const Actor &actor) {
    const auto *reply = actor.combat_terrain ? &*actor.combat_terrain : nullptr;
    const bool route = reply && reply->request.kind == SenseKind::Route;
    const auto &effects = actor.combat_effects_inspection;
    if ((!route && !effects) || !ImGui::CollapsingHeader("Path and effect requests", ImGuiTreeNodeFlags_DefaultOpen))
        return;
    if (route) {
        const auto status = static_cast<unsigned>(reply->status);
        const auto *name = reply->request.geometry_revision != world.geometry_revision() ? "Stale geometry" : reply_names[status];
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(route_ink), "Route: %s / %.2fs ago", name,
                            age(world.stats().ticks, reply->tick));
        help("Latest native route reply and its simulation age. Pending, stale and unreachable replies are distinct from a successful supported route.");
        ImGui::TextWrapped("Orange: full route. P1-P5: logarithmic reply samples.");
        help("The line traces the recorded solver route on native support surfaces. The markers are its sparse reply points, around 2, 4, 8, 16 and 32 metres. Saved model inputs may refer to an earlier reply. The endpoint diamond is the resolved route goal.");
        if (ImGui::TreeNode("Path request details")) {
            ImGui::Text("Length %.2f m / travel %.2fs", reply->length, reply->travel_time);
            help("Length along the actual native supported route, and its native travel-time estimate. These are not a chart straight line or screen-space distance.");
            ImGui::Text("%zu solver vertices / %zu drawing points", reply->route.size(), state.route.points.size());
            help("Solver vertices describe the native route; drawing points are its bounded, surface-following debug sampling.");
            if (reply->status == TerrainReply::Ready && !state.route.complete) {
                ImGui::TextWrapped("Full drawing unavailable or capped; no line is invented across missing segments.");
                help("The retained route is ready, but native debug sampling did not produce a complete surface trace within its presentation budget.");
            }
            if (reply->request.geometry_revision != world.geometry_revision()) {
                ImGui::TextDisabled("The reply belongs to older geometry.");
                help("Native geometry changed after this reply was calculated. Its saved vertices remain historical data until a fresh request completes.");
            }
            for (unsigned i = 0; i < path_samples; ++i)
                if (reply->path[i]) {
                    ImGui::Text("P%u  %s %.2f m", i + 1, reply->length < (2U << i) ? "Endpoint at" : "Around",
                                std::min(reply->length, static_cast<double>(2U << i)));
                    help("Saved native route sample at approximately 2, 4, 8, 16 or 32 metres along the route, shortened to the endpoint when the route is shorter.");
                }
            ImGui::TextDisabled("Turn and floor-change markers are separate from P1-P5.");
            help("The route reply also supplies its next turn and next floor-height change. These markers are additional channels, not replacements for the five logarithmic route samples.");
            ImGui::TreePop();
        }
    }
    if (effects) {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(effects_ink), "Buff/debuff request %s", format_ref_id(effects->target).c_str());
        help("Lifetime actor ID whose buffs and debuffs were inspected. The magenta ring locates this request's subject.");
        ImGui::TextDisabled("%.2fs ago / reply %s then", age(world.stats().ticks, effects->tick),
                            effects->available ? "available" : "unavailable");
        help("Magenta outer rings with four notches mark the latest effects-inspection target. Both buffs and debuffs are requested together. This records that request's result; it does not claim that effects or visibility are still current.");
    }
}

void draw_combat_request_overlay(const CombatRequestDebugState &state, const World &world, const Actor &actor,
                                 const NativeDebugDraw &draw) {
    const auto &space = world.terrain().space();
    const auto *reply = actor.combat_terrain ? &*actor.combat_terrain : nullptr;
    if (reply && reply->request.kind == SenseKind::Route) {
        std::vector<h3::Vec> raised;
        raised.reserve(state.route.points.size());
        for (const auto point : state.route.points)
            raised.push_back(space.lift(space.ground(point), space.height(point) + .04));
        draw.curve(raised, route_ink, 2.4f);
        if (!state.route.points.empty()) {
            draw.point(state.route.points.front(), route_ink, 5.f, true);
            draw.label(state.route.points.front(), "route start", route_ink);
        }
        if (space.valid(reply->goal)) {
            draw.point(reply->goal, route_ink, 8.f, true);
            const auto status = static_cast<unsigned>(reply->status);
            const std::string label = reply->request.geometry_revision != world.geometry_revision() ? "route end / stale geometry" :
                reply->status == TerrainReply::Ready ? "route end" : std::string("route end / ") + reply_names[status];
            draw.label(reply->goal, label, route_ink);
        }
        if (space.valid(reply->request.point) && (!space.valid(reply->goal) || space.dist(reply->request.point, reply->goal) > .1)) {
            draw.point(reply->request.point, sample_ink, 6.f, true);
            draw.label(reply->request.point, "asked endpoint", sample_ink);
        }
        for (unsigned i = 0; i < path_samples; ++i)
            if (reply->path[i]) {
                char label[48];
                if (reply->length < (2U << i))
                    std::snprintf(label, sizeof(label), "P%u / end", i + 1);
                else
                    std::snprintf(label, sizeof(label), "P%u ~%um", i + 1, 2U << i);
                draw.point(*reply->path[i], sample_ink, 4.5f);
                draw.label(*reply->path[i], label, sample_ink);
            }
        for (unsigned i = path_samples; i < path_points; ++i)
            if (reply->path[i]) {
                draw.point(*reply->path[i], route_ink, 5.5f, true);
                draw.label(*reply->path[i], i == path_samples ? "route turn" : "floor change", route_ink);
            }
    }
    if (const auto &inspection = actor.combat_effects_inspection; inspection && inspection->target) {
        const auto *target = world.inspect(world.resolve(inspection->target));
        if (target) {
            const double radius = combat_effects_debug_radius(world, *target);
            draw.curve(native_debug_foot_ring(space, target->position, radius), effects_ink, 2.2f, !inspection->available);
            const auto base = space.ground(target->position);
            const auto frame = space.frame(base);
            const double scale = space.normal_scale(target->position), height = space.height(target->position) + .025;
            for (const auto direction : {frame.east, frame.north, frame.east * -1, frame.north * -1}) {
                const auto from = space.exp(base, direction * ((radius - .07) / scale));
                const auto to = space.exp(base, direction * ((radius + .16) / scale));
                const std::array notch{space.lift(from, height), space.lift(to, height)};
                draw.curve(notch, effects_ink, 2.2f);
            }
            draw.label(space.offset(target->position, 0, .12, 0), "buffs/debuffs requested", effects_ink);
        } else {
            const auto record = std::ranges::find(actor.combat_contacts, inspection->target, &CombatContactMemory::ref);
            if (record != actor.combat_contacts.end() && space.valid(record->point)) {
                draw.curve(native_debug_foot_ring(space, record->point, .46), effects_ink, 1.6f, true);
                draw.label(record->point, "effects request / removed", effects_ink);
            }
        }
    }
}
} // namespace curved
