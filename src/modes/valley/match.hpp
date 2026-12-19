#pragma once
#include "content/matches_content.hpp"
#include "modes/policy_bridge.hpp"
#include "modes/valley/battlefield.hpp"
#include "sim/world.hpp"
#include "modes/objective_signals.hpp"

namespace curved::valley {

inline constexpr unsigned field_size = 40;
inline constexpr int initial_reinforcements = 160, tower_loss = 18, captain_loss = 24, mine_income = 2;
inline constexpr int unlimited_reinforcements = -1;
inline constexpr std::uint64_t channel_ticks = 60, wave_ticks = 270, mine_ticks = 420;
inline constexpr double flag_reach = 6.3;
inline constexpr std::array playable_roles{"core:swordsman", "core:archer",   "core:oathkeeper",
                                           "core:cleric",    "core:arcanist", "core:infiltrator"};

std::uint64_t assault_duration(SiteKind kind);

struct SiteControl {
    int owner = -1, assault = -1, channel = -1;
    Handle claimant{};
    combat_ai::Credit claim_credit{}, assault_credit{};
    std::array<combat_ai::Credit, 4> guard_clearance{};
    std::uint64_t resolves = 0, channelled = 0, income_at = 0;
    bool destroyed = false, contested = false;
    struct Guard {
        Handle body;
        std::uint64_t ready = 0;
        std::vector<h3::Vec> patrol;
        std::size_t post = 0;
        std::uint64_t patrol_at = 0;
        bool blocked_claim = false;
    };
    std::array<Guard, 4> guards{};
    int active_owner() const {
        return assault < 0 && !destroyed ? owner : -1;
    }
};

struct TeamStatus {
    int reinforcements = initial_reinforcements;
    int reinforcement_cap = initial_reinforcements;
    unsigned standing_towers = 4;
    Handle captain, general;
    std::array<Handle, 4> marshals;
};

enum class EndReason { Running, General, Reinforcements, Draw, Script };
struct Result {
    EndReason reason = EndReason::Running;
    int winner = -1;
};

struct Notice {
    std::string text;
    int team;
    std::uint64_t tick;
};

class Match {
  public:
    std::string_view site_name(std::size_t index) const {
        return index < field_.sites.size() ? match_label(world_.catalog(), "valley:rimegate", "site_" + std::to_string(index), field_.sites[index].name) : "Objective";
    }
    Match(const Catalog &catalog, const Battlefield &field, SpawnRosters rosters = {});
    void step();
    const ObjectiveSignals &objective_signals() const { return objective_signals_; }
    bool join(int team, std::string_view role);
    bool take_control(Handle body);
    bool can_control(Handle body) const;
    bool set_reinforcements(int team, int amount);
    void observe();
    bool interact();
    void cancel_interaction() {
        interacting_.reset();
    }
    std::optional<std::size_t> nearby_flag() const;
    int player_team() const {
        return player_team_;
    }
    std::string_view player_role() const;
    double countdown() const;
    double respawn_remaining() const;
    unsigned field_alive(int team) const;
    const UnitDef &general_definition(int team) const;
    const World &world() const {
        return world_;
    }
    World &world() {
        return world_;
    }
    const auto &teams() const {
        return teams_;
    }
    const auto &sites() const {
        return controls_;
    }
    const auto &notices() const {
        return notices_;
    }
    Result result() const {
        return result_;
    }
    const std::string &policy_error() const { return policy_.error(); }

  private:
    double tuning(std::string_view key, double fallback) const { return match_number(world_.catalog(), "valley:rimegate", key, fallback); }
    MatchTick tuning_ticks(std::string_view key, MatchTick fallback) const { return match_ticks(world_.catalog(), "valley:rimegate", key, fallback); }
    double tuning_table(std::string_view key, std::size_t index, double fallback) const { return match_table(world_.catalog(), "valley:rimegate", key, index, fallback); }
    struct Soldier {
        std::string base;
        Handle body;
        h3::Vec last_position;
        std::uint64_t ready = 0;
        bool cleared_start = false, reached_road = false;
    };
    Handle post_officer(const UnitDef &definition, int team, h3::Vec post, double leash);
    Handle officer(const std::string &base, int team, h3::Vec post, double leash, double health,
                   double damage);
    std::optional<std::size_t> field_slot(Handle body) const;
    void record_deaths();
    void respawn_wave();
    bool respawn(Soldier &soldier, int team, std::size_t slot);
    bool within_flag(const Actor &actor, std::size_t site) const;
    bool can_take(std::size_t site, int team) const;
    void update_sites();
    void deploy_guards(std::size_t site);
    void patrol_guards();
    void withdraw_guards(SiteControl &control);
    void update_orders();
    void update_order(int team, std::size_t slot);
    void open_gates();
    h3::Vec strategic_goal(int team, std::size_t slot) const;
    void resolve_assault(std::size_t index);
    void update_general(int team);
    bool check_result();
    bool policy_event(const MatchProgramEvent &);
    int penalty(int team, int amount, std::string_view kind, int objective = -1);
    void add_notice(std::string text, int team);
    const Battlefield &field_;
    World world_;
    ObjectiveSignals objective_signals_;
    MatchPolicyBridge policy_;
    std::vector<SiteControl> controls_;
    std::array<TeamStatus, team_count> teams_{};
    std::array<std::array<Soldier, field_size>, team_count> troops_{};
    std::deque<Notice> notices_;
    int player_team_ = -1;
    std::size_t player_slot_ = 0;
    std::optional<std::size_t> interacting_;
    std::array<Handle, team_count * field_size> combat_claimants_{};
    std::size_t combat_claimant_count_ = 0;
    Result result_;
};

} // namespace curved::valley
