#pragma once
#include <RmlUi/Core.h>
#include <RmlUi_Renderer_GL3.h>
#include <SDL3/SDL.h>
#include <filesystem>
#include <memory>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
class RmlSystem final : public Rml::SystemInterface {
  public:
    explicit RmlSystem(SDL_Window *window);
    ~RmlSystem() override;
    double GetElapsedTime() override;
    void SetMouseCursor(const Rml::String &name) override;
    void SetClipboardText(const Rml::String &value) override;
    void GetClipboardText(Rml::String &value) override;
    void ActivateKeyboard(Rml::Vector2f caret, float height) override;
    void DeactivateKeyboard() override;
    bool LogMessage(Rml::Log::Type type, const Rml::String &message) override;
    std::vector<std::string> messages;
    int padding = 0;
  private:
    SDL_Window *window_;
    SDL_Cursor *pointer_ = nullptr, *text_ = nullptr;
};
class RmlFiles final : public Rml::FileInterface {
  public:
    Rml::FileHandle Open(const Rml::String &path) override;
    void Close(Rml::FileHandle file) override;
    std::size_t Read(void *buffer, std::size_t size, Rml::FileHandle file) override;
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    std::size_t Tell(Rml::FileHandle file) override;
};
// A general retained-image primitive. Image ownership stays with the caller;
// RML only receives an immutable capture supplied by its native observer.
class RmlRenderer final : public RenderInterface_GL3 {
  public:
    void release_backdrop();
    Rml::TextureHandle LoadTexture(Rml::Vector2i &size, const Rml::String &path) override;
    void draw_backdrop(Rml::TextureHandle texture, int width, int height, int padding);
    // Only prepared vector recipes can be named by a content image patch.
    std::string vector_image(std::string_view svg);
    SDL_Surface *frame = nullptr;
  private:
    Rml::CompiledGeometryHandle backdrop_geometry_{};
    Rml::Vector2i backdrop_size_{};
    std::map<std::string, std::string, std::less<>> vectors_;
};
class RmlHost {
  public:
    RmlHost(SDL_Window *window, const std::filesystem::path &assets);
    ~RmlHost();
    RmlHost(const RmlHost &) = delete;
    RmlSystem system;
    RmlRenderer &renderer() { return *renderer_; }
    bool sans_font() const { return sans_; }
  private:
    void release();
    RmlFiles files_;
    std::unique_ptr<RmlRenderer> renderer_;
    std::string regular_, bold_;
    bool gl_ = false, initialized_ = false, sans_ = false;
};
} // namespace curved
