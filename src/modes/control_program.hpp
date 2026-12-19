#pragma once
#include "modes/match_program.hpp"
#include "modes/match_rules.hpp"

namespace curved {
// Prepared policy over the same control primitives used by a dedicated map.
// The physical adapter still admits channels; this owner never fabricates one.
class ControlRuleProgram {
  public:
    ControlRuleProgram() = default;
    explicit ControlRuleProgram(const MatchDefinition *);
    void start(ControlMatch &, MatchTick);
    void event(ControlMatch &, MatchTick, std::string_view kind, int team = -1, int objective = -1);
    void advance(ControlMatch &, MatchTick, const ControlAdvance &);
    const std::string &error() const {
        return error_;
    }
    bool enabled() const {
        return bool(program_);
    }

  private:
    void run(ControlMatch &, MatchTick, const MatchProgramEvent &);
    std::unique_ptr<MatchProgram> program_;
    MatchProgramState state_;
    std::string error_;
    bool started_ = false;
};
} // namespace curved
