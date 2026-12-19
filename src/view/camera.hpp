#pragma once
#include "math/hyperbolic.hpp"
#include "sim/weapon.hpp"
#include <algorithm>
#include <array>
#include <optional>
namespace curved {
struct Camera {
    h3::Vec position, right, up, forward;
    double fov = .872664625997, aspect = 1;
    h3::Space space{};
    std::array<double, 2> projection_offset{}; // Clip-space shift of the lens center.
    bool closed_ground = false;
    double far_distance = 280;
    Handle spectator{}; // Actor whose view is being shown, with their controller still active.
    bool reflected_chart = false; // The authored map reverses the native horizontal orientation.
    std::array<double, 4> coordinates(h3::Vec point) const;
    // Camera radial coordinate divided by forward, decreasing with depth.
    std::array<double, 2> inverse_depth_bounds() const;
};
struct Projection {
    double x, y, depth;
    bool visible;
};
class SphericalFrustum {
  public:
    explicit SphericalFrustum(const Camera &camera);
    bool intersects(const std::array<double, 4> &center, double radius) const;
    double projected_diameter(const std::array<double, 4> &center, double radius, int height) const;

  private:
    h3::Space space_;
    double focal_;
    std::array<std::array<double, 4>, 6> planes_;
};
class OpenFrustum {
  public:
    explicit OpenFrustum(const Camera &camera);
    bool intersects(const std::array<double, 4> &center, double radius_in_coordinate_units) const;
    bool intersects_reach(const std::array<double, 4> &center, double reach) const;

  private:
    bool flat_;
    std::array<std::array<double, 4>, 6> planes_;
};
class CameraRig {
  public:
    h3::Vec target = h3::origin();
    double yaw = .35, pitch = .91, distance = 52;
    double collision_distance = 1000;
    double map_radius = 90;
    double far_distance = 280;
    double aim_zoom = 0;
    std::array<double, 2> overview_insets{}; // Fractions covered by the left and top HUD.
    bool free = false, follow = false, first_person = false;
    bool death_hold = false;
    // Configure before entering free flight. Used by maps whose authored east
    // is opposite the native frame's east while their north remains the same.
    bool reflected_chart = false;
    static constexpr double orbit_height = 1.15, eye_height = character_eye_height;
    static constexpr double minimum_orbit_clearance = 1.5;
    static constexpr double maximum_aim_elevation = 1.35;
    static constexpr double minimum_orbit_pitch = .33 - maximum_aim_elevation;
    bool toggle_first_person();
    void set_mounted(bool mounted);
    bool keep_above(const h3::Space &h, double minimum_height, double aspect);
    Camera view(const h3::Space &h, double aspect) const;
    double aim_elevation(bool siege) const;
    std::optional<Camera> obstructed_character_view(const h3::Space &h, double aspect, bool siege) const;
    void toggle_free(const h3::Space &h, double aspect);
    void orbit(double dx, double dy, bool noclip = false, double sensitivity = 1.);
    void zoom(double log_scale, double minimum_orbit_distance);
    void move(const h3::Space &h, double right, double rise, double forward);
    void fly(const h3::Space &h, double right, double rise, double forward, double metres, int speed_direction);
    void look(double yaw, double pitch);
    void focus(h3::Vec p, double zoom = 36);
    double yaw_at(const h3::Space &space, h3::Vec point) const;
    void track(const h3::Space &space, h3::Vec point, bool carry_heading = false);
    void overview(h3::Vec p, const h3::Space &space);
    double zoom_limit() const { return std::max(125., map_radius * 1.30); }
    static Projection project(h3::Vec p, const Camera &camera, int width, int height);
    // Ground-plane camera-relative input in the local east/north frame.
    static double movement_east(double yaw, double right, double forward, bool reflected_chart = false);
    static double movement_north(double yaw, double right, double forward, bool reflected_chart = false);
    static h3::Vec screen_ray(const Camera &camera, double x, double y, double width, double height);

  private:
    Camera flying_;
    double flight_base_fov_ = flying_.fov;
    double orbit_pitch_ = .33;
    bool mounted_ = false, restore_first_person_ = false, orbit_noclip_ = false;
};
} // namespace curved
