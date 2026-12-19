#pragma once
#include "view/quality.hpp"
#include <array>
#include <cstdint>
#include <string_view>

namespace curved {

enum class GraphicsPreset { Low, Medium, High, Ultra, Custom };
enum class GraphicsAdapter { Unknown, Software, Integrated, Discrete };

struct GraphicsHardware {
    bool renderer_available = false;
    GraphicsAdapter adapter = GraphicsAdapter::Unknown;
    int logical_cores = 0;
    int memory_mib = 0;
};

struct GraphicsSettings {
    SceneQuality scene;
    int frame_limit = 0;

    bool operator==(const GraphicsSettings &) const = default;
};

inline constexpr std::array graphics_preset_names{"Low", "Medium", "High", "Ultra", "Custom"};
inline constexpr int match_display = -1;
inline constexpr std::array frame_limits{0, 30, 60, 90, 120, 144, 165, 240, match_display};

GraphicsAdapter classify_graphics_adapter(std::string_view renderer);
std::int64_t graphics_pixel_load(int drawable_width, int drawable_height, int desktop_width, int desktop_height);
GraphicsPreset recommend_graphics(GraphicsHardware hardware, std::int64_t pixels);
GraphicsPreset matching_preset(const GraphicsSettings &settings);
void apply_preset(GraphicsSettings &settings, GraphicsPreset preset);

} // namespace curved
