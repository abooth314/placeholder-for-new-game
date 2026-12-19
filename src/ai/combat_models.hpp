#pragma once
#include "ai/combat_network.hpp"
#include <iosfwd>
#include <cstddef>
#include <stdexcept>
#include <optional>
#include <variant>

namespace curved::combat_ai {
using Models = std::array<Weights, classes>;
inline constexpr unsigned checkpoint_revision = 21;
inline constexpr char checkpoint_filename[] = "classes-v21.bin";

struct ModelSpec {
    const char *name;
    NetworkSize size;
    const char *filename;
    std::uint64_t legacy_version;
    bool grokfast = false;
    bool shared = false;
    bool fourier_aim = false;
    std::uint64_t pre_combat_version = legacy_version + (size == NetworkSize::Compact ? 1ULL : 0x80000000ULL);
    std::uint64_t own_combat_version = pre_combat_version + (size == NetworkSize::Compact ? 1ULL : 0x100000000ULL);
    std::uint64_t contact_combat_version = own_combat_version + (size == NetworkSize::Compact ? 1ULL : 0x100000000ULL);
    std::uint64_t steering_version = contact_combat_version + (network_layout(size).duel ? 0x100000000ULL : 0);
    std::uint64_t terrain_version = steering_version + (network_layout(size).terrain_sensing ? 0x100000000ULL : 0);
    std::uint64_t perception_version = terrain_version + (size == NetworkSize::Compact ? 1ULL : 0x10000000000ULL);
    std::uint64_t mount_version = perception_version + (size == NetworkSize::Compact ? 1ULL : 0x1000000000000ULL);
    std::uint64_t water_version = mount_version + (size == NetworkSize::Compact ? 1ULL : 0x10000000000000ULL);
    std::uint64_t fourier_free_version = water_version + (network_layout(size).full_complex ? 0x100000000000000ULL : 0);
    std::uint64_t version = fourier_free_version + (size == NetworkSize::Compact ? 2ULL : 0x200000000000000ULL);

    constexpr bool compact() const { return size == NetworkSize::Compact; }
    constexpr bool gpu_required() const { return network_layout(size).full_complex; }
    constexpr bool autonomous() const { return network_layout(size).autonomous; }
    constexpr bool typed_clocked() const { return size == NetworkSize::AutonomousTypedClocked; }
    constexpr float weight_limit() const { return autonomous() ? 8.f : 4.f; }
    constexpr bool gpu_supported() const { return autonomous() || compact() || (!fourier_aim && network_layout(size).memory_width == 384); }
    constexpr bool seeded_from_shared() const { return fourier_aim || network_layout(size).complex_parameters != 0; }
    // Autonomous replay uses its own fixed 0.0005 update in DirectCompute.
    // Keep the legacy scale identical across autonomous ownership variants too.
    constexpr float learning_rate_scale() const { return (shared || autonomous()) ? .35f : 1.f; }
    constexpr unsigned parameters_per_class() const {
        return network_layout(size).weight_words() + (fourier_aim ? fourier_aim_parameters : 0);
    }
    constexpr unsigned shared_parameters() const {
        if (autonomous()) return shared ? 2 * AutonomousLayout::shared_coefficients : 0;
        const auto &layout = network_layout(size);
        const unsigned residual_private = layout.residual_private_width *
            (layout.residual_columns * (1 + layout.gated_residual) + layout.width);
        const int encoder_private = static_cast<int>(width) *
            (static_cast<int>(layout.encoded_features) - static_cast<int>(compact_layout.encoded_features));
        return shared ? (layout.base_parameters - compact_layout.base_parameters - residual_private - encoder_private) *
                            layout.components() : 0;
    }
    constexpr unsigned private_parameters() const { return parameters_per_class() - shared_parameters(); }
    constexpr unsigned total_parameters() const { return shared_parameters() + classes * private_parameters(); }
};

inline constexpr std::array<ModelSpec, weight_set_names.size()> combat_models{{
    {"Standard", NetworkSize::Compact, checkpoint_filename, 0x435741490000000dULL},
    {"Grokfast", NetworkSize::Compact, checkpoint_filename, 0x435741490000000dULL, true},
    {"Standard", NetworkSize::Cells96, "classes-57k-v21.bin", 0x435753430030180cULL},
    {"Standard", NetworkSize::Cells128, "classes-93k-v21.bin", 0x435753430040200cULL},
    {"Wide", NetworkSize::Cells384, "classes-673k-v21.bin", 0x43574d4c00c0600dULL},
    {"Grokfast Shared", NetworkSize::Cells384, "classes-858k-v21.bin", 0x4357415300c06001ULL, true, true},
    {"Grokfast Shared Fourier Aim", NetworkSize::Cells384, "classes-fourier-aim-v21.bin", 0x4357415300c06002ULL,
     true, true, true},
    {"Grokfast Complex Cartesian", NetworkSize::ComplexCartesian384, "classes-complex-cartesian-v21.bin", 0x4357415300c06003ULL,
     true, true},
    {"Grokfast Complex Bearing", NetworkSize::ComplexBearing384, "classes-complex-bearing-v21.bin", 0x4357415300c06004ULL,
     true, true},
    {.name = "Grokfast Full Complex", .size = NetworkSize::FullComplex384, .filename = "classes-full-complex-v21.bin",
     .legacy_version = 0, .grokfast = true, .shared = true, .pre_combat_version = 0x4357435800000001ULL},
    {.name = "Grokfast Full Complex Duel", .size = NetworkSize::FullComplexDuel, .filename = "classes-full-complex-duel-v21.bin",
     .legacy_version = 0, .grokfast = true, .shared = true, .pre_combat_version = 0x4357435800000002ULL},
    {.name = "Grokfast Full Complex Gated", .size = NetworkSize::FullComplexGated, .filename = "classes-full-complex-gated-v21.bin",
     .legacy_version = 0, .grokfast = true, .shared = true, .pre_combat_version = 0x4357435800000003ULL},
    {.name = "Autonomous Complex", .size = NetworkSize::AutonomousComplex, .filename = "autonomous-complex-v1.bin",
     .legacy_version = 0, .shared = true, .pre_combat_version = 0x4357415554000001ULL,
     .version = 0x4357415554000001ULL},
    {.name = "Autonomous Complex Independent", .size = NetworkSize::AutonomousComplex,
     .filename = "autonomous-complex-independent-v1.bin", .legacy_version = 0,
     .pre_combat_version = 0x4357415554000002ULL, .version = 0x4357415554000002ULL},
    {.name = "Autonomous Complex Independent Grokfast", .size = NetworkSize::AutonomousComplex,
     .filename = "autonomous-complex-independent-grokfast-v1.bin", .legacy_version = 0, .grokfast = true,
     .pre_combat_version = 0x4357415554000003ULL, .version = 0x4357415554000003ULL},
    {.name = "Autonomous Typed Clocked", .size = NetworkSize::AutonomousTypedClocked,
     .filename = "autonomous-typed-clocked-v1.bin", .legacy_version = 0, .grokfast = true,
     .pre_combat_version = 0x4357545950450001ULL, .version = 0x4357545950450001ULL},
}};
constexpr const ModelSpec &combat_model(WeightSet weights) {
    return combat_models[static_cast<unsigned>(weights)];
}
static_assert(combat_model(WeightSet::Standard).parameters_per_class() == 35317);
static_assert(combat_model(WeightSet::Standard57k).parameters_per_class() == 64069);
static_assert(combat_model(WeightSet::Standard93k).parameters_per_class() == 101525);
static_assert(combat_model(WeightSet::Wide673k).parameters_per_class() == 699157);
static_assert(combat_model(WeightSet::Grokfast858k).total_parameters() == 987859);
static_assert(combat_model(WeightSet::GrokfastFourierAim).total_parameters() == 988419);
static_assert(combat_model(WeightSet::GrokfastComplexCartesian).total_parameters() == 989539);
static_assert(combat_model(WeightSet::GrokfastComplexBearing).total_parameters() == 989539);
static_assert(combat_model(WeightSet::GrokfastFullComplex).total_parameters() == 2710098);
static_assert(combat_model(WeightSet::GrokfastFullComplexDuel).total_parameters() == 24524994);
static_assert(combat_model(WeightSet::GrokfastFullComplexGated).total_parameters() == 36626242);
static_assert(AutonomousLayout::parameters == 6437491);
static_assert(AutonomousLayout::shared_coefficients == 5458560);
static_assert(AutonomousLayout::private_coefficients == 978931);
static_assert(combat_model(WeightSet::AutonomousComplexIndependent).shared_parameters() == 0);
static_assert(combat_model(WeightSet::AutonomousComplexIndependent).total_parameters() == 90124874);
static_assert(combat_model(WeightSet::AutonomousComplexIndependentGrokfast).total_parameters() == 90124874);

enum class ModelWeightAllocation { Allocate, MetadataOnly };

class ModelWeights {
  public:
    explicit ModelWeights(const ModelSpec &spec, ModelWeightAllocation allocation=ModelWeightAllocation::Allocate);
    bool metadata_only() const { return std::holds_alternative<std::monostate>(storage_); }
    std::size_t allocated_float_count() const;
    Models &compact() { require_weights(); return std::get<Models>(storage_); }
    const Models &compact() const { require_weights(); return std::get<Models>(storage_); }
    std::span<float> operator[](unsigned role);
    std::span<const float> operator[](unsigned role) const;

  private:
    void require_weights() const { if(metadata_only()) throw std::logic_error("External inference metadata has no inspectable coefficients"); }
    std::variant<Models, std::array<std::vector<float>, classes>, std::monostate> storage_;
};

std::uint64_t hash_bytes(std::span<const std::byte> bytes, std::uint64_t hash = 14695981039346656037ULL);
std::uint64_t model_digest(const ModelWeights &bank, std::uint64_t hash = 14695981039346656037ULL);
bool valid_weights(std::span<const float> weights);
bool valid_model_weights(std::span<const float> weights, float limit);
// Typed core biases include the centered optimizer's W*mean compensation.
// Validate them in their raw coordinates without imposing the coefficient cap.
bool valid_model_weights(std::span<const float> weights, const ModelSpec &spec);
void migrate_layers_after_encoder(std::span<const float> stored, std::span<float> target, const NetworkLayout &stored_layout,
                                  const NetworkLayout &layout);

struct CheckpointProgress {
    std::uint64_t trained = 0;
    std::array<std::uint64_t, classes> updates{};
};

struct CheckpointHeader {
    std::uint64_t version, compatibility, digest, payload_seed;
    CheckpointProgress progress;
};

std::optional<CheckpointHeader> read_checkpoint_header(std::istream &stream);
bool read_checkpoint_weights(std::istream &stream, const ModelSpec &spec, ModelWeights &bank,
                             const CheckpointHeader &header);
void write_checkpoint(std::ostream &stream, const ModelSpec &spec, const ModelWeights &bank,
                      std::uint64_t compatibility, const CheckpointProgress &progress);

// The shared checkpoint stores only one copy of the added recurrent weights.
void publish_shared_weights(ModelWeights &bank, unsigned source, NetworkSize size = NetworkSize::Cells384);
void copy_shared_parameters(std::span<const float> from, std::span<float> to, NetworkSize size = NetworkSize::Cells384);
void copy_class_parameters(std::span<const float> from, std::span<float> to, NetworkSize size = NetworkSize::Cells384);
void apply_shared_update(std::span<float> online, std::span<const float> candidate);
void mark_shared_parameters(std::span<std::uint32_t> bits, NetworkSize size = NetworkSize::Cells384);
} // namespace curved::combat_ai
