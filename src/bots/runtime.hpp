#pragma once
#include "sim/actor_controls.hpp"
#include "package.hpp"
#include "content/catalog.hpp"
#include <functional>
#include <unordered_map>
#include <set>

namespace curved::bots {
class PolicyVm;
struct ContactValues;
struct Diagnostics {
    std::string policy, label, reason, error, source_fingerprint;
    std::uint64_t plans = 0, failures = 0, deferred = 0, last_tick = 0;
    Json memory = Json::object();
};

// Optional mode observations are copied facts: no policy ID and no function
// which chooses an objective, target, formation or action for the script.
using ExtraObservations = std::function<Json(const World &, Handle)>;
class Runtime final : public ActorControlSource {
  public:
    Runtime(const Catalog &, const Terrain &, std::shared_ptr<const Package>, ExtraObservations = {});
    ~Runtime();
    bool owns(const World &, Handle) const noexcept override;
    ActorControls sample(const World &, Handle) override;
    Json observe(const World &, Handle) const;
    const Diagnostics *diagnostics(Handle) const;
    std::optional<ActorControlReport> report(Handle) const override;
    void prune(const World &);
    std::size_t live_pilots() const;
    const Package &package() const { return *package_; }

  private:
    Json observe(const World &, Handle, ContactValues *) const;
    struct Pilot;
    const Catalog &catalog_;
    const Terrain &terrain_;
    std::shared_ptr<const Package> package_;
    ExtraObservations extra_;
    std::unordered_map<RefId, std::unique_ptr<Pilot>> pilots_;
    std::uint64_t budget_tick_ = 0;
    unsigned plans_this_tick_ = 0;
    std::set<RefId> planning_turn_;
};
} // namespace curved::bots
