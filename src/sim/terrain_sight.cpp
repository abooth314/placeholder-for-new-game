#include "sim/terrain_sight.hpp"
#include "sim/geometry_query_memo.hpp"
#include "world/landscape_data.hpp"
#include "world/terrain.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cfenv>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace curved {
namespace {
using Rays = GeometryQueryMemo<bool, 8, 2048>;
Rays &memo() {
    thread_local Rays value("CURVED_DISABLE_TERRAIN_SIGHT_CACHE");
    return value;
}
Rays::Key key(h3::Vec from, h3::Vec to) {
    return {std::bit_cast<std::uint64_t>(from.t), std::bit_cast<std::uint64_t>(from.x),
            std::bit_cast<std::uint64_t>(from.y), std::bit_cast<std::uint64_t>(from.z),
            std::bit_cast<std::uint64_t>(to.t), std::bit_cast<std::uint64_t>(to.x),
            std::bit_cast<std::uint64_t>(to.y), std::bit_cast<std::uint64_t>(to.z)};
}

} // namespace

// The calling simulation thread owns the memo, actors, structures, query
// counters and order of admission. Helpers only read a const terrain recipe
// and write independent native ray results. There is no cross-tick queue.
class TerrainSightBatch::Workers {
    std::mutex gate_;
    std::condition_variable work_, done_;
    std::array<std::jthread, 3> threads_;
    unsigned count_ = 0, pending_ = 0;
    std::uint64_t generation_ = 0;
    bool stop_ = false;
    const Terrain *terrain_ = nullptr;
    std::span<TerrainRay *> rays_;
    std::atomic<std::size_t> next_{};
    std::fenv_t serial_{};
    std::exception_ptr error_;

    void trace() {
        for (;;) {
            const auto i = next_.fetch_add(1, std::memory_order_relaxed);
            if (i >= rays_.size()) return;
            auto &ray = *rays_[i];
            ray.clear = terrain_->line_of_sight(ray.from, ray.to);
        }
    }
    void worker() {
        std::uint64_t observed = 0;
        std::unique_lock lock(gate_);
        for (;;) {
            work_.wait(lock, [&] { return stop_ || generation_ != observed; });
            if (stop_) return;
            observed = generation_;
            lock.unlock();
            std::exception_ptr error;
            try {
                // The Windows CRT can start a worker with different x87
                // precision. A worker unable to match the caller stays idle.
                if (std::fesetenv(&serial_) == 0) {
                    LandscapeEvaluation scope(terrain_->recipe().layout->landscape_content);
                    trace();
                }
            } catch (...) { error = std::current_exception(); }
            lock.lock();
            if (error) error_ = error;
            if (--pending_ == 0) done_.notify_one();
        }
    }

  public:
    Workers() {
        const auto hardware = std::thread::hardware_concurrency();
        const unsigned n = hardware > 1 ? std::min(3u, hardware - 1) : 0u;
        try {
            while (count_ < n) {
                threads_[count_] = std::jthread([this] { worker(); });
                ++count_;
            }
        } catch (const std::system_error &) {
            // Continue with the threads that started, including the caller.
        }
    }
    ~Workers() {
        {
            std::lock_guard lock(gate_);
            stop_ = true;
        }
        work_.notify_all();
        for (unsigned i = 0; i < count_; ++i) threads_[i].join();
    }
    void run(const Terrain &terrain, std::span<TerrainRay *> rays) {
        std::unique_lock lock(gate_);
        if (!count_ || std::fegetenv(&serial_) != 0) {
            lock.unlock();
            for (auto *r : rays) r->clear = terrain.line_of_sight(r->from, r->to);
            return;
        }
        terrain_ = &terrain;
        rays_ = rays;
        next_.store(0, std::memory_order_relaxed);
        pending_ = count_;
        ++generation_;
        lock.unlock();
        work_.notify_all();
        std::exception_ptr caller;
        try { trace(); } catch (...) { caller = std::current_exception(); }
        lock.lock();
        done_.wait(lock, [&] { return !pending_; });
        terrain_ = nullptr;
        rays_ = {};
        auto error = std::move(error_);
        error_ = {};
        if (caller) std::rethrow_exception(caller);
        if (error) std::rethrow_exception(error);
    }
};

TerrainSightBatch::TerrainSightBatch() = default;
TerrainSightBatch::~TerrainSightBatch() = default;

bool terrain_sight(const Terrain &terrain, h3::Vec from, h3::Vec to, std::uint32_t epoch, std::uint64_t revision) {
    return memo().get(epoch, revision, key(from, to), [&] { return terrain.line_of_sight(from, to); });
}

void TerrainSightBatch::run(const Terrain &terrain, std::span<TerrainRay> rays, std::uint32_t epoch, std::uint64_t revision) {
    const auto &layout = terrain.recipe().layout;
    thread_local const bool single = std::getenv("CURVED_SERIAL_TERRAIN_SIGHT") != nullptr;
    if (single || !layout || !layout->parallel_terrain_sight || !layout->landscape_content || landscape_authoring() ||
        rays.size() < 4) {
        for (auto &r : rays) r.clear = terrain_sight(terrain, r.from, r.to, epoch, revision);
        return;
    }
    auto &cache = memo();
    std::vector<TerrainRay *> missing;
    missing.reserve(rays.size());
    for (auto &r : rays)
        if (!cache.lookup(epoch, revision, key(r.from, r.to), r.clear)) missing.push_back(&r);
    if (missing.size() >= 4) {
        // Join the helpers with their World, before the calling thread exits.
        // On Windows, joining child threads during TLS teardown can deadlock
        // while those same children wait to finish detaching from the CRT.
        if (!workers_) workers_ = std::make_unique<Workers>();
        workers_->run(terrain, missing);
        for (auto *r : missing)
            cache.get(epoch, revision, key(r->from, r->to), [&] { return r->clear; });
    } else {
        for (auto *r : missing) r->clear = terrain_sight(terrain, r->from, r->to, epoch, revision);
    }
}
} // namespace curved
