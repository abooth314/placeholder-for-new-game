#include "ui/battle_score.hpp"
#include "ui/arena_score.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <limits>
#include <string>

namespace curved {
namespace {
constexpr ImU32 brass = IM_COL32(166, 129, 62, 228);
constexpr ImU32 gold = IM_COL32(248, 205, 115, 255);
constexpr ImU32 pale = IM_COL32(244, 224, 179, 255);

void centered_text(ImDrawList &draw, ImVec2 top, float size, float width, ImU32 ink, const char *text) {
    auto *font = ImGui::GetFont();
    const auto extent = font->CalcTextSizeA(size, FLT_MAX, 0, text);
    const float scale = extent.x > width ? width / extent.x : 1.f;
    const ImVec2 at{top.x - extent.x * scale * .5f, top.y + (1.f - scale) * size * .5f};
    draw.AddText(font, size * scale, {at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 220), text);
    draw.AddText(font, size * scale, at, ink, text);
}

void shield(ImDrawList &draw, ImVec2 center, float size, ImU32 fill) {
    const ImVec2 rim[]{{center.x - size * .43f, center.y - size * .45f},
                       {center.x + size * .43f, center.y - size * .45f},
                       {center.x + size * .35f, center.y + size * .14f},
                       {center.x, center.y + size * .51f},
                       {center.x - size * .35f, center.y + size * .14f}};
    draw.AddConvexPolyFilled(rim, 5, fill);
    draw.AddPolyline(rim, 5, brass, ImDrawFlags_Closed, 1.f);
    draw.AddLine({center.x, center.y - size * .30f}, {center.x, center.y + size * .30f},
                 IM_COL32(255, 239, 195, 155));
}
} // namespace

void draw_battle_score(const World &world, bool paused, ImVec2 controls_end, float right_edge) {
    if (world.arena_match()) {
        draw_arena_score(world, paused, controls_end, right_edge);
        return;
    }
    std::array<int, max_factions> teams{};
    std::array<std::int64_t, max_factions> scores{};
    int count = 0;
    auto lead = std::numeric_limits<std::int64_t>::min();
    for (int team = 0; team < static_cast<int>(world.faction_count()); ++team) {
        teams[count++] = team;
        scores[team] = world.factions()[team].kills;
        lead = std::max(lead, scores[team]);
    }
    if (!count)
        return;

    std::string heading = "Team kills";
    if (paused)
        heading += "   |   Paused";

    const auto display = ImGui::GetIO().DisplaySize;
    const float margin = ImGui::GetFontSize() * .7f;
    const float font = std::min(ImGui::GetFontSize(), display.y * .046f);
    const float padding = font * .34f, gap = font * .22f;
    const float available = std::max(font * 3.f, right_edge - margin);
    const float natural_width = font * 4.65f;
    const int max_columns = std::clamp(static_cast<int>((available - padding * 2 + gap) / (font * 2.55f + gap)),
                                       1, count);
    const int rows = (count + max_columns - 1) / max_columns;
    const int columns = (count + rows - 1) / rows;
    const float cell_width = std::min(natural_width, (available - padding * 2 - (columns - 1) * gap) / columns);
    const float width = columns * cell_width + (columns - 1) * gap + padding * 2;
    const float heading_height = font * 1.10f;
    const float cell_height = font * 1.9f;
    const float height = heading_height + rows * cell_height + (rows - 1) * gap + padding;
    const float left = std::max(margin, std::min((display.x - width) * .5f, right_edge - width));
    const float top = left < controls_end.x + gap ? controls_end.y + gap : margin;
    const ImVec2 origin{std::round(left), std::round(top)};
    const ImVec2 end{origin.x + width, origin.y + height};
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize({width, height});
    constexpr ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##battle-score", nullptr, flags);
    auto &draw = *ImGui::GetWindowDrawList();
    draw.PushClipRect(origin, end);
    draw.AddRectFilled(origin, end, IM_COL32(17, 17, 14, 235), font * .19f);
    draw.AddRect(origin, end, brass, font * .19f);
    centered_text(draw, {(origin.x + end.x) * .5f, origin.y + font * .17f}, font * .76f,
                  width - padding * 2, gold, heading.c_str());

    for (int index = 0; index < count; ++index) {
        const int team = teams[index];
        const auto &faction = world.catalog().factions[team];
        const auto score = scores[team];
        const bool leading = score != 0 && score == lead;
        const auto colored = [&](float alpha) {
            return ImGui::ColorConvertFloat4ToU32({faction.color[0], faction.color[1], faction.color[2], alpha});
        };
        const int row = index / columns;
        const int in_row = std::min(columns, count - row * columns);
        const float inset = (columns - in_row) * (cell_width + gap) * .5f;
        const ImVec2 at{origin.x + padding + inset + (index % columns) * (cell_width + gap),
                        origin.y + heading_height + row * (cell_height + gap)};
        const ImVec2 edge{at.x + cell_width, at.y + cell_height};
        draw.AddRectFilledMultiColor(at, edge, colored(.32f), colored(.32f), colored(.09f), colored(.09f));
        draw.AddRect(at, edge, leading ? gold : IM_COL32(119, 103, 66, 196));
        shield(draw, {at.x + font * .65f, at.y + font * .80f}, font * .79f, colored(1.f));
        const float text_width = cell_width - font * 1.30f;
        const float center = at.x + font * 1.17f + text_width * .5f;
        const auto value = std::to_string(score);
        centered_text(draw, {center, at.y + font * .06f}, font * 1.05f, text_width, leading ? gold : pale,
                      value.c_str());
        centered_text(draw, {center, at.y + font * 1.07f}, font * .67f, text_width, pale, faction.short_name.c_str());
    }
    draw.PopClipRect();
    ImGui::End();
}
} // namespace curved
