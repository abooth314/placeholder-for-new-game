#pragma once
#include <filesystem>
namespace curved {
struct Catalog;
namespace valley {
// Six actor-free isolated fixture views. Catalog must already contain candidate visuals.
void capture_source_candidates(const Catalog &catalog, const std::filesystem::path &assets,
                               const std::filesystem::path &output);
}
}
