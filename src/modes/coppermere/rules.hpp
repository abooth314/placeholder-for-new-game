#pragma once
#include "modes/coppermere/landform.hpp"
#include "modes/starting_area.hpp"
#include "modes/match_rules.hpp"
#include "modes/control_program.hpp"
#include <cstdint>

namespace curved::coppermere {

using Tick = std::uint64_t;
constexpr Tick seconds(unsigned value) {
    return Tick{value} * 30;
}
inline constexpr Tick preparation_time = battleground_preparation_ticks, channel_time = seconds(8), claim_time = seconds(60),
                      wave_time = seconds(30), banner_delay = seconds(3), pickup_delay = seconds(180);
inline constexpr unsigned goal_score = 2000, warning_score = 1800;
inline constexpr std::array<Tick, site_count + 1> income_interval{0,          seconds(12), seconds(9),
                                                                  seconds(6), seconds(3),  seconds(1)};
inline constexpr std::array<unsigned, site_count + 1> income_amount{0, 10, 10, 10, 10, 30};

enum class Change { None, Claimed, Assaulted, Defended, Captured };

struct Control {
    int owner = -1, attacker = -1;
    Tick capture_at = 0, banner_at = 0;
    unsigned revision = 0;
    int secured() const {
        return attacker < 0 ? owner : -1;
    }
};

struct TeamScore {
    unsigned resources = 0, bases = 0, honor = 0, reputation = 0, marks = 0;
    unsigned most_bases = 0;
};

class Rules {
  public:
    explicit Rules(bool holiday = false);
    Rules(const Catalog &catalog, bool holiday = false);
    bool can_channel(std::size_t site, int team, Tick now) const;
    Change finish_channel(std::size_t site, int team, Tick now);
    std::array<Change, site_count> advance(Tick now);
    const auto &sites() const {
        return sites_;
    }
    const auto &scores() const {
        return scores_;
    }
    bool bonus_weekend() const {
        return host_.holiday();
    }
    bool complete() const {
        return host_.end() != MatchEnd::None;
    }
    int winner() const {
        return host_.winner();
    }
    const ControlRules &content() const { return host_.definition(); }
    const ControlMatch &host() const { return host_; }
    const std::string &script_error() const { return program_.error(); }
    bool scripted() const { return program_.enabled(); }

  private:
    void project();
    ControlMatch host_;
    ControlRuleProgram program_;
    std::array<Control, site_count> sites_{};
    std::array<TeamScore, team_count> scores_{};
};

} // namespace curved::coppermere
