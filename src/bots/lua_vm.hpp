#pragma once
#include "package.hpp"
#include "math/hyperbolic.hpp"
namespace curved { class World; }

namespace curved::bots {
struct ContactValues;
class PolicyVm {
  public:
    PolicyVm(const Package &, const Policy &);
    ~PolicyVm();
    Json invoke(const Json &snapshot, const Json &memory, const h3::Space &space, const World *world = nullptr,
                const ContactValues *contacts = nullptr);
    std::size_t memory_bytes() const;
  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace curved::bots
