#pragma once
#include "app/front_menu.hpp"
#include "app/training_regimen.hpp"
#include <filesystem>

namespace curved {
inline constexpr auto training_regimen_id = "training:autonomous";

ModeExit play_training_regimen(AppRuntime &runtime, const std::filesystem::path &assets,
                               const std::filesystem::path &profile, bool no_vsync,
                               const std::filesystem::path &diagnostic_output = {},
                               TrainingRegimenOptions options = {true,true,true}, bool start_fast = false);
int run_training_episodes(const std::filesystem::path &assets, const std::filesystem::path &profile,
                          const std::filesystem::path &output, unsigned episodes,
                          TrainingRegimenOptions options = {true,true,true});
} // namespace curved
