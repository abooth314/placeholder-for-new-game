#pragma once
#include "view/camera.hpp"
#include "view/quality.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace curved {

// Scenery tessellation changes only the observer's approximation of the native
// exponential map. Every authored part, aperture and material remains present.
// Error is estimated in scene pixels, so zoom and render resolution participate
// in the same policy. The closed-sphere path retains its qualified full mesh.
class MeshLodView {
  public:
    MeshLodView(const Camera &camera, int scene_height, Detail detail)
        : space_(camera.space), focal_(scene_height / (2. * std::tan(camera.fov * .5))),
          budget_(detail == Detail::High ? .85 : detail == Detail::Medium ? 1.6 : 3.) {}

    double pixel_error(const std::array<double, 4> &center, double radius, double edge) const {
        if (space_.spherical() || !std::isfinite(radius + edge) || radius < 0. || edge < 0.)
            return std::numeric_limits<double>::infinity();
        const double curvature = space_.radius();
        const double r = radius / curvature;
        if (r > 4.) return std::numeric_limits<double>::infinity();
        const double cosine = space_.flat() ? 1. : std::cosh(r);
        const double sine = space_.flat() ? r : std::sinh(r);
        // An enclosing native sphere bounds the closest perspective depth.
        // Keep full detail when the eye/near plane can intersect the object.
        const double depth = space_.flat() ? center[3] - r :
            center[3] * cosine - std::hypot(1., center[3]) * sine;
        const double radial_bound = space_.flat() ? center[0] :
            center[0] * cosine + std::sqrt(std::max(0., center[0] * center[0] - 1.)) * sine;
        const double near_ratio = space_.flat() ? .2 / curvature : std::tanh(.2 / curvature);
        if (!(depth > std::max(1e-5, radial_bound * near_ratio)))
            return std::numeric_limits<double>::infinity();
        const double transverse = std::max(std::abs(center[1]), std::abs(center[2]));
        const double transverse_bound = space_.flat() ? transverse + r :
            transverse * cosine + std::hypot(1., transverse) * sine;
        const double depth_bound = space_.flat() ? center[3] + r :
            std::abs(center[3]) * cosine + std::hypot(1., center[3]) * sine;
        const double off_axis = transverse_bound / depth;
        const double magnification = space_.flat() ? 1. + off_axis :
            std::hypot(1., transverse_bound) + off_axis * std::hypot(1., depth_bound);
        // Sagitta grows quadratically with the physical edge. An additional
        // local-map stretch allowance protects large authored placements.
        // Flat scenes retain a lighting/interpolation allowance of the same
        // scale rather than discarding all subdivisions unconditionally.
        const double allowance = space_.flat() ? 48. : curvature;
        const double error = edge * edge / (8. * allowance) * std::exp(std::min(4., r));
        const double pixels = focal_ * error / curvature * magnification / depth;
        return std::isfinite(pixels) ? pixels : std::numeric_limits<double>::infinity();
    }

    unsigned select(const std::array<double, 3> &errors, unsigned previous) const {
        previous = std::min(previous, 2U);
        unsigned chosen = 0;
        // A retained tier can move through a 20% band. Entering a coarser tier
        // needs headroom, avoiding oscillation at a stationary boundary.
        for (unsigned level = 1; level < errors.size(); ++level) {
            const double threshold = budget_ * (level <= previous ? 1.2 : .8);
            if (errors[level] <= threshold) chosen = level;
        }
        return chosen;
    }

  private:
    h3::Space space_;
    double focal_, budget_;
};

} // namespace curved
