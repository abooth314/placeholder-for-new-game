#pragma once
#include <filesystem>

namespace curved::valley {
struct Battlefield;
void write_atlas(const Battlefield &field, const std::filesystem::path &path);
} // namespace curved::valley
