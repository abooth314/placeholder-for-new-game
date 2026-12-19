#pragma once
#include "sim/world.hpp"
#include "view/camera.hpp"
namespace curved {
Handle pick_object(const World &world, const Camera &camera, double x, double y, double logical_width,
                   double logical_height, Handle hidden = {});
}
