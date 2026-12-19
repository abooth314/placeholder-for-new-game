#include "app/window_thread.hpp"
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <utility>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace curved {
namespace {
SDL_Point window_desktop_size(SDL_Window *window) {
    if (const auto *mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window)))
        return {static_cast<int>(std::lround(mode->w * mode->pixel_density)),
                static_cast<int>(std::lround(mode->h * mode->pixel_density))};
    return {};
}

struct WindowState {
    int width = 0, height = 0, pixels_w = 0, pixels_h = 0;
    SDL_Point desktop{};
    float density = 1, mouse_x = 0, mouse_y = 0;
    SDL_WindowFlags flags = 0;
    SDL_MouseButtonFlags buttons = 0;
    bool relative = false;
};
struct WindowThread {
    SDL_ThreadID id = SDL_GetCurrentThreadID();
    std::atomic_uint64_t pumps{0};
    std::mutex mutex;
    std::deque<std::function<void()>> commands;
    WindowState window;
    // The worker posts an enable/disable command around window lifetime.
    SDL_Window *source = nullptr;
    bool watching = false;
    std::atomic_bool relative{false};
    std::atomic_bool closing{false};
    bool quit_delivered = false;

    void drain_commands() {
        std::deque<std::function<void()>> local;
        {
            std::lock_guard lock(mutex);
            local.swap(commands);
        }
        for (auto &command : local)
            command();
    }
    void publish() {
        if (!source)
            return;
        WindowState next;
        SDL_GetWindowSize(source, &next.width, &next.height);
        SDL_GetWindowSizeInPixels(source, &next.pixels_w, &next.pixels_h);
        next.desktop = window_desktop_size(source);
        next.flags = SDL_GetWindowFlags(source);
        next.density = SDL_GetWindowPixelDensity(source);
        next.buttons = SDL_GetMouseState(&next.mouse_x, &next.mouse_y);
        next.relative = SDL_GetWindowRelativeMouseMode(source);
        std::lock_guard lock(mutex);
        window = next;
    }
    WindowState snapshot() {
        std::lock_guard lock(mutex);
        return window;
    }
};
WindowThread *active = nullptr;

void post(std::function<void()> command) {
    std::lock_guard lock(active->mutex);
    active->commands.push_back(std::move(command));
}

#ifdef _WIN32
// Windows enters its own modal message loop for a move/resize. Publish
// the drawable changes even while SDL's outer pump is inside that loop.
bool SDLCALL expose(void *context, SDL_Event *event) {
    auto &host = *static_cast<WindowThread *>(context);
    if (event->type == SDL_EVENT_WINDOW_EXPOSED && SDL_GetCurrentThreadID() == host.id) {
        host.publish();
        ++host.pumps;
    }
    if (event->type == SDL_EVENT_QUIT || event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        host.closing = true;
    return true;
}
#endif
} // namespace

bool has_window_thread() { return active != nullptr; }
std::uint64_t window_pumps() { return active ? active->pumps.load() : 0; }
SDL_ThreadID window_thread_id() { return active ? active->id : SDL_GetCurrentThreadID(); }

int run_with_window_thread(bool separate, const std::function<int()> &game) {
#ifdef _WIN32
    if (separate) {
        WindowThread host;
        active = &host;
        std::packaged_task<int()> task(game);
        auto result = task.get_future();
        std::jthread worker(std::move(task));
        using namespace std::chrono_literals;
        while (result.wait_for(0ms) != std::future_status::ready) {
            host.drain_commands();
            if (host.source) {
                SDL_PumpEvents();
                host.publish();
                ++host.pumps;
            }
            MsgWaitForMultipleObjectsEx(0, nullptr, 4, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        }
        worker.join();
        active = nullptr;
        return result.get();
    }
#else
    (void)separate;
#endif
    return game();
}
void on_window_thread(std::function<void()> command) {
    if (!active || SDL_GetCurrentThreadID() == active->id) {
        command();
        return;
    }
    auto task = std::make_shared<std::packaged_task<void()>>(std::move(command));
    auto result = task->get_future();
    post([task] { (*task)(); });
    result.get();
}
void post_window_command(std::function<void()> command) {
    if (!active || SDL_GetCurrentThreadID() == active->id)
        command();
    else
        post(std::move(command));
}
bool try_post_window_command(std::function<void()> command) {
    if (!active || SDL_GetCurrentThreadID() == active->id) {
        command();
        return true;
    }
    std::unique_lock lock(active->mutex, std::try_to_lock);
    if (!lock)
        return false;
    active->commands.push_back(std::move(command));
    return true;
}
bool poll_window_event(SDL_Event &event) {
    if (!active)
        return SDL_PollEvent(&event);
    // SDL owns the thread-safe event queue and any temporary text payload.
    // Prioritize close even if mouse motion accumulated during a long frame.
    if (!active->quit_delivered &&
        (active->closing.load() ||
         SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_QUIT, SDL_EVENT_QUIT) == 1 ||
         SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_WINDOW_CLOSE_REQUESTED,
                        SDL_EVENT_WINDOW_CLOSE_REQUESTED) == 1)) {
        active->quit_delivered = true;
        event = {};
        event.type = SDL_EVENT_QUIT;
        return true;
    }
    return SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, SDL_EVENT_LAST) == 1;
}
void observe_window(SDL_Window *window) {
    if (active) {
#ifdef _WIN32
        if (window && !active->watching)
            active->watching = SDL_AddEventWatch(expose, active);
        else if (!window && active->watching) {
            SDL_RemoveEventWatch(expose, active);
            active->watching = false;
        }
#endif
        active->source = window;
        active->relative = window && SDL_GetWindowRelativeMouseMode(window);
        active->publish();
    }
}
bool window_size(SDL_Window *window, int *width, int *height) {
    if (!active)
        return SDL_GetWindowSize(window, width, height);
    const auto state = active->snapshot();
    if (width) *width = state.width;
    if (height) *height = state.height;
    return state.width > 0 && state.height > 0;
}
bool drawable_size(SDL_Window *window, int *width, int *height) {
    if (!active)
        return SDL_GetWindowSizeInPixels(window, width, height);
    const auto state = active->snapshot();
    if (width) *width = state.pixels_w;
    if (height) *height = state.pixels_h;
    return state.pixels_w > 0 && state.pixels_h > 0;
}
SDL_Point desktop_size(SDL_Window *window) {
    return active ? active->snapshot().desktop : window_desktop_size(window);
}
SDL_WindowFlags window_flags(SDL_Window *window) {
    return active ? active->snapshot().flags : SDL_GetWindowFlags(window);
}
SDL_Point set_window_fullscreen(SDL_Window *window, bool fullscreen) {
    SDL_Point windowed_size{};
    on_window_thread([&] {
        const auto flags = SDL_GetWindowFlags(window);
        if (((flags & SDL_WINDOW_FULLSCREEN) != 0) == fullscreen)
            return;
        if (fullscreen && !(flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)))
            SDL_GetWindowSize(window, &windowed_size.x, &windowed_size.y);
        if (!SDL_SetWindowFullscreen(window, fullscreen) || !SDL_SyncWindow(window))
            SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "Could not change fullscreen mode: %s", SDL_GetError());
        else if (((SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0) != fullscreen)
            SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "The window system declined the fullscreen change");
        if (active)
            active->publish();
    });
    return windowed_size;
}
float window_density(SDL_Window *window) {
    return active ? active->snapshot().density : SDL_GetWindowPixelDensity(window);
}
SDL_MouseButtonFlags window_mouse(float *x, float *y) {
    if (!active)
        return SDL_GetMouseState(x, y);
    const auto state = active->snapshot();
    if (x) *x = state.mouse_x;
    if (y) *y = state.mouse_y;
    return state.buttons;
}
bool window_relative_mouse(SDL_Window *window) {
    return active ? active->relative.load() : SDL_GetWindowRelativeMouseMode(window);
}
void set_window_relative_mouse(SDL_Window *window, bool relative) {
    if (active && active->relative.exchange(relative) == relative)
        return;
    post_window_command([=] {
        if (!SDL_SetWindowRelativeMouseMode(window, relative) && active)
            active->relative = SDL_GetWindowRelativeMouseMode(window);
    });
}
void capture_window_mouse(bool capture) {
    post_window_command([=] { SDL_CaptureMouse(capture); });
}
void set_window_cursor(SDL_Cursor *cursor) {
    post_window_command([=] { SDL_SetCursor(cursor); });
}
void show_window_cursor(bool visible) {
    post_window_command([=] { if (visible) SDL_ShowCursor(); else SDL_HideCursor(); });
}
void set_window_text_input(SDL_Window *window, bool enabled, SDL_Rect area) {
    post_window_command([=] {
        if (!enabled)
            SDL_StopTextInput(window);
        else {
            if (area.h > 0)
                SDL_SetTextInputArea(window, &area, 0);
            SDL_StartTextInput(window);
        }
    });
}
std::string window_clipboard() {
    std::string result;
    on_window_thread([&] {
        if (char *text = SDL_GetClipboardText()) {
            result = text;
            SDL_free(text);
        }
    });
    return result;
}
void set_window_clipboard(std::string text) {
    post_window_command([text = std::move(text)] { SDL_SetClipboardText(text.c_str()); });
}
} // namespace curved
