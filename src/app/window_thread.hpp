#pragma once

#include <SDL3/SDL.h>
#include <cstdint>
#include <functional>
#include <string>

namespace curved {
// The SDL owner creates the window and pumps messages. The game thread
// consumes queued input and owns the current OpenGL context on Windows.
int run_with_window_thread(bool separate, const std::function<int()> &game);
bool has_window_thread();
void on_window_thread(std::function<void()> command);
void post_window_command(std::function<void()> command);
bool try_post_window_command(std::function<void()> command);
bool poll_window_event(SDL_Event &event);
void observe_window(SDL_Window *window);
std::uint64_t window_pumps();
SDL_ThreadID window_thread_id();

bool window_size(SDL_Window *window, int *width, int *height);
bool drawable_size(SDL_Window *window, int *width, int *height);
SDL_Point desktop_size(SDL_Window *window);
SDL_WindowFlags window_flags(SDL_Window *window);
SDL_Point set_window_fullscreen(SDL_Window *window, bool fullscreen);
float window_density(SDL_Window *window);
SDL_MouseButtonFlags window_mouse(float *x, float *y);
bool window_relative_mouse(SDL_Window *window);
void set_window_relative_mouse(SDL_Window *window, bool relative);
void capture_window_mouse(bool capture);
void set_window_cursor(SDL_Cursor *cursor);
void show_window_cursor(bool visible);
void set_window_text_input(SDL_Window *window, bool enabled, SDL_Rect area = {});
std::string window_clipboard();
void set_window_clipboard(std::string text);
} // namespace curved
