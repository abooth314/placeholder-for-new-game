#pragma once
#include <array>

namespace curved::h3 {
struct Vec {
    double t{}, x{}, y{}, z{};
    Vec operator+(Vec b) const {
        return {t + b.t, x + b.x, y + b.y, z + b.z};
    }
    Vec operator-(Vec b) const {
        return {t - b.t, x - b.x, y - b.y, z - b.z};
    }
    Vec operator*(double s) const {
        return {t * s, x * s, y * s, z * s};
    }
};
double dot(Vec a, Vec b);
double norm(Vec v);
bool finite(Vec p);
bool valid(Vec p);
Vec normalize(Vec p);
Vec project(Vec p, Vec v);
Vec unit(Vec v);
inline Vec origin() {
    return {1, 0, 0, 0};
}
struct Frame {
    Vec east, up, north;
};
enum class Geometry { Hyperbolic, Spherical, Flat };

constexpr const char *geometry_name(Geometry geometry) {
    switch (geometry) {
    case Geometry::Hyperbolic: return "Hyperbolic";
    case Geometry::Spherical: return "Spherical";
    case Geometry::Flat: return "Flat";
    }
    return "";
}

class Space {
  public:
    explicit Space(double radius = 48, Geometry geometry = Geometry::Hyperbolic);
    // The length scale for dimensionless point coordinates. In flat space
    // this is a fixed coordinate scale, independent of the curvature (zero).
    double radius() const {
        return l_;
    }
    Geometry geometry() const { return geometry_; }
    bool hyperbolic() const { return geometry_ == Geometry::Hyperbolic; }
    bool spherical() const {
        return geometry_ == Geometry::Spherical;
    }
    bool flat() const { return geometry_ == Geometry::Flat; }
    double curvature() const {
        return flat() ? 0 : (spherical() ? 1. : -1.) / (l_ * l_);
    }
    double dot(Vec a, Vec b) const;
    double norm(Vec v) const;
    bool valid(Vec p) const;
    Vec project(Vec p, Vec v) const;
    Vec unit(Vec v) const;
    // Trigonometric functions of a dimensionless angle in the active metric.
    double sine(double angle) const;
    double cosine(double angle) const;
    double inverse_sine(double value) const;
    double chord(double metres) const;
    // A monotonic key for point separation, comparable with distance_limit.
    double distance_key(Vec p, Vec q) const;
    double distance_limit(double metres) const;
    double closest_along(Vec origin, Vec unit_direction, Vec point) const;
    double dist(Vec p, Vec q) const;
    Vec exp(Vec p, Vec physical_tangent) const;
    Vec log(Vec p, Vec q) const;
    Vec interpolate(Vec p, Vec q, double fraction) const;
    Vec transport(Vec p, Vec q, Vec v) const;
    Frame transport_frame(Vec p, Vec q, const Frame &frame) const;
    Vec point(double radial, double angle, double height = 0) const;
    Vec ground(Vec p) const;
    double height(Vec p) const;
    // Horizontal scale of the constant-normal-height surface through p.
    double normal_scale(Vec p) const;
    Vec lift(Vec base, double height) const;
    // Fermi chart metres: ground X=u, ground Y=v, normal Z=height.
    // These parameters are not a global Cartesian distance measure.
    std::array<double, 3> fermi(Vec p) const;
    // Use the already projected native base, as with chart_ground.
    std::array<double, 2> fermi_ground(Vec base) const;
    Vec from_fermi(double u, double v, double height = 0) const;
    // Klein coordinates in H3, orthographic coordinates on S3, scaled
    // Cartesian coordinates in flat space.
    double chart_extent(double metres) const;
    Vec from_chart(double x, double z) const;
    double chart_bound() const { return flat() ? 12. : 1.; }
    std::array<double, 2> chart_ground(Vec base) const {
        return spherical() ? std::array{base.x, base.z} : std::array{base.x / base.t, base.z / base.t};
    }
    std::array<double, 2> chart(Vec p) const;
    // Bounds of a projected native metric ball: min X, max X, min Z, max Z.
    std::array<double, 4> chart_window(Vec p, double metres) const;
    Vec up(Vec p) const;
    Frame frame(Vec p, double yaw = 0) const;
    double transport_yaw(Vec from, Vec to, double yaw) const;
    Vec offset(Vec p, double x, double y, double z, double yaw = 0) const;
    Vec isometry(Vec p, Vec from, Vec to) const;

  private:
    void check(Vec p) const;
    Vec project_at_valid_point(Vec p, Vec v) const;
    Vec normalize(Vec p) const;
    double l_;
    Geometry geometry_;
};
} // namespace curved::h3
