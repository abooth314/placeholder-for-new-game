#include "math/hyperbolic.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace curved::h3 {
namespace {
const double hyperbolic_time_limit = std::cosh(12.0);

double hyperbolic_time(Vec p) {
    return std::hypot(1.0, std::hypot(p.x, std::hypot(p.y, p.z)));
}

double interpolation_angle(Vec p, Vec q) {
    // Treat the spatial coordinates as unit-hyperboloid points. The stored
    // time components can have a residual from floating-point operations.
    p.t = q.t = 0;
    const double time_product = std::sqrt((1 + dot(p, p)) * (1 + dot(q, q)));
    const double one_plus_dot = 1 + dot(p, q);
    double cosh_minus_one = time_product - one_plus_dot;
    if (one_plus_dot >= 0) {
        // Rationalize cosh(angle)-1 when the two terms can nearly cancel.
        // The difference of their squares is |q-p|² + |p×q|² in R³.
        const auto delta = q - p;
        const Vec cross{0, p.y * delta.z - p.z * delta.y, p.z * delta.x - p.x * delta.z,
                        p.x * delta.y - p.y * delta.x};
        cosh_minus_one = (dot(delta, delta) + dot(cross, cross)) / (time_product + one_plus_dot);
    }
    return 2 * std::asinh(std::sqrt(.5 * cosh_minus_one));
}
} // namespace

double dot(Vec a, Vec b) {
    const long double v = -static_cast<long double>(a.t) * b.t + static_cast<long double>(a.x) * b.x +
                          static_cast<long double>(a.y) * b.y + static_cast<long double>(a.z) * b.z;
    return static_cast<double>(v);
}
bool finite(Vec p) {
    return std::isfinite(p.t) && std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}
bool valid(Vec p) {
    return finite(p) && p.t > 0 && p.t < hyperbolic_time_limit && std::abs(dot(p, p) + 1) < 2e-8 * (1 + p.t * p.t);
}
static void check(Vec p) {
    if (!valid(p))
        throw std::domain_error("Invalid or out-of-domain H3 point");
}
double norm(Vec v) {
    if (!finite(v))
        throw std::domain_error("Non-finite tangent");
    const double n = dot(v, v);
    if (n < -1e-8 * (1 + v.t * v.t))
        throw std::domain_error("Timelike vector used as tangent");
    return std::sqrt(std::max(0.0, n));
}
Vec normalize(Vec p) {
    if (!finite(p))
        throw std::domain_error("Cannot normalize non-finite point");
    p.t = hyperbolic_time(p);
    check(p);
    return p;
}
Vec project(Vec p, Vec v) {
    check(p);
    if (!finite(v))
        throw std::domain_error("Invalid tangent");
    return v + p * dot(p, v);
}
Vec unit(Vec v) {
    const auto n = norm(v);
    if (n < 1e-13)
        throw std::domain_error("Zero direction");
    return v * (1 / n);
}
Space::Space(double radius, Geometry geometry) : l_(geometry == Geometry::Flat ? 256 : radius), geometry_(geometry) {
    if (!std::isfinite(l_) || l_ < 4 || l_ > 8192)
        throw std::domain_error("L must be finite in [4,8192] metres");
}
double Space::dot(Vec a, Vec b) const {
    if (hyperbolic())
        return h3::dot(a, b);
    return (spherical() ? a.t * b.t : 0.) + a.x * b.x + a.y * b.y + a.z * b.z;
}
bool Space::valid(Vec p) const {
    if (flat())
        return p.t == 1 && std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)}) <= chart_bound() && finite(p);
    return spherical() ? finite(p) && std::abs(dot(p, p) - 1) < 2e-8 : h3::valid(p);
}
void Space::check(Vec p) const {
    if (!valid(p))
        throw std::domain_error("Invalid or out-of-domain native point");
}
double Space::norm(Vec v) const {
    if (hyperbolic())
        return h3::norm(v);
    if (!finite(v))
        throw std::domain_error("Non-finite tangent");
    return std::sqrt(dot(v, v));
}
Vec Space::normalize(Vec p) const {
    if (hyperbolic())
        return h3::normalize(p);
    return unit(p);
}
Vec Space::project(Vec p, Vec v) const {
    check(p);
    return project_at_valid_point(p, v);
}
Vec Space::project_at_valid_point(Vec p, Vec v) const {
    if (!finite(v))
        throw std::domain_error("Invalid tangent");
    if (flat())
        return {0, v.x, v.y, v.z};
    const auto normal = p * dot(p, v);
    return spherical() ? v - normal : v + normal;
}
Vec Space::unit(Vec v) const {
    const double n = norm(v);
    if (n < 1e-13 || !std::isfinite(n))
        throw std::domain_error("Invalid direction length");
    return v * (1 / n);
}
double Space::sine(double angle) const {
    if (flat())
        return angle;
    return spherical() ? std::sin(angle) : std::sinh(angle);
}
double Space::cosine(double angle) const {
    if (flat())
        return 1;
    return spherical() ? std::cos(angle) : std::cosh(angle);
}
double Space::inverse_sine(double value) const {
    if (flat())
        return value;
    return spherical() ? std::asin(value) : std::asinh(value);
}
double Space::chord(double metres) const {
    const double angle = metres / l_;
    return 2 * sine((spherical() ? std::min(angle, std::numbers::pi) : angle) * .5);
}
double Space::distance_key(Vec p, Vec q) const {
    if (flat()) {
        const auto d = p - q;
        return dot(d, d);
    }
    return -dot(p, q);
}
double Space::distance_limit(double metres) const {
    const double angle = metres / l_;
    if (flat())
        return angle * angle;
    return spherical() ? -std::cos(std::clamp(angle, 0., std::numbers::pi)) : std::cosh(angle);
}
double Space::closest_along(Vec origin, Vec unit_direction, Vec point) const {
    if (flat())
        return l_ * dot(point - origin, unit_direction);
    const double along = dot(point, unit_direction), start = dot(point, origin);
    return l_ * (spherical() ? std::atan2(along, start) : std::atanh(std::clamp(-along / start, -.999999, .999999)));
}
double Space::dist(Vec p, Vec q) const {
    check(p);
    check(q);
    const Vec d = p - q;
    if (flat())
        return l_ * norm(d);
    if (spherical()) {
        const auto sum = p + q;
        return 2 * l_ * std::atan2(std::sqrt(dot(d, d)), std::sqrt(dot(sum, sum)));
    }
    // The half-chord avoids acosh(1+epsilon) cancellation at close range.
    return 2 * l_ * std::asinh(.5 * std::sqrt(std::max(0.0, dot(d, d))));
}
Vec Space::exp(Vec p, Vec v) const {
    v = project(p, v);
    const double n = norm(v), r = n / l_;
    if (r > 12)
        throw std::domain_error("Exp step exceeds numerical domain");
    if (flat()) {
        const auto q = p + v * (1 / l_);
        check(q);
        return q;
    }
    const double s = n < 1e-7 ? (1 + (spherical() ? -1 : 1) * r * r / 6) / l_ : sine(r) / n;
    return normalize(p * cosine(r) + v * s);
}
Vec Space::log(Vec p, Vec q) const {
    check(p);
    check(q);
    const Vec delta = q - p;
    if (flat())
        return delta * l_;
    const double chord_squared = std::max(0.0, dot(delta, delta));
    const double half_chord = .5 * std::sqrt(chord_squared);
    if (spherical()) {
        const auto sum = p + q;
        const double d = 2 * l_ * std::atan2(2 * half_chord, std::sqrt(dot(sum, sum)));
        if (d < 1e-12)
            return {};
        const auto near_tangent = delta + p * (.5 * chord_squared);
        const auto v = near_tangent - p * dot(p, near_tangent);
        const double length = std::sqrt(dot(v, v));
        if (length < 1e-13) {
            if (dot(p, q) < 0)
                throw std::domain_error("Spherical logarithm at antipodal point");
            return v * l_;
        }
        return v * (d / length);
    }
    const double r = 2 * std::asinh(half_chord), d = l_ * r;
    if (d < 1e-12)
        return {};
    // q-cosh(r)p, expressed through the small chord rather than two large terms.
    // cosh(r)-1=chord²/2 and sinh(r)=2s*sqrt(1+s²), s=half_chord.
    // Reusing these identities avoids two additional transcendental evaluations.
    const Vec v = delta - p * (.5 * chord_squared);
    const double scale =
        r < 1e-7 ? l_ * (1 - r * r / 6) : d / (2 * half_chord * std::sqrt(1 + half_chord * half_chord));
    return project_at_valid_point(p, v * scale);
}
Vec Space::interpolate(Vec p, Vec q, double f) const {
    if (!std::isfinite(f) || f < 0 || f > 1)
        throw std::domain_error("Geodesic fraction outside [0,1]");
    if (!hyperbolic())
        return exp(p, log(p, q) * f);
    check(p);
    check(q);
    if (f == 0)
        return p;
    if (f == 1)
        return q;

    // The sinh weights are nonnegative and sum to at most one. The segment
    // stays inside the radial bound even when its length exceeds an exp step.
    const double angle = interpolation_angle(p, q);
    double from = 1 - f, to = f;
    if (angle >= 1e-8) {
        const double inverse_sinh = 1 / std::sinh(angle);
        from = std::sinh(from * angle) * inverse_sinh;
        to = std::sinh(to * angle) * inverse_sinh;
    }
    auto point = p * from + q * to;
    point.t = hyperbolic_time(point);
    if (point.t >= hyperbolic_time_limit) {
        // Unit-residual tolerance and roundoff can put a sample at the open
        // boundary. Keep its spatial direction and leave a few ulps of room.
        const double inside = hyperbolic_time_limit * (1 - 8 * std::numeric_limits<double>::epsilon());
        point = point * (inside / point.t);
        point.t = hyperbolic_time(point);
    }
    return point;
}
Vec Space::transport(Vec p, Vec q, Vec v) const {
    check(p);
    check(q);
    v = project_at_valid_point(p, v);
    if (flat())
        return v;
    if (spherical()) {
        const double denominator = 1 + dot(p, q);
        if (denominator < 1e-13)
            throw std::domain_error("Spherical transport at antipodal point");
        return project_at_valid_point(q, v - (p + q) * (dot(q, v) / denominator));
    }
    return project_at_valid_point(q, v + (p + q) * (dot(q, v) / (1 - dot(p, q))));
}
Frame Space::transport_frame(Vec p, Vec q, const Frame &frame) const {
    check(p);
    check(q);
    if (flat())
        return {project_at_valid_point(p, frame.east), project_at_valid_point(p, frame.up),
                project_at_valid_point(p, frame.north)};
    const double sign = spherical() ? -1. : 1.;
    const double denominator = 1 - sign * dot(p, q);
    if (spherical() && denominator < 1e-13)
        throw std::domain_error("Spherical transport at antipodal point");
    const auto sum = p + q;
    const auto carry = [&](Vec v) {
        if (!finite(v))
            throw std::domain_error("Invalid tangent");
        v = v + p * (sign * dot(p, v));
        const auto moved = v + sum * (sign * dot(q, v) / denominator);
        if (!finite(moved))
            throw std::domain_error("Invalid tangent");
        return moved + q * (sign * dot(q, moved));
    };
    return {carry(frame.east), carry(frame.up), carry(frame.north)};
}
Vec Space::point(double r, double a, double h) const {
    if (!std::isfinite(r) || !std::isfinite(a) || r < 0 || r / l_ > (spherical() ? std::numbers::pi : 10))
        throw std::domain_error("Invalid polar point");
    const double radial = sine(r / l_);
    return lift({cosine(r / l_), radial * std::cos(a), 0, radial * std::sin(a)}, h);
}
double Space::normal_scale(Vec p) const {
    if (flat())
        return 1;
    // Valid spherical coordinates are bounded, so scaling to avoid overflow is unnecessary.
    return spherical() ? std::sqrt(p.t * p.t + p.x * p.x + p.z * p.z) : std::hypot(1.0, p.y);
}
Vec Space::ground(Vec p) const {
    check(p);
    const double c = normal_scale(p);
    if (c < 1e-13)
        throw std::domain_error("Ground projection at a normal pole");
    return {p.t / c, p.x / c, 0, p.z / c};
}
double Space::height(Vec p) const {
    check(p);
    return l_ * (spherical() ? std::atan2(p.y, normal_scale(p)) : inverse_sine(p.y));
}
Vec Space::lift(Vec b, double h) const {
    if (!std::isfinite(h) || std::abs(h / l_) > 10 || (spherical() && std::abs(h / l_) >= std::numbers::pi / 2))
        throw std::domain_error("Invalid normal height");
    b = ground(b);
    if (flat()) {
        b.y = h / l_;
        return b;
    }
    const double c = cosine(h / l_);
    return normalize({b.t * c, b.x * c, sine(h / l_), b.z * c});
}
std::array<double, 3> Space::fermi(Vec p) const {
    const auto [east, north] = fermi_ground(ground(p));
    return {east, north, height(p)};
}
std::array<double, 2> Space::fermi_ground(Vec b) const {
    if (flat())
        return {l_ * b.x, l_ * b.z};
    if (spherical())
        return {l_ * std::atan2(b.x, std::hypot(b.t, b.z)), l_ * std::atan2(b.z, b.t)};
    // atanh(B.z/B.t) = asinh(B.z/sqrt(1+B.x²)). The latter keeps
    // precision near the finite chart's far edge instead of rounding a ratio to 1.
    return {l_ * std::asinh(b.x), l_ * std::asinh(b.z / std::hypot(1.0, b.x))};
}
Vec Space::from_fermi(double u, double v, double h) const {
    if (!std::isfinite(u) || !std::isfinite(v) || !std::isfinite(h) || std::abs(u / l_) > 12 ||
        std::abs(v / l_) > 12)
        throw std::domain_error("Fermi coordinates outside finite numerical domain");
    if (spherical() && (std::abs(u / l_) >= std::numbers::pi / 2 || std::abs(v / l_) > std::numbers::pi))
        throw std::domain_error("Fermi coordinates outside the spherical chart");
    const double cu = cosine(u / l_);
    const Vec base{cu * cosine(v / l_), sine(u / l_), 0, cu * sine(v / l_)};
    if (h == 0. && hyperbolic()) {
        check(base);
        return normalize(base);
    }
    return lift(base, h);
}
double Space::chart_extent(double metres) const {
    if (flat())
        return metres / l_;
    return spherical() ? std::sin(metres / l_) : std::tanh(metres / l_);
}
Vec Space::from_chart(double x, double z) const {
    if (flat()) {
        const Vec p{1, x, 0, z};
        check(p);
        return p;
    }
    const double k = x * x + z * z;
    if (!std::isfinite(k) || k >= 1 - 1e-10)
        throw std::domain_error("Chart coordinates outside bounded open disk");
    if (spherical())
        return {std::sqrt(1 - k), x, 0, z};
    const double t = 1 / std::sqrt(1 - k);
    return {t, x * t, 0, z * t};
}
std::array<double, 2> Space::chart(Vec p) const {
    if (spherical())
        return chart_ground(ground(p));
    check(p);
    return chart_ground(p);
}
std::array<double, 4> Space::chart_window(Vec p, double metres) const {
    if (!std::isfinite(metres) || metres < 0)
        throw std::domain_error("Invalid metric window radius");
    if (flat()) {
        check(p);
        const double r = metres / l_ + 1e-9, limit = chart_bound();
        return {std::max(-limit, p.x - r), std::min(limit, p.x + r),
                std::max(-limit, p.z - r), std::min(limit, p.z + r)};
    }
    if (spherical()) {
        check(p);
        const double angle = metres / l_;
        if (angle >= std::numbers::pi / 2)
            return {-1, 1, -1, 1};
        const double c = normal_scale(p), y = std::abs(p.y);
        const double s = std::sin(angle * .5);
        // Use cos(|height|/L + angle) via the addition identity. Work with
        // unnormalized coefficients until the final division so valid points
        // with a small unit residual retain the same pole bound.
        constexpr double roundoff = 8 * std::numeric_limits<double>::epsilon();
        const double projected_length = c * (1 - 2 * s * s) - y * (2 * s * std::cos(angle * .5)) - roundoff;
        if (projected_length <= 1e-12)
            return {-1, 1, -1, 1};
        // For projected vectors u,v the squared chord of their unit directions
        // is (|u-v|²-(|u|-|v|)²)/(|u||v|). Both lengths are >= cos(pole_angle).
        const double r = 2 * s * std::sqrt(c * c + y * y) / projected_length + 1e-9;
        const double x = p.x / c, z = p.z / c;
        return {std::max(-1., x - r), std::min(1., x + r), std::max(-1., z - r), std::min(1., z + r)};
    }
    const auto b = ground(p);
    if (metres / l_ >= 24)
        return {-1, 1, -1, 1};
    const double s = std::sinh(metres / l_), denominator = b.t * b.t + s * s;
    const auto bounds = [&](double axis, double perpendicular) {
        // The extremal geodesic coordinate plane k is tangent to the ball:
        // (axis - k*t)^2 = sinh(r/L)^2 * (1 - k^2).
        const double center = axis * b.t / denominator;
        const double extent = s * std::sqrt(1 + perpendicular * perpendicular + s * s) / denominator;
        constexpr double pad = 1e-9;
        return std::array{std::max(-1., center - extent - pad), std::min(1., center + extent + pad)};
    };
    const auto x = bounds(b.x, b.z), z = bounds(b.z, b.x);
    return {x[0], x[1], z[0], z[1]};
}
Vec Space::up(Vec p) const {
    const auto b = ground(p);
    if (flat())
        return {0, 0, 1, 0};
    const double y = spherical() ? -p.y : p.y;
    return {b.t * y, b.x * y, normal_scale(p), b.z * y};
}
Frame Space::frame(Vec p, double yaw) const {
    if (!std::isfinite(yaw))
        throw std::domain_error("Frame yaw must be finite");
    const Vec b = ground(p);
    if (flat()) {
        const double c = std::cos(yaw), s = std::sin(yaw);
        return {{0, c, 0, -s}, {0, 0, 1, 0}, {0, s, 0, c}};
    }
    // Closed form of the same origin-to-ground parallel transport. Retain
    // tangent projection for finite precision, without re-validating and
    // re-projecting the known origin basis through two generic transports.
    const double pole = spherical() && b.t < -.9999 ? -1 : 1;
    const Vec sum = {pole + b.t, b.x, 0, b.z};
    const double sign = spherical() ? -1 : 1;
    const double denominator = 1 + pole * b.t;
    const Vec e = project_at_valid_point(b, Vec{0, 1, 0, 0} + sum * (sign * b.x / denominator)),
              n = project_at_valid_point(b, Vec{0, 0, 0, pole} + sum * (sign * pole * b.z / denominator));
    // sinh(height/L) is exactly the hyperboloid's normal component p.y.
    const Vec u = {sign * b.t * p.y, sign * b.x * p.y, normal_scale(p), sign * b.z * p.y};
    return {e * std::cos(yaw) - n * std::sin(yaw), u, e * std::sin(yaw) + n * std::cos(yaw)};
}
double Space::transport_yaw(Vec from, Vec to, double yaw) const {
    // A yaw is a horizontal direction. Carry it along the ground projections
    // so changing eye height or jumping never changes the steering reference.
    const auto facing = transport(ground(from), ground(to), frame(from, yaw).north);
    const auto next = frame(to);
    return std::atan2(dot(facing, next.east), dot(facing, next.north));
}
Vec Space::offset(Vec p, double x, double y, double z, double yaw) const {
    if (x == 0. && z == 0. && std::isfinite(yaw))
        return exp(p, up(p) * y);
    const auto f = frame(p, yaw);
    return exp(p, f.east * x + f.up * y + f.north * z);
}
Vec Space::isometry(Vec p, Vec from, Vec to) const {
    check(p);
    check(from);
    check(to);
    if (flat()) {
        const auto q = p + (to - from);
        check(q);
        return q;
    }
    if (dist(from, to) < 1e-9)
        return p;
    const Vec m = unit(to - from);
    return normalize(p - m * (2 * dot(p, m)));
}
} // namespace curved::h3
