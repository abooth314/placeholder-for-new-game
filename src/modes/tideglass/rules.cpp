#include "modes/tideglass/rules.hpp"
#include <stdexcept>

namespace curved::tideglass {
namespace {
ControlRules fallback() {
    ControlRules rule;
    rule.sites = site_count;
    rule.teams = team_count;
    rule.cap = score_cap;
    rule.channel = channel_time;
    rule.claim = contention_time;
    rule.income_period = income_period;
    rule.limit = battle_limit;
    rule.income.assign(income.begin(), income.end());
    return rule;
}
ControlRules prepared(const Catalog &catalog) {
    const auto *definition = bound_match_definition(catalog, "tideglass:reach");
    const auto rule = definition ? definition->control : fallback();
    if (rule.sites != site_count || rule.teams != team_count)
        throw std::runtime_error("Tideglass physical adapter requires three sites and two teams");
    return rule;
}
}
Rules::Rules(Tick opened) : host_(fallback(), opened) {}
Rules::Rules(const Catalog &catalog, Tick opened) : host_(prepared(catalog), opened),
    program_(bound_match_definition(catalog, "tideglass:reach")) {}
bool Rules::can_channel(std::size_t site, int team, Tick now) const { return host_.can_channel(site, team, now); }
Change Rules::finish_channel(std::size_t site, int team, Tick now) {
    const auto change = host_.finish_channel(site, team, now);
    if (change != ControlChange::None) program_.event(host_, now, change == ControlChange::Defended ? "defended" : "assaulted", team, int(site));
    project();
    return static_cast<Change>(change);
}
unsigned Rules::bases(int team) const {
    return team >= 0 && team < int(team_count) ? host_.scores()[team].bases : 0;
}
Advance Rules::advance(Tick now) {
    std::array<int, site_count> owners;
    for (std::size_t i = 0; i < site_count; ++i) owners[i] = host_.sites()[i].owner;
    program_.start(host_, now);
    auto source = host_.advance(now);
    program_.advance(host_, now, source);
    for (std::size_t i = 0; i < site_count; ++i)
        if (owners[i] != host_.sites()[i].owner && host_.sites()[i].owner >= 0) source.changes[i] = ControlChange::Captured;
    Advance result;
    for (std::size_t i = 0; i < site_count; ++i) result.changes[i] = static_cast<Change>(source.changes[i]);
    for (std::size_t i = 0; i < team_count; ++i) result.awards[i] = source.awards[i];
    project();
    return result;
}
void Rules::project() {
    for (std::size_t i = 0; i < site_count; ++i) {
        const auto &source = host_.sites()[i];
        sites_[i] = {source.owner, source.attacker, source.due, source.revision};
    }
    for (std::size_t i = 0; i < team_count; ++i) scores_[i] = host_.scores()[i].resources;
}
}
