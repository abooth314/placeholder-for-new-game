#include "modes/coppermere/rules.hpp"
#include <stdexcept>

namespace curved::coppermere {
namespace {
ControlRules fallback() {
    ControlRules rule;
    rule.sites = site_count;
    rule.teams = team_count;
    rule.cap = goal_score;
    rule.warning = warning_score;
    rule.channel = channel_time;
    rule.claim = claim_time;
    rule.banner = banner_delay;
    rule.order = AwardOrder::IncomeThenCapture;
    rule.clock = IncomeClock::HeldTicks;
    rule.lock_due_capture = false;
    rule.intervals.assign(income_interval.begin(), income_interval.end());
    rule.income.assign(income_amount.begin(), income_amount.end());
    return rule;
}
ControlRules prepared(const Catalog &catalog) {
    const auto *definition = bound_match_definition(catalog, "coppermere:field");
    const auto rule = definition ? definition->control : fallback();
    if (rule.sites != site_count || rule.teams != team_count)
        throw std::runtime_error("Coppermere physical adapter requires five sites and two teams");
    return rule;
}
}
Rules::Rules(bool holiday) : host_(fallback(), 0, holiday) {}
Rules::Rules(const Catalog &catalog, bool holiday) : host_(prepared(catalog), 0, holiday),
    program_(bound_match_definition(catalog, "coppermere:field")) {}
bool Rules::can_channel(std::size_t site, int team, Tick now) const { return host_.can_channel(site, team, now); }
Change Rules::finish_channel(std::size_t site, int team, Tick now) {
    const auto change = host_.finish_channel(site, team, now);
    if (change != ControlChange::None) program_.event(host_, now, change == ControlChange::Defended ? "defended" : "assaulted", team, int(site));
    project();
    return static_cast<Change>(change);
}
std::array<Change, site_count> Rules::advance(Tick now) {
    std::array<int, site_count> owners;
    for (std::size_t i = 0; i < site_count; ++i) owners[i] = host_.sites()[i].owner;
    program_.start(host_, now);
    auto result = host_.advance(now);
    program_.advance(host_, now, result);
    for (std::size_t i = 0; i < site_count; ++i)
        if (owners[i] != host_.sites()[i].owner && host_.sites()[i].owner >= 0) result.changes[i] = ControlChange::Captured;
    std::array<Change, site_count> changes{};
    for (std::size_t i = 0; i < site_count; ++i) changes[i] = static_cast<Change>(result.changes[i]);
    project();
    return changes;
}
void Rules::project() {
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &source = host_.sites()[i];
        sites_[i] = {source.owner, source.attacker, source.due, source.banner_at, source.revision};
    }
    for (std::size_t i = 0; i < team_count; ++i) {
        const auto &source = host_.scores()[i];
        scores_[i] = {source.resources, source.bases, source.honor, source.reputation, source.marks, source.most_bases};
    }
}
}
