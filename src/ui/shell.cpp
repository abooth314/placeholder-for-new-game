#include "ui/ui.hpp"
#include "ui/interface_session.hpp"
#include "ui/interface_console.hpp"
#include "ai/combat_profiles.hpp"
#include "app/runtime.hpp"
#include "audio/audio.hpp"
#include "ui/graphics_settings.hpp"
#include "ui/menu_palette.hpp"
#include "ui/ref_id.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <imgui_internal.h>
#include <utility>
#include <stdexcept>

namespace curved {
std::string geometry_label(h3::Geometry geometry, double radius) {
    if (geometry == h3::Geometry::Flat)
        return "Flat (zero curvature)";
    char text[80];
    SDL_snprintf(text, sizeof(text), "%s  ·  %+.1f m radius", h3::geometry_name(geometry),
                 geometry == h3::Geometry::Spherical ? radius : -radius);
    return text;
}

bool draw_world_curvature(WorldCurvature &curvature) {
    const float left = ImGui::GetCursorPosX(), width = ImGui::GetContentRegionAvail().x;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float button_width = ImGui::CalcTextSize("Use map defaults").x + 2 * ImGui::GetStyle().FramePadding.x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("World curvature");
    if (width >= ImGui::CalcTextSize("World curvature").x + gap + button_width)
        ImGui::SameLine(left + width - button_width);
    ImGui::BeginDisabled(curvature.mode == CurvatureMode::MapDefault);
    const bool reset = ImGui::SmallButton("Use map defaults");
    ImGui::EndDisabled();
    if (reset)
        curvature = {};
    const bool map_default = curvature.mode == CurvatureMode::MapDefault;
    const auto geometry = curvature.for_map(MapRecipe{});
    if (map_default)
        ImGui::TextUnformatted("Map defaults");
    else
        ImGui::TextUnformatted(geometry_label(geometry.geometry, geometry.radius).c_str());
    int position = curvature.slider_position();
    ImGui::SetNextItemWidth(-1);
    if (map_default)
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    bool moved = ImGui::SliderInt("##world-curvature", &position, -WorldCurvature::slider_steps,
                                  WorldCurvature::slider_steps, "", ImGuiSliderFlags_NoInput);
    if (map_default)
        ImGui::PopStyleColor();
    const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const float center = std::round((min.x + max.x) * .5f);
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        std::abs(ImGui::GetIO().MousePos.x - center) <= 2.f) {
        position = 0;
        moved = curvature.mode != CurvatureMode::Flat;
    }
    if (position != 0 && max.x - min.x > 10)
        ImGui::GetWindowDrawList()->AddLine({center, max.y - 4}, {center, max.y},
                                           ImGui::GetColorU32(ImGuiCol_TextDisabled));
    const float flat = ImGui::CalcTextSize("Flat").x;
    const float hyperbolic = ImGui::CalcTextSize("Hyperbolic").x;
    const float spherical = ImGui::CalcTextSize("Spherical").x;
    if (width >= 2 * std::max(hyperbolic, spherical) + flat + 2 * gap) {
        ImGui::TextDisabled("Hyperbolic");
        ImGui::SameLine(left + (width - flat) * .5f);
        ImGui::TextDisabled("Flat");
        if (ImGui::IsItemClicked()) {
            moved |= curvature.mode != CurvatureMode::Flat;
            position = 0;
        }
        ImGui::SameLine(left + width - spherical);
        ImGui::TextDisabled("Spherical");
    }
    if (moved)
        curvature.set_slider_position(position);
    return moved || reset;
}

void select_next_unit(UiState &ui, const World &world, CameraRig &camera) {
    auto handles = world.actors();
    std::erase_if(handles, [&](Handle handle) {
        const auto *actor = world.inspect(handle);
        return !actor || !world.visible_to_player(*actor);
    });
    if (handles.empty())
        return;
    auto next = std::find(handles.begin(), handles.end(), world.possessed() ? ui.player_target : ui.selected);
    if (next == handles.end() || ++next == handles.end())
        next = handles.begin();
    ui.nav_length = -1;
    // Cycling targets while possessed must not drag the controlled camera away.
    if (world.possessed())
        ui.player_target = *next;
    else {
        ui.selected = *next;
        camera.focus(world.inspect(*next)->position, 18);
    }
}
void ConsoleOverlay::set_open(bool value) {
    open = focus = value;
}

void ConsoleOverlay::select_target(const World &world, Handle selected) {
    selection_epoch_ = world.epoch();
    selected_ = selected;
}

Handle ConsoleOverlay::selected_target(const World &world, Handle initial) {
    if (selection_epoch_ != world.epoch()) {
        selected_.reset();
        selection_epoch_ = world.epoch();
    }
    if (!selected_ && initial && world.object(initial))
        selected_ = initial;
    if (selected_ && *selected_ && !world.object(*selected_))
        selected_ = Handle{};
    return selected_.value_or(Handle{});
}

bool ConsoleOverlay::shortcut(const SDL_Event &event, const Input &input) {
    if (event.type != SDL_EVENT_KEY_DOWN || input.binding())
        return false;
    const auto key = event.key.scancode;
    if (key == input.console_key() || (open && key == SDL_SCANCODE_ESCAPE)) {
        if (!event.key.repeat)
            set_open(key == SDL_SCANCODE_ESCAPE ? false : !open);
        return true;
    }
    return false;
}

struct ConsoleEditContext {
    ConsoleBuffer &buffer;
    const World *world;
    Handle selected;
    const ConsolePolicy &policy;
};
static int console_edit(ImGuiInputTextCallbackData *data) {
    auto &context = *static_cast<ConsoleEditContext *>(data->UserData);
    if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory) {
        const auto recalled = context.buffer.recall(data->EventKey == ImGuiKey_UpArrow ? -1 : 1);
        data->DeleteChars(0, data->BufTextLen);
        data->InsertChars(0, recalled.c_str());
    }
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion) {
        const auto choices = console_suggestions(context.world, data->Buf, context.selected, context.policy);
        if (!choices.empty()) {
            std::string prefix = choices.front();
            for (const auto &choice : choices) {
                std::size_t i = 0;
                while (i < prefix.size() && i < choice.size() && prefix[i] == choice[i])
                    ++i;
                prefix.resize(i);
            }
            if (prefix.size() > static_cast<std::size_t>(data->BufTextLen)) {
                data->DeleteChars(0, data->BufTextLen);
                data->InsertChars(0, prefix.c_str());
            }
        }
    }
    return 0;
}
ConsoleResult ConsoleOverlay::draw(World *world, Handle initial, const ConsolePolicy &policy) {
    ConsoleResult result{};
    if (!open)
        return result;
    const auto selected = world ? selected_target(*world, initial) : Handle{};
    if(interface_)return draw_content_console(*interface_,*this,world,selected,policy);
    const auto display = ImGui::GetIO().DisplaySize;
    const float font = ImGui::GetFontSize();
    const float margin = std::min(font * .8f, display.y * .035f);
    const float console_height = display.y * .45f;
    ImGui::SetNextWindowPos({margin, display.y - console_height - margin});
    ImGui::SetNextWindowSize({display.x - margin * 2, console_height});
    if (focus) {
        ImGui::ClosePopupsOverWindow(ImGui::FindWindowByName("Developer console"), false);
        ImGui::SetNextWindowFocus();
    }
    ImGui::Begin("Developer console", &open,
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoCollapse);
    ImGui::TextWrapped("help  |  Tab complete  |  Up/Down history  |  Esc close");
    if (const auto target = world ? world->object(selected) : std::nullopt)
        ImGui::TextWrapped("Target: %s  |  RefId %s", target->name.c_str(), format_ref_id(target->handle.ref).c_str());
    else if (world)
        ImGui::TextWrapped("Click a character, castle or tree above the console to select a target.");
    else
        ImGui::TextWrapped("Use coc to list locations or coc testingroom to practice.");
    ImGui::SetNextItemWidth(-1);
    if (focus) {
        ImGui::SetKeyboardFocusHere();
        focus = false;
    }
    ConsoleEditContext context{buffer, world, selected, policy};
    if (ImGui::InputText("##command", command, sizeof(command),
                         ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackHistory |
                             ImGuiInputTextFlags_CallbackCompletion,
                         console_edit, &context)) {
        result = buffer.submit(world, command, selected, policy);
        if (world && result.selection_changed)
            select_target(*world, result.selection);
        command[0] = '\0';
        set_open(!result.close);
    }
    if (command[0]) {
        const auto suggestions = console_suggestions(world, command, selected, policy);
        if (!suggestions.empty()) {
            ImGui::BeginChild("Command suggestions", {0, font * 2.7f}, ImGuiChildFlags_Borders);
            for (const auto &choice : suggestions)
                if (ImGui::Selectable(choice.c_str())) {
                    SDL_strlcpy(command, choice.c_str(), sizeof(command));
                    focus = true;
                }
            ImGui::EndChild();
        }
    }
    ImGui::Separator();
    ImGui::BeginChild("Console output", {0, std::max(font * 2, ImGui::GetContentRegionAvail().y)},
                      ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar);
    for (const auto &line : buffer.lines)
        ImGui::TextWrapped("%s", line.c_str());
    if (focus)
        ImGui::SetScrollHereY(1);
    ImGui::EndChild();
    ImGui::End();
    return result;
}

UiRequests draw_console(UiState &ui, World &world, Settings &settings, ConsoleOverlay &overlay,
                        const ConsolePolicy &policy) {
    UiRequests request;
    if (overlay.open)
        ui.selected = overlay.selected_target(world, ui.selected);
    const auto result = overlay.draw(&world, ui.selected, policy);
    if (!result.text.empty())
        ui.message = result.text;
    if (result.selection_changed)
        ui.selected = result.selection;
    if (result.spectate) {
        ui.spectated = *result.spectate;
        if (ui.spectated) {
            ui.started = true;
            ui.menu = ui.atlas = ui.fallen = false;
            request.spectator_started = true;
        }
    }
    request.quit = result.quit;
    request.restart = result.restart;
    request.destination = result.destination;
    if (result.speed) {
        (world.combat_drill() ? settings.ai_test_speed : settings.speed) = *result.speed;
        request.save = true;
    }
    return request;
}

namespace {
struct MenuColor {
    ImGuiCol index;
    ImVec4 value;
};
constexpr MenuColor menu_palette[]{
    {ImGuiCol_Text, {.94f, .92f, .84f, 1.f}},
    {ImGuiCol_TextDisabled, {.68f, .74f, .66f, 1.f}},
    {ImGuiCol_WindowBg, {.055f, .105f, .085f, .97f}},
    {ImGuiCol_PopupBg, {.055f, .105f, .085f, 1.f}},
    {ImGuiCol_Border, {.60f, .54f, .32f, .60f}},
    {ImGuiCol_ScrollbarBg, {.04f, .085f, .065f, 1.f}},
    {ImGuiCol_ScrollbarGrab, {.18f, .27f, .19f, 1.f}},
    {ImGuiCol_ScrollbarGrabHovered, {.28f, .37f, .24f, 1.f}},
    {ImGuiCol_ScrollbarGrabActive, {.41f, .44f, .27f, 1.f}},
    {ImGuiCol_Button, {.16f, .23f, .16f, 1.f}},
    {ImGuiCol_ButtonHovered, {.30f, .36f, .21f, 1.f}},
    {ImGuiCol_ButtonActive, {.46f, .43f, .25f, 1.f}},
    {ImGuiCol_FrameBg, {.12f, .19f, .14f, 1.f}},
    {ImGuiCol_FrameBgHovered, {.22f, .30f, .19f, 1.f}},
    {ImGuiCol_FrameBgActive, {.29f, .36f, .21f, 1.f}},
    {ImGuiCol_Header, {.22f, .31f, .20f, 1.f}},
    {ImGuiCol_HeaderHovered, {.33f, .38f, .25f, 1.f}},
    {ImGuiCol_CheckMark, {.88f, .78f, .48f, 1.f}},
    {ImGuiCol_SliderGrab, {.85f, .74f, .47f, 1.f}},
    {ImGuiCol_NavCursor, {.95f, .81f, .46f, 1.f}},
};
} // namespace

void apply_menu_palette() {
    for (const auto &entry : menu_palette)
        ImGui::GetStyle().Colors[entry.index] = entry.value;
}

void game_menu_centered_text(const char *text) {
    const float width = ImGui::CalcTextSize(text).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (ImGui::GetContentRegionAvail().x - width) * .5f));
    ImGui::TextUnformatted(text);
}

void MenuSounds::item(bool activated, MenuSound sound) {
    if (activated)
        request(sound);
    if (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled)
        return;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride))
        hovered_ = ImGui::GetItemID();
    if (ImGui::GetIO().NavVisible && ImGui::IsItemFocused())
        focused_ = ImGui::GetItemID();
}

bool MenuSounds::play(Audio &audio) {
    const auto focused = std::exchange(focused_, 0);
    const auto hovered = std::exchange(hovered_, 0);
    const auto highlight = focused ? focused : hovered;
    const double now = ImGui::GetTime();
    auto sound = std::exchange(pending_, MenuSound::None);
    if (sound == MenuSound::None && highlight && highlight != highlighted_ && now >= next_focus_)
        sound = MenuSound::Focus;
    highlighted_ = highlight;
    switch (sound) {
    case MenuSound::None: return false;
    case MenuSound::Focus: audio.emit({"menu-focus", {}, .42f}); break;
    case MenuSound::Confirm: audio.emit({"menu-confirm", {}, .74f}); break;
    case MenuSound::Back: audio.emit({"menu-back", {}, .72f}); break;
    case MenuSound::Adjust: audio.emit({"menu-adjust", {}, .68f}); break;
    }
    next_focus_ = now + (sound == MenuSound::Focus ? .085 : .17);
    return true;
}

void begin_game_menu(GameMenuNavigation &navigation, const char *window, const char *heading, int action_count,
                     const char *caption) {
    const auto display = ImGui::GetIO().DisplaySize;
    const float font = ImGui::GetFontSize();
    const float margin = std::min(font * .8f, std::min(display.x, display.y) * .04f);
    const float width = std::max(1.f, std::min(font * (navigation.page == GameMenuPage::Teams ? 48.f : 36.f),
                                               display.x - 2 * margin));
    const float rows = 6.5f + 2.35f * action_count + (navigation.page == GameMenuPage::Root ? 0.f : 2.1f);
    const float height = std::max(1.f, std::min(font * (action_count ? rows : 32.f),
                                                display.y - 2 * margin));
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display, IM_COL32(6, 14, 9, 165));
    for (const auto &entry : menu_palette)
        ImGui::PushStyleColor(entry.index, entry.value);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSize({width, height});
    ImGui::Begin(window, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoSavedSettings);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{.80f, .70f, .43f, 1.f});
    game_menu_centered_text("ASTERHALLOW GAMES");
    ImGui::PopStyleColor();
    ImGui::SetWindowFontScale(1.35f);
    game_menu_centered_text(heading);
    ImGui::SetWindowFontScale(1.f);
    if (caption)
        game_menu_centered_text(caption);
    ImGui::Spacing();
    ImGui::Separator();
    const float footer = navigation.page == GameMenuPage::Root ? 0.f :
                         ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    if (navigation.focus)
        ImGui::SetNextWindowScroll({0, 0});
    ImGui::BeginChild("Menu content", {0, -footer}, ImGuiChildFlags_NavFlattened);
    ImGui::Spacing();
    if (navigation.focus && navigation.page != GameMenuPage::Root && navigation.page != GameMenuPage::Settings) {
        ImGui::SetKeyboardFocusHere();
        navigation.focus = false;
    }
}

bool game_menu_button(GameMenuNavigation &navigation, const char *label) {
    const float font = ImGui::GetFontSize();
    const float width = std::min(font * 21.f, ImGui::GetContentRegionAvail().x);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.f, (ImGui::GetContentRegionAvail().x - width) * .5f));
    if (navigation.focus) {
        ImGui::SetKeyboardFocusHere();
        navigation.focus = false;
    }
    const bool pressed = ImGui::Button(label, {width, font * 1.9f});
    navigation.sounds.item(pressed);
    return pressed;
}

void end_game_menu(GameMenuNavigation &navigation, GameMenuPage displayed_page) {
    ImGui::EndChild();
    if (displayed_page != GameMenuPage::Root) {
        ImGui::Separator();
        const bool pressed = ImGui::Button("Back", {-1, 0});
        navigation.sounds.item();
        if (pressed)
            navigation.back();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(IM_ARRAYSIZE(menu_palette));
}

bool draw_menu_audio_settings(Settings &settings, MenuSounds &sounds) {
    bool changed = ImGui::Checkbox("Mute audio", &settings.mute);
    sounds.item(changed, MenuSound::Adjust);
    const auto volume = [&](const char *id, float &value, const char *format) {
        ImGui::SetNextItemWidth(-1);
        changed |= ImGui::SliderFloat(id, &value, 0, 1, format);
        sounds.item(ImGui::IsItemDeactivatedAfterEdit(), MenuSound::Adjust);
    };
    volume("##master-volume", settings.master, "Master volume %.2f");
    volume("##effects-volume", settings.effects, "Effects %.2f");
    volume("##ambience-volume", settings.ambience, "Ambience %.2f");
    volume("##music-volume", settings.music, "Music %.2f");
    return changed;
}

bool draw_menu_interface_settings(Settings &settings, MenuSounds &sounds) {
    ImGui::SetNextItemWidth(-1);
    const bool scale = ImGui::SliderFloat("##text-size", &settings.ui_scale, .75f, 2.f, "Interface size %.2fx");
    sounds.item(ImGui::IsItemDeactivatedAfterEdit(), MenuSound::Adjust);
    const bool bars = ImGui::Checkbox("Overhead resource bars", &settings.overhead_resource_bars);
    sounds.item(bars, MenuSound::Adjust);
    const bool names = ImGui::Checkbox("Overhead names", &settings.nameplates);
    sounds.item(names, MenuSound::Adjust);
    ImGui::TextWrapped("Visit Controls to adjust look sensitivity and keyboard bindings.");
    return scale || bars || names;
}

bool draw_menu_controls_settings(Settings &settings, Input &input, MenuSounds *sounds) {
    bool changed = false;
    ImGui::SeparatorText("Look and aim");
    const bool reset = ImGui::SmallButton("Reset aim sensitivity");
    if (sounds)
        sounds->item(reset, MenuSound::Adjust);
    if (reset) {
        settings.mouse_aim_sensitivity = settings.controller_aim_sensitivity = 1.f;
        changed = true;
    }
    const auto sensitivity = [&](const char *label, const char *id, float &value) {
        ImGui::TextUnformatted(label);
        ImGui::SetNextItemWidth(-1);
        changed |= ImGui::SliderFloat(id, &value, Settings::minimum_aim_sensitivity,
                                      Settings::maximum_aim_sensitivity, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
        if (sounds)
            sounds->item(ImGui::IsItemDeactivatedAfterEdit(), MenuSound::Adjust);
    };
    sensitivity("Mouse look / aim sensitivity", "##mouse-aim-sensitivity", settings.mouse_aim_sensitivity);
    sensitivity("Controller look / aim sensitivity", "##controller-aim-sensitivity", settings.controller_aim_sensitivity);
    ImGui::TextDisabled("1.00x is the original sensitivity.");
    ImGui::SeparatorText("Mouse and controller");
    ImGui::TextWrapped("Mouse: left button uses primary; right-drag looks and may use secondary; wheel zooms.");
    ImGui::TextWrapped("Controller: left stick moves, right stick looks, A jumps/possesses, X interacts, "
                       "RT uses primary, LT uses secondary, and Start/B opens the menu.");
    ImGui::TextDisabled("Mouse and controller bindings are fixed.");
    ImGui::SeparatorText("Keyboard bindings");
    ImGui::TextWrapped("Select an action and press a key. Existing bindings swap; Escape cancels. "
                       "Escape and F10 are reserved.");
    if (input.binding()) {
        ImGui::TextColored({1, .8f, .4f, 1}, "Press a key for %s", action_name(*input.pending_action()));
        const bool cancel = ImGui::Button("Cancel rebinding", {-1, 0});
        if (sounds)
            sounds->item(cancel, MenuSound::Back);
        if (cancel)
            input.cancel_binding();
    }
    if (ImGui::BeginTable("Keyboard actions", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 2.f);
        ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch, 1.f);
        for (unsigned i = 0; i < static_cast<unsigned>(Action::Count); ++i) {
            const auto action = static_cast<Action>(i);
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextWrapped("%s", action_name(action));
            ImGui::TableNextColumn();
            const auto key = input.binding(action);
            const char *name = SDL_GetScancodeName(key);
            const bool waiting = input.pending_action() == action;
            ImGui::BeginDisabled(input.binding() && !waiting);
            const bool select = ImGui::Button(waiting ? "Press a key..." : name && *name ? name : "Unbound", {-1, 0});
            ImGui::EndDisabled();
            if (sounds)
                sounds->item(select);
            if (select) {
                if (waiting)
                    input.cancel_binding();
                else
                    input.rebind(action);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    return changed;
}

bool draw_game_menu_settings(GameMenuNavigation &navigation, GameMenuPage page, Settings &settings, Input &input,
                             AppRuntime &runtime) {
    if (page == GameMenuPage::Settings) {
        if (game_menu_button(navigation, "Graphics"))
            navigation.show(GameMenuPage::Graphics);
        if (game_menu_button(navigation, "Audio"))
            navigation.show(GameMenuPage::Audio);
        if (game_menu_button(navigation, "Interface"))
            navigation.show(GameMenuPage::Interface);
        if (game_menu_button(navigation, "Controls"))
            navigation.show(GameMenuPage::Controls);
    } else if (page == GameMenuPage::Graphics)
        return draw_graphics_settings(settings, runtime, &navigation.sounds);
    else if (page == GameMenuPage::Audio)
        return draw_menu_audio_settings(settings, navigation.sounds);
    else if (page == GameMenuPage::Interface)
        return draw_menu_interface_settings(settings, navigation.sounds);
    else if (page == GameMenuPage::Controls)
        return draw_menu_controls_settings(settings, input, &navigation.sounds);
    return false;
}

SessionMenuRequests draw_session_menu(GameMenuNavigation &navigation, const SessionMenuOptions &options,
                                      Settings &settings, Input &input, AppRuntime &runtime,
                                      const std::function<void()> &character, const std::function<void()> &teams) {
    if (options.content && options.content->world && runtime.window())
        return draw_content_session_menu(navigation,options,settings,input,runtime,*options.content);
    SessionMenuRequests request;
    const auto page = navigation.page;
    const char *heading = page == GameMenuPage::Root ? (options.started ? "Paused" : options.session) :
                          page == GameMenuPage::Character ? options.character :
                          page == GameMenuPage::Actions ? "Battle actions" :
                          page == GameMenuPage::Teams ? "Team settings" :
                          page == GameMenuPage::Graphics ? "Graphics" :
                          page == GameMenuPage::Audio ? "Audio" :
                          page == GameMenuPage::Interface ? "Interface" :
                          page == GameMenuPage::Controls ? "Controls" : "Settings";
    const int actions = page == GameMenuPage::Root
                            ? 4 + (options.teams ? 1 : 0) +
                                  ((options.started || options.map || options.restart || options.console) ? 1 : 0)
                        : page == GameMenuPage::Actions
                            ? (options.started ? 1 : 0) + (options.map ? 1 : 0) +
                                  (options.restart ? 1 : 0) + (options.console ? 1 : 0)
                        : page == GameMenuPage::Settings ? 4 : 0;
    begin_game_menu(navigation, options.window, heading, actions);
    if (page == GameMenuPage::Root) {
        if (options.started && game_menu_button(navigation, "Resume battle"))
            request.resume = true;
        if (game_menu_button(navigation, options.character))
            navigation.show(GameMenuPage::Character);
        if (!options.started && game_menu_button(navigation, options.watch))
            request.watch = true;
        if ((options.started || options.map || options.restart || options.console) &&
            game_menu_button(navigation, "Battle actions"))
            navigation.show(GameMenuPage::Actions);
        if (options.teams && game_menu_button(navigation, "Team settings"))
            navigation.show(GameMenuPage::Teams);
        if (game_menu_button(navigation, "Settings"))
            navigation.show(GameMenuPage::Settings);
        if (game_menu_button(navigation, options.exit))
            request.exit = true;
    } else if (page == GameMenuPage::Character) {
        character();
    } else if (page == GameMenuPage::Actions) {
        if (options.started && game_menu_button(navigation, options.watch))
            request.watch = true;
        if (options.map && game_menu_button(navigation, "Battle map"))
            request.map = true;
        if (options.restart && game_menu_button(navigation, "New battle"))
            request.restart = true;
        if (options.console && game_menu_button(navigation, "Developer console"))
            request.console = true;
    } else if (page == GameMenuPage::Teams) {
        teams();
    } else {
        request.save = draw_game_menu_settings(navigation, page, settings, input, runtime);
    }
    end_game_menu(navigation, page);
    if (page == GameMenuPage::Controls && navigation.page != page && input.binding())
        input.cancel_binding();
    return request;
}

UiRequests draw_shell(UiState &ui, World &world, CameraRig &camera, Settings &settings, Input &input, AppRuntime &runtime) {
    UiRequests request;
    if (!ui.menu)
        return request;
    auto &navigation = ui.menu_navigation;
    const auto *arena = world.arena_match();
    const auto &catalog = world.catalog();
    SessionContent content;
    content.world = &world;
    content.team_count = world.faction_count();
    for (const auto &[id,unit] : catalog.units)
        if (unit.discover && unit.menu && unit.spawn) content.roles.push_back(id);
    content.role = content.roles.empty() ? 0 : std::min<std::size_t>(std::max(0,ui.spawn_unit),content.roles.size()-1);
    content.select_role = [&](std::size_t role) { ui.spawn_unit = static_cast<int>(role); };
    content.team=ui.spawn_faction;
    content.select_team=[&](int team) {
        ui.spawn_faction=team;
        if(!world.can_deploy(team,ui.spawn_site))ui.spawn_site={};
    };
    content.can_join = [&](int team) {
        if(content.roles.empty())return false;
        if(!arena)return world.can_deploy(team,ui.spawn_site);
        const auto index=std::clamp<std::size_t>(ui.spawn_unit,0,content.roles.size()-1);
        return std::ranges::any_of(world.actors(),[&](Handle body) {
            const auto *actor=world.inspect(body);
            return actor && actor->faction==team && actor->base==content.roles[index] && arena->can_possess(body);
        });
    };
    content.join = [&](int team) {
        const auto index = std::clamp<std::size_t>(ui.spawn_unit,0,content.roles.size()-1);
        const auto chosen = world.start_player(content.roles[index],team,ui.spawn_site);
        if (!chosen) throw std::runtime_error("Character deployment is unavailable for this class and team");
        ui.spawn_faction=team; ui.selected=chosen; ui.player_target={};
        camera.focus(world.inspect(chosen)->position,11);camera.pitch=.33;
        ui.menu=false;ui.started=true;navigation.show(GameMenuPage::Root);ui.message.clear();
    };
    content.changed = [&](bool combat,bool spawn,std::optional<SpawnPauses> pauses) {
        request.combat_ai_changed|=combat;request.spawn_roster_changed|=spawn;request.save|=combat||spawn;
        if(pauses)request.spawn_pauses=pauses;
    };
    content.message=ui.message;
    if(!arena)content.sites.push_back({"home",ui.deployment_label?ui.deployment_label:"Castle exterior",world.can_deploy(ui.spawn_faction,{})});
    content.site=ui.spawn_site?format_ref_id(ui.spawn_site.ref):"home";
    for(const auto &site:world.outposts())
        if(world.shares_deployment(ui.spawn_faction,site.owner))
            content.sites.push_back({format_ref_id(site.building->handle.ref),site.name,world.can_deploy(ui.spawn_faction,site.building->handle)});
    content.select_site=[&](std::string_view id) {
        if(id=="home") {ui.spawn_site={};return;}
        for(const auto &site:world.outposts())
            if(format_ref_id(site.building->handle.ref)==id && world.can_deploy(ui.spawn_faction,site.building->handle)) {
                ui.spawn_site=site.building->handle;return;
            }
        throw std::runtime_error("The deployment site is no longer available");
    };
    const SessionMenuOptions options{.window = "Main menu",
                                     .session = arena ? "Arena deployment" : "Battlefield",
                                     .character = arena ? "Choose fighter" : "Character and battlefield",
                                     .watch = arena ? "Watch the match" : "Watch the war",
                                     .exit = ui.front_menu_available ? (arena ? "Return to Arena lobby" : "Return to title") : "Quit",
                                     .started = ui.started,
                                     .teams = arena || combat_ai::sandbox_map(world.terrain().recipe().id), .restart = arena != nullptr, .content = &content};
    const auto menu = draw_session_menu(navigation, options, settings, input, runtime, [&] {
        if (arena) {
            if (!arena->ready())
                ImGui::TextWrapped("%s", arena->placement_failed() ? "Lower fighters per team in the Arena lobby."
                                                                : "Enable at least two kingdoms in Team settings.");
            else if (arena->player_lives() == 0)
                ImGui::TextWrapped("Your fighter is out of lives until the next round.");
        } else {
            ImGui::TextWrapped("Enter a curved world as a character, or watch the battle.");
        }
        ImGui::SeparatorText("Your character");
        ImGui::TextUnformatted("Kingdom");
        ImGui::SetNextItemWidth(-1);
        ImGui::Combo(
            "##kingdom", &ui.spawn_faction,
            [](void *p, int i) { return static_cast<const Catalog *>(p)->factions[i].name.c_str(); },
            const_cast<Catalog *>(&catalog), static_cast<int>(catalog.factions.size()));
        std::vector<const UnitDef *> units;
        const auto arena_bodies = arena ? world.actors() : std::vector<Handle>{};
        for (const auto &[id, unit] : catalog.units)
            if (unit.discover && unit.menu && unit.spawn && (arena
                ? std::ranges::any_of(arena_bodies, [&](Handle body) {
                      const auto *actor = world.inspect(body);
                      return actor && actor->faction == ui.spawn_faction && actor->base == id && arena->can_possess(body);
                  })
                : world.spawn_class_allowed(ui.spawn_faction, id)))
                units.push_back(&unit);
        if (!units.empty()) {
            ui.spawn_unit = std::clamp(ui.spawn_unit, 0, static_cast<int>(units.size()) - 1);
            ImGui::TextUnformatted("Role");
            ImGui::SetNextItemWidth(-1);
            ImGui::Combo(
                "##role", &ui.spawn_unit,
                [](void *p, int i) {
                    return (*static_cast<std::vector<const UnitDef *> *>(p))[i]->name.c_str();
                },
                &units, static_cast<int>(units.size()));
            const auto &role = *units[ui.spawn_unit];
            ImGui::TextWrapped("%.0f health  |  %.1f m/s", role.health, role.speed);
        }
        const auto selected = std::find_if(world.outposts().begin(), world.outposts().end(), [&](const auto &site) {
            return world.shares_deployment(ui.spawn_faction, site.owner) && site.building->handle == ui.spawn_site;
        });
        if (selected == world.outposts().end())
            ui.spawn_site = {};
        const bool available = world.can_deploy(ui.spawn_faction, ui.spawn_site);
        if (!arena) {
            ImGui::TextUnformatted("Deploy from");
            ImGui::SetNextItemWidth(-1);
            const char *home = ui.deployment_label ? ui.deployment_label : "Castle exterior";
            if (ImGui::BeginCombo("##deployment", ui.spawn_site ? selected->name.c_str() : home)) {
                if (ImGui::Selectable(home, !ui.spawn_site))
                    ui.spawn_site = {};
                for (const auto &site : world.outposts()) {
                    if (!world.shares_deployment(ui.spawn_faction, site.owner))
                        continue;
                    const bool safe = world.can_deploy(ui.spawn_faction, site.building->handle);
                    const auto label = site.name + (site.owner == ui.spawn_faction ? "" : " (allied)") +
                                       (safe ? "" : " (unavailable)");
                    if (ImGui::Selectable(label.c_str(), ui.spawn_site == site.building->handle,
                                          safe ? ImGuiSelectableFlags_None : ImGuiSelectableFlags_Disabled))
                        ui.spawn_site = site.building->handle;
                }
                ImGui::EndCombo();
            }
            if (!available)
                ImGui::TextDisabled("Choose a safe deployment site.");
            const auto &space = world.terrain().space();
            char battlefield_heading[80];
            SDL_snprintf(battlefield_heading, sizeof(battlefield_heading), "Battlefield  |  %s",
                         geometry_label(space.geometry(), space.radius()).c_str());
            ImGui::SeparatorText(battlefield_heading);
            int map = settings.map;
            ImGui::SetNextItemWidth(-1);
            if (ImGui::Combo(
                    "##battlefield", &map,
                    [](void *p, int i) { return static_cast<const Catalog *>(p)->maps[i].name.c_str(); },
                    const_cast<Catalog *>(&catalog), static_cast<int>(catalog.maps.size()))) {
                request.rebuild = true;
                request.map = map;
            }
        }
        if (!ui.message.empty()) {
            ImGui::Spacing();
            ImGui::TextWrapped("%s", ui.message.c_str());
        }
        ImGui::BeginDisabled(units.empty() || request.rebuild || (!arena && !available));
        if (game_menu_button(navigation, arena ? "Play as fighter" : "Play as character")) {
            const auto chosen = world.start_player(units[ui.spawn_unit]->id, ui.spawn_faction, ui.spawn_site);
            if (chosen) {
                ui.selected = chosen;
                ui.player_target = {};
                const auto *actor = world.inspect(chosen);
                camera.focus(actor->position, 11);
                camera.pitch = .33;
                ui.message = "WASD move, hold Shift to sprint, Space jumps. LMB / X uses your ability.";
                ui.menu = false;
                ui.started = true;
                navigation.show(GameMenuPage::Root);
                ImGui::SetWindowFocus(nullptr);
            } else
                ui.message = "Character deployment is unavailable. Try another role or kingdom.";
        }
        ImGui::EndDisabled();
    }, [&] {
        if (arena && ui.started)
            ImGui::TextWrapped("Roster and team changes apply at the next round or when you start a new battle.");
        const auto changed = draw_team_settings(settings, world, runtime.combat_models);
        request.combat_ai_changed = changed.combat;
        request.spawn_roster_changed = changed.spawn;
        request.spawn_pauses = changed.pauses;
        request.save |= changed.combat || changed.spawn;
        if (ui.message.starts_with("Adaptive combat AI"))
            ImGui::TextWrapped("%s", ui.message.c_str());
    });
    request.save |= menu.save;
    request.restart = menu.restart;
    if (menu.resume) {
        ui.menu = false;
        navigation.show(GameMenuPage::Root);
        ImGui::SetWindowFocus(nullptr);
    }
    if (menu.watch) {
        world.end_player_session();
        ui.spectated = {};
        ui.fallen = false;
        focus_battle(world, camera);
        ui.menu = false;
        ui.started = true;
        navigation.show(GameMenuPage::Root);
        ImGui::SetWindowFocus(nullptr);
    }
    if (menu.exit) {
        request.return_to_title = ui.front_menu_available;
        request.quit = !ui.front_menu_available;
    }
    return request;
}

UiRequests draw_arena_results(UiState &ui, const World &world) {
    UiRequests requests;
    const auto &arena = *world.arena_match();
    const auto &factions = world.catalog().factions;
    auto &navigation = ui.menu_navigation;
    const auto summary = arena.match_winner() < 0 ? std::string("Match drawn") :
        factions[arena.match_winner()].name + " wins";
    begin_game_menu(navigation, "Arena result", "Match complete", 8, summary.c_str());
    if (ui.message.starts_with("Match restart failed"))
        ImGui::TextWrapped("%s", ui.message.c_str());
    if (ImGui::BeginTable("Final standings", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Kingdom");
        ImGui::TableSetupColumn("Rounds won");
        ImGui::TableSetupColumn("Final round score");
        ImGui::TableHeadersRow();
        for (unsigned team = 0; team < world.faction_count(); ++team) {
            if (!arena.playing(team) && !arena.wins(team))
                continue;
            ImGui::TableNextRow();
            if (static_cast<int>(team) == arena.match_winner())
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, IM_COL32(77, 86, 45, 200));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(factions[team].name.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%llu", static_cast<unsigned long long>(arena.wins(team)));
            ImGui::TableNextColumn();
            ImGui::Text("%lld", static_cast<long long>(arena.score(team)));
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("%llu %s played  |  %llu %s", static_cast<unsigned long long>(arena.round()),
                        arena.round() == 1 ? "round" : "rounds", static_cast<unsigned long long>(arena.draws()),
                        arena.draws() == 1 ? "draw" : "draws");
    ImGui::Spacing();
    requests.restart = game_menu_button(navigation, "Play again");
    if (game_menu_button(navigation, ui.front_menu_available ? "Return to Arena lobby" : "Quit")) {
        requests.return_to_title = ui.front_menu_available;
        requests.quit = !ui.front_menu_available;
    }
    end_game_menu(navigation, GameMenuPage::Root);
    return requests;
}
} // namespace curved
