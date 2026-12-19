#include "ai/combat_checkpoints.hpp"
#include "core/path.hpp"
#include <algorithm>
#include <fstream>
#include <memory>
#include <random>
#include <stdexcept>

namespace curved::combat_ai {
namespace {
namespace fs = std::filesystem;
constexpr std::uint64_t v12_checkpoint_version = 0x435741490000000cULL;
constexpr std::uint64_t v11_checkpoint_version = 0x435741490000000bULL;
constexpr std::uint64_t v10_checkpoint_version = 0x435741490000000aULL;
constexpr std::uint64_t v9_checkpoint_version = 0x4357414900000009ULL;
constexpr std::uint64_t v8_checkpoint_version = 0x4357414900000008ULL;
constexpr std::uint64_t v7_checkpoint_version = 0x4357414900000007ULL;
constexpr std::uint64_t v6_checkpoint_version = 0x4357414900000006ULL;
constexpr std::uint64_t v5_checkpoint_version = 0x4357414900000005ULL;
constexpr std::uint64_t v4_checkpoint_version = 0x4357414900000004ULL;
constexpr NetworkLayout v12_layout{.width = width, .encoded_features = contact_context_offset, .contact_columns = ContactCombat};

std::uint64_t profile_hash(const Profiles &profiles, std::uint64_t hash) {
    for (const auto &profile : profiles) {
        hash = hash_bytes(std::as_bytes(std::span(profile.base)), hash);
        hash = hash_bytes(std::as_bytes(std::span(profile.intents).first(profile_action_count(profile))), hash);
    }
    return hash;
}

template <class StoredModels>
bool read_checkpoint(std::ifstream &stream, StoredModels &weights, const CheckpointHeader &header) {
    return stream.read(reinterpret_cast<char *>(weights.data()), sizeof(weights)) &&
           stream.peek() == std::char_traits<char>::eof() &&
           header.digest == hash_bytes(std::as_bytes(std::span(weights)), header.payload_seed) &&
           std::all_of(weights.begin(), weights.end(), valid_weights);
}

template <unsigned OldScalars, unsigned OldParameters, bool HasAim = false>
bool load_recent(std::ifstream &stream, const CheckpointHeader &header, Models &models) {
    constexpr unsigned old_encoded = OldScalars + 2 * contact_width + effect_groups * effect_width;
    constexpr NetworkLayout old_layout{.width = width, .encoded_features = old_encoded, .contact_columns = ContactCombat};
    constexpr auto stored_end = HasAim ? OldParameters : std::min(OldParameters, old_layout.aim_offset);
    static_assert(stored_end >= old_layout.effect_encoder_offset);
    auto previous = std::make_unique<std::array<std::array<float, OldParameters>, classes>>();
    if (!read_checkpoint(stream, *previous, header))
        return false;
    for (unsigned model = 0; model < classes; ++model) {
        const auto &old = (*previous)[model];
        auto &next = models[model];
        for (unsigned row = 0; row < width; ++row) {
            const auto *from = old.data() + row * (old_encoded + 1);
            auto *to = next.data() + row * (encoded_features + 1);
            std::copy_n(from, OldScalars, to);
            if constexpr (OldScalars < scalar_features)
                std::fill(to + TargetYawError, to + scalar_features, 0.f);
            std::copy_n(from + OldScalars, old_encoded - OldScalars, to + scalar_features);
            std::fill(to + contact_context_offset, to + encoded_features, 0.f);
            to[TargetYawError] = to[AimYawError] = 0.f;
            to[encoded_features] = from[old_encoded];
        }
        migrate_layers_after_encoder(std::span(old).first(stored_end), next, old_layout, compact_layout);
    }
    return true;
}

static_assert(v12_layout.parameters == 30356);
static_assert(v12_layout.aim_offset + width + 1 == 30074);
static_assert(v12_layout.aim_offset - width * (scalar_features - TargetYawError) == 29977);
static_assert(v12_layout.focus_offset - width * (scalar_features - TargetYawError) == 27865);

// Keep the previous migrations for fields introduced through v7. The v8
// inputs retain their randomized initialization in every migration.
template <unsigned Scalars, unsigned ContactFeatures, bool OwnEffects = false>
bool load_legacy(std::ifstream &stream, const CheckpointHeader &header, Models &models) {
    constexpr unsigned own_effect_columns = OwnEffects ? 2 * effect_width : 0;
    constexpr unsigned old_encoded = Scalars + 2 * contact_width + own_effect_columns;
    constexpr unsigned old_lstm = width * (old_encoded + 1);
    constexpr unsigned old_decide = old_lstm + 4 * width * (2 * width + 1);
    constexpr unsigned old_output = old_decide + width * (width + 1);
    constexpr unsigned old_contacts = old_output + actions * (width + 1);
    constexpr unsigned old_effects = old_contacts + contact_width * (ContactFeatures + 1);
    constexpr unsigned old_parameters = old_effects + own_effect_columns / 2 * (EffectFeatures + 1);
    using StoredModels = std::array<std::array<float, old_parameters>, classes>;
    static_assert(Scalars < scalar_features && ContactFeatures <= contact_features);
    auto previous = std::make_unique<StoredModels>();
    if (!read_checkpoint(stream, *previous, header))
        return false;
    for (unsigned model = 0; model < classes; ++model) {
        const auto &old = (*previous)[model];
        auto &next = models[model];
        for (unsigned row = 0; row < width; ++row) {
            const auto *from = old.data() + row * (old_encoded + 1);
            auto *to = next.data() + row * (encoded_features + 1);
            std::copy_n(from, Scalars, to);
            std::fill(to + Scalars, to + RuneHoldRemaining, 0.f);
            std::fill(to + TargetYawError, to + scalar_features, 0.f);
            std::fill(to + scalar_features, to + encoded_features, 0.f);
            std::copy_n(from + Scalars, 2 * contact_width + own_effect_columns, to + scalar_features);
            to[TargetYawError] = to[AimYawError] = 0.f;
            to[encoded_features] = from[old_encoded];
        }
        std::copy_n(old.begin() + old_lstm, old_decide - old_lstm, next.begin() + lstm_offset);
        for (unsigned row = 0; row < width; ++row) {
            const auto *from = old.data() + old_decide + row * (width + 1);
            auto *to = next.data() + decide_offset + row * (memory_width + 1);
            std::copy_n(from, width, to);
            std::fill(to + width, to + memory_width, 0.f);
            to[memory_width] = from[width];
        }
        std::copy_n(old.begin() + old_output, old_contacts - old_output, next.begin() + output_offset);
        for (unsigned row = 0; row < contact_width; ++row) {
            const auto *from = old.data() + old_contacts + row * (ContactFeatures + 1);
            auto *to = next.data() + contact_encoder_offset + row * (contact_features + 1);
            std::fill_n(to, contact_features, 0.f);
            std::copy_n(from, ContactFeatures, to);
            to[contact_features] = from[ContactFeatures];
        }
        if constexpr (OwnEffects)
            std::copy(old.begin() + old_effects, old.end(), next.begin() + effect_encoder_offset);
    }
    return true;
}

static_assert(EnemyFacingSide == 132 && CoverHere == 133 && FacingSide == 60 && Summoned == 61 && OwnFaction == 155);

bool checkpoint_present(const fs::path &path) {
    std::error_code error;
    const auto entry = fs::symlink_status(filesystem_io_path(path), error);
    if (error && error != std::errc::no_such_file_or_directory)
        throw fs::filesystem_error("Could not inspect combat checkpoint", path, error);
    return fs::exists(entry);
}
} // namespace

void initialize_model_weights(WeightSet weights, ModelWeights &bank, std::optional<std::uint32_t> initialization_seed,
                              TypedActivation dense_activation) {
    const auto &spec = combat_model(weights);
    if(dense_activation!=TypedActivation::Mixed && !spec.typed_clocked())
        throw std::invalid_argument("Dense activation initialization overrides require Autonomous Typed Clocked");
    const unsigned seed = initialization_seed ? *initialization_seed : spec.typed_clocked() ? std::random_device{}() :
        spec.grokfast && !spec.autonomous() ? 79481U : 12371U;
    const auto &layout = network_layout(spec.size);
    for (unsigned i = 0; i < classes; ++i) {
        const auto class_seed = seed + i * 983U;
        if (spec.typed_clocked())
            initialize_typed_weights(bank[i], class_seed,dense_activation);
        else if (spec.autonomous())
            initialize_autonomous_weights(bank[i], class_seed);
        else if (layout.full_complex)
            initialize_complex_weights(spec.size, bank[i], class_seed);
        else
            initialize_cpu_weights(spec.size, bank[i].first(layout.parameters), class_seed);
        if (spec.fourier_aim)
            initialize_fourier_aim(bank[i].subspan(layout.parameters), class_seed);
    }
    // Matched fresh experiments start byte-identically to the baseline. This
    // initial copy ties no storage and is never used to publish independent updates.
    if (spec.shared || (spec.autonomous() && !spec.typed_clocked()))
        publish_shared_weights(bank, 0, spec.size);
}

fs::path existing_model_checkpoint(const fs::path &path, WeightSet weights) {
    if (path.empty() || checkpoint_present(path))
        return path;
    if (combat_model(weights).compact()) {
        for (unsigned version = combat_model(weights).version & 0xff; version >= 4; --version) {
            const auto legacy = path.parent_path() / ("classes-v" + std::to_string(version) + ".bin");
            if (checkpoint_present(legacy))
                return legacy;
        }
    } else {
        auto name = path.stem().string();
        const auto current_suffix = "-v" + std::to_string(checkpoint_revision);
        if (const auto suffix = name.rfind(current_suffix); suffix != std::string::npos && suffix + current_suffix.size() == name.size()) {
            name.resize(suffix);
            for (const auto version : {20, 19, 18, 17}) {
                const auto previous = path.parent_path() / (name + "-v" + std::to_string(version) + ".bin");
                if (checkpoint_present(previous))
                    return previous;
            }
            const auto legacy = path.parent_path() / (name + ".bin");
            if (checkpoint_present(legacy))
                return legacy;
        }
    }
    return {};
}

std::optional<CheckpointContents> read_model_checkpoint(const fs::path &path, const Profiles &profiles,
                                                        WeightSet weights, ModelWeights &bank) {
    const auto &spec = combat_model(weights);
    std::ifstream stream(filesystem_io_path(path), std::ios::binary);
    const auto header = read_checkpoint_header(stream);
    if (!header || header->compatibility != profile_hash(profiles, header->version))
        return {};
    const CheckpointContents result{header->version, header->progress};
    if (read_checkpoint_weights(stream, spec, bank, *header))
        return result;
    if (!spec.compact())
        return {};

    auto &models = bank.compact();
    bool loaded = false;
    switch (result.version) {
    case v12_checkpoint_version:
    case v11_checkpoint_version:
        loaded = load_recent<scalar_features, 30356, true>(stream, *header, models);
        break;
    case v10_checkpoint_version:
        loaded = load_recent<scalar_features, 30074>(stream, *header, models);
        break;
    case v9_checkpoint_version:
        loaded = load_recent<TargetYawError, 29977>(stream, *header, models);
        break;
    case v8_checkpoint_version:
        loaded = load_recent<TargetYawError, 27865>(stream, *header, models);
        break;
    case v7_checkpoint_version:
        loaded = load_recent<RuneHoldRemaining, 25913>(stream, *header, models);
        break;
    case v6_checkpoint_version:
        loaded = load_legacy<OwnFaction, Summoned, true>(stream, *header, models);
        break;
    case v5_checkpoint_version:
        loaded = load_legacy<133, 61>(stream, *header, models);
        break;
    case v4_checkpoint_version:
        loaded = load_legacy<132, 60>(stream, *header, models);
        break;
    }
    return loaded ? std::optional{result} : std::nullopt;
}

void save_model_checkpoint(const fs::path &path, const Profiles &profiles, WeightSet weights,
                           const ModelWeights &bank, const CheckpointProgress &progress) {
    const auto &spec = combat_model(weights);
    const auto destination = filesystem_io_path(path);
    if (!destination.parent_path().empty())
        fs::create_directories(destination.parent_path());
    const auto temp = destination.parent_path() / ("checkpoint-" + std::to_string(std::random_device{}()) + ".tmp");
    try {
        std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
        write_checkpoint(stream, spec, bank, profile_hash(profiles, spec.version), progress);
        stream.close();
        if (!stream)
            throw std::runtime_error("Checkpoint write failed");
        fs::rename(temp, destination);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw;
    }
}
} // namespace curved::combat_ai
