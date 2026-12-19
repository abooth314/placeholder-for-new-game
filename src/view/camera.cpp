#include "view/camera.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace curved {
namespace {
constexpr double spherical_camera_limit = 1.42;
constexpr double spherical_overview_distance = .95;
constexpr double overhead_pitch = 1.53;
}
std::array<double, 4> Camera::coordinates(h3::Vec p) const {
    if (space.flat()) {
        const auto relative = p - position * p.t;
        return {p.t, space.dot(relative, right), space.dot(relative, up), space.dot(relative, forward)};
    }
    return {(space.spherical() ? 1 : -1) * space.dot(p, position), space.dot(p, right), space.dot(p, up),
            space.dot(p, forward)};
}
std::array<double, 2> Camera::inverse_depth_bounds() const {
    const double L = space.radius();
    if (space.flat())
        return {L / .2, L / far_distance};
    if (space.spherical())
        return {1 / std::tan(.2 / L), 1 / std::tan(closed_ground ? std::numbers::pi - .001 : 1.50)};
    return {1 / std::tanh(.2 / L), 1 / std::tanh(far_distance / L)};
}
SphericalFrustum::SphericalFrustum(const Camera &camera)
    : space_(camera.space), focal_(1 / std::tan(camera.fov * .5)) {
    const double horizontal = focal_ / camera.aspect;
    const auto [x, y] = camera.projection_offset;
    const auto [near, far] = camera.inverse_depth_bounds();
    planes_ = {{{0, horizontal, 0, 1 + x}, {0, -horizontal, 0, 1 - x},
                {0, 0, focal_, 1 + y}, {0, 0, -focal_, 1 - y},
                {-1, 0, 0, near}, {1, 0, 0, -far}}};
    for (auto &plane : planes_) {
        const double norm = std::hypot(std::hypot(plane[0], plane[1]), std::hypot(plane[2], plane[3]));
        for (auto &value : plane)
            value /= norm;
    }
}
bool SphericalFrustum::intersects(const std::array<double, 4> &center, double radius) const {
    // The shader's homogeneous clipping planes are linear in these native
    // coordinates. The unit-sphere chord bounds every part of the model.
    const double chord = space_.chord(radius) + 1e-7;
    for (const auto &p : planes_)
        if (p[0] * center[0] + p[1] * center[1] + p[2] * center[2] + p[3] * center[3] < -chord)
            return false;
    return true;
}
double SphericalFrustum::projected_diameter(const std::array<double, 4> &center, double radius, int height) const {
    const double chord = space_.chord(radius), forward = center[3];
    if (forward <= chord)
        return height;
    // Bound the projected offset while both numerator and perspective depth
    // can vary across the model. Near the antipode depth shrinks again.
    const double off_axis = std::max(std::abs(center[1]), std::abs(center[2])) / forward;
    return std::min<double>(height, height * focal_ * chord * (1 + off_axis) / (forward - chord));
}
OpenFrustum::OpenFrustum(const Camera &camera) : flat_(camera.space.flat()) {
    const double focal = 1 / std::tan(camera.fov * .5);
    const double horizontal = focal / camera.aspect;
    const auto [x, y] = camera.projection_offset;
    const auto [near, far] = camera.inverse_depth_bounds();
    planes_ = {{{0, horizontal, 0, 1 + x}, {0, -horizontal, 0, 1 - x},
                {0, 0, focal, 1 + y}, {0, 0, -focal, 1 - y},
                {-1, 0, 0, near}, {1, 0, 0, -far}}};
    for (auto &plane : planes_) {
        const double norm = std::sqrt(plane[1] * plane[1] + plane[2] * plane[2] +
                                      plane[3] * plane[3] - (flat_ ? 0. : plane[0] * plane[0]));
        for (auto &component : plane)
            component /= norm;
    }
}
bool OpenFrustum::intersects(const std::array<double, 4> &center, double radius_in_coordinate_units) const {
    return intersects_reach(center, (flat_ ? radius_in_coordinate_units : std::sinh(radius_in_coordinate_units)) + 1e-7);
}
bool OpenFrustum::intersects_reach(const std::array<double, 4> &center, double reach) const {
    // The normalized plane gives scaled signed distance in flat space and its hyperbolic sine in H3.
    return std::none_of(planes_.begin(), planes_.end(), [&](const auto &plane) {
        return plane[0] * center[0] + plane[1] * center[1] + plane[2] * center[2] + plane[3] * center[3] < -reach;
    });
}
Camera CameraRig::view(const h3::Space &h, double aspect) const {
    if (free) {
        auto c = flying_;
        c.aspect = aspect;
        return c;
    }
    const auto f = h.frame(target);
    const auto horizontal = f.east * std::sin(yaw) + f.north * std::cos(yaw);
    const auto right = (f.east * -std::cos(yaw) + f.north * std::sin(yaw)) * (reflected_chart ? -1. : 1.);
    const bool globe = h.spherical() && map_radius > h.radius() * 1.5;
    if (first_person)
        return {target,
                right,
                f.up * std::cos(pitch) + horizontal * std::sin(pitch),
                horizontal * (-std::cos(pitch)) + f.up * std::sin(pitch),
                std::lerp(1.1344640138, .73, aim_zoom),
                aspect, h, {}, globe, far_distance, {}, reflected_chart};
    // Looking up must not lower the boom into the ground. Keep its physical
    // elevation and rotate the lens independently below the ordinary orbit.
    const double boom_pitch = orbit_noclip_ ? pitch : std::max(.17, pitch);
    const auto direction = horizontal * std::cos(boom_pitch) + f.up * std::sin(boom_pitch);
    const double limit = (h.spherical() ? spherical_camera_limit : 11.5) * h.radius();
    const double numeric_limit =
        std::max(0., limit - (globe ? std::abs(h.height(target)) : h.dist(h3::origin(), target)));
    const double actual = std::min({distance, collision_distance, numeric_limit});
    const double r = actual / h.radius();
    double fov = std::lerp(.872664625997, .64, aim_zoom);
    std::array<double, 2> offset{};
    if (h.spherical() && !follow && r > .65 && pitch > 1.15) {
        // Fit the cap at the overview pose, then blend back to the normal lens
        // as the spectator tilts down or zooms in. Scrolling remains monotonic.
        const double projected = std::tan(std::min(.75, map_radius / h.radius())) /
                                 std::sin(spherical_overview_distance);
        const auto [left, top] = overview_insets;
        const double available = std::min(1 - top, aspect * (1 - left));
        const double wide = 2 * std::atan(1.22 * projected / available);
        const double distance_blend = std::min(1., (r - .65) / (spherical_overview_distance - .65));
        const double tilt_blend = std::min(1., (pitch - 1.15) / (overhead_pitch - 1.15));
        const double blend = distance_blend * tilt_blend;
        const double weight = blend * blend * (3 - 2 * blend);
        fov = std::lerp(fov, std::max(fov, wide), weight);
        offset = {left * weight, -top * weight};
    }
    const auto up = f.up * std::cos(boom_pitch) - horizontal * std::sin(boom_pitch);
    const auto forward = h.flat() ? direction * -1 :
        target * ((h.spherical() ? 1 : -1) * h.sine(r)) - direction * h.cosine(r);
    const double tilt = boom_pitch - pitch;
    return {h.exp(target, direction * actual),
            right,
            up * std::cos(tilt) - forward * std::sin(tilt),
            forward * std::cos(tilt) + up * std::sin(tilt),
            fov, aspect, h, offset, globe, far_distance, {}, reflected_chart};
}
double CameraRig::aim_elevation(bool siege) const {
    return first_person ? pitch : (siege ? .68 : .33) - pitch;
}
std::optional<Camera> CameraRig::obstructed_character_view(const h3::Space &h, double aspect, bool siege) const {
    if (free || first_person || mounted_ || collision_distance >= minimum_orbit_clearance)
        return {};
    // With very little room behind the actor, use its eye and actual aiming
    // elevation. Preserve the requested orbit so it returns as space opens.
    auto eye = *this;
    eye.track(h, h.offset(target, 0, eye_height - orbit_height, 0), true);
    eye.first_person = true;
    eye.pitch = aim_elevation(siege);
    return eye.view(h, aspect);
}
void CameraRig::toggle_free(const h3::Space &h, double aspect) {
    if (!free) {
        flying_ = view(h, aspect);
        flying_.projection_offset = {};
        flight_base_fov_ = flying_.fov;
        free = true;
        follow = false;
    } else {
        const auto b = h.ground(flying_.position);
        const double d = h.dist(h3::origin(), b);
        target = d > map_radius ? h.point(map_radius, std::atan2(b.z, b.x)) : b;
        distance = 42;
        pitch = .9;
        free = false;
    }
}
void CameraRig::orbit(double x, double y, bool noclip, double sensitivity) {
    orbit_noclip_ = noclip;
    if (x == 0 && y == 0)
        return;
    x *= sensitivity;
    y *= sensitivity;
    if (free)
        look(x * .005, -y * .004);
    else {
        yaw += x * (reflected_chart ? -.006 : .006);
        pitch = first_person ? std::clamp(pitch - y * .004, -maximum_aim_elevation, maximum_aim_elevation)
                             : std::clamp(pitch + y * .004, noclip ? -1.12 : minimum_orbit_pitch, overhead_pitch);
    }
}
void CameraRig::zoom(double log_scale, double minimum_orbit_distance) {
    const double scale = std::exp(-log_scale);
    if (free) {
        if (log_scale == 0)
            return;
        constexpr double radians = std::numbers::pi / 180;
        const double half_width = std::tan(flying_.fov * .5) * scale;
        flying_.fov = std::clamp(2 * std::atan(half_width), 10 * radians, std::max(100 * radians, flight_base_fov_));
    } else
        distance = std::clamp(distance * scale, minimum_orbit_distance, zoom_limit());
}
void CameraRig::fly(const h3::Space &h, double right, double rise, double forward, double metres, int speed_direction) {
    if (!free || (right == 0 && rise == 0 && forward == 0))
        return;
    constexpr double speed_factor = 3.;
    const double modifier = speed_direction > 0 ? speed_factor : speed_direction < 0 ? 1 / speed_factor : 1.;
    // Scale travel with the width of the perspective lens for finer motion when zoomed in.
    const double view_scale = std::tan(flying_.fov * .5) / std::tan(flight_base_fov_ * .5);
    const double step = metres * modifier * view_scale / std::max(1., std::hypot(right, rise, forward));
    move(h, right * step, rise * step, forward * step);
}
void CameraRig::look(double y, double p) {
    if (!free)
        return;
    const auto r = flying_.right, f = flying_.forward;
    flying_.right = r * std::cos(y) - f * std::sin(y);
    flying_.forward = f * std::cos(y) + r * std::sin(y);
    const auto u = flying_.up, forward = flying_.forward;
    flying_.up = u * std::cos(p) - forward * std::sin(p);
    flying_.forward = forward * std::cos(p) + u * std::sin(p);
}
void CameraRig::move(const h3::Space &h, double right, double rise, double forward) {
    if (right == 0 && rise == 0 && forward == 0)
        return;
    if (free) {
        const auto old = flying_.position;
        const auto p = h.exp(old, flying_.right * right + h.frame(old).up * rise + flying_.forward * forward);
        const double limit = h.spherical() ? spherical_camera_limit * h.radius() : std::max(180., map_radius + 60);
        if ((flying_.closed_ground ? std::abs(h.height(p)) : h.dist(h3::origin(), p)) > limit)
            return;
        flying_.right = h.unit(h.transport(old, p, flying_.right));
        flying_.up = h.unit(h.transport(old, p, flying_.up));
        flying_.forward = h.unit(h.transport(old, p, flying_.forward));
        flying_.position = p;
    } else {
        const auto p = h.offset(target, movement_east(yaw, right, forward, reflected_chart), 0,
                                movement_north(yaw, right, forward, reflected_chart));
        if ((h.spherical() && map_radius > 1.5 * h.radius()) || h.dist(h3::origin(), h.ground(p)) < map_radius)
            track(h, p);
        follow = false;
    }
}
double CameraRig::movement_east(double yaw, double right, double forward, bool reflected_chart) {
    if (reflected_chart)
        right = -right;
    return -right * std::cos(yaw) - forward * std::sin(yaw);
}
double CameraRig::movement_north(double yaw, double right, double forward, bool reflected_chart) {
    if (reflected_chart)
        right = -right;
    return right * std::sin(yaw) - forward * std::cos(yaw);
}
h3::Vec CameraRig::screen_ray(const Camera &camera, double x, double y, double width, double height) {
    const double tangent = std::tan(camera.fov * .5);
    return camera.space.unit(camera.forward +
        camera.right * ((x / width * 2 - 1 - camera.projection_offset[0]) * tangent * camera.aspect) +
        camera.up * ((1 - y / height * 2 - camera.projection_offset[1]) * tangent));
}
double CameraRig::yaw_at(const h3::Space &h, h3::Vec p) const {
    // A jump to the opposite point has no unique transport path. Continuous
    // tracking steps always have a short arc, including at the chart switch.
    if (!h.spherical() || h.dot(h.ground(target), h.ground(p)) > -1 + 1e-12)
        return h.transport_yaw(target, p, yaw);
    return yaw;
}
void CameraRig::track(const h3::Space &h, h3::Vec p, bool carry_heading) {
    if (carry_heading || h.spherical())
        yaw = yaw_at(h, p);
    target = p;
}
void CameraRig::focus(h3::Vec p, double zoom) {
    mounted_ = restore_first_person_ = orbit_noclip_ = false;
    collision_distance = 1000;
    first_person = false;
    target = p;
    distance = zoom;
    pitch = .85;
    free = false;
    follow = false;
}
void CameraRig::overview(h3::Vec p, const h3::Space &h) {
    mounted_ = restore_first_person_ = orbit_noclip_ = false;
    first_person = false;
    target = p;
    // At the overhead pose the projected disk radius is tanh(R/L)/sinh(H/L).
    // Fit it to the view instead of raising the camera in proportion to area.
    distance = h.flat() ? map_radius / .33 : h.radius() * (h.spherical() ? spherical_overview_distance
                                           : std::asinh(std::tanh(map_radius / h.radius()) / .33));
    pitch = overhead_pitch;
    collision_distance = 1000;
    aim_zoom = 0;
    free = false;
    follow = false;
}
bool CameraRig::toggle_first_person() {
    if (mounted_)
        return false;
    if (!first_person) {
        orbit_pitch_ = pitch;
        pitch = .03;
        first_person = true;
        free = false;
    } else {
        pitch = orbit_pitch_;
        first_person = false;
    }
    return true;
}
void CameraRig::set_mounted(bool mounted) {
    if (mounted_ == mounted)
        return;
    if (mounted) {
        restore_first_person_ = first_person;
        if (first_person) {
            const double elevation = pitch;
            toggle_first_person();
            pitch = .33 - elevation;
        }
        mounted_ = true;
    } else {
        mounted_ = false;
        if (restore_first_person_) {
            const double elevation = aim_elevation(false);
            toggle_first_person();
            pitch = std::clamp(elevation, -maximum_aim_elevation, maximum_aim_elevation);
        }
        restore_first_person_ = false;
    }
}
bool CameraRig::keep_above(const h3::Space &h, double minimum_height, double aspect) {
    const auto camera = view(h, aspect);
    if (h.height(camera.position) >= minimum_height)
        return false;
    if (free) {
        const auto previous = flying_.position;
        const auto next = h.lift(h.ground(previous), minimum_height);
        flying_.right = h.unit(h.transport(previous, next, flying_.right));
        flying_.up = h.unit(h.transport(previous, next, flying_.up));
        flying_.forward = h.unit(h.transport(previous, next, flying_.forward));
        flying_.position = next;
    } else if (first_person)
        target = h.lift(h.ground(target), minimum_height);
    else
        for (int step = 0; step < 32 && pitch < overhead_pitch && h.height(view(h, aspect).position) < minimum_height;
             ++step)
            pitch = std::min(overhead_pitch, pitch + .04);
    return true;
}
Projection CameraRig::project(h3::Vec p, const Camera &c, int width, int height) {
    const auto [t, x, y, z] = c.coordinates(p);
    const double f = 1 / std::tan(c.fov * .5);
    if (z <= .000001)
        return {0, 0, z, false};
    const auto [near, far] = c.inverse_depth_bounds();
    if (t > near * z || t < far * z)
        return {0, 0, z, false};
    const double nx = x * f / (c.aspect * z) + c.projection_offset[0];
    const double ny = y * f / z + c.projection_offset[1];
    return {(nx * .5 + .5) * width, (.5 - ny * .5) * height, z, std::abs(nx) < 1.05 && std::abs(ny) < 1.1};
}
} // namespace curved
