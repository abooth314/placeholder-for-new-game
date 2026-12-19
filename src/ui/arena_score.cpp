#include "ui/arena_score.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <string>
#include <vector>

namespace curved {
ArenaPostStatus arena_post_status(const ArenaMatch::Control &control) {
    const float progress =
        control.duration ? std::clamp(float(control.progress) / control.duration, 0.f, 1.f) : 0;
    // An assault on a held post also sets contested. Keep the claimant and its timer visible.
    const auto state = control.attacker >= 0
                           ? (control.owner >= 0 ? ArenaPostState::Assaulted : ArenaPostState::Capturing)
                       : control.contested  ? ArenaPostState::Contested
                       : control.owner >= 0 ? ArenaPostState::Held
                                            : ArenaPostState::Neutral;
    const auto remaining = control.duration - std::min(control.progress, control.duration);
    return {state, progress, unsigned(std::ceil(remaining * limits::step)),
            control.owner >= 0 && !control.contested};
}

namespace {
constexpr ImU32 rim = IM_COL32(157, 129, 78, 245), gold = IM_COL32(245, 207, 133, 255);
constexpr ImU32 pale = IM_COL32(246, 239, 220, 255), muted = IM_COL32(202, 196, 176, 255);
constexpr ImU32 dark = IM_COL32(13, 19, 20, 242), warning = IM_COL32(255, 191, 108, 255);

ImU32 team_ink(const World &world, int team, float light = 1) {
    if (team < 0)
        return muted;
    const auto &color = world.catalog().factions[team].color;
    return ImGui::ColorConvertFloat4ToU32({color[0] * light, color[1] * light, color[2] * light, 1});
}

void text(ImDrawList &draw, ImVec2 at, float size, ImU32 ink, const std::string &label, float width,
          bool centered = true) {
    auto *font = ImGui::GetFont();
    const auto extent = font->CalcTextSizeA(size, FLT_MAX, 0, label.c_str());
    const float fit = std::min(1.f, width / std::max(1.f, extent.x));
    if (centered)
        at.x -= extent.x * fit * .5f;
    at.x = std::round(at.x);
    at.y = std::round(at.y + size * (1 - fit) * .5f);
    draw.AddText(font, size * fit, {at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 255), label.c_str());
    draw.AddText(font, size * fit, at, ink, label.c_str());
}

// Editable native shield and banner geometry; no external artwork or faction substitution.
void crest(ImDrawList &draw, ImVec2 at, float size, ImU32 color) {
    const ImVec2 points[]{{at.x - size * .48f, at.y - size * .52f},
                          {at.x + size * .48f, at.y - size * .52f},
                          {at.x + size * .37f, at.y + size * .15f},
                          {at.x, at.y + size * .59f},
                          {at.x - size * .37f, at.y + size * .15f}};
    draw.AddConvexPolyFilled(points, 5, color);
    draw.AddPolyline(points, 5, gold, ImDrawFlags_Closed, std::max(1.f, size * .07f));
    draw.AddLine({at.x, at.y - size * .32f}, {at.x, at.y + size * .28f}, pale, size * .10f);
    draw.AddLine({at.x - size * .21f, at.y - size * .06f}, {at.x + size * .21f, at.y - size * .06f}, pale,
                 size * .08f);
}

void banner(ImDrawList &draw, ImVec2 at, float size, ImU32 owner, ImU32 claimant, bool contested) {
    draw.AddCircleFilled(at, size * .70f, dark, 20);
    draw.AddCircle(at, size * .67f, owner, 20, std::max(1.5f, size * .13f));
    draw.AddLine({at.x - size * .22f, at.y - size * .48f}, {at.x - size * .22f, at.y + size * .44f}, pale,
                 std::max(1.f, size * .10f));
    draw.AddTriangleFilled({at.x - size * .13f, at.y - size * .46f}, {at.x + size * .51f, at.y - size * .22f},
                           {at.x - size * .13f, at.y + size * .02f}, claimant);
    if (contested) {
        const ImVec2 p{at.x + size * .48f, at.y + size * .42f};
        draw.AddLine({p.x - size * .19f, p.y - size * .19f}, {p.x + size * .19f, p.y + size * .19f}, warning,
                     2);
        draw.AddLine({p.x - size * .19f, p.y + size * .19f}, {p.x + size * .19f, p.y - size * .19f}, warning,
                     2);
    }
}

bool target(const char *id, ImVec2 at, ImVec2 size, bool interactive) {
    if (!interactive)
        return false;
    ImGui::SetCursorScreenPos(at);
    return ImGui::InvisibleButton(id, size);
}

std::string round_line(const ArenaMatch &match, std::uint64_t tick, bool paused) {
    auto line = "Round " + std::to_string(match.round());
    if (match.rules().round_limit != ArenaRules::unlimited)
        line += " / " + std::to_string(match.rules().round_limit);
    if (!match.ready())
        line += match.placement_failed() ? "  |  Deployment full" : "  |  Waiting for teams";
    else if (const int left = match.seconds_left(tick); left != ArenaRules::unlimited) {
        char clock[24];
        std::snprintf(clock, sizeof(clock), "  |  %d:%02d", left / 60, left % 60);
        line += clock;
    }
    if (paused)
        line += "  |  PAUSED";
    return line;
}

void details(const World &world, const ArenaMatch &match, ArenaScoreRequest &request) {
    const auto display = ImGui::GetIO().DisplaySize;
    const float width = std::min(ImGui::GetFontSize() * 23.f, display.x - ImGui::GetFontSize() * 1.4f);
    ImGui::SetNextWindowSize({width, 0});
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, display.y * .8f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                        ImVec2{ImGui::GetFontSize() * .5f, ImGui::GetFontSize() * .4f});
    if (!ImGui::BeginPopup("Arena team details")) {
        ImGui::PopStyleVar();
        return;
    }
    const auto &rules = match.rules();
    ImGui::TextColored(ImVec4{.96f, .81f, .52f, 1}, "Arena standings");
    if (rules.score_limit != ArenaRules::unlimited)
        ImGui::Text("%d points to win", rules.score_limit);
    else
        ImGui::TextUnformatted("No score limit");
    ImGui::TextWrapped("Kill: %+d points   Death: %+d points", rules.kill_points, rules.death_points);
    if (!match.controls().empty())
        ImGui::TextWrapped("Each uncontested held post: +%d / 2s", rules.control_points);
    if (match.last_end() != ArenaMatch::End::None) {
        if (match.last_winner() >= 0)
            ImGui::Text("Last round: %s won",
                        world.catalog().factions[match.last_winner()].short_name.c_str());
        else
            ImGui::TextUnformatted("Last round: Draw");
    }
    ImGui::Separator();
    for (int team = 0; team < int(world.faction_count()); ++team) {
        ImGui::PushID(team);
        const auto &faction = world.catalog().factions[team];
        ImGui::PushStyleColor(ImGuiCol_Text, team_ink(world, team));
        if (ImGui::SmallButton(faction.short_name.c_str()))
            request.team = team;
        ImGui::PopStyleColor();
        ImGui::SameLine();
        ImGui::Text("%lld pts", static_cast<long long>(match.score(team)));
        ImGui::TextWrapped("%u kills | %u alive | %llu round wins", world.factions()[team].kills,
                           world.factions()[team].alive, static_cast<unsigned long long>(match.wins(team)));
        if (!match.playing(team))
            ImGui::TextDisabled("Out this round%s",
                                world.team_spawn_paused(team) ? " - spawning paused" : "");
        else if (world.team_spawn_paused(team))
            ImGui::TextDisabled("Spawning paused for next round");
        ImGui::PopID();
    }
    ImGui::EndPopup();
    ImGui::PopStyleVar();
}
} // namespace

ArenaScoreRequest draw_arena_score(const World &world, bool paused, ImVec2 controls_end, float right_edge,
                                   bool interactive) {
    ArenaScoreRequest request;
    const auto *match = world.arena_match();
    if (!match)
        return request;
    const auto &rules = match->rules();
    const auto &controls = match->controls();
    const auto display = ImGui::GetIO().DisplaySize;
    const float margin = ImGui::GetFontSize() * .7f;
    const float available = std::max(1.f, std::min(display.x - margin * 2, right_edge - margin));
    const float actor_cap = controls_end.x > 0 && display.x < 1100 ? 20.f : ImGui::GetFontSize();
    const float font = std::min({ImGui::GetFontSize(), display.y * .035f, available / 17.f, actor_cap});
    const float width = std::min(available, font * 22.f), gap = font * .30f;
    std::vector<int> teams;
    for (int team = 0; team < int(world.faction_count()); ++team)
        if (match->playing(team))
            teams.push_back(team);
    const int count = int(teams.size());
    const int columns = count <= 2 ? std::max(1, count) : std::clamp(int(width / (font * 10.f)), 1, count);
    const int rows = std::max(1, (count + columns - 1) / columns);
    const float tile_width = (width - gap * (columns - 1)) / columns, tile_height = font * 2.10f;
    const int post_columns =
        controls.empty() ? 1 : std::clamp(int(width / (font * 6.8f)), 1, int(controls.size()));
    const int post_rows = (int(controls.size()) + post_columns - 1) / post_columns;
    const float post_height = font * 2.05f;
    const float height = font * 1.0f + rows * (tile_height + gap) + post_rows * (post_height + gap) - gap;
    const float left = std::max(margin, std::min((display.x - width) * .5f, right_edge - width));
    const float top = left < controls_end.x + gap ? std::max(margin, controls_end.y + gap) : margin;
    const ImVec2 origin{std::round(left), std::round(top)}, end{origin.x + width, origin.y + height};
    request.bottom = end.y;
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize({width, height});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{});
    constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                           ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##arena-score", nullptr, flags | (interactive ? 0 : ImGuiWindowFlags_NoInputs));
    auto &draw = *ImGui::GetWindowDrawList();
    draw.PushClipRect(origin, end, true);
    draw.AddRectFilled(origin, {end.x, origin.y + font * .90f}, dark, font * .15f);
    text(draw, {origin.x + width * .5f, origin.y}, font * .71f, gold,
         round_line(*match, world.stats().ticks, paused), width - font * (interactive ? 3 : 1));
    if (interactive) {
        const ImVec2 at{end.x - font * 1.15f, origin.y};
        if (target("Team details", at, {font * 1.15f, font * .9f}, true))
            ImGui::OpenPopup("Arena team details");
        text(draw, {at.x + font * .58f, at.y}, font * .70f, pale, "+", font);
        ImGui::SetItemTooltip("Standings, paused teams and scoring rules");
    }

    const bool limited = rules.score_limit != ArenaRules::unlimited;
    for (int index = 0; index < count; ++index) {
        const int team = teams[index], column = index % columns, row = index / columns;
        const auto &faction = world.catalog().factions[team];
        const auto score = match->score(team);
        int scoring = 0;
        for (const auto &control : controls)
            scoring += control.owner == team && arena_post_status(control).scoring;
        const auto label =
            faction.short_name +
            (controls.empty() ? "" : "  +" + std::to_string(scoring * rules.control_points) + "/2s");
        const float inset = (columns - std::min(columns, count - row * columns)) * (tile_width + gap) * .5f;
        const ImVec2 at{origin.x + inset + column * (tile_width + gap),
                        origin.y + font + row * (tile_height + gap)};
        const ImVec2 edge{at.x + tile_width, at.y + tile_height};
        const bool right = count == 2 && index == 1;
        const float badge = right ? edge.x - font * .85f : at.x + font * .85f;
        const float bar_left = at.x + (right ? font * .25f : font * 1.6f);
        const float bar_right = edge.x - (right ? font * 1.6f : font * .25f);
        const float center = (bar_left + bar_right) * .5f;
        draw.AddRectFilled(at, edge, dark, font * .2f);
        draw.AddRect(at, edge, rim, font * .2f);
        crest(draw, {badge, at.y + font * 1.15f}, font * .93f, team_ink(world, team, .65f));
        text(draw, {center, at.y + font * .06f}, font * .80f, pale, label, bar_right - bar_left);
        const ImVec2 low{bar_left, at.y + font * .96f}, high{bar_right, at.y + font * 1.98f};
        draw.AddRectFilled(low, high, IM_COL32(5, 8, 10, 255), font * .12f);
        const float progress = limited ? std::clamp(float(score) / rules.score_limit, 0.f, 1.f) : 0;
        if (progress > 0) {
            const float length = (high.x - low.x - 4) * progress;
            const float x = right ? high.x - 2 - length : low.x + 2;
            draw.AddRectFilledMultiColor({x, low.y + 2}, {x + length, high.y - 2},
                                         team_ink(world, team, .90f), team_ink(world, team, .90f),
                                         team_ink(world, team, .40f), team_ink(world, team, .40f));
        }
        draw.AddRect(low, high, rim, font * .12f);
        text(draw, {center, low.y}, font, pale,
             std::to_string(score) + (limited ? " / " + std::to_string(rules.score_limit) : " pts"),
             bar_right - bar_left - 4);
        ImGui::PushID(team);
        if (target("Deployment", at, {tile_width, tile_height}, interactive))
            request.team = team;
        if (interactive && ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::Text("%s: %lld points", faction.name.c_str(), static_cast<long long>(score));
            ImGui::Text("%u kills | %u alive | %llu round wins", world.factions()[team].kills,
                        world.factions()[team].alive, static_cast<unsigned long long>(match->wins(team)));
            if (!controls.empty())
                ImGui::Text("%d scoring posts | +%d points every 2s", scoring,
                            scoring * rules.control_points);
            if (world.team_spawn_paused(team))
                ImGui::TextUnformatted("Spawning paused for next round");
            ImGui::TextUnformatted("Click to visit deployment. + opens all standings.");
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    if (!count)
        text(draw, {origin.x + width * .5f, origin.y + font * 1.8f}, font * .85f, pale,
             "No active teams - open standings for details", width - font);

    const float post_width = (width - gap * (post_columns - 1)) / post_columns;
    for (int i = 0; i < int(controls.size()); ++i) {
        const auto &control = controls[i];
        const auto status = arena_post_status(control);
        const ImVec2 at{origin.x + (i % post_columns) * (post_width + gap),
                        origin.y + font + rows * (tile_height + gap) +
                            (i / post_columns) * (post_height + gap)};
        const ImVec2 edge{at.x + post_width, at.y + post_height};
        const float center = at.x + post_width * .5f;
        const auto owner = control.owner < 0 ? "Neutral" : world.catalog().factions[control.owner].short_name;
        const auto attacker =
            control.attacker < 0 ? "" : world.catalog().factions[control.attacker].short_name;
        const bool assault =
            status.state == ArenaPostState::Assaulted || status.state == ArenaPostState::Capturing;
        std::string label;
        switch (status.state) {
        case ArenaPostState::Neutral:
            label = "Neutral";
            break;
        case ArenaPostState::Held:
            label = owner + " held";
            break;
        case ArenaPostState::Contested:
            label = "Contested - no income";
            break;
        case ArenaPostState::Capturing:
            label = attacker + " claim - " + std::to_string(status.seconds_left) + "s";
            break;
        case ArenaPostState::Assaulted:
            label = attacker + " assault - " + std::to_string(status.seconds_left) + "s";
            break;
        }
        draw.AddRectFilled(at, edge, dark, font * .15f);
        draw.AddRect(at, edge, control.contested ? warning : rim, font * .15f);
        banner(draw, {at.x + font * .70f, at.y + font * .80f}, font * .66f, team_ink(world, control.owner),
               team_ink(world, control.attacker >= 0 ? control.attacker : control.owner), control.contested);
        const auto name = control.name + (status.state == ArenaPostState::Assaulted ||
                                                  (control.contested && control.owner >= 0)
                                              ? " - " + owner
                                              : "");
        text(draw, {at.x + font * 1.3f, at.y + font * .08f}, font * .80f, gold, name,
             post_width - font * 1.5f, false);
        text(draw, {center, at.y + font * .97f}, font * .72f, control.contested ? warning : pale, label,
             post_width - font * .4f);
        const ImVec2 low{at.x + font * .25f, edge.y - font * .30f},
            high{edge.x - font * .25f, edge.y - font * .15f};
        draw.AddRectFilled(low, high, IM_COL32(48, 51, 47, 255));
        const float fill = assault ? status.progress : status.scoring ? 1.f : 0;
        if (fill > 0)
            draw.AddRectFilled(low, {std::lerp(low.x, high.x, fill), high.y},
                               team_ink(world, assault ? control.attacker : control.owner));
        ImGui::PushID(i);
        if (target("Capture yard", at, {post_width, post_height}, interactive))
            request.control = i;
        if (interactive && ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::Text("%s | Owner: %s", control.name.c_str(), owner.c_str());
            if (assault)
                ImGui::Text("%s: %.1f / %.1f seconds", attacker.c_str(), control.progress * limits::step,
                            control.duration * limits::step);
            if (status.scoring)
                ImGui::Text("+%d points every 2 seconds", rules.control_points);
            else
                ImGui::TextUnformatted("No resource income from this post");
            ImGui::TextUnformatted("Capture on foot, visible and uncontested inside the ring.");
            ImGui::TextUnformatted("Click to focus this capture yard.");
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    draw.PopClipRect();
    if (interactive)
        details(world, *match, request);
    ImGui::End();
    ImGui::PopStyleVar();
    return request;
}
} // namespace curved
