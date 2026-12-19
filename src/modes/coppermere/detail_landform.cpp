#include "modes/coppermere/detail_landform.hpp"
#include "modes/coppermere/landform.hpp"
#include <algorithm>
#include <cmath>

namespace curved::coppermere {
namespace {
const h3::Space space(curvature_radius);

double smooth(double x) {
    x = std::clamp(x, 0., 1.);
    return x * x * (3. - 2. * x);
}

struct Frame {
    h3::Vec origin;
    h3::Frame axes;
    double yaw;

    std::array<double, 2> coordinates(double east, double north) const {
        const auto p = space.lift(space.from_fermi(-east, north), space.height(origin));
        const auto local = space.log(origin, p);
        return {space.dot(local, axes.east), space.dot(local, axes.north)};
    }

    double grade(double x, double y, double z) const {
        return space.height(space.offset(origin, x, y, z, yaw));
    }
};

} // namespace

double detail_height(double east, double north, double height) {
    for (const auto &mouth : camp_tunnels) {
        if (std::abs(east - mouth.floor.east) > 14. || std::abs(north - mouth.floor.north) > 14.)
            continue;
        const auto origin = mouth.floor.native(space);
        const Frame frame{origin, space.frame(origin, mouth.yaw), mouth.yaw};
        const auto [x, z] = frame.coordinates(east, north);
        const double weight = (1. - smooth((std::abs(x) - 4.1) / 4.5)) *
                              smooth((z + 2.) / 2.) * (1. - smooth((z - 4.2) / 8.));
        if (weight > 0.)
            height = std::lerp(height, frame.grade(x, -.05, z), weight);
    }
    return height;
}

} // namespace curved::coppermere
