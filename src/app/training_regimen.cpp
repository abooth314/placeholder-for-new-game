#include "content/bot_profiles.hpp"
#include "app/training_regimen.hpp"
#include "app/guided_curriculum.hpp"
#include "ai/combat_learner.hpp"
#include "app/combat_gpu.hpp"
#include "app/combat_model_library.hpp"
#include "app/training_log.hpp"
#include "core/path.hpp"
#include "sim/world.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace curved {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr unsigned schema = 1, recent_limit = 32, skill_window = 8;
constexpr unsigned checkpoint_exercises = 15;
constexpr auto checkpoint_interval = std::chrono::seconds(90);
constexpr std::uintmax_t state_limit = 4 * 1024 * 1024;

std::vector<TrainingLesson> lessons(bool saltwake) {
    std::vector<TrainingLesson> result{TrainingLesson::Foundations, TrainingLesson::MovingCombat,
        TrainingLesson::TeamCombat, TrainingLesson::SelfPlay, TrainingLesson::WaypostNear,
        TrainingLesson::WaypostOpen, TrainingLesson::GulchFlags, TrainingLesson::GulchOpen};
    if (saltwake) result.insert(result.end(), {TrainingLesson::SaltwakeGlaive, TrainingLesson::SaltwakeCannon, TrainingLesson::SaltwakeOpen});
    result.insert(result.end(), {TrainingLesson::FrozenCombat, TrainingLesson::FrozenWaypost, TrainingLesson::FrozenGulch});
    if (saltwake) result.push_back(TrainingLesson::FrozenSaltwake);
    return result;
}
std::uint32_t mixed_seed(std::uint64_t value) {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return static_cast<std::uint32_t>((value ^ (value >> 31)) & 0x7fffffffU);
}
unsigned duration(TrainingLesson lesson) {
    switch (lesson) {
    case TrainingLesson::Foundations: case TrainingLesson::MovingCombat: return 90;
    case TrainingLesson::TeamCombat: case TrainingLesson::SelfPlay: case TrainingLesson::FrozenCombat: return 120;
    case TrainingLesson::GulchOpen: case TrainingLesson::FrozenGulch: return 240;
    case TrainingLesson::SaltwakeOpen: case TrainingLesson::FrozenSaltwake: return 300;
    default: return 180;
    }
}
std::string now() {
    const auto value = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &value);
#else
    gmtime_r(&value, &utc);
#endif
    char output[32]{}; std::strftime(output, sizeof(output), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return output;
}

// The OS owns lock lifetime, so a stale filename after a crash cannot wedge a
// profile. All regimen instances for a model must hold this exclusive writer.
class WriterLock {
  public:
    explicit WriterLock(const fs::path &path) : path_(path) {
        fs::create_directories(filesystem_io_path(path.parent_path()));
#ifdef _WIN32
        handle_ = CreateFileW(filesystem_io_path(path).c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE)
            throw std::runtime_error("This model already has a training writer, or its profile is not writable: " + utf8_path(path));
        const auto text = "Training regimen PID " + std::to_string(GetCurrentProcessId()) + "\n";
        DWORD written = 0; SetFilePointer(handle_, 0, nullptr, FILE_BEGIN);
        if (!WriteFile(handle_, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) ||
            written != text.size() || !SetEndOfFile(handle_)) {
            CloseHandle(handle_); handle_ = INVALID_HANDLE_VALUE;
            throw std::runtime_error("Could not record the model writer lock: " + utf8_path(path));
        }
#else
        handle_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (handle_ < 0 || flock(handle_, LOCK_EX | LOCK_NB)) {
            if (handle_ >= 0) ::close(handle_);
            handle_ = -1;
            throw std::runtime_error("This model already has a training writer, or its profile is not writable: " + utf8_path(path));
        }
#endif
    }
    ~WriterLock() {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
#else
        if (handle_ >= 0) ::close(handle_);
#endif
    }
  private:
    fs::path path_;
#ifdef _WIN32
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int handle_ = -1;
#endif
};
unsigned atomic_json(const fs::path &path, const Json &data) {
    const auto text = data.dump(2);
    if (text.size() > state_limit) throw std::runtime_error("Training cursor exceeded its bounded storage budget");
    auto temporary = path; temporary += ".tmp";
    std::ofstream stream(filesystem_io_path(temporary), std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size())); stream.close();
    if (!stream) throw std::runtime_error("Could not save training progress: " + utf8_path(temporary));
    const auto source = filesystem_io_path(temporary), destination = filesystem_io_path(path);
    // Readers/scanners can briefly deny replacement on Windows. Retry the
    // complete pending file for at most 1.022 seconds; never remove the prior
    // cursor to make a rename succeed. Permanent failures retain both files.
    std::error_code error;
    for (unsigned attempt = 0;; ++attempt) {
        fs::rename(source, destination, error);
        if (!error) return attempt;
        if (attempt == 9 || (error != std::errc::permission_denied && error != std::errc::device_or_resource_busy))
            throw fs::filesystem_error("Training progress replacement failed; pending file preserved", source, destination, error);
        std::this_thread::sleep_for(std::chrono::milliseconds(2U << attempt));
    }
}
Json bounded_metrics(Json data) {
    if (data.is_object() && data.dump().size() <= 8192) return data;
    Json result = Json::object();
    for (const char *key : {"lesson", "seed", "side", "difficulty", "cycle", "simulation_seconds", "duration_seconds",
            "finished", "learner_sides", "team_scores", "team_kills", "team_losses", "team_healing", "captures",
            "best_capture_progress", "rounds", "hits", "attempts", "training_updates", "objective_rewards", "winner",
            "match_complete", "end_reason", "outcome_reason", "flag_takes", "flag_returns", "pickups", "exercise",
            "glaive_structure_damage", "cannon_combat_damage", "boarding", "shots", "mount_seconds", "swim_seconds",
            "wade_seconds", "underpass_seconds", "underpass_metres", "warm_start_fallback", "cold_start", "fallback_reason", "lesson_success"})
        if (data.contains(key)) result[key] = data[key];
    if (data.contains("per_class") && data["per_class"].dump().size() <= 4096) result["per_class"] = data["per_class"];
    result["metrics_truncated"] = true;
    return result;
}
void trim(Json &array, unsigned count) {
    if (!array.is_array()) array = Json::array();
    while (array.size() > count) array.erase(array.begin());
}
Json rolling_summary(const Json &window) {
    Json result{{"episodes", window.size()}};
    for (const char *key : {"team_scores", "team_kills", "team_losses", "team_healing", "captures", "best_capture_progress"}) {
        std::array<double, 2> sum{}; unsigned count = 0;
        double learned = 0, opposed = 0; unsigned assigned = 0;
        for (const auto &record : window) {
            const auto &native = record.at("metrics");
            if (!native.contains(key) || !native[key].is_array() || native[key].size() < 2) continue;
            if (!native[key][0].is_number() || !native[key][1].is_number()) continue;
            for (unsigned team = 0; team < 2; ++team) sum[team] += native[key][team].get<double>();
            ++count;
            const auto sides = native.value("learner_sides", Json::array({record.value("side", 0U)}));
            if (sides.is_array() && sides.size() == 1 && sides[0].is_number_integer()) {
                const auto side = sides[0].get<unsigned>();
                if (side < 2) { learned += native[key][side].get<double>(); opposed += native[key][1-side].get<double>(); ++assigned; }
            }
        }
        if (count) result[std::string("mean_") + key] = {sum[0] / count, sum[1] / count};
        if (assigned) {
            result[std::string("mean_learner_") + key] = learned / assigned;
            result[std::string("mean_opponent_") + key] = opposed / assigned;
        }
    }
    return result;
}
const char *pace_key(TrainingLesson lesson) {
    switch (lesson) {
    case TrainingLesson::WaypostNear: return "waypost";
    case TrainingLesson::GulchFlags: return "gulch_flags";
    case TrainingLesson::SaltwakeGlaive: return "saltwake_glaive";
    case TrainingLesson::SaltwakeCannon: return "saltwake_cannon";
    default: return nullptr;
    }
}
std::optional<bool> native_success(const TrainingRegimenPlan &plan, const Json &metrics) {
    if (metrics.value("warm_start_fallback", false) || metrics.value("cold_start", false) ||
        metrics.value("exercise", std::string{}) == "cold") return {};
    if (plan.episode.lesson == TrainingLesson::GulchFlags && metrics.contains("lesson_success")) {
        const auto &success = metrics["lesson_success"];
        if (success.is_boolean()) return success.get<bool>();
        if (success.is_array() && success.size() > plan.episode.side && success[plan.episode.side].is_boolean())
            return success[plan.episode.side].get<bool>();
    }
    std::vector<const char *> fields;
    switch (plan.episode.lesson) {
    case TrainingLesson::WaypostNear: fields = {"captures"}; break;
    case TrainingLesson::GulchFlags: fields = {"captures", "flag_takes", "flag_returns", "pickups"}; break;
    case TrainingLesson::SaltwakeGlaive: fields = {"glaive_structure_damage"}; break;
    case TrainingLesson::SaltwakeCannon: fields = {"cannon_combat_damage"}; break;
    default: return {};
    }
    bool known = false, succeeded = false;
    for (const auto *field : fields)
        if (metrics.contains(field) && metrics[field].is_array() && metrics[field].size() > plan.episode.side &&
            metrics[field][plan.episode.side].is_number()) {
            known = true; succeeded |= metrics[field][plan.episode.side].get<double>() > 0;
        }
    return known ? std::optional{succeeded} : std::nullopt;
}
} // namespace

bool training_regimen_checkpoint_due(std::uint64_t completed_since_save, double wall_seconds_since_save) {
    return completed_since_save >= checkpoint_exercises || wall_seconds_since_save >= checkpoint_interval.count();
}

TrainingRegimenPlan training_regimen_plan(std::uint64_t cursor, bool saltwake) {
    const auto roster = lessons(saltwake);
    const std::uint64_t cycle = cursor / (2 * roster.size());
    const auto slot = static_cast<unsigned>(cursor % (2 * roster.size()));
    const auto lesson = roster[slot / 2];
    const bool frozen = frozen_training_lesson(lesson);
    // Alternate a four-seed matched-comparison bank and rotating held-out
    // scenarios. Neither branch can emit any training seed.
    const bool fixed = frozen && cycle % 2 == 0;
    const auto key = frozen ? (fixed ? (cycle / 2) % 4 : 0x100000000ULL + cycle / 2) : cycle;
    const bool drill = lesson == TrainingLesson::Foundations || lesson == TrainingLesson::MovingCombat;
    const auto variant = drill ? (slot % 2) * 0xd6e8feb86659fd93ULL : 0ULL;
    const auto seed = mixed_seed((key << 8) ^ (static_cast<std::uint64_t>(lesson) * 0x517cc1b727220a95ULL) ^ variant) |
        (frozen ? 0x80000000U : 0U);
    const unsigned ramp = static_cast<unsigned>(std::min<std::uint64_t>(cycle / 2, 3));
    const unsigned difficulty = lesson == TrainingLesson::Foundations ? 0 :
        (lesson == TrainingLesson::WaypostNear || lesson == TrainingLesson::GulchFlags ||
         lesson == TrainingLesson::SaltwakeGlaive || lesson == TrainingLesson::SaltwakeCannon)
            ? static_cast<unsigned>(cycle % 4) : ramp;
    return {{lesson, seed, drill ? 0U : slot % 2, frozen ? 3U : difficulty, static_cast<unsigned>(cycle)},
            cursor, cycle, duration(lesson), frozen, fixed};
}

TrainingRegimenPace training_regimen_pace(const TrainingRegimenPlan &plan, const Json &evidence) {
    const auto *key = pace_key(plan.episode.lesson);
    if (!key || plan.held_out) return {plan.episode.difficulty, "Planned regular lesson or independent Frozen comparison"};
    const auto found = evidence.find(key);
    const auto data = found != evidence.end() && found->is_object() ? *found : Json::object();
    const auto level = std::min(3U, data.value("level", 0U));
    unsigned actual = std::min(plan.episode.difficulty, level);
    std::string reason = actual < level ? "Periodic easier rehearsal from the deterministic plan" : "Native outcome evidence holds this starting radius";
    if (!data.value("cooldown", 0U) && data.value("attempts", std::uint64_t{0}) % 12 == 10 &&
        level < 3 && plan.episode.difficulty > level) {
        actual = level + 1; reason = "Periodic paired next-level probe; no mastery claim";
    }
    if (data.value("cooldown", 0U)) reason = "Backing off after three missed native outcomes";
    return {actual, std::move(reason)};
}

void record_training_regimen_evidence(Json &evidence, const TrainingRegimenPlan &plan, const Json &metrics, bool verification_only) {
    const auto *key = pace_key(plan.episode.lesson);
    const auto success = native_success(plan, metrics);
    if (!key || plan.held_out || verification_only || !success) return;
    auto &data = evidence[key]; if (!data.is_object()) data = Json::object();
    auto &histories = data["last_six"];
    if (!histories.is_array() || histories.size() != 4) histories = Json::array({Json::array(), Json::array(), Json::array(), Json::array()});
    const auto difficulty = std::min(3U, plan.episode.difficulty);
    auto &window = histories[difficulty]; window.push_back(*success); trim(window, 6);
    data["attempts"] = data.value("attempts", std::uint64_t{0}) + 1;
    data["last_success"] = *success; data["last_difficulty"] = difficulty;
    auto level = std::min(3U, data.value("level", 0U));
    auto cooldown = data.value("cooldown", 0U);
    if (cooldown && difficulty <= level) --cooldown;
    const auto successes = std::ranges::count_if(window, [](const auto &value) { return value.is_boolean() && value.template get<bool>(); });
    bool missed_three = window.size() >= 3;
    for (std::size_t i = window.size() >= 3 ? window.size() - 3 : 0; i < window.size(); ++i) missed_three &= !window[i].get<bool>();
    if (missed_three && difficulty == level) {
        if (level > 0) --level;
        cooldown = 4; data["last_reason"] = "Three consecutive native misses; rehearse the easier supported radius";
    } else if (!cooldown && window.size() == 6 && successes >= 3 && difficulty >= level) {
        level = difficulty > level ? difficulty : std::min(3U, level + 1);
        data["last_reason"] = "At least three genuine native outcomes in the last six episodes at this difficulty";
    } else data["last_reason"] = *success ? "Genuine native outcome recorded" : "No qualifying native outcome this episode";
    data["level"] = level; data["cooldown"] = cooldown;
}

struct TrainingRegimen::Impl {
    fs::path assets, profile, checkpoint, state_path;
    CombatModelId model;
    TrainingRegimenOptions options;
    unsigned tick_cap;
    bool saltwake = false;
    std::string saltwake_reason, recovery_note, last_saved, error;
    std::unique_ptr<WriterLock> writer;
    std::unique_ptr<combat_ai::Learner> learner;
    std::unique_ptr<TrainingLog> log;
    std::unique_ptr<TrainingEpisode> episode;
    std::uint64_t cursor = 0, completed = 0, training_count = 0, benchmark_count = 0, partial_restarts = 0;
    std::uint64_t saved_completed = 0, cursor_replace_retries = 0;
    std::uint64_t ticks = 0, frozen_digest = 0, episode_updates = 0;
    double total_seconds = 0;
    Json recent = Json::array(), skills = Json::object();
    Json pacing = Json::object();
    TrainingRegimenPlan active{};
    unsigned planned_difficulty = 0;
    std::string pacing_reason;
    Clock::time_point saved_at = Clock::now();
    Clock::time_point episode_started_at=Clock::now();
    double construction_ms=0;

    Impl(const fs::path &asset_path, const fs::path &profile_path, CombatModelId selected, unsigned cap, TrainingRegimenOptions config)
        : assets(fs::weakly_canonical(fs::absolute(asset_path))), profile(fs::weakly_canonical(fs::absolute(profile_path))),
          model(std::move(selected)), options(config), tick_cap(cap) {
        if (profile_path.empty()) throw std::invalid_argument("Training needs a persistent player profile directory");
        if(options.diagnostic_lesson && (!tick_cap || !options.guided || !skill_training_lesson(*options.diagnostic_lesson)))
            throw std::invalid_argument("A forced lesson is available only in bounded guided rendering diagnostics");
        if (model.field || !combat_ai::autonomous_family(model.weights)) throw std::invalid_argument("This regimen requires a trainable Autonomous Complex model");
        const auto official = options.test_cell ? combat_test_directory(profile,model) / combat_ai::combat_model(model.weights).filename : combat_checkpoint(profile, model);
        if (!model.copy.empty() && !fs::is_regular_file(filesystem_io_path(official)))
            throw std::runtime_error("The selected model copy is missing its battle checkpoint: " + utf8_path(official));
        checkpoint = tick_cap ? official.parent_path() / "regimen-verification" /
            ("cap-" + std::to_string(tick_cap)) / official.filename() : official;
        state_path = checkpoint.parent_path() / (options.guided?"training-curriculum-v1.json":"training-regimen-v1.json");
        auto lock_path = checkpoint; lock_path += ".regimen.lock";
        writer = std::make_unique<WriterLock>(lock_path);
#ifdef CURVED_HAS_SALTWAKE
        saltwake = fs::is_regular_file(filesystem_io_path(assets / "saltwake" / "pack.json"));
        saltwake_reason = saltwake ? "Available" : "Saltwake pack is not present in these runtime assets";
#else
        saltwake_reason = "This executable was built without Saltwake";
#endif
        std::string gpu_error;
        auto compute = make_combat_gpu(gpu_error, true, combat_ai::combat_model(model.weights).size, true);
        if (!compute) throw std::runtime_error("Training requires its DirectCompute device. " + gpu_error);
        combat_ai::LearnerOptions options{.weights = model.weights};
        if (tick_cap && fs::is_regular_file(filesystem_io_path(official))) options.seed_checkpoint = official;
        learner = std::make_unique<combat_ai::Learner>(bot_learning_profiles(assets, profile),
            checkpoint, std::move(compute), options);
        if (fs::exists(filesystem_io_path(checkpoint)) && learner->checkpoint_status().starts_with("Checkpoint rejected"))
            throw std::runtime_error("Existing training checkpoint was rejected and will not be overwritten: " + utf8_path(checkpoint));
        load();log=std::make_unique<TrainingLog>(checkpoint,assets,model.copy,TrainingLogLimits{},total_seconds);
        start(); save();
    }
    TrainingRegimenPlan plan() const { return active; }
    void load() {
        if (!fs::exists(filesystem_io_path(state_path))) return;
        if (fs::file_size(filesystem_io_path(state_path)) > state_limit)
            throw std::runtime_error("Training progress is too large to load safely: " + utf8_path(state_path));
        Json data;
        try { std::ifstream stream(filesystem_io_path(state_path)); stream >> data; }
        catch (const std::exception &failure) { throw std::runtime_error("Training progress is unreadable at " + utf8_path(state_path) + ": " + failure.what()); }
        if (data.value("schema", 0U) != schema || data.value("family", std::string{}) != combat_ai::weight_set_name(model.weights) ||
            data.value("copy", std::string{}) != model.copy || data.value("tick_cap", 0U) != tick_cap ||
            data.value("guided",false)!=options.guided || data.value("test_cell",false)!=options.test_cell ||
            data.value("demonstrations",true)!=options.demonstrations)
            throw std::runtime_error("Training progress does not belong to this model or supported regimen version: " + utf8_path(state_path));
        const auto old_updates = data.value("checkpoint_updates", std::uint64_t{0});
        const auto old_digest = data.value("checkpoint_digest", std::string{});
        const auto current_updates = learner->training_updates();
        const auto current_digest = std::to_string(learner->digest());
        if (current_updates < old_updates || (current_updates == old_updates && current_digest != old_digest)) {
            // A restored/imported model starts a fresh evidence history. Keep a
            // single bounded prior cursor for review, never mix its benchmarks.
            atomic_json(state_path.parent_path() / "training-regimen-model-changed.json", data);
            recovery_note = "Checkpoint changed or was restored; curriculum and evidence restarted with the selected weights";
            return;
        }
        cursor = data.value("cursor", std::uint64_t{0}); completed = data.value("completed_episodes", std::uint64_t{0});
        training_count = data.value("training_episodes", std::uint64_t{0}); benchmark_count = data.value("benchmark_episodes", std::uint64_t{0});
        total_seconds = data.value("total_simulation_seconds", 0.); partial_restarts = data.value("partial_restarts", std::uint64_t{0});
        recent = data.value("recent", Json::array()); skills = data.value("skills", Json::object());
        pacing = data.value("pacing", Json::object());
        if (!pacing.is_object() || pacing.size() > 5) throw std::runtime_error("Invalid native curriculum pacing history: " + utf8_path(state_path));
        trim(recent, recent_limit);
        if (!skills.is_object() || skills.size() > static_cast<unsigned>(TrainingLesson::SkillWater)+1) throw std::runtime_error("Invalid training skill history: " + utf8_path(state_path));
        for (auto &[name, skill] : skills.items()) {
            trim(skill["rolling"], skill_window);
            skill["rolling_summary"] = rolling_summary(skill["rolling"]);
        }
        if (!options.guided && data.value("saltwake_enabled", false) != saltwake) {
            const auto old_cycle = training_regimen_plan(cursor, data.value("saltwake_enabled", false)).cycle;
            cursor = old_cycle * 2 * lessons(saltwake).size();
            recovery_note = "Available packs changed; restarting the current curriculum rotation";
        }
        if (data.value("in_progress", false)) {
            ++partial_restarts;
            recovery_note += (recovery_note.empty() ? "" : "; ") + std::string("The partial native episode restarts from its deterministic seed");
        }
        if (current_updates > old_updates) recovery_note += (recovery_note.empty() ? "" : "; ") +
            std::string("Checkpoint is ahead of its saved cursor; accepted weights are kept and the partial episode is repeated");
    }
    void start() {
        const auto construction_started=Clock::now();
        ticks = 0;
        active = options.guided ? guided_curriculum_plan(cursor,pacing,options.demonstrations,saltwake) : training_regimen_plan(cursor, saltwake);
        if(options.diagnostic_lesson) active.episode.lesson=*options.diagnostic_lesson;
        planned_difficulty = active.episode.difficulty;
        auto pace = options.guided ? TrainingRegimenPace{active.episode.difficulty,"Per-class Frozen validation and periodic independent transfer"} : training_regimen_pace(active, pacing);
        if (!options.guided && pace_key(active.episode.lesson)) {
            const auto pair = pacing.value("active_pair", Json::object());
            if (cursor % 2 && pair.value("cursor", ~std::uint64_t{0}) == cursor - 1 &&
                pair.value("lesson", -1) == static_cast<int>(active.episode.lesson)) {
                pace.difficulty = pair.value("difficulty", pace.difficulty); pace.reason = pair.value("reason", pace.reason);
            } else pacing["active_pair"] = {{"cursor", cursor}, {"lesson", static_cast<int>(active.episode.lesson)},
                {"difficulty", pace.difficulty}, {"reason", pace.reason}};
        }
        active.episode.difficulty = pace.difficulty; pacing_reason = std::move(pace.reason);
        if(!episode || !episode->reset(active.episode)) {
            episode.reset();episode = make_training_episode(assets, active.episode, *learner);
        }
        if (!episode) throw std::runtime_error("The native lesson could not be created: " + std::string(training_lesson_name(active.episode.lesson)));
        episode_updates = learner->training_updates();
        frozen_digest = active.held_out ? learner->digest() : 0;
        construction_ms=std::chrono::duration<double,std::milli>(Clock::now()-construction_started).count();
        episode_started_at=Clock::now();
        log->poll(episode->world(),*learner,true);
        log->event("episode_begin",{{"cursor",cursor},{"cycle",active.cycle},{"lesson",training_lesson_name(active.episode.lesson)},
            {"seed",active.episode.seed},{"side",active.episode.side},{"difficulty",active.episode.difficulty},
            {"held_out",active.held_out},{"fixed_benchmark",active.fixed_benchmark},{"pacing_reason",pacing_reason},
            {"phase",training_phase_name(active.episode.phase)},{"guided",options.guided},{"class_levels",active.episode.class_levels},
            {"construction_ms",construction_ms}});
    }
    Json snapshot() const {
        return {{"schema", schema}, {"family", combat_ai::weight_set_name(model.weights)}, {"copy", model.copy},
            {"tick_cap", tick_cap}, {"saltwake_enabled", saltwake}, {"cursor", cursor},
            {"guided",options.guided},{"test_cell",options.test_cell},{"demonstrations",options.demonstrations},
            {"completed_episodes", completed}, {"training_episodes", training_count}, {"benchmark_episodes", benchmark_count},
            {"total_simulation_seconds", total_seconds}, {"partial_restarts", partial_restarts},
            {"checkpoint_updates", learner->training_updates()}, {"checkpoint_digest", std::to_string(learner->digest())},
            {"in_progress", episode != nullptr}, {"partial_ticks", ticks}, {"saved_at", now()}, {"recent", recent}, {"skills", skills}, {"pacing", pacing}};
    }
    void state_only() {
        cursor_replace_retries += atomic_json(state_path, snapshot());
        last_saved = now(); saved_at = Clock::now(); saved_completed = completed;
    }
    void save() {
        if(!learner->settle()) throw std::runtime_error("Pending learner work did not settle at the checkpoint boundary");
        if (episode && plan().held_out && (learner->training_updates() != episode_updates || learner->digest() != frozen_digest))
            throw std::runtime_error("Frozen benchmark changed model weights; its checkpoint was not saved");
        const bool saved=learner->save();log->checkpoint_saved(*learner,saved);
        if (!saved) throw std::runtime_error("Could not save the selected model at " + utf8_path(checkpoint) + ": " +
            std::string(learner->checkpoint_status()));
        state_only();
    }
    void finish(const std::function<void()> &before_change) {
        const auto boundary_started = Clock::now();
        if(!learner->settle()) throw std::runtime_error("Pending learner work did not settle at the episode boundary");
        const auto settled_at = Clock::now();
        const auto current = plan();
        const auto end_updates = learner->training_updates();
        const auto end_digest = current.held_out ? learner->digest() : 0;
        if (current.held_out && (end_updates != episode_updates || end_digest != frozen_digest))
            throw std::runtime_error("Frozen benchmark changed model weights; no benchmark or checkpoint was accepted");
        const bool checkpoint_due = training_regimen_checkpoint_due(completed + 1 - saved_completed,
            std::chrono::duration<double>(Clock::now() - saved_at).count());
        if (checkpoint_due) {
            const bool saved=learner->save();log->checkpoint_saved(*learner,saved);
            if (!saved) throw std::runtime_error("Could not save completed lesson weights: " + std::string(learner->checkpoint_status()));
        }
        const auto checkpointed_at = Clock::now();
        auto measured = episode->metrics();
        if (const auto *match = episode->world().arena_match()) measured["match_complete"] = match->complete();
        const bool match_complete = measured.value("match_complete", false);
        std::string scored_result = "unavailable";
        if (measured.contains("team_scores") && measured["team_scores"].is_array() && measured["team_scores"].size() >= 2) {
            const auto side = current.episode.side;
            const auto ours = measured["team_scores"][side].get<double>(), theirs = measured["team_scores"][1-side].get<double>();
            scored_result = ours > theirs ? "ahead" : ours < theirs ? "behind" : "tied";
        }
        const int winner = measured.value("winner", -1);
        const auto outcome = native_success(current, measured);
        if(!options.guided) record_training_regimen_evidence(pacing, current, measured, tick_cap != 0);
        if(options.guided && !tick_cap) record_guided_curriculum(pacing,current,measured);
        Json record{{"cursor", cursor}, {"cycle", current.cycle}, {"lesson", training_lesson_name(current.episode.lesson)},
            {"phase", options.guided?std::string(training_phase_name(current.episode.phase)):current.held_out ? "benchmark" : "training"},
            {"held_out", current.held_out}, {"seed", current.episode.seed}, {"side", current.episode.side},
            {"benchmark_set", current.held_out ? (current.fixed_benchmark ? "fixed" : "rotating") : "training"},
            {"difficulty", current.episode.difficulty}, {"simulation_seconds", ticks * limits::step},
            {"planned_difficulty", planned_difficulty}, {"pacing_reason", pacing_reason},
            {"native_success", outcome ? Json(*outcome) : Json(nullptr)},
            {"verification_only", tick_cap != 0}, {"valid_benchmark", current.held_out && !tick_cap &&
                (!options.guided || current.episode.phase==TrainingPhase::Evaluation)},
            {"training_updates", learner->training_updates() - episode_updates}, {"metrics", bounded_metrics(std::move(measured))},
            {"result", {{"match_complete", match_complete}, {"scored_result", scored_result},
                {"kind", match_complete ? "native_match_result" : "horizon_score_comparison"},
                {"outcome", !match_complete ? "incomplete" : winner < 0 ? "draw" : winner == static_cast<int>(current.episode.side) ? "win" : "loss"}}}};
        const double wall=std::chrono::duration<double>(Clock::now()-episode_started_at).count();
        record["active_wall_seconds"]=wall;record["construction_ms"]=construction_ms;
        record["simulation_seconds_per_wall_second"]=wall>0?ticks*limits::step/wall:0;
        if (current.held_out) {
            record["frozen_digest_before"] = std::to_string(frozen_digest);
            record["frozen_digest_after"] = std::to_string(end_digest);
        }
        const auto name = std::string(training_lesson_name(current.episode.lesson));
        auto &skill = skills[name];
        if (!skill.is_object()) skill = Json::object();
        skill["count"] = skill.value("count", std::uint64_t{0}) + 1;
        skill["benchmark_count"] = skill.value("benchmark_count", std::uint64_t{0}) + (current.held_out && !tick_cap);
        skill["last"] = record;
        if (!skill.contains("rolling")) skill["rolling"] = Json::array();
        skill["rolling"].push_back(record); trim(skill["rolling"], skill_window);
        skill["rolling_summary"] = rolling_summary(skill["rolling"]);
        log->event("episode_completed",record);
        recent.push_back(std::move(record)); trim(recent, recent_limit);
        ++completed; ++(current.held_out ? benchmark_count : training_count);
        ++cursor;
        if (before_change) before_change();
        learner->end_world();
        const auto recorded_at = Clock::now();
        if (checkpoint_due) state_only(); // A crash while constructing the next world resumes here.
        const auto cursor_saved_at = Clock::now();
        start();
        if (checkpoint_due) state_only();
        const auto ended_at = Clock::now();
        const auto ms = [](auto begin, auto end) { return std::chrono::duration<double, std::milli>(end - begin).count(); };
        log->event("episode_transition", {{"completed_cursor", current.cursor}, {"checkpoint_due", checkpoint_due},
            {"settle_ms", ms(boundary_started, settled_at)}, {"checkpoint_ms", ms(settled_at, checkpointed_at)},
            {"record_and_release_ms", ms(checkpointed_at, recorded_at)}, {"cursor_save_ms", ms(recorded_at, cursor_saved_at)},
            {"next_episode_ms", ms(cursor_saved_at, ended_at)}, {"total_ms", ms(boundary_started, ended_at)}});
    }
    void step(const std::function<void()> &before_change) {
        if (!error.empty()) throw std::runtime_error(error);
        try {
            episode->step(); ++ticks; total_seconds += limits::step;
            log->poll(episode->world(),*learner);
            const auto cap = tick_cap ? tick_cap : plan().duration_seconds * 30;
            if (episode->finished() || ticks >= cap) finish(before_change);
        } catch (const std::exception &failure) {
            error = "Training regimen stopped: " + std::string(failure.what());
            log->event("training_error",{{"message",error}});
            throw std::runtime_error(error);
        }
    }
    Json status() const {
        const auto current = plan();
        Json result{{"schema", schema}, {"state", error.empty() ? "running" : "error"}, {"error", error},
            {"verification_only", tick_cap != 0}, {"backend", learner->device()},
            {"model", {{"family", combat_ai::weight_set_name(model.weights)}, {"copy", model.copy}, {"checkpoint", utf8_path(checkpoint)},
                {"context",options.test_cell?"AI Test Cell":"Battles"}}},
            {"current", {{"lesson", training_lesson_name(current.episode.lesson)}, {"phase", options.guided?
                std::string(training_phase_name(current.episode.phase)):current.held_out ? "benchmark" : "training"},
                {"seed", current.episode.seed}, {"side", current.episode.side}, {"difficulty", current.episode.difficulty},
                {"planned_difficulty", planned_difficulty}, {"pacing_reason", pacing_reason},
                {"cycle", current.cycle}, {"ticks", ticks}, {"simulation_seconds", ticks * limits::step},
                {"duration_seconds", tick_cap ? tick_cap * limits::step : current.duration_seconds}, {"held_out", current.held_out},
                {"class_levels",current.episode.class_levels}}},
            {"progress", {{"completed_episodes", completed}, {"training_episodes", training_count}, {"benchmark_episodes", benchmark_count},
                {"cycles", current.cycle}, {"training_updates", learner->training_updates()}, {"total_simulation_seconds", total_seconds}}},
            {"skills", skills}, {"recent", recent}, {"pacing", pacing},
            {"guided",options.guided},{"demonstrations",options.demonstrations},
            {"availability", {{"saltwake", saltwake}, {"reason", saltwake_reason}}},
            {"persistence", {{"state_path", utf8_path(state_path)}, {"checkpoint_path", utf8_path(checkpoint)},
                {"resume_policy", "Keep accepted checkpoint weights; restart a partial native episode from its seed"},
                {"partial_episode_restarted", partial_restarts}, {"recovery_note", recovery_note},
                {"saved_completed_episodes", saved_completed}, {"checkpoint_interval_episodes", checkpoint_exercises},
                {"checkpoint_interval_seconds", checkpoint_interval.count()}, {"autosave_at_episode_boundary", true},
                {"atomic_replace_retries", cursor_replace_retries},
                {"last_saved", last_saved}, {"writer_lock_scope", "Regimen sessions sharing this model checkpoint"}}}};
        result["current"]["benchmark_set"] = current.held_out ? (current.fixed_benchmark ? "fixed" : "rotating") : "training";
        result["training_log"]=log->status();
        if (episode) {
            result["current"]["metrics"] = episode->metrics();
            if (const auto *match = episode->world().arena_match()) result["current"]["metrics"]["match_complete"] = match->complete();
        }
        return result;
    }
};

TrainingRegimen::TrainingRegimen(const fs::path &assets, const fs::path &profile, CombatModelId model, unsigned tick_cap, TrainingRegimenOptions options)
    : impl_(std::make_unique<Impl>(assets, profile, std::move(model), tick_cap,options)) {}
TrainingRegimen::~TrainingRegimen() {
    if (!impl_) return;
    try { impl_->save(); } catch (const std::exception &failure) { std::cerr << "Training save: " << failure.what() << '\n'; }
    impl_->log->event("regimen_end",{{"progress",impl_->status().at("progress")}});
    impl_->log->finish();
    impl_->episode.reset(); impl_->learner->end_world();
}
void TrainingRegimen::step() { impl_->step(before_episode_change); }
void TrainingRegimen::save() { impl_->save(); }
void TrainingRegimen::observe_playback(bool paused) {
    if(impl_->episode) impl_->log->poll(impl_->episode->world(),*impl_->learner,false,paused);
}
World &TrainingRegimen::world() {
    if (!impl_->episode) throw std::runtime_error(impl_->error.empty() ? "No native training episode is active" : impl_->error);
    return impl_->episode->world();
}
nlohmann::json TrainingRegimen::status() const { return impl_->status(); }
} // namespace curved
