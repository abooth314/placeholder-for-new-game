#pragma once
#include <filesystem>
namespace curved {
class World;
struct Camera;
} // namespace curved
namespace curved::cinderlock {
struct Battlefield;
void write_placement_audit(const std::filesystem::path &output, const Battlefield &field, const World &world,
                           const Camera *view = nullptr, int width = 0, int height = 0);
} // namespace curved::cinderlock
