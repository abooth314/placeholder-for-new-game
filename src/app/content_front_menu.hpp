#pragma once
#include "app/front_menu.hpp"
namespace curved {
std::optional<FrontMenuSelection> choose_content_play_mode(AppRuntime &, const FrontMenuOptions &,
    std::span<const SessionDef>, ArenaModeLibrary &);
} // namespace curved
