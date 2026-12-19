#pragma once
#include "package.hpp"
#include <memory>

namespace curved::interface_ui {
class Policy {
  public:
    explicit Policy(std::string_view source);
    ~Policy();
    Policy(const Policy &) = delete;
    Json present(const Json &snapshot, const Json &event, const Json &manifest);
    std::size_t bytes() const;
  private:
    struct Vm;
    std::unique_ptr<Vm> vm_;
};
} // namespace curved::interface_ui
