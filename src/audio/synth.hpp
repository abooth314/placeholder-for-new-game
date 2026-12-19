#pragma once
#include "content/catalog.hpp"
#include <filesystem>
#include <map>
#include <span>
#include <vector>
namespace curved {
inline constexpr int audio_rate = 48000;
std::vector<float> synthesize(const SoundRecipe &recipe, std::uint32_t seed);
void write_audio_demo(const Catalog &catalog, const std::filesystem::path &path);
void write_pcm16_wave(const std::filesystem::path &path, std::span<const std::int16_t> data, unsigned channels);
} // namespace curved
