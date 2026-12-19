#pragma once
#include "app/arena_mode_library.hpp"
#include "world/terrain.hpp"
#include <array>
#include <optional>

namespace curved {
struct SessionDef;

class ArenaLobby {
  public:
    enum class Action { Stay, Back, Edit, Start };

    explicit ArenaLobby(ArenaModeLibrary &modes) : modes_(modes) {}
    ~ArenaLobby();
    ArenaLobby(const ArenaLobby &) = delete;
    ArenaLobby &operator=(const ArenaLobby &) = delete;

    void open(const SessionDef &entry, const std::filesystem::path &assets,
              const std::filesystem::path &profile, int seed, double curvature_radius);
    Action draw(bool editing, bool initial_focus, float scale, float body_height);

  private:
    struct Landmark {
        std::string name;
        std::array<double, 2> chart;
    };
    struct MapChoice {
        MapRecipe recipe;
        unsigned atlas = 0;
        std::vector<Landmark> landmarks;
        std::vector<std::array<double, 2>> deployments;
        std::string error;
    };
    enum class Dialog { Closed, Switch, Name };

    void select_map(std::size_t index);
    void draw_map(float scale, float preview_height);
    bool draw_mode(bool initial_focus, float scale);
    void draw_rules();
    void browse(std::string_view id);
    void ask_name();
    void draw_dialog();
    std::string issue() const;

    ArenaModeLibrary &modes_;
    std::vector<MapChoice> maps_;
    std::size_t map_index_ = 0;
    std::uint32_t seed_ = 0;
    double curvature_radius_ = 48;
    std::string map_error_;
    int team_size_limit_ = ArenaRules::max_team_size;
    std::optional<std::string> requested_mode_;
    Dialog dialog_ = Dialog::Closed;
    bool focus_name_ = false;
    std::array<char, ArenaModeLibrary::max_name + 1> name_{};
};
} // namespace curved
