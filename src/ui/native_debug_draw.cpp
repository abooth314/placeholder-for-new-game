#include "ui/native_debug_draw.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace curved {
namespace {
// Clip a short native chord in the same homogeneous camera frame as the world.
// This keeps curves crossing a screen or near-plane edge from disappearing or
// joining through the back of the camera. Native curves are sampled before this.
bool segment(h3::Vec a, h3::Vec b, const Camera &camera, int width, int height, ImVec2 &start, ImVec2 &end) {
    const auto p = camera.coordinates(a), q = camera.coordinates(b);
    const double focal = 1. / std::tan(camera.fov * .5), horizontal = focal / camera.aspect;
    const auto [near, far] = camera.inverse_depth_bounds();
    const auto [ox, oy] = camera.projection_offset;
    const std::array<std::array<double, 4>, 7> planes{{
        {0, 0, 0, 1}, {-1, 0, 0, near}, {1, 0, 0, -far},
        {0, horizontal, 0, 1 + ox}, {0, -horizontal, 0, 1 - ox},
        {0, 0, focal, 1 + oy}, {0, 0, -focal, 1 - oy}}};
    double lower = 0., upper = 1.;
    for (const auto &plane : planes) {
        double first = 0, last = 0;
        for (unsigned i = 0; i < p.size(); ++i) {
            first += plane[i] * p[i];
            last += plane[i] * q[i];
        }
        if (first < 0 && last < 0)
            return false;
        if ((first < 0) != (last < 0)) {
            const double at = first / (first - last);
            if (first < 0)
                lower = std::max(lower, at);
            else
                upper = std::min(upper, at);
        }
    }
    if (lower > upper)
        return false;
    const auto project = [&](double at) {
        const double x = std::lerp(p[1], q[1], at), y = std::lerp(p[2], q[2], at),
                     z = std::max(1e-10, std::lerp(p[3], q[3], at));
        return ImVec2{static_cast<float>((horizontal * x / z + ox + 1) * width * .5),
                      static_cast<float>((1 - focal * y / z - oy) * height * .5)};
    };
    start = project(lower);
    end = project(upper);
    return std::isfinite(start.x) && std::isfinite(start.y) && std::isfinite(end.x) && std::isfinite(end.y);
}
} // namespace

std::vector<h3::Vec> native_debug_foot_ring(const h3::Space &space, h3::Vec feet, double radius) {
    const auto base = space.ground(feet);
    const auto frame = space.frame(base);
    const double height = space.height(feet), ground_radius = radius / space.normal_scale(feet);
    std::vector<h3::Vec> points;
    constexpr unsigned panels = 64;
    points.reserve(panels + 1);
    for (unsigned i = 0; i <= panels; ++i) {
        const double angle = 2 * std::numbers::pi * i / panels;
        const auto at = space.exp(base, (frame.east * std::sin(angle) + frame.north * std::cos(angle)) * ground_radius);
        points.push_back(space.lift(at, height + .025));
    }
    return points;
}

std::vector<h3::Vec> native_debug_geodesic(const h3::Space &space, h3::Vec from, h3::Vec to) {
    const auto panels = std::clamp(static_cast<unsigned>(std::ceil(space.dist(from, to) / .6)), 1U, 512U);
    std::vector<h3::Vec> points;
    points.reserve(panels + 1);
    for (unsigned i = 0; i <= panels; ++i)
        points.push_back(space.interpolate(from, to, static_cast<double>(i) / panels));
    return points;
}

void NativeDebugDraw::curve(std::span<const h3::Vec> points, ImU32 color, float thickness, bool dashed) const {
    for (std::size_t i = 1; i < points.size(); ++i) {
        if (dashed && (i / 3) % 2)
            continue;
        ImVec2 from, to;
        if (segment(points[i - 1], points[i], camera_, width_, height_, from, to)) {
            draw_.AddLine(from, to, IM_COL32(9, 18, 17, 170), (thickness + 1.6f) * scale_);
            draw_.AddLine(from, to, color, thickness * scale_);
        }
    }
}

void NativeDebugDraw::point(h3::Vec point, ImU32 color, float radius, bool diamond) const {
    const auto at = CameraRig::project(point, camera_, width_, height_);
    if (!at.visible)
        return;
    const ImVec2 center{static_cast<float>(at.x), static_cast<float>(at.y)};
    const float r = radius * scale_;
    if (diamond) {
        const ImVec2 corners[]{{center.x, center.y - r}, {center.x + r, center.y},
                                {center.x, center.y + r}, {center.x - r, center.y}};
        draw_.AddConvexPolyFilled(corners, 4, color);
        draw_.AddPolyline(corners, 4, IM_COL32(9, 18, 17, 245), ImDrawFlags_Closed, 2.f * scale_);
    } else {
        draw_.AddCircleFilled(center, r + 1.6f * scale_, IM_COL32(9, 18, 17, 245), 12);
        draw_.AddCircleFilled(center, r, color, 12);
    }
}

void NativeDebugDraw::label(h3::Vec point, std::string_view text, ImU32 color) const {
    const auto at = CameraRig::project(point, camera_, width_, height_);
    if (!at.visible)
        return;
    const auto size = ImGui::CalcTextSize(text.data(), text.data() + text.size());
    const ImVec2 initial{static_cast<float>(at.x) - size.x * .5f, static_cast<float>(at.y) - size.y - 3.f * scale_};
    const float padding = 4.f * scale_, row = size.y + 2 * padding + 2.f * scale_;
    ImVec2 corner = initial;
    for (int attempt = 0; attempt <= 8; ++attempt) {
        const float shift = attempt == 0 ? 0.f : (attempt % 2 ? -1.f : 1.f) * ((attempt + 1) / 2) * row;
        corner.x = std::clamp(initial.x, padding, std::max(padding, width_ - size.x - padding));
        corner.y = std::clamp(initial.y + shift, padding, std::max(padding, height_ - size.y - padding));
        if (std::ranges::none_of(label_boxes_, [&](const auto &box) {
                return corner.x - padding < box.z && corner.x + size.x + padding > box.x &&
                       corner.y - padding < box.w && corner.y + size.y + padding > box.y;
            }))
            break;
    }
    label_boxes_.push_back({corner.x - padding, corner.y - padding, corner.x + size.x + padding, corner.y + size.y + padding});
    if (std::abs(corner.x - initial.x) > .5f || std::abs(corner.y - initial.y) > .5f) {
        const ImVec2 anchor{static_cast<float>(at.x), static_cast<float>(at.y)};
        const ImVec2 edge{corner.x + size.x * .5f, corner.y < anchor.y ? corner.y + size.y + 2.f * scale_ : corner.y - 2.f * scale_};
        draw_.AddLine(anchor, edge, IM_COL32(9, 18, 17, 190), 2.5f * scale_);
        draw_.AddLine(anchor, edge, color, .9f * scale_);
    }
    draw_.AddRectFilled({corner.x - 4.f * scale_, corner.y - 2.f * scale_},
                        {corner.x + size.x + 4.f * scale_, corner.y + size.y + 2.f * scale_},
                        IM_COL32(9, 20, 18, 218), 3.f * scale_);
    draw_.AddText(corner, color, text.data(), text.data() + text.size());
}
} // namespace curved
