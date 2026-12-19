#pragma once

#include <filesystem>

namespace curved {
struct Catalog;
namespace valley {
// Isolated, ground-only diagnostic. Creates its own hidden runtime and does
// not read player profiles or construct the active Valley battlefield.
void capture_source_survey(const Catalog &catalog, const std::filesystem::path &assets,
                           const std::filesystem::path &output);
}
}
