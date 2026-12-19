#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace curved {
// Observer-only history, fed from the panel's existing cached status. No file
// reads, model inspection, extra simulation work or GPU queries.
class TrainingDashboard {
  public:
    using Clock = std::chrono::steady_clock;
    void observe(const nlohmann::json &, Clock::time_point);
    nlohmann::json snapshot() const;
  private:
    struct Series {
        std::array<float,120> values{};
        unsigned count=0,next=0;
        void push(float);
        int offset() const { return count==values.size()?static_cast<int>(next):0; }
    };
    struct Sample { double wall=0,simulation=0;std::uint64_t updates=0; };
    Series practice_,frozen_,updates_;
    std::array<Sample,120> samples_{};
    unsigned sample_count_=0,sample_next_=0;
    std::uint64_t last_cursor_=0;
    bool seen_cursor_=false,started_=false;
    Clock::time_point start_{};
    float update_rate_=0,simulation_rate_=0;
    std::array<unsigned,2> last_hits_{},last_attempts_{};
};
} // namespace curved
