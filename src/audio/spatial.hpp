#pragma once
#include "audio/synth.hpp"
#include "view/camera.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace curved {
struct SpatialCue {
    std::array<double, 2> gain{}, delay{}, filter{};
};
inline constexpr double head_delay_samples = .00057 * audio_rate;
inline SpatialCue spatial_cue(const h3::Space &space, const Camera &listener, h3::Vec point,
                              double range = 150, double occlusion = 0) {
    // A camera relocation can leave a fading voice across the globe. At the
    // antipode the source is out of range and its bearing is undefined.
    if (space.spherical() && space.distance_key(listener.position, point) >= space.distance_limit(range))
        return {{}, {}, {1, 1}};
    const auto ray = space.log(listener.position, point);
    const double distance = space.norm(ray);
    const double side = space.dot(ray, listener.right) / std::max(.01, distance);
    const double front = space.dot(ray, listener.forward) / std::max(.01, distance);
    const double vertical = std::abs(space.dot(ray, listener.up)) / std::max(.01, distance);
    const double presence = std::clamp(distance / 1.65, 0., 1.);
    const double pan = std::clamp(side * 1.09 * presence, -.96, .96);
    const double rear = std::max(0., -front) * presence;
    const double far = std::clamp((range - distance) / (range * .32), 0., 1.);
    const double near = std::max(0., distance - std::min(3., range * .18)) / std::min(13., range * .32);
    const double falloff = far * far * (3 - 2 * far) / (1 + near * (.76 + near * .14));
    const double muffling = std::min(.70, distance / 150 * .49 + rear * .27 + vertical * .08);
    SpatialCue cue;
    for (unsigned ear = 0; ear < 2; ++ear) {
        const double ear_pan = (ear == 0 ? -1 : 1) * pan;
        const double far_ear = std::max(0., -ear_pan);
        cue.gain[ear] = falloff * (1 - .14 * rear) * (1 - .63 * occlusion) *
                        std::sqrt((1 + ear_pan) * .5);
        cue.delay[ear] = head_delay_samples * far_ear;
        cue.filter[ear] = 1 - std::clamp(muffling + .54 * far_ear + .64 * occlusion, 0., .91);
    }
    return cue;
}
} // namespace curved
