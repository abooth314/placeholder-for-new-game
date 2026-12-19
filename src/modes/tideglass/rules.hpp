#pragma once
#include "modes/tideglass/landform.hpp"
#include "sim/limits.hpp"
#include "modes/match_rules.hpp"
#include "modes/control_program.hpp"
#include <cstdint>

namespace curved::tideglass {

using Tick = std::uint64_t;
constexpr Tick seconds(unsigned count) {
    return static_cast<Tick>(count / limits::step + .5);
}
inline constexpr Tick channel_time = seconds(4), contention_time = seconds(30),
                      income_period = seconds(1), battle_limit = seconds(900), wave_period = seconds(25);
inline constexpr unsigned score_cap = 1500;
inline constexpr std::array<unsigned, site_count + 1> income{0, 2, 5, 30};

enum class Change { None, Claimed, Assaulted, Defended, Secured };
enum class End { None, Score, Time };

struct Control {
    int owner = -1, challenger = -1;
    Tick due = 0;
    unsigned revision = 0;

    int held_by() const { return challenger < 0 ? owner : -1; }
};

struct Advance {
    std::array<Change, site_count> changes{};
    std::array<unsigned, team_count> awards{};
};

class Rules {
  public:
    explicit Rules(Tick opened = 0);
    Rules(const Catalog &catalog, Tick opened = 0);
    bool can_channel(std::size_t site, int team, Tick now) const;
    Change finish_channel(std::size_t site, int team, Tick now);
    Advance advance(Tick now);
    unsigned bases(int team) const;
    Tick end_at() const { return host_.end_at(); }
    const auto &sites() const { return sites_; }
    const auto &scores() const { return scores_; }
    End end() const { return host_.end() == MatchEnd::None ? End::None : host_.end() == MatchEnd::Time ? End::Time : End::Score; }
    int winner() const { return host_.winner(); }
    const ControlRules &content() const { return host_.definition(); }
    const ControlMatch &host() const { return host_; }
    const std::string &script_error() const { return program_.error(); }
    bool scripted() const { return program_.enabled(); }

  private:
    void project();
    ControlMatch host_;
    ControlRuleProgram program_;
    std::array<Control, site_count> sites_{};
    std::array<unsigned, team_count> scores_{};
};

} // namespace curved::tideglass
