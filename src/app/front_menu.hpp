#pragma once
#include "app/arena_mode_library.hpp"
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace curved {
class AppRuntime;

enum class ModeExit { Quit, Title };

struct SessionDef;

struct FrontMenuOptions {
    std::filesystem::path settings, assets, capture;
    bool no_vsync = false;
    bool capture_audio = false;
    bool return_to_arena = false;
    std::string notice;
    std::string_view travel_diagnostic;
    std::string_view battlefield_diagnostic;
    bool title_return_frame = false;
};

struct FrontMenuSelection {
    std::size_t mode;
    std::string map;
    std::optional<ArenaMode> arena;
};

std::optional<FrontMenuSelection> choose_play_mode(AppRuntime &runtime, const FrontMenuOptions &options,
                                                   std::span<const SessionDef> modes, ArenaModeLibrary &arena_modes);
void show_battlefield_loading(AppRuntime &runtime, const std::string &name, const std::string &message = {});

} // namespace curved
