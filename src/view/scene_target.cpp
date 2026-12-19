#include "view/scene_target.hpp"
#include <SDL3/SDL_log.h>

namespace curved {

SceneTarget::~SceneTarget() {
    reset();
}

void SceneTarget::reset() {
    if (!framebuffer_ && !color_ && !depth_)
        return;
    gl::DeleteFramebuffers(1, &framebuffer_);
    glDeleteTextures(1, &color_);
    glDeleteTextures(1, &depth_);
    framebuffer_ = color_ = depth_ = 0;
    width_ = height_ = 0;
    complete_ = false;
}

bool SceneTarget::bind(int width, int height) {
    if (width != width_ || height != height_) {
        if (!framebuffer_) {
            gl::GenFramebuffers(1, &framebuffer_);
            glGenTextures(1, &color_);
            glGenTextures(1, &depth_);
        }
        width_ = width;
        height_ = height;
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, color_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width_, height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindTexture(GL_TEXTURE_2D, depth_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width_, height_, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glBindTexture(GL_TEXTURE_2D, 0);
        gl::BindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_, 0);
        const auto status = gl::CheckFramebufferStatus(GL_FRAMEBUFFER);
        const auto error = glGetError();
        complete_ = framebuffer_ && color_ && depth_ && status == GL_FRAMEBUFFER_COMPLETE && error == GL_NO_ERROR;
        if (!complete_) {
            gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
            reset();
            width_ = width;
            height_ = height;
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Scene target %dx%d failed (%u, %u). Using native resolution.",
                        width, height, status, error);
        }
    }
    gl::BindFramebuffer(GL_FRAMEBUFFER, complete_ ? framebuffer_ : 0);
    return complete_;
}

void SceneTarget::resolve(int width, int height) const {
    gl::BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    gl::BlitFramebuffer(0, 0, width_, height_, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    gl::BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
}

} // namespace curved
