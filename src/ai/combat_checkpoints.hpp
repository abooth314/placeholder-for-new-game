#pragma once
#include "ai/combat_models.hpp"
#include "ai/combat_profiles.hpp"
#include "ai/typed_activations.hpp"
#include <filesystem>
#include <optional>

namespace curved::combat_ai {
struct CheckpointContents {
    std::uint64_t version;
    CheckpointProgress progress;
};

void initialize_model_weights(WeightSet weights, ModelWeights &bank, std::optional<std::uint32_t> seed = {},
                              TypedActivation dense_activation = TypedActivation::Mixed);
std::filesystem::path existing_model_checkpoint(const std::filesystem::path &path, WeightSet weights);
std::optional<CheckpointContents> read_model_checkpoint(const std::filesystem::path &path, const Profiles &profiles,
                                                        WeightSet weights, ModelWeights &bank);
void save_model_checkpoint(const std::filesystem::path &path, const Profiles &profiles, WeightSet weights,
                           const ModelWeights &bank, const CheckpointProgress &progress);
} // namespace curved::combat_ai
