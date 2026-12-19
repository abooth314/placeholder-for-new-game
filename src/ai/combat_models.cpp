#include "ai/combat_models.hpp"
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <cmath>
#include <istream>
#include <ostream>
#include <stdexcept>

namespace curved::combat_ai {
namespace {
// A flag in the training mask identifies headers with one additional counter per class.
constexpr std::uint64_t class_mask = (1ULL << classes) - 1;
constexpr std::uint64_t has_update_counts = 1ULL << 63;

struct Range {
    unsigned first, count;
};

struct SharedPartition {
    std::vector<Range> shared, per_class;

    SharedPartition(const NetworkLayout &layout, unsigned private_parameter_count) {
        std::vector<bool> private_weights(layout.base_parameters);
        if (layout.autonomous) {
            for (unsigned i = 0; i < private_weights.size(); ++i)
                private_weights[i] = AutonomousLayout::private_parameter(i);
            if (std::ranges::count(private_weights, true) != private_parameter_count)
                throw std::logic_error("Autonomous class partition is invalid");
            for (unsigned start = 0; start < private_weights.size();) {
                unsigned end = start + 1;
                while (end < private_weights.size() && private_weights[end] == private_weights[start]) ++end;
                (private_weights[start] ? per_class : shared).push_back({start, end - start});
                start = end;
            }
            return;
        }
        const auto mark = [&](unsigned start, unsigned count) { std::fill_n(private_weights.begin() + start, count, true); };
        mark(encode_offset, width * (layout.encoded_features + 1));
        unsigned branch = layout.lstm_offset;
        for (const auto &[expanded, compact] : std::array{
                 std::pair{layout.width, width}, std::pair{layout.extra_width, extra_width},
                 std::pair{layout.extra_width, extra_width}}) {
            const unsigned stride = layout.width + expanded + 1;
            for (unsigned gate = 0; gate < 4; ++gate)
                for (unsigned unit = 0; unit < compact; ++unit) {
                    const unsigned row = branch + (gate * expanded + unit) * stride;
                    mark(row, width);
                    mark(row + layout.width, compact);
                    mark(row + stride - 1, 1);
                }
            branch += 4 * expanded * stride;
        }
        for (unsigned unit = 0; unit < width; ++unit) {
            const unsigned row = layout.decide_offset + unit * (layout.memory_width + 1);
            mark(row, width);
            mark(row + layout.width, extra_width);
            mark(row + layout.width + layout.extra_width, extra_width);
            mark(row + layout.memory_width, 1);
        }
        if (layout.full_complex) {
            // Each class owns the same prefix of residual channels and the
            // corresponding input columns in the projection back to the heads.
            mark(layout.residual_offset, layout.residual_private_width * layout.residual_columns);
            if (layout.gated_residual)
                mark(layout.residual_gate_offset, layout.residual_private_width * layout.residual_columns);
            for (unsigned row = 0; row < layout.width; ++row)
                mark(layout.residual_projection_offset + row * (layout.residual_width + 1),
                     layout.residual_private_width);
        }
        mark(layout.contact_encoder_offset, layout.sense_offset - layout.contact_encoder_offset);
        const auto mark_head = [&](unsigned offset, unsigned rows, unsigned tail) {
            for (unsigned row = 0; row < rows; ++row) {
                const unsigned start = offset + row * (layout.width + tail);
                mark(start, width);
                mark(start + layout.width, tail);
            }
        };
        mark_head(layout.output_offset, actions, 1);
        mark_head(layout.sense_offset, sense_rows, 1);
        mark_head(layout.focus_offset, 2 + layout.contact_columns, 1);
        mark_head(layout.aim_offset, aim_choices, 3);
        if (std::ranges::count(private_weights, true) != private_parameter_count)
            throw std::logic_error("Shared combat model has an invalid class partition");
        for (unsigned start = 0; start < layout.base_parameters;) {
            unsigned end = start + 1;
            while (end < layout.base_parameters && private_weights[end] == private_weights[start])
                ++end;
            (private_weights[start] ? per_class : shared).push_back({start, end - start});
            start = end;
        }
    }
};

template <WeightSet Family>
const SharedPartition &complex_partition() {
    constexpr auto &spec = combat_model(Family);
    constexpr auto &wide = network_layout(spec.size);
    static const SharedPartition layout(wide, wide.base_parameters - spec.shared_parameters() / wide.components());
    return layout;
}

const SharedPartition &partition(NetworkSize size = NetworkSize::Cells384) {
    if (size == NetworkSize::AutonomousComplex)
        return complex_partition<WeightSet::AutonomousComplex>();
    if (size == NetworkSize::FullComplexGated)
        return complex_partition<WeightSet::GrokfastFullComplexGated>();
    if (size == NetworkSize::FullComplexDuel)
        return complex_partition<WeightSet::GrokfastFullComplexDuel>();
    if (size == NetworkSize::FullComplex384)
        return complex_partition<WeightSet::GrokfastFullComplex>();
    constexpr auto &wide = network_layout(NetworkSize::Cells384);
    static const SharedPartition layout(wide, compact_layout.base_parameters);
    return layout;
}

std::vector<float> pack_shared(const ModelWeights &bank, const ModelSpec &spec) {
    std::vector<float> payload;
    payload.reserve(spec.total_parameters());
    const auto &layout = network_layout(spec.size);
    const auto components = layout.components();
    const auto &ranges = partition(spec.size);
    const auto append = [&](std::span<const float> weights, const std::vector<Range> &ranges) {
        for (const auto [first, count] : ranges) {
            const auto values = weights.subspan(first * components, count * components);
            payload.insert(payload.end(), values.begin(), values.end());
        }
    };
    append(bank[0], ranges.shared);
    for (unsigned role = 0; role < classes; ++role) {
        const auto weights = bank[role];
        append(weights, ranges.per_class);
        const auto extra = weights.subspan(layout.base_parameters * components);
        payload.insert(payload.end(), extra.begin(), extra.end());
    }
    return payload;
}

void expand_input_rows(std::span<const float> previous, std::span<float> target, unsigned rows, unsigned components,
                       unsigned stored_columns, unsigned columns) {
    const unsigned old_inputs = stored_columns * components;
    const unsigned new_inputs = columns * components;
    for (unsigned row = 0; row < rows; ++row) {
        const auto from = previous.subspan(row * (old_inputs + components), old_inputs + components);
        auto to = target.subspan(row * (new_inputs + components), new_inputs + components);
        std::ranges::copy(from.first(old_inputs), to.begin());
        std::ranges::fill(to.subspan(old_inputs, new_inputs - old_inputs), 0.f);
        std::ranges::copy(from.last(components), to.begin() + new_inputs);
    }
}

void migrate_weights(std::span<const float> stored, std::span<float> target, const NetworkLayout &stored_layout,
                     const NetworkLayout &layout) {
    const unsigned components = layout.components();
    for (unsigned row = 0; row < layout.width; ++row) {
        const auto from = stored.subspan(row * (stored_layout.encoded_features + 1) * components,
                                        (stored_layout.encoded_features + 1) * components);
        auto to = target.subspan(row * (layout.encoded_features + 1) * components,
                                 (layout.encoded_features + 1) * components);
        std::ranges::fill(to, 0.f);
        const unsigned prefix = stored_layout.complex_aim ? stored_layout.complex_aim_column()
                                                         : stored_layout.terrain_column();
        std::ranges::copy(from.first(prefix * components), to.begin());
        if (stored_layout.perception && stored_layout.complex_aim)
            std::copy_n(from.begin() + stored_layout.complex_aim_column() * components,
                        complex_aim_inputs * components, to.begin() + layout.complex_aim_column() * components);
        if (stored_layout.terrain_sensing)
            std::copy_n(from.begin() + stored_layout.terrain_column() * components, terrain_input_columns * components,
                        to.begin() + layout.terrain_column() * components);
        if (stored_layout.perception)
            std::copy_n(from.begin() + stored_layout.perception_column() * components,
                        stored_layout.perception_columns() * components, to.begin() + layout.perception_column() * components);
        else {
            // These historical columns contained wrapped real yaw values. The
            // new cyclic columns start neutral rather than reinterpreting them.
            if (!stored_layout.duel)
                std::fill_n(to.begin() + TargetYawError * components, components, 0.f);
            std::fill_n(to.begin() + AimYawError * components, components, 0.f);
        }
        if (stored_layout.water_input)
            std::copy_n(from.begin() + stored_layout.water_column() * components,
                        stored_layout.water_columns() * components, to.begin() + layout.water_column() * components);
        std::ranges::copy(from.last(components), to.begin() + layout.encoded_features * components);
    }
    migrate_layers_after_encoder(stored, target, stored_layout, layout);
}

void unpack_shared(std::span<const float> payload, ModelWeights &bank, const ModelSpec &spec,
                   const NetworkLayout &stored_layout, const SharedPartition &ranges) {
    const auto &layout = network_layout(spec.size);
    const auto components = layout.components();
    const bool migrate = stored_layout.parameters != layout.parameters || stored_layout.legacy_fourier;
    const unsigned stored_class_size = stored_layout.weight_words() + (spec.fourier_aim ? fourier_aim_parameters : 0);
    std::vector<float> previous(migrate ? stored_class_size : 0);
    auto from = payload.begin();
    const auto unpack = [&](std::span<float> weights, const std::vector<Range> &ranges) {
        for (const auto [first, count] : ranges) {
            std::copy_n(from, count * components, weights.begin() + first * components);
            from += count * components;
        }
    };
    unpack(migrate ? std::span<float>(previous) : bank[0], ranges.shared);
    if (!migrate)
        publish_shared_weights(bank, 0, spec.size);
    for (unsigned role = 0; role < classes; ++role) {
        const auto weights = migrate ? std::span<float>(previous) : bank[role].first(stored_class_size);
        unpack(weights, ranges.per_class);
        const auto extra = weights.subspan(stored_layout.base_parameters * components);
        std::copy_n(from, extra.size(), extra.begin());
        from += extra.size();
        if (migrate)
            migrate_weights(previous, bank[role], stored_layout, layout);
    }
}

void write_floats(std::ostream &stream, std::span<const float> values) {
    stream.write(reinterpret_cast<const char *>(values.data()), values.size_bytes());
}
} // namespace

ModelWeights::ModelWeights(const ModelSpec &spec, ModelWeightAllocation allocation)
    : storage_(std::in_place_index<2>) {
    if(allocation==ModelWeightAllocation::MetadataOnly) return;
    if(spec.compact()) storage_.emplace<0>();
    else for(auto &weights:storage_.emplace<1>()) weights.resize(spec.parameters_per_class());
}

std::size_t ModelWeights::allocated_float_count() const {
    if(metadata_only()) return 0;
    std::size_t count=0;for(unsigned role=0;role<classes;++role)count+=(*this)[role].size();
    return count;
}

std::span<float> ModelWeights::operator[](unsigned role) {
    require_weights();
    if (auto *models = std::get_if<Models>(&storage_))
        return (*models)[role];
    return std::get<1>(storage_)[role];
}

std::span<const float> ModelWeights::operator[](unsigned role) const {
    require_weights();
    if (const auto *models = std::get_if<Models>(&storage_))
        return (*models)[role];
    return std::get<1>(storage_)[role];
}

std::uint64_t hash_bytes(std::span<const std::byte> bytes, std::uint64_t hash) {
    for (const auto byte : bytes)
        hash = (hash ^ std::to_integer<unsigned char>(byte)) * 1099511628211ULL;
    return hash;
}

std::uint64_t model_digest(const ModelWeights &bank, std::uint64_t hash) {
    if(bank.metadata_only()) throw std::logic_error("External policy identity belongs to its backend, not an empty local bank");
    for (unsigned role = 0; role < classes; ++role)
        hash = hash_bytes(std::as_bytes(bank[role]), hash);
    return hash;
}

bool valid_weights(std::span<const float> weights) { return valid_model_weights(weights,4.f); }
bool valid_model_weights(std::span<const float> weights,float limit) {
    // An ordered comparison rejects NaN and infinity. The reduction can
    // vectorize across the full bank on each accepted replay update.
    bool valid = true;
    for (const float weight : weights)
        valid &= std::abs(weight) <= limit;
    return valid;
}

bool valid_model_weights(std::span<const float> weights,const ModelSpec &spec) {
    if(!spec.typed_clocked()) return valid_model_weights(weights,spec.weight_limit());
    const auto words=spec.parameters_per_class();
    if(weights.size()!=words && weights.size()!=spec.total_parameters()) return false;
    bool valid=true;
    for(std::size_t first=0;first<weights.size();first+=words) {
        const auto bank=weights.subspan(first,words);
        for(unsigned layer=0;layer<7;++layer) {
            const auto &matrix=typed_graph.matrices[layer];
            for(unsigned row=0;row<matrix.rows;++row) {
                const auto start=2*(matrix.weights+row*(matrix.columns+1));
                valid &= valid_model_weights(bank.subspan(start,2*matrix.columns),spec.weight_limit());
                // b_raw = b_centered - W*mean can grow while preserving the
                // exact same affine function near the feature mean. Applying
                // the coefficient limit to it stalls otherwise valid updates.
                valid &= std::isfinite(bank[start+2*matrix.columns]) &&
                         std::isfinite(bank[start+2*matrix.columns+1]);
            }
        }
        const auto heads=2*typed_graph.matrices[7].weights;
        valid &= valid_model_weights(bank.subspan(heads),spec.weight_limit());
    }
    return valid;
}

void migrate_layers_after_encoder(std::span<const float> stored, std::span<float> target, const NetworkLayout &stored_layout,
                                  const NetworkLayout &layout) {
    const unsigned components = layout.components();
    const auto copy_section = [&](unsigned start, unsigned end, unsigned destination) {
        const auto first = start * components;
        const auto last = std::min<std::size_t>(end * components, stored.size());
        if (first < last)
            std::ranges::copy(stored.subspan(first, last - first), target.begin() + destination * components);
    };
    copy_section(stored_layout.lstm_offset, stored_layout.contact_encoder_offset, layout.lstm_offset);
    expand_input_rows(stored.subspan(stored_layout.contact_encoder_offset * components),
                      target.subspan(layout.contact_encoder_offset * components), contact_width, components,
                      stored_layout.contact_columns, layout.contact_columns);
    copy_section(stored_layout.effect_encoder_offset, stored_layout.aim_offset, layout.effect_encoder_offset);
    const unsigned focus_words = (layout.contact_columns - stored_layout.contact_columns) * (layout.width + 1) * components;
    std::ranges::fill(target.subspan(layout.aim_offset * components - focus_words, focus_words), 0.f);
    copy_section(stored_layout.aim_offset, stored_layout.base_parameters, layout.aim_offset);
    if (!stored_layout.perception)
        for (unsigned row = 0; row < aim_choices; ++row)
            if ((stored_layout.aim_offset + row * stored_layout.aim_row_size + layout.width + 2) * components <= stored.size())
                std::fill_n(target.begin() + (layout.aim_offset + row * layout.aim_row_size + layout.width + 1) * components,
                            components, 0.f);
    copy_section(stored_layout.base_parameters, stored_layout.base_parameters + stored_layout.complex_parameters,
                 layout.base_parameters);
    if (layout.full_complex)
        copy_section(stored_layout.contact_geometry_offset,
                     stored_layout.contact_geometry_offset + complex_contact_parameters + stored_layout.attention_parameters,
                     layout.contact_geometry_offset);
    if (layout.complex_aim) {
        std::fill(target.begin() + layout.complex_aim_offset * components,
                  target.begin() + layout.terrain_sense_offset * components, 0.f);
        if (stored_layout.complex_aim)
            copy_section(stored_layout.complex_aim_offset,
                         stored_layout.complex_aim_offset + (stored_layout.perception ? ComplexAimHeads : AimLock) *
                                                               (layout.width + 1), layout.complex_aim_offset);
        if (stored_layout.complex_aim && !stored_layout.perception && components == 2)
            for (unsigned column = 0; column <= layout.width; ++column) {
                const unsigned from = 2 * (stored_layout.complex_aim_offset + AimLock * (layout.width + 1) + column);
                const unsigned to = 2 * (layout.complex_aim_offset + PitchLock * (layout.width + 1) + column);
                target[to] = stored[from + 1];
                target[to + 1] = -stored[from];
            }
    }
    if (layout.terrain_sensing) {
        std::fill(target.begin() + layout.terrain_sense_offset * components,
                  target.begin() + layout.search_offset * components, 0.f);
        if (stored_layout.terrain_sensing)
            copy_section(stored_layout.terrain_sense_offset, stored_layout.search_offset, layout.terrain_sense_offset);
    }
    std::fill(target.begin() + layout.search_offset * components, target.begin() + layout.weight_words(), 0.f);
    if (stored_layout.perception)
        copy_section(stored_layout.search_offset, stored_layout.parameters, layout.search_offset);
    if (stored.size() > stored_layout.weight_words())
        std::ranges::copy(stored.subspan(stored_layout.weight_words()), target.begin() + layout.weight_words());
}

std::optional<CheckpointHeader> read_checkpoint_header(std::istream &stream) {
    std::array<std::uint64_t, 4> words{};
    if (!stream.read(reinterpret_cast<char *>(words.data()), sizeof(words)) ||
        (words[3] & ~(class_mask | has_update_counts)))
        return {};
    CheckpointHeader header{words[0], words[1], words[2], words[3], {.trained = words[3] & class_mask}};
    if (words[3] & has_update_counts) {
        auto &updates = header.progress.updates;
        if (!stream.read(reinterpret_cast<char *>(updates.data()), sizeof(updates)))
            return {};
        header.payload_seed = hash_bytes(std::as_bytes(std::span(updates)), header.payload_seed);
    }
    return header;
}

bool read_checkpoint_weights(std::istream &stream, const ModelSpec &spec, ModelWeights &bank,
                             const CheckpointHeader &header) {
    if(bank.metadata_only()) throw std::logic_error("Cannot import coefficients into external inference metadata");
    if (spec.autonomous()) {
        if (header.version != spec.version) return false;
        std::vector<float> payload(spec.total_parameters());
        const auto bytes = std::as_bytes(std::span(payload));
        if (!stream.read(reinterpret_cast<char *>(payload.data()), bytes.size()) ||
            stream.peek() != std::char_traits<char>::eof() ||
            header.digest != hash_bytes(bytes, header.payload_seed) || !valid_model_weights(payload,spec)) return false;
        if (spec.shared)
            unpack_shared(payload, bank, spec, network_layout(spec.size), partition(spec.size));
        else
            for (unsigned role = 0; role < classes; ++role)
                std::ranges::copy(std::span(payload).subspan(role * spec.parameters_per_class(), spec.parameters_per_class()),
                                  bank[role].begin());
        return true;
    }
    const bool legacy = spec.legacy_version && header.version == spec.legacy_version;
    const bool pre_combat = header.version == spec.pre_combat_version;
    const bool current = header.version == spec.version;
    const bool fourier_free = current || header.version == spec.fourier_free_version;
    const bool water = fourier_free || header.version == spec.water_version;
    const bool mounted = water || header.version == spec.mount_version;
    const bool perception = mounted || header.version == spec.perception_version;
    const bool terrain = header.version == spec.terrain_version;
    const bool contact_combat = header.version == spec.contact_combat_version;
    const auto &layout = network_layout(spec.size);
    const bool steering = layout.duel && header.version == spec.steering_version;
    if (!perception && !terrain && !legacy && !pre_combat && !contact_combat && !steering && header.version != spec.own_combat_version)
        return false;

    const bool has_steering = layout.complex_aim && (fourier_free || (layout.duel && (perception || terrain || steering)));
    const bool has_terrain = layout.terrain_sensing && (perception || terrain);
    const unsigned added_columns = (current ? 0 : layout.count_columns()) + (water ? 0 : layout.water_columns()) +
        (mounted ? 0 : perception ? mount_context_features / layout.components() : layout.perception_columns()) +
        (legacy ? 2 : pre_combat ? 1 : 0) +
        (layout.complex_aim ? complex_aim_inputs - (has_steering ?
            (perception ? complex_aim_inputs : legacy_complex_aim_inputs) : 0) : 0) +
        (layout.terrain_sensing && !has_terrain ? terrain_input_columns : 0);
    const unsigned stored_contacts = mounted ? contact_features : perception ? pre_mount_contact_features :
        terrain || steering || contact_combat ? legacy_contact_features : static_cast<unsigned>(ContactCombat);
    const NetworkLayout stored_layout{layout.width, layout.encoded_features - added_columns, layout.complex_input,
                                      layout.full_complex, layout.duel, layout.gated_residual, stored_contacts,
                                      has_steering, has_terrain, perception, mounted, water, layout.full_complex && !fourier_free, current};
    const unsigned stored_class_size = stored_layout.weight_words() + (spec.fourier_aim ? fourier_aim_parameters : 0);
    const unsigned stored_shared_size = spec.shared_parameters() -
        (spec.shared ? (added_columns + contact_features - stored_contacts) * (layout.width - width) * layout.components() : 0);
    std::vector<float> payload(stored_shared_size + classes * (stored_class_size - stored_shared_size));
    const auto bytes = std::as_bytes(std::span(payload));
    if (!stream.read(reinterpret_cast<char *>(payload.data()), bytes.size()) ||
        stream.peek() != std::char_traits<char>::eof() || header.digest != hash_bytes(bytes, header.payload_seed) ||
        !valid_weights(payload))
        return false;
    if (spec.shared) {
        if (!current) {
            const SharedPartition stored_partition(stored_layout,
                stored_layout.base_parameters - stored_shared_size / layout.components());
            unpack_shared(payload, bank, spec, stored_layout, stored_partition);
        } else
            unpack_shared(payload, bank, spec, stored_layout, partition(spec.size));
    } else {
        for (unsigned role = 0; role < classes; ++role) {
            const auto stored = std::span(payload).subspan(role * stored_class_size, stored_class_size);
            if (!current)
                migrate_weights(stored, bank[role], stored_layout, layout);
            else
                std::ranges::copy(stored, bank[role].begin());
        }
    }
    return true;
}

void write_checkpoint(std::ostream &stream, const ModelSpec &spec, const ModelWeights &bank,
                      std::uint64_t compatibility, const CheckpointProgress &progress) {
    if(bank.metadata_only()) throw std::logic_error("Cannot checkpoint external inference metadata");
    const auto flags = progress.trained | has_update_counts;
    const auto updates = std::as_bytes(std::span(progress.updates));
    const auto seed = hash_bytes(updates, flags);
    const auto payload = spec.shared ? pack_shared(bank, spec) : std::vector<float>{};
    const auto digest = spec.shared ? hash_bytes(std::as_bytes(std::span(payload)), seed) : model_digest(bank, seed);
    const std::array header{spec.version, compatibility, digest, flags};
    stream.write(reinterpret_cast<const char *>(header.data()), sizeof(header));
    stream.write(reinterpret_cast<const char *>(updates.data()), updates.size());
    if (spec.shared)
        write_floats(stream, payload);
    else
        for (unsigned role = 0; role < classes; ++role)
            write_floats(stream, bank[role]);
}

void publish_shared_weights(ModelWeights &bank, unsigned source, NetworkSize size) {
    for (unsigned role = 0; role < classes; ++role)
        if (role != source)
            copy_shared_parameters(bank[source], bank[role], size);
}

void copy_shared_parameters(std::span<const float> from, std::span<float> to, NetworkSize size) {
    const auto components = network_layout(size).components();
    for (const auto [first, count] : partition(size).shared)
        std::copy_n(from.begin() + first * components, count * components, to.begin() + first * components);
}

void copy_class_parameters(std::span<const float> from, std::span<float> to, NetworkSize size) {
    const auto &layout = network_layout(size);
    const auto components = layout.components();
    for (const auto [first, count] : partition(size).per_class)
        std::copy_n(from.begin() + first * components, count * components, to.begin() + first * components);
    const auto end = layout.base_parameters * components;
    std::ranges::copy(from.subspan(end), to.begin() + end);
}

void apply_shared_update(std::span<float> online, std::span<const float> candidate) {
    copy_class_parameters(candidate, online);
    // The shared weights see one replay batch per active class in each rotation.
    constexpr float shared_step = 1.f / (classes - 1);
    for (const auto [first, count] : partition().shared)
        for (unsigned i = first; i < first + count; ++i)
            online[i] += shared_step * (candidate[i] - online[i]);
}

void mark_shared_parameters(std::span<std::uint32_t> bits, NetworkSize size) {
    std::ranges::fill(bits, 0);
    for (const auto [first, count] : partition(size).shared)
        for (unsigned i = first; i < first + count; ++i)
            bits[i / 32] |= std::uint32_t{1} << (i % 32);
}
} // namespace curved::combat_ai
