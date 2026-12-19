#pragma once
#include "modes/match_program.hpp"
#include "modes/match_rules.hpp"
#include "sim/entities.hpp"
#include "sim/autonomous_objectives.hpp"
#include "world/objects.hpp"
#include <optional>

namespace curved {
class World;
class Terrain;
std::optional<std::vector<PropPlacement>> pack_match_props(const Catalog &, const Terrain &,
                                                           std::string_view rules);
struct MatchHudObjective {
    std::string_view id, label;
    h3::Vec point{};
    int owner = -1, attacker = -1;
    unsigned revision = 0;
    double progress = 0;
    MatchObjectiveKind kind = MatchObjectiveKind::Control;
    Handle carrier{};
};
struct MatchHudView {
    std::string_view title, score_label, result;
    std::vector<unsigned> scores;
    std::vector<MatchHudObjective> objectives;
    unsigned cap = 0;
    MatchTick remaining = 0;
    bool complete = false, preparing = false;
    int winner = -1;
};
// Pack-owned objective composition over validated World capabilities. Geometry
// and actor outcomes remain native; no Lua table owns a live actor or surface.
class PackMatchSession {
  public:
    struct Notification {
        std::string kind;
        int team, objective;
        h3::Vec point;
        unsigned amount;
    };
    PackMatchSession(World &, const MatchDefinition &);
    ~PackMatchSession();
    void advance(); // Call exactly once after each committed World::step.
    bool interact(Handle actor);
    bool request_channel(Handle actor, std::size_t objective);
    bool bind_objective(std::size_t objective, Handle object);
    bool route_switch(std::size_t objective, Handle actor, bool reverse);
    MatchHudView view() const;
    bool complete() const {
        return control_.end() != MatchEnd::None;
    }
    const std::string &script_error() const {
        return script_error_;
    }
    std::uint64_t event_sequence() const {
        return event_sequence_;
    }
    const MatchDefinition &definition() const {
        return definition_;
    }
    std::span<const Notification> notifications() const {
        return notifications_;
    }

  private:
    enum class FlagPhase { Home, Carried, Dropped, Resetting };
    struct Objective {
        h3::Vec point{};
        int owner = -1;
        unsigned revision = 0;
        std::size_t control = ~std::size_t{}, leg = 1;
        Handle object{}, carrier{}, last_dropper{};
        combat_ai::Credit carrier_credit{};
        FlagPhase flag = FlagPhase::Home;
        MatchTick ready_at = 0, pickup_at = 0;
        bool reverse = false, destroyed = false;
    };
    struct Channel {
        Handle actor;
        std::size_t objective;
        h3::Vec origin;
        MatchTick due;
        unsigned revision;
        std::uint64_t damage_stamp;
        bool resume_ai = false;
        combat_ai::Credit credit{};
    };
    bool eligible(Handle actor, std::size_t objective) const;
    bool interact(Handle actor, std::optional<std::size_t> selected);
    void observe_objectives(Handle pilot, std::vector<AutonomousObject> &objects) const;
    bool use_objective(Handle actor, std::uint64_t id);
    AutonomousMatchContext match_context(Handle pilot) const;
    bool near(Handle actor, h3::Vec point, const MatchObjectiveDef &) const;
    void channels();
    void flags();
    void carts();
    void present_objectives();
    void deaths_and_respawns();
    void bot_orders();
    void event(std::string_view kind, int team = -1, int objective = -1, unsigned amount = 0,
               std::string_view key = {});
    void synchronize();
    World &world_;
    const MatchDefinition &definition_;
    ControlMatch control_;
    std::unique_ptr<MatchProgram> program_;
    MatchProgramState state_;
    std::vector<Objective> objectives_;
    std::vector<Channel> channels_;
    std::vector<Notification> notifications_;
    struct Life {
        Handle actor;
        int team;
        std::string base;
        bool player = false;
    };
    std::vector<Life> lives_, pending_;
    std::vector<std::array<int, 2>> kills_;
    MatchTick last_tick_ = ~MatchTick{}, start_at_ = 0, wave_at_ = 0, orders_at_ = 0;
    bool started_ = false;
    std::string script_error_, result_;
    std::uint64_t event_sequence_ = 0;
};
} // namespace curved
