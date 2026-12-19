#include "app/runtime.hpp"
#include "ai/combat_learner.hpp"
#include "app/combat_session.hpp"
#include "app/settings.hpp"
#include "ui/content_interface.hpp"
#include "ui/rml_host.hpp"
#include "audio/audio.hpp"
#include "core/path.hpp"
#include "view/camera.hpp"
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <cfloat>
#include <cmath>
#ifdef _WIN32
#include "app/windows_resource.h"
#include <windows.h>
#endif

ImGuiKey ImGui_ImplSDL3_KeyEventToImGuiKey(SDL_Keycode keycode, SDL_Scancode scancode);

namespace curved {

void fly_camera(CameraRig &camera, const h3::Space &space, const Input &input, const PadFrame &pad, double metres) {
    const auto down = [&](Action action) { return input.flight_down(action); };
    const bool faster = down(Action::Sprint) || pad.flight_faster;
    const bool slower = down(Action::Secondary) || pad.flight_slower;
    camera.fly(space, down(Action::Right) - down(Action::Left) + pad.x,
               down(Action::Rise) - down(Action::Descend) + pad.rise,
               down(Action::Forward) - down(Action::Back) + pad.forward, metres, faster - slower);
}

struct AppRuntime::PlatformUi {
    SDL_Window *window = nullptr;
    SDL_WindowID id = 0;
    std::array<SDL_Cursor *, ImGuiMouseCursor_COUNT> cursors{};
    int cursor = ImGuiMouseCursor_COUNT;
    std::uint64_t previous_frame = 0;
    bool text_input = false, mouse_capture = false;
    SDL_Rect text_area{};
    std::string clipboard;
#ifdef _WIN32
    HDC dc = nullptr;
    HGLRC gl = nullptr;
    using SetSwap = BOOL(WINAPI *)(int);
    using GetSwap = int(WINAPI *)();
    SetSwap set_swap = nullptr;
    GetSwap get_swap = nullptr;
#endif
    void event(const SDL_Event &e) const {
        auto &io = ImGui::GetIO();
        switch (e.type) {
        case SDL_EVENT_WINDOW_FOCUS_LOST: io.AddFocusEvent(false); break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(true); break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
        case SDL_EVENT_MOUSE_MOTION:
            io.AddMousePosEvent(e.motion.x, e.motion.y);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            const int buttons[] = {-1, 0, 2, 1, 3, 4};
            const auto button = e.button.button;
            if (button > 0 && button < std::size(buttons)) {
                io.AddMousePosEvent(e.button.x, e.button.y);
                io.AddMouseButtonEvent(buttons[button], e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            }
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL: io.AddMouseWheelEvent(-e.wheel.x, e.wheel.y); break;
        case SDL_EVENT_TEXT_INPUT:
            if (e.text.text) io.AddInputCharactersUTF8(e.text.text);
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            const auto modifiers = e.key.mod;
            io.AddKeyEvent(ImGuiMod_Ctrl, (modifiers & SDL_KMOD_CTRL) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (modifiers & SDL_KMOD_SHIFT) != 0);
            io.AddKeyEvent(ImGuiMod_Alt, (modifiers & SDL_KMOD_ALT) != 0);
            io.AddKeyEvent(ImGuiMod_Super, (modifiers & SDL_KMOD_GUI) != 0);
            const auto key = ImGui_ImplSDL3_KeyEventToImGuiKey(e.key.key, e.key.scancode);
            if (key != ImGuiKey_None)
                io.AddKeyEvent(key, e.type == SDL_EVENT_KEY_DOWN);
            break;
        }
        default: break;
        }
    }
};

struct AppRuntime::LogHistory {
    std::mutex mutex;
    std::vector<std::string> messages;
};

void SDLCALL AppRuntime::log_output(void *context, int category, SDL_LogPriority priority, const char *message) {
    auto &app = *static_cast<AppRuntime *>(context);
    if (priority >= SDL_LOG_PRIORITY_WARN) {
        try {
            std::lock_guard lock(app.logs_->mutex);
            auto &messages = app.logs_->messages;
            if (messages.size() == 32)
                messages.erase(messages.begin());
            messages.emplace_back(std::string_view(message).substr(0, 2048));
        } catch (...) {
            // SDL may log while handling a memory allocation failure.
        }
    }
    if (app.previous_log_)
        app.previous_log_(app.previous_log_context_, category, priority, message);
}

#ifdef _WIN32
static bool install_window_icon(SDL_Window *window) {
    const auto handle = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!handle)
        return false;
    const auto module = GetModuleHandleW(nullptr);
    const auto load = [module](int width, int height) {
        return LoadImageW(module, MAKEINTRESOURCEW(CURVED_WORLD_ICON), IMAGE_ICON,
                          GetSystemMetrics(width), GetSystemMetrics(height), LR_SHARED);
    };
    const auto big = load(SM_CXICON, SM_CYICON), small = load(SM_CXSMICON, SM_CYSMICON);
    if (!big || !small)
        return false;
    SendMessageW(handle, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
    SendMessageW(handle, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
    return SendMessageW(handle, WM_GETICON, ICON_BIG, 0) == reinterpret_cast<LRESULT>(big) &&
           SendMessageW(handle, WM_GETICON, ICON_SMALL, 0) == reinterpret_cast<LRESULT>(small);
}
#endif

AppRuntime::AppRuntime() = default;
void AppRuntime::preload_battle_audio(const std::filesystem::path &assets) {
    // Synthesis uses only authored data. The scene's mixer and SDL stream
    // are still created on the game thread when the battlefield opens.
    try {
        pending_battle_audio_ = std::async(std::launch::async, [assets] {
            return std::make_shared<const AudioBank>(load_audio_bank(assets));
        });
    } catch (const std::system_error &) {
        // If a worker is unavailable, Audio loads the bank synchronously.
    }
}

std::shared_ptr<const AudioBank> AppRuntime::battle_audio_bank() {
    if (pending_battle_audio_.valid())
        battle_audio_ = pending_battle_audio_.get();
    return battle_audio_;
}

AppRuntime::~AppRuntime() {
    team_chat.finish();
    feedback.release_graphics();
    gamepad.close();
    destroy_graphics();
    if (imgui_)
        ImGui::DestroyContext();
    on_window_thread([&] {
        if (platform_)
            for (auto *cursor : platform_->cursors)
                if (cursor) SDL_DestroyCursor(cursor);
        observe_window(nullptr);
        if (window_)
            SDL_DestroyWindow(window_);
        if (sdl_)
            SDL_Quit();
        if (logs_)
            SDL_SetLogOutputFunction(previous_log_, previous_log_context_);
    });
}

void AppRuntime::initialize(const RuntimeOptions &options, const std::filesystem::path &assets) {
    assets_ = assets;
    allow_fullscreen_ = options.fullscreen.has_value() && !options.hidden;
    windowed_size_ = {options.width, options.height};
    on_window_thread([&] {
        logs_ = std::make_unique<LogHistory>();
        SDL_GetLogOutputFunction(&previous_log_, &previous_log_context_);
        SDL_SetLogOutputFunction(log_output, this);
        if (options.silent_audio) {
            SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
            SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        }
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD))
            throw std::runtime_error(SDL_GetError());
        sdl_ = true;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        window_ = SDL_CreateWindow("Unnamed prototype - Asterhallow Games", options.width, options.height,
                                   SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                       (options.hidden ? SDL_WINDOW_HIDDEN : 0));
        if (!window_)
            throw std::runtime_error(SDL_GetError());
#ifdef _WIN32
        icon_installed_ = install_window_icon(window_);
#endif
        SDL_SetWindowMinimumSize(window_, 960, 640);
        observe_window(window_);
        if (has_window_thread()) {
            platform_ = std::make_unique<PlatformUi>();
            platform_->window = window_;
            platform_->id = SDL_GetWindowID(window_);
            const SDL_SystemCursor cursors[] = {SDL_SYSTEM_CURSOR_DEFAULT, SDL_SYSTEM_CURSOR_TEXT, SDL_SYSTEM_CURSOR_MOVE,
                SDL_SYSTEM_CURSOR_NS_RESIZE, SDL_SYSTEM_CURSOR_EW_RESIZE, SDL_SYSTEM_CURSOR_NESW_RESIZE,
                SDL_SYSTEM_CURSOR_NWSE_RESIZE, SDL_SYSTEM_CURSOR_POINTER, SDL_SYSTEM_CURSOR_WAIT,
                SDL_SYSTEM_CURSOR_PROGRESS, SDL_SYSTEM_CURSOR_NOT_ALLOWED};
            static_assert(std::size(cursors) == ImGuiMouseCursor_COUNT);
            for (std::size_t i = 0; i < std::size(cursors); ++i)
                platform_->cursors[i] = SDL_CreateSystemCursor(cursors[i]);
        }
    });
    if (allow_fullscreen_ && *options.fullscreen)
        apply_fullscreen(true);
    ImGui::CreateContext();
    imgui_ = true;
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImFontConfig font;
    font.SizePixels = 26;
    ImFont *text = nullptr;
#ifdef _WIN32
    if (const auto *windows = std::getenv("WINDIR")) {
        const auto path = std::filesystem::path(windows) / "Fonts" / "segoeui.ttf";
        if (std::filesystem::is_regular_file(path))
            text = io.Fonts->AddFontFromFileTTF(utf8_path(path).c_str(), font.SizePixels, &font);
    }
#endif
    if (!text)
        io.Fonts->AddFontDefault(&font);
    icons.load(*io.Fonts, assets);
    if (platform_) {
        auto &gui = ImGui::GetPlatformIO();
        gui.Platform_ClipboardUserData = platform_.get();
        gui.Platform_GetClipboardTextFn = [](ImGuiContext *) {
            auto &p = *static_cast<PlatformUi *>(ImGui::GetPlatformIO().Platform_ClipboardUserData);
            p.clipboard = window_clipboard();
            return p.clipboard.c_str();
        };
        gui.Platform_SetClipboardTextFn = [](ImGuiContext *, const char *text) { set_window_clipboard(text); };
        gui.Platform_ImeUserData = platform_.get();
        gui.Platform_SetImeDataFn = [](ImGuiContext *, ImGuiViewport *, ImGuiPlatformImeData *data) {
            auto &p = *static_cast<PlatformUi *>(ImGui::GetPlatformIO().Platform_ImeUserData);
            if (!data->WantTextInput && !data->WantVisible)
                return;
            p.text_area = {static_cast<int>(data->InputPos.x), static_cast<int>(data->InputPos.y),
                           1, static_cast<int>(data->InputLineHeight)};
            set_window_text_input(p.window, true, p.text_area);
        };
        io.BackendPlatformName = "SDL3 window thread";
        io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;
        ImGui::GetMainViewport()->PlatformHandle = reinterpret_cast<void *>(static_cast<std::uintptr_t>(platform_->id));
    }
    create_graphics();
}

void AppRuntime::create_graphics() {
    on_window_thread([&] {
        context_ = SDL_GL_CreateContext(window_);
        if (!context_)
            throw std::runtime_error(SDL_GetError());
#ifdef _WIN32
        if (platform_) {
            platform_->dc = wglGetCurrentDC();
            platform_->gl = wglGetCurrentContext();
            platform_->set_swap = reinterpret_cast<PlatformUi::SetSwap>(wglGetProcAddress("wglSwapIntervalEXT"));
            platform_->get_swap = reinterpret_cast<PlatformUi::GetSwap>(wglGetProcAddress("wglGetSwapIntervalEXT"));
            if (!platform_->dc || !platform_->gl || !SDL_GL_MakeCurrent(window_, nullptr))
                throw std::runtime_error("Could not release the Windows rendering context for handoff.");
        }
#endif
    });
#ifdef _WIN32
    if (platform_ && !wglMakeCurrent(platform_->dc, platform_->gl))
        throw std::runtime_error("Could not attach the Windows rendering context on the game thread.");
#endif
    const auto *renderer = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    graphics_renderer_ = renderer ? renderer : "";
    graphics_hardware_ = {!graphics_renderer_.empty(), classify_graphics_adapter(graphics_renderer_),
                          SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM()};
    set_vsync(vsync_);
    const bool platform_ready = platform_ || ImGui_ImplSDL3_InitForOpenGL(window_, context_);
    imgui_gl_ = platform_ready && ImGui_ImplOpenGL3_Init("#version 330");
    if (!imgui_gl_)
        throw std::runtime_error("Could not initialize the application interface");
    rml_ = std::make_unique<RmlHost>(window_, assets_);
    feedback.attach(rml_.get());
    const auto *override_package = SDL_getenv("CURVED_UI_PACKAGE");
    interface_ = std::make_unique<ContentInterface>(*rml_,window_,override_package && *override_package
        ? std::filesystem::path(override_package) : assets_ / "ui/interface");
    console.bind_interface(interface_.get());
    feedback.report_provider([this]{return interface_->report();});
}

void AppRuntime::destroy_graphics() {
    interface_.reset();
    feedback.attach(nullptr);
    rml_.reset();
    if (imgui_gl_)
        ImGui_ImplOpenGL3_Shutdown();
    if (imgui_ && !platform_ && ImGui::GetIO().BackendPlatformUserData)
        ImGui_ImplSDL3_Shutdown();
    imgui_gl_ = false;
    if (!context_)
        return;
#ifdef _WIN32
    if (platform_ && wglGetCurrentContext() == platform_->gl)
        wglMakeCurrent(nullptr, nullptr);
#endif
    on_window_thread([&] { SDL_GL_DestroyContext(context_); });
    context_ = nullptr;
}
void AppRuntime::recreate_graphics() {
    feedback.release_graphics();
    destroy_graphics();
    create_graphics();
}

GraphicsPreset AppRuntime::recommended_graphics() const {
    if (!window_)
        return GraphicsPreset::Low;
    int width = 0, height = 0;
    drawable_size(window_, &width, &height);
    const auto desktop = desktop_size(window_);
    return recommend_graphics(graphics_hardware_, graphics_pixel_load(width, height, desktop.x, desktop.y));
}

void AppRuntime::initialize_graphics_settings(Settings &settings, SettingsLoad load, const std::filesystem::path &path,
                                              const Input &input) const {
    if (load != SettingsLoad::Missing || path.empty())
        return;
    const auto preset = recommended_graphics();
    apply_preset(settings.graphics, preset);
    int width = 0, height = 0;
    drawable_size(window_, &width, &height);
    const auto desktop = desktop_size(window_);
    try {
        settings.save(path, input);
    } catch (const std::exception &error) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Could not save the graphics recommendation: %s", error.what());
    }
    SDL_Log("Graphics preset %s for %s (%d logical cores, %d MiB RAM, %dx%d drawable, %dx%d desktop)",
            graphics_preset_names[static_cast<std::size_t>(preset)], graphics_renderer_.c_str(),
            graphics_hardware_.logical_cores, graphics_hardware_.memory_mib, width, height, desktop.x, desktop.y);
}

void AppRuntime::set_presentation(const GraphicsSettings &settings, bool unpaced, bool no_vsync) {
    const int limit = unpaced ? 0 : settings.frame_limit;
    const bool use_vsync = !no_vsync && limit == match_display;
    if (use_vsync != vsync_) {
        vsync_ = use_vsync;
        set_vsync(vsync_);
    }
    const auto period = limit > 0 ? SDL_NS_PER_SECOND / static_cast<std::uint64_t>(limit) : 0;
    if (period != frame_period_ns_) {
        frame_period_ns_ = period;
        next_frame_ns_ = 0;
    }
}

bool AppRuntime::fullscreen() const {
    return window_ && (window_flags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
}

void AppRuntime::request_fullscreen(bool enabled) {
    if (allow_fullscreen_)
        pending_fullscreen_ = enabled;
}

void AppRuntime::apply_fullscreen(bool enabled) {
    const auto size = set_window_fullscreen(window_, enabled);
    if (size.x > 0 && size.y > 0)
        windowed_size_ = size;
}

bool AppRuntime::remember_window_settings(Settings &settings) const {
    const bool is_fullscreen = fullscreen();
    const bool preference = allow_fullscreen_ ? is_fullscreen : settings.fullscreen;
    auto size = SDL_Point{settings.width, settings.height};
    if (is_fullscreen) {
        size = windowed_size_;
    } else if (!(window_flags(window_) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) {
        SDL_Point current{};
        if (window_size(window_, &current.x, &current.y))
            size = current;
    }
    const bool changed = preference != settings.fullscreen || size.x != settings.width || size.y != settings.height;
    settings.fullscreen = preference;
    settings.width = size.x;
    settings.height = size.y;
    return changed;
}

void AppRuntime::set_vsync(bool enabled) {
#ifdef _WIN32
    if (platform_) {
        if (platform_->set_swap)
            platform_->set_swap(enabled ? 1 : 0);
        return;
    }
#endif
    SDL_GL_SetSwapInterval(enabled ? 1 : 0);
}
bool AppRuntime::swap_interval(int *interval) const {
#ifdef _WIN32
    if (platform_) {
        if (!platform_->get_swap)
            return false;
        *interval = platform_->get_swap();
        return true;
    }
#endif
    return SDL_GL_GetSwapInterval(interval);
}
void AppRuntime::swap() {
    if (frame_period_ns_) {
        const auto now = SDL_GetTicksNS();
        if (next_frame_ns_ > now)
            SDL_DelayPrecise(next_frame_ns_ - now);
        next_frame_ns_ = SDL_GetTicksNS() + frame_period_ns_;
    }
    present();
    // Resize the drawable between frames so the scene and UI use the same size.
    if (const auto mode = std::exchange(pending_fullscreen_, std::nullopt))
        apply_fullscreen(*mode);
}
void AppRuntime::present() {
#ifdef _WIN32
    if (platform_) {
        if (!SwapBuffers(platform_->dc))
            throw std::runtime_error("Could not present the Windows backbuffer.");
    } else
#endif
        SDL_GL_SwapWindow(window_);
}
void AppRuntime::new_frame() {
    gamepad.update_device();
    const bool retained_input = interface_ && interface_->active();
    if (interface_) {
        if (feedback.open() || console.open) interface_->cancel_input();
        interface_->begin_frame();
    }
    ImGui_ImplOpenGL3_NewFrame();
    if (!platform_) {
        auto &io = ImGui::GetIO();
        const auto flags = io.ConfigFlags;
        if (feedback.open() || retained_input)
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        ImGui_ImplSDL3_NewFrame();
        io.ConfigFlags = flags;
        return;
    }
    auto &p = *platform_;
    auto &io = ImGui::GetIO();
    int w = 0, h = 0, pw = 0, ph = 0;
    window_size(window_, &w, &h);
    drawable_size(window_, &pw, &ph);
    io.DisplaySize = {static_cast<float>(w), static_cast<float>(h)};
    io.DisplayFramebufferScale = {w > 0 ? static_cast<float>(pw) / w : 1, h > 0 ? static_cast<float>(ph) / h : 1};
    if (window_flags(window_) & SDL_WINDOW_MINIMIZED)
        io.DisplaySize = {0, 0};
    const auto now = SDL_GetTicksNS();
    io.DeltaTime = p.previous_frame ? std::max(1e-6f, (now - p.previous_frame) * 1e-9f) : 1.f / 60;
    p.previous_frame = now;
    if (!feedback.open() && !retained_input) {
        const auto cursor = ImGui::GetMouseCursor();
        if (p.cursor != cursor) {
            if (cursor != ImGuiMouseCursor_None)
                set_window_cursor(p.cursors[cursor]);
            show_window_cursor(cursor != ImGuiMouseCursor_None);
            p.cursor = cursor;
        }
        const bool capture = ImGui::IsMouseDragging(ImGuiMouseButton_Left);
        if (p.mouse_capture != capture)
            capture_window_mouse(p.mouse_capture = capture);
        if (p.text_input != io.WantTextInput) {
            p.text_input = io.WantTextInput;
            set_window_text_input(window_, p.text_input, p.text_area);
        }
        if ((io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) != 0) {
            const auto id = gamepad.id();
            auto *pad = id ? SDL_GetGamepadFromID(id) : nullptr;
            if (pad) {
                io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
                const std::pair<ImGuiKey, SDL_GamepadButton> buttons[] = {
                    {ImGuiKey_GamepadFaceDown, SDL_GAMEPAD_BUTTON_SOUTH},
                    {ImGuiKey_GamepadFaceRight, SDL_GAMEPAD_BUTTON_EAST},
                    {ImGuiKey_GamepadFaceLeft, SDL_GAMEPAD_BUTTON_WEST},
                    {ImGuiKey_GamepadFaceUp, SDL_GAMEPAD_BUTTON_NORTH},
                    {ImGuiKey_GamepadDpadUp, SDL_GAMEPAD_BUTTON_DPAD_UP},
                    {ImGuiKey_GamepadDpadDown, SDL_GAMEPAD_BUTTON_DPAD_DOWN},
                    {ImGuiKey_GamepadDpadLeft, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
                    {ImGuiKey_GamepadDpadRight, SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
                    {ImGuiKey_GamepadStart, SDL_GAMEPAD_BUTTON_START},
                    {ImGuiKey_GamepadBack, SDL_GAMEPAD_BUTTON_BACK}};
                for (const auto &[key, button] : buttons)
                    io.AddKeyEvent(key, SDL_GetGamepadButton(pad, button));
                const float x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) / 32768.f;
                const float y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) / 32768.f;
                for (const auto &[key, axis] : {std::pair{ImGuiKey_GamepadLStickLeft, -x}, {ImGuiKey_GamepadLStickRight, x},
                                               {ImGuiKey_GamepadLStickUp, -y}, {ImGuiKey_GamepadLStickDown, y}}) {
                    const float magnitude = std::clamp((axis - .24f) / .76f, 0.f, 1.f);
                    io.AddKeyAnalogEvent(key, magnitude > 0, magnitude);
                }
            } else if ((io.BackendFlags & ImGuiBackendFlags_HasGamepad) != 0) {
                io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
                for (int key = ImGuiKey_GamepadStart; key <= ImGuiKey_GamepadRStickDown; ++key)
                    io.AddKeyEvent(static_cast<ImGuiKey>(key), false);
            }
        }
    } else {
        if (p.mouse_capture)
            capture_window_mouse(false);
        p.cursor = ImGuiMouseCursor_COUNT;
        p.text_input = false;
        p.mouse_capture = false;
    }
}

void AppRuntime::reset_scene_input() {
    if (interface_) interface_->clear();
    feedback.reset();
    frame_samples_ = 0;
    frame_readout_ms_ = frame_window_ms_ = 0;
    frame_window_count_ = 0;
    set_window_relative_mouse(window_, false);
    set_window_text_input(window_, false);
    if (platform_)
        platform_->text_input = false;
    ImGui::SetWindowFocus(nullptr);
    auto &io = ImGui::GetIO();
    io.ClearInputKeys();
    io.ClearInputMouse();
    io.ClearEventsQueue();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    gamepad.sample(true);
    console.set_open(false);
    console.command[0] = '\0';
    console.buffer.cursor = -1;
    swallow_console_text_ = false;
}

void AppRuntime::draw_fast_forward_status(const char *heading, const std::string &progress,
                                          const std::string &resume_hint) {
    if (window_flags(window_) & SDL_WINDOW_MINIMIZED)
        return;
    new_frame();
    ImGui::NewFrame();
    const auto display = ImGui::GetIO().DisplaySize;
    const auto &style = ImGui::GetStyle();
    const float width = std::min(display.x * .9f, ImGui::GetFontSize() * 29.f);
    const float text_width = std::max(1.f, width - style.WindowPadding.x * 2);
    const float progress_height = ImGui::CalcTextSize(progress.c_str(), nullptr, false, text_width).y;
    const float height = std::ceil(progress_height + ImGui::GetTextLineHeightWithSpacing() * 2 +
                                   (style.SeparatorTextPadding.y + style.WindowPadding.y) * 2);
    ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSize({width, height});
    ImGui::Begin("Fast-forward status", nullptr, ImGuiWindowFlags_NoDecoration |
                 ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::SeparatorText(heading);
    ImGui::TextWrapped("%s", progress.c_str());
    ImGui::TextDisabled("%s", resume_hint.c_str());
    ImGui::End();
    ImGui::Render();
    glClearColor(.04f, .07f, .12f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    present();
}

bool AppRuntime::fast_forward(const Input &input, Audio &audio, World &world, CombatSession &combat,
                              const std::function<bool()> &step, const std::function<bool()> &interrupt) {
    using Clock = std::chrono::steady_clock;
    const std::string resume_hint = std::string(SDL_GetScancodeName(input.binding(Action::FastForward))) + " to resume";
    std::string previous_title;
    on_window_thread([&] {
        previous_title = SDL_GetWindowTitle(window_);
        SDL_SetWindowTitle(window_, ("Fast-forward | " + resume_hint).c_str());
    });
    audio.suspend(true);
    set_window_relative_mouse(window_, false);
    capture_window_mouse(false);
    world.set_fast_forward(true);
    if (vsync_)
        set_vsync(false);
    draw_fast_forward_status("Fast-forward", "0 s simulated", resume_hint);

    const auto update_count = [&] {
        std::uint64_t total = 0;
        for (const auto *learner : world.combat_ai_controllers())
            total += learner->stats().gpu_updates + learner->stats().cpu_updates;
        return total;
    };
    const auto start_tick = world.stats().ticks;
    auto last_tick = start_tick;
    auto last_updates = update_count();
    auto last_readout = Clock::now();
    const auto title_pending = std::make_shared<std::atomic_bool>(false);
    bool resume = false, quit = false, complete = false;
    while (!resume && !quit) {
        SDL_Event event;
        while (poll(event)) {
            quit = event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED;
            resume = input.fast_forward_requested(event);
            if (resume || quit)
                break;
            gamepad.event(event);
        }
        if (!resume && !quit) {
            if (!complete && step()) {
                team_chat.advance(world);
                combat.checkpoint(world);
            } else {
                complete = true;
            }
            const auto now = Clock::now();
            if (now - last_readout >= std::chrono::seconds(1)) {
                if (interrupt && interrupt()) {
                    resume = true;
                    break;
                }
                const auto ticks = world.stats().ticks;
                const auto updates = update_count();
                const auto elapsed = std::chrono::duration<double>(now - last_readout).count();
                const auto *arena = world.arena_match();
                const bool waiting = arena && !arena->ready() && !arena->complete();
                const char *heading = complete ? "Match complete" : waiting ? "Waiting for teams" : "Fast-forward";
                std::string progress = std::to_string((ticks - start_tick) / 30) + " s simulated";
                if (!complete)
                    progress += " | " + std::to_string(std::lround((ticks - last_tick) / elapsed)) + " ticks/s";
                if (!complete && std::ranges::any_of(world.combat_ai_controllers(),
                        [](const auto *learner) { return learner->mode() == combat_ai::Mode::Learn; }))
                    progress += " | " + std::to_string(std::lround((updates - last_updates) / elapsed)) + " updates/s";
                if (arena)
                    progress += " | Round " + std::to_string(arena->round());
                if (!title_pending->exchange(true, std::memory_order_relaxed)) {
                    auto title = std::string(heading) + " | " + progress + " | " + resume_hint;
                    if (!try_post_window_command([window = window_, pending = title_pending, title = std::move(title)] {
                            SDL_SetWindowTitle(window, title.c_str());
                            pending->store(false, std::memory_order_relaxed);
                        }))
                        title_pending->store(false, std::memory_order_relaxed);
                }
                draw_fast_forward_status(heading, progress, resume_hint);
                last_tick = ticks;
                last_updates = updates;
                last_readout = now;
            }
            if (complete || (world.arena_match() && !world.arena_match()->ready()))
                SDL_Delay(10);
        }
    }

    world.set_fast_forward(false);
    if (resume) {
        on_window_thread([&] { SDL_SetWindowTitle(window_, previous_title.c_str()); });
        if (vsync_)
            set_vsync(true);
        audio.suspend(false);
        gamepad.sample(true);
        if (platform_) {
            platform_->mouse_capture = false;
            platform_->previous_frame = 0;
        } else {
            ImGui_ImplSDL3_NewFrame();
        }
        auto &io = ImGui::GetIO();
        io.ClearInputKeys();
        io.ClearInputMouse();
        io.ClearEventsQueue();
        io.AddFocusEvent((window_flags(window_) & SDL_WINDOW_INPUT_FOCUS) != 0);
        swallow_console_text_ = false;
        next_frame_ns_ = 0;
        frame_samples_ = frame_window_count_ = 0;
        frame_readout_ms_ = frame_window_ms_ = 0.;
    }
    return !quit;
}

AppRuntime::EventRoute AppRuntime::route_event(const SDL_Event &event, const Input &input) {
    // Device lifetime must observe hot-plug events even when a menu/report
    // consumes the event before it reaches the scene's input adapter.
    gamepad.event(event);
    if (interface_ && interface_->captures_key() &&
        (event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_KEY_UP)) {
        interface_->event(event); return EventRoute::Consumed;
    }
    // A captured binding owns keyboard events before ImGui, feedback or shortcuts.
    if (input.binding() && (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP))
        return EventRoute::Scene;
    if (allow_fullscreen_ && (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
        event.key.scancode == SDL_SCANCODE_F11 && !input.binding() && !input.uses_key(SDL_SCANCODE_F11)) {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
            request_fullscreen(!pending_fullscreen_.value_or(fullscreen()));
        return EventRoute::Consumed;
    }
    const bool was_reporting = feedback.open();
    if (feedback.event(window_, event, gamepad.id())) {
        if (was_reporting != feedback.open()) {
            auto &io = ImGui::GetIO();
            io.ClearInputKeys();
            io.ClearInputMouse();
            io.ClearEventsQueue();
            gamepad.sample(true);
            if (feedback.open()) {
                capture_window_mouse(false);
                set_window_relative_mouse(window_, false);
                show_window_cursor(true);
            }
            if (!feedback.open() && console.open)
                console.focus = true;
            return EventRoute::FeedbackToggle;
        }
        return EventRoute::Consumed;
    }
    const bool was_open = console.open;
    const bool shortcut = console.shortcut(event, input);
    if (event.type == SDL_EVENT_KEY_DOWN)
        swallow_console_text_ = shortcut && event.key.scancode != SDL_SCANCODE_ESCAPE;
    if (event.type == SDL_EVENT_TEXT_INPUT && swallow_console_text_) {
        swallow_console_text_ = false;
        return EventRoute::Consumed;
    }
    if (shortcut)
        return was_open != console.open ? EventRoute::ConsoleToggle : EventRoute::Consumed;
    if (!console.open && interface_ && interface_->modal() && event.type==SDL_EVENT_KEY_DOWN &&
        !event.key.repeat && event.key.scancode==input.binding(Action::Menu)) {
        interface_->enqueue({{"type","back"}}); return EventRoute::Consumed;
    }
    if (!console.open && interface_ && interface_->event(event))
        return EventRoute::Consumed;
    if (platform_)
        platform_->event(event);
    else
        ImGui_ImplSDL3_ProcessEvent(&event);
    return EventRoute::Scene;
}

void AppRuntime::draw_feedback(std::string_view screen, float scale, const std::function<nlohmann::json()> &snapshot) {
    draw_content_ui();
    const bool was_open = feedback.open();
    std::vector<std::string> faults;
    if (feedback.pending_capture() && logs_) {
        std::lock_guard lock(logs_->mutex);
        faults = logs_->messages;
    }
    feedback.draw(window_, screen, scale, [&] {
        auto result = snapshot();
        result["input_devices"] = {{"controller", gamepad.name()}, {"controller_id", gamepad.id()},
                                   {"console_open", console.open}, {"report_key", "F10"}};
        const auto &lines = console.buffer.lines;
        const auto &history = console.buffer.history;
        const auto lines_count = std::min<std::size_t>(lines.size(), 24);
        const auto history_count = std::min<std::size_t>(history.size(), 16);
        result["console"] = {{"recent_output", std::vector<std::string>(lines.end() - lines_count, lines.end())},
                             {"recent_commands", std::vector<std::string>(history.end() - history_count, history.end())}};
        auto &frames = result["recent_frames"] = nlohmann::json::array();
        for (auto i = frame_samples_ - std::min(frame_samples_, recent_frames_.size()); i < frame_samples_; ++i) {
            const auto &sample = recent_frames_[i % recent_frames_.size()];
            frames.push_back({sample.elapsed_ms, sample.tick, sample.tick_ms});
        }
        result["frame_sample_fields"] = {"elapsed_ms", "simulation_tick", "last_tick_ms"};
        result["window_thread"] = {{"separate", has_window_thread()}, {"window_thread_id", window_thread_id()},
                                   {"game_thread_id", SDL_GetCurrentThreadID()}, {"pumps", window_pumps()}};
        return result;
    }, faults);
    if (was_open && !feedback.open() && console.open)
        console.focus = true;
}

ContentInterface &AppRuntime::content_ui() {
    if (!interface_) throw std::runtime_error("Application interface is not initialized");
    return *interface_;
}
void AppRuntime::draw_content_ui() {
    if (interface_) interface_->render();
}

void AppRuntime::observe_frame(double elapsed_ms, std::uint64_t tick, double tick_ms) {
    if (feedback.open() || !std::isfinite(elapsed_ms) || elapsed_ms <= 0)
        return;
    recent_frames_[frame_samples_++ % recent_frames_.size()] = {elapsed_ms, tick_ms, tick};
    frame_window_ms_ += elapsed_ms;
    ++frame_window_count_;
    if (frame_window_ms_ >= 750.) {
        frame_readout_ms_ = frame_window_ms_ / frame_window_count_;
        frame_window_ms_ = 0;
        frame_window_count_ = 0;
    }
}

} // namespace curved
