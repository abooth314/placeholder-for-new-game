#include "world/sight_table.hpp"
#include "world/structure.hpp"
#include "world/terrain.hpp"
#include <algorithm>
#include <cmath>

namespace curved {
namespace {
constexpr unsigned cell_bits = 8, cell_count = 1U << cell_bits;
constexpr unsigned cell_mask = cell_count - 1;
constexpr unsigned endpoint_bits = 3 * cell_bits, endpoint_mask = (1U << endpoint_bits) - 1;
constexpr std::uint64_t coarse_tag = 1ULL << (2 * endpoint_bits + 1);
constexpr std::size_t table_size = 1U << 16;
constexpr std::size_t bucket_ways = 4;
constexpr std::size_t rows_per_tick = 12;
// Dimensionless cell sizes in the Klein ball. At L=48 m near the origin
// the fine cells are 0.375 m across and 0.094 m tall.
constexpr double cell_width = 1. / 128, cell_height = 1. / 512;
constexpr std::array widths{cell_width, cell_height, cell_width};

std::uint64_t region_pair(h3::Vec from, h3::Vec to, bool coarse) {
    const double scale = coarse ? 4. : 1.;
    const auto cell = [scale](h3::Vec p) -> unsigned {
        const auto x = p.x / p.t, y = p.y / p.t, z = p.z / p.t;
        if (std::abs(x) >= .995 || std::abs(y) >= .24 * scale || std::abs(z) >= .995 || x * x + y * y + z * z >= .994)
            return endpoint_mask;
        const auto index = [scale](double v, double width) {
            return static_cast<unsigned>(v / (width * scale) + cell_count / 2.);
        };
        return (index(x, cell_width) << (2 * cell_bits)) | (index(y, cell_height) << cell_bits) | index(z, cell_width);
    };
    const unsigned a = cell(from), b = cell(to);
    if (a == endpoint_mask || b == endpoint_mask)
        return 0;
    const auto pair = 1 + ((static_cast<std::uint64_t>(std::min(a, b)) << endpoint_bits) | std::max(a, b));
    return coarse ? pair | coarse_tag : pair;
}

SightVolume volume_for(unsigned cell, bool coarse) {
    constexpr double guard = 2e-8;
    SightVolume volume;
    for (unsigned axis = 0; axis < widths.size(); ++axis) {
        const unsigned shift = (2 - axis) * cell_bits;
        const auto centre = static_cast<int>((cell >> shift) & cell_mask) - static_cast<int>(cell_count / 2);
        const double width = widths[axis] * (coarse ? 4. : 1.);
        volume.low[axis] = centre * width - guard;
        volume.high[axis] = (centre + 1) * width + guard;
    }
    return volume;
}

std::size_t table_index(std::uint64_t key) {
    auto hash = (key ^ (key >> 33)) * 0xff51afd7ed558ccdULL;
    hash = (hash ^ (hash >> 33)) * 0xc4ceb9fe1a85ec53ULL;
    return (hash ^ (hash >> 33)) & (table_size - bucket_ways);
}

std::uint8_t bit_at(std::size_t index) {
    return static_cast<std::uint8_t>(1U << (index % 8));
}

std::size_t find_slot(std::span<const std::uint64_t> keys, std::uint64_t key) {
    const auto bucket = table_index(key);
    if (!keys.empty())
        for (std::size_t i = bucket; i < bucket + bucket_ways; ++i)
            if (keys[i] == key)
                return i;
    return table_size;
}
} // namespace

SightTable::Result SightTable::lookup(const h3::Space &space, h3::Vec from, h3::Vec to, std::uint64_t revision) const {
    if (!space.hyperbolic() || keys_.empty())
        return {};
    auto coarse = lookup(region_pair(from, to, true), revision);
    if (coarse.clear() || coarse.blocked())
        return coarse;
    const auto fine = lookup(region_pair(from, to, false), revision);
    if (coarse.terrain == SightCoverage::Unknown)
        coarse.terrain = fine.terrain;
    if (coarse.structures == SightCoverage::Unknown)
        coarse.structures = fine.structures;
    return coarse;
}

SightTable::Result SightTable::lookup(std::uint64_t key, std::uint64_t revision) const {
    const auto index = find_slot(keys_, key);
    if (!key || index == table_size)
        return {};
    const auto &flags = flags_[index / 8];
    const auto bit = bit_at(index);
    const auto coverage = [bit](std::uint8_t clear, std::uint8_t blocked) {
        if (clear & bit)
            return SightCoverage::Clear;
        if (blocked & bit)
            return SightCoverage::Blocked;
        return SightCoverage::Unknown;
    };
    return {coverage(flags.terrain_clear, flags.terrain_blocked),
            structure_revision_ == revision ? coverage(flags.structures_clear, flags.structures_blocked)
                                            : SightCoverage::Unknown};
}

void SightTable::queue(const h3::Space &space, h3::Vec from, h3::Vec to, std::uint64_t revision) {
    if (pending_.size() == rows_per_tick || !space.hyperbolic())
        return;
    if (!queue(region_pair(from, to, true), revision))
        queue(region_pair(from, to, false), revision);
}

bool SightTable::queue(std::uint64_t key, std::uint64_t revision) {
    if (!key)
        return false;
    const auto index = find_slot(keys_, key);
    if (index != table_size) {
        const auto &flags = flags_[index / 8];
        const auto bit = bit_at(index);
        if ((flags.terrain_blocked & bit) || (structure_revision_ == revision && (flags.structures_checked & bit)))
            return false;
    }
    if (std::find(pending_.begin(), pending_.end(), key) == pending_.end())
        pending_.push_back(key);
    return true;
}

void SightTable::compile(const Terrain &terrain, const StructureIndex &structures, std::uint64_t revision,
                         std::uint64_t tick) {
    if (pending_.empty())
        return;
    if (keys_.empty()) {
        keys_.resize(table_size);
        flags_.resize(table_size / 8);
    }
    if (structure_revision_ != revision) {
        for (auto &flags : flags_) {
            flags.structures_clear = 0;
            flags.structures_blocked = 0;
            flags.structures_checked = 0;
        }
        structure_revision_ = revision;
    }
    for (const auto key : pending_) {
        auto index = find_slot(keys_, key);
        if (index == table_size) {
            const auto bucket = table_index(key);
            const auto entries = std::span(keys_).subspan(bucket, bucket_ways);
            const auto empty = std::find(entries.begin(), entries.end(), 0);
            index = bucket + (empty == entries.end() ? (tick + compiled_) % bucket_ways : empty - entries.begin());
        }
        auto &flags = flags_[index / 8];
        const auto bit = bit_at(index);
        const bool coarse = (key & coarse_tag) != 0;
        const auto pair = (key & ~coarse_tag) - 1;
        const auto from = volume_for(static_cast<unsigned>(pair >> endpoint_bits), coarse);
        const auto to = volume_for(static_cast<unsigned>(pair) & endpoint_mask, coarse);
        if (keys_[index] != key) {
            const auto coverage = terrain.sight_coverage(from, to);
            flags.terrain_clear &= ~bit;
            flags.terrain_blocked &= ~bit;
            if (coverage == SightCoverage::Clear)
                flags.terrain_clear |= bit;
            else if (coverage == SightCoverage::Blocked)
                flags.terrain_blocked |= bit;
            keys_[index] = key;
        }
        flags.structures_clear &= ~bit;
        flags.structures_blocked &= ~bit;
        if (!(flags.terrain_blocked & bit)) {
            const auto coverage = structures.sight_coverage(from, to);
            if (coverage == SightCoverage::Clear)
                flags.structures_clear |= bit;
            else if (coverage == SightCoverage::Blocked)
                flags.structures_blocked |= bit;
        }
        flags.structures_checked |= bit;
        ++compiled_;
    }
    pending_.clear();
}
} // namespace curved
