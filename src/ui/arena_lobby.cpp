#include "ui/arena_lobby.hpp"
#include "app/settings.hpp"
#include "content/catalog.hpp"
#include "sim/limits.hpp"
#include "ui/atlas_coordinates.hpp"
#include "view/terrain_atlas.hpp"
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <cstdio>
#include <imgui.h>

namespace curved {
namespace {
constexpr ImVec4 muted{.65f, .73f, .68f, 1.f}, gold{.91f, .79f, .49f, 1.f};
constexpr ImVec4 green{.24f, .42f, .30f, 1.f}, green_hover{.31f, .51f, .37f, 1.f};
constexpr ImVec4 warning{1.f, .69f, .49f, 1.f};
constexpr char dialog_id[] = "Arena mode##preset-dialog";

void note(std::string_view text, ImVec4 color = muted) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%.*s", static_cast<int>(text.size()), text.data());
    ImGui::PopStyleColor();
}

void number(std::string_view title, int &value, int low, int high, int step, int unlimited_default = 0) {
    ImGui::PushID(title.data(), title.data() + title.size());
    ImGui::TextUnformatted(title.data(), title.data() + title.size());
    bool unlimited = value == ArenaRules::unlimited && unlimited_default;
    const float checkbox_width = ImGui::GetFrameHeight() + ImGui::CalcTextSize("Unlimited").x +
        ImGui::GetStyle().ItemInnerSpacing.x + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetNextItemWidth(unlimited_default ? std::max(50.f, ImGui::GetContentRegionAvail().x - checkbox_width) : -1);
    if (unlimited) {
        ImGui::BeginDisabled();
        char label[] = "—";
        ImGui::InputText("##value", label, sizeof(label), ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();
    } else if (ImGui::InputInt("##value", &value, step, step * 5)) {
        value = std::clamp(value, low, high);
    }
    if (unlimited_default) {
        ImGui::SameLine();
        if (ImGui::Checkbox("Unlimited", &unlimited))
            value = unlimited ? ArenaRules::unlimited : std::clamp(unlimited_default, low, high);
    }
    ImGui::PopID();
}

std::string limit_label(int value) {
    return value == ArenaRules::unlimited ? "Unlimited" : std::to_string(value);
}

std::string time_label(int seconds) {
    if (seconds == ArenaRules::unlimited)
        return "Unlimited";
    char text[24];
    std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    return text;
}

void summary_row(const char *label, const std::string &value) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextColored(muted, "%s", label);
    ImGui::TableNextColumn();
    ImGui::TextUnformatted(value.c_str());
}

bool primary_button(const char *label, ImVec2 size = {}) {
    ImGui::PushStyleColor(ImGuiCol_Button, green);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, green_hover);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(2);
    return pressed;
}
} // namespace

ArenaLobby::~ArenaLobby() {
    for (const auto &map : maps_)
        if (map.atlas)
            glDeleteTextures(1, &map.atlas);
}

void ArenaLobby::open(const SessionDef &entry, const std::filesystem::path &assets,
                      const std::filesystem::path &profile, int seed, double curvature_radius) {
    if (!maps_.empty())
        return;
    map_error_.clear();
    try {
        auto catalog = load_catalog(assets, profile, entry.bundled_pack, entry.scenario);
        const auto prefix = entry.id.substr(0, entry.id.find(':') + 1);
        for (auto &recipe : catalog.maps)
            if (recipe.id.starts_with(prefix))
                maps_.push_back(MapChoice{.recipe = std::move(recipe)});
        if (maps_.empty())
            return;
        seed_ = static_cast<std::uint32_t>(seed);
        curvature_radius_ = curvature_radius;
        team_size_limit_ = std::min(ArenaRules::max_team_size, static_cast<int>(limits::actors / catalog.factions.size()));
        // Honor the last map when present, then the pack's default after any content removal.
        const auto by_id = [&](std::string_view id) {
            return std::ranges::find_if(maps_, [&](const auto &map) { return map.recipe.id == id; });
        };
        auto selected = by_id(modes_.selected_map());
        if (selected == maps_.end())
            selected = by_id(entry.map);
        select_map(selected == maps_.end() ? 0 : static_cast<std::size_t>(selected - maps_.begin()));
    } catch (const std::exception &error) {
        map_error_ = error.what();
    }
}

void ArenaLobby::select_map(std::size_t index) {
    map_index_ = index;
    auto &map = maps_[index];
    modes_.select_map(map.recipe.id);
    if (map.atlas || !map.error.empty())
        return;
    try {
        auto recipe = map.recipe;
        const auto geometry = WorldCurvature{CurvatureMode::MapDefault, curvature_radius_}.for_map(recipe);
        recipe.curvature_radius = geometry.radius;
        recipe.closed_ground = geometry.closed_ground;
        const Terrain terrain(std::move(recipe), seed_, geometry.radius);
        for (std::size_t i = 0; i < terrain.building_sites().size(); ++i)
            map.landmarks.push_back({terrain.recipe().buildings[i].name,
                                     terrain.overview_coordinates(terrain.building_sites()[i])});
        if (!terrain.recipe().home_sites.empty())
            for (int site = 0; site < static_cast<int>(terrain.homes().size()); ++site)
                map.deployments.push_back(terrain.overview_coordinates(terrain.keep_base(site)));
        constexpr int pixels = 320;
        const auto rgba = make_terrain_atlas(terrain, pixels);
        GLint bound;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        glGenTextures(1, &map.atlas);
        glBindTexture(GL_TEXTURE_2D, map.atlas);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pixels, pixels, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bound));
    } catch (const std::exception &error) {
        map.error = error.what();
    }
}

void ArenaLobby::draw_map(float scale, float preview_height) {
    ImGui::SeparatorText("Map");
    if (maps_.empty()) {
        note(map_error_.empty() ? "The Arena map is unavailable." : map_error_, warning);
        return;
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##arena-map", maps_[map_index_].recipe.name.c_str())) {
        for (std::size_t i = 0; i < maps_.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            const bool current = i == map_index_;
            if (ImGui::Selectable(maps_[i].recipe.name.c_str(), current)) {
                select_map(i);
                if (!maps_[i].recipe.arena_controls.empty() && !modes_.dirty() &&
                    modes_.draft().id == arena_skirmish_preset)
                    modes_.select(arena_domination_preset);
            }
            if (current)
                ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    const auto &map = maps_[map_index_];
    if (!map.atlas) {
        note(map.error.empty() ? "The map preview is unavailable." : map.error, warning);
        return;
    }
    const auto width = ImGui::GetContentRegionAvail().x;
    const auto height = std::min({width, 227 * scale, preview_height});
    const auto origin = ImGui::GetCursorScreenPos();
    const ImVec2 end{origin.x + width, origin.y + height};
    const ImVec2 center{origin.x + width / 2, origin.y + height / 2};
    const float edge = center.x - height / 2;
    auto *draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, end, IM_COL32(18, 35, 29, 255), 5 * scale);
    draw->AddImage(static_cast<ImTextureID>(map.atlas), {edge, origin.y}, {edge + height, end.y}, {0, 1}, {1, 0});
    draw->AddCircle(center, height * .46f, IM_COL32(217, 204, 135, 105), 100);
    draw->PushClipRect(origin, end, true);
    const auto project = [&](const std::array<double, 2> &chart) {
        const auto point = north_up_atlas_coordinates(chart);
        return ImVec2{center.x + static_cast<float>(point[0]) * height * .46f,
                      center.y + static_cast<float>(point[1]) * height * .46f};
    };
    for (const auto &site : map.deployments) {
        const auto at = project(site);
        draw->AddCircleFilled(at, 5 * scale, IM_COL32(14, 23, 18, 245));
        draw->AddCircle(at, 4.25f * scale, ImGui::GetColorU32(gold), 12, std::max(1.f, scale));
    }
    for (const auto &site : map.landmarks) {
        const auto at = project(site.chart);
        const float dot = 4.5f * scale;
        draw->AddCircleFilled(at, dot + 1.5f * scale, IM_COL32(14, 23, 18, 255), 4);
        draw->AddCircleFilled(at, dot, ImGui::GetColorU32(gold), 4);
        const auto text = ImGui::CalcTextSize(site.name.c_str());
        const bool left = site.chart[0] < 0;
        const auto preferred = left ? at.x - text.x - 10 * scale : at.x + 10 * scale;
        const auto x = std::clamp(preferred, origin.x + 5, std::max(origin.x + 5, end.x - text.x - 5));
        const auto y = site.chart[1] > 0 ? at.y - text.y - 8 * scale : at.y + 7 * scale;
        draw->AddLine(at, {left ? x + text.x : x, y + text.y * .5f}, ImGui::GetColorU32(gold));
        draw->AddRectFilled({x - 3 * scale, y}, {x + text.x + 3 * scale, y + text.y}, IM_COL32(14, 23, 18, 232), 3);
        draw->AddText({x, y}, ImGui::GetColorU32(gold), site.name.c_str());
    }
    draw->PopClipRect();
    draw->AddRect(origin, end, IM_COL32(131, 151, 124, 160), 5 * scale);
    ImGui::Dummy({width, height});
    note(map.recipe.description);
    if (!map.recipe.arena_controls.empty())
        note("Medium | Three posts | Dismount to capture. Use Domination for objective training.", gold);
}

bool ArenaLobby::draw_mode(bool initial_focus, float scale) {
    ImGui::SeparatorText("Game mode");
    ImGui::SetNextItemWidth(-1);
    std::optional<std::string> selected;
    if (ImGui::BeginCombo("##arena-mode", modes_.draft().name.c_str())) {
        for (const auto &mode : modes_.entries()) {
            ImGui::PushID(mode.id.c_str());
            const bool current = mode.id == modes_.draft().id;
            if (ImGui::Selectable("##preset", current, 0, {0, ImGui::GetTextLineHeight()}))
                selected = mode.id;
            const auto at = ImGui::GetItemRectMin();
            ImGui::GetWindowDrawList()->AddText({at.x + ImGui::GetStyle().ItemSpacing.x * .5f,
                at.y + ImGui::GetStyle().ItemSpacing.y * .5f}, ImGui::GetColorU32(ImGuiCol_Text), mode.name.c_str());
            if (current)
                ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (initial_focus)
        ImGui::SetItemDefaultFocus();
    if (selected)
        browse(*selected);
    const auto &mode = modes_.draft();
    if (!mode.description.empty())
        note(mode.description);
    if (modes_.dirty())
        ImGui::TextColored(gold, "Unsaved changes");
    const bool edit = ImGui::Button("Game mode settings", {-1, 35 * scale});
    ImGui::Spacing();
    if (ImGui::BeginTable("Rules summary", 2, ImGuiTableFlags_SizingStretchProp)) {
        summary_row("Round time", time_label(mode.rules.round_seconds));
        summary_row("Lives per fighter", limit_label(mode.rules.lives_per_fighter));
        summary_row("Rounds", limit_label(mode.rules.round_limit));
        summary_row("Score to win", limit_label(mode.rules.score_limit));
        summary_row("Fighters per team", std::to_string(mode.rules.fighters_per_team));
        summary_row("Team spawns", mode.rules.randomize_team_spawns ? "Randomized" : "Fixed");
        ImGui::EndTable();
    }
    return edit;
}

void ArenaLobby::draw_rules() {
    auto &rules = modes_.edit_rules();
    note(modes_.draft().name, gold);
    const bool columns = ImGui::GetContentRegionAvail().x >= 30 * ImGui::GetFontSize();
    if (columns) {
        ImGui::BeginTable("Rule groups", 2, ImGuiTableFlags_SizingStretchSame);
        ImGui::TableNextColumn();
    }
    ImGui::SeparatorText("Rounds and fighters");
    number("Round time (seconds)", rules.round_seconds, 1, ArenaRules::max_round_seconds, 15, 300);
    number("Lives per fighter", rules.lives_per_fighter, 1, ArenaRules::max_lives, 1, 1);
    number("Number of rounds", rules.round_limit, 1, ArenaRules::max_rounds, 1, 3);
    number("Fighters per team", rules.fighters_per_team, 1, team_size_limit_, 1);
    ImGui::BeginDisabled(rules.lives_per_fighter == 1);
    number("Respawn delay (seconds)", rules.respawn_seconds, 0, ArenaRules::max_respawn_seconds, 1);
    ImGui::EndDisabled();
    ImGui::Checkbox("Randomize team spawns", &rules.randomize_team_spawns);
    ImGui::SetItemTooltip("Shuffle team deployment sites at the start of each round. Respawns use the assigned site.");
    if (columns)
        ImGui::TableNextColumn();
    ImGui::SeparatorText("Scoring");
    number("Score to win a round", rules.score_limit, 1, ArenaRules::max_score_limit, 5, 25);
    number("Points per enemy kill", rules.kill_points, -ArenaRules::max_event_points, ArenaRules::max_event_points, 1);
    number("Points per own death", rules.death_points, -ArenaRules::max_event_points, ArenaRules::max_event_points, 1);
    number("Points per held post (every 2 seconds)", rules.control_points, 0, ArenaRules::max_event_points, 1);
    note("Use 0 to ignore an event, or negative points to penalize it. Highest score wins at the time limit.");
    ImGui::TextUnformatted("Winner on elimination");
    ImGui::BeginDisabled(rules.lives_per_fighter == ArenaRules::unlimited);
    ImGui::SetNextItemWidth(-1);
    int winner = rules.survival_wins ? 0 : 1;
    if (ImGui::Combo("##elimination-winner", &winner, "Last team standing\0Highest score\0"))
        rules.survival_wins = winner == 0;
    ImGui::EndDisabled();
    if (columns)
        ImGui::EndTable();

    ImGui::Spacing();
    ImGui::SeparatorText("Description");
    std::array<char, ArenaModeLibrary::max_description + 1> description{};
    std::ranges::copy(modes_.draft().description, description.begin());
    if (ImGui::InputTextMultiline("##arena-description", description.data(), description.size(),
                                  {-1, ImGui::GetTextLineHeightWithSpacing() * 3}))
        modes_.set_description(description.data());
}

void ArenaLobby::browse(std::string_view id) {
    if (!modes_.dirty()) {
        modes_.select(id);
        return;
    }
    requested_mode_ = id;
    dialog_ = Dialog::Switch;
}

void ArenaLobby::ask_name() {
    dialog_ = Dialog::Name;
    name_.fill(0);
    focus_name_ = true;
}

void ArenaLobby::draw_dialog() {
    if (dialog_ == Dialog::Closed)
        return;
    const auto size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(size.x - 40, ImGui::GetFontSize() * 31.f), 0});
    if (!ImGui::BeginPopupModal(dialog_id, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;

    const auto close = [&](bool select) {
        if (select && requested_mode_)
            modes_.select(*requested_mode_);
        requested_mode_.reset();
        dialog_ = Dialog::Closed;
        ImGui::CloseCurrentPopup();
    };
    if (dialog_ == Dialog::Switch) {
        ImGui::TextWrapped("Save changes to %s before loading %s?", modes_.draft().name.c_str(),
                           modes_.find(*requested_mode_)->name.c_str());
        ImGui::BeginDisabled(!issue().empty());
        if (primary_button("Save") && modes_.save())
            close(true);
        ImGui::SameLine();
        if (ImGui::Button("Save as..."))
            ask_name();
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Discard changes"))
            close(true);
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
            close(false);
    } else {
        ImGui::TextUnformatted("New game mode name");
        if (focus_name_) {
            ImGui::SetKeyboardFocusHere();
            focus_name_ = false;
        }
        ImGui::SetNextItemWidth(-1);
        const bool enter = ImGui::InputText("##arena-mode-name", name_.data(), name_.size(),
                                            ImGuiInputTextFlags_EnterReturnsTrue);
        const bool switch_after_copy = requested_mode_ && *requested_mode_ != modes_.draft().id;
        if ((primary_button("Save copy") || enter) && modes_.save_as(name_.data()))
            close(switch_after_copy);
        ImGui::SameLine();
        if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (requested_mode_)
                dialog_ = Dialog::Switch;
            else
                close(false);
        }
    }
    if (!modes_.error().empty())
        note(modes_.error(), warning);
    ImGui::EndPopup();
}

std::string ArenaLobby::issue() const {
    const auto &rules = modes_.draft().rules;
    if (rules.fighters_per_team > team_size_limit_)
        return "Lower fighters per team to fit this map's roster.";
    if (rules.control_points > 0 && !maps_.empty() && maps_[map_index_].recipe.arena_controls.empty())
        return "Choose Waypost Commons for held-post scoring, or set points per held post to 0.";
    return std::string(rules.launch_issue());
}

ArenaLobby::Action ArenaLobby::draw(bool editing, bool initial_focus, float scale, float body_height) {
    Action action = Action::Stay;
    ImGui::BeginChild("##Arena setup body", {0, body_height}, ImGuiChildFlags_NavFlattened);
    if (editing) {
        draw_rules();
    } else {
        const bool columns = ImGui::GetContentRegionAvail().x >= 30 * ImGui::GetFontSize();
        if (columns) {
            ImGui::BeginTable("Arena layout", 2, ImGuiTableFlags_SizingStretchSame);
            ImGui::TableNextColumn();
        }
        const float map_controls = 2 * ImGui::GetFrameHeightWithSpacing() + 3 * ImGui::GetTextLineHeightWithSpacing();
        draw_map(scale, columns ? std::max(100 * scale, body_height - map_controls) : 227 * scale);
        if (columns)
            ImGui::TableNextColumn();
        if (draw_mode(initial_focus, scale))
            action = Action::Edit;
        if (columns)
            ImGui::EndTable();
    }
    const auto rule_issue = issue();
    if (!rule_issue.empty())
        note(rule_issue, warning);
    if (!modes_.error().empty())
        note(modes_.error(), warning);
    ImGui::EndChild();

    const float height = 38 * scale;
    const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    if (ImGui::Button("Back", {88 * scale, height}))
        action = Action::Back;
    if (editing) {
        ImGui::SameLine();
        ImGui::TextColored(modes_.dirty() ? gold : muted, "%s", modes_.dirty() ? "Unsaved changes" : "Saved");
        ImGui::SameLine(right - (214 * scale + ImGui::GetStyle().ItemSpacing.x));
        ImGui::BeginDisabled(!rule_issue.empty() || !modes_.dirty());
        if (ImGui::Button("Save", {96 * scale, height}))
            modes_.save();
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!rule_issue.empty());
        if (primary_button("Save as...", {118 * scale, height})) {
            ask_name();
            ImGui::OpenPopup(dialog_id);
        }
        ImGui::EndDisabled();
    } else {
        ImGui::SameLine(right - 158 * scale);
        ImGui::BeginDisabled(maps_.empty() || !maps_[map_index_].atlas || !rule_issue.empty());
        if (primary_button("Start match", {158 * scale, height}))
            action = Action::Start;
        ImGui::EndDisabled();
    }
    // A selection can originate inside the combo's drawing scopes. Open the
    // modal from the owning lobby window so it survives the combo closing.
    if (dialog_ == Dialog::Switch && !ImGui::IsPopupOpen(dialog_id))
        ImGui::OpenPopup(dialog_id);
    draw_dialog();
    return action;
}
} // namespace curved
