#pragma once
#include "app/combat_session.hpp"
#include "sim/combat_drill.hpp"

namespace curved {
class ContentInterface;
std::vector<std::string> ai_test_classes(std::string_view csv);
DrillSetup ai_test_setup(std::string_view name);
DrillDistractions ai_test_distractions(std::string_view name);
combat_ai::TrainingTrial ai_test_optimizer(std::string_view name);
std::filesystem::path ai_test_checkpoint(const std::filesystem::path &user, const CombatAiOptions &options,
                                         const CombatModelId &model);
CombatModelId configure_ai_test_cell(World &, CombatSession &, const std::filesystem::path &assets,
                                            const std::filesystem::path &user, CombatAiOptions, const CombatModelId &);
void start_ai_test_cell(World &, CombatSession &, const std::filesystem::path &assets,
                        const std::filesystem::path &user, CombatAiOptions, CombatDrillOptions, const CombatModelId &);
int simulate_ai_test_cell(const std::filesystem::path &assets, const std::filesystem::path &user,
                         const std::filesystem::path &output, CombatAiOptions, CombatDrillOptions, unsigned seconds);
nlohmann::json ai_test_cell_report(const World &);
struct AiTestCellRequests {
    std::optional<Handle> focus;
    std::optional<DrillSetup> setup;
    std::optional<DrillDistractions> distractions;
    std::optional<CombatModelId> model;
};
AiTestCellRequests draw_ai_test_cell(ContentInterface &,const World &, const CombatModelLibrary &, CombatModelId model,
                                     bool &use_checkpoint, bool show_fps, bool show_target, std::string_view log_status = {},
                                     bool external=false);
} // namespace curved
