#pragma once
#include "modes/match_program.hpp"
#include <functional>
#include <optional>

namespace curved {
// A copied projection of committed native counters. Negative scores are the
// native unlimited sentinel; scripts cannot turn them into finite counters.
struct MatchPolicySnapshot {
    std::vector<int> scores{}, caps{}, owners{};
    std::map<std::string, std::int64_t, std::less<>> observed{};
};
struct MatchPolicyPlan {
    MatchProgramState state;
    std::vector<int> scores;
};

// Shared policy execution for the physical flag, kill, cart and siege adapters.
// Each adapter commits a validated plan in its simulation owner. No actor,
// contact, carrier, route, capacity or native object mutation enters this API.
class MatchPolicyBridge {
  public:
    void bind(const Catalog &, std::string_view adapter);
    bool enabled() const {
        return bool(program_);
    }
    bool complete() const {
        return state_.complete;
    }
    const std::string &error() const {
        return error_;
    }
    void parameter(std::string_view key, double value);
    std::optional<MatchPolicyPlan> plan(const MatchProgramEvent &, MatchTick, const MatchPolicySnapshot &);
    void commit(MatchPolicyPlan);
    void reject(std::string_view message);
    void reopen();
    void pump(MatchTick, const std::function<void(const MatchProgramEvent &)> &);

  private:
    std::unique_ptr<MatchProgram> program_;
    MatchProgramState state_;
    std::string origin_, error_;
    MatchTick calls_at_ = 0, pumped_at_ = 0;
    unsigned calls_ = 0;
    bool started_ = false, pumped_ = false;
};
} // namespace curved
