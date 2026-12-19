#pragma once
#include <filesystem>
#include <string>

namespace curved { class AppRuntime; struct CombatAiOptions; }

namespace curved::valley {

// Returns true when the session ends through its Return to title action.
bool play_from_title(AppRuntime &runtime, const std::filesystem::path &assets, const std::filesystem::path &settings,
                     const std::filesystem::path &output, const std::string &scenario, bool no_vsync,
                     const CombatAiOptions &combat_ai, const std::string &rules_id = {});
int tool_main(int argc, char **argv);

} // namespace curved::valley
