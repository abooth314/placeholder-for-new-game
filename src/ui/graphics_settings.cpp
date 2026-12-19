#include "ui/graphics_settings.hpp"
#include "app/runtime.hpp"
#include "app/settings.hpp"
#include "ui/game_menu.hpp"
#include "ui/content_interface.hpp"
#include <algorithm>
#include <imgui.h>

namespace curved {
namespace {
const char *preset_name(GraphicsPreset preset) {
    return graphics_preset_names[static_cast<std::size_t>(preset)];
}

void setting_row(const char *label) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-1);
}

bool detail_row(const char *label, Detail &detail) {
    setting_row(label);
    ImGui::PushID(label);
    auto choice = static_cast<int>(detail);
    const bool changed = ImGui::Combo("##detail", &choice, "Low\0Medium\0High\0");
    if (changed)
        detail = static_cast<Detail>(choice);
    ImGui::PopID();
    return changed;
}
} // namespace

bool draw_graphics_settings(Settings &settings, AppRuntime &runtime, MenuSounds *sounds) {
    const auto adjust = [&](bool changed = false) {
        if (sounds)
            sounds->item(changed, MenuSound::Adjust);
        return changed;
    };
    auto &graphics = settings.graphics;
    const auto before = graphics;
    const auto current = matching_preset(graphics);
    const auto recommended = runtime.recommended_graphics();
    if (runtime.graphics_renderer().empty())
        ImGui::TextDisabled("GPU unavailable");
    else
        ImGui::TextWrapped("%s", runtime.graphics_renderer().c_str());

    bool camera_changed = false;
    if (ImGui::BeginTable("Graphics options", 2, ImGuiTableFlags_SizingStretchSame)) {
        setting_row("Display mode");
        int mode = runtime.fullscreen() ? 1 : 0;
        ImGui::BeginDisabled(!runtime.can_set_fullscreen());
        if (adjust(ImGui::Combo("##display-mode", &mode, "Windowed\0Borderless fullscreen\0")))
            runtime.request_fullscreen(mode == 1);
        ImGui::EndDisabled();
        setting_row("Quality preset");
        const bool preset_open = ImGui::BeginCombo("##preset", preset_name(current));
        adjust();
        if (preset_open) {
            for (std::size_t i = 0; i < static_cast<std::size_t>(GraphicsPreset::Custom); ++i) {
                const auto preset = static_cast<GraphicsPreset>(i);
                if (adjust(ImGui::Selectable(preset_name(preset), current == preset)))
                    apply_preset(graphics, preset);
                if (current == preset)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        setting_row("Scene resolution");
        ImGui::SliderInt("##scene-resolution", &graphics.scene.resolution_percent, 50, 100, "%d%%",
                         ImGuiSliderFlags_AlwaysClamp);
        adjust(ImGui::IsItemDeactivatedAfterEdit());
        adjust(detail_row("Scenery detail", graphics.scene.scenery));
        adjust(detail_row("Actor detail", graphics.scene.actors));
        adjust(detail_row("Effects detail", graphics.scene.effects));
        setting_row("Character camera");
        int camera = settings.character_first_person ? 1 : 0;
        camera_changed = adjust(ImGui::Combo("##character-camera", &camera, "Third person\0First person\0"));
        ImGui::SetItemTooltip("Used when joining battle or spectating an actor.");
        if (camera_changed)
            settings.character_first_person = camera == 1;
        setting_row("Frame rate");
        constexpr const char *rates[]{"Uncapped", "30 FPS", "60 FPS", "90 FPS", "120 FPS", "144 FPS", "165 FPS",
                                     "240 FPS", "Match display (VSync)"};
        static_assert(std::size(rates) == frame_limits.size());
        auto index = static_cast<int>(std::ranges::find(frame_limits, graphics.frame_limit) - frame_limits.begin());
        if (adjust(ImGui::Combo("##frame-rate", &index, rates, static_cast<int>(std::size(rates)))))
            graphics.frame_limit = frame_limits[static_cast<unsigned>(index)];
        ImGui::EndTable();
    }
    const bool fps_changed = adjust(ImGui::Checkbox("Show FPS", &settings.show_fps));
    ImGui::Separator();
    ImGui::TextDisabled("Recommended  %s", preset_name(recommended));
    if (adjust(ImGui::Button("Apply Recommended", {-1, 0})))
        apply_preset(graphics, recommended);
    return graphics != before || fps_changed || camera_changed;
}

void draw_fps(double frame_ms, float x_offset, ContentInterface *interface) {
    if (frame_ms <= 0 || ImGui::GetIO().DisplaySize.y <= 0)
        return;
    if(interface) {
        interface->widgets("frame-performance","performance",[&]{return nlohmann::json{{"capabilities",nlohmann::json::array()},{"milliseconds",frame_ms},{"offset",x_offset},{"kind","simple"}};},[](const auto &){return nlohmann::json{{"accepted",false}};});return;
    }
    const auto display = ImGui::GetIO().DisplaySize;
    const float margin = ImGui::GetFontSize() * .7f;
    ImGui::SetNextWindowPos({display.x - margin - x_offset, margin}, ImGuiCond_Always, {1, 0});
    ImGui::SetNextWindowBgAlpha(.88f);
    ImGui::Begin("##graphics-fps", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::Text("%.0f FPS  %.1f ms", 1000. / frame_ms, frame_ms);
    ImGui::End();
}

} // namespace curved
