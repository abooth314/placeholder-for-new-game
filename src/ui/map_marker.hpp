#pragma once
#include "sim/world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <imgui.h>

namespace curved {

inline constexpr float minimap_scale = 1.12f;
inline constexpr float minimap_player_scale = 1.25f;

inline float sandbox_minimap_size(float font, ImVec2 display) {
    return std::min({font * 8.6f, display.x * .2f, display.y * .24f}) * minimap_scale;
}

template<class Projection, class FactionColor>
void draw_minimap_actors(ImDrawList &draw, const World &world, Handle spectator, int viewer_team,
                         const Projection &project, float radius, const FactionColor &faction_color) {
    const auto viewer = spectator ? spectator : world.possessed();
    if (const auto *actor = world.inspect(viewer))
        viewer_team = actor->faction;

    constexpr auto white = IM_COL32(255, 255, 255, 255);
    const int count = static_cast<int>(world.faction_count());
    const bool has_team = world.valid_faction(viewer_team);
    std::array<ImU32, max_factions> colors{};
    for (int faction = 0; faction < count; ++faction) {
        bool neutral = world.relation(viewer_team, faction) == 0;
        if (!has_team) {
            // In free view, use white for factions neutral to every other side.
            neutral = count > 1;
            for (int other = 0; other < count; ++other) {
                if (other != faction && world.relation(other, faction) != 0) {
                    neutral = false;
                    break;
                }
            }
        }
        colors[faction] = neutral ? white : faction_color(faction);
    }

    for (const auto handle : world.actors()) {
        const auto *actor = world.inspect(handle);
        if (!actor || handle == viewer || !world.visible_to_player(*actor, viewer_team, spectator))
            continue;
        const auto center = project(actor->position);
        const auto ink = world.valid_faction(actor->faction) ? colors[actor->faction] : white;
        draw.AddCircleFilled(center, radius + .85f, IM_COL32(13, 22, 32, 255), 10);
        draw.AddCircleFilled(center, radius, ink, 10);
    }
}

template<class Projection>
void draw_player_marker(ImDrawList &draw, const h3::Space &space, h3::Vec feet, double yaw,
                        const Projection &project, float scale) {
    const auto center = project(feet);
    const auto ahead = project(space.offset(feet, 0, 0, 2., yaw));
    float dx = ahead.x - center.x, dy = ahead.y - center.y;
    if (space.spherical()) {
        // Near the atlas antipode one side of the finite difference can
        // cross the chart seam. Prefer the locally continuous sample.
        const auto behind = project(space.offset(feet, 0, 0, -2., yaw));
        const float bx = center.x - behind.x, by = center.y - behind.y;
        if (std::hypot(bx, by) < std::hypot(dx, dy)) {
            dx = bx;
            dy = by;
        }
    }
    const float length = std::hypot(dx, dy);
    if (length < .0001f) {
        draw.AddCircleFilled(center, 2.6f * scale, IM_COL32(255, 242, 190, 255));
        return;
    }
    const ImVec2 forward{dx / length * scale, dy / length * scale};
    const ImVec2 tip{center.x + forward.x * 5.2f, center.y + forward.y * 5.2f};
    const ImVec2 back{center.x - forward.x * 3.3f, center.y - forward.y * 3.3f};
    const ImVec2 left{back.x - forward.y * 3.4f, back.y + forward.x * 3.4f};
    const ImVec2 right{back.x + forward.y * 3.4f, back.y - forward.x * 3.4f};
    draw.AddTriangleFilled(tip, left, right, IM_COL32(255, 242, 190, 255));
    draw.AddTriangle(tip, left, right, IM_COL32(13, 22, 32, 255), 1.2f * scale);
}

} // namespace curved
