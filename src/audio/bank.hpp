#pragma once
#include "audio/recipes.hpp"
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace curved {
enum class AudioPlacement { Point, Moving, Area, Listener };
struct AudioClip {
    std::vector<float> samples;
    AudioPlacement placement = AudioPlacement::Point;
    bool loop = false;
    std::uint64_t recipe_fingerprint = 0;
    float rate_spread = 0;
};
using AudioBank = std::map<std::string, AudioClip, std::less<>>;
AudioBank load_audio_bank(const std::filesystem::path &assets, std::string_view prefix = {});
AudioBank synthesize_audio_bank(const AudioBankRecipes &, const AudioBank *reuse = nullptr,
                                std::string_view prefix = {});
} // namespace curved
