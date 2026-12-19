#include "view/scene_batch.hpp"
#include "sim/ragdoll.hpp"
#include <system_error>

namespace curved {
namespace {
ActorRigPose solve_pose(const ActorRigRequest &job) {
    return actor_rig_pose(job.root, job.actor, job.unit, job.attack, job.motion, job.time);
}
ActorRigPose solve_pose(const RagdollRigRequest &job) {
    ActorRigPose result;
    result.skeleton = ragdoll_rig(job.space, job.corpse, job.alpha);
    if (job.age >= 1.05)
        return result;
    auto collapse = fallen_rig(job.world, corpse_mesh_pose(job.space, job.corpse.position,
        job.corpse.yaw, job.age, job.corpse.life, job.corpse.ref));
    if (const auto *start = job.departure) {
        Actor actor;
        actor.handle.ref = job.corpse.ref;
        actor.walk = start->body.walk;
        const RigFrame root{job.space, start->body.position, job.space.frame(start->body.position, start->body.yaw)};
        const auto last = actor_rig_pose(root, actor, job.unit, job.attack, start->art, job.time - job.age);
        collapse = blend_skeleton(job.space, last.skeleton, collapse, pose_ease(job.age / .15));
    }
    result.skeleton = blend_skeleton(job.space, collapse, result.skeleton, pose_ease((job.age - .55) / .5));
    return result;
}
ActorRigPose solve_pose(const WeatherRequest &job) {
    const auto start = std::chrono::steady_clock::now();
    weather_candidates(job.terrain, job.camera, job.time, job.weather, job.width, job.height, job.detail, job.particles);
    job.duration_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return {};
}
ActorRigPose evaluate(const SceneRequest &job) {
    return std::visit([](const auto &request) { return solve_pose(request); }, job);
}
} // namespace

SceneBatch::~SceneBatch() {
    {
        const std::lock_guard lock(mutex_);
        for (unsigned i = 0; i < worker_count_; ++i)
            workers_[i].request_stop();
    }
    ready_.notify_all();
    for (unsigned i = 0; i < worker_count_; ++i)
        workers_[i].join();
}

std::span<const ActorRigPose> SceneBatch::solve(std::span<const SceneRequest> jobs, bool parallel,
                                               const std::function<void()> &prepare_scenery) {
    if (results_.size() < jobs.size())
        results_.resize(jobs.size());
    const auto results = std::span(results_).first(jobs.size());
    if (parallel && jobs.size() >= 12 && !initialized_) {
        initialized_ = true;
        const unsigned cores = std::thread::hardware_concurrency();
        const unsigned count = cores >= 8 ? static_cast<unsigned>(workers_.size()) : (cores >= 4 ? 1 : 0);
        try {
            for (; worker_count_ < count; ++worker_count_)
                workers_[worker_count_] = std::jthread([this](std::stop_token stop) { worker(stop); });
        } catch (const std::system_error &) {
            // Keep working with the threads that started successfully.
        }
    }
    if (!parallel || jobs.size() < 12 || worker_count_ == 0) {
        prepare_scenery();
        for (std::size_t i = 0; i < jobs.size(); ++i)
            results[i] = evaluate(jobs[i]);
        return results;
    }
    {
        const std::lock_guard lock(mutex_);
        jobs_ = jobs;
        next_.store(0, std::memory_order_relaxed);
        failure_ = {};
        pending_ = worker_count_;
        ++generation_;
    }
    ready_.notify_all();
    std::exception_ptr scenery_error;
    try {
        prepare_scenery();
        evaluate_jobs();
    } catch (...) {
        scenery_error = std::current_exception();
        next_.store(jobs_.size(), std::memory_order_relaxed);
    }
    std::unique_lock lock(mutex_);
    finished_.wait(lock, [&] { return pending_ == 0; });
    jobs_ = {};
    if (scenery_error)
        std::rethrow_exception(scenery_error);
    if (failure_)
        std::rethrow_exception(failure_);
    return results;
}

void SceneBatch::evaluate_jobs() {
    for (auto i = next_.fetch_add(1, std::memory_order_relaxed); i < jobs_.size();
         i = next_.fetch_add(1, std::memory_order_relaxed)) {
        try {
            results_[i] = evaluate(jobs_[i]);
        } catch (...) {
            next_.store(jobs_.size(), std::memory_order_relaxed);
            const std::lock_guard lock(mutex_);
            if (!failure_)
                failure_ = std::current_exception();
            return;
        }
    }
}

void SceneBatch::worker(std::stop_token stop) {
    std::uint64_t seen = 0;
    std::unique_lock lock(mutex_);
    for (;;) {
        ready_.wait(lock, [&] { return stop.stop_requested() || seen != generation_; });
        if (stop.stop_requested())
            return;
        seen = generation_;
        lock.unlock();
        evaluate_jobs();
        lock.lock();
        if (--pending_ == 0)
            finished_.notify_one();
    }
}

} // namespace curved
