#include "app/native_training_episode_support.hpp"
#include "modes/saltwake/match.hpp"
#include <algorithm>
#include <deque>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace curved::saltwake {
// Only an unavailable legal environment placement is recoverable. Missing
// content, a broken vehicle capability, and native preparation errors propagate.
class TrainingPlacementUnavailable final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};
struct TrainingStage {
    std::string exercise = "cold", fallback_reason;
    unsigned placements = 0;
    bool fallback = false;
    Handle pilot{}, station{}, gate{};
};

// Episode initialization runs before the learner is attached. It changes the
// environment and starting positions, never a neural command, target or aim.
class TrainingSetup {
    static bool place(Match &match, Handle handle, h3::Vec point,
                      std::optional<h3::Vec> avoid = {}, double minimum = 0.) {
        auto &world = match.world_; const auto *actor = world.inspect(handle);
        if (!actor) throw std::runtime_error("Saltwake training actor disappeared during setup");
        const auto &space = match.field_.terrain.space();
        const double radius = world.catalog().units.at(actor->base).radius;
        for (double x : {0., -1.5, 1.5, -3., 3., -5., 5.})
            for (double z : {0., -1.5, 1.5, -3., 3.}) {
                const auto desired = space.offset(point, x, 0, z);
                const auto floor = world.walking_surface(desired, point, radius);
                if (!floor || std::abs(space.height(*floor) - space.height(point)) > 2.5 ||
                    (avoid && space.dist(*floor, *avoid) < minimum)) continue;
                const auto water = world.water_column(*floor);
                if (water.present && water.surface - space.height(*floor) > .25) continue;
                if (world.teleport(handle, *floor)) return true;
            }
        return false;
    }
    static void own(Match &match, unsigned node, unsigned side) {
        auto &state = match.nodes_[node];
        if (state.channel || state.claim_credit) throw std::runtime_error("Saltwake staging has live objective credit");
        state.owner = static_cast<int>(side); state.claim = -1; state.finishes = 0;
        match.world_.set_prop_faction(match.prop(match.field_.nodes[node].mast), static_cast<int>(side));
    }
    static void validate_station(const Match &match, Handle handle, RigKind kind) {
        const auto *actor = match.world_.inspect(handle);
        const auto expected = std::string("saltwake:") + arsenal[kind].asset;
        if (!match.world_.catalog().units.contains(expected))
            throw std::runtime_error("Saltwake training missing native station content: " + expected);
        if (!actor) throw TrainingPlacementUnavailable("No legal native station spawn: " + expected);
        if (actor->base != expected || !actor->boardable ||
            !match.world_.catalog().units.at(actor->base).has(Capability::Siege))
            throw std::runtime_error("Saltwake training native station unavailable: " + expected);
    }
    static unsigned cannon_opponents(Match &match, Handle station, unsigned enemy, unsigned difficulty) {
        auto &world = match.world_; const auto &field = match.field_; const auto &space = field.terrain.space();
        const auto *gun = world.inspect(station);
        const auto &attack = world.catalog().attacks.at(world.catalog().units.at(gun->base).attack);
        const auto muzzle = space.offset(gun->position, 0, 2.4, 0);
        const double reach = attack.reach(gun->values);
        unsigned placed = 0;
        for (unsigned slot = 0; slot < std::min(2U + difficulty, match.rules_.population_cap); ++slot) {
            const auto target = match.roster_[enemy][slot].body;
            const auto *actor = world.inspect(target);
            if (!actor) throw std::runtime_error("Saltwake training opponent missing");
            const double radius = world.catalog().units.at(actor->base).radius;
            bool accepted = false;
            // Search supported dry land around the real moving station, without
            // orienting it toward any candidate or assigning a neural focus.
            for (double distance : {18., 28., 40., 58., 78., 104.}) {
                if (accepted) break;
                for (unsigned ray = 0; ray < 24; ++ray) {
                    const double angle = (ray + slot * 5) * 2. * std::numbers::pi / 24.;
                    const auto desired = field.terrain.surface(space.offset(gun->position,
                        distance * std::sin(angle), 0, distance * std::cos(angle)));
                    const auto floor = world.walking_surface(desired, desired, radius);
                    if (!floor) continue;
                    const auto water = world.water_column(*floor);
                    if ((water.present && water.surface - space.height(*floor) > .25) ||
                        space.dist(muzzle, *floor) >= reach * .85 ||
                        !world.visible_at(muzzle, space.offset(*floor, 0, .9, 0))) continue;
                    if (world.teleport(target, *floor)) { accepted = true; break; }
                }
            }
            if (!accepted) {
                // At some route phases the ship is above water outside land
                // range. The authored open deck is a native supported fallback.
                const unsigned team = static_cast<unsigned>(gun->faction);
                const auto ship = field.ship_pose(team, match.ship_time());
                const auto point = field.authored_local(ship.point, ship.yaw, 5., ship_deck(team), 3.5 + slot * 2.);
                const auto floor = world.walking_surface(point, point, radius);
                accepted = floor && space.dist(muzzle, *floor) < reach &&
                    world.visible_at(muzzle, space.offset(*floor, 0, .9, 0)) && world.teleport(target, *floor);
            }
            if (accepted) ++placed;
        }
        return placed;
    }
  public:
    static void open(Match &match) {
        match.world_.ai = false;
        match.watch();
        while (match.phase_ == Phase::Preparation) match.step();
        if (match.phase_ != Phase::Battle || !match.policy_error().empty())
            throw std::runtime_error("Saltwake native preparation failed: " + match.policy_error());
    }
    static TrainingStage prepare(Match &match, const TrainingEpisodeSpec &spec) {
        LandscapeEvaluation landscape(match.field_.terrain.recipe().layout
            ? match.field_.terrain.recipe().layout->landscape_content : nullptr);
        open(match);
        TrainingStage result;
        const bool glaive = spec.lesson == TrainingLesson::SaltwakeGlaive;
        const bool cannon = spec.lesson == TrainingLesson::SaltwakeCannon;
        if ((!glaive && !cannon) || spec.cycle % 4 == 3) return result;
        const unsigned side = spec.side % 2, enemy = 1 - side, difficulty = std::min(spec.difficulty, 3U);
        const auto &field = match.field_; const auto &space = field.terrain.space();
        result.pilot = match.roster_[side][0].body;
        if (!match.world_.inspect(result.pilot)) throw std::runtime_error("Saltwake training has no field pilot");
        if (glaive) {
            result.exercise = "glaive_approach";
            own(match, Docks, side); match.update_vehicles();
            result.station = match.vehicles_[5 + (spec.cycle / 4) % 3].body;
            validate_station(match, result.station, Glaive);
            const unsigned gate = (spec.cycle / 4 + spec.seed % gate_count) % gate_count;
            const auto &site = field.keeps[enemy].gates[gate]; result.gate = match.gates_[enemy][gate].body;
            const auto direction = space.log(site.point, site.approach);
            const double length = space.norm(direction);
            if (!(length > .1)) throw std::runtime_error("Saltwake gate has no native approach");
            const auto desired = field.terrain.surface(space.exp(site.point, direction * ((14. + difficulty * 7.) / length)));
            if (!place(match, result.station, desired, site.point, 10.))
                throw TrainingPlacementUnavailable("No supported Glaive gate approach");
            ++result.placements;
            const auto *station = match.world_.inspect(result.station);
            const auto foot = space.offset(station->position, 3.5 + difficulty * 1.5, 0, 0);
            if (!place(match, result.pilot, foot, station->position, 2.7))
                throw TrainingPlacementUnavailable("No clear foot approach beside Glaive");
            ++result.placements;
        } else {
            own(match, Hangar, side); match.update_vehicles();
            result.station = match.cannons_[side][2 + (spec.cycle / 4) % ship_cannons];
            validate_station(match, result.station, ShipCannon);
            const auto *gun = match.world_.inspect(result.station);
            if (!gun->attached_to || gun->driver) throw std::runtime_error("Saltwake training deck station is not available");
            const auto ship = field.ship_pose(side, match.ship_time());
            const unsigned variant = (spec.cycle / 4) % 3;
            h3::Vec start;
            if (variant == 0) {
                result.exercise = "hangar_portal";
                start = space.offset(field.boarding_post, 0, 0, 5. + difficulty * 2.);
            } else if (variant == 1) {
                result.exercise = "deck_arrival";
                start = field.authored_local(ship.point, ship.yaw, 0, ship_deck(side), -1.8);
            } else {
                result.exercise = "cannon_approach";
                const auto offset = space.log(gun->position, field.authored_local(ship.point, ship.yaw, 0, ship_deck(side), 3.5));
                const double distance = space.norm(offset);
                if (!(distance > .1)) throw std::runtime_error("Saltwake cannon has no deck approach");
                start = space.exp(gun->position, offset * ((3.3 + difficulty * .7) / distance));
            }
            if (!place(match, result.pilot, start, gun->position, variant == 0 ? 0. : 2.8))
                throw TrainingPlacementUnavailable("No supported Hangar or deck foot start");
            ++result.placements;
            const auto opponents = cannon_opponents(match, result.station, enemy, difficulty);
            if (!opponents) throw TrainingPlacementUnavailable("No visible supported native cannon opponents");
            result.placements += opponents;
        }
        return result;
    }
    static void start_policy(Match &match, combat_ai::Learner &learner, const TrainingEpisodeSpec &spec,
                             std::function<void(const ActorDamage &)> damage) {
        LandscapeEvaluation landscape(match.field_.terrain.recipe().layout
            ? match.field_.terrain.recipe().layout->landscape_content : nullptr);
        match.training_damage_observer_ = std::move(damage);
        match.world_.attach_combat_ai(&learner, training_detail::modes(spec));
        match.world_.ai = true;
        match.order_bots(); // The native adapter skips every autonomous pilot.
    }
    static void detach(Match &match) {
        match.training_damage_observer_ = {};
        match.world_.observe_prop_damage({});
        for (auto &node : match.nodes_) {
            if (node.channel) { match.world_.release_objective_credit(node.channel->credit); node.channel.reset(); }
            match.world_.release_objective_credit(node.claim_credit); node.claim_credit = {};
        }
        for (auto &bomb : match.bombs_) {
            match.world_.release_objective_credit(bomb.credit); bomb.credit = {};
            if (bomb.disarming) { match.world_.release_objective_credit(bomb.disarming->credit); bomb.disarming.reset(); }
        }
        match.world_.attach_combat_ai(nullptr);
    }
};
} // namespace curved::saltwake

namespace curved {
namespace {
struct SaltwakeTrainingMap {
    std::filesystem::path assets;
    std::uint32_t seed;
    Catalog catalog;
    saltwake::Battlefield field;
    static std::filesystem::path pack(const std::filesystem::path &root) {
        if (std::filesystem::is_directory(root / "saltwake")) return root / "saltwake";
        return root.parent_path() / "src/modes/saltwake/content";
    }
    SaltwakeTrainingMap(const std::filesystem::path &root, std::uint32_t value)
        : assets(root), seed(value), catalog(load_catalog(root, {}, pack(root), saltwake::session)), field(catalog, value) {}
};
std::shared_ptr<const SaltwakeTrainingMap> saltwake_map(const std::filesystem::path &assets, std::uint32_t seed) {
    static std::mutex mutex;
    static std::deque<std::shared_ptr<const SaltwakeTrainingMap>> cache;
    const auto root = std::filesystem::weakly_canonical(std::filesystem::absolute(assets));
    std::scoped_lock lock(mutex);
    for (const auto &entry : cache) if (entry->assets == root && entry->seed == seed) return entry;
    auto result = std::make_shared<SaltwakeTrainingMap>(root, seed);
    cache.push_back(result); if (cache.size() > 2) cache.pop_front();
    return result;
}
SpawnRosters saltwake_rosters(const TrainingEpisodeSpec &spec) {
    SpawnRosters result;
    if (spec.lesson == TrainingLesson::SaltwakeGlaive || spec.lesson == TrainingLesson::SaltwakeCannon) {
        for (unsigned side = 0; side < saltwake::teams; ++side)
            result[side] = std::vector<std::string>{saltwake::roles[(spec.cycle + side) % saltwake::roles.size()],
                saltwake::roles[(spec.cycle + side + 2) % saltwake::roles.size()],
                saltwake::roles[(spec.cycle + side + 4) % saltwake::roles.size()]};
    }
    return result;
}
struct SaltwakeMatchDeleter {
    void operator()(saltwake::Match *match) const {
        if (match) { saltwake::TrainingSetup::detach(*match); delete match; }
    }
};
class SaltwakeTrainingEpisode final : public TrainingEpisode {
    TrainingEpisodeSpec spec_;
    combat_ai::Learner &learner_;
    std::shared_ptr<const SaltwakeTrainingMap> map_;
    std::unique_ptr<saltwake::Match, SaltwakeMatchDeleter> match_;
    std::unique_ptr<training_detail::NativeTelemetry> telemetry_;
    saltwake::TrainingStage stage_;
    saltwake::MatchStats initial_{};
    std::array<double, 2> glaive_damage_{}, cannon_damage_{};
    unsigned native_start_events_ = 0;
    std::unordered_map<RefId, unsigned> glaives_, cannons_;
    std::unordered_set<RefId> autonomous_glaive_sources_, autonomous_cannon_sources_;
    void sources() {
        LandscapeEvaluation landscape(map_->field.terrain.recipe().layout
            ? map_->field.terrain.recipe().layout->landscape_content : nullptr);
        auto &world = match_->world();
        const auto glaive = std::string("saltwake:") + saltwake::arsenal[saltwake::Glaive].asset;
        const auto cannon = std::string("saltwake:") + saltwake::arsenal[saltwake::ShipCannon].asset;
        for (const auto handle : world.actors()) if (const auto *actor = world.inspect(handle);
            actor && actor->faction >= 0 && actor->faction < 2) {
            if (actor->base == glaive) {
                glaives_.insert_or_assign(handle.ref, actor->faction);
                if (world.autonomous_policy(handle)) autonomous_glaive_sources_.insert(handle.ref);
            }
            if (actor->base == cannon) {
                cannons_.insert_or_assign(handle.ref, actor->faction);
                if (world.autonomous_policy(handle)) autonomous_cannon_sources_.insert(handle.ref);
            }
        }
        for (const auto &shot : world.projectiles()) if (shot.learning_credit && learner_.owns(shot.learning_credit)) {
            if (glaives_.contains(shot.source)) autonomous_glaive_sources_.insert(shot.source);
            if (cannons_.contains(shot.source)) autonomous_cannon_sources_.insert(shot.source);
        }
    }
    std::string_view reason() const {
        if (match_->phase() == saltwake::Phase::Complete) return "match_complete";
        if (!stage_.fallback && stage_.exercise != "cold") {
            if (spec_.lesson == TrainingLesson::SaltwakeGlaive && glaive_damage_[spec_.side % 2] > 0)
                return "glaive_structure_damage";
            if (spec_.lesson == TrainingLesson::SaltwakeCannon && cannon_damage_[spec_.side % 2] > 0)
                return "cannon_combat_damage";
        }
        return "running";
    }
  public:
    SaltwakeTrainingEpisode(const std::filesystem::path &assets, const TrainingEpisodeSpec &spec, combat_ai::Learner &learner)
        : spec_(spec), learner_(learner), map_(saltwake_map(assets, spec.seed)) {
        saltwake::Rules rules;
        if (spec.lesson == TrainingLesson::SaltwakeGlaive || spec.lesson == TrainingLesson::SaltwakeCannon)
            rules.population_cap = 4 + 2 * std::min(spec.difficulty, 3U);
        match_.reset(new saltwake::Match(map_->catalog, map_->field, rules, saltwake_rosters(spec)));
        try { stage_ = saltwake::TrainingSetup::prepare(*match_, spec); }
        catch (const saltwake::TrainingPlacementUnavailable &failure) {
            // Discard all partial node, vehicle, timer and actor staging. The
            // fallback is a fresh stock match, with no warm success eligibility.
            const std::string reason = failure.what();
            match_.reset(new saltwake::Match(map_->catalog, map_->field));
            saltwake::TrainingSetup::open(*match_);
            stage_ = {}; stage_.fallback = true; stage_.fallback_reason = reason;
        }
        telemetry_ = std::make_unique<training_detail::NativeTelemetry>(match_->world(), learner_);
        initial_ = match_->stats();
        native_start_events_ = static_cast<unsigned>(std::ranges::count(match_->events(), saltwake::Cue::Start, &saltwake::ModeEvent::cue));
        sources();
        match_->world().observe_prop_damage([this](const PropDamage &damage) {
            const auto source = glaives_.find(damage.attacker);
            if (damage.applied > 0 && source != glaives_.end() && damage.source_faction == int(source->second) &&
                ((damage.credit && learner_.owns(damage.credit)) || autonomous_glaive_sources_.contains(damage.attacker) ||
                    match_->world().autonomous_policy(match_->world().resolve(damage.attacker))))
                glaive_damage_[source->second] += damage.applied;
        });
        saltwake::TrainingSetup::start_policy(*match_, learner_, spec, [this](const ActorDamage &damage) {
            const auto source = cannons_.find(damage.attacker);
            if (damage.applied > 0 && source != cannons_.end() && damage.source_faction == int(source->second) &&
                (autonomous_cannon_sources_.contains(damage.attacker) ||
                    match_->world().autonomous_policy(match_->world().resolve(damage.attacker))))
                cannon_damage_[source->second] += damage.applied;
        });
    }
    World &world() override { return match_->world(); }
    void step() override {
        if (finished()) return;
        sources(); match_->step(); sources(); telemetry_->observe(world());
        native_start_events_ += static_cast<unsigned>(std::ranges::count(match_->events(), saltwake::Cue::Start, &saltwake::ModeEvent::cue));
        for (const auto &node : match_->nodes()) if (node.claim >= 0 && node.claim < 2) {
            const double remaining = node.finishes > match_->now() ? double(node.finishes - match_->now()) : 0.;
            const double progress = 1. - remaining / std::max(1., double(match_->rules().capture));
            auto &best = telemetry_->best_capture_progress[node.claim]; best = std::max(best, std::clamp(progress, 0., 1.));
        }
        for (unsigned side = 0; side < 2; ++side)
            if (match_->stats().captures_by_team[side] > initial_.captures_by_team[side]) telemetry_->best_capture_progress[side] = 1.;
    }
    bool finished() const override { return reason() != "running"; }
    nlohmann::json metrics() const override {
        auto report = telemetry_->common(spec_, match_->world(), learner_, finished());
        const auto &native = match_->stats();
        std::array<unsigned, 2> captures{}, assaults{}, defenses{}, pickups{}, boarding{};
        for (unsigned side = 0; side < 2; ++side) {
            captures[side] = native.captures_by_team[side] - initial_.captures_by_team[side];
            assaults[side] = native.assaults_by_team[side] - initial_.assaults_by_team[side];
            defenses[side] = native.defenses_by_team[side] - initial_.defenses_by_team[side];
            pickups[side] = native.pickups_by_team[side] - initial_.pickups_by_team[side];
            boarding[side] = native.boardings_by_team[side] - initial_.boardings_by_team[side];
        }
        report["team_scores"] = match_->scores(); report["captures"] = captures;
        report["assaults"] = assaults; report["defenses"] = defenses; report["pickups"] = pickups; report["boarding"] = boarding;
        report["glaive_structure_damage"] = glaive_damage_; report["cannon_combat_damage"] = cannon_damage_;
        report["weapon_damage_sources"] = "native_station_refs_with_actual_autonomous_pilot_control";
        report["match_complete"] = match_->phase() == saltwake::Phase::Complete; report["winner"] = match_->winner();
        report["outcome_reason"] = reason(); report["exercise"] = stage_.exercise;
        report["cold_start"] = stage_.exercise == "cold";
        report["lesson_success"] = reason() == "glaive_structure_damage" || reason() == "cannon_combat_damage";
        report["warm_start_fallback"] = stage_.fallback; report["fallback_reason"] = stage_.fallback_reason;
        report["duration_seconds"] = spec_.lesson == TrainingLesson::SaltwakeOpen || spec_.lesson == TrainingLesson::FrozenSaltwake ? 300 : 180;
        report["staged_placements"] = stage_.placements; report["staged_state_rewarded"] = false;
        report["staged_pilot"] = stage_.pilot.ref; report["staged_station"] = stage_.station.ref; report["staged_gate"] = stage_.gate.ref;
        report["population_cap"] = match_->rules().population_cap;
        report["native_preparation_seconds"] = double(match_->rules().preparation) * limits::step;
        report["native_start_events"] = native_start_events_;
        report["native_resource_ticks"] = native.resource_ticks - initial_.resource_ticks;
        report["native_gates_breached"] = native.gates - initial_.gates;
        report["native_bombs"] = native.bombs - initial_.bombs;
        report["policy_error"] = match_->policy_error();
        return report;
    }
};
} // namespace
std::unique_ptr<TrainingEpisode> make_saltwake_training_episode(const std::filesystem::path &assets,
    const TrainingEpisodeSpec &spec, combat_ai::Learner &learner) {
    if (spec.lesson != TrainingLesson::SaltwakeGlaive && spec.lesson != TrainingLesson::SaltwakeCannon &&
        spec.lesson != TrainingLesson::SaltwakeOpen && spec.lesson != TrainingLesson::FrozenSaltwake)
        throw std::invalid_argument("Not a Saltwake training lesson");
    return std::make_unique<SaltwakeTrainingEpisode>(assets, spec, learner);
}
} // namespace curved
