#include "presentation.hpp"
#include <RmlUi_Platform_SDL.h>
#include <RmlUi_Renderer_GL3.h>
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using workshop::Json;
struct Options {
    std::filesystem::path package, fixture, exercise, output, fonts;
    int width = 1280, height = 800;
    float scale = 1;
    bool gallery = false, hidden = false;
};
Options options(int count, char **arguments) {
    Options result;
    result.fonts = std::filesystem::absolute(arguments[0]).parent_path() / "fonts";
    for (int i = 1; i < count; ++i) {
        const std::string key = arguments[i];
        const auto value = [&]() -> std::string { if (++i >= count) throw std::runtime_error("Missing value for " + key); return arguments[i]; };
        if (key == "--package") result.package = value();
        else if (key == "--fixture") result.fixture = value();
        else if (key == "--exercise") result.exercise = value();
        else if (key == "--output") result.output = value();
        else if (key == "--fonts") result.fonts = value();
        else if (key == "--width") result.width = std::stoi(value());
        else if (key == "--height") result.height = std::stoi(value());
        else if (key == "--scale") result.scale = std::stof(value());
        else if (key == "--gallery") result.gallery = true;
        else if (key == "--hidden") result.hidden = true;
        else throw std::runtime_error("Unknown option: " + key);
    }
    if (result.package.empty() || result.fixture.empty()) throw std::runtime_error("Pass --package DIRECTORY and --fixture FILE");
    if (result.width < 480 || result.width > 2560 || result.height < 400 || result.height > 1600 ||
        !std::isfinite(result.scale) || result.scale < .75f || result.scale > 2) throw std::runtime_error("Preview dimensions/scale exceed bounded limits");
    if ((result.gallery || !result.exercise.empty()) && result.output.empty()) throw std::runtime_error("Automated runs require --output DIRECTORY");
    return result;
}
void write_json(const std::filesystem::path &file, const Json &value) {
    std::ofstream output(file, std::ios::binary);
    if (!output) throw std::runtime_error("Cannot write preview receipt");
    output << value.dump(2) << '\n';
}
class System final : public SystemInterface_SDL {
  public:
    explicit System(SDL_Window *window) : SystemInterface_SDL(window) {}
    bool LogMessage(Rml::Log::Type type, const Rml::String &message) override {
        if (type <= Rml::Log::LT_WARNING && type >= Rml::Log::LT_ALWAYS && messages.size() < 100)
            messages.push_back(message);
        return SystemInterface_SDL::LogMessage(type, message);
    }
    std::vector<std::string> messages;
};
// Packages use declared in-memory resources. RML cannot open arbitrary files.
class NoFiles final : public Rml::FileInterface {
  public:
    Rml::FileHandle Open(const Rml::String &) override { return {}; }
    void Close(Rml::FileHandle) override {}
    std::size_t Read(void *, std::size_t, Rml::FileHandle) override { return 0; }
    bool Seek(Rml::FileHandle, long, int) override { return false; }
    std::size_t Tell(Rml::FileHandle) override { return 0; }
};
class Application {
  public:
    explicit Application(const Options &options) : options_(options),
      host_(Json::parse(workshop::bounded_read(options.fixture.parent_path(), options.fixture.filename().generic_string(), 131072))) {
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3); SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1); SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
        window_ = SDL_CreateWindow("Replaceable interface workshop", options.width, options.height,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | (options.hidden ? SDL_WINDOW_HIDDEN : 0));
        if (!window_) throw std::runtime_error(SDL_GetError());
        gl_ = SDL_GL_CreateContext(window_);
        if (!gl_) throw std::runtime_error(SDL_GetError());
        SDL_GL_SetSwapInterval(options.hidden ? 0 : 1);
        system_ = std::make_unique<System>(window_);
        if (!RmlGL3::Initialize()) throw std::runtime_error("Cannot load OpenGL functions");
        gl_ready_ = true;
        renderer_ = std::make_unique<RenderInterface_GL3>();
        if (!*renderer_) throw std::runtime_error("Cannot create upstream RmlUi GL3 renderer");
        Rml::SetSystemInterface(system_.get()); Rml::SetRenderInterface(renderer_.get()); Rml::SetFileInterface(&files_);
        if (!Rml::Initialise()) throw std::runtime_error("Cannot initialise RmlUi");
        initialised_ = true;
        regular_ = workshop::bounded_read(options.fonts, "LatoLatin-Regular.ttf", 2 * 1024 * 1024);
        bold_ = workshop::bounded_read(options.fonts, "LatoLatin-Bold.ttf", 2 * 1024 * 1024);
        if (!Rml::LoadFontFace({reinterpret_cast<const Rml::byte *>(regular_.data()), regular_.size()}, "Lato", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Normal) ||
            !Rml::LoadFontFace({reinterpret_cast<const Rml::byte *>(bold_.data()), bold_.size()}, "Lato", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Bold))
            throw std::runtime_error("Cannot load pinned preview fonts");
        context_ = Rml::CreateContext("isolated-interface", {options.width, options.height});
        if (!context_) throw std::runtime_error("Cannot create interface context");
        context_->SetDensityIndependentPixelRatio(options.scale);
        package_ = workshop::Package::load(options.package);
        presentation_ = std::make_unique<workshop::Presentation>(*context_, package_, host_);
        if (!options.output.empty()) std::filesystem::create_directories(options.output);
        SDL_StartTextInput(window_);
        int count = 0;
        auto *ids = SDL_GetGamepads(&count);
        if (ids && count) pad_ = SDL_OpenGamepad(ids[0]);
        SDL_free(ids);
    }
    ~Application() {
        presentation_.reset();
        if (context_) Rml::RemoveContext("isolated-interface");
        if (initialised_) Rml::Shutdown();
        renderer_.reset(); system_.reset();
        if (gl_ready_) RmlGL3::Shutdown();
        if (pad_) SDL_CloseGamepad(pad_);
        if (gl_) SDL_GL_DestroyContext(gl_);
        if (window_) SDL_DestroyWindow(window_);
        SDL_Quit();
    }
    void draw() {
        int width = 0, height = 0;
        SDL_GetWindowSizeInPixels(window_, &width, &height);
        if (width <= 0 || height <= 0) return;
        if (context_->GetDimensions() != Rml::Vector2i(width, height)) context_->SetDimensions({width, height});
        context_->Update();
        renderer_->SetViewport(width, height); renderer_->BeginFrame(); renderer_->Clear();
        context_->Render(); renderer_->EndFrame();
    }
    void screenshot(std::string_view name) {
        if (++captures_ > 64 || !workshop::identifier(name)) throw std::runtime_error("Invalid or excessive preview capture");
        draw(); draw();
        int width = 0, height = 0; SDL_GetWindowSizeInPixels(window_, &width, &height);
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
        if (!pixels) throw std::runtime_error(SDL_GetError());
        glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadBuffer(GL_BACK);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels->pixels);
        std::vector<unsigned char> line(pixels->pitch);
        auto *bytes = static_cast<unsigned char *>(pixels->pixels);
        for (int y = 0; y < height / 2; ++y) {
            auto *top = bytes + y * pixels->pitch, *bottom = bytes + (height - y - 1) * pixels->pitch;
            std::copy_n(top, pixels->pitch, line.data()); std::copy_n(bottom, pixels->pitch, top); std::copy_n(line.data(), pixels->pitch, bottom);
        }
        const auto path = options_.output / (std::string(name) + ".png");
        if (!SDL_SavePNG(pixels.get(), path.string().c_str())) throw std::runtime_error(SDL_GetError());
        auto layout = presentation_->geometry();
        layout["width"] = width; layout["height"] = height; layout["scale"] = options_.scale;
        write_json(options_.output / (std::string(name) + ".json"), layout);
        SDL_GL_SwapWindow(window_);
    }
    void reload(const std::filesystem::path &path) {
        auto candidate = workshop::Package::load(path);
        const auto messages_before = system_->messages.size();
        auto replacement = std::make_unique<workshop::Presentation>(*context_, candidate, host_);
        if (system_->messages.size() != messages_before) throw std::runtime_error("Replacement interface reported RmlUi errors");
        presentation_.swap(replacement);
        package_ = std::move(candidate);
        options_.package = path;
        // Retired documents and listeners leave the context before new input.
        replacement.reset(); context_->Update();
    }
    void exercise(const Json &steps) {
        if (!steps.is_array() || steps.size() > 128) throw std::runtime_error("Exercise step budget exceeded");
        for (const auto &step : steps) {
            if (step.contains("reload_package")) {
                bool succeeded = true;
                const auto previous_document = presentation_->document();
                try { reload(step.at("reload_package").get<std::string>()); }
                catch (const std::exception &) { succeeded = false; }
                if (succeeded != step.value("expect_reload", true)) throw std::runtime_error("Package reload assertion failed");
                if (!succeeded && presentation_->document() != previous_document) throw std::runtime_error("Failed reload replaced the visible interface");
            }
            if (step.contains("event")) presentation_->dispatch(step.at("event"));
            if (step.contains("key")) {
                SDL_Event event{}; event.type = SDL_EVENT_KEY_DOWN;
                event.key.scancode = SDL_GetScancodeFromName(step.at("key").get<std::string>().c_str());
                event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
                presentation_->input(window_, event);
                event.type = SDL_EVENT_KEY_UP; presentation_->input(window_, event);
            }
            if (step.contains("click")) presentation_->activate(step.at("click").get<std::string>());
            if (step.contains("edit")) presentation_->edit(step.at("edit").get<std::string>(), step.at("value").get<std::string>());
            if (step.contains("expect_document") && presentation_->document() != step.at("expect_document").get<std::string>()) throw std::runtime_error("Exercise document assertion failed");
            if (step.contains("expect_focus") && presentation_->geometry().at("focus") != step.at("expect_focus")) throw std::runtime_error("Exercise focus assertion failed");
            if (step.contains("expect_accepted")) {
                if (host_.receipts().empty() || host_.receipts().back().at("accepted") != step.at("expect_accepted")) throw std::runtime_error("Exercise native admission assertion failed");
            }
            if (step.contains("expect_state")) {
                for (const auto &[pointer, value] : step.at("expect_state").items())
                    if (host_.snapshot().at(Json::json_pointer(pointer)) != value) throw std::runtime_error("Exercise observed-state assertion failed: " + pointer);
            }
            if (step.contains("unchanged_frames")) {
                const auto before = presentation_->mutations();
                const int frames = step.at("unchanged_frames").get<int>();
                if (frames < 1 || frames > 60) throw std::runtime_error("Exercise frame budget exceeded");
                for (int i = 0; i < frames; ++i) { presentation_->dispatch({{"type", "refresh"}}); draw(); }
                if (presentation_->mutations() != before) throw std::runtime_error("Unchanged observation caused presentation writes");
            }
            if (step.contains("capture")) screenshot(step.at("capture").get<std::string>());
        }
    }
    void run() {
        if (options_.gallery) {
            for (const auto &[id, definition] : package_.manifest.at("documents").items()) {
                (void)definition;
                presentation_->dispatch({{"type", "preview"}, {"document", id}}); screenshot(id);
            }
        } else if (!options_.exercise.empty()) {
            const auto &file = options_.exercise;
            exercise(Json::parse(workshop::bounded_read(file.parent_path(), file.filename().generic_string(), 65536)).at("steps"));
        } else {
            bool running = true;
            while (running) {
                SDL_Event event;
                while (SDL_PollEvent(&event)) {
                    if (event.type == SDL_EVENT_QUIT) running = false;
                    else if (event.type == SDL_EVENT_GAMEPAD_ADDED && !pad_) pad_ = SDL_OpenGamepad(event.gdevice.which);
                    else if (event.type == SDL_EVENT_GAMEPAD_REMOVED && pad_ && SDL_GetGamepadID(pad_) == event.gdevice.which) { SDL_CloseGamepad(pad_); pad_ = nullptr; }
                    else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.scancode == SDL_SCANCODE_F5 && !presentation_->captures_key()) {
                        try {
                            reload(options_.package);
                            std::cout << "Reloaded interface package\n";
                        } catch (const std::exception &error) { std::cerr << "Reload refused; previous interface retained: " << error.what() << '\n'; }
                    } else {
                        try { presentation_->input(window_, event); }
                        catch (const std::exception &error) { std::cerr << "Interface event refused: " << error.what() << '\n'; }
                    }
                }
                draw(); SDL_GL_SwapWindow(window_); SDL_Delay(8);
            }
        }
        if (!options_.output.empty()) {
            write_json(options_.output / "result.json", {{"success", true}, {"package", package_.manifest.at("name")},
                {"captures", captures_}, {"requests", host_.receipts()}, {"rml_messages", system_->messages},
                {"last_document", presentation_->document()}, {"native_game_dependency", false}});
        }
        if (!system_->messages.empty()) throw std::runtime_error("RmlUi reported warnings/errors; inspect result.json");
    }
  private:
    Options options_;
    workshop::FixtureHost host_;
    workshop::Package package_;
    SDL_Window *window_ = nullptr;
    SDL_GLContext gl_ = nullptr;
    SDL_Gamepad *pad_ = nullptr;
    NoFiles files_;
    std::unique_ptr<System> system_;
    std::unique_ptr<RenderInterface_GL3> renderer_;
    Rml::Context *context_ = nullptr;
    std::unique_ptr<workshop::Presentation> presentation_;
    std::string regular_, bold_;
    bool initialised_ = false, gl_ready_ = false;
    unsigned captures_ = 0;
};
} // namespace
int main(int argc, char **argv) {
    try { Application application(options(argc, argv)); application.run(); std::cout << "PASS: replaceable interface preview\n"; return 0; }
    catch (const std::exception &error) { std::cerr << "Interface workshop: " << error.what() << '\n'; return 1; }
}
