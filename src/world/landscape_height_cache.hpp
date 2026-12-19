#pragma once
#include "world/landscape_data.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>

namespace curved {
// Install one thread-local cache per immutable landscape height function.
// Repeated physics samples reuse an exact result. Adjacent coordinates still
// call the recipe. A weak owner rejects a new catalog at a recycled address.
class LandscapeHeightCache {
    struct Entry {
        std::uint64_t west{}, north{};
        double height{};
        bool valid{};
    };
    const bool disabled_;
    std::weak_ptr<const LandscapeContent> owner_;
    const LandscapeContent *identity_ = nullptr;
    bool authoring_ = false;
    std::array<Entry, 1024> entries_{};

  public:
    explicit LandscapeHeightCache(const char *opt_out) : disabled_(std::getenv(opt_out) != nullptr) {}

    template<class Sample>
    double height(double west, double north, Sample sample) {
        if (disabled_ || !std::isfinite(west) || !std::isfinite(north))
            return sample();
        const auto *identity = current_landscape_identity();
        if (!identity)
            return sample();
        const bool authoring = landscape_authoring();
        if (identity_ != identity || owner_.expired() || authoring_ != authoring) {
            entries_ = {};
            owner_ = current_landscape_content();
            identity_ = identity;
            authoring_ = authoring;
        }
        const auto w = std::bit_cast<std::uint64_t>(west), n = std::bit_cast<std::uint64_t>(north);
        auto hash = w ^ (n + 0x9e3779b97f4a7c15ULL + (w << 6) + (w >> 2));
        hash ^= hash >> 30; hash *= 0xbf58476d1ce4e5b9ULL;
        hash ^= hash >> 27; hash *= 0x94d049bb133111ebULL;
        hash ^= hash >> 31;
        auto &entry = entries_[hash % entries_.size()];
        if (entry.valid && entry.west == w && entry.north == n)
            return entry.height;
        const double value = sample();
        if (std::isfinite(value))
            entry = {w, n, value, true};
        return value;
    }
};
} // namespace curved
