#pragma once
#include "content/matches_content.hpp"
#include <memory>
#include <span>

namespace curved {
struct MatchProgramState {
    MatchTick tick = 0;
    std::vector<unsigned> scores;
    std::vector<int> owners;
    std::map<std::string, std::int64_t, std::less<>> values;
    std::map<std::string, std::int64_t, std::less<>> observed;
    std::map<std::string, double, std::less<>> parameters;
    std::map<std::string, MatchTick, std::less<>> timers;
    bool complete = false;
    int winner = -1;
    std::string reason;
};
struct MatchProgramEvent {
    std::string_view kind;
    int team = -1, objective = -1;
    unsigned amount = 0;
    std::string_view key{};
};
// A retained prepared callable with copied observations and a bounded staged
// command list. A failed call or invalid operation publishes zero mutations.
class MatchProgram {
  public:
    explicit MatchProgram(const PreparedLua &program);
    ~MatchProgram();
    MatchProgram(const MatchProgram &) = delete;
    MatchProgram &operator=(const MatchProgram &) = delete;
    bool dispatch(const MatchProgramEvent &, MatchProgramState &);
    const std::string &error() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved
