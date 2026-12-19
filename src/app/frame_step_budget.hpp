#pragma once
#include <chrono>

namespace curved {
// Yield only between complete native steps. A slow step must still finish,
// and even an already-late frame must be able to advance the simulation.
class FrameStepBudget {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto duration = std::chrono::milliseconds(8);

    explicit FrameStepBudget(Clock::time_point start = Clock::now()) : start_(start) {}
    bool should_yield(unsigned completed_steps, Clock::time_point now = Clock::now()) const {
        return completed_steps > 0 && now - start_ >= duration;
    }

  private:
    Clock::time_point start_;
};
} // namespace curved
