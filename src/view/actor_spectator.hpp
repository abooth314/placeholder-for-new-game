#pragma once
#include "view/camera.hpp"

namespace curved {
class World;
class MotionHistory;

struct SpectatorView {
    Camera camera;
    h3::Vec aim_point;
    Handle hidden;
    bool first_person;
};

const Actor *spectatable_actor(const World &world, Handle handle);
std::optional<SpectatorView> spectator_view(const World &world, Handle handle, const CameraRig &watch_camera,
                                            bool first_person, double aspect, const MotionHistory *motion = nullptr,
                                            double alpha = 1.);
Camera spectator_listener(const World &world, Handle handle, const Camera &watch_view);
inline constexpr double death_camera_seconds = 1.25;
// Returns true while the previously observed body's death should remain on screen.
bool hold_death_camera(CameraRig &camera, const World &world, Handle previous, double alpha = 1.);
} // namespace curved
