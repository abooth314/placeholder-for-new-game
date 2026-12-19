#pragma once
#include "app/combat_model_library.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
class World;
struct Settings;
namespace combat_ai {
class Learner;
enum class TrainingTrial;
}

struct CombatAiOptions {
    std::optional<combat_ai::Mode> mode;
    bool cpu = false;
    bool cpu_los = false;
    std::filesystem::path checkpoint;
    std::optional<combat_ai::TrainingTrial> training_trial;
    CombatModelId checkpoint_model;
    bool ai_test_single_action = false;
    std::optional<combat_ai::AimObjective> ai_test_aim_objective;
    std::optional<combat_ai::WeightSet> ai_test_model;
    bool ai_test_fresh = false;
    std::filesystem::path field_policy;
};

std::optional<combat_ai::Mode> combat_ai_mode(std::string_view name);

class CombatSession {
  public:
    CombatSession();
    ~CombatSession();
    void configure(World &world, const std::filesystem::path &assets, const std::filesystem::path &user,
                   Settings &settings, const CombatAiOptions &options, std::size_t teams = max_factions,
                   std::optional<std::array<int, 2>> learn_teams = {});
    bool set_arena_opponent(World &world, int team, const CombatModelId &id, bool scripted);
    void checkpoint(const World &world,bool paused = false);
    bool save_now();
    void finish();
    nlohmann::json report(const World &world) const;
    static nlohmann::json mount_report(const World &world);
    std::string training_log_status() const;
    const std::string &error() const { return error_; }

  private:
    struct Model;
    std::vector<std::unique_ptr<Model>> active_, retired_;
    std::string error_;
    CombatModelId applied_default_;
    std::map<std::string, std::optional<CombatModelId>, std::less<>> applied_team_models_;
    combat_ai::Mode applied_mode_ = combat_ai::Mode::Off;
    std::map<std::string, std::optional<combat_ai::Mode>, std::less<>> applied_team_modes_;
    std::uint64_t world_epoch_ = 0;
    bool configured_ = false, finished_ = false;
};
} // namespace curved
