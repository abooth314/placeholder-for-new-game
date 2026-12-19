#pragma once
#include "modes/arena/rules.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace curved {
struct ArenaMode {
    std::string id, name, description;
    ArenaRules rules;
    bool operator==(const ArenaMode &) const = default;
};

inline constexpr std::string_view arena_skirmish_preset = "skirmish", arena_elimination_preset = "elimination";
inline constexpr std::string_view arena_domination_preset = "domination";

class ArenaModeLibrary {
  public:
    static constexpr std::size_t max_name = 48, max_description = 400, max_custom_modes = 32;

    ArenaModeLibrary(const std::filesystem::path &profile, ArenaRules legacy_elimination,
                     const std::filesystem::path &assets = {});
    const std::vector<ArenaMode> &entries() const { return entries_; }
    const ArenaMode *find(std::string_view id) const;
    const ArenaMode &draft() const { return draft_; }
    const std::string &selected_map() const { return selected_map_; }
    void select_map(std::string_view id) { selected_map_ = id; }
    ArenaRules &edit_rules() { return draft_.rules; }
    void set_description(std::string description) { draft_.description = std::move(description); }
    bool dirty() const;
    const std::string &error() const { return error_; }

    // Selection restores the saved preset. The caller resolves a dirty draft first.
    void select(std::string_view id);
    bool save();
    bool save_as(std::string_view name);
    bool remember();

  private:
    bool write(const std::vector<ArenaMode> &entries, const ArenaMode &draft);

    std::filesystem::path path_;
    std::vector<ArenaMode> defaults_, entries_;
    ArenaMode draft_, remembered_;
    std::string selected_map_{arena_session_id}, remembered_map_{arena_session_id};
    std::string load_error_, error_;
};
} // namespace curved
