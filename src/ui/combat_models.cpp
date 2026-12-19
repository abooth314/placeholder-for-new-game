#include "ui/combat_models.hpp"
#include "ai/combat_models.hpp"
#include "app/window_thread.hpp"
#include "core/path.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cfloat>
#include <ctime>
#include <imgui.h>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace curved {
namespace {
namespace fs = std::filesystem;
constexpr ImVec4 accent{.63f, .79f, .94f, 1.f}, error_color{1.f, .62f, .53f, 1.f};

std::string local_time(fs::file_time_type modified) {
    const auto wall = fs::file_time_type::clock::to_sys(modified);
    const auto precision = std::chrono::time_point_cast<std::chrono::system_clock::duration>(wall);
    const auto timestamp = std::chrono::system_clock::to_time_t(precision);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local, &timestamp) != 0)
        return {};
#else
    if (!localtime_r(&timestamp, &local))
        return {};
#endif
    char time[32]{};
    std::strftime(time, sizeof(time), "%Y-%m-%d %H:%M:%S", &local);
    return time;
}

template <std::size_t N> void set_text(std::array<char, N> &buffer, std::string_view text) {
    const auto size = std::min(text.size(), N - 1);
    std::copy_n(text.begin(), size, buffer.begin());
    buffer[size] = '\0';
}

void help(const char *text) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", text);
}

void wrap(std::string_view text) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
}

bool matches(std::string_view text, std::string_view search) {
    return search.empty() || !std::ranges::search(text, search, [](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    }).empty();
}

fs::path input_path(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    value = value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        value = value.substr(1, value.size() - 2);
    return fs::path(std::u8string(reinterpret_cast<const char8_t *>(value.data()), value.size()));
}
} // namespace

static bool model_picker(CombatModelId &model, const CombatModelLibrary &library, bool *inherit = nullptr) {
    const auto *entry = library.find(model);
    const auto default_name = combat_model_name(model.weights);
    auto preview = entry ? entry->name : !model.copy.empty() ? "Model copy unavailable" : default_name;
    const auto full_name = preview;
    if (inherit && *inherit)
        preview = "Default";
    const float preview_width = ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - 2 * ImGui::GetStyle().FramePadding.x;
    if (model.copy.empty() && preview == default_name && ImGui::CalcTextSize(preview.c_str()).x > preview_width)
        preview = combat_ai::combat_model(model.weights).name;
    ImGui::SetNextItemWidth(-1);
    const auto popup_width = std::min(ImGui::GetFontSize() * 40.f, ImGui::GetIO().DisplaySize.x - 20.f);
    ImGui::SetNextWindowSizeConstraints({std::max(1.f, popup_width), 0.f}, {FLT_MAX, FLT_MAX});
    const bool open = ImGui::BeginCombo("##combat-weights", preview.c_str());
    const auto wrap_width = std::min(ImGui::GetFontSize() * 30.f, ImGui::GetIO().DisplaySize.x * .75f);
    if (inherit && ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(wrap_width);
        ImGui::Text("%s%s", *inherit ? "Default: " : "", full_name.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (!open)
        return false;
    bool changed = false, any = false;
    if (inherit) {
        if (ImGui::Selectable("Use default model", *inherit) && !*inherit) {
            *inherit = true;
            changed = true;
        }
        ImGui::Separator();
    }
    for (const auto &choice : library.entries()) {
        if (!choice.visible)
            continue;
        any = true;
        const auto label = choice.name + "###" + (choice.id.field?"field":std::string(combat_ai::weight_set_name(choice.id.weights))) + choice.id.copy;
        const bool selected = choice.id == model && (!inherit || !*inherit);
        if (ImGui::Selectable(label.c_str(), selected) && !selected) {
            model = choice.id;
            if (inherit)
                *inherit = false;
            changed = true;
        }
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(wrap_width);
            ImGui::TextUnformatted(choice.id.field?field_model_description:combat_model_description(choice.id.weights));
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
        if (selected)
            ImGui::SetItemDefaultFocus();
    }
    if (!any)
        ImGui::TextDisabled("Show models from the title screen.");
    ImGui::EndCombo();
    return changed;
}

bool draw_combat_model_picker(CombatModelId &model, const CombatModelLibrary &library, const char *label) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    help("Manage models and picker visibility in Bot models on the title screen.");
    return model_picker(model, library);
}

bool draw_team_combat_model_picker(std::optional<CombatModelId> &model, const CombatModelId &default_model,
                                   const CombatModelLibrary &library) {
    bool inherit = !model;
    auto selected = model.value_or(default_model);
    if (!model_picker(selected, library, &inherit))
        return false;
    model = inherit ? std::optional<CombatModelId>{} : std::optional<CombatModelId>{std::move(selected)};
    return true;
}

struct CombatModelPanel::FileDialog {
    std::mutex mutex;
    bool done = false;
    std::string path, error;

    static void SDLCALL receive(void *data, const char *const *files, int) {
        const std::unique_ptr<std::shared_ptr<FileDialog>> reference(static_cast<std::shared_ptr<FileDialog> *>(data));
        auto &result = **reference;
        const std::lock_guard guard(result.mutex);
        if (!files)
            result.error = SDL_GetError();
        else if (*files)
            result.path = *files;
        result.done = true;
    }
};

void CombatModelPanel::browse(SDL_Window *window) {
    dialog_ = std::make_shared<FileDialog>();
    post_window_command([result = dialog_, window] {
        static constexpr SDL_DialogFileFilter filters[]{{"Combat checkpoints", "bin"}, {"All files", "*"}};
        SDL_ShowOpenFileDialog(FileDialog::receive, new std::shared_ptr<FileDialog>(result), window,
                               filters, static_cast<int>(std::size(filters)), nullptr, false);
    });
}

const CombatModelPanel::ModelView *CombatModelPanel::view() const {
    const auto item = std::ranges::find(models_, selected_, &ModelView::id);
    return item == models_.end() ? nullptr : &*item;
}

void CombatModelPanel::load_backups(const CombatModelLibrary &library) {
    backups_.clear();
    backup_ = 0;
    if (const auto *item = view(); item && checkpoint_ < item->checkpoints.size()) {
        try {
            backups_ = library.backups(item->checkpoints[checkpoint_]);
        } catch (const std::exception &e) {
            status_ = e.what();
            failed_ = true;
        }
    }
}

void CombatModelPanel::select_checkpoint(const CombatModelLibrary &library) {
    load_backups(library);
    training_updates_.clear();
    if (const auto *item = view(); item && checkpoint_ < item->checkpoints.size()) {
        try {
            training_updates_ = library.training_updates(selected_, item->checkpoints[checkpoint_]);
        } catch (const std::exception &e) {
            status_ = e.what();
            failed_ = true;
        }
    }
}

void CombatModelPanel::refresh(CombatModelLibrary &library) {
    models_.clear();
    if (!library.ready())
        return;
    for (const auto &entry : library.entries()) {
        ModelView item{.id = entry.id};
        try {
            item.checkpoints = library.checkpoints(entry.id);
            std::optional<fs::file_time_type> latest;
            for (const auto &checkpoint : item.checkpoints)
                if (checkpoint.saved && (!latest || checkpoint.saved->modified > *latest))
                    latest = checkpoint.saved->modified;
            item.latest = entry.id.field ? "Included in this build" : latest ? local_time(*latest) : "No saved checkpoint";
        } catch (const std::exception &e) {
            item.latest = "Checkpoint unavailable";
            status_ = e.what();
            failed_ = true;
        }
        models_.push_back(std::move(item));
    }
    if (const auto *item = view(); !item || checkpoint_ >= item->checkpoints.size())
        checkpoint_ = 0;
    select_checkpoint(library);
}

void CombatModelPanel::open(CombatModelLibrary &library, const CombatModelId &selected) {
    library.refresh();
    selected_ = library.find(selected) ? selected : CombatModelId{};
    checkpoint_ = 0;
    reveal_selection_ = true;
    status_.clear();
    failed_ = false;
    refresh(library);
}

void CombatModelPanel::start_dialog(Action action, std::string_view name) {
    action_ = action;
    set_text(name_, name);
    dialog_error_.clear();
    dialog_.reset();
    dialog_requested_ = true;
}

void CombatModelPanel::draw_dialog(CombatModelLibrary &library, const CombatModelEntry &item, SDL_Window *window) {
    if (std::exchange(dialog_requested_, false))
        ImGui::OpenPopup("Bot model action");
    const auto *model = view();
    const auto *checkpoint = model && checkpoint_ < model->checkpoints.size() ? &model->checkpoints[checkpoint_] : nullptr;
    const auto *backup = backup_ < backups_.size() ? &backups_[backup_] : nullptr;
    ImGui::SetNextWindowSize({std::min(ImGui::GetFontSize() * 33.f, ImGui::GetIO().DisplaySize.x - 48.f), 0}, ImGuiCond_Always);
    if (!ImGui::BeginPopupModal("Bot model action", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings |
                                ImGuiWindowFlags_AlwaysAutoResize))
        return;

    const bool importing = action_ == Action::Import;
    const bool restoring = action_ == Action::Restore;
    const bool editing = action_ == Action::Edit;
    ImGui::TextColored(accent, "%s", editing ? "Edit model details" : importing ? "Import checkpoint" :
                       restoring ? "Restore backup" : action_ == Action::CopyBackup ? "Copy backup as model" : "Copy as model");
    ImGui::Separator();
    if (restoring && checkpoint && backup) {
        wrap("Restore the " + local_time(backup->modified) + " backup to " + item.name + " / " + checkpoint->label + "?");
        if (checkpoint->saved)
            wrap("The current checkpoint will be backed up first.");
    } else if (!restoring) {
        ImGui::TextUnformatted("Model name");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##model-name", name_.data(), name_.size());
    }
    if (editing) {
        ImGui::TextUnformatted("Notes");
        ImGui::InputTextMultiline("##model-notes", notes_.data(), notes_.size(), {-1, ImGui::GetTextLineHeight() * 5.f});
    }
    if (importing) {
        if (dialog_) {
            bool done;
            {
                const std::lock_guard guard(dialog_->mutex);
                done = dialog_->done;
                if (!dialog_->error.empty())
                    dialog_error_ = dialog_->error;
                if (!dialog_->path.empty()) {
                    if (dialog_->path.size() < file_.size())
                        set_text(file_, dialog_->path);
                    else
                        dialog_error_ = "The selected path is too long.";
                }
            }
            if (done)
                dialog_.reset();
        }
        ImGui::TextUnformatted("Model family");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##import-family", combat_model_name(import_family_).c_str())) {
            for (unsigned i = 0; i < combat_ai::combat_models.size(); ++i) {
                const auto family = static_cast<combat_ai::WeightSet>(i);
                if (ImGui::Selectable(combat_model_name(family).c_str(), family == import_family_))
                    import_family_ = family;
            }
            ImGui::EndCombo();
        }
        ImGui::TextUnformatted("Checkpoint file");
        const auto browse_width = ImGui::CalcTextSize("Browse").x + 2 * ImGui::GetStyle().FramePadding.x;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - browse_width - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputTextWithHint("##model-file", "Paste a .bin path", file_.data(), file_.size());
        ImGui::SameLine();
        ImGui::BeginDisabled(static_cast<bool>(dialog_));
        if (ImGui::Button("Browse"))
            browse(window);
        ImGui::EndDisabled();
        wrap("Choose the family that produced the weights. Compact Standard and Grokfast share a file format.");
    }
    if (!dialog_error_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, error_color);
        wrap(dialog_error_);
        ImGui::PopStyleColor();
    }
    ImGui::BeginDisabled(static_cast<bool>(dialog_) || (restoring ? !checkpoint || !backup : name_[0] == '\0') ||
                         (importing && file_[0] == '\0') || (action_ == Action::CopyBackup && !backup));
    if (ImGui::Button(editing ? "Save details" : restoring ? "Restore checkpoint" : importing ? "Import model" : "Create model")) {
        try {
            if (editing) {
                library.edit(item.id, name_.data(), notes_.data(), item.visible);
                status_ = "Model details saved.";
            } else if (restoring) {
                library.restore(item.id, *checkpoint, *backup);
                status_ = "Checkpoint restored.";
            } else {
                if (importing)
                    selected_ = library.import(import_family_, input_path(file_.data()), name_.data());
                else if (action_ == Action::CopyBackup && backup)
                    selected_ = library.import(item.id.weights, backup->path, name_.data());
                else if (checkpoint)
                    selected_ = library.duplicate(item.id, *checkpoint, name_.data());
                else
                    throw std::runtime_error("Choose a checkpoint to copy.");
                search_.fill(0);
                visibility_filter_ = 0;
                checkpoint_ = 0;
                reveal_selection_ = true;
                status_ = importing ? "Model imported." : "Model copy created.";
            }
            failed_ = false;
            refresh(library);
            ImGui::CloseCurrentPopup();
        } catch (const std::exception &e) {
            dialog_error_ = e.what();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        dialog_.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

bool CombatModelPanel::draw(CombatModelLibrary &library, CombatModelId &active, SDL_Window *window, float height) {
    const float font = ImGui::GetFontSize();
    bool changed = false;
    if (ImGui::Button("Import checkpoint")) {
        import_family_ = selected_.weights;
        file_.fill(0);
        start_dialog(Action::Import, {});
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) {
        library.refresh();
        status_.clear();
        failed_ = false;
        refresh(library);
    }
    const auto &status = status_.empty() ? library.error() : status_;
    if (!status.empty()) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, failed_ || status_.empty() ? error_color : accent);
        wrap(status);
        ImGui::PopStyleColor();
    }
    const float columns = std::max(font * 5.f, height - ImGui::GetFrameHeightWithSpacing());
    const float list_width = std::min(font * 21.f, ImGui::GetContentRegionAvail().x * .37f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {font, font * .85f});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {font * .6f, font * .42f});
    ImGui::BeginChild("Model list", {list_width, columns}, ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##model-search", "Find a model", search_.data(), search_.size());
    ImGui::SetNextItemWidth(-1);
    ImGui::Combo("##model-visibility", &visibility_filter_, "All models\0Visible in pickers\0Hidden from pickers\0");
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {font * .6f, font * .24f});
    ImGui::BeginChild("Model results", {0, 0}, ImGuiChildFlags_NavFlattened);
    bool shown = false;
    for (const auto &entry : library.entries()) {
        if ((visibility_filter_ == 1 && !entry.visible) || (visibility_filter_ == 2 && entry.visible) ||
            (!matches(entry.name, search_.data()) && !matches(combat_model_description(entry.id.weights), search_.data()) &&
             !matches(entry.notes, search_.data())))
            continue;
        shown = true;
        const auto label = entry.name + "###" + (entry.id.field?"field":std::string(combat_ai::weight_set_name(entry.id.weights))) + entry.id.copy;
        if (ImGui::Selectable(label.c_str(), entry.id == selected_)) {
            selected_ = entry.id;
            checkpoint_ = 0;
            select_checkpoint(library);
        }
        if (reveal_selection_ && entry.id == selected_) {
            if (!ImGui::IsItemVisible())
                ImGui::SetScrollHereY(.5f);
            reveal_selection_ = false;
        }
        help(entry.name.c_str());
        const auto model = std::ranges::find(models_, entry.id, &ModelView::id);
        ImGui::TextDisabled("%s%s%s", model == models_.end() ? "" : model->latest.c_str(),
                            entry.id == active ? "  /  Selected" : "", entry.visible ? "" : "  /  Hidden");
    }
    if (!shown)
        ImGui::TextDisabled("No matching models.");
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::SameLine();

    const auto *entry = library.find(selected_);
    const auto item = entry ? *entry : CombatModelEntry{};
    ImGui::BeginChild("Model details", {0, columns}, ImGuiChildFlags_Borders);
    if (entry && item.id.field) {
        wrap(item.name);
        wrap(field_model_description);
        ImGui::Spacing();
        ImGui::BeginDisabled(active==item.id);
        if(ImGui::Button(active==item.id?"Selected for play":"Use in game")) {
            active=item.id;
            changed=true;
        }
        ImGui::EndDisabled();
    } else if (entry) {
        const auto &spec = combat_ai::combat_model(item.id.weights);
        const auto layout = combat_ai::network_layout(spec.size);
        ImGui::PushStyleColor(ImGuiCol_Text, accent);
        wrap(item.name);
        ImGui::PopStyleColor();
        const auto family = combat_model_name(item.id.weights);
        if (item.name != family)
            ImGui::TextDisabled("%s", family.c_str());
        wrap(combat_model_description(item.id.weights));
        ImGui::Spacing();
        if(spec.autonomous()) {
            ImGui::TextUnformatted("640 complex recurrent cells (384 fast + 256 slow)");
            ImGui::TextUnformatted("6,347,520 core complex coefficients per decision");
            ImGui::TextUnformatted("Four learned object reads; 16 + 32 decision replay");
        } else ImGui::Text("%u %srecurrent cells (%u / %u / %u)", layout.memory_width, layout.full_complex ? "complex " : "",
                          layout.width, layout.extra_width, layout.extra_width);
        if (spec.shared)
            ImGui::Text("%u shared weights + %u per class", spec.shared_parameters() / layout.components(),
                        spec.private_parameters() / layout.components());
        else
            ImGui::Text("%u weights per class", spec.parameters_per_class());
        ImGui::Text("%s  /  %s", spec.autonomous() ? "Stochastic recurrent actor-critic" : spec.grokfast ? "Grokfast replay" : "Standard replay",
                    spec.gpu_required() ? "DirectCompute" : spec.gpu_supported() ? "DirectCompute or CPU" : "CPU");
        help(spec.autonomous() ? "Learns from actual sampled controls and combat or objective outcomes. Delayed goal credit retains the original command and recurrent state. No native aim target is used." :
             "Battle replay uses combat and objective rewards. The AI Test Cell can also reward aim alignment and practice hits.");
        if (!item.origin.empty())
            wrap("Source  " + item.origin);
        if (!item.notes.empty())
            wrap(item.notes);

        ImGui::Spacing();
        ImGui::BeginDisabled(active == item.id);
        if (ImGui::Button(active == item.id ? "Selected for play" : "Use in game")) {
            active = item.id;
            changed = true;
        }
        ImGui::EndDisabled();
        help("Selects the default checkpoint for Learn and Frozen teams and for the AI Test Cell.");
        ImGui::SameLine();
        if (ImGui::Button("Edit name and notes")) {
            set_text(notes_, item.notes);
            start_dialog(Action::Edit, item.name);
        }
        bool visible = item.visible;
        if (ImGui::Checkbox("Show in model pickers", &visible)) {
            try {
                library.edit(item.id, item.name, item.notes, visible);
                status_ = visible ? "Model shown in pickers." : "Model hidden from pickers.";
                failed_ = false;
            } catch (const std::exception &e) {
                status_ = e.what();
                failed_ = true;
            }
        }

        ImGui::Spacing();
        ImGui::SeparatorText("Checkpoints");
        if (const auto *model = view(); model && !model->checkpoints.empty()) {
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##checkpoint", model->checkpoints[checkpoint_].label.c_str())) {
                for (std::size_t i = 0; i < model->checkpoints.size(); ++i)
                    if (ImGui::Selectable(model->checkpoints[i].label.c_str(), i == checkpoint_)) {
                        checkpoint_ = i;
                        select_checkpoint(library);
                    }
                ImGui::EndCombo();
            }
            const auto &checkpoint = model->checkpoints[checkpoint_];
            if (checkpoint.saved)
                ImGui::Text("Last saved  %s   /   %.2f MiB", local_time(checkpoint.saved->modified).c_str(),
                            checkpoint.saved->bytes / 1048576.);
            else if (!item.id.copy.empty())
                ImGui::TextDisabled("Checkpoint missing");
            else
                ImGui::TextDisabled("%s", spec.compact() || spec.gpu_required() ? "Starts from seeded random weights"
                                                                                 : "Starts from bundled weights");

            if (!training_updates_.empty() &&
                ImGui::TreeNodeEx("Training updates by class", ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::BeginTable("Training updates", 2, ImGuiTableFlags_RowBg)) {
                    ImGui::TableSetupColumn("Class");
                    ImGui::TableSetupColumn("Updates", ImGuiTableColumnFlags_WidthFixed);
                    ImGui::TableHeadersRow();
                    for (const auto &role : training_updates_) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(role.name.c_str());
                        ImGui::TableNextColumn();
                        ImGui::Text("%llu", static_cast<unsigned long long>(role.updates));
                    }
                    ImGui::EndTable();
                }
                ImGui::TreePop();
            }

            ImGui::BeginDisabled(!checkpoint.saved);
            if (ImGui::Button("Make backup")) {
                try {
                    library.back_up(item.id, checkpoint);
                    load_backups(library);
                    status_ = "Checkpoint backed up.";
                    failed_ = false;
                } catch (const std::exception &e) {
                    status_ = e.what();
                    failed_ = true;
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!checkpoint.saved && !item.id.copy.empty());
            if (ImGui::Button("Copy as model"))
                start_dialog(Action::Copy, item.name + " copy");
            ImGui::EndDisabled();
            help("Create an independent model for both battles and practice from these weights.");
            ImGui::SameLine();
            const auto file = utf8_path(checkpoint.saved ? checkpoint.saved->path : checkpoint.destination);
            if (ImGui::Button("Copy path")) {
                ImGui::SetClipboardText(file.c_str());
                status_ = "Checkpoint path copied.";
                failed_ = false;
            }
            help(file.c_str());
            ImGui::Spacing();

            if (backups_.empty()) {
                ImGui::TextDisabled("No backups for this checkpoint.");
            } else {
                ImGui::Text("Backups (%zu)", backups_.size());
                ImGui::SetNextItemWidth(-1);
                if (ImGui::BeginCombo("##backup", local_time(backups_[backup_].modified).c_str())) {
                    for (std::size_t i = 0; i < backups_.size(); ++i) {
                        ImGui::PushID(static_cast<int>(i));
                        if (ImGui::Selectable(local_time(backups_[i].modified).c_str(), i == backup_))
                            backup_ = i;
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                if (ImGui::Button("Restore backup"))
                    start_dialog(Action::Restore, {});
                ImGui::SameLine();
                if (ImGui::Button("Copy backup as model"))
                    start_dialog(Action::CopyBackup, item.name + " backup");
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    draw_dialog(library, item, window);
    return changed;
}
} // namespace curved
