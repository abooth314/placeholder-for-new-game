#pragma once
#include "app/combat_model_id.hpp"
#include <filesystem>
#include <vector>

namespace curved {
std::filesystem::path combat_checkpoint(const std::filesystem::path &profile, const CombatModelId &model = {});
std::filesystem::path combat_test_directory(const std::filesystem::path &profile, const CombatModelId &model);
std::filesystem::path combat_model_seed(const std::filesystem::path &assets, combat_ai::WeightSet weights);
std::filesystem::path field_model_folder(const std::filesystem::path &assets);
inline constexpr auto field_model_name = "Field • Trained squad";
inline constexpr auto field_model_description =
    "Six trained classes. Archers lead moving targets, allies scout and coordinate in combat, "
    "and runners pursue objectives. Runs frozen on CPU. Choose a team in Team settings to put it in play.";

std::string combat_model_name(combat_ai::WeightSet weights);
const char *combat_model_description(combat_ai::WeightSet weights);

struct CombatModelEntry {
    CombatModelId id;
    std::string name, notes, origin;
    bool visible = true;
};

struct CheckpointFile {
    std::filesystem::path path;
    std::filesystem::file_time_type modified;
    std::uintmax_t bytes;
};

struct CombatCheckpoint {
    std::string label;
    std::filesystem::path destination;
    std::optional<CheckpointFile> saved;
};

struct ClassTrainingUpdates {
    std::string name;
    std::uint64_t updates;
};

class CombatModelLibrary {
  public:
    void use_profile(const std::filesystem::path &assets, const std::filesystem::path &profile);
    void refresh();
    bool ready() const { return !root_.empty(); }
    const std::string &error() const { return error_; }
    const std::vector<CombatModelEntry> &entries() const { return entries_; }
    const CombatModelEntry *find(const CombatModelId &id) const;
    std::vector<CombatCheckpoint> checkpoints(const CombatModelId &id) const;
    std::vector<ClassTrainingUpdates> training_updates(const CombatModelId &id, const CombatCheckpoint &checkpoint) const;
    std::vector<CheckpointFile> backups(const CombatCheckpoint &checkpoint) const;

    void edit(const CombatModelId &id, std::string name, std::string notes, bool visible);
    CombatModelId duplicate(const CombatModelId &id, const CombatCheckpoint &checkpoint, std::string_view name);
    CombatModelId import(combat_ai::WeightSet weights, const std::filesystem::path &file, std::string_view name);
    void back_up(const CombatModelId &id, const CombatCheckpoint &checkpoint);
    void restore(const CombatModelId &id, const CombatCheckpoint &checkpoint, const CheckpointFile &backup);

  private:
    CombatModelId create_copy(combat_ai::WeightSet weights, std::string_view name, std::string origin,
                              const std::filesystem::path &source, bool bundled_seed);
    std::filesystem::path assets_, profile_, root_;
    std::vector<CombatModelEntry> entries_;
    std::string error_;
};
} // namespace curved
