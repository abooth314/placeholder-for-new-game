#include "modes/policy_bridge.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
void MatchPolicyBridge::bind(const Catalog &catalog, std::string_view adapter) {
    const auto *definition = bound_match_definition(catalog, adapter);
    if (!definition || !definition->program)
        return;
    program_ = std::make_unique<MatchProgram>(definition->program);
    origin_ = definition->id;
    state_.parameters = definition->numbers;
}
void MatchPolicyBridge::parameter(std::string_view key, double value) {
    if (std::isfinite(value))
        state_.parameters[std::string(key)] = value;
}
void MatchPolicyBridge::reject(std::string_view message) {
    if (error_.empty())
        error_ = origin_ + ": " + std::string(message);
}
std::optional<MatchPolicyPlan> MatchPolicyBridge::plan(const MatchProgramEvent &event, MatchTick now,
                                                       const MatchPolicySnapshot &snapshot) {
    if (!program_ || state_.complete)
        return {};
    if (calls_at_ != now) {
        calls_at_ = now;
        calls_ = 0;
    }
    if (++calls_ > 32) {
        reject("Match policy event budget exceeded");
        return {};
    }
    if (snapshot.scores.size() < 2 || snapshot.scores.size() > 12 ||
        snapshot.scores.size() != snapshot.caps.size() || snapshot.owners.size() > 32 ||
        snapshot.observed.size() + snapshot.scores.size() > 64) {
        reject("Invalid native policy projection");
        return {};
    }
    MatchPolicyPlan result{state_, snapshot.scores};
    auto &candidate = result.state;
    candidate.tick = now;
    candidate.scores.clear();
    candidate.owners = snapshot.owners;
    candidate.observed = snapshot.observed;
    for (std::size_t i = 0; i < snapshot.scores.size(); ++i) {
        if (snapshot.scores[i] < -1 || snapshot.scores[i] > 1000000 || snapshot.caps[i] < 0 ||
            snapshot.caps[i] > 1000000) {
            reject("Native policy counter outside admitted range");
            return {};
        }
        candidate.scores.push_back(unsigned(std::max(0, snapshot.scores[i])));
        candidate.observed["unlimited_" + std::to_string(i)] = snapshot.scores[i] == -1;
    }
    if (!program_->dispatch(event, candidate)) {
        reject(program_->error());
        return {};
    }
    if (candidate.owners != snapshot.owners) {
        reject("Physical objective ownership must be committed by the native adapter");
        return {};
    }
    for (std::size_t i = 0; i < snapshot.scores.size(); ++i) {
        if (snapshot.scores[i] == -1) {
            if (candidate.scores[i]) {
                reject("An unlimited native counter cannot receive a score award");
                return {};
            }
        } else {
            candidate.scores[i] = std::min(candidate.scores[i], unsigned(snapshot.caps[i]));
            result.scores[i] = int(candidate.scores[i]);
        }
    }
    return result;
}
void MatchPolicyBridge::commit(MatchPolicyPlan plan) {
    state_ = std::move(plan.state);
}
void MatchPolicyBridge::reopen() {
    state_.complete = false;
    state_.winner = -1;
    state_.reason.clear();
}
void MatchPolicyBridge::pump(MatchTick now, const std::function<void(const MatchProgramEvent &)> &dispatch) {
    if (!program_ || state_.complete || (pumped_ && pumped_at_ == now))
        return;
    pumped_ = true;
    pumped_at_ = now;
    if (!started_) {
        started_ = true;
        dispatch({"start"});
    }
    if (state_.complete)
        return;
    dispatch({"tick"});
    // Snapshot due keys before handlers can schedule new timers. New timers are
    // positive delays and cannot recursively execute in this native tick.
    std::vector<std::string> due;
    for (const auto &[key, deadline] : state_.timers)
        if (now >= deadline && due.size() < 8)
            due.push_back(key);
    for (const auto &key : due) {
        if (state_.complete)
            break;
        const auto timer = state_.timers.find(key);
        if (timer == state_.timers.end() || timer->second > now)
            continue;
        state_.timers.erase(timer);
        dispatch({"timer", -1, -1, 0, key});
    }
}
} // namespace curved
