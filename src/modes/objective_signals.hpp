#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace curved {
struct ObjectiveSignal {
    std::string_view binding;
    bool alternate = false;
};

// Producers pass static pack binding IDs. A spectator may skip hours of simulation.
class ObjectiveSignals {
  public:
    void post(std::string_view binding, bool alternate = false) {
        signals_[sequence_++ % signals_.size()] = {binding, alternate};
    }
    std::uint64_t sequence() const { return sequence_; }
    template<class Consumer> void since(std::uint64_t &cursor, Consumer consume) const {
        if (cursor > sequence_) cursor = 0;
        if (sequence_ - cursor > signals_.size()) cursor = sequence_ - signals_.size();
        while (cursor < sequence_) consume(signals_[cursor++ % signals_.size()]);
    }

  private:
    std::array<ObjectiveSignal, 32> signals_{};
    std::uint64_t sequence_ = 0;
};
} // namespace curved
