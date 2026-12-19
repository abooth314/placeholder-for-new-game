#pragma once
#include "view/water_effects.hpp"
#include "view/camera.hpp"
#include "view/quality.hpp"

namespace curved {
class World;
class SceneTarget;
class WaterScreen {
  public:
    ~WaterScreen();
    bool observe(const World &world, const Camera &camera, const SceneQuality &quality);
    void draw(const SceneTarget &target, const Camera &camera, int width, int height, double time);
  private:
    water::EffectState state_;
    water::EffectFrame frame_;
    unsigned program_ = 0, vao_ = 0;
    double time_ = -1;
};
} // namespace curved
