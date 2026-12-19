#pragma once
#include "sim/limits.hpp"
namespace curved {
// Objective packets are a sample-and-hold observation. A local record
// retained in memory when the next sample fails is no longer visible.
inline constexpr unsigned autonomous_scene_period=9;
inline bool current_scene_sample(float age) {
    return age>=0 && age<static_cast<float>(autonomous_scene_period*limits::step);
}
} // namespace curved
