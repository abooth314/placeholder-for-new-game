#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace curved {
struct LandscapeContent;
namespace valley {

enum class SourceTriangleState : std::uint8_t { Missing = 0, Ground = 1, Hole = 2 };
struct SourceTriangleSample {
    SourceTriangleState state = SourceTriangleState::Missing;
    // Source surface height is retained even for a hole; missing corners or
    // a missing source cell yield no height.
    std::optional<double> height;
};

// Read-only source triangle field. Coordinates are native Fermi east/north;
// no navigation mesh, collisions, excavations or gameplay are created here.
class SourceTriangles {
  public:
    explicit SourceTriangles(std::shared_ptr<const LandscapeContent> content);
    SourceTriangleSample sample(double east, double north) const;
  private:
    std::shared_ptr<const LandscapeContent> content_;
    const std::vector<float> *corners_ = nullptr, *centers_ = nullptr;
    const std::vector<std::uint8_t> *corner_state_ = nullptr, *cell_state_ = nullptr;
};

} // namespace valley
} // namespace curved
