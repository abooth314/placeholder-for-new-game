#pragma once
#include "view/gl_api.hpp"

namespace curved {

class SceneTarget {
  public:
    SceneTarget() = default;
    ~SceneTarget();
    SceneTarget(const SceneTarget &) = delete;
    SceneTarget &operator=(const SceneTarget &) = delete;

    bool bind(int width, int height);
    void resolve(int width, int height) const;
    void reset();
    unsigned color_texture() const { return color_; }
    unsigned depth_texture() const { return depth_; }

  private:
    GLuint framebuffer_ = 0, color_ = 0, depth_ = 0;
    int width_ = 0, height_ = 0;
    bool complete_ = false;
};

} // namespace curved
