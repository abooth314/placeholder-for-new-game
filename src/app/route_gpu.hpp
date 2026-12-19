#pragma once
#include "sim/route_field.hpp"
#include <future>
#include <memory>

namespace curved {
std::unique_ptr<route_field::Compute> make_route_gpu(std::string &error);
// Creating the device can take longer than the whole solve. It has its
// own context, prepared concurrently with scenery and handed off once.
struct RouteDevice {
    std::unique_ptr<route_field::Compute> compute;
    std::string error;
    double startup_seconds{};
};
std::future<RouteDevice> load_route_device(bool enable = true);
} // namespace curved
