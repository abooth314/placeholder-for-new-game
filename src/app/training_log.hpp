#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>
namespace curved {
class World;
namespace combat_ai { class Learner; }
struct TrainingLogLimits {
    std::uint64_t segment_bytes = 16ULL*1024*1024;
    unsigned segments = 64;
    std::uint64_t minimum_free_bytes = 512ULL*1024*1024;
    std::chrono::milliseconds snapshot_interval{30000};
};
// App-owned observer. It never issues commands, consumes policy RNG, changes
// rewards, or deletes files. Logging failures leave training running.
class TrainingLog {
public:
    TrainingLog(std::filesystem::path checkpoint,std::filesystem::path assets,std::string model_copy,
                TrainingLogLimits limits = {},double historical_simulation_seconds = 0);
    ~TrainingLog();
    void poll(const World &,const combat_ai::Learner &,bool force_snapshot = false,bool paused = false) noexcept;
    void checkpoint_saved(const combat_ai::Learner &,bool success) noexcept;
    void event(std::string_view,const nlohmann::json &) noexcept;
    void finish() noexcept;
    nlohmann::json status() const;
    std::string status_text() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
