#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include "sim/animals.hpp"
#include <cmath>

namespace curved {
namespace combat_ai {

std::optional<SightRay> sight_ray(const h3::Space &space, SightTerrainBounds grid,
                                  h3::Vec from, h3::Vec to, double distance) {
    const double angle = distance / space.radius();
    if (!grid.side || !space.hyperbolic() || !std::isfinite(distance) || distance < 0 ||
        distance > 66. || angle > 3.5 || from.t > 8 || to.t > 8)
        return {};
    const auto in_grid = [&](h3::Vec p) {
        const double x = p.x / std::sqrt(1 + p.y * p.y), z = p.z / p.t;
        return x > grid.x_min && x < -grid.x_min && z > grid.z_min && z < -grid.z_min && std::abs(p.y) < .75;
    };
    if (!in_grid(from) || !in_grid(to))
        return {};
    const auto pack = [](h3::Vec p) {
        return std::array{static_cast<float>(p.t), static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)};
    };
    // The shader evaluates the sinh-weighted native geodesic at the same
    // fractions as Terrain::line_of_sight.
    const auto count = std::max(2U, static_cast<unsigned>(std::ceil(distance / sight_terrain_spacing)));
    return SightRay{pack(from), pack(to), count, static_cast<float>(angle)};
}

} // namespace combat_ai

namespace {
using combat_ai::SightNode;
using StructureBounds = StructureIndex::QueryWindow;

void build_nodes(std::span<StructureBounds> boxes, std::vector<SightNode> &nodes) {
    auto bounds = boxes.front();
    for (const auto &box : boxes.subspan(1)) {
        bounds.min_x = std::min(bounds.min_x, box.min_x);
        bounds.max_x = std::max(bounds.max_x, box.max_x);
        bounds.min_z = std::min(bounds.min_z, box.min_z);
        bounds.max_z = std::max(bounds.max_z, box.max_z);
    }
    const auto index = nodes.size();
    nodes.push_back({{static_cast<float>(bounds.min_x), static_cast<float>(bounds.max_x),
                      static_cast<float>(bounds.min_z), static_cast<float>(bounds.max_z)}, -1});
    if (boxes.size() == 1)
        return;
    const bool split_x = bounds.max_x - bounds.min_x >= bounds.max_z - bounds.min_z;
    const auto half = boxes.size() / 2;
    std::nth_element(boxes.begin(), boxes.begin() + half, boxes.end(), [split_x](const auto &a, const auto &b) {
        return split_x ? a.min_x + a.max_x < b.min_x + b.max_x : a.min_z + a.max_z < b.min_z + b.max_z;
    });
    build_nodes(boxes.first(half), nodes);
    build_nodes(boxes.subspan(half), nodes);
    nodes[index].escape = static_cast<std::int32_t>(nodes.size());
}

bool same_position(h3::Vec a, h3::Vec b) {
    return a.t == b.t && a.x == b.x && a.y == b.y && a.z == b.z;
}

h3::Vec target_sight_position(const h3::Space &space, const Catalog &catalog, const Actor &target) {
    if (const auto &animal = catalog.units.at(target.base).animal)
        return animal_body_center(space, *animal, target.position, target.yaw);
    return target.position;
}

h3::Vec target_sight_point(const h3::Space &space, const Catalog &catalog, const Actor &target) {
    const auto center = target_sight_position(space, catalog, target);
    return catalog.units.at(target.base).animal ? center :
        space.offset(center, 0, 1.23 - (target.sneaking ? sneak_crouch : 0), 0);
}

struct SightSlot {
    std::uint64_t key;
    unsigned phase;
};

SightSlot sight_slot(Handle observer, Handle target) {
    using namespace combat_ai;
    static_assert(sight_refresh_ticks % decision_ticks == 0);
    const auto observer_id = static_cast<std::uint32_t>(observer.ref);
    const auto key = (static_cast<std::uint64_t>(observer_id) << 32) | static_cast<std::uint32_t>(target.ref);
    // Each pair chooses one of the observer's decision ticks in the second.
    // The seed is local to the world so replays use the same schedule.
    auto hash = (key ^ (key >> 33)) * 0xff51afd7ed558ccdULL;
    hash = (hash ^ (hash >> 33)) * 0xc4ceb9fe1a85ec53ULL;
    const unsigned slot = static_cast<unsigned>((hash ^ (hash >> 33)) % (sight_refresh_ticks / decision_ticks));
    const unsigned observer_phase = (decision_ticks - observer_id % decision_ticks) % decision_ticks;
    return {key, slot * decision_ticks + observer_phase};
}

bool sight_due(std::uint64_t tick, std::uint64_t checked, std::uint64_t retry, unsigned phase) {
    if (retry)
        return tick >= retry;
    return checked ? tick - checked >= combat_ai::sight_refresh_ticks : tick % combat_ai::sight_refresh_ticks == phase;
}

} // namespace

bool World::gpu_combat_sight_available() const {
    const auto *compute = !fast_forward_ && adaptive_combat() ? combat_ai_->compute() : nullptr;
    return ai && combat && compute && compute->sight_available() && terrain_.sight_bounds().side != 0;
}

bool World::same_combat_sight_geometry(const CombatSightContact &proof, const Actor &observer, const Actor &target) const {
    return proof.checked && proof.geometry_revision == geometry_revision_ &&
           proof.observer_sneaking == observer.sneaking && proof.target_sneaking == target.sneaking &&
           same_position(proof.observer_position, observer.position) &&
           same_position(proof.target_position, target_sight_position(terrain_.space(), catalog_, target));
}

bool World::combat_sight_priority(const Actor &observer, const Actor &target) const {
    // Check new admission candidates in their requested order. Waiting for a
    // pair's normal refresh phase could otherwise let a lower-priority actor
    // claim the vacant slot first. The global native refresh budget still owns
    // the work limit; retained contacts keep their staggered refresh schedule.
    if (observer.combat_contacts.size() == combat_ai::observed_contact_count &&
        std::ranges::none_of(observer.combat_contacts, [&](const auto &record) { return record.ref == target.handle.ref; })) {
        const int side = relation(observer.faction, target.faction);
        const unsigned group = side == 0 ? combat_ai::neutral_group : static_cast<unsigned>(side < 0);
        const auto slots = std::span(observer.combat_contacts).subspan(group * combat_ai::contacts_per_side,
                                                                     combat_ai::contact_group_size[group]);
        if (std::ranges::any_of(slots, [](const auto &record) { return !record.ref; }))
            return true;
    }
    const auto *learner = combat_ai_controller(observer.faction);
    const auto *choice = learner ? learner->last_choice(observer.handle.ref) : nullptr;
    return choice && stats_.ticks - choice->tick <= 4 &&
           (choice->focus == target.handle.ref || choice->contacts.enemy == target.handle.ref);
}

void World::remember_combat_sight(const Actor &observer, const Actor &target) {
    const auto [key, phase] = sight_slot(observer.handle, target.handle);
    auto &proof = combat_sight_[phase][key];
    proof.last_clear_position = target.position;
    proof.last_clear_tick = stats_.ticks;
    proof.last_clear_faction = target.faction;
}

const World::CombatSightContact *World::combat_sight_memory(const Actor &observer, RefId target) const {
    const auto [key, phase] = sight_slot(observer.handle, Handle{target});
    const auto &contacts = combat_sight_[phase];
    const auto found = contacts.find(key);
    return found != contacts.end() && found->second.last_clear_tick ? &found->second : nullptr;
}

bool World::confirm_combat_focus(const Actor &observer, const Actor &target) {
    // Selection uses the same current geometric proof as the published slot.
    // Physical attack validation still owns actual hit and obstruction outcomes.
    return combat_contact_visible(observer, target, false);
}

void World::submit_combat_sight() {
    if (!gpu_combat_sight_available())
        return;
    ScopedNativeTiming timing(stats_.cpu.combat_sight_submit);
    using namespace combat_ai;
    const auto grid = terrain_.sight_bounds();
    const auto &space = terrain_.space();
    if (sight_revision_ == geometry_revision_ && !sight_scene_fits_)
        return;
    sight_rays_.clear();
    sight_requests_.clear();
    sight_chest_actors_.fill({});
    for (auto &entry : std::span(combat_observers_).first(combat_observer_count_)) {
        const auto &observer = *entry.actor;
        if (!entry.prepared || observer.sneaking)
            continue;
        std::optional<h3::Vec> eye;
        for (unsigned side = 0; side < entry.neighbors.size(); ++side) {
            const auto &group = entry.neighbors[side];
            // Keep native admission priority, but include actors beyond the
            // retained-slot caps in the area census. The ray budget still bounds work.
            for (auto &candidate : group) {
                const auto &target = *candidate.actor;
                if (target.sneaking || relation(observer.faction, target.faction) == 1)
                    continue;
                if (sight_rays_.size() == sight_refresh_budget)
                    break;
                const auto [key, phase] = sight_slot(observer.handle, target.handle);
                auto &contacts = combat_sight_[phase];
                const auto found = contacts.find(key);
                if ((!combat_sight_priority(observer, target) &&
                     !sight_due(stats_.ticks, found == contacts.end() ? 0 : found->second.checked,
                                found == contacts.end() ? 0 : found->second.retry, phase)) ||
                    (found != contacts.end() && same_combat_sight_geometry(found->second, observer, target)))
                    continue;
                if (!eye)
                    eye = space.offset(observer.position, 0, 1.55, 0);
                const auto index = target.handle.ref % sight_chests_.size();
                auto &chest = sight_chests_[index];
                if (sight_chest_actors_[index] != target.handle) {
                    sight_chest_actors_[index] = target.handle;
                    chest = target_sight_point(space, catalog_, target);
                }
                const auto known = sight_table_.lookup(space, *eye, chest, geometry_revision_);
                if (known.clear() || known.blocked())
                    continue;
                const auto ray = sight_ray(space, grid, *eye, chest, space.dist(*eye, chest));
                if (ray) {
                    sight_requests_.push_back(&contacts.try_emplace(key).first->second);
                    sight_rays_.push_back(*ray);
                }
            }
        }
    }
    if (sight_rays_.size() < sight_group_size / 2)
        return;
    if (sight_revision_ != geometry_revision_) {
        auto boxes = structures_.sight_bounds(sight_probe_reach);
        sight_nodes_.clear();
        sight_scene_fits_ = boxes.size() <= max_sight_nodes / 2;
        if (sight_scene_fits_ && !boxes.empty()) {
            sight_nodes_.reserve(2 * boxes.size() - 1);
            build_nodes(boxes, sight_nodes_);
        }
        sight_revision_ = geometry_revision_;
    }
    if (!sight_scene_fits_)
        return;
    const SightScene scene{epoch(), geometry_revision_, grid, sight_nodes_};
    if (combat_ai_->compute()->submit_sight(scene, sight_rays_)) {
        sight_pending_ = true;
        ++sight_stats_.batches;
        sight_stats_.rays += sight_rays_.size();
    }
}

void World::resolve_combat_sight() {
    if (!sight_pending_)
        return;
    ScopedNativeTiming timing(stats_.cpu.combat_sight_read);
    using combat_ai::SightVerdict;
    sight_pending_ = false;
    sight_results_.resize(sight_requests_.size());
    if (combat_ai_->compute()->read_sight(sight_results_) != combat_ai::Poll::Ready) {
        ++sight_stats_.late;
        return;
    }
    ++sight_stats_.ready;
    for (std::size_t i = 0; i < sight_results_.size(); ++i) {
        const auto result = sight_results_[i];
        switch (result) {
        case SightVerdict::Clear: ++sight_stats_.clear; break;
        case SightVerdict::Blocked: ++sight_stats_.blocked; break;
        case SightVerdict::TerrainClear: ++sight_stats_.terrain_clear; break;
        case SightVerdict::Uncertain: ++sight_stats_.uncertain; break;
        }
        auto &contact = *sight_requests_[i];
        contact.gpu_tick = stats_.ticks;
        contact.gpu_sight = result;
    }
}

bool World::combat_contact_visible(const Actor &observer, const Actor &target, bool refresh) {
    ScopedNativeTiming timing(stats_.cpu.combat_contact_sight);
    using combat_ai::SightVerdict;
    const auto [key, phase] = sight_slot(observer.handle, target.handle);
    auto &contacts = combat_sight_[phase];
    auto found = contacts.find(key);
    if (!tracks_hostile(observer, target)) {
        if (found != contacts.end())
            found->second.checked = 0;
        return false;
    }
    const auto checked = found == contacts.end() ? 0 : found->second.checked;
    const auto visible = [&] {
        return checked && found->second.sight == SightVerdict::Clear &&
               same_combat_sight_geometry(found->second, observer, target);
    };
    const auto retry = found == contacts.end() ? 0 : found->second.retry;
    const bool unchanged = checked && same_combat_sight_geometry(found->second, observer, target);
    if (unchanged) {
        found->second.requested = stats_.ticks;
        ++sight_stats_.reused_geometry;
        ++stats_.cpu.combat_sight_cache_hits;
        return visible();
    }
    // Close stealth glimpses need prompt checks while sharing the global budget.
    const bool priority = combat_sight_priority(observer, target) ||
        (target.sneaking && uses_pvp_stealth(observer, target));
    if (!unchanged) {
        const auto &space = terrain_.space();
        const auto from = space.offset(observer.position, 0, 1.55 - (observer.sneaking ? sneak_crouch : 0), 0);
        const auto to = target_sight_point(space, catalog_, target);
        const auto known = sight_table_.lookup(space, from, to, geometry_revision_);
        if (known.clear() || known.blocked()) {
            auto &proof = found == contacts.end() ? contacts.try_emplace(key).first->second : found->second;
            const bool clear = known.clear();
            proof.sight = clear ? SightVerdict::Clear : SightVerdict::Blocked;
            proof.observer_position = observer.position;
            proof.target_position = target_sight_position(space, catalog_, target);
            proof.observer_sneaking = observer.sneaking;
            proof.target_sneaking = target.sneaking;
            proof.geometry_revision = geometry_revision_;
            proof.checked = proof.requested = stats_.ticks;
            proof.retry = 0;
            sight_stats_.table_clear += clear;
            sight_stats_.table_blocked += !clear;
            if (clear) {
                proof.last_clear_position = target.position;
                proof.last_clear_tick = stats_.ticks;
                proof.last_clear_faction = target.faction;
            }
            return clear;
        }
    }
    if (!refresh || (!sight_due(stats_.ticks, checked, retry, phase) &&
                     (unchanged || !priority))) {
        if (checked) {
            found->second.requested = stats_.ticks;
            ++stats_.cpu.combat_sight_cache_hits;
        }
        return visible();
    }
    if (sight_refreshes_this_tick_ == combat_ai::sight_refresh_budget) {
        ++sight_stats_.deferred;
        const bool last_visible = visible();
        auto &contact = found == contacts.end() ? contacts.try_emplace(key).first->second : found->second;
        contact.requested = stats_.ticks;
        // Retry on one of the next few decision ticks, so overflowing a
        // bucket does not move the whole remainder onto the same tick.
        const auto delay = 1U + ((key ^ (key >> 32)) + stats_.ticks / combat_ai::decision_ticks) % 3U;
        contact.retry = stats_.ticks + combat_ai::decision_ticks * delay;
        return last_visible;
    }
    ++sight_stats_.refreshes;
    ++sight_refreshes_this_tick_;
    sight_stats_.peak_refreshes_per_tick = std::max(sight_stats_.peak_refreshes_per_tick, sight_refreshes_this_tick_);
    auto &proof = found == contacts.end() ? contacts.try_emplace(key).first->second : found->second;
    if (same_combat_sight_geometry(proof, observer, target)) {
        ++sight_stats_.reused_geometry;
    } else {
        const auto &space = terrain_.space();
        const auto from = space.offset(observer.position, 0, 1.55 - (observer.sneaking ? sneak_crouch : 0), 0);
        const auto to = target_sight_point(space, catalog_, target);
        const auto known = sight_table_.lookup(space, from, to, geometry_revision_);
        auto gpu = proof.gpu_tick == stats_.ticks ? proof.gpu_sight : SightVerdict::Uncertain;
        bool clear;
        if (known.clear() || known.blocked()) {
            clear = known.clear();
            sight_stats_.table_clear += clear;
            sight_stats_.table_blocked += !clear;
        } else if (gpu == SightVerdict::Clear || gpu == SightVerdict::Blocked) {
            sight_stats_.used_clear += gpu == SightVerdict::Clear;
            sight_stats_.used_blocked += gpu == SightVerdict::Blocked;
            clear = gpu == SightVerdict::Clear;
        } else if (known.terrain == SightCoverage::Clear || gpu == SightVerdict::TerrainClear) {
            clear = known.structures == SightCoverage::Clear || structure_line_of_sight(from, to);
            sight_stats_.table_terrain_only += known.terrain == SightCoverage::Clear;
            sight_stats_.used_terrain_clear += gpu == SightVerdict::TerrainClear;
        } else if (known.structures == SightCoverage::Clear) {
            ++sight_stats_.table_structures_only;
            clear = terrain_.line_of_sight(from, to);
        } else {
            ++sight_stats_.cpu_rays;
            clear = line_of_sight(from, to);
        }
        if (!(fast_forward_ && combat_drill_) && !known.clear() && !known.blocked())
            sight_table_.queue(space, from, to, geometry_revision_);
        proof.sight = clear ? SightVerdict::Clear : SightVerdict::Blocked;
        proof.observer_position = observer.position;
        proof.target_position = target_sight_position(space, catalog_, target);
        proof.observer_sneaking = observer.sneaking;
        proof.target_sneaking = target.sneaking;
        proof.geometry_revision = geometry_revision_;
    }
    proof.checked = stats_.ticks;
    proof.requested = stats_.ticks;
    proof.retry = 0;
    const bool clear = proof.sight == SightVerdict::Clear;
    if (clear) {
        proof.last_clear_position = target.position;
        proof.last_clear_tick = stats_.ticks;
        proof.last_clear_faction = target.faction;
    }
    return clear;
}

} // namespace curved
