#pragma once
#include "package.hpp"
#include "ui/interface/native_host.hpp"

namespace curved::interface_ui {
// This is an isolated in-memory test double. It has no game, socket, profile,
// checkpoint, audio, or simulation dependency and never loads one.
class FixtureHost : public NativeHost {
  public:
    explicit FixtureHost(Json snapshot);
    const Json &snapshot() const override { return snapshot_; }
    Json dispatch(const Json &requests) override;
    const Json &receipts() const { return receipts_; }
  private:
    Json snapshot_, receipts_ = Json::array();
};
} // namespace curved::interface_ui
