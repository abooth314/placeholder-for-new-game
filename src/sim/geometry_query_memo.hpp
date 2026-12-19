#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace curved {
// Bounded, value-only reuse of pure geometry work. Callers supply exact native
// bits and their owning world's lifetime/revision, and retain dynamic admission.
template<class Value, std::size_t Words, std::size_t Capacity> class GeometryQueryMemo {
  public:
    using Key = std::array<std::uint64_t, Words>;
    explicit GeometryQueryMemo(const char *opt_out) : disabled_(std::getenv(opt_out) != nullptr) {}
    bool lookup(std::uint32_t epoch, std::uint64_t revision, const Key &key, Value &value) const {
        if (disabled_ || epoch_ != epoch || revision_ != revision || !generation_) return false;
        const auto &entry = entries_[index(key)];
        if (entry.generation != generation_ || entry.key != key) return false;
        value = entry.value;
        return true;
    }
    template<class Compute> Value get(std::uint32_t epoch, std::uint64_t revision, const Key &key, Compute compute) {
        if (disabled_) return compute();
        if (epoch_ != epoch || revision_ != revision) {
            epoch_ = epoch;
            revision_ = revision;
            ++generation_;
        }
        auto &entry = entries_[index(key)];
        if (entry.generation == generation_ && entry.key == key) return entry.value;
        const auto value = compute();
        entry = {key, value, generation_};
        return value;
    }
  private:
    static std::size_t index(const Key &key) {
        std::uint64_t hash = 0;
        for (const auto value : key)
            hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
        hash ^= hash >> 30; hash *= 0xbf58476d1ce4e5b9ULL;
        hash ^= hash >> 27; hash *= 0x94d049bb133111ebULL;
        hash ^= hash >> 31;
        return hash % Capacity;
    }
    struct Entry { Key key{}; Value value{}; std::uint64_t generation = 0; };
    const bool disabled_;
    std::uint32_t epoch_ = 0;
    std::uint64_t revision_ = 0, generation_ = 0;
    std::array<Entry, Capacity> entries_{};
};
} // namespace curved
