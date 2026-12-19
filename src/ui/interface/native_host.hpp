#pragma once
#include "package.hpp"

namespace curved::interface_ui {
// The presentation engine observes copies and submits bounded requests. The
// caller supplies a domain owner; it never receives a World or settings pointer.
class NativeHost {
  public:
    virtual ~NativeHost() = default;
    virtual const Json &snapshot() const = 0;
    virtual Json dispatch(const Json &requests) = 0;
};
} // namespace curved::interface_ui
