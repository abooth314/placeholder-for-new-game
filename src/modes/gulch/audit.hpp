#pragma once
#include "math/hyperbolic.hpp"
#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace curved {
class World;
struct Camera;
struct RenderStats;
namespace gulch {
struct Battlefield;

// Diagnostic observer only. A comma-separated view filter bounds raw output
// without changing the normal session, simulation or capture verification.
class AuditCapture {
  public:
    AuditCapture();
    bool wants(std::string_view name) const;
    void record(std::string_view name, const Battlefield &, const World &, const Camera &, int width, int height,
                const RenderStats &);
    void write(const std::filesystem::path &, const Battlefield &, const World &) const;

  private:
    std::string filter_;
    nlohmann::json views_ = nlohmann::json::object();
};
} // namespace gulch
} // namespace curved
