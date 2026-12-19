#pragma once
#include "content/matches_content.hpp"

namespace curved {
enum class ControlChange { None, Claimed, Assaulted, Defended, Captured };
enum class MatchEnd { None, Score, Time, Script };
struct ControlSite {
    int owner = -1, attacker = -1;
    MatchTick due = 0, banner_at = 0;
    unsigned revision = 0;
    int held_by() const {
        return attacker < 0 ? owner : -1;
    }
};
struct ControlScore {
    unsigned resources = 0, bases = 0, most_bases = 0;
    unsigned honor = 0, reputation = 0, marks = 0;
};
struct ControlAdvance {
    std::vector<ControlChange> changes;
    std::vector<unsigned> awards;
};
// Native deterministic state machine shared by shipped and user matches.
// A physical adapter must validate the actor/channel before finish_channel.
class ControlMatch {
  public:
    explicit ControlMatch(ControlRules rules = {}, MatchTick opened = 0, bool holiday = false);
    bool can_channel(std::size_t site, int team, MatchTick now) const;
    ControlChange finish_channel(std::size_t site, int team, MatchTick now);
    ControlAdvance advance(MatchTick now);
    bool set_owner(std::size_t site, int team);
    bool award(int team, unsigned points);
    bool finish(int winner, MatchEnd reason);
    const auto &sites() const {
        return sites_;
    }
    const auto &scores() const {
        return scores_;
    }
    const auto &definition() const {
        return rules_;
    }
    MatchTick end_at() const {
        return end_at_;
    }
    MatchEnd end() const {
        return end_;
    }
    int winner() const {
        return winner_;
    }
    bool holiday() const {
        return holiday_;
    }

  private:
    void update_bases();
    void award_income(ControlAdvance &result, MatchTick now);
    void resolve_captures(ControlAdvance &result, MatchTick now);
    void settle(MatchTick now);
    ControlRules rules_;
    std::vector<ControlSite> sites_;
    std::vector<ControlScore> scores_;
    std::vector<MatchTick> clocks_;
    MatchTick income_at_ = 0, end_at_ = 0;
    bool holiday_ = false;
    MatchEnd end_ = MatchEnd::None;
    int winner_ = -1;
};
} // namespace curved
