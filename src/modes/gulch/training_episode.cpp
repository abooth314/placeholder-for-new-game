#include "app/native_training_episode_support.hpp"
#include "modes/gulch/match.hpp"
#include <algorithm>
#include <deque>
#include <mutex>
#include <stdexcept>

namespace curved::gulch {
enum class Exercise { Cold, Take, Delivery, Return, Pickup, Underpass, ShallowCrossing };
struct TrainingStage {
    Exercise exercise = Exercise::Cold;
    std::string name = "cold";
    unsigned placements = 0;
    bool shallow_crossing_available = false;
    std::optional<h3::Vec> underpass;
    double deck_height = 0;
    bool fallback = false;
    std::string fallback_reason;
    double start_distance = 0;
};
struct WarmPlacementUnavailable : std::runtime_error { using std::runtime_error::runtime_error; };

// Environment initialization only. This never runs after learner attachment.
class TrainingSetup {
    static bool place(Match &match, Handle body, h3::Vec point, std::optional<h3::Vec> avoid = {}, double minimum = 0) {
        auto &world = match.world_; const auto *actor = world.inspect(body);
        if (!actor) return false;
        const auto &space = match.field_.terrain.space();
        const double radius = world.catalog().units.at(actor->base).radius;
        for (double x : {0., -1.5, 1.5, -3., 3., -5., 5.}) for (double z : {0., -1.5, 1.5, -3., 3.}) {
            const auto desired = space.offset(point, x, 0, z);
            const auto floor = world.walking_surface(desired, point, radius);
            if (floor && (!avoid || space.dist(*floor, *avoid) >= minimum) && world.teleport(body, *floor)) return true;
        }
        // Pickup chambers are deliberately small. If a wider requested start
        // leaves their authored support, admit another on-foot point outside
        // contact rather than placing on the terrain above the buried room.
        if (avoid && minimum > 0 && minimum < 3.)
            for (double reach : {minimum + .5, minimum + 1.5, minimum + 3.})
                for (unsigned turn = 0; turn < 16; ++turn) {
                    const double angle = turn * 2 * std::numbers::pi / 16.;
                    const auto desired = space.offset(*avoid, std::cos(angle) * reach, 0, std::sin(angle) * reach);
                    const auto floor = world.walking_surface(desired, *avoid, radius);
                    if (floor && space.dist(*floor, *avoid) >= minimum && world.teleport(body, *floor)) return true;
                }
        return false;
    }
    static void dropped(Match &match, int owner, h3::Vec point) {
        const auto footing = match.world_.walking_surface(point, point, .58);
        if (!footing) throw WarmPlacementUnavailable("dropped_flag_support_unavailable");
        auto &flag = match.flags_[owner];
        flag = {FlagState::Dropped, {}, {}, *footing, match.now() + flag_return_time};
        match.carrier_sightings_[owner] = {};
        match.show(match.field_.standards[owner], false);
    }
    struct Crossing { h3::Vec from, to; };
    static std::optional<Crossing> crossing(Match &match, unsigned difficulty, std::uint32_t seed) {
        const auto &field = match.field_; const auto &space = field.terrain.space();
        // The retained Gulch liquids are shallow. Do not invent deep swimming
        // or count merely having a water region as exposure.
        for (unsigned k = 0; k < 52; ++k) for (unsigned row = 0; row < 13; ++row) {
            const double west = -140. + 5. * ((k + seed % 52) % 52), north = -28. + row * 4.;
            const auto middle = field.surface(west, north);
            const auto water = match.world_.water_column(middle);
            if (!water.present || water.surface - space.height(middle) < .03) continue;
            for (bool across : {false, true}) {
                const double gap = 6. + 2. * std::min(difficulty, 3U);
                const auto a = field.surface(west - (across ? gap : 0), north - (across ? 0 : gap));
                const auto b = field.surface(west + (across ? gap : 0), north + (across ? 0 : gap));
                const auto wa = match.world_.water_column(a), wb = match.world_.water_column(b);
                if ((wa.present && wa.surface - space.height(a) > .02) ||
                    (wb.present && wb.surface - space.height(b) > .02) || !field.terrain.segment_legal(a, b) ||
                    !match.world_.walking_surface(a, a, .58) || !match.world_.walking_surface(b, b, .58) ||
                    !match.world_.position_clear(a, .58) || !match.world_.position_clear(b, .58)) continue;
                bool corridor = true; auto previous = a;
                const auto panels = static_cast<unsigned>(std::ceil(space.dist(a, b) / .5));
                for (unsigned panel = 1; panel <= panels && corridor; ++panel) {
                    const auto point = field.terrain.surface(space.interpolate(space.ground(a), space.ground(b), double(panel) / panels));
                    const auto footing = match.world_.walking_surface(point, previous, .58);
                    corridor = footing && match.world_.position_clear(*footing, .58);
                    if (footing) previous = *footing;
                }
                if (!corridor) continue;
                return Crossing{a, b};
            }
        }
        return {};
    }
  public:
    static TrainingStage prepare(Match &match, const TrainingEpisodeSpec &spec) {
        LandscapeEvaluation landscape(match.field_.terrain.recipe().layout
            ? match.field_.terrain.recipe().layout->landscape_content : nullptr);
        match.world_.ai = false;
        match.watch();
        while (match.phase_ == Phase::Preparation) match.step();
        TrainingStage result;
        if (spec.lesson != TrainingLesson::GulchFlags || spec.cycle % 7 == 6) return result;
        const unsigned side = spec.side % 2, enemy = 1 - side, difficulty = std::min(spec.difficulty, 3U);
        const auto &field = match.field_; const auto &space = field.terrain.space();
        const auto lead = match.soldiers_[side][0].body;
        if (!lead) throw std::runtime_error("Gulch training has no field learner");
        h3::Vec start{}, goal{}; double clearance = 4.8;
        switch (spec.cycle % 7) {
        case 0:
            result.exercise = Exercise::Take; result.name = "take";
            start = field.hall_point(enemy, 0, hall::floor, -3.5 + difficulty * 2.);
            goal = field.flags[enemy]; break;
        case 1:
            result.exercise = Exercise::Delivery; result.name = "delivery";
            start = field.hall_point(side, 0, hall::floor, -2. + difficulty * 2.);
            goal = field.flags[side]; clearance = 4.5; break;
        case 2:
            result.exercise = Exercise::Return; result.name = "return";
            start = field.hall_point(side, 0, hall::floor, 3. + difficulty * 2.);
            goal = field.hall_point(side, 0, hall::floor, -5.5); break;
        case 3: {
            result.exercise = Exercise::Pickup; result.name = "pickup";
            const auto supply = (spec.cycle / 7 + side) % field.pickups.size();
            goal = field.pickups[supply]; clearance = supply_reach + .5;
            start = space.offset(goal, 0, 0, 3.5 + difficulty * 1.5, bases[side].yaw);
            break;
        }
        case 5:
            if (const auto route = crossing(match, difficulty, spec.seed)) {
                result.exercise = Exercise::ShallowCrossing; result.name = "shallow_crossing";
                result.shallow_crossing_available = true;
                start = side ? route->to : route->from; goal = side ? route->from : route->to;
                break;
            }
            [[fallthrough]];
        default:
            result.exercise = Exercise::Underpass;
            result.name = spec.cycle % 7 == 5 ? "underpass_no_shallow_crossing" : "underpass";
            goal = field.pickups[side];
            start = field.approach_point(side, Lane::Tunnel, tunnel_mouth_legs[side]);
            start = space.offset(start, 0, 0, 3. + difficulty * 2., tunnel_cut(side).yaw);
            result.underpass = goal;
            result.deck_height = space.height(field.approach_point(side, Lane::Ramp, ramp_crossing_leg));
            break;
        }
        // Move opponents away for the first exposure, retaining their ordinary
        // controllers. Harder exercises leave actual defenders in the court.
        for (unsigned slot = 0; slot < roster_size; ++slot) {
            if (difficulty >= 2 && result.exercise == Exercise::Take && (slot == 6 || slot == 7)) continue;
            const auto parked = field.surface((int(slot % 5) - 2) * 5., (side ? 1. : -1.) * (80. + (slot / 5) * 5.));
            result.placements += place(match, match.soldiers_[enemy][slot].body, parked);
        }
        if (!place(match, lead, start, goal, clearance))
            throw WarmPlacementUnavailable("native_start_unavailable:" + result.name);
        ++result.placements;
        result.start_distance = space.dist(match.world_.inspect(lead)->position, goal);
        for (unsigned slot = 1; slot < std::min(4U, unsigned(roster_size)); ++slot)
            result.placements += place(match, match.soldiers_[side][slot].body,
                space.offset(start, (int(slot) - 2) * 3., 0, 3. + slot), goal, clearance);
        if (result.exercise == Exercise::Delivery) {
            auto &flag = match.flags_[enemy];
            flag = {FlagState::Carried, lead, {}, match.world_.inspect(lead)->position};
            match.carrier_sightings_[enemy] = {};
            match.show(field.standards[enemy], false);
        } else if (result.exercise == Exercise::Return || result.exercise == Exercise::Underpass ||
                   result.exercise == Exercise::ShallowCrossing) dropped(match, side, goal);
        if (result.exercise == Exercise::Pickup)
            for (unsigned slot = 0; slot < 4; ++slot) if (const auto *actor = match.world_.inspect(match.soldiers_[side][slot].body)) {
                match.world_.set_actor_value(actor->handle, Value::HealthCurrent, actor->values.effective(Value::MaxHealth) * .65);
                if (actor->values.has_mana()) match.world_.set_actor_value(actor->handle, Value::ManaCurrent, actor->values.effective(Value::MaxMana) * .5);
            }
        return result;
    }
    static void start_policy(Match &match, combat_ai::Learner &learner, const TrainingEpisodeSpec &spec) {
        LandscapeEvaluation landscape(match.field_.terrain.recipe().layout
            ? match.field_.terrain.recipe().layout->landscape_content : nullptr);
        match.world_.attach_combat_ai(&learner, training_detail::modes(spec));
        match.world_.ai = true;
        match.orders_at_ = match.now();
        match.update_orders(); // Only the unlearned opponent receives native orders.
    }
    static void detach(Match &match) {
        for (auto &flag : match.flags_) {
            match.world_.release_objective_credit(flag.carrier_credit); flag.carrier_credit = {};
            for (auto &credit : flag.assist_credits) { match.world_.release_objective_credit(credit); credit = {}; }
        }
        match.world_.attach_combat_ai(nullptr);
    }
};
} // namespace curved::gulch

namespace curved {
namespace {
struct GulchTrainingMap {
    std::filesystem::path assets;
    std::uint32_t seed;
    Catalog catalog;
    gulch::Battlefield field;
    GulchTrainingMap(const std::filesystem::path &root, std::uint32_t value)
        : assets(root), seed(value), catalog(load_catalog(root, {}, root / "gulch", "gulch:timberline")), field(catalog, value) {}
};
std::shared_ptr<const GulchTrainingMap> gulch_map(const std::filesystem::path &assets, std::uint32_t seed) {
    static std::mutex mutex;
    static std::deque<std::shared_ptr<const GulchTrainingMap>> cache;
    const auto root = std::filesystem::absolute(assets).lexically_normal();
    std::scoped_lock lock(mutex);
    for (const auto &entry : cache) if (entry->assets == root && entry->seed == seed) return entry;
    auto result = std::make_shared<GulchTrainingMap>(root, seed);
    cache.push_back(result); if (cache.size() > 2) cache.pop_front();
    return result;
}
SpawnRosters gulch_rosters(const TrainingEpisodeSpec &spec) {
    SpawnRosters result;
    if (spec.lesson == TrainingLesson::GulchFlags && spec.cycle % 7 != 6)
        result[spec.side % 2] = std::vector<std::string>{gulch::roles[spec.cycle % gulch::roles.size()],
            gulch::roles[(spec.cycle + 2) % gulch::roles.size()]};
    return result;
}
struct GulchMatchDeleter {
    void operator()(gulch::Match *match) const {
        if (match) { gulch::TrainingSetup::detach(*match); delete match; }
    }
};
class GulchTrainingEpisode final : public TrainingEpisode {
    TrainingEpisodeSpec spec_;
    combat_ai::Learner &learner_;
    std::shared_ptr<const GulchTrainingMap> map_;
    std::unique_ptr<gulch::Match, GulchMatchDeleter> match_;
    gulch::TrainingStage stage_;
    std::unique_ptr<training_detail::NativeTelemetry> telemetry_;
    gulch::MatchStats initial_;
    std::array<int, 2> initial_scores_{};
    std::array<Handle, 2> tracked_carrier_{};
    std::array<double, 2> carry_start_{};
    std::array<int, 2> staged_flag_states_{};
    std::string success_reason() const {
        const unsigned side = spec_.side % 2;
        switch (stage_.exercise) {
        case gulch::Exercise::Take:
            if (match_->stats().takes_by_team[side] > initial_.takes_by_team[side]) return "flag_take";
            break;
        case gulch::Exercise::Delivery:
            if (match_->scores()[side] > initial_scores_[side]) return "flag_delivery";
            break;
        case gulch::Exercise::Return: case gulch::Exercise::Underpass: case gulch::Exercise::ShallowCrossing:
            if (match_->stats().returns_by_team[side] > initial_.returns_by_team[side]) return "flag_return";
            break;
        case gulch::Exercise::Pickup:
            if (match_->stats().pickups_by_team[side] > initial_.pickups_by_team[side]) return "pickup";
            break;
        default: break;
        }
        return {};
    }
    std::string reason() const {
        if (const auto achieved = success_reason(); !achieved.empty()) return achieved;
        return match_->phase() == gulch::Phase::Complete ? "match_complete" : "running";
    }
    void progress() {
        const auto &space = map_->field.terrain.space();
        for (unsigned team = 0; team < 2; ++team) {
            if (match_->scores()[team] > initial_scores_[team]) telemetry_->best_capture_progress[team] = 1;
            const auto &flag = match_->flags()[1 - team];
            if (flag.state != gulch::FlagState::Carried) { tracked_carrier_[team] = {}; continue; }
            if (const auto *carrier = match_->world().inspect(flag.carrier)) {
                const auto distance = space.dist(carrier->position, map_->field.flags[team]);
                if (tracked_carrier_[team] != flag.carrier) { tracked_carrier_[team] = flag.carrier; carry_start_[team] = distance; }
                telemetry_->best_capture_progress[team] = std::max(telemetry_->best_capture_progress[team],
                    std::clamp(1. - distance / std::max(.1, carry_start_[team]), 0., 1.));
            }
        }
    }
  public:
    GulchTrainingEpisode(const std::filesystem::path &assets, const TrainingEpisodeSpec &spec, combat_ai::Learner &learner)
        : spec_(spec), learner_(learner), map_(gulch_map(assets, spec.seed)),
          match_(new gulch::Match(map_->catalog, map_->field, gulch_rosters(spec))) {
        try { stage_ = gulch::TrainingSetup::prepare(*match_, spec); }
        catch (const gulch::WarmPlacementUnavailable &unavailable) {
            const auto why = std::string(unavailable.what());
            match_.reset(new gulch::Match(map_->catalog, map_->field));
            auto cold = spec; cold.lesson = TrainingLesson::GulchOpen;
            stage_ = gulch::TrainingSetup::prepare(*match_, cold);
            stage_.name = "cold_fallback"; stage_.fallback = true; stage_.fallback_reason = why;
        }
        telemetry_ = std::make_unique<training_detail::NativeTelemetry>(match_->world(), learner_);
        telemetry_->underpass = stage_.underpass; telemetry_->upper_deck_height = stage_.deck_height;
        initial_ = match_->stats(); initial_scores_ = match_->scores();
        for (unsigned team = 0; team < 2; ++team) staged_flag_states_[team] = int(match_->flags()[team].state);
        progress();
        gulch::TrainingSetup::start_policy(*match_, learner_, spec);
    }
    ~GulchTrainingEpisode() override = default;
    World &world() override { return match_->world(); }
    void step() override { if (!finished()) { match_->step(); telemetry_->observe(world()); progress(); } }
    bool finished() const override { return reason() != "running"; }
    nlohmann::json metrics() const override {
        auto report = telemetry_->common(spec_, match_->world(), learner_, finished());
        std::array<unsigned, 2> captures{}, takes{}, returns{}, pickups{};
        for (unsigned team = 0; team < 2; ++team) {
            captures[team] = static_cast<unsigned>(std::max(0, match_->scores()[team] - initial_scores_[team]));
            takes[team] = match_->stats().takes_by_team[team] - initial_.takes_by_team[team];
            returns[team] = match_->stats().returns_by_team[team] - initial_.returns_by_team[team];
            pickups[team] = match_->stats().pickups_by_team[team] - initial_.pickups_by_team[team];
        }
        report["team_scores"] = match_->scores(); report["captures"] = captures;
        report["flag_takes"] = takes; report["flag_returns"] = returns; report["pickups"] = pickups;
        report["automatic_returns"] = match_->stats().automatic_returns - initial_.automatic_returns;
        report["flag_drops"] = match_->stats().drops - initial_.drops;
        report["match_complete"] = match_->phase() == gulch::Phase::Complete; report["winner"] = match_->winner();
        report["outcome_reason"] = reason(); report["exercise"] = stage_.name;
        report["lesson_success"] = !success_reason().empty();
        report["cold_start"] = stage_.exercise == gulch::Exercise::Cold;
        report["warm_start_fallback"] = stage_.fallback; report["fallback_reason"] = stage_.fallback_reason;
        report["duration_seconds"] = spec_.lesson == TrainingLesson::GulchFlags ? 180 : 240;
        report["staged_placements"] = stage_.placements; report["staged_state_rewarded"] = false;
        report["placement_start_distance_m"] = stage_.start_distance;
        report["initial_flag_states"] = staged_flag_states_;
        report["shallow_crossing_available"] = stage_.shallow_crossing_available;
        report["policy_error"] = match_->policy_error();
        return report;
    }
};
} // namespace
std::unique_ptr<TrainingEpisode> make_gulch_training_episode(const std::filesystem::path &assets,
    const TrainingEpisodeSpec &spec, combat_ai::Learner &learner) {
    if (spec.lesson != TrainingLesson::GulchFlags && spec.lesson != TrainingLesson::GulchOpen &&
        spec.lesson != TrainingLesson::FrozenGulch) throw std::invalid_argument("Not a Gulch training lesson");
    return std::make_unique<GulchTrainingEpisode>(assets, spec, learner);
}
} // namespace curved
