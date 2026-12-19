#pragma once
#include "audio/scene.hpp"
#include "modes/cinderlock/match.hpp"
#include "view/renderer.hpp"

namespace curved::cinderlock {

class Presentation {
  public:
    void reset(const World &world) {
        audio_.reset(world);
    }
    void step(Audio &audio, Match &match, const MotionHistory &motion, const Camera &listener);
    std::span<const AudioEmitter> sources(Audio &audio, const Match &match, const Battlefield &field,
                                          const MotionHistory &motion, const Camera &listener, double alpha,
                                          bool paused);
    std::span<const SceneVisual> visuals(const Match &match, const Battlefield &field, const Camera &camera,
                                         double alpha);

  private:
    AudioScene audio_;
    std::vector<AudioEmitter> sources_;
    std::vector<SceneVisual> visuals_;
};

} // namespace curved::cinderlock
