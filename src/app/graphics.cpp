#include "app/graphics.hpp"
#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <string>

namespace curved {
namespace {
constexpr std::array presets{
    GraphicsSettings{{55, Detail::Low, Detail::Low, Detail::Low}, 30},
    GraphicsSettings{{75, Detail::Medium, Detail::Medium, Detail::Medium}, 60},
    GraphicsSettings{{90, Detail::High, Detail::High, Detail::High}, 60},
    GraphicsSettings{{100, Detail::High, Detail::High, Detail::High}, match_display},
};
} // namespace

GraphicsAdapter classify_graphics_adapter(std::string_view renderer) {
    std::string name(renderer);
    for (auto &letter : name)
        letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    const auto contains = [&](std::initializer_list<std::string_view> terms) {
        return std::ranges::any_of(terms, [&](std::string_view term) { return name.find(term) != std::string::npos; });
    };
    if (contains({"llvmpipe", "softpipe", "swiftshader", "basic render", "gdi generic", "swrast", "software", "warp"}))
        return GraphicsAdapter::Software;
    if (contains({"geforce", "quadro", "tesla", "nvidia", "radeon rx", "radeon(tm) rx", "radeon pro", "radeon(tm) pro",
                  "arc a", "arc(tm) a", "arc b", "arc(tm) b"}))
        return GraphicsAdapter::Discrete;
    if (contains({"intel", "iris", "uhd graphics", "radeon graphics", "radeon(tm) graphics", "radeon vega",
                  "amd custom gpu", "apple"}))
        return GraphicsAdapter::Integrated;
    return GraphicsAdapter::Unknown;
}

std::int64_t graphics_pixel_load(int drawable_width, int drawable_height, int desktop_width, int desktop_height) {
    const auto area = [](int width, int height) {
        return std::int64_t(std::max(width, 0)) * std::max(height, 0);
    };
    return std::max(area(drawable_width, drawable_height), area(desktop_width, desktop_height));
}

GraphicsPreset recommend_graphics(GraphicsHardware hardware, std::int64_t pixels) {
    if (!hardware.renderer_available || hardware.adapter == GraphicsAdapter::Software ||
        (hardware.logical_cores > 0 && hardware.logical_cores <= 2) ||
        (hardware.memory_mib > 0 && hardware.memory_mib <= 2048) || pixels >= 9000000)
        return GraphicsPreset::Low;
    if (hardware.adapter == GraphicsAdapter::Discrete && hardware.logical_cores >= 8 && hardware.memory_mib >= 8192 &&
        pixels > 0 && pixels <= 3500000)
        return GraphicsPreset::High;
    return GraphicsPreset::Medium;
}

GraphicsPreset matching_preset(const GraphicsSettings &settings) {
    return static_cast<GraphicsPreset>(std::ranges::find(presets, settings) - presets.begin());
}

void apply_preset(GraphicsSettings &settings, GraphicsPreset preset) {
    if (const auto index = static_cast<std::size_t>(preset); index < presets.size())
        settings = presets[index];
}

} // namespace curved
