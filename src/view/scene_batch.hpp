#pragma once
#include "view/actor_rig.hpp"
#include "view/motion.hpp"
#include "view/weather.hpp"
#include <atomic>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <variant>
#include <vector>

namespace curved {

struct ActorRigRequest {
    RigFrame root;
    const Actor &actor;
    const UnitDef &unit;
    const AttackDef &attack;
    ActorMotion motion;
    double time;
};
struct RagdollRigRequest {
    const World &world;
    const h3::Space &space;
    const Corpse &corpse;
    const UnitDef &unit;
    const AttackDef &attack;
    const MotionHistory::Departure *departure;
    double alpha, time, age;
};
struct WeatherRequest {
    const Terrain &terrain;
    const Camera &camera;
    double time;
    Weather weather;
    int width, height;
    Detail detail;
    std::vector<WeatherParticle> &particles;
    double &duration_ms;
};
using SceneRequest = std::variant<ActorRigRequest, RagdollRigRequest, WeatherRequest>;

// Workers evaluate poses and weather candidates from immutable inputs.
// World queries and OpenGL stay on the calling thread. Results retain order.
class SceneBatch {
  public:
    ~SceneBatch();
    std::span<const ActorRigPose> solve(std::span<const SceneRequest> jobs, bool parallel,
                                       const std::function<void()> &prepare_scenery);

  private:
    void evaluate_jobs();
    void worker(std::stop_token stop);

    std::mutex mutex_;
    std::condition_variable ready_, finished_;
    std::array<std::jthread, 4> workers_;
    unsigned worker_count_ = 0, pending_ = 0;
    std::uint64_t generation_ = 0;
    bool initialized_ = false;
    std::atomic<std::size_t> next_ = 0;
    std::span<const SceneRequest> jobs_;
    std::vector<ActorRigPose> results_;
    std::exception_ptr failure_;
};

} // namespace curved
