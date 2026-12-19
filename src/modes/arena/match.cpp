#include "modes/arena/match.hpp"
#include "ai/combat_learner.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <limits>
#include <numeric>

namespace curved {
namespace {
constexpr auto ticks_per_second = static_cast<unsigned>(1. / limits::step);
constexpr float result_credit = .30f;

template <typename T>
std::pair<int, T> leader(const std::array<T, max_factions> &scores, const std::array<bool, max_factions> &playing) {
    int winner = -1;
    T top = std::numeric_limits<T>::lowest();
    for (int team = 0; team < static_cast<int>(playing.size()); ++team) {
        if (!playing[team])
            continue;
        if (scores[team] > top) {
            top = scores[team];
            winner = team;
        } else if (scores[team] == top) {
            winner = -1;
        }
    }
    return {winner, top};
}
}

int ArenaMatch::seconds_left(std::uint64_t tick) const {
    if (rules_.round_seconds == ArenaRules::unlimited)
        return ArenaRules::unlimited;
    return ready_ && tick < deadline_ ? static_cast<int>((deadline_ - tick + ticks_per_second - 1) / ticks_per_second) : 0;
}

std::string_view ArenaMatch::last_end_name() const {
    switch (last_end()) {
    case End::Elimination: return "elimination";
    case End::TimeLimit: return "time_limit";
    case End::ScoreLimit: return "score_limit";
    case End::None: return "none";
    }
    return "none";
}

int ArenaMatch::player_lives() const {
    return player_slot_ ? fighters_[*player_slot_].lives_left : rules_.lives_per_fighter;
}

const ArenaMatch::Fighter *ArenaMatch::fighter(Handle body) const {
    const auto found = slots_.find(body.ref);
    if (found == slots_.end())
        return nullptr;
    const auto &entry = fighters_[found->second];
    return entry.body == body ? &entry : nullptr;
}

ArenaMatch::Fighter *ArenaMatch::fighter(RefId ref) {
    const auto found = slots_.find(ref);
    return found == slots_.end() ? nullptr : &fighters_[found->second];
}

bool ArenaMatch::can_possess(Handle body) const {
    const auto *entry = ready_ ? fighter(body) : nullptr;
    return entry && !entry->respawn_tick && entry->lives_left != 0 &&
           (rules_.lives_per_fighter == ArenaRules::unlimited || !player_slot_ || entry == &fighters_[*player_slot_]);
}

void ArenaMatch::assign_spawn_sites(std::size_t count) {
    if (!rules_.randomize_team_spawns || spawn_round_ == round_)
        return;
    const auto end = spawn_sites_.begin() + count;
    std::iota(spawn_sites_.begin(), end, 0);
    std::shuffle(spawn_sites_.begin(), end, spawn_random_);
    spawn_round_ = round_;
}

void ArenaMatch::begin(World &world) {
    const auto previous_player = world.player_session_ && player_slot_
        ? std::optional{std::pair{fighters_[*player_slot_].base, fighters_[*player_slot_].team}} : std::nullopt;
    ready_ = false;
    world.finish_deaths();
    world.end_player_session();
    for (const auto body : world.entities_.live())
        world.withdraw_actor(body);
    std::ranges::fill(world.faction_stats_, FactionStats{});
    std::ranges::fill(world.next_assignment_, 0);
    world.projectiles_.clear();
    world.runes_.clear();
    world.consecrations_.clear();
    world.corpses_.clear();
    world.remnants_.clear();
    world.effects_.clear();
    world.healing_links_.clear();
    world.combat_texts_.clear();
    world.events_.clear();
    world.clear_sounds();
    world.combat_rewards_.clear();
    world.sight_pending_ = world.sight_prepared_ = false;
    world.sight_requests_.clear();
    for (auto &contacts : world.combat_sight_)
        contacts.clear();
    world.spatial_.rebuild(world.entities_, world.terrain_.space());

    if (pending_rosters_)
        world.apply_spawn_rosters(std::move(*pending_rosters_));
    if (pending_pauses_)
        world.spawn_pauses_ = *pending_pauses_;
    pending_rosters_.reset();
    pending_pauses_.reset();

    assign_spawn_sites(world.faction_count());
    const auto size = static_cast<unsigned>(rules_.fighters_per_team);
    world.set_population_per_team(size);
    playing_ = world.deploy_opening_armies(size);
    placement_failed_ = false;
    for (unsigned team = 0; team < world.faction_count(); ++team)
        if (playing_[team] && world.faction_stats_[team].alive != size)
            placement_failed_ = true;
    ready_ = !placement_failed_ && (!rules_.has_round_end() || std::ranges::count(playing_, true) >= 2);
    deadline_ = rules_.round_seconds == ArenaRules::unlimited ? 0 :
        world.stats().ticks + static_cast<unsigned>(rules_.round_seconds) * ticks_per_second;
    scores_.fill(0);
    player_slot_.reset();
    for (const auto &entry : fighters_) world.release_objective_credit(entry.credit);
    fighters_.clear();
    slots_.clear();
    for (const auto body : world.entities_.live()) {
        const auto *actor = world.inspect(body);
        if (actor->role == ActorRole::Field) {
            slots_.emplace(body.ref, fighters_.size());
            fighters_.push_back({body, actor->base, actor->faction, rules_.lives_per_fighter});
        }
    }
    if (previous_player && ready_)
        world.start_player(previous_player->first, previous_player->second);
    world.replan();
    begin_objectives(world);
}

void ArenaMatch::respawn(World &world) {
    const auto tick = world.stats().ticks;
    for (std::size_t slot = 0; slot < fighters_.size(); ++slot) {
        auto &entry = fighters_[slot];
        if (!entry.respawn_tick || tick < entry.respawn_tick)
            continue;
        const auto body = world.spawn_at_castle(entry.base, entry.team, false);
        if (!body) {
            entry.respawn_tick = tick + ticks_per_second;
            if (player_slot_ == slot && world.player_session_)
                world.respawn_at_ = entry.respawn_tick * limits::step;
            continue;
        }
        slots_.erase(entry.body.ref);
        slots_.emplace(body.ref, slot);
        entry.body = body;
        entry.respawn_tick = 0;
        entry.objective = ~0U;
        entry.ordered_until = 0;
        next_orders_ = tick;
        if (player_slot_ == slot && world.player_session_ && world.possess(body))
            world.sound("player-respawn", {}, .93f);
    }
}

void ArenaMatch::note_contribution(World &world, combat_ai::Credit credit) {
    if (credit && ready_ && rules_.has_round_end())
        if (auto *entry = fighter(credit.source);
            entry && (!entry->contributed || !world.combat_credit_controller(entry->credit)))
            if (const auto retained = world.retain_objective_credit(credit)) {
                entry->credit = retained;
                entry->contributed = true;
            }
}

void ArenaMatch::note_death(World &world, Handle body, int source) {
    auto *entry = ready_ ? fighter(body.ref) : nullptr;
    if (!entry)
        return;
    scores_[entry->team] += rules_.death_points;
    if (world.valid_faction(source) && playing_[source] && world.relation(source, entry->team) == -1)
        scores_[source] += rules_.kill_points;
    if (entry->lives_left > 0)
        --entry->lives_left;
    if (entry->lives_left != 0)
        entry->respawn_tick = world.stats().ticks + std::max(1u, rules_.respawn_seconds * ticks_per_second);
    if (world.possessed() == body)
        world.respawn_at_ = entry->respawn_tick * limits::step;
    if (rules_.has_round_end() && !world.combat_credit_controller(entry->credit))
        if (const auto *learner = world.combat_ai_controller(entry->team))
            if (const auto *choice = learner->last_choice(body.ref)) {
                entry->credit = world.retain_objective_credit(choice->credit);
                entry->contributed = false;
            }
}

void ArenaMatch::reward_result(World &world, int winner) {
    if (winner < 0)
        return;
    for (const auto &entry : fighters_) {
        if (entry.team == winner) {
            if (entry.contributed)
                world.reward_objective(entry.credit, result_credit);
        } else if (world.combat_credit_controller(entry.credit)) {
            world.reward_objective(entry.credit, -result_credit);
        } else if (const auto *learner = world.combat_ai_controller(entry.team)) {
            if (const auto *choice = learner->last_choice(entry.body.ref))
                world.reward_objective(choice->credit, -result_credit);
        }
    }
}

void ArenaMatch::advance(World &world) {
    advance_objectives(world);
    if (!rules_.has_round_end())
        return;
    std::array<bool, max_factions> remaining{};
    for (const auto &entry : fighters_)
        if (entry.respawn_tick || world.inspect(entry.body))
            remaining[entry.team] = true;
    const auto count = std::ranges::count(remaining, true);
    const auto [score_winner, top] = leader(scores_, playing_);
    int winner = score_winner;
    End end;
    if (rules_.score_limit != ArenaRules::unlimited && top >= rules_.score_limit) {
        end = End::ScoreLimit;
    } else if (rules_.lives_per_fighter != ArenaRules::unlimited && count <= 1) {
        end = End::Elimination;
        if (rules_.survival_wins)
            winner = count == 1 ? static_cast<int>(std::ranges::find(remaining, true) - remaining.begin()) : -1;
    } else if (deadline_ && world.stats().ticks >= deadline_) {
        end = End::TimeLimit;
    } else {
        return;
    }

    last_result_ = {.round = round_, .tick = world.stats().ticks, .winner = winner, .end = end};
    for (unsigned team = 0; team < world.faction_count(); ++team) {
        const auto &stats = world.factions()[team];
        last_result_.teams[team] = {scores_[team], stats.alive, stats.kills, stats.losses};
    }
    if (winner < 0)
        ++draws_;
    else
        ++wins_[winner];
    reward_result(world, winner);
    for (auto &entry : fighters_) {
        world.release_objective_credit(entry.credit);
        entry.credit = {};
    }
    if (rules_.round_limit != ArenaRules::unlimited && round_ >= static_cast<unsigned>(rules_.round_limit)) {
        complete_ = true;
        ready_ = false;
        std::array<bool, max_factions> won{};
        std::ranges::transform(wins_, won.begin(), [](auto wins) { return wins > 0; });
        match_winner_ = leader(wins_, won).first;
        world.end_player_session();
    } else {
        ++round_;
        begin(world);
    }
}
} // namespace curved
