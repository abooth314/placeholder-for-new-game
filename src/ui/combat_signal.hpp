#pragma once
#include "ai/combat_network.hpp"
#include <imgui.h>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>

namespace curved::bot_ui {
enum class Form { Rectangular, Polar };

inline std::string signal(float real, std::optional<float> imaginary = {}, Form form = Form::Rectangular) {
    char value[128];
    if (!imaginary)
        std::snprintf(value, sizeof(value), "%.5g", static_cast<double>(real == 0 ? 0 : real));
    else if (form == Form::Polar) {
        const double magnitude = std::hypot(real, *imaginary);
        double degrees = magnitude > 1e-12 ? std::atan2(*imaginary, real) * 180. / std::numbers::pi : 0.;
        if (std::abs(degrees) < .05) degrees = 0.;
        std::snprintf(value, sizeof(value), "%.5g ∠ %+.1f°", magnitude, degrees);
    } else
        std::snprintf(value, sizeof(value), "%.5g %c %.5gi", static_cast<double>(real == 0 ? 0 : real),
                      *imaginary < 0 ? '-' : '+', std::abs(static_cast<double>(*imaginary)));
    return value;
}

inline void text(float real, std::optional<float> imaginary = {}, Form form = Form::Rectangular) {
    if (!imaginary || form != Form::Polar) {
        ImGui::TextUnformatted(signal(real, imaginary, form).c_str());
        return;
    }
    const double magnitude = std::hypot(real, *imaginary);
    double degrees = magnitude > 1e-12 ? std::atan2(*imaginary, real) * 180. / std::numbers::pi : 0.;
    if (std::abs(degrees) < .05) degrees = 0.;
    char radius[40], phase[40];
    std::snprintf(radius, sizeof(radius), "%.5g", magnitude);
    std::snprintf(phase, sizeof(phase), "%+.1f°", degrees);
    const auto origin = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetFontSize();
    const float x = origin.x + ImGui::CalcTextSize(radius).x + .12f * height;
    const float y = origin.y + .78f * height;
    ImGui::TextUnformatted((std::string(radius) + "    " + phase).c_str());
    // Draw the angle mark natively: system/default fonts need not contain U+2220.
    auto *draw = ImGui::GetWindowDrawList();
    const auto color = ImGui::GetColorU32(ImGuiCol_Text);
    draw->AddLine({x, y}, {x + .48f * height, y}, color, 1.f);
    draw->AddLine({x, y}, {x + .42f * height, y - .52f * height}, color, 1.f);
}

inline void hint(std::string_view text) {
    if (!text.empty() && ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 29.f);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

inline void value(const char *label, float real, std::string_view explanation,
                  std::optional<float> imaginary = {}, Form form = Form::Rectangular) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextWrapped("%s", label);
    hint(explanation);
    ImGui::TableNextColumn();
    text(real, imaginary, form);
    hint(explanation);
}

inline std::string slot(unsigned index) {
    char text[8];
    std::snprintf(text, sizeof(text), "S%02u", index + 1);
    return text;
}

inline std::string contact(unsigned index, int relation) {
    char text[40];
    const unsigned number = index < combat_ai::contact_count ? index % combat_ai::contacts_per_side + 1 :
                                                               index - combat_ai::contact_count + 1;
    std::snprintf(text, sizeof(text), "%s %02u", relation < 0 ? "Enemy" : relation > 0 ? "Friendly" : "Neutral", number);
    return text;
}

inline unsigned focus_option(unsigned index) {
    using namespace combat_ai;
    return index < contacts_per_side ? index + contacts_per_side + 1 : index < contact_count ?
        index - contacts_per_side + 1 : index + 1;
}
} // namespace curved::bot_ui
