#pragma once
#include "modes/match_pickups.hpp"
#include "modes/policy_bridge.hpp"
#include "modes/stormglass/battlefield.hpp"
#include "modes/stormglass/rules.hpp"
#include "sim/world.hpp"

namespace curved::stormglass {

inline constexpr std::size_t roster_size = 15;
inline constexpr std::array roles{"core:swordsman", "core:archer", "core:cleric", "core:oathkeeper",
                                  "core:arcanist", "core:infiltrator"};

enum class Phase { Deployment, Preparation, Battle, Complete };
enum class FlagState { Center, Carried, Dropped, Resetting };
enum class FlagAction { None, PickUp, Cancel, Drop };
enum class Cue { Countdown, Start, Neutralized, Taken, FlagPicked, FlagDropped, FlagReturned, Delivered, Supply, Result };

struct ModeEvent {
    Cue cue;
    int team = -1;
    int site = -1;
    int points = 0;
};

struct SignalCourt {
    int owner = -1;
    double control = 0.; // Positive favors Aurora, negative favors Cinder.
    std::array<int, teams> population{};
    bool contested() const { return population[0] != 0 && population[1] != 0; }
};

struct Flag {
    FlagState state = FlagState::Center;
    h3::Vec point{};
    Handle carrier{};
    int team = -1;
    Tick ready_at = 0, pickup_at = 0;
};

struct FlagChannel {
    Handle actor;
    h3::Vec start;
    Tick began, finishes, damage_stamp;
};

struct MatchStats {
    unsigned resource_ticks = 0, captures = 0, neutralizations = 0;
    unsigned channels = 0, interrupts = 0, takes = 0, drops = 0, returns = 0, deliveries = 0;
    unsigned respawns = 0, yard_respawns = 0, void_deaths = 0, pickups = 0;
    std::array<int, teams> departed{}, visits_to_flag{};
    std::array<int, landmarks.size()> visitors{};
};

class Match {
  public:
    std::string_view site_name(std::size_t index) const {
        return index < landmarks.size() ? match_label(world_.catalog(), "stormglass:reach", "site_" + std::to_string(index), landmarks[index].name) : "Objective";
    }
    Match(const Catalog &catalog, const Battlefield &field, Rules rules = {}, SpawnRosters rosters = {});
    bool join(int team, std::size_t role);
    bool possess(Handle actor);
    void watch();
    void step();
    bool interact(Handle actor);
    FlagAction flag_action(Handle actor) const;

    World &world() { return world_; }
    const World &world() const { return world_; }
    const Rules &rules() const { return rules_; }
    Phase phase() const { return phase_; }
    int winner() const { return winner_; }
    const std::string &policy_error() const { return policy_.error(); }
    int player_team() const { return player_team_; }
    Tick now() const { return world_.stats().ticks; }
    double countdown() const;
    double respawn_remaining() const;
    std::optional<h3::Vec> waiting_at() const;
    const Flag &flag() const { return flag_; }
    const auto &channel() const { return channel_; }
    const auto &courts() const { return courts_; }
    const auto &scores() const { return scores_; }
    const auto &stats() const { return stats_; }
    const auto &events() const { return events_; }
    Handle fighter(int team, std::size_t index) const;
    int owned(int team) const;
    int respawn_site(int team, h3::Vec from) const;
    bool supply_available(std::size_t index) const;

  private:
    struct Fighter {
        Handle body;
        std::size_t role;
        h3::Vec last{};
        bool away = false, launched = false;
        std::array<bool, landmarks.size()> visited{};
        bool reached_flag = false;
    };

    bool deploy(int team, std::size_t index, bool wave);
    void prepare();
    void open();
    void record_positions();
    void count_control();
    void update_flag();
    void cancel_channel();
    void drop_flag(h3::Vec point);
    void reset_flag(bool notify);
    void update_supplies();
    void update_lightning();
    void order_bots();
    void score(int team, int points, std::string_view kind = "resource");
    void check_result();
    bool policy_event(const MatchProgramEvent &);
    void commit_result(int);
    void show(std::size_t prop, bool enabled);
    void color(std::size_t prop, int team);
    bool foot_near(const Actor &actor, h3::Vec point, double radius) const;
    int closest_owned(int team, h3::Vec from) const;
    const Fighter *find(Handle actor) const;

    const Battlefield &field_;
    const Rules rules_;
    World world_;
    MatchPickups pickup_effects_;
    MatchPolicyBridge policy_;
    std::array<std::array<Fighter, roster_size>, teams> rosters_{};
    std::array<SignalCourt, landmarks.size()> courts_{};
    std::array<int, teams> scores_{};
    std::array<Tick, caches.size()> supply_ready_{};
    std::vector<ModeEvent> events_;
    struct Lightning { Handle prop; Tick offset; bool enabled=false; };
    std::vector<Lightning> lightning_;
    Phase phase_ = Phase::Deployment;
    Flag flag_;
    std::optional<FlagChannel> channel_;
    h3::Vec flag_footing_{};
    Tick start_at_ = 0, score_at_ = 0, wave_at_ = 0;
    int player_team_ = -1, winner_ = -1;
    std::size_t player_slot_ = 0;
    MatchStats stats_;
};

} // namespace curved::stormglass
