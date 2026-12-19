#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace curved {
// Validated editable recipes. JSON stays at preparation/synthesis boundaries;
// no live mixer opens pack files. Each cue retains its own patch namespace.
struct AudioCueRecipe {
    std::string definition;
    std::shared_ptr<const std::map<std::string, std::string, std::less<>>> patches;
    std::uint64_t fingerprint = 0;
    bool replace_legacy = false;
    std::string source_pack;
};
struct AudioBankRecipes {
    std::map<std::string, AudioCueRecipe, std::less<>> cues;
};
void merge_audio_bank_recipes(AudioBankRecipes &, std::string_view patches, std::string_view cues,
                              bool replace, bool mount_format = false, std::string_view source_pack = {});
} // namespace curved
