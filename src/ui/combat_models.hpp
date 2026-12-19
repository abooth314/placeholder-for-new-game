#pragma once
#include "app/combat_model_library.hpp"
#include <array>
#include <memory>

struct SDL_Window;

namespace curved {
bool draw_combat_model_picker(CombatModelId &model, const CombatModelLibrary &library, const char *label = "Bot model");
bool draw_team_combat_model_picker(std::optional<CombatModelId> &model, const CombatModelId &default_model,
                                   const CombatModelLibrary &library);

class CombatModelPanel {
  public:
    void open(CombatModelLibrary &library, const CombatModelId &selected);
    bool draw(CombatModelLibrary &library, CombatModelId &active, SDL_Window *window, float height);

  private:
    enum class Action { Edit, Copy, Import, Restore, CopyBackup };
    struct ModelView {
        CombatModelId id;
        std::vector<CombatCheckpoint> checkpoints;
        std::string latest;
    };
    struct FileDialog;

    void refresh(CombatModelLibrary &library);
    void select_checkpoint(const CombatModelLibrary &library);
    void load_backups(const CombatModelLibrary &library);
    const ModelView *view() const;
    void start_dialog(Action action, std::string_view name);
    void draw_dialog(CombatModelLibrary &library, const CombatModelEntry &item, SDL_Window *window);
    void browse(SDL_Window *window);

    CombatModelId selected_;
    std::vector<ModelView> models_;
    std::vector<CheckpointFile> backups_;
    std::vector<ClassTrainingUpdates> training_updates_;
    std::size_t checkpoint_ = 0, backup_ = 0;
    int visibility_filter_ = 0;
    Action action_ = Action::Edit;
    combat_ai::WeightSet import_family_ = combat_ai::WeightSet::Standard;
    std::array<char, 96> search_{};
    std::array<char, 97> name_{};
    std::array<char, 2049> notes_{};
    std::array<char, 4096> file_{};
    std::shared_ptr<FileDialog> dialog_;
    std::string status_, dialog_error_;
    bool failed_ = false, dialog_requested_ = false, reveal_selection_ = false;
};
} // namespace curved
