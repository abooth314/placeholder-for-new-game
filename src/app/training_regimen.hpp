#pragma once
#include "app/combat_model_id.hpp"
#include "app/training_episode.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <nlohmann/json.hpp>

namespace curved {
class World;
struct TrainingRegimenPlan {
    TrainingEpisodeSpec episode;
    std::uint64_t cursor = 0, cycle = 0;
    unsigned duration_seconds = 0;
    bool held_out = false;
    bool fixed_benchmark = false;
};
// Pure deterministic schedule used by production and its focused regression.
// Held-out seeds have bit 31 set; training seeds never have that bit set.
TrainingRegimenPlan training_regimen_plan(std::uint64_t cursor, bool saltwake);
// Consulted only after completing an exercise; the time limit never interrupts one.
bool training_regimen_checkpoint_due(std::uint64_t completed_since_save, double wall_seconds_since_save);
struct TrainingRegimenPace { unsigned difficulty = 0; std::string reason; };
TrainingRegimenPace training_regimen_pace(const TrainingRegimenPlan &, const nlohmann::json &evidence);
void record_training_regimen_evidence(nlohmann::json &evidence, const TrainingRegimenPlan &,
                                      const nlohmann::json &metrics, bool verification_only = false);
struct TrainingRegimenOptions {
    bool guided = false, test_cell = false, demonstrations = true;
    std::optional<TrainingLesson> diagnostic_lesson;
};

class TrainingRegimen {
  public:
    TrainingRegimen(const std::filesystem::path &assets, const std::filesystem::path &profile,
                    CombatModelId model, unsigned tick_cap = 0, TrainingRegimenOptions options = {});
    ~TrainingRegimen();
    TrainingRegimen(const TrainingRegimen &) = delete;
    TrainingRegimen &operator=(const TrainingRegimen &) = delete;
    void step();
    void save();
    void observe_playback(bool paused);
    World &world();
    nlohmann::json status() const;
    // Runtime releases renderer resources that borrow the current World here.
    // Destruction is handled by the runtime before destroying this runner.
    std::function<void()> before_episode_change;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved
