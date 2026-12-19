#include "modes/match_rules.hpp"
#include <algorithm>
#include <stdexcept>

namespace curved {
ControlMatch::ControlMatch(ControlRules rules, MatchTick opened, bool holiday)
    : rules_(std::move(rules)), sites_(rules_.sites), scores_(rules_.teams), clocks_(rules_.teams),
      income_at_(opened + rules_.income_period), end_at_(rules_.limit ? opened + rules_.limit : 0),
      holiday_(holiday) {
    if (rules_.teams < 2 || rules_.teams > 12 || rules_.sites > 32 || !rules_.cap || !rules_.income_period ||
        !rules_.honor_divisor || !rules_.holiday_honor_divisor || !rules_.reputation_divisor ||
        !rules_.holiday_reputation_divisor)
        throw std::runtime_error("Invalid native control rules");
    if (rules_.income.empty())
        rules_.income.resize(rules_.sites + 1);
    if (rules_.intervals.empty())
        rules_.intervals.resize(rules_.sites + 1);
    if (rules_.income.size() != rules_.sites + 1 || rules_.intervals.size() != rules_.sites + 1)
        throw std::runtime_error("Control income table has wrong site count");
}
bool ControlMatch::can_channel(std::size_t site, int team, MatchTick now) const {
    if (end_ != MatchEnd::None || site >= sites_.size() || team < 0 || team >= int(scores_.size()) ||
        (end_at_ && now >= end_at_))
        return false;
    const auto &control = sites_[site];
    return now >= control.banner_at && team != (control.attacker >= 0 ? control.attacker : control.owner) &&
           !(rules_.lock_due_capture && control.attacker >= 0 && now >= control.due);
}
ControlChange ControlMatch::finish_channel(std::size_t site, int team, MatchTick now) {
    if (!can_channel(site, team, now))
        return ControlChange::None;
    auto &control = sites_[site];
    const auto change = team == control.owner                       ? ControlChange::Defended
                        : control.owner < 0 && control.attacker < 0 ? ControlChange::Claimed
                                                                    : ControlChange::Assaulted;
    control.attacker = change == ControlChange::Defended ? -1 : team;
    control.due = change == ControlChange::Defended ? 0 : now + rules_.claim;
    control.banner_at = now + rules_.banner;
    ++control.revision;
    update_bases();
    return change;
}
void ControlMatch::update_bases() {
    for (auto &score : scores_)
        score.bases = 0;
    for (const auto &site : sites_)
        if (site.held_by() >= 0)
            ++scores_[site.held_by()].bases;
    for (auto &score : scores_)
        score.most_bases = std::max(score.most_bases, score.bases);
}
void ControlMatch::award_income(ControlAdvance &result, MatchTick now) {
    if (rules_.clock == IncomeClock::Periodic && now < income_at_)
        return;
    if (rules_.clock == IncomeClock::Periodic)
        income_at_ += rules_.income_period;
    for (std::size_t team = 0; team < scores_.size(); ++team) {
        auto &score = scores_[team];
        const auto interval = rules_.intervals[score.bases];
        if (rules_.clock == IncomeClock::HeldTicks) {
            if (!interval || ++clocks_[team] < interval)
                continue;
            clocks_[team] -= interval;
        }
        result.awards[team] = std::min(rules_.cap - score.resources, rules_.income[score.bases]);
        score.resources += result.awards[team];
        score.honor = score.resources / (holiday_ ? rules_.holiday_honor_divisor : rules_.honor_divisor);
        score.reputation =
            rules_.reputation_amount *
            (score.resources / (holiday_ ? rules_.holiday_reputation_divisor : rules_.reputation_divisor));
    }
}
void ControlMatch::resolve_captures(ControlAdvance &result, MatchTick now) {
    for (std::size_t i = 0; i < sites_.size(); ++i) {
        auto &site = sites_[i];
        if (site.attacker < 0 || now < site.due)
            continue;
        site.owner = site.attacker;
        site.attacker = -1;
        site.due = 0;
        site.banner_at = now + rules_.banner;
        ++site.revision;
        result.changes[i] = ControlChange::Captured;
    }
    update_bases();
}
void ControlMatch::settle(MatchTick now) {
    if (end_ != MatchEnd::None)
        return;
    const auto highest = std::ranges::max(scores_, {}, &ControlScore::resources).resources;
    const auto reason = highest >= rules_.cap       ? MatchEnd::Score
                        : end_at_ && now >= end_at_ ? MatchEnd::Time
                                                    : MatchEnd::None;
    if (reason == MatchEnd::None)
        return;
    int winner = -1;
    for (std::size_t team = 0; team < scores_.size(); ++team)
        if (scores_[team].resources == highest)
            winner = winner == -1 ? int(team) : -2;
    finish(winner < 0 ? -1 : winner, reason);
}
ControlAdvance ControlMatch::advance(MatchTick now) {
    ControlAdvance result{std::vector<ControlChange>(sites_.size()), std::vector<unsigned>(scores_.size())};
    if (end_ != MatchEnd::None)
        return result;
    if (rules_.order == AwardOrder::IncomeThenCapture) {
        award_income(result, now);
        // Coppermere's winning income freezes pending captures on this tick.
        settle(now);
        if (end_ == MatchEnd::None)
            resolve_captures(result, now);
    } else {
        resolve_captures(result, now);
        award_income(result, now);
        settle(now);
    }
    return result;
}
bool ControlMatch::set_owner(std::size_t site, int team) {
    if (end_ != MatchEnd::None || site >= sites_.size() || team < -1 || team >= int(scores_.size()))
        return false;
    auto &control = sites_[site];
    control.owner = team;
    control.attacker = -1;
    control.due = 0;
    ++control.revision;
    update_bases();
    return true;
}
bool ControlMatch::award(int team, unsigned points) {
    if (end_ != MatchEnd::None || team < 0 || team >= int(scores_.size()) || points > 1000000)
        return false;
    auto &score = scores_[team];
    score.resources += std::min(rules_.cap - score.resources, points);
    return true;
}
bool ControlMatch::finish(int winner, MatchEnd reason) {
    if (end_ != MatchEnd::None || winner < -1 || winner >= int(scores_.size()) || reason == MatchEnd::None)
        return false;
    end_ = reason;
    winner_ = winner;
    for (std::size_t team = 0; team < scores_.size(); ++team) {
        scores_[team].marks = int(team) == winner ? rules_.win_marks : rules_.loss_marks;
        scores_[team].honor += int(team) == winner ? rules_.win_honor : 0;
    }
    return true;
}
} // namespace curved
