#pragma once
#include "sim/world.hpp"
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>
union SDL_Event;
namespace curved {
class Input;
class ContentInterface;
enum class ArenaAlternateAction { Status, On, Off };
struct ConsoleVariable {
    std::string_view name, help;
    std::function<std::string(const World &)> read;
    std::function<bool(World &, std::string_view)> write;
};
struct ConsoleResult {
    bool success;
    std::string text;
    Handle selection;
    bool quit = false, close = false, restart = false;
    std::optional<double> speed;
    bool selection_changed = false;
    std::string destination;
    std::optional<Handle> spectate;
};
struct ConsolePolicy {
    bool fixed_roster = false;
    std::function<bool(Handle)> possess;
    std::function<void()> release;
    std::function<bool()> can_spectate;
    std::span<const ConsoleVariable> variables;
    std::span<const std::string> destinations{};
    std::function<ConsoleResult(ArenaAlternateAction)> arena_alternate{};
};
ConsoleResult execute_console(World &world, const std::string &command, Handle selected = {},
                              const ConsolePolicy &policy = {});
ConsoleResult execute_console(World *world, const std::string &command, Handle selected = {},
                              const ConsolePolicy &policy = {});
Handle resolve_positioned(const World &world, RefId ref);
// Complete command strings, bounded to 24 choices. This never mutates the world.
std::vector<std::string> console_suggestions(const World &world, const std::string &command,
                                             Handle selected = {}, const ConsolePolicy &policy = {});
std::vector<std::string> console_suggestions(const World *world, const std::string &command,
                                             Handle selected = {}, const ConsolePolicy &policy = {});
struct ConsoleBuffer {
    std::vector<std::string> lines{"Native console ready. Type help to list commands."},
        history;
    int cursor = -1;
    ConsoleResult submit(World *world, const std::string &command, Handle selected = {},
                         const ConsolePolicy &policy = {});
    ConsoleResult submit(World &world, const std::string &command, Handle selected = {},
                         const ConsolePolicy &policy = {}) {
        return submit(&world, command, selected, policy);
    }
    std::string recall(int direction);
};

struct ConsoleOverlay {
    ConsoleBuffer buffer;
    bool open = false, focus = false;
    char command[256]{};

    void set_open(bool value);
    void select_target(const World &world, Handle selected);
    Handle selected_target(const World &world, Handle initial = {});
    bool shortcut(const SDL_Event &event, const Input &input);
    ConsoleResult draw(World *world, Handle initial, const ConsolePolicy &policy = {});
    void bind_interface(ContentInterface *interface) { interface_=interface; }

  private:
    ContentInterface *interface_ = nullptr;
    std::optional<Handle> selected_;
    std::uint32_t selection_epoch_ = 0;
};
} // namespace curved
