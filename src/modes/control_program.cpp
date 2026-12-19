#include "modes/control_program.hpp"

namespace curved {
ControlRuleProgram::ControlRuleProgram(const MatchDefinition *definition) {
    if (definition && definition->program)
        program_ = std::make_unique<MatchProgram>(definition->program);
}
void ControlRuleProgram::run(ControlMatch &host, MatchTick now, const MatchProgramEvent &event) {
    if (!program_ || host.end() != MatchEnd::None)
        return;
    state_.tick = now;
    state_.scores.clear();
    state_.owners.clear();
    for (const auto &score : host.scores())
        state_.scores.push_back(score.resources);
    for (const auto &site : host.sites())
        state_.owners.push_back(site.owner);
    auto candidate = state_;
    if (!program_->dispatch(event, candidate)) {
        error_ = program_->error();
        return;
    }
    for (std::size_t team = 0; team < candidate.scores.size(); ++team)
        if (candidate.scores[team] < state_.scores[team] || candidate.scores[team] > host.definition().cap) {
            error_ = "Control program award exceeds the authored score cap";
            return;
        }
    for (std::size_t team = 0; team < candidate.scores.size(); ++team)
        host.award(int(team), candidate.scores[team] - state_.scores[team]);
    for (std::size_t site = 0; site < candidate.owners.size(); ++site)
        if (candidate.owners[site] != state_.owners[site])
            host.set_owner(site, candidate.owners[site]);
    if (candidate.complete)
        host.finish(candidate.winner, MatchEnd::Script);
    state_ = std::move(candidate);
    error_.clear();
}
void ControlRuleProgram::start(ControlMatch &host, MatchTick now) {
    if (!started_) {
        started_ = true;
        run(host, now, {"start"});
    }
}
void ControlRuleProgram::event(ControlMatch &host, MatchTick now, std::string_view kind, int team,
                               int objective) {
    start(host, now);
    run(host, now, {kind, team, objective});
}
void ControlRuleProgram::advance(ControlMatch &host, MatchTick now, const ControlAdvance &result) {
    for (std::size_t site = 0; site < result.changes.size(); ++site)
        if (result.changes[site] == ControlChange::Captured)
            run(host, now, {"captured", host.sites()[site].owner, int(site)});
    for (std::size_t team = 0; team < result.awards.size(); ++team)
        if (result.awards[team])
            run(host, now, {"income", int(team), -1, result.awards[team]});
    std::vector<std::string> due;
    for (const auto &[key, deadline] : state_.timers)
        if (now >= deadline)
            due.push_back(key);
    for (const auto &key : due) {
        state_.timers.erase(key);
        run(host, now, {"timer", -1, -1, 0, key});
    }
}
} // namespace curved
