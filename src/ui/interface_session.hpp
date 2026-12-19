#pragma once
#include "ui/game_menu.hpp"
#include "core/spawn_roster.hpp"
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace curved {
class World;
struct SessionContent {
    struct Site { std::string id,label; bool allowed = true; };
    struct Parameter {
        std::string id,label;
        double value=0,minimum=0,maximum=1;
        bool boolean=false,whole=true;
    };
    const World *world = nullptr;
    std::vector<std::string> roles;
    bool role_restricted=false;
    std::size_t role = 0, team_count = 0;
    int team = -1;
    std::function<void(std::size_t)> select_role;
    std::function<void(int)> select_team;
    std::function<void(int)> join;
    std::function<bool(int)> can_join;
    std::vector<Site> sites;
    std::string site;
    std::function<void(std::string_view)> select_site;
    std::function<void(bool,bool,std::optional<SpawnPauses>)> changed;
    std::vector<Parameter> parameters;
    std::function<void(std::string_view,double)> set_parameter;
    std::string message,character_note;
};
SessionContent session_content(const World &,std::span<const char *const>,std::size_t,std::size_t,
    std::function<void(std::size_t)>,std::function<void(int)>);
SessionMenuRequests draw_content_session_menu(GameMenuNavigation &,const SessionMenuOptions &,Settings &,Input &,AppRuntime &,const SessionContent &);
} // namespace curved
