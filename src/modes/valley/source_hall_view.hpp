#pragma once
#include <filesystem>

namespace curved {
struct Catalog;
namespace valley {
// Actor-free source structure views, in an isolated hidden/silent runtime.
void capture_source_halls(const Catalog &catalog, const std::filesystem::path &assets,
                          const std::filesystem::path &output);
}
}
