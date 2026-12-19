#include "ui/rml_host.hpp"
#include <nanosvg.h>
#include <nanosvgrast.h>
#include <cmath>
#include <cstdint>
#include "app/window_thread.hpp"
#include "core/path.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace curved {
RmlSystem::RmlSystem(SDL_Window *window) : window_(window) {
    on_window_thread([&] { pointer_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER); text_ = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_TEXT); });
}
RmlSystem::~RmlSystem() {
    on_window_thread([&] { SDL_SetCursor(nullptr); if (pointer_) SDL_DestroyCursor(pointer_); if (text_) SDL_DestroyCursor(text_); });
}
double RmlSystem::GetElapsedTime() { return SDL_GetTicksNS() * 1e-9; }
void RmlSystem::SetMouseCursor(const Rml::String &name) { set_window_cursor(name == "pointer" ? pointer_ : name == "text" ? text_ : nullptr); }
void RmlSystem::SetClipboardText(const Rml::String &value) { set_window_clipboard(value); }
void RmlSystem::GetClipboardText(Rml::String &value) { value = window_clipboard(); if (value.size() > 65536) value.clear(); }
void RmlSystem::ActivateKeyboard(Rml::Vector2f caret, float height) {
    const auto scale = std::max(1.f, window_density(window_));
    set_window_text_input(window_, true, {int((caret.x - padding) / scale), int((caret.y - padding) / scale), 1, int(height / scale)});
}
void RmlSystem::DeactivateKeyboard() { set_window_text_input(window_, false); }
bool RmlSystem::LogMessage(Rml::Log::Type type, const Rml::String &message) {
    if (type >= Rml::Log::LT_ERROR && type <= Rml::Log::LT_WARNING) {
        if (messages.size() == 32) messages.erase(messages.begin());
        messages.push_back(message);
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Interface: %s", message.c_str());
    }
    return true;
}
Rml::FileHandle RmlFiles::Open(const Rml::String &path) { return reinterpret_cast<Rml::FileHandle>(SDL_IOFromFile(path.c_str(), "rb")); }
void RmlFiles::Close(Rml::FileHandle file) { SDL_CloseIO(reinterpret_cast<SDL_IOStream *>(file)); }
std::size_t RmlFiles::Read(void *buffer, std::size_t size, Rml::FileHandle file) { return SDL_ReadIO(reinterpret_cast<SDL_IOStream *>(file), buffer, size); }
bool RmlFiles::Seek(Rml::FileHandle file, long offset, int origin) { return SDL_SeekIO(reinterpret_cast<SDL_IOStream *>(file), offset, static_cast<SDL_IOWhence>(origin)) >= 0; }
std::size_t RmlFiles::Tell(Rml::FileHandle file) { return static_cast<std::size_t>(SDL_TellIO(reinterpret_cast<SDL_IOStream *>(file))); }
void RmlRenderer::release_backdrop() { if (backdrop_geometry_) ReleaseGeometry(std::exchange(backdrop_geometry_, {})); }
std::string RmlRenderer::vector_image(std::string_view svg) {
    if (svg.empty()) return {};
    if (svg.size() > 65536) throw std::runtime_error("Interface vector exceeds its byte budget");
    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char byte : svg) { hash ^= byte; hash *= 1099511628211ull; }
    const auto prefix = "interface-vector:" + std::to_string(hash);
    auto name = prefix;
    for (unsigned collision = 0;; ++collision) {
        const auto found = vectors_.find(name);
        if (found == vectors_.end()) break;
        if (found->second == svg) return name;
        name = prefix + "-" + std::to_string(collision);
    }
    if (vectors_.size() >= 512) throw std::runtime_error("Interface vector inventory exceeds its budget");
    vectors_.emplace(name, svg);
    return name;
}
Rml::TextureHandle RmlRenderer::LoadTexture(Rml::Vector2i &size, const Rml::String &path) {
    std::string svg;
    if (const auto found = vectors_.find(path); found != vectors_.end()) svg = found->second;
    else if (std::string_view(path).starts_with("data:image/svg+xml,")) {
        const std::string_view encoded = std::string_view(path).substr(19);
        if (encoded.size() > 65536) return 0;
        const auto hex = [](char c) { return c >= '0' && c <= '9' ? c-'0' : c >= 'A' && c <= 'F' ? c-'A'+10 : c >= 'a' && c <= 'f' ? c-'a'+10 : -1; };
        for (std::size_t i = 0; i < encoded.size(); ++i) {
            if (encoded[i] != '%') svg += encoded[i];
            else {
                if (i+2 >= encoded.size() || hex(encoded[i+1]) < 0 || hex(encoded[i+2]) < 0) return 0;
                svg += char(hex(encoded[i+1])*16+hex(encoded[i+2])); i += 2;
            }
        }
    }
    if (!svg.empty()) {
        // NanoSVG evaluates vector paths only; it cannot execute scripts or fetch resources.
        const std::unique_ptr<NSVGimage, decltype(&nsvgDelete)> art(nsvgParse(svg.data(), "px", 96), nsvgDelete);
        if (!art || !art->shapes || !std::isfinite(art->width) || !std::isfinite(art->height) ||
            art->width < 1 || art->height < 1 || art->width > 2048 || art->height > 2048) return 0;
        size = {int(std::ceil(art->width)), int(std::ceil(art->height))};
        std::vector<Rml::byte> pixels(std::size_t(size.x)*size.y*4);
        const std::unique_ptr<NSVGrasterizer, decltype(&nsvgDeleteRasterizer)> raster(nsvgCreateRasterizer(), nsvgDeleteRasterizer);
        if (!raster) return 0;
        nsvgRasterize(raster.get(), art.get(), 0, 0, 1, pixels.data(), size.x, size.y, size.x*4);
        for (std::size_t i=0; i<pixels.size(); i+=4)
            for (unsigned channel=0; channel<3; ++channel) pixels[i+channel]=Rml::byte((unsigned(pixels[i+channel])*pixels[i+3]+127)/255);
        return GenerateTexture({pixels.data(), pixels.size()}, size);
    }
    if (!frame || !std::string_view(path).ends_with("feedback-capture")) return 0;
    size = {frame->w, frame->h};
    return GenerateTexture({static_cast<const Rml::byte *>(frame->pixels), static_cast<std::size_t>(frame->pitch) * frame->h}, size);
}
void RmlRenderer::draw_backdrop(Rml::TextureHandle texture, int width, int height, int padding) {
    if (!texture) return;
    if (!backdrop_geometry_ || backdrop_size_ != Rml::Vector2i(width, height)) {
        release_backdrop(); backdrop_size_ = {width, height};
        const Rml::ColourbPremultiplied white{255,255,255,255};
        const std::array<Rml::Vertex,4> vertices{{{{0,0},white,{0,0}},{{float(width),0},white,{1,0}},{{float(width),float(height)},white,{1,1}},{{0,float(height)},white,{0,1}}}};
        constexpr std::array indices{0,1,2,2,3,0};
        backdrop_geometry_ = CompileGeometry({vertices.data(),vertices.size()},{indices.data(),indices.size()});
    }
    RenderGeometry(backdrop_geometry_, {float(padding),float(padding)}, texture);
}
RmlHost::RmlHost(SDL_Window *window, const std::filesystem::path &assets) : system(window) {
    try {
        if (!RmlGL3::Initialize()) throw std::runtime_error("Could not load OpenGL for the interface");
        gl_ = true; renderer_ = std::make_unique<RmlRenderer>();
        if (!*renderer_) throw std::runtime_error("Could not create the interface renderer");
        Rml::SetSystemInterface(&system); Rml::SetFileInterface(&files_); Rml::SetRenderInterface(renderer_.get());
        if (!Rml::Initialise()) throw std::runtime_error("Could not initialize the interface");
        initialized_ = true;
        const auto font = [&](const char *name) {
            auto path = assets / "ui/fonts" / name;
#ifdef _WIN32
            // Source-tree render tests do not run the install step. Production
            // bundles carry the pinned fonts; developer tests can use the same
            // Windows text fallback already supported by AppRuntime.
            if (!std::filesystem::is_regular_file(path))
                if (const auto *windows=std::getenv("WINDIR"))
                    path=std::filesystem::path(windows)/"Fonts"/(std::string_view(name).find("Bold")!=std::string_view::npos?"segoeuib.ttf":"segoeui.ttf");
#endif
            std::ifstream input(filesystem_io_path(path), std::ios::binary);
            if (!input) throw std::runtime_error("Missing installed interface font: " + path.string());
            return std::string{std::istreambuf_iterator<char>(input), {}};
        };
        regular_ = font("LatoLatin-Regular.ttf"); bold_ = font("LatoLatin-Bold.ttf");
        for (const auto *family : {"Lato", "LatoLatin"}) {
            if (!Rml::LoadFontFace({reinterpret_cast<const Rml::byte *>(regular_.data()),regular_.size()},family,Rml::Style::FontStyle::Normal,Rml::Style::FontWeight::Normal,true) ||
                !Rml::LoadFontFace({reinterpret_cast<const Rml::byte *>(bold_.data()),bold_.size()},family,Rml::Style::FontStyle::Normal,Rml::Style::FontWeight::Bold))
                throw std::runtime_error("Could not load interface fonts");
        }
#ifdef _WIN32
        if (const auto *windows = std::getenv("WINDIR")) {
            const auto fonts = std::filesystem::path(windows) / "Fonts";
            sans_ = Rml::LoadFontFace(utf8_path(fonts / "segoeui.ttf")) && Rml::LoadFontFace(utf8_path(fonts / "segoeuib.ttf"));
        }
#endif
    } catch (...) { release(); throw; }
}
RmlHost::~RmlHost() { release(); }
void RmlHost::release() {
    if (initialized_) Rml::Shutdown();
    initialized_ = false;
    if (renderer_) renderer_->release_backdrop();
    renderer_.reset();
    Rml::SetRenderInterface(nullptr); Rml::SetFileInterface(nullptr); Rml::SetSystemInterface(nullptr);
    if (gl_) RmlGL3::Shutdown();
    gl_ = false;
}
} // namespace curved
