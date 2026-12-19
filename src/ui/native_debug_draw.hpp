#pragma once
#include "view/camera.hpp"
#include <imgui.h>
#include <span>
#include <string_view>
#include <vector>

namespace curved {
// A circle on the native constant-normal-height surface at the actor's feet.
// The radius is a local physical length, not a chart or screen radius.
std::vector<h3::Vec> native_debug_foot_ring(const h3::Space &space, h3::Vec feet, double radius);
std::vector<h3::Vec> native_debug_geodesic(const h3::Space &space, h3::Vec from, h3::Vec to);

class NativeDebugDraw {
  public:
    NativeDebugDraw(ImDrawList &draw, const Camera &camera, int width, int height, float scale = 1.f)
        : draw_(draw), camera_(camera), width_(width), height_(height), scale_(scale) {}
    void curve(std::span<const h3::Vec> points, ImU32 color, float thickness = 1.4f, bool dashed = false) const;
    void label(h3::Vec point, std::string_view text, ImU32 color) const;
    // Fixed screen size keeps native sample/end anchors legible when zoomed out.
    void point(h3::Vec point, ImU32 color, float radius = 4.f, bool diamond = false) const;

  private:
    ImDrawList &draw_;
    const Camera &camera_;
    int width_, height_;
    float scale_;
    mutable std::vector<ImVec4> label_boxes_;
};
} // namespace curved
